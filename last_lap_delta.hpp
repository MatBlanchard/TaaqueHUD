#pragma once

#include "raceroom.hpp"

struct LastLapComparison {
    Seconds delta, lapTime;
};

class LastLapDelta {
    struct Point {
        float progress, elapsed;
    };

    struct LapResult {
        Seconds time;
        Splits splits{};
    };

    struct PendingLap {
        std::vector<Point> trace;
        LapResult older;
        Seconds confirmedTime;
        std::optional<ULONGLONG> validSince;
        ULONGLONG crossedAt;
    };

    static constexpr float edgeTolerance = 0.03f;
    static constexpr float sampleSpacing = 0.0005f;
    std::optional<std::array<int, 5>> session_;
    int lap_ = -1, lastTick_ = -1;
    LapResult previous_;
    std::vector<Point> current_, reference_;
    Seconds referenceTime_;
    std::optional<PendingLap> pending_;
    bool incomplete_ = false, invalid_ = false;

    void startLap(const Frame& frame, ULONGLONG now) {
        pending_.reset();
        reference_.clear();
        referenceTime_.reset();
        if (frame.lap == lap_ + 1 && !incomplete_ && !invalid_ && current_.size() >= 3 &&
            current_.back().progress >= 1.f - edgeTolerance) {
            pending_ = PendingLap{std::move(current_), previous_, {}, {}, now};
        }
        current_.clear();
        incomplete_ = invalid_ = false;
        lap_ = frame.lap;
    }

    void confirmLap(const Frame& frame, ULONGLONG now) {
        if (!pending_) return;
        auto& pending = *pending_;
        if (now - pending.crossedAt > 3000) {
            pending_.reset();
            return;
        }
        const auto finishedAt = pending.trace.back().elapsed;
        const auto elapsed = frame.previousLap.value_or(0.f);
        const bool changed = frame.previousLap != pending.older.time || frame.previous != pending.older.splits;
        const bool nearFinish = elapsed >= finishedAt - 0.15f && elapsed <= finishedAt + 3.f;
        if (!frame.lastLapValid || !frame.previousLap || !nearFinish || (!changed && std::abs(elapsed - finishedAt) > 0.4f)) {
            pending.validSince.reset();
            return;
        }
        if (!pending.validSince || pending.confirmedTime != frame.previousLap) {
            pending.validSince = now;
            pending.confirmedTime = frame.previousLap;
            return;
        }
        if (now - *pending.validSince < 150) return;

        reference_ = std::move(pending.trace);
        // The game can publish the final timed result a frame before the progress rolls over.
        while (reference_.size() > 1 && (reference_.back().progress >= 1.f || reference_.back().elapsed > elapsed)) {
            reference_.pop_back();
        }
        reference_.push_back({1.f, elapsed});
        referenceTime_ = elapsed;
        pending_.reset();
    }

    bool record(const Frame& frame, Point point) {
        const float start = frame.sectorStarts ? (*frame.sectorStarts)[0] : 0.f;
        if (point.progress < start) return false;
        if (current_.empty()) {
            // A trace started mid-lap cannot describe the previous lap at every position.
            if (point.progress > start + edgeTolerance || point.elapsed > 5.f) return true;
            current_.push_back({start, 0.f});
        }
        const auto last = current_.back();
        if (point.progress < last.progress - edgeTolerance || point.elapsed + 0.5f < last.elapsed) {
            // Progress may wrap before the lap counter is published by shared memory.
            if (last.progress >= 1.f - edgeTolerance && point.progress <= start + edgeTolerance) return false;
            incomplete_ = true;
            return false;
        }
        if (point.progress > last.progress + 0.06f) incomplete_ = true;
        if (point.elapsed >= last.elapsed && point.progress > last.progress) {
            if (current_.size() > 1 && point.progress - current_[current_.size() - 2].progress <= sampleSpacing) {
                current_.back() = point;
            } else {
                current_.push_back(point);
            }
        }
        if (frame.valid) invalid_ = false;
        else if (frame.lapInvalid && point.elapsed >= 0.5f) invalid_ = true;
        return true;
    }

public:
    void reset() { *this = {}; }

    LastLapComparison update(const Frame& frame, bool keepInvalid, ULONGLONG now, Seconds timingClock = {}) {
        if (frame.lap < 0) return {};
        if (session_ != frame.session || frame.lap < lap_ ||
            (frame.simulationTicks >= 0 && frame.simulationTicks < lastTick_)) {
            reset();
            session_ = frame.session;
            lap_ = frame.lap;
        }
        if (frame.lap != lap_) startLap(frame, now);
        previous_ = {frame.previousLap, frame.previous};
        lastTick_ = frame.simulationTicks;
        confirmLap(frame, now);

        if (frame.inPitLane == 1) {
            incomplete_ = true;
            return {};
        }
        const auto clock = timingClock ? timingClock : frame.currentLap;
        if (frame.beforeTimeAttackLine || !clock || !frame.fuel.progress) return {};
        const Point current{*frame.fuel.progress, *clock};
        if (!record(frame, current) || (!keepInvalid && frame.lapInvalid) || !frame.lastLapValid ||
            !referenceTime_ || frame.previousLap != referenceTime_ || current.progress < reference_.front().progress) {
            return {};
        }
        const auto upper = std::lower_bound(reference_.begin(), reference_.end(), current.progress,
            [](const Point& point, float progress) { return point.progress < progress; });
        if (upper == reference_.end()) return {};
        float referenceElapsed = upper->elapsed;
        if (upper != reference_.begin() && upper->progress != current.progress) {
            const auto lower = upper - 1;
            const float fraction = (current.progress - lower->progress) / (upper->progress - lower->progress);
            referenceElapsed = lower->elapsed + fraction * (upper->elapsed - lower->elapsed);
        }
        return {current.elapsed - referenceElapsed, referenceTime_};
    }
};
