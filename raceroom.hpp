#pragma once

#include <windows.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <optional>
#include <string>

using Seconds = std::optional<float>;
using Splits = std::array<Seconds, 3>;

struct Tire {
    std::array<std::optional<float>, 3> tread;
    std::optional<float> pressure, wear, cold, hot;
    std::optional<float> dust, brakeTemp, brakeCold, brakeHot;
};

struct Pedals {
    std::optional<float> throttle, brake;
    bool tractionActive = false;
    bool absActive = false;
};

struct Consumable {
    std::optional<float> remaining, perLap;
};

struct FuelTelemetry {
    Consumable fuel, energy;
    std::optional<float> progress, timeLeft;
    int raceLaps = -1, format = -1;
    bool race = false;
    bool lastLapValid = false;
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

struct Frame {
    RadarTelemetry radar;
    int startLights = -1;
    int pitStops = -1, pitState = -1, inPitLane = -1;
    VehicleStatus vehicle;
    RaceInformation raceInfo;
    Pedals pedals;
    FuelTelemetry fuel;
    std::array<int, 5> session{};
    int lap{};
    bool valid{};
    bool lapInvalid = false;
    Seconds best, personalBest, delta, previousLap;
    Splits current, previous, reference, records;
    std::optional<int> gear;
    int modelId = -1, numGears = -1, simulationTicks = -1;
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
inline std::optional<Frame> decode(const void* data, std::wstring& status) {
    const auto read = [data](auto& value, std::size_t offset) {
        std::memcpy(&value, static_cast<const char*>(data) + offset, sizeof(value));
    };
    std::array<int, 3> header{};
    read(header, 0);
    status = L"En attente de RaceRoom";
    if (header[0] == 0 && header[1] == 0) return {};
    if (header != std::array<int, 3>{3, 6, 2008}) {
        status = L"API RaceRoom incompatible";
        return {};
    }

    std::array<int, 5> state{};
    std::array<int, 2> track{};
    std::array<int, 3> session{};
    int sessionPhase{};
    read(state, 20);
    read(track, 728);
    read(session, 776);
    read(sessionPhase, 796);
    const auto [paused, menus, replay, usingVr, garage] = state;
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
    float leader{}, personalBest{}, previousLap{}, delta{};
    std::array<float, 3> reference{}, current{}, previous{}, records{};
    read(frame.lap, 1028);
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
    frame.fuel.lastLapValid = previousValid == 1;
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
    read(previousLap, 1084);
    read(previous, 1088);
    read(current, 1104);
    read(delta, 1132);
    read(records, 1148);
    frame.valid = valid == 1;
    frame.lapInvalid = valid == 0;
    frame.best = positive(reference[2]);
    if (!frame.best) frame.best = positive(leader);
    frame.personalBest = positive(personalBest);
    if (frame.personalBest && std::isfinite(delta) && delta != -1000.f) {
        frame.delta = delta;
    }
    frame.current = durations(current);
    frame.previousLap = positive(previousLap);
    if (frame.previousLap) frame.previous = durations(previous);
    frame.reference = durations(reference);
    for (std::size_t i = 0; i < records.size(); ++i) frame.records[i] = positive(records[i]);

    std::array<float, 3> engine{};
    int gear{};
    float carSpeed{};
    read(carSpeed, 1392);
    if (carSpeed >= 0.f && carSpeed < 500.f) frame.speedKmh = carSpeed * 3.6f;
    read(engine, 1396);
    read(frame.engineTorque, 336);
    read(frame.simulationTicks, 44);
    read(frame.modelId, 1268);
    read(frame.numGears, 1412);
    read(frame.clutch, 1516);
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
    std::array<float, 4> pedalInputs{};
    std::array<int, 2> aids{};
    read(pedalInputs, 1500);
    read(aids, 1536);
    const auto pedal = [](float raw, float processed) -> std::optional<float> {
        if (raw >= 0.f && raw <= 1.f) return raw;
        if (processed >= 0.f && processed <= 1.f) return processed;
        return {};
    };
    // RaceRoom distinguishes an enabled aid (1) from an intervention (5).
    frame.pedals = {pedal(pedalInputs[1], pedalInputs[0]), pedal(pedalInputs[3], pedalInputs[2]),
                    aids[1] == 5, aids[0] == 5};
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
        if (remaining[i] >= 0 && remaining[i] <= 1.f) tire.wear = 1.f - remaining[i];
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

    std::optional<Frame> read(std::wstring& status) {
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
            return {};
        }
        std::array<char, size> snapshot{};
        std::memcpy(snapshot.data(), view_, snapshot.size());
        auto frame = decode(snapshot.data(), status);
        if (frame) decodeRadar(view_, viewSize_, *frame);
        return frame;
    }
};

class LapDelta {
    std::optional<std::array<int, 5>> session_;
    int lap_ = -1;
    Seconds reference_, last_;

public:
    Seconds update(const Frame& frame, bool keepInvalid) {
        if (session_ != frame.session || lap_ != frame.lap || reference_ != frame.personalBest || frame.lap < 0) {
            last_.reset();
            session_ = frame.session;
            lap_ = frame.lap;
            reference_ = frame.personalBest;
        }
        if (frame.delta && (frame.valid || frame.lapInvalid)) last_ = frame.delta;
        if (frame.valid) return frame.delta;
        if (keepInvalid && frame.lapInvalid) return last_;
        return {};
    }
};

enum class Pace { Neutral, Gain, Record };

struct Sector {
    Seconds time;
    Pace pace = Pace::Neutral;
};

class Sectors {
    std::optional<Frame> last_;
    std::array<Sector, 3> cards_{};

    static Pace compare(Seconds time, bool valid, Seconds record, Seconds oldRecord, Seconds reference) {
        if (!time || !valid) return Pace::Neutral;
        constexpr float tolerance = 0.0005f;
        if ((!record || *time <= *record + tolerance) &&
            (!oldRecord || *time < *oldRecord - tolerance)) return Pace::Record;
        if (reference && *time < *reference - tolerance) return Pace::Gain;
        return Pace::Neutral;
    }

public:
    std::array<Sector, 3> update(const std::optional<Frame>& data) {
        if (!data) return {};
        const auto& frame = *data;
        if (last_ && (last_->session != frame.session || frame.lap < last_->lap ||
                      frame.lap > last_->lap + 1)) last_.reset();

        for (std::size_t i = 0; i < cards_.size(); ++i) {
            if (!last_) {
                cards_[i] = {frame.current[i] ? frame.current[i] : frame.previous[i]};
                continue;
            }
            if (frame.lap > last_->lap && (!last_->current[i] || !frame.previous[i])) {
                cards_[i] = {frame.previous[i], compare(frame.previous[i], last_->valid,
                    frame.records[i], last_->records[i], last_->reference[i])};
            }
            if (frame.current[i] && (frame.lap != last_->lap || frame.current[i] != last_->current[i])) {
                cards_[i] = {frame.current[i], compare(frame.current[i], frame.valid,
                    frame.records[i], last_->records[i], last_->reference[i])};
            }
        }
        last_ = frame;
        return cards_;
    }
};
