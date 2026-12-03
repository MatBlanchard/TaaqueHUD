#pragma once

#include <windows.h>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <string_view>

class TimingLog {
    static constexpr std::size_t maxBytes_ = 1024 * 1024;
    std::filesystem::path path_;
    std::ofstream output_;
    std::uintmax_t size_ = 0;

    void openFile() {
        output_.clear();
        output_.open(path_, std::ios::binary | std::ios::app | std::ios::ate);
        if (!output_) return;
        const auto end = output_.tellp();
        if (end < 0) {
            output_.close();
            return;
        }
        size_ = static_cast<std::uintmax_t>(end);
    }

public:
    void open(const std::filesystem::path& directory) {
        if (output_.is_open()) output_.close();
        path_.clear();
        if (directory.empty()) return;
        std::error_code error;
        std::filesystem::create_directories(directory, error);
        if (error) return;
        path_ = directory / L"timing.log";
        openFile();
    }

    const std::filesystem::path& path() const { return path_; }

    void write(std::string_view message) {
        if (!output_.is_open() || !output_) return;

        SYSTEMTIME time{};
        GetSystemTime(&time);
        char timestamp[32]{};
        const int length = std::snprintf(timestamp, sizeof(timestamp), "%04u-%02u-%02uT%02u:%02u:%02u.%03uZ ",
            unsigned(time.wYear), unsigned(time.wMonth), unsigned(time.wDay), unsigned(time.wHour),
            unsigned(time.wMinute), unsigned(time.wSecond), unsigned(time.wMilliseconds));
        if (length <= 0 || static_cast<std::size_t>(length) >= sizeof(timestamp)) return;
        const auto prefixSize = static_cast<std::size_t>(length);
        message = message.substr(0, maxBytes_ - prefixSize - 1);
        const auto lineSize = prefixSize + message.size() + 1;

        if (size_ > maxBytes_ - lineSize) {
            output_.close();
            const auto previous = path_.parent_path() / L"timing.previous.log";
            const bool rotated = MoveFileExW(path_.c_str(), previous.c_str(), MOVEFILE_REPLACE_EXISTING) != FALSE;
            openFile();
            if (!rotated || !output_.is_open() || !output_) return;
        }

        output_.write(timestamp, length);
        if (!message.empty()) output_.write(message.data(), static_cast<std::streamsize>(message.size()));
        output_.put('\n');
        output_.flush();
        if (output_) size_ += lineSize;
    }
};
