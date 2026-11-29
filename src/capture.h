#pragma once
#include <windows.h>

#include <atomic>
#include <functional>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

struct CaptureDevice {
    std::wstring id;    // WASAPI endpoint ID
    std::wstring name;  // friendly name, e.g. "Microphone (USB Audio Device)"
    bool isDefault = false;
};

// Endpoint ID of the current default capture device (empty if none).
std::wstring DefaultCaptureId();

// Lists active capture endpoints. Safe to call from any COM-initialised thread.
std::vector<CaptureDevice> EnumerateCaptureDevices();

// Captures one endpoint and delivers 16 kHz mono float samples on its own thread.
// Special id "wav:<path>" plays a WAV file in real time instead (testing aid).
class AudioCapture {
public:
    using SamplesFn = std::function<void(const float* samples, size_t count)>;
    // running=true: capture started (msg = device name); running=false: stopped/failed (msg = reason)
    using StatusFn = std::function<void(bool running, const std::wstring& msg)>;

    AudioCapture() = default;
    ~AudioCapture() { Stop(); }
    AudioCapture(const AudioCapture&) = delete;
    AudioCapture& operator=(const AudioCapture&) = delete;

    // channel: -1 = mix all channels (default); 0..N-1 = use only that input channel
    void Start(const std::wstring& deviceId, int channel, SamplesFn onSamples, StatusFn onStatus);
    void Stop();
    float Level() const { return level_.load(std::memory_order_relaxed); }  // linear RMS, decaying peak
    int Channels() const { return channels_.load(std::memory_order_relaxed); }  // native channel count; 0 until known / WAV mono unknown
    std::wstring CurrentId() const;  // endpoint actually opened (resolved when "default" was requested)

private:
    void RunWasapi(std::wstring id);
    void RunWav(std::wstring path);
    void Deliver(const float* s, size_t n);

    std::thread thread_;
    HANDLE stopEvent_ = nullptr;
    SamplesFn onSamples_;
    StatusFn onStatus_;
    std::atomic<float> level_{0.0f};
    std::atomic<int> channels_{0};
    int channel_ = -1;
    mutable std::mutex idMutex_;
    std::wstring currentId_;
};
