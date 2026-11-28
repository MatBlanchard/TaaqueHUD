#pragma once
#include "raceroom.hpp"
#include <algorithm>
#include <deque>

struct FuelRow {
    std::optional<float> remaining, perLap, lastLap, toFinish, lapsLeft, timeLeft, toAdd;
};

struct FuelDisplay {
    FuelRow fuel, energy;
    Seconds averagePace, bestPace;
};

class FuelTracker {
    struct Usage {
        std::deque<float> recent;
        std::optional<float> start, last, lastLap;

        void update(std::optional<float> amount, bool crossed, bool atLine, float refillTolerance) {
            if (!amount || (last && *amount > *last + refillTolerance)) start.reset();
            if (crossed) {
                lastLap.reset();
                if (atLine && start && amount && *start > *amount) {
                    lastLap = *start - *amount;
                    remember(recent, *lastLap);
                }
                start = atLine ? amount : std::nullopt;
            } else if (!last && atLine) {
                start = amount;
            }
            last = amount;
        }
    };

    std::optional<std::array<int, 5>> session_;
    int lap_ = -1;
    Usage fuel_, energy_;
    std::deque<float> pace_;

    static void remember(std::deque<float>& values, float value) {
        if (values.size() == 5) values.pop_front();
        values.push_back(value);
    }

    static Seconds average(const std::deque<float>& values) {
        if (values.empty()) return {};
        float sum = 0;
        for (const auto value : values) sum += value;
        return sum / static_cast<float>(values.size());
    }

    static FuelRow calculate(const Consumable& input, const Usage& measured,
                             Seconds pace, std::optional<float> distance) {
        FuelRow row{};
        row.remaining = input.remaining;
        row.perLap = average(measured.recent);
        if (!row.perLap) row.perLap = input.perLap;
        row.lastLap = measured.lastLap;
        if (!row.perLap) return row;
        if (distance) row.toFinish = *distance * *row.perLap;
        if (row.remaining) {
            row.lapsLeft = *row.remaining / *row.perLap;
            if (pace) row.timeLeft = *row.lapsLeft * *pace;
            if (row.toFinish) row.toAdd = std::max(0.f, *row.toFinish - *row.remaining);
        }
        return row;
    }

    static std::optional<float> distanceToFinish(const Frame& frame, Seconds pace) {
        const auto& data = frame.fuel;
        if (!data.race || !data.progress || frame.lap < 0) return {};
        if (data.format == 1 && data.raceLaps > 0) {
            return std::max(0.f, data.raceLaps - frame.lap - *data.progress);
        }
        if ((data.format == 0 || data.format == 2) && data.timeLeft && pace) {
            const float finishLap = std::max(1.f, std::ceil(*data.progress + *data.timeLeft / *pace));
            return finishLap - *data.progress + (data.format == 2 ? 1.f : 0.f);
        }
        return {};
    }

public:
    FuelDisplay update(const Frame& frame) {
        const bool discontinuity = session_ != frame.session || frame.lap < lap_ || frame.lap > lap_ + 1;
        if (discontinuity) {
            *this = FuelTracker{};
            session_ = frame.session;
            lap_ = frame.lap;
        }
        const bool crossed = frame.lap > lap_ && lap_ >= 0;
        const bool atLine = frame.fuel.progress && *frame.fuel.progress < 0.08f;
        if (crossed && frame.fuel.lastLapValid && frame.previousLap) remember(pace_, *frame.previousLap);
        fuel_.update(frame.fuel.fuel.remaining, crossed, atLine, 0.15f);
        energy_.update(frame.fuel.energy.remaining, crossed, atLine, 0.6f);
        lap_ = frame.lap;
        FuelDisplay display{};
        display.averagePace = average(pace_);
        display.bestPace = frame.personalBest;
        auto pace = display.averagePace ? display.averagePace : display.bestPace;
        const auto distance = distanceToFinish(frame, pace);
        display.fuel = calculate(frame.fuel.fuel, fuel_, pace, distance);
        display.energy = calculate(frame.fuel.energy, energy_, pace, distance);
        return display;
    }
};
