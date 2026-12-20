// Benchmark mode (see bench.h). Diagnostic tool: measures whisper_full() time for several buffer
// lengths with Fast mode (reduced audio_ctx) on and off, using the same whisper_full parameters as
// the live transcriber. No registry access, no UI except a final MessageBox.
#include "bench.h"

#include <windows.h>
#include <shellapi.h>

#include <algorithm>
#include <chrono>
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <string>
#include <thread>
#include <vector>

#include "ggml-backend.h"
#include "whisper.h"

namespace {

constexpr int kRate = 16000;

std::string Narrow(const std::wstring& w) {
    if (w.empty()) return {};
    int n = WideCharToMultiByte(CP_UTF8, 0, w.c_str(), int(w.size()), nullptr, 0, nullptr, nullptr);
    std::string s(n, '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.c_str(), int(w.size()), s.data(), n, nullptr, nullptr);
    return s;
}

std::wstring Widen(const std::string& s) {
    if (s.empty()) return {};
    int n = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), int(s.size()), nullptr, 0);
    std::wstring w(n, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.c_str(), int(s.size()), w.data(), n);
    return w;
}

struct Out {
    FILE* f = nullptr;
    void Line(const char* fmt, ...) {
        if (!f) return;
        va_list ap;
        va_start(ap, fmt);
        vfprintf(f, fmt, ap);
        va_end(ap);
        fputc('\n', f);
        fflush(f);  // a crash leaves the rows written so far
    }
};

bool ReadFileBytes(const std::wstring& path, std::vector<uint8_t>& out, uint64_t* sizeOut = nullptr) {
    FILE* f = _wfopen(path.c_str(), L"rb");
    if (!f) return false;
    _fseeki64(f, 0, SEEK_END);
    int64_t sz = _ftelli64(f);
    _fseeki64(f, 0, SEEK_SET);
    if (sizeOut) *sizeOut = uint64_t(sz);
    if (sz < 0) { fclose(f); return false; }
    out.resize(size_t(sz));
    size_t got = sz ? fread(out.data(), 1, size_t(sz), f) : 0;
    fclose(f);
    return got == size_t(sz);
}

// Minimal RIFF reader: only 16 kHz, mono, 16-bit PCM is accepted.
bool LoadWav(const std::wstring& path, std::vector<float>& pcm, std::string& err) {
    std::vector<uint8_t> b;
    if (!ReadFileBytes(path, b)) { err = "cannot read WAV file"; return false; }
    if (b.size() < 12 || memcmp(b.data(), "RIFF", 4) || memcmp(b.data() + 8, "WAVE", 4)) {
        err = "not a RIFF/WAVE file";
        return false;
    }
    auto u16 = [&](size_t o) { return uint16_t(b[o] | (b[o + 1] << 8)); };
    auto u32 = [&](size_t o) { return uint32_t(b[o] | (b[o + 1] << 8) | (b[o + 2] << 16) | (uint32_t(b[o + 3]) << 24)); };
    bool haveFmt = false;
    uint16_t tag = 0, ch = 0, bits = 0;
    uint32_t rate = 0;
    size_t p = 12;
    while (p + 8 <= b.size()) {
        uint32_t len = u32(p + 4);
        size_t body = p + 8;
        if (!memcmp(&b[p], "fmt ", 4) && body + 16 <= b.size()) {
            tag = u16(body);
            ch = u16(body + 2);
            rate = u32(body + 4);
            bits = u16(body + 14);
            if (tag == 0xFFFE && len >= 26 && body + 26 <= b.size()) tag = u16(body + 24);  // extensible sub-format
            haveFmt = true;
        } else if (!memcmp(&b[p], "data", 4)) {
            if (!haveFmt) { err = "WAV has no fmt chunk before data"; return false; }
            if (tag != 1 || ch != 1 || bits != 16 || rate != kRate) {
                char m[200];
                snprintf(m, sizeof m,
                         "unsupported WAV format (tag %u, %u ch, %u bit, %u Hz); need 16 kHz mono 16-bit PCM", tag, ch,
                         bits, rate);
                err = m;
                return false;
            }
            size_t avail = std::min<size_t>(len, b.size() - body);
            size_t n = avail / 2;
            pcm.resize(n);
            for (size_t i = 0; i < n; ++i) pcm[i] = float(int16_t(u16(body + 2 * i))) / 32768.0f;
            return true;
        }
        p = body + len + (len & 1);
    }
    err = "WAV has no data chunk";
    return false;
}

int DefaultThreads() {
    int hw = int(std::thread::hardware_concurrency());
    return std::clamp(hw - 1, 1, 8);
}

struct RunResult {
    double sec = 0;
    int tokens = 0;
    float encodeMs = 0, decodeMs = 0;  // per-call averages from whisper_get_timings
    std::string text;
    bool ok = false;
};

RunResult RunOnce(whisper_context* ctx, const float* pcm, int n, bool fast, const std::string& lang, int threads) {
    whisper_full_params wp = whisper_full_default_params(WHISPER_SAMPLING_GREEDY);
    wp.n_threads = threads;
    wp.print_progress = false;
    wp.print_realtime = false;
    wp.print_special = false;
    wp.print_timestamps = false;
    wp.no_context = true;
    wp.single_segment = false;
    wp.suppress_blank = true;
    wp.suppress_nst = true;
    wp.temperature_inc = 0.0f;
    wp.translate = false;
    wp.language = lang.c_str();
    wp.detect_language = false;
    wp.audio_ctx = fast ? std::min(1500, int(int64_t(n) * 50 / kRate) + 128) : 0;

    RunResult r;
    whisper_reset_timings(ctx);
    auto t0 = std::chrono::steady_clock::now();
    int rc = whisper_full(ctx, wp, pcm, n);
    auto t1 = std::chrono::steady_clock::now();
    r.sec = std::chrono::duration<double>(t1 - t0).count();
    r.ok = rc == 0;
    if (!r.ok) return r;
    int segs = whisper_full_n_segments(ctx);
    for (int s = 0; s < segs; ++s) {
        r.tokens += whisper_full_n_tokens(ctx, s);
        const char* t = whisper_full_get_segment_text(ctx, s);
        if (t) r.text += t;
    }
    if (whisper_timings* tm = whisper_get_timings(ctx)) {
        r.encodeMs = tm->encode_ms;
        r.decodeMs = tm->decode_ms;
        delete tm;  // allocated with new in whisper_get_timings
    }
    return r;
}

std::wstring BaseName(const std::wstring& p) {
    size_t s = p.find_last_of(L"\\/");
    return s == std::wstring::npos ? p : p.substr(s + 1);
}

int Bench(int argc, LPWSTR* argv, bool noMsgBox) {
    std::wstring wav, model, outPath, lang = L"pl";
    bool cpu = false, noFlash = false;
    int threadsArg = 0;  // 0 = default
    bool badThreads = false;
    for (int i = 1; i < argc; ++i) {
        std::wstring a = argv[i];
        bool more = i + 1 < argc;
        if (a == L"--bench" && more) wav = argv[++i];
        else if (a == L"--model" && more) model = argv[++i];
        else if (a == L"--lang" && more) lang = argv[++i];
        else if (a == L"--out" && more) outPath = argv[++i];
        else if (a == L"--cpu") cpu = true;
        else if (a == L"--no-flash-attn") noFlash = true;
        else if (a == L"--threads" && more) {
            wchar_t* end = nullptr;
            long v = wcstol(argv[++i], &end, 10);
            if (!end || *end || v < 1 || v > 16) badThreads = true; else threadsArg = int(v);
        }
    }
    Out out;
    std::wstring shown;
    int code = 1;
    auto finish = [&](const std::wstring& msg) {
        if (!noMsgBox) MessageBoxW(nullptr, msg.c_str(), L"WhisperLive benchmark", MB_OK | (code ? MB_ICONERROR : MB_ICONINFORMATION));
        return code;
    };

    if (wav.empty() || model.empty()) return finish(L"Usage: --bench <file.wav> --model <ggml.bin> [--lang pl|en] [--cpu] [--no-flash-attn] [--threads 1..16] [--out <path>]");
    if (lang != L"pl" && lang != L"en") return finish(L"--lang must be pl or en");
    if (badThreads) return finish(L"--threads must be a number from 1 to 16");
    if (outPath.empty()) {
        wchar_t tmp[MAX_PATH + 2];
        DWORD n = GetTempPathW(MAX_PATH, tmp);
        outPath = std::wstring(tmp, n) + L"WhisperLive-bench.txt";
    }
    out.f = _wfopen(outPath.c_str(), L"wb");
    if (!out.f) return finish(L"Cannot write " + outPath);

    std::vector<float> pcm;
    std::string err;
    if (!LoadWav(wav, pcm, err)) {
        out.Line("ERROR: %s: %s", Narrow(wav).c_str(), err.c_str());
        code = 1;
        return finish(Widen(err) + L"\n" + wav);
    }

    // Model load (own context, same defaults as the app except for the flags under test).
    whisper_context_params cp = whisper_context_default_params();
    cp.use_gpu = !cpu;
    cp.flash_attn = !noFlash;
    uint64_t modelBytes = 0;
    {
        FILE* f = _wfopen(model.c_str(), L"rb");
        if (f) { _fseeki64(f, 0, SEEK_END); modelBytes = uint64_t(_ftelli64(f)); fclose(f); }
    }
    // whisper_init_from_file_with_params takes a narrow path; use a loader on a wide fopen instead.
    struct FileLoader {
        FILE* f;
        static size_t Read(void* c, void* dst, size_t n) { return fread(dst, 1, n, static_cast<FileLoader*>(c)->f); }
        static bool Eof(void* c) { return feof(static_cast<FileLoader*>(c)->f) != 0; }
        static void Close(void* c) { fclose(static_cast<FileLoader*>(c)->f); }
    } fl{_wfopen(model.c_str(), L"rb")};
    if (!fl.f) {
        out.Line("ERROR: cannot open model %s", Narrow(model).c_str());
        return finish(L"Cannot open model " + model);
    }
    whisper_model_loader loader{&fl, &FileLoader::Read, &FileLoader::Eof, &FileLoader::Close};
    whisper_context* ctx = whisper_init_with_params(&loader, cp);  // closes the file itself
    if (!ctx) {
        out.Line("ERROR: not a valid whisper.cpp ggml model: %s", Narrow(model).c_str());
        return finish(L"Not a valid whisper.cpp ggml model: " + model);
    }

    const int threads = threadsArg > 0 ? threadsArg : DefaultThreads();
    const std::string lng = Narrow(lang);
    SYSTEMTIME st;
    GetLocalTime(&st);
    out.Line("WhisperLive benchmark");
    out.Line("date:        %04d-%02d-%02d %02d:%02d:%02d", st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond);
    out.Line("model file:  %s (%.1f MB)", Narrow(BaseName(model)).c_str(), modelBytes / 1048576.0);
    out.Line("model type:  %s, ftype %d, multilingual %d", whisper_model_type_readable(ctx), whisper_model_ftype(ctx),
             whisper_is_multilingual(ctx));
    out.Line("wav:         %s (%.2f s)", Narrow(BaseName(wav)).c_str(), pcm.size() / double(kRate));
    out.Line("language:    %s", lng.c_str());
    out.Line("use_gpu:     %d (requested)   flash_attn: %d   threads: %d", int(cp.use_gpu), int(cp.flash_attn), threads);
    for (size_t di = 0; di < ggml_backend_dev_count(); ++di) {
        ggml_backend_dev_t dev = ggml_backend_dev_get(di);
        size_t fr = 0, tot = 0;
        ggml_backend_dev_memory(dev, &fr, &tot);
        out.Line("backend device %zu: %s | %s | type %d (0 cpu, 1 gpu, 2 igpu, 3 accel) | %zu/%zu MB free", di,
                 ggml_backend_dev_name(dev), ggml_backend_dev_description(dev), int(ggml_backend_dev_type(dev)),
                 fr >> 20, tot >> 20);
    }
    out.Line("device used: whisper.cpp picks the first GPU/iGPU device above when use_gpu=1, else CPU");
    out.Line("system info: %s", whisper_print_system_info());
    out.Line("timings:     enc/dec ms are whisper_get_timings() per-call averages (encode per encoder run, decode per token step)");
    out.Line("");

    // Warm-up on 2 s (first-use pipeline compile on Vulkan).
    const int n2 = std::min<int>(int(pcm.size()), 2 * kRate);
    {
        RunResult w = RunOnce(ctx, pcm.data(), n2, true, lng, threads);
        out.Line("warm-up (2 s, fast): %.3f s%s", w.sec, w.ok ? "" : "  (FAILED)");
    }
    out.Line("");
    out.Line("%-6s %-5s %8s %8s %8s %6s %9s %9s  %s", "buf_s", "fast", "min_s", "med_s", "max_s", "tokens", "enc_ms", "dec_ms",
             "text(first run)");

    static const int kLens[] = {2, 4, 6, 8, 12, 16, 24};
    const int total = int(pcm.size());
    bool anyFail = false;
    int lastN = -1;
    for (int B : kLens) {
        int n = std::min(total, B * kRate);
        if (n == lastN) continue;  // clipped to the WAV length: skip duplicates
        lastN = n;
        const double bsec = n / double(kRate);
        for (int fast = 1; fast >= 0; --fast) {
            std::vector<double> t;
            RunResult first;
            double enc = 0, dec = 0;
            bool ok = true;
            for (int rep = 0; rep < 3; ++rep) {
                RunResult r = RunOnce(ctx, pcm.data(), n, fast != 0, lng, threads);
                if (!r.ok) { ok = false; break; }
                if (rep == 0) first = r;
                t.push_back(r.sec);
                enc += r.encodeMs / 3;
                dec += r.decodeMs / 3;
            }
            if (!ok) {
                anyFail = true;
                out.Line("%-6.1f %-5s FAILED (whisper_full returned an error)", bsec, fast ? "on" : "off");
                continue;
            }
            std::sort(t.begin(), t.end());
            std::string txt = first.text.substr(0, 60);
            for (char& c : txt) if (c == '\n' || c == '\r') c = ' ';
            out.Line("%-6.1f %-5s %8.3f %8.3f %8.3f %6d %9.1f %9.2f  %s", bsec, fast ? "on" : "off", t.front(), t[1],
                     t.back(), first.tokens, enc, dec, txt.c_str());
        }
    }
    out.Line("");
    out.Line(anyFail ? "finished with errors" : "finished");
    whisper_free(ctx);
    fclose(out.f);
    out.f = nullptr;
    code = anyFail ? 1 : 0;
    return finish(L"Benchmark finished: " + outPath);
}

}  // namespace

bool RunBenchIfRequested(int* exitCode) {
    int argc = 0;
    LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    bool bench = false, noMsgBox = false;
    for (int i = 1; argv && i < argc; ++i) {
        if (!wcscmp(argv[i], L"--bench")) bench = true;
        else if (!wcscmp(argv[i], L"--bench-no-msgbox")) noMsgBox = true;  // test hook
    }
    if (bench) *exitCode = Bench(argc, argv, noMsgBox);
    if (argv) LocalFree(argv);
    return bench;
}
