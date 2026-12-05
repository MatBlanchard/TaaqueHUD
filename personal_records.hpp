#pragma once

#include "last_lap_delta.hpp"
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <filesystem>
#include <iomanip>
#include <limits>
#include <locale>
#include <map>
#include <memory>
#include <mutex>
#include <sstream>
#include <thread>

class PersonalRecords {
    using Key = std::array<int, 3>;
    using Record = std::shared_ptr<const LapReference>;

    static constexpr std::size_t maxPoints = 4096;
    static constexpr DWORD maxFileBytes = 256 * 1024;
    static constexpr float maxLapSeconds = 86400.f;

    struct ReadResult {
        Record record;
        bool readable = true;
    };

    struct Work {
        Record candidate;
        bool announceLoad = false;
    };

    struct Entry {
        Record record;
        bool requested = false, loaded = false;
    };

    struct State {
        explicit State(std::filesystem::path path) : directory(std::move(path)) {}

        const std::filesystem::path directory;
        std::mutex mutex;
        std::condition_variable changed;
        std::map<Key, Work> pending;
        std::map<Key, Record> loaded;
        std::atomic<bool> storageError{false};
        bool stopping = false, finished = false;
    };

    std::shared_ptr<State> state_;
    std::map<Key, Entry> records_;
    bool workerAvailable_ = false;

    static bool better(const LapReference& candidate, const Record& current) {
        if (!candidate.time) return false;
        if (!current) return true;
        if (candidate.time != current->time) return *candidate.time < *current->time;
        if (!current->trace.empty()) return false;
        if (!candidate.trace.empty()) return true;
        const auto hasAllSectors = [](const Splits& splits) {
            return std::all_of(splits.begin(), splits.end(), [](Seconds split) { return split.has_value(); });
        };
        return hasAllSectors(candidate.splits) && !hasAllSectors(current->splits);
    }

    static bool valid(const LapReference& lap) {
        if (!lap.time || !std::isfinite(*lap.time) || *lap.time <= 0.f || *lap.time > maxLapSeconds ||
            lap.trace.size() > maxPoints) return false;

        float total = 0.f;
        bool complete = true;
        for (const auto split : lap.splits) {
            if (!split) {
                complete = false;
                continue;
            }
            if (!std::isfinite(*split) || *split <= 0.f || *split > *lap.time + 0.05f) return false;
            total += *split;
        }
        if (complete && std::abs(total - *lap.time) > 0.05f) return false;
        if (lap.trace.empty()) return true;
        if (lap.trace.size() < 2 || lap.trace.front().elapsed != 0.f || lap.trace.back().progress != 1.f ||
            lap.trace.back().elapsed != *lap.time) return false;

        float progress = -1.f, elapsed = 0.f;
        for (const auto& point : lap.trace) {
            if (!std::isfinite(point.progress) || point.progress < 0.f || point.progress > 1.f ||
                point.progress <= progress || !std::isfinite(point.elapsed) || point.elapsed < elapsed ||
                point.elapsed > *lap.time) return false;
            progress = point.progress;
            elapsed = point.elapsed;
        }
        return true;
    }

    static std::filesystem::path filePath(const std::filesystem::path& directory, const Key& key) {
        return directory / (std::to_wstring(key[0]) + L"-" + std::to_wstring(key[1]) + L"-" +
                            std::to_wstring(key[2]) + L".lap");
    }

    static Record parse(const Key& key, const std::string& data) {
        std::istringstream input(data);
        input.imbue(std::locale::classic());
        std::string magic;
        int version = 0;
        Key storedKey{};
        float time = 0.f;
        std::array<float, 3> splits{};
        std::size_t pointCount = 0;
        if (!(input >> magic >> version >> storedKey[0] >> storedKey[1] >> storedKey[2] >> time >>
              splits[0] >> splits[1] >> splits[2] >> pointCount) || magic != "TaaqueHUDRecord" || version != 1 ||
            storedKey != key || pointCount > maxPoints) return {};

        LapReference lap;
        lap.time = time;
        for (std::size_t i = 0; i < splits.size(); ++i) {
            if (splits[i] != -1.f) lap.splits[i] = splits[i];
        }
        lap.trace.resize(pointCount);
        for (auto& point : lap.trace) {
            if (!(input >> point.progress >> point.elapsed)) return {};
        }
        input >> std::ws;
        if (!input.eof() || !valid(lap)) return {};
        return std::make_shared<const LapReference>(std::move(lap));
    }

    static ReadResult read(const std::filesystem::path& path, const Key& key) {
        const HANDLE file = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_DELETE, nullptr,
                                         OPEN_EXISTING, FILE_FLAG_SEQUENTIAL_SCAN, nullptr);
        if (file == INVALID_HANDLE_VALUE) {
            const auto error = GetLastError();
            return {{}, error == ERROR_FILE_NOT_FOUND || error == ERROR_PATH_NOT_FOUND};
        }
        LARGE_INTEGER size{};
        const bool measured = GetFileSizeEx(file, &size) != FALSE;
        if (!measured || size.QuadPart <= 0 || size.QuadPart > maxFileBytes) {
            CloseHandle(file);
            return {{}, measured};
        }
        std::string data(static_cast<std::size_t>(size.QuadPart), '\0');
        DWORD received = 0;
        const bool ok = ReadFile(file, data.data(), static_cast<DWORD>(data.size()), &received, nullptr) != FALSE;
        CloseHandle(file);
        if (!ok || received != data.size()) return {{}, false};
        return {parse(key, data), true};
    }

    static bool write(const std::filesystem::path& path, const Key& key, const LapReference& lap) {
        std::ostringstream stream;
        stream.imbue(std::locale::classic());
        stream << "TaaqueHUDRecord 1\n" << key[0] << ' ' << key[1] << ' ' << key[2] << '\n'
               << std::setprecision(std::numeric_limits<float>::max_digits10) << *lap.time;
        for (const auto split : lap.splits) stream << ' ' << split.value_or(-1.f);
        stream << ' ' << lap.trace.size() << '\n';
        for (const auto& point : lap.trace) stream << point.progress << ' ' << point.elapsed << '\n';
        const auto data = stream.str();
        if (data.size() > maxFileBytes) return false;

        std::error_code error;
        std::filesystem::create_directories(path.parent_path(), error);
        if (error) return false;
        auto temporary = path;
        temporary += L"." + std::to_wstring(GetCurrentProcessId()) + L".tmp";
        const HANDLE file = CreateFileW(temporary.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS,
                                         FILE_ATTRIBUTE_NORMAL, nullptr);
        if (file == INVALID_HANDLE_VALUE) return false;
        DWORD written = 0;
        const bool saved = WriteFile(file, data.data(), static_cast<DWORD>(data.size()), &written, nullptr) != FALSE &&
                           written == data.size() && FlushFileBuffers(file) != FALSE;
        CloseHandle(file);
        if (saved && MoveFileExW(temporary.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
            return true;
        }
        DeleteFileW(temporary.c_str());
        return false;
    }

    static void run(std::shared_ptr<State> state) {
        for (;;) {
            Key key;
            Work request;
            {
                std::unique_lock lock(state->mutex);
                state->changed.wait(lock, [&] { return state->stopping || !state->pending.empty(); });
                if (state->pending.empty()) {
                    state->finished = true;
                    state->changed.notify_all();
                    return;
                }
                const auto work = state->pending.begin();
                key = work->first;
                request = std::move(work->second);
                state->pending.erase(work);
            }
            const auto& candidate = request.candidate;
            Record report;
            try {
                const auto path = filePath(state->directory, key);
                auto result = read(path, key);
                if (!result.readable || (candidate && better(*candidate, result.record) && !write(path, key, *candidate))) {
                    state->storageError.store(true, std::memory_order_relaxed);
                }
                if (result.record && (!candidate || better(*result.record, candidate))) {
                    report = std::move(result.record);
                }
            } catch (const std::exception&) {
                state->storageError.store(true, std::memory_order_relaxed);
            }
            if (request.announceLoad || report) {
                const std::lock_guard lock(state->mutex);
                auto& loaded = state->loaded[key];
                if (report && better(*report, loaded)) loaded = std::move(report);
            }
        }
    }

    void stop() {
        if (!state_) return;
        {
            const std::lock_guard lock(state_->mutex);
            state_->stopping = true;
        }
        state_->changed.notify_one();
    }

public:
    PersonalRecords() = default;
    PersonalRecords(const PersonalRecords&) = delete;
    PersonalRecords& operator=(const PersonalRecords&) = delete;
    ~PersonalRecords() { stop(); }

    void open(std::filesystem::path directory) {
        if (directory.empty() || state_) return;
        auto state = std::make_shared<State>(std::move(directory));
        try {
            std::thread(run, state).detach();
            workerAvailable_ = true;
        } catch (const std::system_error&) {
            state->storageError.store(true, std::memory_order_relaxed);
        }
        state_ = std::move(state);
    }

    const LapReference* update(const Key& key, const LapReference* completed = nullptr) {
        if (std::any_of(key.begin(), key.end(), [](int id) { return id < 0; })) return nullptr;
        auto& entry = records_[key];
        const bool first = workerAvailable_ && !entry.requested;
        auto& current = entry.record;
        Record loadedRecord;
        if (workerAvailable_) {
            const std::lock_guard lock(state_->mutex);
            if (const auto result = state_->loaded.find(key); result != state_->loaded.end()) {
                entry.loaded = true;
                loadedRecord = std::move(result->second);
                state_->loaded.erase(result);
            }
        }
        if (loadedRecord && better(*loadedRecord, current)) current = std::move(loadedRecord);
        const bool changed = completed && !completed->trace.empty() && better(*completed, current) && valid(*completed);
        if (changed) current = std::make_shared<const LapReference>(*completed);
        if (workerAvailable_ && (first || changed)) {
            {
                const std::lock_guard lock(state_->mutex);
                auto& work = state_->pending[key];
                if (first) {
                    entry.requested = true;
                    work.announceLoad = true;
                }
                work.candidate = current;
            }
            state_->changed.notify_one();
        }
        return entry.loaded || !workerAvailable_ ? current.get() : nullptr;
    }

    bool takeStorageError() {
        return state_ && state_->storageError.exchange(false, std::memory_order_relaxed);
    }

    // Give queued writes time to finish after the HUD windows are gone, with a bound on shutdown.
    void finish() {
        if (!workerAvailable_) return;
        stop();
        std::unique_lock lock(state_->mutex);
        state_->changed.wait_for(lock, std::chrono::milliseconds(300), [&] { return state_->finished; });
        workerAvailable_ = false;
    }
};
