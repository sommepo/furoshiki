// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#include "loopback_audio.h"

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <memory>
#include <QtGlobal>
#include <thread>
#include <vector>
#include "reader/core/audio_tap.h"

#ifdef _WIN32
#include <windows.h>
#include <audioclient.h>
#include <mmdeviceapi.h>
#elif defined(__linux__) && !defined(__ANDROID__)
#include <dlfcn.h>
#include <QByteArray>
#endif

namespace Home {

#ifdef _WIN32
namespace {
// The interfaces' IDs, written out so that no import library has to carry them.
const CLSID DeviceEnumerator = {0xBCDE0395, 0xE52F, 0x467C, {0x8E, 0x3D, 0xC4, 0x57, 0x92, 0x91, 0x69, 0x2E}};
const IID EnumeratorId = {0xA95664D2, 0x9614, 0x4F35, {0xA7, 0x46, 0xDE, 0x8D, 0xB6, 0x36, 0x17, 0xE6}};
const IID ClientId = {0x1CB9AD4C, 0xDBFA, 0x4c32, {0xB1, 0x78, 0xC2, 0xF5, 0x68, 0xA7, 0x03, 0xB2}};
const IID CaptureId = {0xC8ADBD64, 0xE71E, 0x48a0, {0xA4, 0xDE, 0x18, 0x5C, 0x39, 0x5C, 0xD3, 0x17}};
const GUID FloatFormat = {0x00000003, 0x0000, 0x0010, {0x80, 0x00, 0x00, 0xaa, 0x00, 0x38, 0x9b, 0x71}};

template <class T> void Release(T*& thing) {
    if (thing != nullptr) {
        thing->Release();
        thing = nullptr;
    }
}

/// What the default output plays, recorded. Made again when that output goes away or another one
/// becomes the default (headphones put in, a television taken off).
class Output {
public:
    explicit Output(IMMDeviceEnumerator* enumerator) : devices(enumerator) {}
    ~Output() {
        Close();
    }
    Output(const Output&) = delete;
    Output& operator=(const Output&) = delete;

    bool Open() {
        Close();
        if (FAILED(devices->GetDefaultAudioEndpoint(eRender, eConsole, &device)) || FAILED(device->GetId(&id)) ||
            FAILED(device->Activate(ClientId, CLSCTX_ALL, nullptr, reinterpret_cast<void**>(&client))) || FAILED(client->GetMixFormat(&format)) ||
            FAILED(client->Initialize(AUDCLNT_SHAREMODE_SHARED, AUDCLNT_STREAMFLAGS_LOOPBACK, 2'000'000, 0, format, nullptr)) ||
            FAILED(client->GetService(CaptureId, reinterpret_cast<void**>(&capture))) || FAILED(client->Start())) {
            Close();
            return false;
        }
        return true;
    }
    void Close() {
        if (client != nullptr) {
            client->Stop();
        }
        Release(capture);
        Release(client);
        Release(device);
        if (format != nullptr) {
            CoTaskMemFree(format);
            format = nullptr;
        }
        if (id != nullptr) {
            CoTaskMemFree(id);
            id = nullptr;
        }
    }
    [[nodiscard]] bool IsOpen() const {
        return capture != nullptr;
    }
    /// Whether it is still the output the computer plays through.
    [[nodiscard]] bool IsDefault() const {
        IMMDevice* now = nullptr;
        LPWSTR now_id = nullptr;
        const bool known = SUCCEEDED(devices->GetDefaultAudioEndpoint(eRender, eConsole, &now)) && SUCCEEDED(now->GetId(&now_id));
        // With no output at all the old one stays: it fails by itself when it is gone.
        const bool same = !known || id == nullptr || wcscmp(now_id, id) == 0;
        if (now_id != nullptr) {
            CoTaskMemFree(now_id);
        }
        Release(now);
        return same;
    }

    IAudioCaptureClient* capture = nullptr;
    WAVEFORMATEX* format = nullptr;

private:
    IMMDeviceEnumerator* devices;
    IMMDevice* device = nullptr;
    IAudioClient* client = nullptr;
    LPWSTR id = nullptr;
};
} // namespace
#endif

namespace {
/// As much silence as the audio history keeps.
constexpr unsigned long long MostSilence = 1ULL * Reader::AudioTap::SampleRate * Reader::AudioTap::DefaultSeconds;
} // namespace

Loopback& Loopback::Instance() {
    static Loopback one;
    return one;
}

Loopback::~Loopback() {
    Stop();
}

bool Loopback::Start() {
#if defined(_WIN32) || (defined(__linux__) && !defined(__ANDROID__))
    if (Running()) {
        return true;
    }
    Stop(); // a recording that ended by itself
    state = std::make_shared<State>();
    worker = std::thread([held = state] {
        Run(*held);
        held->running = false;
        held->ended.set_value();
    });
    return true;
#else
    return false;
#endif
}

void Loopback::Stop() {
    if (!worker.joinable()) {
        return;
    }
    state->stop = true;
#ifndef _WIN32
    // Reading waits for sound without a limit, and a sound service that broke gives none.
    if (state->ended.get_future().wait_for(std::chrono::seconds(1)) != std::future_status::ready) {
        qWarning("loopback: the sound service doesn't answer; its recording is left behind");
        worker.detach();
        state.reset();
        return;
    }
#endif
    worker.join();
    state.reset();
}

void Loopback::Run(State& state) {
#ifdef _WIN32
    CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    IMMDeviceEnumerator* devices = nullptr;
    if (FAILED(CoCreateInstance(DeviceEnumerator, nullptr, CLSCTX_ALL, EnumeratorId, reinterpret_cast<void**>(&devices)))) {
        CoUninitialize();
        return;
    }
    auto output = std::make_unique<Output>(devices);
    constexpr unsigned Rate = Reader::AudioTap::SampleRate;
    using Clock = std::chrono::steady_clock;
    bool floats = false;
    unsigned channels = 1, bits = 16;
    double step = 1, at = 0;
    std::vector<qint16> out;
    const auto start = Clock::now();
    auto look = start; // when the output is looked at next
    unsigned long long pushed = 0;
    while (!state.stop.load()) {
        if (const auto now = Clock::now(); now >= look) {
            look = now + std::chrono::seconds(1);
            if (output->IsOpen() && !output->IsDefault()) {
                qInfo("loopback: another output is the default now");
                output->Close();
            }
            if (!output->IsOpen() && output->Open()) {
                // What the output mixes at: float or 16-bit, its rate and channels.
                const WAVEFORMATEX* format = output->format;
                floats = format->wFormatTag == WAVE_FORMAT_IEEE_FLOAT;
                if (format->wFormatTag == WAVE_FORMAT_EXTENSIBLE) {
                    floats = IsEqualGUID(reinterpret_cast<const WAVEFORMATEXTENSIBLE*>(format)->SubFormat, FloatFormat);
                }
                channels = std::max<unsigned>(1, format->nChannels);
                bits = format->wBitsPerSample;
                // A plain step through the samples from the output's rate to the history's (both are
                // 48 kHz on most computers, where it passes them through).
                step = static_cast<double>(std::max<DWORD>(1, format->nSamplesPerSec)) / Rate;
                at = 0;
            }
        }
        while (output->IsOpen()) {
            UINT32 waiting = 0;
            if (FAILED(output->capture->GetNextPacketSize(&waiting))) {
                qInfo("loopback: the output is gone");
                output->Close();
                break;
            }
            if (waiting == 0) {
                break;
            }
            BYTE* data = nullptr;
            UINT32 frames = 0;
            DWORD flags = 0;
            if (FAILED(output->capture->GetBuffer(&data, &frames, &flags, nullptr, nullptr))) {
                break;
            }
            const auto sample = [&](UINT32 frame, unsigned channel) -> float {
                if ((flags & AUDCLNT_BUFFERFLAGS_SILENT) != 0) {
                    return 0;
                }
                const unsigned c = std::min(channel, channels - 1);
                if (floats && bits == 32) {
                    return reinterpret_cast<const float*>(data)[frame * channels + c];
                }
                if (bits == 16) {
                    return reinterpret_cast<const qint16*>(data)[frame * channels + c] / 32768.0f;
                }
                if (bits == 32) {
                    return reinterpret_cast<const qint32*>(data)[frame * channels + c] / 2147483648.0f;
                }
                return 0;
            };
            out.clear();
            for (; at < frames; at += step) {
                const UINT32 frame = static_cast<UINT32>(at);
                for (unsigned channel = 0; channel < 2; ++channel) {
                    const float value = std::clamp(sample(frame, channel), -1.0f, 1.0f);
                    out.push_back(static_cast<qint16>(value * 32767.0f));
                }
            }
            at -= frames;
            output->capture->ReleaseBuffer(frames);
            if (!out.empty()) {
                Reader::AudioTap::Instance().Push(out.data(), out.size() / 2);
                pushed += out.size() / 2;
            }
        }
        // Nothing plays, nothing comes: the quiet is put in, so that the history keeps time.
        const double seconds = std::chrono::duration<double>(Clock::now() - start).count();
        const auto due = static_cast<unsigned long long>(seconds * Rate);
        if (due > pushed + Rate / 25) {
            const std::vector<qint16> quiet(FillGap(pushed, due, MostSilence) * 2, 0);
            Reader::AudioTap::Instance().Push(quiet.data(), quiet.size() / 2);
        }
        Sleep(10);
    }
    output.reset();
    Release(devices);
    CoUninitialize();
#elif defined(__linux__) && !defined(__ANDROID__)
    // PulseAudio's simple API (PipeWire answers it as well): the default output's monitor, what it
    // plays, recorded as the history keeps it (16-bit stereo at its rate). Loaded when it is
    // needed, so that nothing is linked to it.
    struct SampleSpec {
        int format;
        std::uint32_t rate;
        std::uint8_t channels;
    };
    struct BufferAttr {
        std::uint32_t maxlength;
        std::uint32_t tlength;
        std::uint32_t prebuf;
        std::uint32_t minreq;
        std::uint32_t fragsize;
    };
    using New = void* (*)(const char*, const char*, int, const char*, const char*, const SampleSpec*, const void*, const BufferAttr*, int*);
    using Read = int (*)(void*, void*, std::size_t, int*);
    using Free = void (*)(void*);
    void* library = dlopen("libpulse-simple.so.0", RTLD_NOW | RTLD_LOCAL);
    if (library == nullptr && qEnvironmentVariableIsSet("READER_HOME_PULSE_LIB")) {
        const QByteArray file = qgetenv("READER_HOME_PULSE_LIB") + "/libpulse-simple.so.0";
        library = dlopen(file.constData(), RTLD_NOW | RTLD_LOCAL);
    }
    const auto open = library != nullptr ? reinterpret_cast<New>(dlsym(library, "pa_simple_new")) : nullptr;
    const auto read = library != nullptr ? reinterpret_cast<Read>(dlsym(library, "pa_simple_read")) : nullptr;
    const auto close = library != nullptr ? reinterpret_cast<Free>(dlsym(library, "pa_simple_free")) : nullptr;
    constexpr int Record = 2, Signed16 = 3; // PA_STREAM_RECORD, PA_SAMPLE_S16LE
    constexpr unsigned Rate = Reader::AudioTap::SampleRate;
    const SampleSpec spec{Signed16, Rate, 2};
    // Keep server-side monitor buffering short (20 ms) so AudioTap::Position() stays tight to real time.
    const std::uint32_t frag_bytes = static_cast<std::uint32_t>((Rate / 50) * 2 * sizeof(qint16));
    const BufferAttr attr{UINT32_MAX, UINT32_MAX, UINT32_MAX, UINT32_MAX, frag_bytes};
    int error = 0;
    const auto record = [&]() -> void* {
        return open != nullptr && read != nullptr && close != nullptr
                   ? open(nullptr, "Furoshiki", Record, "@DEFAULT_MONITOR@", "Card audio", &spec, nullptr, &attr, &error)
                   : nullptr;
    };
    void* stream = record();
    if (stream == nullptr) {
        qWarning("loopback: the computer's sound can't be recorded (%s)", library == nullptr ? "no libpulse-simple" : "no monitor of the output");
        if (library != nullptr) {
            dlclose(library);
        }
        return;
    }
    qInfo("loopback: recording what the default output plays");
    std::vector<qint16> chunk(static_cast<std::size_t>(Rate / 50) * 2); // 20 ms
    const auto start = std::chrono::steady_clock::now();
    unsigned long long pushed = 0;
    while (!state.stop.load()) {
        if (stream == nullptr) {
            // The output went away: looked for again every half second, the one that is there now.
            std::this_thread::sleep_for(std::chrono::milliseconds(500));
            stream = record();
            continue;
        }
        if (read(stream, chunk.data(), chunk.size() * sizeof(qint16), &error) < 0) {
            qInfo("loopback: the output is gone");
            close(stream);
            stream = nullptr;
            continue;
        }
        if (state.stop.load()) {
            break; // left behind meanwhile: another recording may fill the history by now
        }
        const unsigned long long frames = chunk.size() / 2;
        // An output that slept gives nothing for a while: the quiet is put in before what comes,
        // so that the history keeps time.
        const double seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
        const auto due = static_cast<unsigned long long>(seconds * Rate);
        if (due > pushed + frames + Rate / 10) {
            const std::vector<qint16> quiet(FillGap(pushed, due - frames, MostSilence) * 2, 0);
            Reader::AudioTap::Instance().Push(quiet.data(), quiet.size() / 2);
        }
        Reader::AudioTap::Instance().Push(chunk.data(), frames);
        pushed += frames;
    }
    if (stream != nullptr) {
        close(stream);
    }
    dlclose(library);
#endif
}

} // namespace Home
