#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <optional>

class ShiftAdvisor {
public:
    void reset() {
        ratios_ = {};
        power_ = {};
    }

    // Accept stable, engaged, full-throttle samples. The caller can reject braking,
    // clutch use, traction-control interventions and incoherent driven-wheel speeds.
    void observe(int gear, float engineRpm, float drivenWheelAngularSpeedRadPerSec,
                 float engineTorqueNm, float throttle) {
        if (gear < 1 || gear > gearCount || !(engineRpm >= minRpm && engineRpm < maxRpm) ||
            !std::isfinite(drivenWheelAngularSpeedRadPerSec) || !(throttle >= 0.97f && throttle <= 1.f)) {
            return;
        }

        const float wheelSpeed = std::abs(drivenWheelAngularSpeedRadPerSec);
        if (wheelSpeed < 2.f) return;
        const float engineAngularSpeed = engineRpm * radiansPerSecondPerRpm;
        const float observedRatio = engineAngularSpeed / wheelSpeed;
        if (!(observedRatio >= 0.5f && observedRatio <= 40.f)) return;

        auto& ratio = ratios_[gear - 1];
        ratio.add(observedRatio);
        if (ratio.value <= 0.f || !Ratio::matches(observedRatio, ratio.value)) return;

        const float powerWatts = engineTorqueNm * engineAngularSpeed;
        if (!std::isfinite(powerWatts) || powerWatts <= 0.f) return;
        power_[binAt(engineRpm)].add(engineRpm, powerWatts);
    }

    std::optional<float> upshiftRpm(int gear) const {
        if (gear < 1 || gear >= gearCount) return {};
        const float currentRatio = ratios_[gear - 1].value;
        const float nextRatio = ratios_[gear].value;
        if (currentRatio <= 0.f || nextRatio <= 0.f) return {};
        const float rpmRatio = nextRatio / currentRatio;
        if (!(rpmRatio >= 0.35f && rpmRatio <= 0.985f)) return {};

        // At the same driven-wheel speed, comparing engine powers is equivalent
        // to comparing wheel torques under the same drivetrain efficiency.
        constexpr float step = 100.f;
        constexpr float evidence = 0.012f;
        bool clearlyAhead = false;
        unsigned below = 0;
        std::optional<float> crossing;
        float previousAdvantage = 0.f;
        for (float rpm = minRpm; rpm < maxRpm; rpm += step) {
            const auto current = powerAt(rpm);
            const auto next = powerAt(rpm * rpmRatio);
            if (!current || !next) {
                clearlyAhead = false;
                below = 0;
                crossing.reset();
                previousAdvantage = 0.f;
                continue;
            }

            const float advantage = (*current - *next) / std::max(*current, *next);
            if (advantage > 0.f) {
                clearlyAhead = clearlyAhead || advantage >= evidence;
                below = 0;
                crossing.reset();
            } else if (clearlyAhead) {
                if (previousAdvantage > 0.f) {
                    const float fraction = previousAdvantage / (previousAdvantage - advantage);
                    crossing = rpm - step + step * fraction;
                }
                // Require two supporting points on the new side to reject a local dip.
                if (crossing && advantage <= -evidence && ++below >= 2) return crossing;
            }
            previousAdvantage = advantage;
        }
        return {};
    }

private:
    static constexpr int gearCount = 16;
    static constexpr int minRpm = 600;
    static constexpr int maxRpm = 30000;
    static constexpr int binWidth = 200;
    static constexpr float radiansPerSecondPerRpm = 0.10471975511965977f;

    template<std::size_t capacity>
    struct Window {
        std::array<float, capacity> values{};
        std::size_t size = 0;
        std::size_t next = 0;

        void add(float value) {
            values[next] = value;
            next = (next + 1) % capacity;
            if (size < capacity) ++size;
        }

        float median() const {
            auto sorted = values;
            std::sort(sorted.begin(), sorted.begin() + size);
            return (sorted[(size - 1) / 2] + sorted[size / 2]) * 0.5f;
        }
    };

    struct Ratio {
        Window<13> samples;
        float value = 0.f;

        static bool matches(float sample, float reference) {
            return std::abs(sample - reference) <= 0.015f * reference;
        }

        void add(float sample) {
            samples.add(sample);
            if (samples.size < 7) return;
            const float median = samples.median();
            const auto agreeing = static_cast<std::size_t>(std::count_if(
                samples.values.begin(), samples.values.begin() + samples.size,
                [median](float item) { return matches(item, median); }));
            if (agreeing * 4 >= samples.size * 3) value = median;
        }
    };

    struct PowerBin {
        Window<11> rpmSamples, powerSamples;
        float rpm = 0.f, watts = 0.f;

        void add(float engineRpm, float powerWatts) {
            rpmSamples.add(engineRpm);
            powerSamples.add(powerWatts);
            if (rpmSamples.size < 3) return;
            rpm = rpmSamples.median();
            watts = powerSamples.median();
        }
    };

    static std::size_t binAt(float rpm) {
        return static_cast<std::size_t>(rpm) / binWidth;
    }

    std::optional<float> powerAt(float rpm) const {
        const auto bin = binAt(rpm);
        const auto first = bin > 2 ? bin - 2 : 0;
        const auto last = std::min(bin + 2, power_.size() - 1);
        const PowerBin* lower = nullptr;
        for (auto index = first; index <= last; ++index) {
            const auto& point = power_[index];
            if (point.watts <= 0.f) continue;
            if (point.rpm == rpm) return point.watts;
            if (point.rpm < rpm) {
                lower = &point;
                continue;
            }
            if (!lower || point.rpm - lower->rpm > 2 * binWidth) return {};
            const float fraction = (rpm - lower->rpm) / (point.rpm - lower->rpm);
            return lower->watts + (point.watts - lower->watts) * fraction;
        }
        return {};
    }

    std::array<Ratio, gearCount> ratios_{};
    std::array<PowerBin, maxRpm / binWidth> power_{};
};
