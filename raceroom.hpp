#pragma once

#include <windows.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <optional>
#include <string>
#include <utility>
#include <vector>

using Seconds = std::optional<float>;
using Splits = std::array<Seconds, 3>;

struct Tire {
    std::array<std::optional<float>, 3> tread;
    std::optional<float> pressure, remaining, cold, hot;
    std::optional<float> dust, brakeTemp, brakeCold, brakeHot;
};

struct Pedals {
    std::optional<float> throttle, brake;
    bool tractionActive = false;
    bool absActive = false;
    std::optional<float> clutch;
};

struct Consumable {
    std::optional<float> remaining, perLap;
};

struct FuelTelemetry {
    Consumable fuel, energy;
    std::optional<float> progress, timeLeft;
    int raceLaps = -1, format = -1;
    bool race = false;
    bool usageEnabled = true;
};

enum class BoostState { Unavailable, Idle, Ready, Active, Charging };

struct VehicleStatus {
    int engineMap = -1, abs = -1, traction = -1, headlights = -1;
    std::optional<float> frontBrakeBias, engineTemperature;
    BoostState drs = BoostState::Unavailable, pushToPass = BoostState::Unavailable;
};

struct RaceInformation {
    bool currentLapInvalid = false;
    bool nextLapInvalid = false;
    int incidentPoints = -1;
    int incidentLimit = -1;
    std::optional<float> tractionPercent;
};

struct RadarCar { float lateral, ahead; };
struct RadarTelemetry {
    std::array<RadarCar, 128> cars{};
    std::size_t count = 0;
};

struct RelativeDriver {
    std::wstring name;
    int slotId = -1, place = -1, classId = -1, completedLaps = -1;
    float distance = -1.f;
    std::optional<float> speedMps;
    Seconds lastLap;
    bool inPitLane = false;
    int classPerformanceIndex = -1;
};

struct RelativeTelemetry {
    float trackLength = 0.f;
    int playerSlotId = -1;
    std::vector<RelativeDriver> drivers;
};

struct VehicleDamage {
    std::optional<float> engine, transmission, aerodynamics, suspension;

    bool available() const { return engine || transmission || aerodynamics || suspension; }
};

struct Frame {
    RadarTelemetry radar;
    RelativeTelemetry relative;
    VehicleDamage damage;
    int startLights = -1;
    int pitStops = -1, pitState = -1, inPitLane = -1;
    VehicleStatus vehicle;
    RaceInformation raceInfo;
    Pedals pedals;
    FuelTelemetry fuel;
    std::array<int, 5> session{};
    int lap{};
    int trackSector = -1;
    int cutWarnings = -1;
    bool cutFlag = false;
    std::optional<std::array<float, 3>> sectorStarts;
    bool valid{};
    bool lapInvalid = false;
    bool lastLapValid = false;
    bool beforeTimeAttackLine = false;
    Seconds best, personalBest, delta, currentLap, previousLap;
    Splits current, previous, reference, records, personalBestSplits;
    std::optional<int> gear;
    int modelId = -1, numGears = -1, simulationTicks = -1;
    std::optional<bool> playerControlled;
    std::optional<std::array<double, 3>> position;
    double engineTorque = 0.0;
    std::array<float, 2> rearWheelAngularSpeed{};
    float clutch = -1.f, steering = -2.f;
    std::optional<float> advisedShiftRpm;
    std::optional<float> engineRpm, maxEngineRpm, shiftRpm;
    std::optional<float> speedKmh;
    std::array<Tire, 4> tires;
};

inline Seconds positive(float value) {
    if (std::isfinite(value) && value > 0) return value;
    return {};
}

inline Splits durations(const std::array<float, 3>& splits) {
    Splits result{};
    Seconds previous = 0.f;
    for (std::size_t i = 0; i < splits.size(); ++i) {
        const auto split = positive(splits[i]);
        if (previous && split) result[i] = positive(*split - *previous);
        previous = split;
    }
    return result;
}

// Packed little-endian r3e_shared, RaceRoom API 3.6, commit e57a72f.
inline std::optional<Frame> decode(const void* data, std::wstring& status, bool& timingReset) {
    const auto read = [data](auto& value, std::size_t offset) {
        std::memcpy(&value, static_cast<const char*>(data) + offset, sizeof(value));
    };
    std::array<int, 3> header{};
    read(header, 0);
    status = L"En attente de RaceRoom";
    timingReset = false;
    if (header[0] == 0 && header[1] == 0) return {};
    if (header != std::array<int, 3>{3, 6, 2008}) {
        status = L"API RaceRoom incompatible";
        return {};
    }

    std::array<int, 5> state{};
    std::array<int, 2> track{};
    std::array<int, 3> session{};
    int gameMode{}, sessionPhase{};
    read(gameMode, 16);
    read(state, 20);
    read(track, 728);
    read(session, 776);
    read(sessionPhase, 796);
    const auto [paused, menus, replay, usingVr, garage] = state;
    timingReset = garage == 1 || sessionPhase == 1 || sessionPhase == 2;
    if (paused == 1 || menus == 1 || replay == 1 || garage == 1 ||
        session[1] < 0 || sessionPhase == 1 || sessionPhase == 2) {
        status = L"En attente d’une session en piste";
        return {};
    }

    Frame frame{};
    if (session[1] == 2) {
        int lights{};
        read(lights, 800);
        const bool countdown = sessionPhase == 3 || sessionPhase == 4;
        if ((countdown && lights >= 0 && lights <= 5) ||
            ((countdown || sessionPhase == 5) && lights == 6)) frame.startLights = lights;
    }
    read(frame.inPitLane, 848);
    read(frame.pitState, 904);
    read(frame.pitStops, 920);
    frame.session = {track[0], track[1], session[0], session[1], session[2]};
    int valid{};
    float leader{}, personalBest{}, previousLap{}, currentLap{}, delta{};
    std::array<float, 3> reference{}, current{}, previous{}, records{}, bestSplits{};
    read(frame.lap, 1028);
    read(frame.trackSector, 1036);
    int blackAndWhite{};
    read(blackAndWhite, 984);
    frame.cutFlag = blackAndWhite == 4;
    read(frame.cutWarnings, 1000);
    std::array<float, 3> starts{};
    read(starts, 740);
    if (starts[0] >= 0.f && starts[0] < starts[1] && starts[1] < starts[2] && starts[2] < 1.f) {
        frame.sectorStarts = starts;
    }
    if (gameMode == 1 || gameMode == 2) {
        float lapDistance{};
        read(lapDistance, 1040);
        frame.beforeTimeAttackLine = frame.trackSector == 0 && lapDistance >= 50.f && std::isfinite(lapDistance);
    }
    float progress{}, timeLeft{};
    int previousValid{}, fuelUse{};
    read(fuelUse, 808);
    frame.fuel.usageEnabled = fuelUse != 0;
    read(frame.fuel.raceLaps, 812);
    read(frame.fuel.format, 788);
    read(timeLeft, 820);
    read(progress, 1044);
    read(previousValid, 1180);
    frame.fuel.race = session[1] == 2 && sessionPhase >= 5 && sessionPhase < 6;
    frame.lastLapValid = previousValid == 1;
    if (progress >= 0 && progress <= 1) frame.fuel.progress = progress;
    if (timeLeft >= 0 && timeLeft < 86400) frame.fuel.timeLeft = timeLeft;
    read(valid, 1032);
    int lapValidState = -1;
    read(lapValidState, 1176);
    frame.raceInfo.currentLapInvalid = valid == 0 || lapValidState == 1 || lapValidState == 2;
    frame.raceInfo.nextLapInvalid = lapValidState == 2;
    read(frame.raceInfo.incidentPoints, 1172);
    read(frame.raceInfo.incidentLimit, 824);
    read(leader, 1048);
    read(reference, 1056);
    read(personalBest, 1068);
    read(bestSplits, 1072);
    read(previousLap, 1084);
    read(previous, 1088);
    read(currentLap, 1100);
    read(current, 1104);
    read(delta, 1132);
    read(records, 1148);
    frame.lapInvalid = frame.raceInfo.currentLapInvalid;
    frame.valid = valid == 1 && !frame.lapInvalid;
    frame.best = positive(reference[2]);
    if (!frame.best) frame.best = positive(leader);
    frame.personalBest = positive(personalBest);
    frame.personalBestSplits = durations(bestSplits);
    if (frame.personalBest && std::isfinite(delta) && delta != -1000.f) {
        frame.delta = delta;
    }
    frame.current = durations(current);
    if (currentLap >= 0.f && std::isfinite(currentLap)) frame.currentLap = currentLap;
    frame.previousLap = positive(previousLap);
    frame.previous = durations(previous);
    if (!frame.previousLap && frame.lastLapValid && frame.previous[2]) {
        // The last cumulative split is the finish time, even while the separate total is unavailable.
        frame.previousLap = positive(previous[2]);
    }
    if (!frame.previousLap) frame.previous = {};
    frame.reference = durations(reference);
    for (std::size_t i = 0; i < records.size(); ++i) frame.records[i] = positive(records[i]);

    std::array<float, 3> engine{};
    int gear{}, controlType = -1;
    float carSpeed{};
    read(controlType, 1388);
    if (controlType >= 0) frame.playerControlled = controlType == 0; // RaceRoom's R3E_CONTROL_PLAYER.
    read(carSpeed, 1392);
    if (carSpeed >= 0.f && carSpeed < 500.f) frame.speedKmh = carSpeed * 3.6f;
    read(engine, 1396);
    read(frame.engineTorque, 336);
    read(frame.simulationTicks, 44);
    std::array<double, 3> position{};
    read(position, 56);
    if (position != std::array<double, 3>{} &&
        std::all_of(position.begin(), position.end(), [](double axis) { return std::abs(axis) < 1e7; })) {
        frame.position = position;
    }
    read(frame.modelId, 1268);
    read(frame.numGears, 1412);
    read(frame.steering, 1524);
    read(frame.rearWheelAngularSpeed, 1640); // tire_rps[2–3], radians per second.
    std::array<float, 6> tanks{};
    read(tanks, 1456);
    const auto nonnegative = [](float amount) -> std::optional<float> {
        if (amount >= 0 && amount < 100000.f) return amount;
        return {};
    };
    frame.fuel.fuel = {nonnegative(tanks[0]), positive(tanks[2])};
    if (const auto capacity = positive(tanks[4]); capacity && std::isfinite(*capacity)) {
        if (const auto amount = nonnegative(tanks[3])) frame.fuel.energy.remaining = *amount * 100.f / *capacity;
        if (const auto use = positive(tanks[5])) frame.fuel.energy.perLap = *use * 100.f / *capacity;
    }
    std::array<float, 6> pedalInputs{};
    std::array<int, 2> aids{};
    read(pedalInputs, 1500);
    read(aids, 1536);
    frame.clutch = pedalInputs[4];
    const auto pedal = [](float raw, float processed) -> std::optional<float> {
        if (raw >= 0.f && raw <= 1.f) return raw;
        if (processed >= 0.f && processed <= 1.f) return processed;
        return {};
    };
    // RaceRoom distinguishes an enabled aid (1) from an intervention (5).
    frame.pedals = {pedal(pedalInputs[1], pedalInputs[0]), pedal(pedalInputs[3], pedalInputs[2]),
                    aids[1] == 5, aids[0] == 5, pedal(pedalInputs[5], pedalInputs[4])};
    auto& vehicle = frame.vehicle;
    float brakeBias{}, engineTemperature{}, pushToPassWait{};
    std::array<int, 4> drs{};
    std::array<int, 3> pushToPass{};
    read(engineTemperature, 1480);
    read(drs, 1556);
    read(pushToPass, 1576);
    read(pushToPassWait, 1592);
    read(brakeBias, 1596);
    read(vehicle.abs, 1616);
    read(vehicle.headlights, 1620);
    read(vehicle.traction, 1936);
    read(vehicle.engineMap, 1940);
    float tractionPercent = -1.f;
    read(tractionPercent, 1948);
    if (tractionPercent >= 0.f && tractionPercent <= 100.f) {
        frame.raceInfo.tractionPercent = tractionPercent;
    }
    if (brakeBias >= 0.f && brakeBias <= 1.f) vehicle.frontBrakeBias = (1.f - brakeBias) * 100.f;
    if (engineTemperature != -1.f && std::abs(engineTemperature) < 2500.f) {
        vehicle.engineTemperature = engineTemperature;
    }
    if (drs[0] == 1) {
        vehicle.drs = drs[3] == 1 ? BoostState::Active : (drs[1] == 1 ? BoostState::Ready : BoostState::Idle);
    }
    if (pushToPass[0] >= 1) {
        if (pushToPass[1] == 1) vehicle.pushToPass = BoostState::Active;
        else if (pushToPass[0] == 2 || pushToPassWait > 0.f) vehicle.pushToPass = BoostState::Charging;
        else vehicle.pushToPass = pushToPass[2] == 0 ? BoostState::Idle : BoostState::Ready;
    }
    read(gear, 1408);
    constexpr float radiansPerSecondToRpm = 9.549296586f;
    const float rpm = engine[0] * radiansPerSecondToRpm;
    if (std::isfinite(rpm) && rpm >= 0 && rpm < 1000000.f) frame.engineRpm = rpm;
    if (positive(engine[1])) frame.maxEngineRpm = positive(engine[1] * radiansPerSecondToRpm);
    if (positive(engine[2])) frame.shiftRpm = positive(engine[2] * radiansPerSecondToRpm);
    if (gear >= -1 && gear <= 99) frame.gear = gear;

    std::array<float, 4> remaining{}, pressures{}, dust{};
    std::array<std::array<float, 6>, 4> temperatures{};
    std::array<std::array<float, 4>, 4> brakes{};
    read(remaining, 1680);
    read(pressures, 1712);
    read(dust, 1728);
    read(temperatures, 1744);
    read(brakes, 1856);
    const auto temperature = [](float value) -> std::optional<float> {
        // -1 is RaceRoom's unavailable sentinel, including for the temperature thresholds.
        if (std::isfinite(value) && value != -1.f && std::abs(value) < 2500.f) return value;
        return {};
    };
    for (std::size_t i = 0; i < frame.tires.size(); ++i) {
        auto& tire = frame.tires[i];
        if (pressures[i] > 0 && pressures[i] < 5000.f) tire.pressure = pressures[i];
        if (remaining[i] >= 0 && remaining[i] <= 1.f) tire.remaining = remaining[i];
        if (dust[i] >= 0 && dust[i] <= 1.f) tire.dust = dust[i];
        for (std::size_t band = 0; band < tire.tread.size(); ++band) {
            tire.tread[band] = temperature(temperatures[i][band]);
        }
        const auto cold = temperature(temperatures[i][4]);
        const auto hot = temperature(temperatures[i][5]);
        if (cold && hot && *cold < *hot) {
            tire.cold = cold;
            tire.hot = hot;
        }
        tire.brakeTemp = temperature(brakes[i][0]);
        const auto brakeCold = temperature(brakes[i][2]);
        const auto brakeHot = temperature(brakes[i][3]);
        if (brakeCold && brakeHot && *brakeCold < *brakeHot) {
            tire.brakeCold = brakeCold;
            tire.brakeHot = brakeHot;
        }
    }
    status.clear();
    return frame;
}

inline void decodeRadar(const void* data, std::size_t size, Frame& frame) {
    constexpr std::size_t driversOffset = 2008, driversStart = driversOffset + 4;
    if (size < driversStart) return;
    const auto* bytes = static_cast<const char*>(data);
    const auto read = [bytes](auto& value, std::size_t offset) {
        std::memcpy(&value, bytes + offset, sizeof(value));
    };
    int stride{}, count{}, playerSlot{};
    float yaw{};
    read(stride, 12);
    read(count, driversOffset);
    read(playerSlot, 1288);
    read(yaw, 1432);
    if (stride < 160 || stride > 4096 || count < 1 || playerSlot < 0 || !std::isfinite(yaw)) return;
    const auto safeCount = std::min({static_cast<std::size_t>(count), frame.radar.cars.size(),
                                    (size - driversStart) / static_cast<std::size_t>(stride)});
    std::optional<std::array<float, 3>> player;
    for (std::size_t i = 0; i < safeCount; ++i) {
        const auto offset = driversStart + i * stride;
        int slot{};
        read(slot, offset + 92);
        if (slot == playerSlot) {
            player.emplace();
            read(*player, offset + 148);
            break;
        }
    }
    if (!player) return;
    const float s = std::sin(yaw), c = std::cos(yaw);
    for (std::size_t i = 0; i < safeCount; ++i) {
        const auto offset = driversStart + i * stride;
        int slot{}, place{};
        std::array<float, 3> position{};
        read(slot, offset + 92);
        read(place, offset + 132);
        if (slot < 0 || slot == playerSlot || place <= 0) continue;
        read(position, offset + 148);
        if (position == std::array<float, 3>{}) continue;
        const float dx = position[0] - (*player)[0], dy = position[1] - (*player)[1], dz = position[2] - (*player)[2];
        const float distanceSquared = dx * dx + dz * dz;
        if (!(std::abs(dy) <= 4.f && distanceSquared > 0.0001f && distanceSquared <= 40.f * 40.f)) continue;
        const float lateral = -c * dx + s * dz, ahead = -s * dx - c * dz;
        if (std::abs(lateral) <= 30.f && std::abs(ahead) <= 30.f) {
            frame.radar.cars[frame.radar.count++] = {lateral, ahead};
        }
    }
}

inline void decodeRelative(const void* data, std::size_t size, Frame& frame) {
    constexpr std::size_t driversOffset = 2008, driversStart = driversOffset + 4;
    constexpr int maxDrivers = 128;
    if (size < driversStart) return;
    const auto* bytes = static_cast<const char*>(data);
    const auto read = [bytes](auto& value, std::size_t offset) {
        std::memcpy(&value, bytes + offset, sizeof(value));
    };
    int stride{}, count{}, playerSlot{};
    float trackLength{};
    read(stride, 12);
    read(trackLength, 736);
    read(playerSlot, 1288);
    read(count, driversOffset);
    if (stride < 256 || stride > 4096 || count < 1 || playerSlot < 0 || !std::isfinite(trackLength) || trackLength <= 0.f) return;
    const auto safeCount = std::min(static_cast<std::size_t>(std::min(count, maxDrivers)),
                                    (size - driversStart) / static_cast<std::size_t>(stride));

    auto& relative = frame.relative;
    relative.trackLength = trackLength;
    relative.playerSlotId = playerSlot;
    relative.drivers.reserve(safeCount);
    for (std::size_t i = 0; i < safeCount; ++i) {
        const auto offset = driversStart + i * stride;
        RelativeDriver driver;
        int finish{}, inPitLane{};
        read(driver.slotId, offset + 92);
        read(finish, offset + 128);
        read(driver.place, offset + 132);
        if (driver.slotId < 0 || (driver.slotId != playerSlot && (driver.place <= 0 || finish >= 2))) continue;

        float fraction{}, previous{}, speed{};
        read(driver.classId, offset + 68);
        read(driver.classPerformanceIndex, offset + 96);
        read(driver.completedLaps, offset + 164);
        read(driver.distance, offset + 140);
        read(fraction, offset + 144);
        read(previous, offset + 196); // Cumulative time at the end of the previous lap.
        read(inPitLane, offset + 224);
        read(speed, offset + 252);
        if (!(driver.distance >= 0.f && driver.distance <= trackLength)) {
            if (!(fraction >= 0.f && fraction <= 1.f)) continue;
            driver.distance = fraction * trackLength;
        }
        driver.lastLap = positive(previous);
        driver.inPitLane = inPitLane == 1;
        if (speed >= 0.f && speed < 500.f) driver.speedMps = speed;

        std::array<char, 64> name{};
        read(name, offset);
        const auto end = std::find(name.begin(), name.end(), '\0');
        wchar_t wide[64]{};
        const int length = MultiByteToWideChar(CP_UTF8, 0, name.data(), static_cast<int>(end - name.begin()), wide, 64);
        driver.name.assign(wide, static_cast<std::size_t>(length));
        relative.drivers.push_back(std::move(driver));
    }
}

inline void decodeDamage(const void* data, std::size_t size, Frame& frame) {
    constexpr std::size_t damageOffset = 1984;
    std::array<float, 4> condition{};
    if (size < damageOffset + sizeof(condition)) return;
    std::memcpy(condition.data(), static_cast<const char*>(data) + damageOffset, sizeof(condition));
    const auto damage = [](float health) -> std::optional<float> {
        if (health >= 0.f && health <= 1.f) return 1.f - health;
        return std::nullopt;
    };
    frame.damage = {damage(condition[0]), damage(condition[1]), damage(condition[2]), damage(condition[3])};
}

class SharedMemory {
    static constexpr std::size_t size = 1952;
    const void* view_ = nullptr;
    std::size_t viewSize_ = 0;
    ULONGLONG nextOpen_ = 0;

public:
    SharedMemory() = default;
    SharedMemory(const SharedMemory&) = delete;
    SharedMemory& operator=(const SharedMemory&) = delete;
    ~SharedMemory() { if (view_) UnmapViewOfFile(view_); }

    std::optional<Frame> read(std::wstring& status, bool& timingReset) {
        const auto now = GetTickCount64();
        if (now >= nextOpen_) {
            if (view_) UnmapViewOfFile(view_);
            view_ = nullptr;
            viewSize_ = 0;
            if (const auto mapping = OpenFileMappingW(FILE_MAP_READ, FALSE, L"$R3E")) {
                view_ = MapViewOfFile(mapping, FILE_MAP_READ, 0, 0, 0);
                CloseHandle(mapping);
                MEMORY_BASIC_INFORMATION memory{};
                if (view_ && VirtualQuery(view_, &memory, sizeof(memory))) viewSize_ = memory.RegionSize;
            }
            nextOpen_ = now + (view_ ? 2000 : 500);
        }
        if (!view_ || viewSize_ < size) {
            status = L"En attente de RaceRoom";
            timingReset = false;
            return {};
        }
        std::array<char, size> snapshot{};
        std::memcpy(snapshot.data(), view_, snapshot.size());
        auto frame = decode(snapshot.data(), status, timingReset);
        if (frame) {
            decodeRadar(view_, viewSize_, *frame);
            decodeRelative(view_, viewSize_, *frame);
            decodeDamage(view_, viewSize_, *frame);
        }
        return frame;
    }
};

class LapDelta {
    std::optional<std::array<int, 5>> session_;
    int lap_ = -1;
    Seconds reference_, last_;

public:
    Seconds update(const Frame& frame, bool keepInvalid) {
        if (session_ != frame.session || lap_ != frame.lap || frame.lap < 0 ||
            (frame.personalBest && reference_ != frame.personalBest)) {
            last_.reset();
            session_ = frame.session;
            lap_ = frame.lap;
            reference_ = frame.personalBest;
        }
        if (frame.delta && (frame.valid || frame.lapInvalid)) last_ = frame.delta;
        return frame.lapInvalid && !keepInvalid ? Seconds{} : last_;
    }

    Seconds reference() const { return reference_; }
};

enum class Pace { Neutral, Gain, Record, Invalid };

struct Sector {
    Seconds time;
    Pace pace = Pace::Neutral;
    bool active = false;
};

enum class LapReset { None, Garage, AttachedBeforeTiming, SessionChanged, CounterJump, SimulationRewind,
                      CarRepositioned, ClockRewind };

class LapTiming {
    struct FinishedLap {
        std::array<Sector, 3> sectors;
        std::array<bool, 3> estimated;
        Splits olderSplits, reference, records;
        Seconds olderTime;
        bool valid;
        ULONGLONG showUntil;
    };

    struct ClockSample { float elapsed; int ticks; };
    static constexpr float ticksPerSecond = 400.f;

    std::optional<Frame> last_;
    std::array<Sector, 3> cards_{};
    Splits carriedSplits_{};
    std::array<bool, 3> invalidSectors_{}, estimatedSplits_{};
    std::size_t activeSector_ = 0;
    std::optional<ClockSample> clockAnchor_;
    Seconds sectorClock_;
    Seconds deltaEstimateOffset_;
    std::optional<FinishedLap> finishedLap_;
    LapDelta delta_;
    bool resetPending_ = false;
    bool waitingForClock_ = false;
    bool waitingForDelta_ = false;
    bool restarted_ = false;
    bool firstLapAfterReset_ = false;
    std::optional<ULONGLONG> clockResetAt_;
    std::optional<Splits> discardedPrevious_;
    LapReset resetReason_ = LapReset::None;

    static bool deltaFitsCurrentLap(const Frame& frame, Seconds clock) {
        if (!clock || *clock <= 0.f || !frame.delta || !frame.personalBest) return false;
        const float elapsed = *clock;
        const float referenceElapsed = elapsed - *frame.delta;
        constexpr float tolerance = 0.15f;
        if (referenceElapsed < -tolerance || referenceElapsed > *frame.personalBest + tolerance) return false;
        // In the first second, the reference must also be close to the start line.
        return elapsed >= 1.f || referenceElapsed <= 2.f * elapsed + tolerance;
    }

    static bool repositioned(const Frame& before, const Frame& after) {
        if (!before.position || !after.position || before.simulationTicks < 0 ||
            after.simulationTicks < before.simulationTicks) return false;
        const double seconds = static_cast<double>(after.simulationTicks - before.simulationTicks) / ticksPerSecond;
        const auto& old = *before.position;
        const auto& next = *after.position;
        // A restart can teleport the player while the invalid lap clock already reports N/A.
        return std::hypot(next[0] - old[0], next[1] - old[1], next[2] - old[2]) > 18.0 + 150.0 * seconds;
    }

    static Pace compare(Seconds time, bool valid, Seconds record, Seconds oldRecord, Seconds reference) {
        if (!time || !valid) return Pace::Neutral;
        constexpr float tolerance = 0.0005f;
        if ((!record || *time <= *record + tolerance) &&
            (!oldRecord || *time < *oldRecord - tolerance)) return Pace::Record;
        if (reference && *time < *reference - tolerance) return Pace::Gain;
        return Pace::Neutral;
    }

    void updateDelta(Frame& frame, bool keepInvalid) {
        frame.delta = delta_.update(frame, keepInvalid);
        if (frame.delta && !frame.personalBest) frame.personalBest = delta_.reference();
    }

    void calculateInvalidDelta(Frame& frame, bool keepInvalid) {
        if (!last_ || last_->lap != frame.lap || (frame.personalBest && frame.personalBest != delta_.reference())) {
            deltaEstimateOffset_.reset();
        }
        const auto best = frame.personalBest ? frame.personalBest : delta_.reference();
        if (!best || !sectorClock_ || !frame.fuel.progress || waitingForDelta_) return;
        const float progress = *frame.fuel.progress;
        float referenceTime = *best * progress;
        const auto& [s1, s2, s3] = frame.personalBestSplits;
        if (frame.sectorStarts && s1 && s2 && s3 && std::abs(*s1 + *s2 + *s3 - *best) <= 0.05f) {
            const auto [start, split2, split3] = *frame.sectorStarts;
            if (progress >= split3) referenceTime = *s1 + *s2 + *s3 * ((progress - split3) / (1.f - split3));
            else if (progress >= split2) referenceTime = *s1 + *s2 * ((progress - split2) / (split3 - split2));
            else referenceTime = *s1 * (std::max(0.f, progress - start) / (split2 - start));
        }

        const float estimated = *sectorClock_ - referenceTime;
        if (frame.delta) deltaEstimateOffset_ = *frame.delta - estimated;
        else if (frame.lapInvalid && keepInvalid) frame.delta = estimated + deltaEstimateOffset_.value_or(0.f);
    }

    Seconds clockFromSimulation(int ticks) const {
        if (!clockAnchor_ || ticks < clockAnchor_->ticks) return {};
        return clockAnchor_->elapsed + (ticks - clockAnchor_->ticks) / ticksPerSecond;
    }

    Seconds sectorElapsed(std::size_t index, Seconds lapElapsed) const {
        if (!lapElapsed) return {};
        float start = 0.f;
        for (std::size_t i = 0; i < index; ++i) {
            if (!cards_[i].time) return {};
            start += *cards_[i].time;
        }
        if (*lapElapsed + 0.5f < start) return {};
        return std::max(0.f, *lapElapsed - start);
    }

    std::size_t reportedSector(const Frame& frame) const {
        if (frame.trackSector >= 1 && frame.trackSector <= 3) return static_cast<std::size_t>(frame.trackSector - 1);
        if (frame.sectorStarts && frame.fuel.progress) {
            const auto& starts = *frame.sectorStarts;
            const float progress = *frame.fuel.progress;
            if (progress >= starts[2]) return 2;
            if (progress >= starts[1]) return 1;
        }
        return 0;
    }

    void finishSector(std::size_t index, Seconds lapElapsed) {
        auto& sector = cards_[index];
        if (!sector.time) {
            sector.time = sectorElapsed(index, lapElapsed);
            estimatedSplits_[index] = sector.time.has_value();
        }
        if (invalidSectors_[index]) sector.pace = Pace::Invalid;
    }

    std::array<Sector, 3> displayedSectors(ULONGLONG now) const {
        if (finishedLap_ && now < finishedLap_->showUntil) return finishedLap_->sectors;
        auto display = cards_;
        if (activeSector_ == display.size()) return display;
        for (std::size_t i = activeSector_ + 1; i < display.size(); ++i) display[i] = {};
        display[activeSector_] = {sectorElapsed(activeSector_, sectorClock_), Pace::Neutral, true};
        return display;
    }

    void updateSectors(const Frame& frame, ULONGLONG now) {
        const bool crossed = last_ && frame.lap > last_->lap;
        const bool oldClock = crossed && frame.currentLap && last_->currentLap && *last_->currentLap > 1.f &&
            *frame.currentLap >= *last_->currentLap;
        const auto previousClock = sectorClock_;
        if (last_) {
            const bool newCut = (last_->cutWarnings >= 0 && frame.cutWarnings > last_->cutWarnings) ||
                (!last_->cutFlag && frame.cutFlag);
            if (crossed && newCut && !frame.lastLapValid) {
                invalidSectors_.back() = true;
            } else if (!crossed && frame.lapInvalid && (!last_->lapInvalid || newCut)) {
                invalidSectors_[std::min(activeSector_, cards_.size() - 1)] = true;
            }
        }
        if (crossed) {
            if (last_->lapInvalid || invalidSectors_.back()) {
                auto finishTime = clockFromSimulation(frame.simulationTicks);
                if (finishTime && !oldClock && frame.currentLap && *frame.currentLap <= 1.f) {
                    *finishTime -= *frame.currentLap;
                }
                finishSector(cards_.size() - 1, finishTime ? finishTime : previousClock);
            }
            firstLapAfterReset_ = false;
            finishedLap_ = FinishedLap{cards_, estimatedSplits_, last_->previous, last_->reference, last_->records,
                last_->previousLap, last_->valid, now + 5000};
            carriedSplits_ = oldClock ? frame.current : last_->current;
            cards_ = {};
            invalidSectors_ = estimatedSplits_ = {};
            activeSector_ = 0;
            clockAnchor_.reset();
        } else if (finishedLap_ && now >= finishedLap_->showUntil) {
            finishedLap_.reset();
        }

        sectorClock_ = !oldClock ? frame.currentLap : Seconds{};
        if (frame.lapInvalid && sectorClock_ == 0.f && !crossed && clockAnchor_) sectorClock_.reset();
        if (!sectorClock_) sectorClock_ = crossed ? Seconds{0.f} : clockFromSimulation(frame.simulationTicks);
        if ((!oldClock && frame.currentLap && sectorClock_ == frame.currentLap) || crossed) {
            if (sectorClock_ && frame.simulationTicks >= 0) {
                clockAnchor_ = ClockSample{*sectorClock_, frame.simulationTicks};
            }
        }

        if (discardedPrevious_ && frame.previous[0] && frame.previous != *discardedPrevious_) {
            discardedPrevious_.reset();
        }
        if (finishedLap_ && !discardedPrevious_ &&
            (frame.previous != finishedLap_->olderSplits || frame.previousLap != finishedLap_->olderTime)) {
            // The previous-lap fields may be published a few samples after the counter advances.
            auto& finished = *finishedLap_;
            const auto& [s1, s2, s3] = frame.previous;
            const bool mismatchedTotal = s1 && s2 && s3 && frame.previousLap &&
                std::abs(*s1 + *s2 + *s3 - *frame.previousLap) > 0.05f;
            for (std::size_t i = 0; i < finished.sectors.size(); ++i) {
                if (i == 2 && mismatchedTotal) continue;
                auto& sector = finished.sectors[i];
                if ((!sector.time || finished.estimated[i]) && frame.previous[i]) {
                    sector.time = frame.previous[i];
                    if (sector.pace != Pace::Invalid) {
                        sector.pace = compare(frame.previous[i], finished.valid, frame.records[i],
                            finished.records[i], finished.reference[i]);
                    }
                    finished.estimated[i] = false;
                }
            }
        }

        auto nextSector = std::max(activeSector_, oldClock ? std::size_t{0} : reportedSector(frame));
        float elapsed = 0.f;
        for (std::size_t i = 0; i < cards_.size(); ++i) {
            const auto split = frame.current[i];
            if (split != carriedSplits_[i]) carriedSplits_[i].reset();
            elapsed += split.value_or(0.f);
            const bool fitsClock = sectorClock_ ? elapsed <= *sectorClock_ + 0.5f : !finishedLap_ && !restarted_;
            if (split && !carriedSplits_[i] && (fitsClock || i < nextSector) &&
                (split != cards_[i].time || estimatedSplits_[i])) {
                cards_[i] = {split, last_ ? compare(split, frame.valid, frame.records[i],
                    last_->records[i], last_->reference[i]) : Pace::Neutral};
                estimatedSplits_[i] = false;
            }
        }
        while (nextSector < cards_.size() && cards_[nextSector].time) ++nextSector;
        if (!crossed && frame.lapInvalid && nextSector == activeSector_ + 1 && nextSector < cards_.size()) {
            auto boundary = sectorClock_;
            if (last_ && previousClock && boundary && frame.sectorStarts && last_->fuel.progress && frame.fuel.progress) {
                const float start = *last_->fuel.progress;
                const float end = *frame.fuel.progress;
                const float threshold = (*frame.sectorStarts)[nextSector];
                if (start < threshold && threshold <= end) {
                    boundary = *previousClock + (*boundary - *previousClock) * (threshold - start) / (end - start);
                }
            }
            finishSector(activeSector_, boundary);
        }
        activeSector_ = nextSector;
        for (std::size_t i = 0; i < activeSector_; ++i) {
            if (invalidSectors_[i]) cards_[i].pace = Pace::Invalid;
        }
    }

public:
    void reset(LapReset reason = LapReset::Garage) {
        cards_ = {};
        carriedSplits_ = {};
        invalidSectors_ = estimatedSplits_ = {};
        activeSector_ = 0;
        clockAnchor_.reset();
        sectorClock_.reset();
        deltaEstimateOffset_.reset();
        finishedLap_.reset();
        delta_ = {};
        resetPending_ = true;
        waitingForClock_ = true;
        waitingForDelta_ = true;
        restarted_ = true;
        firstLapAfterReset_ = true;
        clockResetAt_.reset();
        resetReason_ = reason;
    }

    bool waitingForLap() const { return waitingForClock_; }
    bool checkingClockReset() const { return clockResetAt_.has_value(); }
    bool waitingForDelta() const { return waitingForDelta_; }
    bool restarted() const { return restarted_; }
    bool firstLapAfterReset() const { return firstLapAfterReset_; }
    Seconds sectorClock() const { return sectorClock_; }
    LapReset takeResetReason() { return std::exchange(resetReason_, LapReset::None); }

    std::array<Sector, 3> update(Frame& frame, bool keepInvalid, ULONGLONG now) {
        if (!last_ && frame.currentLap.value_or(0.f) == 0.f && (frame.beforeTimeAttackLine || !frame.current[0])) {
            if (!resetPending_) reset(LapReset::AttachedBeforeTiming);
        }
        if (last_) {
            constexpr float clockTolerance = 0.5f;
            const bool clockRewound = last_->currentLap && *last_->currentLap > 0.f && frame.currentLap &&
                (*frame.currentLap > 0.f || !frame.lapInvalid) &&
                (*frame.currentLap == 0.f || *frame.currentLap + clockTolerance < *last_->currentLap);
            const bool canBeRunup = !frame.currentLap || frame.beforeTimeAttackLine || clockRewound;
            const bool crossedSector = last_->trackSector > 0 && frame.trackSector > last_->trackSector && frame.trackSector <= 3;
            if (!resetPending_ && last_->session != frame.session) {
                reset(LapReset::SessionChanged);
            } else if (!resetPending_ && (frame.lap < last_->lap || frame.lap > last_->lap + 1)) {
                reset(LapReset::CounterJump);
            } else if (!waitingForClock_ && frame.simulationTicks >= 0 &&
                       frame.simulationTicks < last_->simulationTicks) {
                reset(LapReset::SimulationRewind);
            } else if (!waitingForClock_ && canBeRunup && repositioned(*last_, frame)) {
                reset(LapReset::CarRepositioned);
            } else if (!waitingForClock_ && frame.lap == last_->lap && clockRewound) {
                frame.delta.reset();
                if (crossedSector) {
                    // A split from the same lap can arrive before the corresponding clock sample.
                    clockResetAt_.reset();
                } else {
                    if (!clockResetAt_) clockResetAt_ = now;
                    // The completed-lap counter can reach shared memory a frame after the clock.
                    if (now - *clockResetAt_ < 120) {
                        updateDelta(frame, keepInvalid);
                        return displayedSectors(now);
                    }
                    reset(LapReset::ClockRewind);
                }
            } else {
                clockResetAt_.reset();
            }
        }

        if (resetPending_) {
            // RaceRoom can keep reporting the previous lap's splits during the restart.
            discardedPrevious_ = frame.previous[0] || !last_ ? frame.previous : last_->previous;
            carriedSplits_ = frame.current;
            resetPending_ = false;
        } else if (waitingForClock_ && last_ && (!frame.beforeTimeAttackLine || frame.valid)) {
            const bool clockStarted = frame.currentLap && *frame.currentLap > last_->currentLap.value_or(0.f);
            const bool crossed = frame.lap >= 0 && frame.lap == last_->lap + 1 && frame.trackSector == 1;
            if (clockStarted || crossed) waitingForClock_ = false;
        }

        if (waitingForClock_) {
            for (std::size_t i = 0; i < carriedSplits_.size(); ++i) {
                if (frame.current[i] != carriedSplits_[i]) carriedSplits_[i].reset();
            }
            last_ = frame;
            frame.delta.reset();
            return cards_;
        }
        updateSectors(frame, now);
        if (restarted_) {
            if (waitingForDelta_) {
                // Before a fresh comparison, RaceRoom can still be sending the old attempt's delta.
                if (deltaFitsCurrentLap(frame, sectorClock_)) waitingForDelta_ = false;
                else frame.delta.reset();
            } else if (!frame.lapInvalid && !deltaFitsCurrentLap(frame, frame.currentLap)) {
                frame.delta.reset();
            }
        }
        calculateInvalidDelta(frame, keepInvalid);
        last_ = frame;
        updateDelta(frame, keepInvalid);
        if (!discardedPrevious_ && !waitingForDelta_) restarted_ = false;
        return displayedSectors(now);
    }
};
