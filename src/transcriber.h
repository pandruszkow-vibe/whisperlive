#pragma once
#include <atomic>
#include <chrono>
#include <deque>
#include <condition_variable>
#include <functional>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

// Owns the whisper.cpp context and a worker thread that turns a live 16 kHz mono
// stream into committed text (final) and tentative text (still being revised).
class Transcriber {
public:
    struct Options {
        std::string language = "auto";  // whisper language code or "auto"
        bool translate = false;          // translate to English
        bool fast = false;               // shrink encoder audio context to the buffered length
        bool usePrompt = false;          // condition decoding on the tail of the committed text
        std::string prefillEn;           // UTF-8 text fed to whisper as initial prompt when decoding English
        std::string prefillPl;           // same, for Polish (vocabulary, names, diacritics)
    };
    struct View {
        std::wstring committed;  // tail of the final transcript (display-sized)
        std::wstring tentative;  // current hypothesis for the not-yet-final audio
        std::wstring status;     // one-line status
        std::wstring modelName;  // file name of loaded model, empty if none
        bool modelReady = false;
        bool loading = false;
        bool multilingual = true;
    };

    explicit Transcriber(std::function<void()> onChange);
    ~Transcriber();
    Transcriber(const Transcriber&) = delete;
    Transcriber& operator=(const Transcriber&) = delete;

    void LoadModel(const std::wstring& path);  // asynchronous
    void SetOptions(const Options& o);
    void Push(const float* samples, size_t n);  // from the capture thread
    void ResetAudio();                          // drop buffered audio (device switch)
    void ClearTranscript();

    View Snapshot(size_t maxCommittedChars) const;
    std::wstring FullTranscript() const;

private:
    void Worker();
    static bool AbortCallback(void* self);
    void Notify();
    void SetStatus(const std::wstring& s);

    std::function<void()> onChange_;
    std::thread worker_;
    std::atomic<bool> quit_{false};
    std::atomic<bool> abort_{false};  // aborts a running whisper_full

    mutable std::mutex m_;
    std::condition_variable cv_;
    // --- guarded by m_ ---
    std::vector<float> incoming_;
    uint64_t pushed_ = 0;  // samples ever pushed (monotonic; survives ResetAudio)
    // (cumulative sample count after a Push, wall clock of that Push): maps audio position to capture time
    std::deque<std::pair<uint64_t, std::chrono::steady_clock::time_point>> stamps_;
    std::wstring modelRequest_;
    bool hasModelRequest_ = false;
    bool resetRequest_ = false;
    unsigned clearGen_ = 0;  // bumped by ClearTranscript; the worker discards a result computed before it
    Options opts_;
    std::string committed_;  // UTF-8
    std::string tentative_;  // UTF-8
    std::wstring status_;
    std::wstring modelName_;
    bool modelReady_ = false;
    bool loading_ = false;
    bool multilingual_ = true;
    // ---------------------
    mutable std::atomic<bool> notifyPending_{false};
};
