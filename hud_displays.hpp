#pragma once

#include <algorithm>
#include <cmath>
#include <string>
#include <tuple>
#include <vector>
#include <windows.h>

namespace hudDisplays {

struct Display {
    HMONITOR handle;
    std::wstring device;
    std::wstring label;
    RECT bounds;
    RECT work;
    bool primary;
};

namespace detail {

inline BOOL CALLBACK collectDisplay(HMONITOR monitor, HDC, LPRECT, LPARAM data) {
    MONITORINFOEXW info{};
    info.cbSize = sizeof(info);
    if (!GetMonitorInfoW(monitor, &info) || IsRectEmpty(&info.rcMonitor)) return TRUE;

    auto& displays = *reinterpret_cast<std::vector<Display>*>(data);
    displays.push_back({monitor, info.szDevice, {}, info.rcMonitor, info.rcWork,
                        (info.dwFlags & MONITORINFOF_PRIMARY) != 0});
    return TRUE;
}

inline LONG availableEnd(LONG start, LONG end, LONG extent) {
    return static_cast<LONG>((std::max)(double(start), double(end) - (std::max)(0L, extent)));
}

inline LONG relocateAxis(LONG position, LONG extent, LONG fromStart, LONG fromEnd, LONG toStart, LONG toEnd) {
    const double fromRange = double(availableEnd(fromStart, fromEnd, extent)) - fromStart;
    const double toRange = double(availableEnd(toStart, toEnd, extent)) - toStart;
    const double fraction = fromRange > 0.0 ? std::clamp((double(position) - fromStart) / fromRange, 0.0, 1.0) : 0.0;
    return std::lround(toStart + fraction * toRange);
}

} // namespace detail

inline std::vector<Display> enumerate() {
    std::vector<Display> displays;
    EnumDisplayMonitors(nullptr, nullptr, detail::collectDisplay, reinterpret_cast<LPARAM>(&displays));
    std::sort(displays.begin(), displays.end(), [](const Display& a, const Display& b) {
        if (a.primary != b.primary) return a.primary;
        return std::tie(a.bounds.top, a.bounds.left, a.device) < std::tie(b.bounds.top, b.bounds.left, b.device);
    });
    const std::wstring displayPrefix = L"\\\\.\\DISPLAY";
    for (std::size_t i = 0; i < displays.size(); ++i) {
        auto& display = displays[i];
        const auto suffix = display.device.compare(0, displayPrefix.size(), displayPrefix) == 0
            ? display.device.substr(displayPrefix.size()) : std::wstring{};
        const auto number = !suffix.empty() && suffix.find_first_not_of(L"0123456789") == std::wstring::npos
            ? suffix : std::to_wstring(i + 1);
        display.label = L"Écran " + number + L" · " + std::to_wstring(display.bounds.right - display.bounds.left) +
                        L" × " + std::to_wstring(display.bounds.bottom - display.bounds.top);
        if (display.primary) display.label += L" (principal)";
    }
    return displays;
}

inline POINT constrain(POINT origin, SIZE size, const RECT& area) {
    return {std::clamp(origin.x, area.left, detail::availableEnd(area.left, area.right, size.cx)),
            std::clamp(origin.y, area.top, detail::availableEnd(area.top, area.bottom, size.cy))};
}

inline POINT relocate(POINT origin, SIZE size, const RECT& from, const RECT& to) {
    return {detail::relocateAxis(origin.x, size.cx, from.left, from.right, to.left, to.right),
            detail::relocateAxis(origin.y, size.cy, from.top, from.bottom, to.top, to.bottom)};
}

} // namespace hudDisplays
