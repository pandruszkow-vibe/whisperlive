// WASAPI shared-mode capture -> 16 kHz mono float.
// Preferred path: ask Windows' audio engine to convert (AUTOCONVERTPCM + SRC_DEFAULT_QUALITY).
// Fallback: capture the device mix format and downmix/resample here.
#include "capture.h"

#include <mmdeviceapi.h>
#include <audioclient.h>
#include <propsys.h>
#include <objbase.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <memory>

#ifndef AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM
#define AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM 0x80000000
#endif
#ifndef AUDCLNT_STREAMFLAGS_SRC_DEFAULT_QUALITY
#define AUDCLNT_STREAMFLAGS_SRC_DEFAULT_QUALITY 0x08000000
#endif

namespace {

// Own GUID definitions: identical on MSVC and MinGW, no uuid.lib / __uuidof quirks.
const CLSID kCLSID_MMDeviceEnumerator = {0xBCDE0395, 0xE52F, 0x467C, {0x8E, 0x3D, 0xC4, 0x57, 0x92, 0x91, 0x69, 0x2E}};
const IID kIID_IMMDeviceEnumerator = {0xA95664D2, 0x9614, 0x4F35, {0xA7, 0x46, 0xDE, 0x8D, 0xB6, 0x36, 0x17, 0xE6}};
const IID kIID_IAudioClient = {0x1CB9AD4C, 0xDBFA, 0x4C32, {0xB1, 0x78, 0xC2, 0xF5, 0x68, 0xA7, 0x03, 0xB2}};
const IID kIID_IAudioCaptureClient = {0xC8ADBD64, 0xE71E, 0x48A0, {0xA4, 0xDE, 0x18, 0x5C, 0x39, 0x5C, 0xD3, 0x17}};
const PROPERTYKEY kPKEY_FriendlyName = {{0xA45C254E, 0xDF1C, 0x4EFD, {0x80, 0x20, 0x67, 0xD1, 0x46, 0xA8, 0x50, 0xE0}}, 14};
const GUID kSubFloat = {0x00000003, 0x0000, 0x0010, {0x80, 0x00, 0x00, 0xAA, 0x00, 0x38, 0x9B, 0x71}};

constexpr int kRate = 16000;

template <class T>
struct Com {
    T* p = nullptr;
    Com() = default;
    Com(const Com&) = delete;
    Com& operator=(const Com&) = delete;
    ~Com() { Reset(); }
    void Reset() {
        if (p) p->Release();
        p = nullptr;
    }
    T* operator->() const { return p; }
    T** Put() {
        Reset();
        return &p;
    }
    void** PutVoid() { return reinterpret_cast<void**>(Put()); }
};

std::wstring HrText(const wchar_t* what, HRESULT hr) {
    wchar_t buf[160];
    swprintf(buf, 160, L"%ls failed (0x%08lX)", what, static_cast<unsigned long>(hr));
    return buf;
}

std::wstring FriendlyName(IMMDevice* dev) {
    std::wstring name;
    Com<IPropertyStore> props;
    if (SUCCEEDED(dev->OpenPropertyStore(STGM_READ, props.Put()))) {
        PROPVARIANT v;
        PropVariantInit(&v);
        if (SUCCEEDED(props->GetValue(kPKEY_FriendlyName, &v)) && v.vt == VT_LPWSTR && v.pwszVal) name = v.pwszVal;
        PropVariantClear(&v);
    }
    return name.empty() ? L"(unnamed device)" : name;
}

// Biquad low-pass (RBJ cookbook), used only on the fallback path.
struct Biquad {
    double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0, z1 = 0, z2 = 0;
    void LowPass(double fs, double fc, double q) {
        double w0 = 2 * 3.14159265358979 * fc / fs, c = std::cos(w0), al = std::sin(w0) / (2 * q), a0 = 1 + al;
        b0 = (1 - c) / 2 / a0;
        b1 = (1 - c) / a0;
        b2 = b0;
        a1 = -2 * c / a0;
        a2 = (1 - al) / a0;
    }
    float Run(float x) {
        double y = b0 * x + z1;
        z1 = b1 * x - a1 * y + z2;
        z2 = b2 * x - a2 * y;
        return float(y);
    }
};

// Interleaved PCM/float of any common layout -> 16 kHz mono float.
class Converter {
public:
    // select: -1 = average all channels; 0..N-1 = take only that channel (out of range -> average)
    bool Configure(const WAVEFORMATEX* wf, int select = -1) {
        channels_ = wf->nChannels;
        select_ = (select >= 0 && select < channels_) ? select : -1;
        rate_ = int(wf->nSamplesPerSec);
        if (channels_ < 1 || rate_ < 1000 || wf->nBlockAlign == 0) return false;
        bytesPerSample_ = wf->nBlockAlign / channels_;
        isFloat_ = wf->wFormatTag == WAVE_FORMAT_IEEE_FLOAT;
        if (wf->wFormatTag == WAVE_FORMAT_EXTENSIBLE && wf->cbSize >= 22) {
            auto* ext = reinterpret_cast<const WAVEFORMATEXTENSIBLE*>(wf);
            isFloat_ = IsEqualGUID(ext->SubFormat, kSubFloat) != 0;
        }
        if (isFloat_ && bytesPerSample_ != 4) return false;
        if (!isFloat_ && bytesPerSample_ != 2 && bytesPerSample_ != 3 && bytesPerSample_ != 4) return false;
        step_ = double(rate_) / kRate;
        t_ = 0;
        prev_ = 0;
        if (rate_ > kRate) {  // 4th-order Butterworth at 7 kHz before decimation
            lp1_.LowPass(rate_, 7000, 0.5412);
            lp2_.LowPass(rate_, 7000, 1.3066);
            filter_ = true;
        }
        return true;
    }
    void Process(const BYTE* data, size_t frames, std::vector<float>& out) {
        for (size_t f = 0; f < frames; ++f) {
            float x;
            if (select_ >= 0) {
                x = Sample(data + (f * channels_ + select_) * bytesPerSample_);
            } else {
                float sum = 0;
                for (int c = 0; c < channels_; ++c) sum += Sample(data + (f * channels_ + c) * bytesPerSample_);
                x = sum / std::sqrt(float(channels_));  // power-preserving: one live channel of 16 isn't -24 dB
            }
            if (filter_) x = lp2_.Run(lp1_.Run(x));
            // linear interpolation between prev_ and x
            while (t_ <= 1.0) {
                out.push_back(float(prev_ + (x - prev_) * t_));
                t_ += step_;
            }
            t_ -= 1.0;
            prev_ = x;
        }
    }

private:
    float Sample(const BYTE* p) const {
        if (isFloat_) {
            float v;
            memcpy(&v, p, 4);
            return v;
        }
        switch (bytesPerSample_) {
            case 2: {
                int16_t v;
                memcpy(&v, p, 2);
                return v / 32768.0f;
            }
            case 3: {
                int32_t v = (int32_t(p[0]) << 8) | (int32_t(p[1]) << 16) | (int32_t(p[2]) << 24);
                return float(v / 2147483648.0);
            }
            default: {
                int32_t v;
                memcpy(&v, p, 4);
                return float(v / 2147483648.0);
            }
        }
    }
public:
    size_t BlockAlign() const { return size_t(bytesPerSample_) * channels_; }

private:
    int channels_ = 1, select_ = -1, rate_ = kRate, bytesPerSample_ = 4;
    bool isFloat_ = true, filter_ = false;
    double step_ = 1, t_ = 0;
    float prev_ = 0;
    Biquad lp1_, lp2_;
};

}  // namespace

std::wstring DefaultCaptureId() {
    std::wstring out;
    Com<IMMDeviceEnumerator> en;
    if (FAILED(CoCreateInstance(kCLSID_MMDeviceEnumerator, nullptr, CLSCTX_ALL, kIID_IMMDeviceEnumerator, en.PutVoid())))
        return out;
    Com<IMMDevice> def;
    if (SUCCEEDED(en->GetDefaultAudioEndpoint(eCapture, eConsole, def.Put()))) {
        LPWSTR id = nullptr;
        if (SUCCEEDED(def->GetId(&id)) && id) {
            out = id;
            CoTaskMemFree(id);
        }
    }
    return out;
}

std::wstring AudioCapture::CurrentId() const {
    std::lock_guard<std::mutex> lk(idMutex_);
    return currentId_;
}

std::vector<CaptureDevice> EnumerateCaptureDevices() {
    std::vector<CaptureDevice> out;
    Com<IMMDeviceEnumerator> en;
    if (FAILED(CoCreateInstance(kCLSID_MMDeviceEnumerator, nullptr, CLSCTX_ALL, kIID_IMMDeviceEnumerator, en.PutVoid())))
        return out;
    std::wstring defId;
    {
        Com<IMMDevice> def;
        if (SUCCEEDED(en->GetDefaultAudioEndpoint(eCapture, eConsole, def.Put()))) {
            LPWSTR id = nullptr;
            if (SUCCEEDED(def->GetId(&id)) && id) {
                defId = id;
                CoTaskMemFree(id);
            }
        }
    }
    Com<IMMDeviceCollection> col;
    if (FAILED(en->EnumAudioEndpoints(eCapture, DEVICE_STATE_ACTIVE, col.Put()))) return out;
    UINT n = 0;
    col->GetCount(&n);
    for (UINT i = 0; i < n; ++i) {
        Com<IMMDevice> dev;
        if (FAILED(col->Item(i, dev.Put()))) continue;
        LPWSTR id = nullptr;
        if (FAILED(dev->GetId(&id)) || !id) continue;
        CaptureDevice d;
        d.id = id;
        CoTaskMemFree(id);
        d.name = FriendlyName(dev.p);
        d.isDefault = d.id == defId;
        out.push_back(std::move(d));
    }
    std::sort(out.begin(), out.end(), [](const CaptureDevice& a, const CaptureDevice& b) { return a.name < b.name; });
    return out;
}

void AudioCapture::Start(const std::wstring& deviceId, int channel, SamplesFn onSamples, StatusFn onStatus) {
    Stop();
    onSamples_ = std::move(onSamples);
    onStatus_ = std::move(onStatus);
    level_ = 0;
    channels_ = 0;
    channel_ = channel < 0 ? -1 : channel;
    {
        std::lock_guard<std::mutex> lk(idMutex_);
        currentId_ = deviceId;
    }
    stopEvent_ = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    if (deviceId.rfind(L"wav:", 0) == 0)
        thread_ = std::thread(&AudioCapture::RunWav, this, deviceId.substr(4));
    else
        thread_ = std::thread(&AudioCapture::RunWasapi, this, deviceId);
}

void AudioCapture::Stop() {
    if (thread_.joinable()) {
        SetEvent(stopEvent_);
        thread_.join();
    }
    if (stopEvent_) {
        CloseHandle(stopEvent_);
        stopEvent_ = nullptr;
    }
    level_ = 0;
}

void AudioCapture::Deliver(const float* s, size_t n) {
    if (!n) return;
    double acc = 0;
    for (size_t i = 0; i < n; ++i) acc += double(s[i]) * s[i];
    float rms = float(std::sqrt(acc / n));
    float decayed = level_.load(std::memory_order_relaxed) * std::exp(-float(n) / (0.25f * kRate));
    level_.store(std::max(rms, decayed), std::memory_order_relaxed);
    if (onSamples_) onSamples_(s, n);
}

void AudioCapture::RunWasapi(std::wstring id) {
    HRESULT hr = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    bool comInit = SUCCEEDED(hr);
    HANDLE audioEvent = nullptr;
    std::wstring failure;
    std::wstring name;
    {
        Com<IMMDeviceEnumerator> en;
        Com<IMMDevice> dev;
        Com<IAudioClient> client;
        Com<IAudioCaptureClient> cap;
        Converter conv;
        bool direct = false;
        std::unique_ptr<WAVEFORMATEX, void (*)(WAVEFORMATEX*)> mix(nullptr, [](WAVEFORMATEX* p) { CoTaskMemFree(p); });
        const int want_ch = channel_;
        bool select = false;

        do {
            hr = CoCreateInstance(kCLSID_MMDeviceEnumerator, nullptr, CLSCTX_ALL, kIID_IMMDeviceEnumerator, en.PutVoid());
            if (FAILED(hr)) { failure = HrText(L"Audio device enumerator", hr); break; }
            hr = id.empty() ? en->GetDefaultAudioEndpoint(eCapture, eConsole, dev.Put()) : en->GetDevice(id.c_str(), dev.Put());
            if (FAILED(hr)) {
                failure = id.empty() ? L"No default microphone" : L"Selected microphone not found — retrying";
                break;
            }
            name = FriendlyName(dev.p);
            {
                LPWSTR did = nullptr;
                if (SUCCEEDED(dev->GetId(&did)) && did) {
                    std::lock_guard<std::mutex> lk(idMutex_);
                    currentId_ = did;
                    CoTaskMemFree(did);
                }
            }

            const REFERENCE_TIME bufferDuration = 2000000;  // 200 ms
            hr = dev->Activate(kIID_IAudioClient, CLSCTX_ALL, nullptr, client.PutVoid());
            if (FAILED(hr)) { failure = HrText(L"Activate", hr); break; }
            {
                // Learn the native channel count (valid before Initialize on the same client).
                WAVEFORMATEX* m = nullptr;
                hr = client->GetMixFormat(&m);
                mix.reset(m);
                if (FAILED(hr) || !m) { failure = HrText(L"GetMixFormat", hr); break; }
                channels_ = m->nChannels;
                select = want_ch >= 0 && want_ch < int(m->nChannels);
                if (want_ch >= 0 && !select) {
                    // Don't silently put the wrong source on air: fail visibly instead of mixing.
                    failure = L"Channel " + std::to_wstring(want_ch + 1) + L" not on " + name + L" (has " +
                              std::to_wstring(m->nChannels) + L")";
                    break;
                }
                if (select) name += L" \u00B7 ch " + std::to_wstring(want_ch + 1);
            }
            if (!select) {
                WAVEFORMATEX want{};
                want.wFormatTag = WAVE_FORMAT_IEEE_FLOAT;
                want.nChannels = 1;
                want.nSamplesPerSec = kRate;
                want.wBitsPerSample = 32;
                want.nBlockAlign = 4;
                want.nAvgBytesPerSec = kRate * 4;
                hr = client->Initialize(AUDCLNT_SHAREMODE_SHARED,
                                        AUDCLNT_STREAMFLAGS_EVENTCALLBACK | AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM |
                                            AUDCLNT_STREAMFLAGS_SRC_DEFAULT_QUALITY,
                                        bufferDuration, 0, &want, nullptr);
                direct = SUCCEEDED(hr);
            }
            if (!direct) {
                // Native mix format, convert (and optionally channel-select) ourselves. A failed
                // Initialize leaves the client unusable, so activate a fresh one.
                if (!select) {
                    hr = dev->Activate(kIID_IAudioClient, CLSCTX_ALL, nullptr, client.PutVoid());
                    if (FAILED(hr)) { failure = HrText(L"Activate", hr); break; }
                }
                bool ok = conv.Configure(mix.get(), select ? want_ch : -1);
                hr = ok ? client->Initialize(AUDCLNT_SHAREMODE_SHARED, AUDCLNT_STREAMFLAGS_EVENTCALLBACK, bufferDuration, 0, mix.get(), nullptr)
                        : E_FAIL;
                if (!ok) { failure = L"Unsupported device sample format"; break; }
                if (FAILED(hr)) { failure = HrText(L"Initialize", hr); break; }
            }
            audioEvent = CreateEventW(nullptr, FALSE, FALSE, nullptr);
            hr = client->SetEventHandle(audioEvent);
            if (FAILED(hr)) { failure = HrText(L"SetEventHandle", hr); break; }
            hr = client->GetService(kIID_IAudioCaptureClient, cap.PutVoid());
            if (FAILED(hr)) { failure = HrText(L"GetService", hr); break; }
            hr = client->Start();
            if (FAILED(hr)) { failure = HrText(L"Start", hr); break; }
        } while (false);

        if (failure.empty()) {
            if (onStatus_) onStatus_(true, name);
            std::vector<float> buf;
            HANDLE waits[2] = {stopEvent_, audioEvent};
            ULONGLONG lastPacket = GetTickCount64();
            for (;;) {
                DWORD w = WaitForMultipleObjects(2, waits, FALSE, 1000);
                if (w == WAIT_OBJECT_0) break;
                // A shared-mode stream delivers packets continuously (silence included); none for
                // 4 s means the driver stalled (seen with some USB/Dante drivers) -> fail and retry.
                if (GetTickCount64() - lastPacket > 4000) {
                    failure = L"No audio from device (stalled) — retrying";
                    break;
                }
                if (w != WAIT_OBJECT_0 + 1 && w != WAIT_TIMEOUT) {
                    failure = L"Audio wait failed";
                    break;
                }
                bool broken = false;
                for (;;) {
                    UINT32 packet = 0;
                    hr = cap->GetNextPacketSize(&packet);
                    if (FAILED(hr)) { broken = true; break; }
                    if (packet == 0) break;
                    lastPacket = GetTickCount64();
                    BYTE* data = nullptr;
                    UINT32 frames = 0;
                    DWORD flags = 0;
                    hr = cap->GetBuffer(&data, &frames, &flags, nullptr, nullptr);
                    if (FAILED(hr)) { broken = true; break; }
                    buf.clear();
                    if (direct) {
                        if (flags & AUDCLNT_BUFFERFLAGS_SILENT) buf.assign(frames, 0.0f);
                        else buf.assign(reinterpret_cast<const float*>(data), reinterpret_cast<const float*>(data) + frames);
                    } else if (flags & AUDCLNT_BUFFERFLAGS_SILENT) {
                        std::vector<BYTE> zeros(size_t(frames) * conv.BlockAlign(), 0);
                        conv.Process(zeros.data(), frames, buf);
                    } else {
                        conv.Process(data, frames, buf);
                    }
                    cap->ReleaseBuffer(frames);
                    Deliver(buf.data(), buf.size());
                }
                if (broken) {
                    failure = hr == AUDCLNT_E_DEVICE_INVALIDATED ? L"Microphone disconnected — retrying"
                                                                  : HrText(L"Capture", hr);
                    break;
                }
            }
            client->Stop();
        }
    }
    if (audioEvent) CloseHandle(audioEvent);
    if (onStatus_) onStatus_(false, failure.empty() ? L"Microphone stopped" : failure);
    if (comInit) CoUninitialize();
}

// Test/demo source: plays a RIFF WAV (PCM 16/24/32 or float) in real time, then silence.
void AudioCapture::RunWav(std::wstring path) {
    std::wstring failure;
    std::vector<BYTE> file;
    HANDLE f = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
    if (f != INVALID_HANDLE_VALUE) {
        LARGE_INTEGER sz;
        if (GetFileSizeEx(f, &sz) && sz.QuadPart < (1LL << 31)) {
            file.resize(size_t(sz.QuadPart));
            DWORD rd = 0;
            if (!ReadFile(f, file.data(), DWORD(file.size()), &rd, nullptr) || rd != file.size()) file.clear();
        }
        CloseHandle(f);
    }
    const BYTE* fmt = nullptr;
    size_t fmtLen = 0;
    const BYTE* data = nullptr;
    size_t dataLen = 0;
    if (file.size() > 12 && !memcmp(file.data(), "RIFF", 4) && !memcmp(file.data() + 8, "WAVE", 4)) {
        size_t p = 12;
        while (p + 8 <= file.size()) {
            uint32_t len;
            memcpy(&len, file.data() + p + 4, 4);
            const BYTE* body = file.data() + p + 8;
            size_t avail = std::min<size_t>(len, file.size() - p - 8);
            if (!memcmp(file.data() + p, "fmt ", 4)) { fmt = body; fmtLen = avail; }
            if (!memcmp(file.data() + p, "data", 4)) { data = body; dataLen = avail; }
            p += 8 + size_t(len) + (len & 1);
        }
    }
    Converter conv;
    std::vector<BYTE> fmtCopy;
    if (fmt && fmtLen >= 16) {
        fmtCopy.assign(fmt, fmt + fmtLen);
        fmtCopy.resize(std::max<size_t>(fmtLen, sizeof(WAVEFORMATEXTENSIBLE)), 0);
        auto* wf = reinterpret_cast<WAVEFORMATEX*>(fmtCopy.data());
        if (fmtLen < 18) wf->cbSize = 0;
        if (!data || !conv.Configure(wf, channel_)) failure = L"Unsupported WAV format";
    } else {
        failure = L"Cannot read WAV file";
    }
    if (!failure.empty()) {
        if (onStatus_) onStatus_(false, failure);
        return;
    }
    auto* wf = reinterpret_cast<WAVEFORMATEX*>(fmtCopy.data());
    channels_ = wf->nChannels;
    size_t frames = dataLen / wf->nBlockAlign;
    size_t chunk = wf->nSamplesPerSec / 10;  // 100 ms
    size_t slash = path.find_last_of(L"\\/");
    std::wstring wname = L"WAV: " + (slash == std::wstring::npos ? path : path.substr(slash + 1));
    if (channel_ >= 0 && channel_ < int(wf->nChannels)) wname += L" \u00B7 ch " + std::to_wstring(channel_ + 1);
    else if (channel_ >= 0) wname += L" \u00B7 ch " + std::to_wstring(channel_ + 1) + L" n/a, using mix";
    if (onStatus_) onStatus_(true, wname);
    std::vector<float> buf;
    size_t pos = 0;
    while (WaitForSingleObject(stopEvent_, 100) == WAIT_TIMEOUT) {
        buf.clear();
        if (pos < frames) {
            size_t n = std::min(chunk, frames - pos);
            conv.Process(data + pos * wf->nBlockAlign, n, buf);
            pos += n;
        } else {
            buf.assign(kRate / 10, 0.0f);
        }
        Deliver(buf.data(), buf.size());
    }
    if (onStatus_) onStatus_(false, L"WAV playback stopped");
}
