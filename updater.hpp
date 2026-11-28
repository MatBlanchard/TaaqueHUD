#pragma once

#include <windows.h>
#include <bcrypt.h>
#include <winhttp.h>
#include <array>
#include <filesystem>
#include <fstream>
#include <optional>
#include <regex>
#include <string>

namespace updater {
inline constexpr wchar_t executable[] = L"TaaqueHUD.exe";
inline constexpr wchar_t staging[] = L"TaaqueHUD.update.exe";
inline constexpr wchar_t pending[] = L"TaaqueHUD.pending";
inline constexpr wchar_t backup[] = L"TaaqueHUD.previous";
inline constexpr std::array<int, 3> currentVersion{1, 1, 0};
inline constexpr wchar_t releasePath[] = L"/repos/MatBlanchard/TaaqueHUD/releases/latest";

struct InternetHandle {
    HINTERNET value;
    ~InternetHandle() { if (value) WinHttpCloseHandle(value); }
};

inline std::optional<std::string> download(HINTERNET session, const wchar_t* host,
                                           const wchar_t* path, std::size_t limit) {
    InternetHandle connection{WinHttpConnect(session, host, INTERNET_DEFAULT_HTTPS_PORT, 0)};
    if (!connection.value) return {};
    InternetHandle request{WinHttpOpenRequest(connection.value, L"GET", path, nullptr,
                                               WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE)};
    if (!request.value) return {};
    DWORD redirectPolicy = WINHTTP_OPTION_REDIRECT_POLICY_NEVER;
    if (!WinHttpSetOption(request.value, WINHTTP_OPTION_REDIRECT_POLICY, &redirectPolicy, sizeof(redirectPolicy)) ||
        !WinHttpSendRequest(request.value, WINHTTP_NO_ADDITIONAL_HEADERS, 0, nullptr, 0, 0, 0) ||
        !WinHttpReceiveResponse(request.value, nullptr)) return {};
    DWORD status{}, size = sizeof(status);
    if (!WinHttpQueryHeaders(request.value, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                             WINHTTP_HEADER_NAME_BY_INDEX, &status, &size, WINHTTP_NO_HEADER_INDEX) ||
        status != 200) return {};

    std::string bytes;
    std::array<char, 16384> buffer{};
    const auto deadline = GetTickCount64() + 12000;
    while (GetTickCount64() < deadline) {
        DWORD read{};
        if (!WinHttpReadData(request.value, buffer.data(), static_cast<DWORD>(buffer.size()), &read)) return {};
        if (!read) return bytes;
        if (bytes.size() + read > limit) return {};
        bytes.append(buffer.data(), read);
    }
    return {};
}

inline std::optional<std::string> newerTag(const std::string& response) {
    static const std::regex pattern(R"tag("tag_name"\s*:\s*"(v(0|[1-9][0-9]{0,4})\.(0|[1-9][0-9]{0,4})\.(0|[1-9][0-9]{0,4}))")tag");
    std::smatch match;
    if (!std::regex_search(response, match, pattern)) return {};
    const std::array version{std::stoi(match[2]), std::stoi(match[3]), std::stoi(match[4])};
    if (version <= currentVersion) return {};
    return match[1].str();
}

inline std::string sha256(std::string& bytes) {
    BCRYPT_ALG_HANDLE algorithm{};
    if (BCryptOpenAlgorithmProvider(&algorithm, BCRYPT_SHA256_ALGORITHM, nullptr, 0) < 0) return {};
    std::array<UCHAR, 32> hash{};
    const auto status = BCryptHash(algorithm, nullptr, 0, reinterpret_cast<UCHAR*>(bytes.data()),
                                   static_cast<ULONG>(bytes.size()), hash.data(), static_cast<ULONG>(hash.size()));
    BCryptCloseAlgorithmProvider(algorithm, 0);
    if (status < 0) return {};
    constexpr char hex[] = "0123456789abcdef";
    std::string digest;
    for (const auto byte : hash) {
        digest += hex[byte >> 4];
        digest += hex[byte & 15];
    }
    return digest;
}

inline std::filesystem::path currentPath() {
    std::array<wchar_t, 32768> path{};
    const auto size = GetModuleFileNameW(nullptr, path.data(), static_cast<DWORD>(path.size()));
    return size && size < path.size() ? std::filesystem::path(path.data()) : std::filesystem::path{};
}

inline bool launch(const std::filesystem::path& file, const std::wstring& args) {
    std::wstring command = L"\"" + file.wstring() + L"\" " + args;
    STARTUPINFOW startup{};
    startup.cb = sizeof(startup);
    PROCESS_INFORMATION process{};
    if (!CreateProcessW(file.c_str(), command.data(), nullptr, nullptr, FALSE, 0, nullptr, nullptr,
                        &startup, &process)) return false;
    CloseHandle(process.hThread);
    CloseHandle(process.hProcess);
    return true;
}

inline bool checkAndStage() {
    const auto current = currentPath();
    if (_wcsicmp(current.filename().c_str(), executable) != 0) return false;
    const auto staged = current.parent_path() / staging;
    DeleteFileW(staged.c_str());
    InternetHandle session{WinHttpOpen(L"TaaqueHUD/1.1.0", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,
                                       WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0)};
    if (!session.value || !WinHttpSetTimeouts(session.value, 1500, 1500, 1500, 2500)) return false;
    const auto release = download(session.value, L"api.github.com", releasePath, 128 * 1024);
    const auto tag = release ? newerTag(*release) : std::nullopt;
    if (!tag) return false;
    const auto root = L"/MatBlanchard/TaaqueHUD/refs/tags/" + std::wstring(tag->begin(), tag->end()) + L"/downloads/";
    const auto manifest = download(session.value, L"raw.githubusercontent.com",
                                   (root + L"TaaqueHUD.sha256").c_str(), 256);
    if (!manifest) return false;
    static const std::regex digestPattern(R"(^([a-f0-9]{64})\s*$)");
    std::smatch expected;
    if (!std::regex_match(*manifest, expected, digestPattern)) return false;
    auto binary = download(session.value, L"raw.githubusercontent.com", (root + executable).c_str(), 16 * 1024 * 1024);
    if (!binary || binary->size() < 4096 || binary->compare(0, 2, "MZ") != 0 || sha256(*binary) != expected[1].str()) {
        return false;
    }
    std::ofstream output(staged, std::ios::binary | std::ios::trunc);
    output.write(binary->data(), static_cast<std::streamsize>(binary->size()));
    output.close();
    if (output && launch(staged, L"--apply-update " + std::to_wstring(GetCurrentProcessId()))) return true;
    DeleteFileW(staged.c_str());
    return false;
}

inline int apply(const wchar_t* pidArgument) {
    const auto helper = currentPath();
    if (_wcsicmp(helper.filename().c_str(), staging) != 0) return 1;
    wchar_t* end{};
    const DWORD pid = wcstoul(pidArgument, &end, 10);
    if (!pid || *end) return 1;
    const auto parent = OpenProcess(SYNCHRONIZE, FALSE, pid);
    if (parent) {
        const auto waited = WaitForSingleObject(parent, 10000);
        CloseHandle(parent);
        if (waited != WAIT_OBJECT_0) return 1;
    } else if (GetLastError() != ERROR_INVALID_PARAMETER) {
        return 1;
    }
    const auto target = helper.parent_path() / executable;
    const auto replacement = helper.parent_path() / pending;
    const auto previous = helper.parent_path() / backup;
    constexpr DWORD replace = MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH;
    if (CopyFileW(target.c_str(), previous.c_str(), FALSE) &&
        CopyFileW(helper.c_str(), replacement.c_str(), FALSE) &&
        MoveFileExW(replacement.c_str(), target.c_str(), replace)) {
        if (launch(target, L"--skip-update")) {
            DeleteFileW(previous.c_str());
            return 0;
        }
        if (!MoveFileExW(previous.c_str(), target.c_str(), replace)) return 1;
    }
    DeleteFileW(replacement.c_str());
    DeleteFileW(previous.c_str());
    return launch(target, L"--skip-update") ? 0 : 1;
}
}
