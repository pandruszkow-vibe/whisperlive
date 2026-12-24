// Live transcription loop on top of whisper.cpp.
//
// Audio accumulates in `pending` (not yet final). Every ~0.6 s of new audio the whole
// pending buffer is re-transcribed and shown as tentative text. Text becomes final
// (committed) when:
//   * speech is followed by >= 0.8 s of silence  -> commit everything, clear buffer
//   * the buffer exceeds 8 s and has >= 2 segments -> commit all but the last segment
//   * the buffer exceeds 25 s (whisper's window is 30 s) -> commit everything
//   * (slow hardware) the next pass is predicted to take longer than kLatencyTarget and the buffer
//     is >= 3 s with >= 2 segments -> commit all but the last segment, earlier than 8 s
//   * the buffer is a single segment (no partial cut possible) and exceeds 10 s (6 s when the
//     adaptive rule is due) -> commit everything
// While the buffer ends in 0.3-0.8 s of quiet no new pass starts: it would delay the silence commit.
// A chunk following unfinished text starts in lower case, and a forced cut drops a stray final "."
// (textfilter::ContinueCase / StripFinalStop).
// Repeats of a decode loop (one segment per repeat) are dropped by textfilter::DedupeSegments, within a
// pass and against the end of the committed text.
// Pass cost is fitted online (CostModel); see README "How live text is committed".
// A simple adaptive energy gate keeps pure silence away from whisper, which otherwise
// tends to hallucinate ("Thank you.") on empty input.
#include "transcriber.h"

#include <windows.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "ggml-backend.h"
#include "textfilter.h"
#include "whisper.h"

namespace {

constexpr int kRate = WHISPER_SAMPLE_RATE;  // 16000
constexpr size_t kFrame = kRate / 10;       // 100 ms analysis frames

// Latency budget for one decode pass. On hardware where a pass over a long buffer would exceed
// it, the pending buffer is committed (all but the last segment) earlier than the usual 8 s.
// Evaluation knob: env WL_SCHED_TARGET=<seconds> overrides it, 0 switches the scheduler off (classic behaviour).
const double kLatencyTarget = [] {
    const char* e = getenv("WL_SCHED_TARGET");
    return e ? atof(e) : 2.5;  // seconds
}();
constexpr double kMinCommitSec = 3.0;    // never commit adaptively below this much buffer
constexpr double kMaxPartialSec = 8.0;   // the classic partial-commit length (fast hardware)
constexpr double kMaxSingleSegSec = 10.0;  // one long segment can't be cut partially: commit it whole at this length
constexpr double kAdaptiveSingleSegSec = 6.0;  // ... or at this length when the next pass would miss the latency target
constexpr double kMaxCharsPerSec = 25.0;  // real speech is <= ~15 chars/s; more is a decode loop
constexpr double kGuardMaxSkipSec = 6.0;  // throughput guard never skips a pass once the buffer is this long
constexpr double kMinSlope = 0.05;       // s of pass time per s of buffer below which cost is "flat"

// Online fit of  pass_time ~ a + b * fed_seconds  (exponentially weighted least squares, with a
// weak prior on the slope so the fit is sane while all buffers are still similar in length).
// Fast mode makes cost proportional to the buffer; with Fast off the slope is ~0 (full 30 s window).
struct CostModel {
    double sw = 0, sx = 0, sy = 0, sxx = 0, sxy = 0, prior = 0;
    int count = 0;
    void Reset(double slopePrior) { *this = CostModel(); prior = slopePrior; }
    bool Valid() const { return count >= 4; }
    double Slope() const {
        if (sw <= 0) return prior;
        const double sxxc = std::max(0.0, sxx - sx * sx / sw), sxyc = sxy - sx * sy / sw;
        const double R = 10.0;  // prior weight in (s of buffer)^2 units
        return std::max(0.0, (sxyc + R * prior) / (sxxc + R));
    }
    double Intercept() const { return sw > 0 ? sy / sw - Slope() * sx / sw : 0.0; }
    double Predict(double bufSec) const { return std::max(0.05, Intercept() + Slope() * bufSec); }
    void Add(double x, double y) {
        if (Valid()) y = std::min(y, 3.0 * Predict(x) + 0.5);  // one RAM-starved outlier must not skew the fit
        const double lambda = 0.92;
        sw = sw * lambda + 1; sx = sx * lambda + x; sy = sy * lambda + y;
        sxx = sxx * lambda + x * x; sxy = sxy * lambda + x * y;
        ++count;
    }
};

std::wstring Widen(const std::string& s) {
    if (s.empty()) return {};
    int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), int(s.size()), nullptr, 0);
    std::wstring w(n, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), int(s.size()), w.data(), n);
    return w;
}

std::string LTrim(const std::string& s) {
    size_t i = s.find_first_not_of(" \t\r\n");
    return i == std::string::npos ? std::string() : s.substr(i);
}

// Drops whisper's non-speech annotations: "[BLANK_AUDIO]", "(music)", "*applause*", "♪".
bool IsNoise(const std::string& seg) {
    std::string t = LTrim(seg);
    while (!t.empty() && (t.back() == ' ' || t.back() == '\n')) t.pop_back();
    if (t.empty()) return true;
    auto wrapped = [&](char a, char b) { return t.front() == a && t.back() == b; };
    if (wrapped('[', ']') || wrapped('(', ')') || wrapped('*', '*')) return true;
    if (t.find("\xE2\x99\xAA") != std::string::npos && t.size() <= 12) return true;  // ♪
    return false;
}

// Last ~maxBytes of `s`, starting at a space so no word or UTF-8 sequence is split.
std::string TailForPrompt(const std::string& s, size_t maxBytes) {
    if (s.size() <= maxBytes) return s;
    size_t start = s.find(' ', s.size() - maxBytes);
    return start == std::string::npos ? std::string() : s.substr(start + 1);
}


// Picks "pl" or "en" for the buffer from whisper's language logits (empty on failure).
//
// Why a bias: ggml-tiny spreads its probability over many languages on a short buffer, and on
// espeak-style Polish it puts "en" ahead of "pl" by only ~0.5-2.7x on most 1-5 s passes (measured
// with ggml-tiny.bin: p_pl 0.029 / p_en 0.051 at 2.2 s, 0.022 / 0.030 at 3.0 s), which used to lock
// the utterance to English and produce an English hallucination. On genuine English the same
// model gives p_en/p_pl of at least ~40x (6 clips). kEnOverPl sits between the two, so "en"
// must win by that factor, otherwise "pl". A pass at the very start can still say en by >70x
// on Polish (seen on the first 1.5 s of pl_test); the two-vote lock absorbs that single pass.
// A genuinely confident English pass (>= 40x) is unaffected; a German or other third-language
// clip still ends up as one of the two (usually en, as before).
//
// Known limits (REVIEW #6): whisper_pcm_to_mel + whisper_lang_auto_detect run on the default
// state with no params struct, so they use the audio_ctx left by the previous whisper_full
// (Fast mode) and cannot be aborted; the caller therefore skips detection while an abort is
// pending and the language is locked after two agreeing passes, so the cost is bounded.
constexpr float kEnOverPl = 10.0f;

std::string DetectPlEn(whisper_context* ctx, const float* pcm, int n, int threads) {
    if (whisper_pcm_to_mel(ctx, pcm, n, threads) != 0) return {};
    std::vector<float> probs(whisper_lang_max_id() + 1, 0.0f);
    if (whisper_lang_auto_detect(ctx, 0, threads, probs.data()) < 0) return {};
    const int en = whisper_lang_id("en"), pl = whisper_lang_id("pl");
    if (en < 0 || pl < 0) return {};
    return probs[en] > kEnOverPl * probs[pl] ? "en" : "pl";
}

// Model file read through _wfopen so non-ASCII paths work.
struct FileLoader {
    FILE* f = nullptr;
    static size_t Read(void* ctx, void* out, size_t n) { return fread(out, 1, n, static_cast<FileLoader*>(ctx)->f); }
    static bool Eof(void* ctx) { return feof(static_cast<FileLoader*>(ctx)->f) != 0; }
    static void Close(void* ctx) {
        auto* l = static_cast<FileLoader*>(ctx);
        if (l->f) fclose(l->f);
        l->f = nullptr;
    }
};

std::mutex g_logMutex;
std::string g_lastError;

// Diagnostic log: %TEMP%\WhisperLive.log, rewritten at each start and capped at 4 MB. It holds the
// whisper/ggml log at every level (including ggml-vulkan's device enumeration, which a -mwindows
// EXE would otherwise lose on stderr) and one line per decode pass, so a slow or CPU-only run on a
// real machine can be diagnosed from the file alone.
FILE* g_logFile = nullptr;
size_t g_logBytes = 0;
void LogWrite(const char* text) {
    if (!text) return;
    std::lock_guard<std::mutex> lk(g_logMutex);
    if (!g_logFile || g_logBytes > (4u << 20)) return;
    g_logBytes += fputs(text, g_logFile) >= 0 ? strlen(text) : 0;
    fflush(g_logFile);
}
void LogF(const char* fmt, ...) {
    char buf[512];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(buf, sizeof buf, fmt, ap);
    va_end(ap);
    LogWrite(buf);
}
void OpenLog() {
    wchar_t dir[MAX_PATH];
    DWORD n = GetTempPathW(MAX_PATH, dir);
    if (!n || n >= MAX_PATH) return;
    std::wstring path = std::wstring(dir) + L"WhisperLive.log";
    // ggml-vulkan prints its device list ("ggml_vulkan: 0 = <GPU> | uma | fp16 | ...") on stderr,
    // which a -mwindows process has nowhere to send: keep it in a sibling file.
    _wfreopen((std::wstring(dir) + L"WhisperLive-stderr.log").c_str(), L"w", stderr);
    g_logFile = _wfopen(path.c_str(), L"w");
    if (!g_logFile) return;
    SYSTEMTIME t;
    GetLocalTime(&t);
    LogF("WhisperLive log %04d-%02d-%02d %02d:%02d:%02d, %u hardware threads\n%s\n", t.wYear, t.wMonth, t.wDay, t.wHour,
         t.wMinute, t.wSecond, std::thread::hardware_concurrency(), whisper_print_system_info());
}

void LogCallback(ggml_log_level level, const char* text, void*) {
    OutputDebugStringA(text);
    LogWrite(text);
    if (level == GGML_LOG_LEVEL_ERROR && text) {
        std::lock_guard<std::mutex> lk(g_logMutex);
        g_lastError = text;
        while (!g_lastError.empty() && (g_lastError.back() == '\n' || g_lastError.back() == '\r')) g_lastError.pop_back();
    }
}

int DefaultThreads() {
    int hw = int(std::thread::hardware_concurrency());
    return std::clamp(hw - 1, 1, 8);
}

}  // namespace

Transcriber::Transcriber(std::function<void()> onChange) : onChange_(std::move(onChange)) {
    OpenLog();
    whisper_log_set(LogCallback, nullptr);
    status_ = L"No model loaded";
    worker_ = std::thread(&Transcriber::Worker, this);
}

Transcriber::~Transcriber() {
    quit_ = true;
    abort_ = true;
    cv_.notify_all();
    if (worker_.joinable()) worker_.join();
}

void Transcriber::LoadModel(const std::wstring& path) {
    std::lock_guard<std::mutex> lk(m_);
    modelRequest_ = path;
    hasModelRequest_ = true;
    abort_ = true;
    cv_.notify_all();
}

void Transcriber::SetOptions(const Options& o) {
    std::lock_guard<std::mutex> lk(m_);
    opts_ = o;
}

void Transcriber::Push(const float* s, size_t n) {
    std::lock_guard<std::mutex> lk(m_);
    incoming_.insert(incoming_.end(), s, s + n);
    pushed_ += n;
    stamps_.emplace_back(pushed_, std::chrono::steady_clock::now());
    if (stamps_.size() > 8000) stamps_.pop_front();
    if (incoming_.size() > size_t(kRate) * 120) {  // worker far behind: drop the oldest audio
        incoming_.erase(incoming_.begin(), incoming_.end() - size_t(kRate) * 60);
    }
}

void Transcriber::ResetAudio() {
    std::lock_guard<std::mutex> lk(m_);
    resetRequest_ = true;
    incoming_.clear();
}

void Transcriber::ClearTranscript() {
    {
        std::lock_guard<std::mutex> lk(m_);
        committed_.clear();
        tentative_.clear();
        // Also drop the utterance in progress: the worker empties `pending` (resetRequest_), a
        // whisper_full already running is aborted and its result discarded (clearGen_), and audio
        // queued but not yet taken is dropped, otherwise the cleared draft would reappear.
        incoming_.clear();
        resetRequest_ = true;
        ++clearGen_;
        abort_ = true;
    }
    cv_.notify_all();
    Notify();
}

Transcriber::View Transcriber::Snapshot(size_t maxChars) const {
    View v;
    std::string committed, tentative;
    notifyPending_ = false;  // clear before reading so a concurrent update re-posts
    {
        std::lock_guard<std::mutex> lk(m_);
        if (maxChars) {
            size_t start = committed_.size() > maxChars * 3 ? committed_.size() - maxChars * 3 : 0;
            while (start < committed_.size() && (static_cast<unsigned char>(committed_[start]) & 0xC0) == 0x80) ++start;
            committed = committed_.substr(start);
            tentative = tentative_;
        }
        v.status = status_;
        v.modelName = modelName_;
        v.modelReady = modelReady_;
        v.loading = loading_;
        v.multilingual = multilingual_;
    }
    if (maxChars) {
        v.committed = Widen(committed);
        if (v.committed.size() > maxChars) {
            size_t cut = v.committed.find_first_of(L" \n", v.committed.size() - maxChars);
            v.committed = cut == std::wstring::npos ? v.committed.substr(v.committed.size() - maxChars)
                                                    : v.committed.substr(cut + 1);
            // never start mid UTF-16 surrogate pair
            if (!v.committed.empty() && v.committed[0] >= 0xDC00 && v.committed[0] <= 0xDFFF) v.committed.erase(0, 1);
        }
        v.tentative = Widen(tentative);
    }
    return v;
}

std::wstring Transcriber::FullTranscript() const {
    std::string c, t;
    {
        std::lock_guard<std::mutex> lk(m_);
        c = committed_;
        t = tentative_;
    }
    if (!t.empty()) c += (c.empty() || c.back() == '\n' ? "" : " ") + t;
    std::wstring w = Widen(c);
    // normalise to CRLF for Windows clipboard/Notepad
    std::wstring out;
    out.reserve(w.size() + 64);
    for (wchar_t ch : w) {
        if (ch == L'\n') out += L"\r\n";
        else if (ch != L'\r') out += ch;
    }
    return out;
}

bool Transcriber::AbortCallback(void* self) {
    auto* t = static_cast<Transcriber*>(self);
    return t->quit_.load() || t->abort_.load();
}

void Transcriber::Notify() {
    if (!notifyPending_.exchange(true) && onChange_) onChange_();
}

void Transcriber::SetStatus(const std::wstring& s) {
    {
        std::lock_guard<std::mutex> lk(m_);
        status_ = s;
    }
    Notify();
}

void Transcriber::Worker() {
    whisper_context* ctx = nullptr;
    std::vector<float> pending;   // not-yet-final audio
    std::vector<float> nfCarry;   // partial frame for the noise-floor tracker
    float noiseFloor = 0.01f;
    size_t lastRunSize = 0;       // pending.size() at the last inference
    bool pendingBreak = false;    // a silence commit happened; add a newline if the pause is long
    size_t carrySilence = 0;      // samples of silence at the end of the last silence-committed buffer
    double lastStepSec = 0;
    std::string langShown;
    std::string stickyLang;       // language detected for the current utterance (auto mode)
    std::string candidateLang;    // previous detection; locked in only when the next one agrees
    double droppedSec = 0;        // audio skipped because inference fell behind real time
    std::chrono::steady_clock::time_point lagWarnUntil{};
    std::wstring backendLabel;    // " · GPU: <name>" or " · CPU", kept in every status line
    std::wstring loadError;       // shown for 60 s after a failed model load
    std::chrono::steady_clock::time_point loadErrorUntil{};
    Options lastOpts;
    int failStreak = 0;           // consecutive non-abort whisper_full failures
    std::chrono::steady_clock::time_point retryAfter{};  // back-off after a failure
    // --- decode scheduling (see README "How live text is committed")
    CostModel cost;
    bool costFast = false;        // Fast setting the model was fitted under
    bool behind = false;          // last pass overran the budget: only run when a commit is due
    unsigned passes = 0, skipped = 0, commits = 0;
    size_t lastSkipMark = 0;
    bool slowLogged = false;
    uint64_t absEnd = 0;          // stream position (samples) of the end of `pending`
    textfilter::DedupeState dd;   // last kept segment of the committed text (cross-commit repeat filter)
    using Clock = std::chrono::steady_clock;
    // Wall-clock time at which stream position `pos` (samples) was captured (Push time).
    auto arrivalOf = [&](uint64_t pos) {
        std::lock_guard<std::mutex> lk(m_);
        auto it = std::lower_bound(stamps_.begin(), stamps_.end(), pos,
                                   [](const std::pair<uint64_t, Clock::time_point>& e, uint64_t v) { return e.first < v; });
        return it == stamps_.end() ? Clock::now() : it->second;
    };

    auto commitText = [&](const std::string& text, bool english = false) {
        std::lock_guard<std::mutex> lk(m_);
        std::string t = textfilter::ContinueCase(committed_, text, english);
        if (committed_.empty() || committed_.back() == '\n') t = LTrim(t);
        else if (!t.empty() && t.front() != ' ' && t.front() != '\n') t = " " + t;
        committed_ += t;
    };

    for (;;) {
        std::wstring modelPath;
        bool doLoad = false, doReset = false;
        Options opts;
        {
            std::unique_lock<std::mutex> lk(m_);
            cv_.wait_for(lk, std::chrono::milliseconds(50));
            if (quit_) break;
            if (hasModelRequest_) {
                doLoad = true;
                modelPath = modelRequest_;
                hasModelRequest_ = false;
            }
            if (resetRequest_) {
                doReset = true;
                resetRequest_ = false;
            }
            opts = opts_;
            // move new audio into the working buffer
            // Live subtitles that run far behind are useless: if inference can't keep up and
            // more than 8 s piled up, skip to the last 2 s and tell the operator.
            if (incoming_.size() > size_t(kRate) * 8) {
                droppedSec += double(incoming_.size() - size_t(kRate) * 2) / kRate;
                behind = true;
                incoming_.erase(incoming_.begin(), incoming_.end() - size_t(kRate) * 2);
                pending.clear();
                lastRunSize = 0;
                lagWarnUntil = std::chrono::steady_clock::now() + std::chrono::seconds(30);
                LogF("LAG GUARD: inference behind real time, %.1f s of audio dropped so far\n", droppedSec);
            }
            if (!incoming_.empty()) {
                pending.insert(pending.end(), incoming_.begin(), incoming_.end());
                nfCarry.insert(nfCarry.end(), incoming_.begin(), incoming_.end());
                incoming_.clear();
            }
            absEnd = pushed_;  // everything pushed so far is now in `pending` (or was discarded)
        }
        {
            std::lock_guard<std::mutex> lk(m_);
            if (!quit_ && !hasModelRequest_) abort_ = false;
        }

        if (doLoad) {
            // Load into a new context; the old one keeps serving if this fails (mid-show safety).
            whisper_context* nctx = nullptr;
            std::wstring oldName;
            {
                std::lock_guard<std::mutex> lk(m_);
                oldName = modelName_;
            }
            size_t slash = modelPath.find_last_of(L"\\/");
            std::wstring name = slash == std::wstring::npos ? modelPath : modelPath.substr(slash + 1);
            {
                std::lock_guard<std::mutex> lk(m_);
                loading_ = true;
                status_ = L"Loading " + name + L"…";
            }
            Notify();
            {
                std::lock_guard<std::mutex> lk(g_logMutex);
                g_lastError.clear();
            }
            FileLoader fl;
            fl.f = _wfopen(modelPath.c_str(), L"rb");
            const bool opened = fl.f != nullptr;
            if (opened) {
                whisper_model_loader loader{&fl, &FileLoader::Read, &FileLoader::Eof, &FileLoader::Close};
                whisper_context_params cp = whisper_context_default_params();
                cp.use_gpu = true;  // CPU-only builds ignore this
                nctx = whisper_init_with_params(&loader, cp);  // calls loader.close itself
            }
            std::wstring err;
            if (!opened) err = L"cannot open file";
            else if (!nctx) {
                std::lock_guard<std::mutex> lk(g_logMutex);
                err = g_lastError.empty() ? L"not a valid whisper.cpp ggml model" : Widen(g_lastError);
            }
            std::wstring backend = L" · CPU";
            if (nctx) {
                if (ctx) whisper_free(ctx);
                ctx = nctx;
            }
            // whisper.cpp runs on the first GPU *or integrated GPU* device (whisper.cpp:1290). The label
            // used to check only discrete GPUs, so an iGPU such as Vega 8 was used but reported as "CPU".
            // ggml-vulkan registers no CPU-type devices (lavapipe/llvmpipe) unless GGML_VK_VISIBLE_DEVICES
            // names them, so "CPU" here on the Vulkan build means no usable Vulkan GPU was found.
            for (size_t di = 0; nctx && di < ggml_backend_dev_count(); ++di) {
                ggml_backend_dev_t dev = ggml_backend_dev_get(di);
                size_t fr = 0, tot = 0;
                ggml_backend_dev_memory(dev, &fr, &tot);
                LogF("backend device %zu: %s | %s | type %d (0 cpu, 1 gpu, 2 igpu, 3 accel) | %zu/%zu MB free\n", di,
                     ggml_backend_dev_name(dev), ggml_backend_dev_description(dev), int(ggml_backend_dev_type(dev)),
                     fr >> 20, tot >> 20);
            }
            for (size_t di = 0; nctx && di < ggml_backend_dev_count(); ++di) {
                ggml_backend_dev_t dev = ggml_backend_dev_get(di);
                const auto type = ggml_backend_dev_type(dev);
                if (type == GGML_BACKEND_DEVICE_TYPE_GPU || type == GGML_BACKEND_DEVICE_TYPE_IGPU) {
                    const char* d = ggml_backend_dev_description(dev);
                    if (!d || !*d) d = ggml_backend_dev_name(dev);
                    backend = (type == GGML_BACKEND_DEVICE_TYPE_IGPU ? L" · iGPU: " : L" · GPU: ") + Widen(d ? d : "");
                    break;
                }
            }
#ifdef WL_VULKAN_BUILD
            if (nctx && backend == L" · CPU") backend = L" · CPU (no usable Vulkan GPU found)";
#endif
            if (nctx) {
                backendLabel = backend;
                {
                    char lab[256] = "";
                    WideCharToMultiByte(CP_UTF8, 0, backend.c_str(), -1, lab, sizeof lab, nullptr, nullptr);
                    LogF("model loaded, status label:%s\n", lab);
                }
                loadError.clear();
            } else {
                loadError = L"!! Model load failed: " + err + (ctx ? L" (still using " + oldName + L")" : L"");
                loadErrorUntil = std::chrono::steady_clock::now() + std::chrono::seconds(60);
            }
            {
                std::lock_guard<std::mutex> lk(m_);
                loading_ = false;
                modelReady_ = ctx != nullptr;
                multilingual_ = ctx ? whisper_is_multilingual(ctx) != 0 : true;
                if (nctx) modelName_ = name;
                status_ = nctx ? name + (multilingual_ ? L" · multilingual" : L" · English-only") + backend
                               : L"Model load failed: " + err + (ctx ? L" — still using " + oldName : L"");
                tentative_.clear();
            }
            pending.clear();
            lastRunSize = 0;
            pendingBreak = false;
            dd = textfilter::DedupeState{};
            stickyLang.clear();
            candidateLang.clear();
            if (nctx) {  // a different model: its pass cost is unknown again
                cost.Reset(opts.fast ? 0.2 : 0.0);
                costFast = opts.fast;
                behind = false;
                slowLogged = false;
            }
            {
                std::lock_guard<std::mutex> lk(m_);
                incoming_.clear();  // audio queued during loading is stale (and isn't "lag")
            }
            Notify();
            if (!ctx) continue;
        }
        if (opts.fast != costFast) {  // Fast mode changes the whole cost curve: refit from scratch
            cost.Reset(opts.fast ? 0.2 : 0.0);
            costFast = opts.fast;
            behind = false;
            slowLogged = false;
            LogF("sched: Fast mode %s, cost model reset\n", opts.fast ? "on" : "off");
        }
        if (opts.language != lastOpts.language || opts.translate != lastOpts.translate) {
            stickyLang.clear();
            candidateLang.clear();
        }
        lastOpts = opts;
        if (doReset) {
            stickyLang.clear();
            candidateLang.clear();
            pending.clear();
            lastRunSize = 0;
            pendingBreak = false;
            dd = textfilter::DedupeState{};
            std::lock_guard<std::mutex> lk(m_);
            tentative_.clear();
        }

        // adaptive noise floor: falls fast, rises ~5 %/s
        while (nfCarry.size() >= kFrame) {
            double acc = 0;
            for (size_t i = 0; i < kFrame; ++i) acc += double(nfCarry[i]) * nfCarry[i];
            float rms = float(std::sqrt(acc / kFrame));
            noiseFloor = rms < noiseFloor ? 0.7f * noiseFloor + 0.3f * rms : noiseFloor * 1.005f;
            noiseFloor = std::clamp(noiseFloor, 1e-5f, 0.05f);
            nfCarry.erase(nfCarry.begin(), nfCarry.begin() + kFrame);
        }

        if (!ctx) {
            pending.clear();
            continue;
        }

        const size_t n = pending.size();
        if (n < kFrame) continue;
        const float voiceThr = std::max(noiseFloor * 3.0f, 0.0025f);
        const size_t frames = n / kFrame;
        size_t voiced = 0, trailingQuiet = 0, firstVoiced = frames;
        for (size_t fi = 0; fi < frames; ++fi) {
            double acc = 0;
            const float* p = pending.data() + fi * kFrame;
            for (size_t i = 0; i < kFrame; ++i) acc += double(p[i]) * p[i];
            bool v = std::sqrt(acc / kFrame) > voiceThr;
            voiced += v;
            if (v && firstVoiced == frames) firstVoiced = fi;
            trailingQuiet = v ? 0 : trailingQuiet + 1;
        }

        if (voiced == 0) {
            // pure silence: never feed it to whisper; keep only a short lead-in
            if (pendingBreak && carrySilence + n >= size_t(kRate) * 2) {  // >= 2 s pause -> new paragraph
                commitText("\n");
                pendingBreak = false;
                Notify();
            }
            if (n > size_t(kRate) * 3) {
                pending.erase(pending.begin(), pending.end() - kRate / 2);
                lastRunSize = 0;
            }
            bool hadTentative;
            {
                std::lock_guard<std::mutex> lk(m_);
                hadTentative = !tentative_.empty();
                tentative_.clear();
            }
            if (hadTentative) Notify();
            continue;
        }

        if (trailingQuiet >= 8 && voiced < 2) {  // a lone click/pop followed by silence: discard
            if (pendingBreak) carrySilence += n;  // the click doesn't end the pause
            pending.clear();
            lastRunSize = 0;
            bool hadTentative;
            {
                std::lock_guard<std::mutex> lk(m_);
                hadTentative = !tentative_.empty();
                tentative_.clear();
            }
            if (hadTentative) Notify();
            continue;
        }
        if (pendingBreak) {  // speech resumed: was the pause (measured in audio, not wall time) long?
            if (carrySilence + firstVoiced * kFrame >= size_t(kRate) * 2) {
                commitText("\n");
                Notify();
            }
            pendingBreak = false;
        }
        const bool silenceEnd = trailingQuiet >= 8;  // >= 0.8 s quiet after speech
        if (n < size_t(kRate) + kRate / 5) continue;                  // whisper needs >= 1 s
        if (!silenceEnd && n < lastRunSize + size_t(kRate) * 6 / 10 && n >= lastRunSize) {
            continue;  // wait for ~0.6 s of new audio
        }
        // The last 0.3 s are quiet: a silence commit is probably < 0.5 s away. A pass started now would
        // still be running then and delay that commit by its whole duration (seconds on slow hardware).
        if (!silenceEnd && trailingQuiet >= 3 && n < size_t(kRate) * 25) continue;

        if (std::chrono::steady_clock::now() < retryAfter) continue;  // backing off after an inference error

        // ---- scheduling: is an early (adaptive) commit due, and is the machine behind?
        // Predicted cost of the pass after this one: its buffer is what we have now plus the audio
        // that arrives while the next pass runs.
        const double bufSec = double(n) / kRate;
        const bool modelOk = cost.Valid();
        const bool costDependsOnBuffer = modelOk && cost.Slope() >= kMinSlope;
        const double nextCost = modelOk ? cost.Predict(bufSec + cost.Predict(bufSec)) : 0.0;
        const bool schedOn = kLatencyTarget > 0;
        const bool adaptiveDue = schedOn && costDependsOnBuffer && bufSec >= kMinCommitSec && nextCost > kLatencyTarget;
        const bool commitMaybeDue = silenceEnd || bufSec >= kMaxPartialSec || adaptiveDue;
        // Never skip once the buffer is long: with one long segment no partial commit is possible, and
        // skipping let a buffer grow to 20 s, whose pass then took 13.8 s and tripped the lag guard (Wine eval).
        if (schedOn && behind && !commitMaybeDue && bufSec < kGuardMaxSkipSec) {
            // Throughput guard: passes are slower than real time right now. Tentative-only passes would
            // just add to the backlog; wait until a commit can actually shrink the buffer.
            if (n >= lastSkipMark + size_t(kRate) * 6 / 10 || n < lastSkipMark) {
                ++skipped;
                lastSkipMark = n;
            }
            continue;
        }
        lastSkipMark = 0;
        if (schedOn && modelOk && !slowLogged && cost.Predict(kMinCommitSec) > kLatencyTarget) {
            slowLogged = true;
            LogF("sched: SLOW - predicted %.1f s per pass even on a %.0f s buffer (fit a=%.2f b=%.3f), target %.1f s%s\n",
                 cost.Predict(kMinCommitSec), kMinCommitSec, cost.Intercept(), cost.Slope(), kLatencyTarget,
                 opts.fast ? "" : "; Fast mode is OFF: pass cost is flat, turn Fast mode on to get bounded latency");
        }

        // ---- run whisper on the pending buffer
        whisper_full_params wp = whisper_full_default_params(WHISPER_SAMPLING_GREEDY);
        wp.n_threads = DefaultThreads();
        wp.print_progress = false;
        wp.print_realtime = false;
        wp.print_special = false;
        wp.print_timestamps = false;
        wp.no_context = true;
        wp.single_segment = false;
        wp.suppress_blank = true;
        wp.suppress_nst = true;
        // No temperature fallback: on a slow machine its retries triple the step time on exactly
        // the bad stretches, the backlog trips the lag guard and whole utterances are dropped
        // (seen in testing). Degenerate loops are cut by textfilter::CollapseCharLoops instead.
        wp.temperature_inc = 0.0f;
        // Bound decode time: a character loop ("darzłłłł…" on music or noise) would otherwise run to
        // whisper's ~220-token limit, tens of seconds on a slow machine, for one pass. max_tokens
        // limits the tokens of one decoding window (timestamps included); real speech is ~3-9 tokens/s
        // on average but short passes can exceed that (122 tokens on 7.0 s with the former 15/s).
        const int tokenCap = int(20.0 * double(n) / kRate) + 16;
        wp.max_tokens = tokenCap;
        const bool multi = whisper_is_multilingual(ctx) != 0;
        wp.translate = multi && opts.translate;
        // "auto" makes whisper.cpp run a separate language-detection encoder pass on every
        // call; detect once per utterance and reuse the result until the next silence commit.
        const bool autoLang = multi && opts.language == "auto";
        // Languages are restricted to Polish and English. whisper.cpp can't restrict auto-detect,
        // so until the language is locked we score the two ourselves from the language logits.
        std::string runLang = !multi ? "en" : (opts.language == "pl" ? "pl" : "en");
        bool langVoted = false;  // a failed detection must not count towards the two-vote lock
        if (autoLang) {
            if (!stickyLang.empty()) runLang = stickyLang;
            else if (!abort_) {  // DetectPlEn cannot be aborted: don't start it when an abort is pending
                runLang = DetectPlEn(ctx, pending.data(), int(n), wp.n_threads);
                langVoted = !runLang.empty();
                if (!langVoted) runLang = candidateLang.empty() ? "en" : candidateLang;
            }
        }
        wp.language = runLang.c_str();
        wp.detect_language = false;
        wp.abort_callback = &Transcriber::AbortCallback;
        wp.abort_callback_user_data = this;
        if (opts.fast) wp.audio_ctx = std::min(1500, int(n * 50 / kRate) + 128);  // 1 ctx unit = 20 ms
        // Prompt = (optionally) the tail of the committed text, then the user prefill for this language.
        // whisper.cpp keeps only the LAST ~223 prompt tokens, so the prefill goes last: on overflow the
        // old transcript tail is what gets cut, never the names the operator typed.
        std::string prompt;
        if (opts.usePrompt) {
            std::lock_guard<std::mutex> lk(m_);
            prompt = TailForPrompt(committed_, 200);
        }
        const std::string& prefill = runLang == "pl" ? opts.prefillPl : opts.prefillEn;
        if (!prefill.empty()) prompt += (prompt.empty() || prompt.back() == ' ' ? "" : " ") + prefill;
        if (!prompt.empty()) wp.initial_prompt = prompt.c_str();

        unsigned runGen;
        {
            std::lock_guard<std::mutex> lk(m_);
            runGen = clearGen_;
        }
        auto t0 = std::chrono::steady_clock::now();
        // On the final (silence) run, feed only ~0.2 s of the trailing silence: long silent
        // tails are what makes whisper invent "Thank you." and similar.
        size_t nRun = n;
        if (silenceEnd && trailingQuiet > 2) nRun = std::max(n - (trailingQuiet - 2) * kFrame, size_t(kRate) + kRate / 5);
        int rc = whisper_full(ctx, wp, pending.data(), int(nRun));
        lastStepSec = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
        LogF("pass: buffer %.2f s, fed %.2f s, lang %s, audio_ctx %d, threads %d, rc %d, took %.3f s%s\n",
             double(n) / kRate, double(nRun) / kRate, runLang.c_str(), wp.audio_ctx, wp.n_threads, rc, lastStepSec,
             silenceEnd ? ", final" : "");
        {
            // ClearTranscript ran meanwhile: this result belongs to the cleared utterance
            std::lock_guard<std::mutex> lk(m_);
            if (runGen != clearGen_) continue;
        }
        if (abort_) continue;
        if (rc == 0) {
            ++passes;
            cost.Add(double(nRun) / kRate, lastStepSec);
            if (lastStepSec > 2.0 * kLatencyTarget) behind = true;
            else if (lastStepSec <= kLatencyTarget) behind = false;
            const uint64_t frontPos = absEnd - n;
            const double dispLag = std::chrono::duration<double>(Clock::now() - arrivalOf(frontPos + nRun)).count();
            LogF("lag: display %.2f s (pass end vs capture of its last sample)\n", dispLag);
            if (passes % 10 == 0 && cost.Valid())
                LogF("sched: passes %u, skipped %u, commits %u, fit a=%.2f b=%.3f s/s, predicted %.2f s at 3 s / %.2f s at 8 s\n",
                     passes, skipped, commits, cost.Intercept(), cost.Slope(), cost.Predict(3), cost.Predict(8));
        }
        if (rc != 0) {
            // A persistent error (allocation failure, GPU device loss) used to retry every 50 ms forever
            // behind frozen captions. Show it, back off, and after 3 in a row drop the stuck utterance.
            ++failStreak;
            retryAfter = std::chrono::steady_clock::now() + std::chrono::seconds(std::min(failStreak, 5));
            if (failStreak >= 3) {
                pending.clear();
                lastRunSize = 0;
                stickyLang.clear();
                candidateLang.clear();
            }
            {
                wchar_t buf[160];
                std::lock_guard<std::mutex> lk(m_);
                swprintf(buf, 160, L"!! Inference error %d (%d in a row)%ls · %ls", rc, failStreak,
                         failStreak >= 3 ? L", audio dropped" : L"", modelName_.c_str());
                if (failStreak >= 3) tentative_.clear();
                status_ = buf + backendLabel;
            }
            Notify();
            continue;
        }
        failStreak = 0;

        const int nseg = whisper_full_n_segments(ctx);
        {
            int totalTok = 0;
            for (int i = 0; i < nseg; ++i) totalTok += whisper_full_n_tokens(ctx, i);
            if (totalTok >= tokenCap - 2)
                LogF("sched: TOKEN CAP hit (%d tokens, cap %d for a %.1f s buffer): probable decode loop, pass cut short\n",
                     totalTok, tokenCap, double(n) / kRate);
        }
        std::vector<std::string> texts(nseg);
        std::vector<int64_t> starts(nseg);
        for (int i = 0; i < nseg; ++i) {
            const char* t = whisper_full_get_segment_text(ctx, i);
            const float nsp = whisper_full_get_segment_no_speech_prob(ctx, i);
            const int64_t st0 = whisper_full_get_segment_t0(ctx, i), st1 = whisper_full_get_segment_t1(ctx, i);
            bool keep = t && !IsNoise(t) && nsp < 0.6f;
            if (keep && textfilter::IsHallucinationPhrase(t)) {
                // stock phrase: only drop when the audio under it is quiet or whisper doubts speech
                size_t a = size_t(std::max<int64_t>(0, st0)) * (kRate / 100);
                size_t b = size_t(std::max<int64_t>(0, st1)) * (kRate / 100);
                a = std::min(a, n);
                b = std::min(b, n);
                double acc = 0;
                for (size_t k = a; k < b; ++k) acc += double(pending[k]) * pending[k];
                const float rms = b > a ? float(std::sqrt(acc / double(b - a))) : 0.0f;
                if (rms < 1.5f * voiceThr || nsp > 0.3f) keep = false;
            }
            texts[i] = keep ? textfilter::CollapsePhraseRuns(textfilter::CollapseRepetition(textfilter::CollapseCharLoops(t))) : "";
            starts[i] = st0;  // 10 ms units
        }
        // Whisper emits each repeat of a decode loop as its own segment: drop repeats within this pass
        // and against the end of the committed text (dd), then sanity-check the speech rate.
        const bool capHit = [&] {
            int tt = 0;
            for (int i = 0; i < nseg; ++i) tt += whisper_full_n_tokens(ctx, i);
            return tt >= tokenCap - 2;
        }();
        std::vector<textfilter::DedupeState> ddTrail;
        {
            size_t before = 0;
            for (auto& t : texts) before += t.size();
            textfilter::DedupeSegments(texts, dd, &ddTrail);
            size_t chars = 0, after = 0;
            for (auto& t : texts) { chars += textfilter::Utf8Len(t); after += t.size(); }
            if (after < before) LogF("dedupe: dropped repeats, %zu -> %zu bytes\n", before, after);
            const double fedSec = double(nRun) / kRate;
            const double cps = double(chars) / fedSec;
            if (cps > kMaxCharsPerSec && (capHit || cps > 1.6 * kMaxCharsPerSec)) {
                // still implausibly dense after de-duplication: keep text only up to the speech-rate budget
                size_t budget = size_t(kMaxCharsPerSec * fedSec), used = 0;
                for (auto& t : texts) {
                    const size_t l = textfilter::Utf8Len(t);
                    if (used + l > budget) t.clear();
                    else used += l;
                }
                LogF("LOOP: %.0f chars/s over %.1f s fed%s, kept %zu chars\n", cps, fedSec, capHit ? " (token cap hit)" : "", used);
                textfilter::DedupeSegments(texts, dd, &ddTrail);
            }
        }
        auto join = [&](int from, int to) {
            std::string s;
            for (int i = from; i < to; ++i) s += texts[i];
            return s;
        };
        const char* lang = runLang.c_str();
        langShown = runLang;
        const bool englishOut = runLang == "en" || (multi && opts.translate);
        // Lock the language only when two consecutive detections (the later on >= 3 s of audio)
        // agree: small models often misdetect the first second or two (Polish heard as German).
        if (autoLang && stickyLang.empty() && langVoted) {
            if (n >= size_t(kRate) * 3 && candidateLang == lang) stickyLang = lang;
            else candidateLang = lang;
        }

        lastRunSize = n;
        // Wall-clock latency of a commit: now minus the capture time of the last committed sample.
        auto logCommit = [&](const char* kind, size_t endInPending, const std::string& text) {
            ++commits;
            const uint64_t endPos = absEnd - n + endInPending;
            const double lat = std::chrono::duration<double>(Clock::now() - arrivalOf(endPos)).count();
            LogF("commit: %s, span ends at audio %.2f s, commit latency %.2f s, buffer was %.2f s, %zu chars, skipped passes %u\n",
                 kind, double(endPos) / kRate, lat, double(n) / kRate, text.size(), skipped);
        };
        // Partial commit (all but the last segment): at 8 s as always, or earlier when the next pass
        // would exceed the latency target (cost grows with the buffer in Fast mode).
        const bool partialCandidate = !(silenceEnd || n >= size_t(kRate) * 25) && nseg >= 2 && starts[nseg - 1] > 0;
        const bool partialClassic = partialCandidate && n >= size_t(kRate * kMaxPartialSec);
        const bool partialAdaptive = partialCandidate && adaptiveDue && starts[nseg - 1] >= 100;  // cut >= 1 s in
        const bool singleCommit = !(silenceEnd || n >= size_t(kRate) * 25) && !partialClassic && !partialAdaptive && nseg >= 1 &&
                                  (n >= size_t(kRate * kMaxSingleSegSec) || (adaptiveDue && n >= size_t(kRate * kAdaptiveSingleSegSec)));
        if (silenceEnd || n >= size_t(kRate) * 25) {
            std::string all = join(0, nseg);
            // hard cut while still speaking: the final "." is whisper closing its input, not the sentence
            if (!silenceEnd && trailingQuiet < 3) all = textfilter::StripFinalStop(all);
            logCommit(silenceEnd ? "silence" : "hard 25 s", nRun, all);
            commitText(all, englishOut);
            // a real pause starts a fresh sentence: only loops (hard cut) carry the repeat state over
            dd = silenceEnd || ddTrail.empty() ? textfilter::DedupeState{} : ddTrail.back();
            pending.clear();
            lastRunSize = 0;
            pendingBreak = silenceEnd;
            carrySilence = silenceEnd ? trailingQuiet * kFrame : 0;
            stickyLang.clear();
            candidateLang.clear();
            std::lock_guard<std::mutex> lk(m_);
            tentative_.clear();
        } else if (singleCommit) {
            // One long segment (or none cut-able): no partial cut exists, so commit the whole buffer. A
            // word at the very end may be cut; the alternative (token timestamps + max_len/split_on_word)
            // costs extra decode time and still needs the same fallback.
            std::string all = join(0, nseg);
            if (trailingQuiet < 3) all = textfilter::StripFinalStop(all);  // as for the hard cut
            logCommit("single segment", n, all);
            commitText(all, englishOut);
            if (!ddTrail.empty()) dd = ddTrail.back();
            pending.clear();
            lastRunSize = 0;
            stickyLang.clear();
            candidateLang.clear();
            std::lock_guard<std::mutex> lk(m_);
            tentative_.clear();
        } else if (partialClassic || partialAdaptive) {
            std::string head = join(0, nseg - 1);
            // Here whisper saw what follows the cut: its "." is stray only if the next segment goes on in lower case.
            if (textfilter::StartsLower(texts[nseg - 1])) head = textfilter::StripFinalStop(head);
            size_t cut = std::min(n, size_t(starts[nseg - 1]) * (kRate / 100));
            logCommit(partialClassic ? "partial 8 s" : "partial adaptive", cut, head);
            commitText(head, englishOut);
            if (nseg >= 2 && size_t(nseg - 2) < ddTrail.size()) dd = ddTrail[nseg - 2];
            pending.erase(pending.begin(), pending.begin() + cut);
            lastRunSize = pending.size();
            std::lock_guard<std::mutex> lk(m_);
            tentative_ = textfilter::ContinueCase(committed_, LTrim(texts[nseg - 1]), englishOut);
        } else {
            std::lock_guard<std::mutex> lk(m_);
            tentative_ = textfilter::ContinueCase(committed_, LTrim(join(0, nseg)), englishOut);
        }
        {
            wchar_t buf[200];
            std::lock_guard<std::mutex> lk(m_);
            swprintf(buf, 200, L"%ls · %hs%ls · step %.2f s · buffer %.1f s%ls", modelName_.c_str(), langShown.c_str(),
                     (opts.translate && multi) ? L"→en" : L"", lastStepSec, double(pending.size()) / kRate,
                     backendLabel.c_str());
            status_ = buf;
            if (kLatencyTarget > 0 && cost.Valid() && cost.Predict(kMinCommitSec) > kLatencyTarget) {
                swprintf(buf, 200, L" · slow: %.1f s/pass%ls", cost.Predict(kMinCommitSec), opts.fast ? L"" : L" (Fast off)");
                status_ += buf;
            }
            if (!loadError.empty() && std::chrono::steady_clock::now() < loadErrorUntil) status_ = loadError + L" · " + status_;
            if (std::chrono::steady_clock::now() < lagWarnUntil) {
                swprintf(buf, 200, L"!! TOO SLOW: skipped %.0f s of audio — use a smaller model or Fast mode · ", droppedSec);
                status_ = buf + status_;
            }
        }
        Notify();
    }
    if (ctx) whisper_free(ctx);
}
