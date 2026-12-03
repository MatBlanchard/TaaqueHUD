#pragma once

#include "raceroom.hpp"

struct LastLapComparison {
    Seconds delta, lapTime;
    bool estimated = false;
};

class LastLapDelta {
    struct Point {
        float progress, elapsed;
    };

    struct LapResult {
        Seconds time;
        Splits splits{};

        bool operator==(const LapResult& other) const { return time == other.time && splits == other.splits; }
    };

    struct PendingLap {
        std::vector<Point> trace;
        LapResult older;
        std::optional<LapResult> confirmed;
        ULONGLONG validSince = 0, crossedAt;
    };

    static constexpr float edgeTolerance = 0.03f;
    static constexpr float sampleSpacing = 0.0005f;
    std::optional<std::array<int, 5>> session_;
    int lap_ = -1, lastTick_ = -1;
    LapResult previousBeforeFinish_;
    std::vector<Point> current_, reference_;
    LapResult referenceResult_;
    std::optional<PendingLap> pending_;
    bool incomplete_ = false, invalid_ = false, sawValid_ = false;

    void startLap(const Frame& frame, ULONGLONG now) {
        pending_.reset();
        const bool observedFinish = frame.lap == lap_ + 1;
        if (frame.lap > lap_ && (!observedFinish || !invalid_)) {
            if (!observedFinish || incomplete_ || current_.size() < 3 || current_.back().progress < 1.f - edgeTolerance) {
                current_.clear();
            }
            pending_ = PendingLap{std::move(current_), previousBeforeFinish_, {}, {}, now};
        }
        current_.clear();
        incomplete_ = invalid_ = sawValid_ = false;
        lap_ = frame.lap;
        previousBeforeFinish_ = {frame.previousLap, frame.previous};
    }

    static std::optional<LapResult> validResult(const Frame& frame) {
        if (!frame.lastLapValid || !frame.previousLap) return std::nullopt;
        const auto& [first, second, third] = frame.previous;
        if (first && second && third && std::abs(*first + *second + *third - *frame.previousLap) > 0.05f) {
            return std::nullopt;
        }
        return LapResult{frame.previousLap, frame.previous};
    }

    void confirmLap(const Frame& frame, ULONGLONG now) {
        if (!pending_) return;
        auto& pending = *pending_;
        if (now - pending.crossedAt > 3000) {
            pending_.reset();
            return;
        }
        const auto result = validResult(frame);
        if (!result || *result == pending.older) {
            pending.confirmed.reset();
            return;
        }
        if (!pending.confirmed || !(*pending.confirmed == *result)) {
            pending.validSince = now;
            pending.confirmed = result;
            return;
        }
        if (now - pending.validSince < 150) return;

        referenceResult_ = *result;
        reference_.clear();
        const auto elapsed = *referenceResult_.time;
        if (!pending.trace.empty()) {
            const auto finish = pending.trace.back().elapsed;
            if (elapsed >= finish - 0.15f && elapsed <= finish + 3.f) {
                reference_ = std::move(pending.trace);
                // The final timed result can reach shared memory before the track position rolls over.
                while (reference_.size() > 1 && (reference_.back().progress >= 1.f || reference_.back().elapsed > elapsed)) {
                    reference_.pop_back();
                }
                reference_.push_back({1.f, elapsed});
            }
        }
        pending_.reset();
    }

    template <class Points>
    static Seconds interpolate(const Points& reference, float progress) {
        if (progress < reference.front().progress) return {};
        const auto upper = std::lower_bound(reference.begin(), reference.end(), progress,
            [](const Point& point, float position) { return point.progress < position; });
        if (upper == reference.end()) return {};
        if (upper == reference.begin() || upper->progress == progress) return upper->elapsed;
        const auto lower = upper - 1;
        const float fraction = (progress - lower->progress) / (upper->progress - lower->progress);
        return lower->elapsed + fraction * (upper->elapsed - lower->elapsed);
    }

    Seconds referenceAt(const Frame& frame, float progress) const {
        if (!reference_.empty()) return interpolate(reference_, progress);
        const auto& [first, second, third] = referenceResult_.splits;
        if (!referenceResult_.time || !first || !second || !third || !frame.sectorStarts) return {};
        const auto& [start, secondStart, thirdStart] = *frame.sectorStarts;
        const std::array<Point, 4> sectors{{{start, 0.f}, {secondStart, *first},
                                            {thirdStart, *first + *second}, {1.f, *referenceResult_.time}}};
        return interpolate(sectors, progress);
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
        if (frame.lapInvalid && (sawValid_ || point.elapsed >= 0.5f)) invalid_ = true;
        sawValid_ = sawValid_ || frame.valid;
        return true;
    }

public:
    void reset() { *this = {}; }

    void restartLap() {
        lap_ = lastTick_ = -1;
        current_.clear();
        pending_.reset();
        incomplete_ = invalid_ = sawValid_ = false;
    }

    LastLapComparison update(const Frame& frame, bool keepInvalid, ULONGLONG now, Seconds timingClock = {}) {
        if (frame.lap < 0) return {};
        if (session_ != frame.session) {
            reset();
            session_ = frame.session;
        } else if (frame.lap < lap_ || (frame.simulationTicks >= 0 && frame.simulationTicks < lastTick_)) {
            restartLap();
        }
        if (lap_ < 0) {
            lap_ = frame.lap;
            previousBeforeFinish_ = {frame.previousLap, frame.previous};
            if (lap_ > 0 && !referenceResult_.time) {
                if (const auto result = validResult(frame)) referenceResult_ = *result;
            }
        }
        if (frame.lap != lap_) startLap(frame, now);
        if (frame.simulationTicks >= 0) lastTick_ = frame.simulationTicks;
        confirmLap(frame, now);

        if (frame.inPitLane == 1) {
            incomplete_ = true;
            return {};
        }
        const auto clock = timingClock ? timingClock : frame.currentLap;
        if (frame.beforeTimeAttackLine || !clock || !frame.fuel.progress) return {};
        const Point current{*frame.fuel.progress, *clock};
        // The previous-lap fields may advance just before the completed-lap counter does.
        if (current.progress < 1.f - edgeTolerance) previousBeforeFinish_ = {frame.previousLap, frame.previous};
        if (!record(frame, current) || (!keepInvalid && frame.lapInvalid)) return {{}, referenceResult_.time};
        if (const auto elapsed = referenceAt(frame, current.progress)) {
            return {current.elapsed - *elapsed, referenceResult_.time, reference_.empty()};
        }
        return {{}, referenceResult_.time};
    }
};
