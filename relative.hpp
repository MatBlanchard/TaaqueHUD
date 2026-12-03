#pragma once

#include "raceroom.hpp"
#include <algorithm>
#include <cmath>
#include <deque>
#include <unordered_map>
#include <vector>

enum class RelativeLapStatus { Normal, LappingPlayer, LappedByPlayer };
enum class RelativeClassStatus { Same, Higher, Lower };

struct RelativeRow {
    std::wstring name;
    int position = -1, classId = -1;
    bool player = false;
    Seconds gapSeconds;
    RelativeLapStatus lapStatus = RelativeLapStatus::Normal;
    bool approximate = false;
    RelativeClassStatus classStatus = RelativeClassStatus::Same;
};

struct RelativeDisplay { std::vector<RelativeRow> rows; };

class RelativeTracker {
    static constexpr int ticksPerSecond = 400;
    static constexpr int historyTicks = 45 * ticksPerSecond;

    static double wrappedDistance(double distance, double trackLength) {
        if (distance > trackLength * 0.5) return distance - trackLength;
        if (distance < -trackLength * 0.5) return distance + trackLength;
        return distance;
    }

    struct Passage {
        double distance;
        int tick;
    };

    struct History {
        std::deque<Passage> passages;
        float lapDistance = 0.f;

        void record(float distance, float trackLength, int tick) {
            double travelled = 0.0;
            if (!passages.empty()) {
                const int ticks = tick - passages.back().tick;
                if (ticks <= 0) return;
                const double change = wrappedDistance(distance - lapDistance, trackLength);
                // Discard resets, teleports and travel in the opposite direction.
                if (ticks > ticksPerSecond || change < -1.0 || change > 5.0 + ticks * 150.0 / ticksPerSecond) {
                    passages.clear();
                } else {
                    travelled = passages.back().distance + std::max(change, 0.0);
                    if (change < 0.0) distance = lapDistance;
                }
            }
            lapDistance = distance;

            // Keep the latest endpoint with roughly one stored point every two metres.
            if (!passages.empty() && (travelled == passages.back().distance ||
                (passages.size() >= 2 && travelled - passages[passages.size() - 2].distance < 2.0))) {
                passages.back() = {travelled, tick};
            } else {
                passages.push_back({travelled, tick});
            }
            while (passages.size() >= 2 && passages[1].tick < tick - historyTicks) passages.pop_front();
        }

        Seconds gapAt(double separation, int tick) const {
            if (tick < 0 || passages.empty() || passages.back().tick != tick) return {};
            const double target = passages.back().distance - separation;
            if (target < passages.front().distance) return {};
            const auto upper = std::lower_bound(passages.begin(), passages.end(), target,
                [](const Passage& item, double position) { return item.distance < position; });
            if (upper == passages.end()) return {};
            double passageTick = upper->tick;
            if (upper->distance > target && upper != passages.begin()) {
                const auto lower = upper - 1;
                const double fraction = (target - lower->distance) / (upper->distance - lower->distance);
                passageTick = lower->tick + fraction * (upper->tick - lower->tick);
            }
            const double elapsed = tick - passageTick;
            if (elapsed > historyTicks) return {};
            return static_cast<float>(elapsed / ticksPerSecond);
        }
    };

    struct Neighbor { const RelativeDriver* driver; double distance; };

    std::unordered_map<int, History> histories_;
    std::optional<std::array<int, 5>> session_;
    float trackLength_ = 0.f;
    int lastTick_ = -1;

    static bool hasDistance(const RelativeDriver& driver, float length) {
        return driver.distance >= 0.f && driver.distance <= length;
    }

    static RelativeLapStatus lapStatus(const RelativeDriver& player, const Neighbor& neighbor,
                                       float length, bool race) {
        const auto& driver = *neighbor.driver;
        if (!race || driver.completedLaps < 0 || player.completedLaps < 0) return RelativeLapStatus::Normal;
        // A car just ahead across the timing line has the same relative lap.
        const auto wrap = std::lround((driver.distance - player.distance - neighbor.distance) / length);
        const auto laps = static_cast<long long>(driver.completedLaps) - player.completedLaps + wrap;
        if (laps > 0) return RelativeLapStatus::LappingPlayer;
        if (laps < 0) return RelativeLapStatus::LappedByPlayer;
        return RelativeLapStatus::Normal;
    }

    static Seconds estimateGap(const RelativeDriver& reference, const RelativeDriver& player,
                               const Frame& frame, double distance) {
        const auto speed = reference.speedMps;
        if (distance < 120.0 && speed && *speed >= 5.f) return static_cast<float>(distance / *speed);
        const std::array pace{reference.lastLap, player.lastLap, frame.personalBest, frame.best};
        for (const auto lap : pace) {
            if (lap && *lap > 10.f && *lap < 1800.f) {
                return static_cast<float>(distance * *lap / frame.relative.trackLength);
            }
        }
        if (speed && *speed >= 5.f) return static_cast<float>(distance / *speed);
        return {};
    }

    static RelativeClassStatus classStatus(const RelativeDriver& driver, const RelativeDriver& player) {
        const int rival = driver.classPerformanceIndex;
        const int own = player.classPerformanceIndex;
        if (driver.classId <= 0 || player.classId <= 0 || driver.classId == player.classId ||
            rival <= 0 || own <= 0 || rival == own) return RelativeClassStatus::Same;
        // A lower RaceRoom performance index means a faster class.
        return rival < own ? RelativeClassStatus::Higher : RelativeClassStatus::Lower;
    }

    RelativeRow makeRow(const Neighbor& neighbor, const RelativeDriver& player, const Frame& frame, bool ahead) const {
        const auto& driver = *neighbor.driver;
        const auto status = lapStatus(player, neighbor, frame.relative.trackLength, frame.session[3] == 2);
        const auto& reference = ahead ? driver : player;
        const double separation = std::abs(neighbor.distance);
        Seconds gap;
        if (separation == 0.0) gap = 0.f;
        else if (const auto found = histories_.find(reference.slotId); found != histories_.end()) {
            gap = found->second.gapAt(separation, frame.simulationTicks);
        }
        const bool measured = gap.has_value();
        if (!gap) gap = estimateGap(reference, player, frame, separation);
        if (!ahead && gap) *gap = -*gap;
        return {driver.name, driver.place, driver.classId, false, gap, status, !measured && gap.has_value(), classStatus(driver, player)};
    }

public:
    static constexpr int defaultRowsPerSide = 3;
    static constexpr int maxRowsPerSide = 10;

    void reset() {
        histories_.clear();
        session_.reset();
        trackLength_ = 0.f;
        lastTick_ = -1;
    }

    RelativeDisplay update(const Frame& frame, int aheadLimit = defaultRowsPerSide, int behindLimit = defaultRowsPerSide) {
        const auto& data = frame.relative;
        const float length = data.trackLength;
        if (!(length > 0.f && std::isfinite(length)) || data.playerSlotId < 0) return {};
        const auto player = std::find_if(data.drivers.begin(), data.drivers.end(), [&](const RelativeDriver& driver) {
            return driver.slotId == data.playerSlotId;
        });
        if (player == data.drivers.end()) return {};

        const int tick = frame.simulationTicks;
        if (session_ != frame.session || trackLength_ != length || tick < lastTick_) {
            reset();
            session_ = frame.session;
            trackLength_ = length;
        }
        if (tick > lastTick_) {
            for (const auto& driver : data.drivers) {
                if (!driver.inPitLane && driver.slotId >= 0 && hasDistance(driver, length)) {
                    histories_[driver.slotId].record(driver.distance, length, tick);
                } else {
                    histories_.erase(driver.slotId);
                }
            }
            for (auto item = histories_.begin(); item != histories_.end();) {
                if (item->second.passages.back().tick < tick - historyTicks) item = histories_.erase(item);
                else ++item;
            }
            lastTick_ = tick;
        }

        std::vector<Neighbor> ahead, behind;
        for (const auto& driver : data.drivers) {
            if (!hasDistance(*player, length)) break;
            if (driver.slotId == player->slotId || driver.slotId < 0 || driver.inPitLane || !hasDistance(driver, length)) continue;
            const double distance = wrappedDistance(driver.distance - player->distance, length);
            auto& side = distance > 0.0 || (distance == 0.0 && driver.place < player->place) ? ahead : behind;
            side.push_back({&driver, distance});
        }
        const auto closest = [](const Neighbor& left, const Neighbor& right) {
            if (std::abs(left.distance) != std::abs(right.distance)) return std::abs(left.distance) < std::abs(right.distance);
            return left.driver->place < right.driver->place;
        };
        const auto trim = [closest](auto& neighbors, int limit) {
            const auto count = static_cast<std::size_t>(std::clamp(limit, 0, maxRowsPerSide));
            const auto size = std::min(neighbors.size(), count);
            std::partial_sort(neighbors.begin(), neighbors.begin() + size, neighbors.end(), closest);
            neighbors.resize(size);
        };
        trim(ahead, aheadLimit);
        trim(behind, behindLimit);

        RelativeDisplay display;
        display.rows.reserve(ahead.size() + behind.size() + 1);
        for (auto row = ahead.rbegin(); row != ahead.rend(); ++row) display.rows.push_back(makeRow(*row, *player, frame, true));
        display.rows.push_back({player->name, player->place, player->classId, true, {}, RelativeLapStatus::Normal, false});
        for (const auto& row : behind) display.rows.push_back(makeRow(row, *player, frame, false));
        return display;
    }
};
