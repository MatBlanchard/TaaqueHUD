#pragma once

#include <windows.h>
#include <mmsystem.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <mutex>
#include <system_error>
#include <thread>

namespace radarSounds {

inline constexpr std::array names{L"Aigu bref", L"Clair", L"Très aigu", L"Montant", L"Descendant",
                                  L"Double montant", L"Double descendant", L"Double sec", L"Triple", L"Cristal",
                                  L"Aigu prolongé", L"Long montant", L"Double long", L"Triple espacé", L"Cristal long"};

namespace detail {

struct Note {
    int durationMs = 0, pauseMs = 0;
    double startHz = 0, endHz = 0, overtoneHz = 0;
};

using Pattern = std::array<Note, 3>;
inline constexpr std::array<Pattern, names.size()> patterns{{
    {{ {65, 0, 1380, 1380} }},
    {{ {55, 0, 1710, 1710} }},
    {{ {52, 0, 2250, 2250} }},
    {{ {80, 0, 1220, 2210} }},
    {{ {86, 0, 2340, 1260} }},
    {{ {40, 20, 1270, 1270}, {49, 0, 1870, 1870} }},
    {{ {46, 18, 1960, 1960}, {49, 0, 1420, 1420} }},
    {{ {31, 25, 1730, 1730}, {31, 0, 1730, 1730} }},
    {{ {30, 14, 1610, 1610}, {30, 14, 1610, 1610}, {30, 0, 1610, 1610} }},
    {{ {96, 0, 1500, 1500, 2250} }},
    {{ {235, 0, 1510, 1510} }},
    {{ {310, 0, 1200, 2250} }},
    {{ {125, 45, 1850, 1850}, {125, 0, 1450, 1450} }},
    {{ {92, 55, 1450, 1450}, {94, 55, 1700, 1700}, {114, 0, 2050, 2050} }},
    {{ {520, 0, 1450, 1450, 2180} }},
}};

inline constexpr int sampleRate = 24000;
inline constexpr int samplesPerMs = sampleRate / 1000;
inline constexpr int maxDurationMs = 520;

struct Wave {
    char riff[4] = {'R', 'I', 'F', 'F'};
    std::uint32_t riffSize = 0;
    char format[8] = {'W', 'A', 'V', 'E', 'f', 'm', 't', ' '};
    std::uint32_t formatSize = 16;
    std::uint16_t encoding = 1, channels = 1;
    std::uint32_t rate = sampleRate, bytesPerSecond = sampleRate * sizeof(std::int16_t);
    std::uint16_t blockAlign = sizeof(std::int16_t), bitsPerSample = 16;
    char data[4] = {'d', 'a', 't', 'a'};
    std::uint32_t dataSize = 0;
    std::array<std::int16_t, maxDurationMs * samplesPerMs> samples{};
};

static_assert(offsetof(Wave, samples) == 44);

constexpr bool durationFits() {
    for (const auto& pattern : patterns) {
        int duration = 0;
        for (const auto& note : pattern) duration += note.durationMs + note.pauseMs;
        if (duration > maxDurationMs) return false;
    }
    return true;
}

static_assert(durationFits());

inline Wave makeWave(const Pattern& pattern) {
    Wave wave;
    constexpr double pi = 3.14159265358979323846;
    constexpr double radiansPerHz = 2.0 * pi / sampleRate;
    constexpr int fadeSamples = 6 * samplesPerMs;
    int position = 0;
    for (const auto& note : pattern) {
        const int length = note.durationMs * samplesPerMs;
        double phase = 0.0;
        for (int i = 0; i < length; ++i) {
            const int edge = (std::min)({i, length - 1 - i, fadeSamples});
            const double envelope = 0.5 - 0.5 * std::cos(pi * edge / fadeSamples);
            const double mix = note.overtoneHz > 0.0
                ? 0.72 * std::sin(phase) + 0.28 * std::sin(radiansPerHz * note.overtoneHz * i)
                : std::sin(phase);
            wave.samples[position++] = static_cast<std::int16_t>(3000.0 * envelope * mix);
            const double frequency = note.startHz + (note.endHz - note.startHz) * i / length;
            phase += radiansPerHz * frequency;
        }
        position += note.pauseMs * samplesPerMs;
    }
    wave.dataSize = static_cast<std::uint32_t>(position * sizeof(std::int16_t));
    wave.riffSize = 36 + wave.dataSize;
    return wave;
}

inline std::size_t presetIndex(int index) {
    return index >= 0 && static_cast<std::size_t>(index) < names.size() ? static_cast<std::size_t>(index) : 0;
}

inline const auto& waveforms() {
    static const auto waves = [] {
        std::array<Wave, names.size()> generated{};
        for (std::size_t i = 0; i < generated.size(); ++i) generated[i] = makeWave(patterns[i]);
        return generated;
    }();
    return waves;
}

inline float gainForDb(float db) {
    if (!std::isfinite(db)) return 0.f;
    return std::pow(10.f, std::clamp(db, -96.f, 0.f) / 20.f);
}

inline constexpr std::size_t bufferSamples = 25 * samplesPerMs;
using Samples = std::array<std::int16_t, bufferSamples>;

class LoopPcm {
public:
    bool audible() const { return gain_ > 0.f; }

    void render(Samples& output, std::size_t preset, float targetGain) {
        // Ramp sample by sample to avoid clicks on gain changes, stopping or switching tones.
        constexpr float silentGain = 1.f / 32767.f;
        constexpr float smoothing = 0.018f;
        for (auto& sample : output) {
            if (preset_ != preset && gain_ <= silentGain && targetGain > 0.f) select(preset);
            const float target = preset_ == preset ? targetGain : 0.f;
            gain_ += (target - gain_) * smoothing;
            if (gain_ <= silentGain && target == 0.f) {
                gain_ = 0.f;
                position_ = 0;
                sample = 0;
                continue;
            }
            sample = static_cast<std::int16_t>(std::lround(wave_->samples[position_] * normalizer_ * gain_));
            if (++position_ == wave_->dataSize / sizeof(std::int16_t)) position_ = 0;
        }
    }

private:
    const Wave* wave_ = nullptr;
    std::size_t preset_ = names.size(), position_ = 0;
    float gain_ = 0.f, normalizer_ = 1.f;

    void select(std::size_t preset) {
        preset_ = preset;
        position_ = 0;
        wave_ = &waveforms()[preset];
        int peak = 1;
        for (std::size_t i = 0; i < wave_->dataSize / sizeof(std::int16_t); ++i) {
            peak = (std::max)(peak, std::abs(static_cast<int>(wave_->samples[i])));
        }
        normalizer_ = 32767.f / peak;
    }
};

class WaveOutput {
public:
    WaveOutput() = default;
    WaveOutput(const WaveOutput&) = delete;
    WaveOutput& operator=(const WaveOutput&) = delete;
    ~WaveOutput() { close(); }
    bool isOpen() const { return device_ != nullptr; }

    bool open(HANDLE completed) {
        WAVEFORMATEX format{};
        format.wFormatTag = WAVE_FORMAT_PCM;
        format.nChannels = 1;
        format.nSamplesPerSec = sampleRate;
        format.nBlockAlign = sizeof(std::int16_t);
        format.nAvgBytesPerSec = format.nSamplesPerSec * format.nBlockAlign;
        format.wBitsPerSample = 16;
        if (waveOutOpen(&device_, WAVE_MAPPER, &format, reinterpret_cast<DWORD_PTR>(completed), 0,
                        CALLBACK_EVENT) != MMSYSERR_NOERROR) {
            device_ = nullptr;
            return false;
        }
        for (auto& buffer : buffers_) {
            buffer.header = {};
            buffer.header.lpData = reinterpret_cast<LPSTR>(buffer.samples.data());
            buffer.header.dwBufferLength = static_cast<DWORD>(sizeof(buffer.samples));
            if (waveOutPrepareHeader(device_, &buffer.header, sizeof(buffer.header)) != MMSYSERR_NOERROR) {
                close();
                return false;
            }
        }
        return true;
    }

    bool fill(LoopPcm& pcm, std::size_t preset, float gain) {
        for (auto& buffer : buffers_) {
            if (buffer.header.dwFlags & WHDR_INQUEUE) continue;
            if (gain == 0.f && !pcm.audible()) break;
            pcm.render(buffer.samples, preset, gain);
            if (waveOutWrite(device_, &buffer.header, sizeof(buffer.header)) != MMSYSERR_NOERROR) return false;
        }
        return true;
    }

    bool hasPendingBuffers() const {
        return std::any_of(buffers_.begin(), buffers_.end(), [](const Buffer& buffer) {
            return (buffer.header.dwFlags & WHDR_INQUEUE) != 0;
        });
    }

    void close() {
        if (!device_) return;
        waveOutReset(device_);
        for (auto& buffer : buffers_) {
            if (buffer.header.dwFlags & WHDR_PREPARED) waveOutUnprepareHeader(device_, &buffer.header, sizeof(buffer.header));
        }
        waveOutClose(device_);
        device_ = nullptr;
    }

private:
    struct Buffer {
        Samples samples{};
        WAVEHDR header{};
    };

    HWAVEOUT device_ = nullptr;
    std::array<Buffer, 2> buffers_{};
};

} // namespace detail

inline int durationMs(int index) {
    int duration = 0;
    for (const auto& note : detail::patterns[detail::presetIndex(index)]) duration += note.durationMs + note.pauseMs;
    return duration;
}

inline void play(int index) {
    // The WAVE data must stay alive for asynchronous playback.
    PlaySoundW(reinterpret_cast<LPCWSTR>(&detail::waveforms()[detail::presetIndex(index)]), nullptr,
               SND_MEMORY | SND_ASYNC | SND_NODEFAULT | SND_NOSTOP);
}

class Loop {
public:
    ~Loop() {
        if (worker_.joinable()) {
            {
                const std::lock_guard<std::mutex> lock(mutex_);
                command_.quit = true;
            }
            SetEvent(changed_);
            worker_.join();
        }
        if (changed_) CloseHandle(changed_);
        if (completed_) CloseHandle(completed_);
    }

    void update(int index, float db) {
        const float gain = detail::gainForDb(db);
        if (gain == 0.f) {
            stop();
            return;
        }
        if (!worker_.joinable() && !start()) return;
        set(detail::presetIndex(index), gain);
    }

    void stop() { if (worker_.joinable()) set(0, 0.f); }

private:
    struct Command {
        std::size_t preset = 0;
        float gain = 0.f;
        bool quit = false;
    };

    std::mutex mutex_;
    Command command_{};
    HANDLE changed_ = nullptr, completed_ = nullptr;
    std::thread worker_;
    bool startFailed_ = false;

    bool start() {
        if (startFailed_) return false;
        changed_ = CreateEventW(nullptr, FALSE, FALSE, nullptr);
        completed_ = CreateEventW(nullptr, FALSE, FALSE, nullptr);
        if (changed_ && completed_) {
            try {
                worker_ = std::thread([this] { run(); });
                return true;
            } catch (const std::system_error&) {
            }
        }
        if (changed_) CloseHandle(changed_);
        if (completed_) CloseHandle(completed_);
        changed_ = completed_ = nullptr;
        startFailed_ = true;
        return false;
    }

    void set(std::size_t preset, float gain) {
        {
            const std::lock_guard<std::mutex> lock(mutex_);
            if (command_.preset == preset && command_.gain == gain) return;
            command_.preset = preset;
            command_.gain = gain;
        }
        SetEvent(changed_);
    }

    void run() {
        detail::WaveOutput output;
        detail::LoopPcm pcm;
        ULONGLONG retryAt = 0;
        const HANDLE events[]{changed_, completed_};
        for (;;) {
            Command desired;
            {
                const std::lock_guard<std::mutex> lock(mutex_);
                desired = command_;
            }
            if (desired.quit) return;

            const ULONGLONG now = GetTickCount64();
            if (desired.gain > 0.f && !output.isOpen() && now >= retryAt) {
                if (!output.open(completed_)) retryAt = now + 1000;
            }
            if (output.isOpen() && !output.fill(pcm, desired.preset, desired.gain)) {
                output.close();
                pcm = {};
                retryAt = now + 1000;
            } else if (output.isOpen() && desired.gain == 0.f && !pcm.audible() && !output.hasPendingBuffers()) {
                output.close();
            }
            const DWORD wait = desired.gain > 0.f && !output.isOpen() ? 1000 : INFINITE;
            if (WaitForMultipleObjects(2, events, FALSE, wait) == WAIT_FAILED) return;
        }
    }
};

} // namespace radarSounds
