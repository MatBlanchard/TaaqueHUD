#pragma once

#include "raceroom.hpp"

struct LapPoint {
    float progress, elapsed;
};

struct LapReference {
    Seconds time;
    Splits splits{};
    std::vector<LapPoint> trace;
};

struct LastLapComparison {
    Seconds delta, lapTime;
    bool estimated = false;
};

namespace lapReferenceDetail {

inline bool beforeLapStart(const Frame& frame, Seconds timingClock) {
    // RaceRoom can report sector zero late in a timed lap. An active clock distinguishes it from the run-up.
    return frame.beforeTimeAttackLine && timingClock.value_or(0.f) <= 0.f;
}

inline std::optional<LapPoint> activePoint(const Frame& frame, Seconds timingClock) {
    const auto clock = timingClock ? timingClock : frame.currentLap;
    if (frame.lap < 0 || frame.inPitLane == 1 || beforeLapStart(frame, timingClock) || !clock || !frame.fuel.progress) return {};
    return LapPoint{*frame.fuel.progress, *clock};
}

template <class Points>
Seconds interpolate(const Points& reference, float progress) {
    if (progress < reference.front().progress) return {};
    const auto upper = std::lower_bound(reference.begin(), reference.end(), progress,
        [](const LapPoint& point, float position) { return point.progress < position; });
    if (upper == reference.end()) return {};
    if (upper == reference.begin() || upper->progress == progress) return upper->elapsed;
    const auto lower = upper - 1;
    const float fraction = (progress - lower->progress) / (upper->progress - lower->progress);
    return lower->elapsed + fraction * (upper->elapsed - lower->elapsed);
}

inline Seconds referenceAt(const LapReference& reference, const Frame& frame, float progress) {
    if (!reference.trace.empty()) return interpolate(reference.trace, progress);
    const auto& [first, second, third] = reference.splits;
    if (!first || !second || !third || !frame.sectorStarts) return {};
    const auto& [start, secondStart, thirdStart] = *frame.sectorStarts;
    const std::array<LapPoint, 4> sectors{{{start, 0.f}, {secondStart, *first},
                                          {thirdStart, *first + *second}, {1.f, *reference.time}}};
    return interpolate(sectors, progress);
}

inline LastLapComparison compareAt(const LapReference& reference, const Frame& frame, LapPoint current, bool keepInvalid) {
    if (!reference.time) return {};
    if (keepInvalid || !frame.lapInvalid) {
        if (const auto elapsed = referenceAt(reference, frame, current.progress)) {
            return {current.elapsed - *elapsed, reference.time, reference.trace.empty()};
        }
    }
    return {{}, reference.time};
}

} // namespace lapReferenceDetail

inline LastLapComparison compareLapReference(const LapReference& reference, const Frame& frame, bool keepInvalid,
                                             Seconds timingClock = {}) {
    const auto current = lapReferenceDetail::activePoint(frame, timingClock);
    return current ? lapReferenceDetail::compareAt(reference, frame, *current, keepInvalid) : LastLapComparison{};
}

class LastLapDelta {
    struct LapResult {
        Seconds time;
        Splits splits{};

        bool operator==(const LapResult& other) const { return time == other.time && splits == other.splits; }
    };

    struct PendingLap {
        std::vector<LapPoint> trace;
        LapResult older;
        std::optional<LapResult> confirmed;
        ULONGLONG validSince = 0, crossedAt;
        bool observedFinish;
    };

    static constexpr float edgeTolerance = 0.03f;
    static constexpr float sampleSpacing = 0.0005f;
    std::optional<std::array<int, 5>> session_;
    int modelId_ = -1, lap_ = -1, lastTick_ = -1;
    LapResult previousBeforeFinish_;
    std::vector<LapPoint> current_;
    LapReference reference_;
    std::optional<PendingLap> pending_;
    bool incomplete_ = false, invalid_ = false, sawValid_ = false;
    bool referenceConfirmed_ = false;

    void startLap(const Frame& frame, ULONGLONG now) {
        pending_.reset();
        const bool observedFinish = frame.lap == lap_ + 1;
        if (frame.lap > lap_ && (!observedFinish || !invalid_)) {
            if (!observedFinish || incomplete_ || current_.size() < 3 || current_.back().progress < 1.f - edgeTolerance) {
                current_.clear();
            }
            pending_ = PendingLap{std::move(current_), previousBeforeFinish_, {}, {}, now, observedFinish};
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

        reference_.time = result->time;
        reference_.splits = result->splits;
        reference_.trace.clear();
        referenceConfirmed_ = pending.observedFinish;
        const auto elapsed = *result->time;
        if (!pending.trace.empty()) {
            const auto finish = pending.trace.back().elapsed;
            if (elapsed >= finish - 0.15f && elapsed <= finish + 3.f) {
                // The final timed result can reach shared memory before the track position rolls over.
                auto& trace = pending.trace;
                while (trace.size() > 1 && (trace.back().progress >= 1.f || trace.back().elapsed > elapsed)) {
                    trace.pop_back();
                }
                if (trace.size() >= 3 && trace.back().progress >= 1.f - edgeTolerance) {
                    trace.push_back({1.f, elapsed});
                    reference_.trace = std::move(trace);
                }
            }
        }
        pending_.reset();
    }

    bool record(const Frame& frame, LapPoint point) {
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
    const LapReference& reference() const { return reference_; }
    Seconds referenceTime(const Frame& frame) const {
        return session_ == frame.session && modelId_ == frame.modelId ? reference_.time : Seconds{};
    }
    bool referenceConfirmed() const { return referenceConfirmed_; }

    void reset() { *this = {}; }

    void restartLap() {
        lap_ = lastTick_ = -1;
        current_.clear();
        pending_.reset();
        incomplete_ = invalid_ = sawValid_ = false;
    }

    LastLapComparison update(const Frame& frame, bool keepInvalid, ULONGLONG now, Seconds timingClock = {}) {
        if (frame.lap < 0) return {};
        if (session_ != frame.session || modelId_ != frame.modelId) {
            reset();
            session_ = frame.session;
            modelId_ = frame.modelId;
        } else if (frame.lap < lap_ || (frame.simulationTicks >= 0 && frame.simulationTicks < lastTick_)) {
            restartLap();
        }
        if (lap_ < 0) {
            lap_ = frame.lap;
            previousBeforeFinish_ = {frame.previousLap, frame.previous};
            if (lap_ > 0 && !reference_.time) {
                if (const auto result = validResult(frame)) reference_ = {result->time, result->splits, {}};
            }
        }
        if (frame.lap != lap_) startLap(frame, now);
        if (frame.simulationTicks >= 0) lastTick_ = frame.simulationTicks;
        confirmLap(frame, now);

        if (frame.inPitLane == 1) {
            incomplete_ = true;
            return {};
        }
        const auto current = lapReferenceDetail::activePoint(frame, timingClock);
        if (!current) return {};
        // The previous-lap fields may advance just before the completed-lap counter does.
        if (current->progress < 1.f - edgeTolerance) previousBeforeFinish_ = {frame.previousLap, frame.previous};
        if (!record(frame, *current)) return {{}, reference_.time};
        return lapReferenceDetail::compareAt(reference_, frame, *current, keepInvalid);
    }
};
