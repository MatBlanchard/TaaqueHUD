#pragma once

#include "raceroom.hpp"

class LapCounters {
    struct PreviousLap {
        Seconds time;
        Splits splits;
    };

    struct PendingLap {
        PreviousLap before;
        Seconds clockAtFinish;
        Seconds confirmedTime;
        std::optional<ULONGLONG> validSince;
    };

    std::optional<std::array<int, 5>> session_;
    int validLaps_ = 0;
    int lap_ = -1, stintStart_ = 0, pitStops_ = -1;
    bool pitServiceSeen_ = false, garageSeen_ = false, lapInvalid_ = false;
    PreviousLap previous_{};
    Seconds lapClock_;
    std::optional<PendingLap> pending_;

    void restartStint(const Frame& frame) {
        stintStart_ = frame.lap;
        pitStops_ = frame.pitStops;
        pitServiceSeen_ = false;
    }

    void confirmLap(const Frame& frame, ULONGLONG now) {
        if (!pending_) return;
        auto& lap = *pending_;
        const bool newResult = frame.previousLap != lap.before.time || frame.previous != lap.before.splits;
        // Identical times can belong to different laps. The finishing clock distinguishes them.
        const bool matchesFinish = frame.previousLap && lap.clockAtFinish &&
            std::abs(*frame.previousLap - *lap.clockAtFinish) <= 0.5f;
        if (!frame.lastLapValid || !frame.previousLap || (!newResult && !matchesFinish)) {
            lap.validSince.reset();
        } else if (!lap.validSince || lap.confirmedTime != frame.previousLap) {
            lap.validSince = now;
            lap.confirmedTime = frame.previousLap;
        } else if (now - *lap.validSince >= 150) {
            ++validLaps_;
            pending_.reset();
        }
    }

public:
    void enteredGarage() { garageSeen_ = true; }

    void update(const Frame& frame, ULONGLONG now, bool restarted) {
        if (frame.lap < 0) return;

        if (session_ != frame.session) {
            *this = {};
            session_ = frame.session;
            restartStint(frame);
            if (frame.pitStops == 0) stintStart_ = 0;
            if (frame.lap > 0 && frame.lastLapValid && frame.previousLap) validLaps_ = 1;
        } else {
            const bool resumedSameLap = frame.lap == lap_ && frame.currentLap && lapClock_ &&
                *frame.currentLap >= *lapClock_ - 0.5f && !frame.beforeTimeAttackLine;
            if (restarted || frame.lap < lap_ || (garageSeen_ && frame.lap == lap_ && !resumedSameLap)) {
                restartStint(frame);
                pending_.reset();
                lapClock_.reset();
                lapInvalid_ = false;
            } else if (frame.lap > lap_) {
                const bool oneLap = frame.lap == lap_ + 1;
                pending_.reset();
                if (!oneLap || !lapInvalid_) {
                    pending_ = PendingLap{previous_, oneLap ? lapClock_ : Seconds{}, {}, {}};
                }
                lapClock_.reset();
                lapInvalid_ = false;
            }
        }
        garageSeen_ = false;

        confirmLap(frame, now);
        if (frame.pitState == 3 || (pitStops_ >= 0 && frame.pitStops > pitStops_)) pitServiceSeen_ = true;
        if (pitServiceSeen_ && frame.inPitLane != 1 && frame.pitState != 3) restartStint(frame);
        if (frame.pitStops >= 0) pitStops_ = frame.pitStops;

        if (frame.currentLap && *frame.currentLap > 0.f) lapClock_ = frame.currentLap;
        if (frame.valid) lapInvalid_ = false;
        else if (frame.lapInvalid && (lapClock_ || (frame.trackSector >= 1 && frame.trackSector <= 3))) lapInvalid_ = true;
        lap_ = frame.lap;
        previous_ = {frame.previousLap, frame.previous};
    }

    int sessionLaps() const { return lap_ >= 0 ? validLaps_ : -1; }
    int stintLaps() const { return lap_ >= 0 ? lap_ - stintStart_ : -1; }
};
