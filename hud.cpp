#define UNICODE
#define _UNICODE
#define NOMINMAX
#include "raceroom.hpp"
#include "fuel.hpp"
#include "hud_displays.hpp"
#include "lap_counters.hpp"
#include "last_lap_delta.hpp"
#include "personal_records.hpp"
#include "profile_dialogs.hpp"
#include "profile_file.hpp"
#include "radar_sounds.hpp"
#include "relative.hpp"
#include "relative_class_logos.hpp"
#include "relative_classes.hpp"
#include "shift_advisor.hpp"
#include "timing_log.hpp"
#include "updater.hpp"
#include "wheel_buttons.hpp"
#include <windowsx.h>
#include <shellapi.h>
#include <dwmapi.h>
#include <algorithm>
#include <deque>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <limits>
#include <locale>
#include <sstream>
#include <tuple>
#include <utility>
#include <vector>

namespace {
constexpr COLORREF background = RGB(17, 25, 36);
constexpr COLORREF white = RGB(238, 244, 248);
constexpr COLORREF muted = RGB(163, 178, 196);
constexpr COLORREF green = RGB(82, 229, 163);
constexpr COLORREF red = RGB(255, 107, 120);
constexpr COLORREF purple = RGB(219, 161, 255);
constexpr COLORREF transparentKey = RGB(1, 0, 1);
constexpr int exitKey = 2;
constexpr int appIconResource = 101;
constexpr UINT trayIconId = 1;
constexpr UINT trayMessage = WM_APP + 1;
constexpr UINT openProfilesMessage = WM_APP + 2;
constexpr wchar_t hudWindowClass[] = L"TaaqueHudWidget";
constexpr UINT trayExit = 1;
constexpr UINT trayLogs = 3;
constexpr ULONGLONG slowHudOperationMs = 250;
constexpr int profileLimit = 24;
constexpr int editorTitleHeight = 61, editorCloseLeft = 704;
constexpr RECT profilePageButton{323, 9, 492, 49};
constexpr RECT hudScreenPicker{313, 9, 570, 49};
constexpr RECT previousHudScreen{313, 9, 344, 49}, nextHudScreen{539, 9, 570, 49};
constexpr RECT newProfileButton{252, 65, 393, 99};
constexpr RECT copyProfileButton{404, 65, 589, 99};
constexpr RECT importProfileButton{600, 65, 734, 99};
constexpr RECT previousProfilePageButton{564, 414, 604, 448};
constexpr RECT nextProfilePageButton{694, 414, 734, 448};
constexpr RECT testModeButton{541, 474, 722, 515};
constexpr RECT bindDeltaKeyButton{188, 454, 332, 484};
constexpr RECT clearDeltaKeyButton{343, 454, 421, 484};
constexpr RECT deltaModeButton{188, 397, 421, 423};
constexpr RECT radarSoundSelector{456, 107, 736, 141};
constexpr RECT radarSoundPreviewButton{456, 153, 736, 188};
constexpr int radarSoundRowHeight = 22;
constexpr int radarMinVolumeY = 236, radarMaxVolumeY = 298;
constexpr int radarQuietestDb = -60, radarLoudestDb = -6;
constexpr int defaultRadarMinDb = -40, defaultRadarMaxDb = -21;
constexpr int profilesPerPage = 8;

bool keyDown(int key) { return (GetAsyncKeyState(key) & 0x8000) != 0; }

bool supportedDeltaKey(int key) {
    return (key >= '0' && key <= '9') || (key >= 'A' && key <= 'Z') ||
           (key >= VK_NUMPAD0 && key <= VK_DIVIDE) || (key >= VK_F1 && key <= VK_F24) ||
           (key >= VK_PRIOR && key <= VK_DOWN) || key == VK_INSERT || key == VK_DELETE || key == VK_SPACE;
}

std::wstring deltaKeyName(int key) {
    if (key >= VK_F1 && key <= VK_F24) return L"F" + std::to_wstring(key - VK_F1 + 1);
    const UINT scan = MapVirtualKeyW(static_cast<UINT>(key), MAPVK_VK_TO_VSC_EX);
    const LONG scanFlags = static_cast<LONG>(((scan & 0xff) << 16) | ((scan >> 8) == 0xe0 ? 1UL << 24 : 0));
    wchar_t text[64]{};
    if (GetKeyNameTextW(scanFlags, text, static_cast<int>(std::size(text)))) return text;
    if (key >= '0' && key <= 'Z') return std::wstring(1, static_cast<wchar_t>(key));
    return L"Touche " + std::to_wstring(key);
}

bool validWheelId(const std::wstring& id) {
    GUID guid{};
    return id.size() == 38 && id.front() == L'{' && id.back() == L'}' && SUCCEEDED(CLSIDFromString(id.c_str(), &guid));
}

constexpr RECT radarSoundRow(int index) {
    const int y = radarSoundSelector.bottom + 2 + index * radarSoundRowHeight;
    return {radarSoundSelector.left, y, radarSoundSelector.right, y + radarSoundRowHeight};
}
static_assert(radarSoundRow(static_cast<int>(radarSounds::names.size()) - 1).bottom <= 531);

constexpr RECT profileRow(int position) {
    const int y = 108 + position * 37;
    return {26, y, 734, y + 34};
}

enum class Kind { Best, Delta, Motec, Tires, PedalGraph, Fuel, General, Radar, StartLights, RaceInfo,
                  PedalInputs, LastLap, Relative, Damage, DeltaMode, Notice, Customize, Editor };
enum class DeltaMode { SessionBest, LastValid, PersonalRecord };
constexpr std::array deltaModeLabels{L"Meilleur tour session", L"Dernier tour valide", L"Record personnel"};
constexpr std::array deltaModeLogNames{"best", "last", "all_time"};
constexpr float exampleRecordLap = 90.917f;
enum class RaceExposure { NotDriving, Demo, WindowUnavailable, Desktop, Covered, Uncovered };
constexpr std::array raceExposureNames{"not_driving", "demo", "window_unavailable", "desktop", "covered", "uncovered"};
constexpr std::array lapResetNames{"", "garage_or_session_start", "attach_before_timing", "session_changed",
                                   "lap_counter_jump", "simulation_clock_rewind", "car_repositioned", "lap_clock_rewind"};

bool restartsStint(LapReset reason) {
    return reason == LapReset::CarRepositioned || reason == LapReset::ClockRewind ||
           reason == LapReset::SimulationRewind;
}

bool isWidget(Kind kind) {
    return kind == Kind::Best || kind == Kind::Delta || kind == Kind::Motec ||
           kind == Kind::Tires || kind == Kind::PedalGraph || kind == Kind::Fuel || kind == Kind::General ||
           kind == Kind::Radar || kind == Kind::StartLights || kind == Kind::RaceInfo ||
           kind == Kind::PedalInputs || kind == Kind::LastLap || kind == Kind::Relative || kind == Kind::Damage ||
           kind == Kind::DeltaMode;
}

enum DisplayOption { ShowBest, ShowDelta, ShowSectors, ShowEstimate, ShowLast, ShowMotec, ShowTires,
                     TimedSectorsOnly, ShowTelemetry, ShowFuel, ShowGeneral, ShowRadar, ShowStartLights, RadarSound,
                     RadarRound, RadarHideEmpty, KeepInvalidDelta, ShowRaceInfo, ShowPedalInputs, ShowLastLapWidget,
                     PedalInputsVertical, ShowRelative, ShowDamage, ShowDeltaMode, OptionCount };
constexpr std::array<bool, OptionCount> defaultDisplayOptions{true, true, true, true, true, true, true, false,
                                                               true, true, true, true, true, true, false, false, true, true,
                                                               true, true, false, true, true, true};
constexpr std::array radarOptions{RadarSound, RadarRound, RadarHideEmpty};
constexpr std::array widgetOptions{ShowBest, ShowDelta, ShowMotec, ShowTires, ShowTelemetry, ShowFuel, ShowGeneral,
                                   ShowRadar, ShowStartLights, ShowRaceInfo, ShowPedalInputs, ShowLastLapWidget,
                                   ShowRelative, ShowDamage, ShowDeltaMode};
constexpr std::array deltaOptions{ShowDelta, ShowSectors, TimedSectorsOnly, ShowEstimate, ShowLast, KeepInvalidDelta};
constexpr int deltaOptionTop = 104, deltaOptionHeight = 24;
constexpr int widgetOptionTop = 105, widgetOptionHeight = 32;
constexpr int editorTabHeight = 25;
constexpr int relativeWidgetIndex = 12, damageWidgetIndex = 13, deltaModeWidgetIndex = 14;
constexpr std::array editorTabs{1, deltaModeWidgetIndex, 0, 11, 2, 3, 10, 4, 5, 6, 7, relativeWidgetIndex, 8, 9, damageWidgetIndex};
constexpr std::array editorLabels{L"Barre delta", L"Mode du delta", L"Meilleur tour", L"Dernier tour", L"MoTeC", L"Pneus", L"Pédales",
                                  L"Télémétrie", L"Carburant", L"Informations", L"Radar", L"Relatif", L"Feux de départ",
                                  L"Info de course", L"Dégâts"};
constexpr std::array optionNames{"showBest", "showDelta", "showSectors", "showEstimate", "showLast", "showMotec", "showTires",
                                 "timedSectorsOnly", "showPedals", "showFuel", "showGeneral", "showRadar", "showStartLights",
                                 "radarSound", "radarRound", "radarHideEmpty", "keepInvalidDelta", "showRaceInfo",
                                 "showPedalInputs", "showLastLapWidget", "pedalInputsVertical", "showRelative", "showDamage", "showDeltaMode"};
constexpr std::array optionLabels{
    L"Meilleur tour personnel", L"Widget delta", L"Secteurs", L"Temps au tour estimé", L"Dernier tour", L"Widget MoTeC",
    L"Widget pneus", L"Secteurs chronométrés seulement", L"Télémétrie des pédales", L"Tableau de carburant",
    L"Informations générales", L"Radar de proximité", L"Feux de départ", L"Bip de proximité",
    L"Radar rond", L"Masquer sans adversaire à portée", L"Garder le delta si le tour est invalide", L"Informations de course",
    L"Barres des pédales", L"Chrono du dernier tour", L"Barres verticales",
    L"Écarts en piste", L"Dégâts par élément", L"Référence active du delta",
};
constexpr int raceInfoWidth = 350, raceInfoHeight = 136;
constexpr int relativeWidth = 386, relativeHeaderHeight = 28, relativeRowHeight = 24;
constexpr int defaultRelativeRows = RelativeTracker::defaultRowsPerSide;
constexpr int maxRelativeRows = RelativeTracker::maxRowsPerSide;
constexpr int defaultRelativeHeight = relativeHeaderHeight + (2 * defaultRelativeRows + 1) * relativeRowHeight;
constexpr std::array relativeLimitKeys{"relativeAhead", "relativeBehind"};
constexpr std::array relativeLimitLabels{L"Pilotes devant", L"Pilotes derrière"};
constexpr RECT relativeCountButton(int row, bool increase) {
    const int left = increase ? 404 : 318;
    const int top = 144 + row * 42;
    return {left, top, left + 31, top + 32};
}
constexpr int damageWidth = 278, damageHeaderHeight = 28, damageRowHeight = 24;
constexpr int damageHeight = damageHeaderHeight + 4 * damageRowHeight;
constexpr COLORREF lappedDriverColor = RGB(112, 184, 255);
const std::array<RelativeRow, 2 * maxRelativeRows + 1> sampleRelative{{
    {L"Lina Rossi", 1, 1703, false, 18.4f, RelativeLapStatus::LappingPlayer},
    {L"Noé Richard", 2, 1704, false, 15.7f, RelativeLapStatus::LappingPlayer},
    {L"Mila Simon", 4, 1710, false, 12.6f},
    {L"Jules Garcia", 5, 1703, false, 10.1f},
    {L"Anouk Robert", 6, 1704, false, 8.2f},
    {L"Axel Leroy", 7, 1703, false, 7.3f},
    {L"Maé Colin", 8, 1710, false, 6.0f},
    {L"Camille Laurent", 3, 1703, false, 4.7f, RelativeLapStatus::LappingPlayer},
    {L"Robin Garnier", 9, 1703, false, 1.8f},
    {L"Nora Michel", 10, 13129, false, 0.6f, RelativeLapStatus::Normal, false, RelativeClassStatus::Higher},
    {L"Vous", 11, 1703, true, {}},
    {L"Alex Morin", 23, 1704, false, -0.5f, RelativeLapStatus::LappedByPlayer},
    {L"Sacha Moreau", 12, 1703, false, -1.7f},
    {L"Lou Bernard", 13, 1704, false, -4.1f, RelativeLapStatus::Normal, false, RelativeClassStatus::Lower},
    {L"Éva Roux", 14, 1710, false, -5.3f},
    {L"Eliott David", 15, 1703, false, -6.9f},
    {L"Charlie Petit", 16, 1704, false, -8.0f},
    {L"Alix Lefèvre", 17, 1703, false, -9.4f},
    {L"Milo Thomas", 18, 1710, false, -11.2f},
    {L"Léa Renard", 19, 1703, false, -12.8f},
    {L"Gabin Martin", 20, 1704, false, -14.1f},
}};
const VehicleDamage sampleDamage{0.12f, 0.04f, 0.36f, 0.63f};
constexpr int pedalGraphWidth = 380, pedalGraphHeight = 122;
constexpr int pedalInputsWidth = 208, pedalRowHeight = 30, pedalRowGap = 2;
constexpr int pedalInputsHeight = 3 * pedalRowHeight + 2 * pedalRowGap;
constexpr int pedalColumnWidth = 34, verticalPedalHeight = 168;
constexpr int verticalPedalWidth = 3 * pedalColumnWidth + 2 * pedalRowGap;
constexpr std::array pedalInputColorNames{"pedalInputThrottleColor", "pedalInputBrakeColor", "pedalInputClutchColor"};
constexpr std::array pedalInputColorLabels{L"Accélérateur", L"Frein", L"Embrayage"};
constexpr std::array<COLORREF, 3> defaultPedalInputColors{RGB(27, 154, 61), RGB(208, 35, 40), RGB(128, 132, 138)};
constexpr ULONGLONG tractionNoticeDuration = 5000;

class TractionNotice {
    std::optional<std::pair<std::array<int, 5>, int>> context_;
    std::optional<int> level_, percent_;
    ULONGLONG visibleUntil_ = 0;

public:
    void update(const Frame& frame, ULONGLONG now) {
        const auto context = std::make_pair(frame.session, frame.modelId);
        if (context_ != context) {
            *this = {};
            context_ = context;
        }
        if (frame.vehicle.traction >= 0) {
            if (level_ && *level_ != frame.vehicle.traction) visibleUntil_ = now + tractionNoticeDuration;
            level_ = frame.vehicle.traction;
        } else if (!level_ && frame.raceInfo.tractionPercent) {
            const auto percent = static_cast<int>(std::lround(*frame.raceInfo.tractionPercent));
            if (percent_ && *percent_ != percent) visibleUntil_ = now + tractionNoticeDuration;
            percent_ = percent;
        }
    }

    bool visible(ULONGLONG now) const { return now < visibleUntil_; }
};

constexpr COLORREF motecBackgroundMarker = RGB(2, 0, 2);
constexpr int motecOpacitySlider = 10;
enum PedalColor { ThrottleColor, BrakeColor, TractionColor, AbsColor, PedalColorCount };
constexpr std::array pedalColorNames{"pedalThrottleColor", "pedalBrakeColor", "pedalTractionColor", "pedalAbsColor"};
constexpr std::array pedalColorLabels{L"Accélérateur", L"Frein", L"Contrôle de traction", L"ABS"};
constexpr std::array<COLORREF, PedalColorCount> defaultPedalColors{green, red, RGB(89, 177, 255), RGB(255, 221, 72)};
constexpr int defaultPedalSeconds = 6, minPedalSeconds = 2, maxPedalSeconds = 30;
constexpr int pedalDurationSlider = 9;
struct PedalPoint { ULONGLONG time; Pedals input; };
enum DeltaColor { Gain, Loss, SectorGain, Record, Text, Track, ColorCount };
constexpr std::array colorNames{"gainColor", "lossColor", "sectorGainColor", "recordColor", "textColor", "trackColor"};
constexpr std::array colorLabels{L"Avance", L"Retard", L"Secteur amélioré", L"Record", L"Texte", L"Piste de la barre"};
constexpr std::array<COLORREF, ColorCount> defaultColors{green, red, green, purple, white, RGB(35, 39, 43)};
constexpr auto accent = RGB(85, 219, 201);
constexpr auto panel = RGB(25, 37, 51);
enum MotecColor { MotecNormal, MotecApproach, MotecExceeded, MotecColorCount };
constexpr std::array motecColorNames{"motecNormalColor", "motecApproachColor", "motecExceededColor"};
constexpr std::array motecBackgroundNames{"motecBackgroundColor"};
constexpr std::array motecColorLabels{L"Régime normal", L"Dans la zone de passage", L"Au-delà du seuil"};
constexpr std::array<COLORREF, MotecColorCount> defaultMotecColors{accent, RGB(255, 221, 72), red};
enum TireColor { TireCold, TireInRange, TireHot, TireColorCount };
constexpr std::array tireColorNames{"tireColdColor", "tireInRangeColor", "tireHotColor"};
constexpr std::array tireColorLabels{L"Froid", L"En plage", L"Chaud"};
constexpr std::array<COLORREF, TireColorCount> defaultTireColors{RGB(116, 188, 255), green, red};
enum TireFontRole { TirePressureFont, TireRemainingFont, TireTemperatureFont, TireBrakeFont, TireFontCount };
struct TireFontOption {
    const char* key;
    const wchar_t* label;
    int minimum, maximum, initial;
};
constexpr std::array<TireFontOption, TireFontCount> tireFontOptions{{
    {"tirePressureFontSize", L"Pression", 11, 20, 17},
    {"tireRemainingFontSize", L"Pourcentage restant", 9, 15, 12},
    {"tireTemperatureFontSize", L"Températures des pneus", 8, 14, 10},
    {"tireBrakeFontSize", L"Températures des freins", 9, 16, 13},
}};
constexpr int tiresBaseWidth = 324, tireBaseColumnWidth = 30;
constexpr int tireFontSliderBase = 12, tireFontRowTop = 110, tireFontRowHeight = 58;
constexpr int radarMinVolumeSlider = tireFontSliderBase + TireFontCount;
constexpr int radarMaxVolumeSlider = radarMinVolumeSlider + 1;
constexpr std::array fontFamilies{L"Segoe UI", L"Consolas", L"Tahoma"};
enum FontRole { DeltaFont, SectorFont, EstimateFont, LastLapFont, FontRoleCount };
struct FontOptions {
    const char* familyKey;
    const char* sizeKey;
    const wchar_t* label;
    int minimum, maximum, initial;
};
constexpr std::array<FontOptions, FontRoleCount> fontOptions{{
    {"deltaFont", "deltaFontSize", L"Valeur du delta", 15, 38, 27},
    {"sectorFont", "sectorFontSize", L"Secteurs", 9, 17, 14},
    {"estimateFont", "estimateFontSize", L"Temps estimé", 10, 22, 14},
    {"lastLapFont", "lastLapFontSize", L"Dernier tour", 10, 22, 14},
}};
constexpr int defaultShiftTolerance = 200;
constexpr int defaultRevLimiterWarning = 200;
constexpr int defaultRevLimiterFlash = 100;
constexpr int shiftToleranceSlider = 7;
constexpr int revLimiterWarningSlider = 8;
constexpr int revLimiterFlashSlider = 11;
constexpr int maxShiftOffset = 1500;
constexpr ULONGLONG motecFlashHalfPeriod = 200;
constexpr ULONGLONG headlightFlashHalfPeriod = 180;
constexpr int headlightsOn = 1, headlightsStrobing = 2;

struct TimingFont {
    int family = 0;
    int size = 14;
};

struct DeltaLayout {
    int deltaY, barTop, barBottom;
    int sectorY = -1, estimateY = -1, lastY = -1;
    int height = 0;
};

const std::array<Tire, 4> sampleTires{{
    {{68.f, 79.f, 88.f}, 157.4f, 0.92f, 75.f, 100.f, 0.92f, 318.f, 400.f, 790.f},
    {{108.f, 96.f, 89.f}, 162.8f, 0.87f, 75.f, 100.f, 0.27f, 840.f, 400.f, 790.f},
    {{73.f, 80.f, 90.f}, 155.6f, 0.94f, 75.f, 100.f, 0.58f, 523.f, 400.f, 790.f},
    {{103.f, 98.f, 91.f}, 163.1f, 0.81f, 75.f, 100.f, 0.f, 611.f, 400.f, 790.f},
}};

struct Widget {
    Kind kind;
    const char* name;
    int x, y, width, height;
    double scale = 1.0;
    double verticalScale = 1.0;
    HWND window = nullptr;
    POINT grab{};
    bool dragging = false;
};

std::wstring timeText(Seconds time, bool signedDelta = false) {
    if (!time || !std::isfinite(*time) || std::abs(*time) >= 1e9f) return L"—:——.———";
    const auto ms = std::llround(std::abs(*time) * 1000.0);
    const wchar_t* sign = *time < 0 ? L"−" : (signedDelta ? L"+" : L"");
    wchar_t buffer[32]{};
    swprintf_s(buffer, L"%ls%lld:%02lld.%03lld", sign, ms / 60000, ms / 1000 % 60, ms % 1000);
    return buffer;
}

Seconds previousValidLap(const Frame* frame) {
    return frame && frame->lastLapValid ? frame->previousLap : Seconds{};
}

class Canvas {
    HDC dc_;
    double scale_;
    int x_ = 0, y_ = 0;
    bool opaque_ = false;

    int pixel(double value) const { return static_cast<int>(std::lround(value * scale_)); }

public:
    Canvas(HDC dc, double scale, bool opaque = false) : dc_(dc), scale_(scale), opaque_(opaque) {
        SetBkMode(dc_, TRANSPARENT);
    }

    Canvas translated(int x, int y) const {
        auto result = *this;
        result.x_ += x;
        result.y_ += y;
        return result;
    }

    Canvas rescaled(double factor) const {
        auto result = *this;
        result.scale_ *= factor;
        result.x_ = static_cast<int>(std::lround(x_ / factor));
        result.y_ = static_cast<int>(std::lround(y_ / factor));
        return result;
    }

    void rect(double x1, double y1, double x2, double y2, COLORREF color) const {
        const RECT area{pixel(x1 + x_), pixel(y1 + y_), pixel(x2 + x_), pixel(y2 + y_)};
        SetDCBrushColor(dc_, color);
        FillRect(dc_, &area, static_cast<HBRUSH>(GetStockObject(DC_BRUSH)));
    }

    void line(int x1, int y1, int x2, int y2, int thickness, COLORREF color) const {
        const auto pen = CreatePen(PS_SOLID, std::max(1, pixel(thickness)), color);
        if (!pen) return;
        const auto old = SelectObject(dc_, pen);
        MoveToEx(dc_, pixel(x1 + x_), pixel(y1 + y_), nullptr);
        LineTo(dc_, pixel(x2 + x_), pixel(y2 + y_));
        SelectObject(dc_, old);
        DeleteObject(pen);
    }

    bool classLogo(const RelativeClassLogos& logos, int classId, int x, int y, int width, int height) const {
        return logos.draw(dc_, classId, {pixel(x + x_), pixel(y + y_),
                                        pixel(x + x_ + width), pixel(y + y_ + height)});
    }

    void pedalTrace(const std::deque<PedalPoint>& history, std::optional<float> Pedals::* level,
                    bool Pedals::* aid, COLORREF normal, COLORREF active, ULONGLONG windowMs) const {
        if (history.size() < 2) return;
        const auto normalPen = CreatePen(PS_SOLID, std::max(1, pixel(2)), normal);
        const auto activePen = CreatePen(PS_SOLID, std::max(1, pixel(2)), active);
        const auto old = SelectObject(dc_, normalPen);
        const auto newest = history.back().time;
        const auto x = [&](const PedalPoint& point) {
            return pixel(x_ + 365 - double(newest - point.time) * 350 / windowMs);
        };
        const auto y = [&](float value) { return pixel(y_ + 110 - value * 82); };
        const auto first = std::lower_bound(history.begin(), history.end(), newest,
            [windowMs](const PedalPoint& point, ULONGLONG latest) { return latest - point.time > windowMs; });
        for (std::size_t i = static_cast<std::size_t>(first - history.begin()) + 1; i < history.size(); ++i) {
            const auto& previous = history[i - 1];
            const auto& current = history[i];
            if (!(previous.input.*level) || !(current.input.*level)) continue;
            SelectObject(dc_, current.input.*aid ? activePen : normalPen);
            MoveToEx(dc_, x(previous), y(*(previous.input.*level)), nullptr);
            LineTo(dc_, x(current), y(*(current.input.*level)));
        }
        SelectObject(dc_, old);
        DeleteObject(normalPen);
        DeleteObject(activePen);
    }

    void roundedRect(int x1, int y1, int x2, int y2, int radius, COLORREF color) const {
        const auto brush = SelectObject(dc_, GetStockObject(DC_BRUSH));
        const auto pen = SelectObject(dc_, GetStockObject(NULL_PEN));
        SetDCBrushColor(dc_, color);
        RoundRect(dc_, pixel(x_ + x1), pixel(y_ + y1), pixel(x_ + x2), pixel(y_ + y2),
                  pixel(radius), pixel(radius));
        SelectObject(dc_, pen);
        SelectObject(dc_, brush);
    }

    void arcSegment(int x, int y, int inner, int outer, double start, double end, COLORREF color) const {
        constexpr double pi = 3.14159265358979323846;
        const auto point = [&](int radius, double progress) -> POINT {
            const double angle = pi * (1 - progress);
            return {pixel(x_ + x + std::cos(angle) * radius),
                    pixel(y_ + y - std::sin(angle) * radius)};
        };
        const POINT corners[]{point(outer, start), point(outer, end), point(inner, end), point(inner, start)};
        const auto brush = SelectObject(dc_, GetStockObject(DC_BRUSH));
        const auto pen = SelectObject(dc_, GetStockObject(NULL_PEN));
        SetDCBrushColor(dc_, color);
        Polygon(dc_, corners, 4);
        SelectObject(dc_, pen);
        SelectObject(dc_, brush);
    }

    void text(int x, int y, const std::wstring& value, int size, COLORREF color = muted,
              bool bold = false, bool centered = false, bool outlined = false,
              const wchar_t* family = L"Segoe UI", int cellWidth = 0, bool ellipsis = false) const {
        x += x_;
        y += y_;
        const auto create = [&](int height) {
            const DWORD quality = opaque_ ? (outlined ? ANTIALIASED_QUALITY : CLEARTYPE_QUALITY) : NONANTIALIASED_QUALITY;
            return CreateFontW(-height, 0, 0, 0, bold ? FW_BOLD : FW_NORMAL,
                FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, quality, DEFAULT_PITCH, family);
        };
        auto font = create(pixel(size));
        const auto old = SelectObject(dc_, font);
        const int halfWidth = cellWidth ? cellWidth / 2 : 400;
        RECT area{pixel(x), pixel(y - size), pixel(x + halfWidth), pixel(y + size)};
        if (centered) area.left = pixel(x - halfWidth);
        if (cellWidth && !ellipsis) {
            SIZE measured{};
            const int available = std::max(1L, area.right - area.left - 2);
            if (GetTextExtentPoint32W(dc_, value.c_str(), static_cast<int>(value.size()), &measured) &&
                measured.cx > available) {
                const auto smaller = create(std::max(1L, pixel(size) * available / measured.cx));
                if (smaller) {
                    SelectObject(dc_, smaller);
                    DeleteObject(font);
                    font = smaller;
                }
            }
        }
        const UINT flags = DT_SINGLELINE | DT_VCENTER | DT_NOPREFIX | (centered ? DT_CENTER : DT_LEFT) |
                           (ellipsis ? DT_END_ELLIPSIS : 0);
        if (outlined) {
            SetTextColor(dc_, RGB(12, 16, 20));
            const int stroke = std::max(1, pixel(1));
            for (const POINT direction : {POINT{-1, 0}, POINT{1, 0}, POINT{0, -1}, POINT{0, 1}}) {
                auto shadow = area;
                OffsetRect(&shadow, direction.x * stroke, direction.y * stroke);
                DrawTextW(dc_, value.c_str(), -1, &shadow, flags);
            }
        }
        SetTextColor(dc_, color);
        DrawTextW(dc_, value.c_str(), -1, &area, flags);
        SelectObject(dc_, old);
        DeleteObject(font);
    }
};

class Hud {
    std::array<Widget, widgetOptions.size()> widgets_{{
        {Kind::Best, "best", 40, 65, 238, 91},
        {Kind::Delta, "delta", 0, 0, 300, 105},
        {Kind::Motec, "motec", 0, 0, 216, 140},
        {Kind::Tires, "tires", 40, 0, tiresBaseWidth, 148},
        {Kind::PedalGraph, "pedals", 0, 0, pedalGraphWidth, pedalGraphHeight},
        {Kind::Fuel, "fuel", 0, 0, 552, 112},
        {Kind::General, "general", 0, 0, 324, 128},
        {Kind::Radar, "radar", 0, 0, 144, 194},
        {Kind::StartLights, "startLights", 0, 0, 292, 54},
        {Kind::RaceInfo, "raceInfo", 0, 0, raceInfoWidth, raceInfoHeight},
        {Kind::PedalInputs, "pedalInputs", 0, 0, pedalInputsWidth, pedalInputsHeight},
        {Kind::LastLap, "lastLap", 40, 168, 238, 72},
        {Kind::Relative, "relative", 40, 250, relativeWidth, defaultRelativeHeight},
        {Kind::Damage, "damage", 0, 65, damageWidth, damageHeight},
        {Kind::DeltaMode, "deltaModeWidget", 0, 0, 224, 51},
    }};
    bool demo_, standaloneDemo_;
    int previousStartLights_ = -1;
    LapCounters lapCounters_, demoLapCounters_;
    ULONGLONG greenUntil_ = 0;
    radarSounds::Loop radarLoop_;
    ULONGLONG radarPreviewUntil_ = 0;
    int radarTone_ = 0;
    int radarMinDb_ = defaultRadarMinDb, radarMaxDb_ = defaultRadarMaxDb;
    bool radarSoundMenuOpen_ = false;
    std::optional<ULONGLONG> headlightFlashStarted_;
    TractionNotice tractionNotice_;
    bool editMotecBackground_ = false;
    int motecBackgroundOpacity_ = 0;
    std::array<COLORREF, 1> motecBackgroundColor_{background};
    bool edit_;
    bool visible_ = false;
    HWND raceWindow_ = nullptr;
    DWORD racePid_ = 0;
    ULONGLONG nextRaceWindowSearch_ = 0;
    HWND coveringWindow_ = nullptr, lastLoggedCoveringWindow_ = nullptr;
    SIZE coveringSize_{};
    std::vector<hudDisplays::Display> displays_;
    std::wstring hudScreenDevice_;
    std::optional<RECT> layoutScreen_;
    bool editChordDown_ = false;
    Widget notice_{Kind::Notice, "", 0, 0, 520, 54};
    Widget customize_{Kind::Customize, "", 0, 0, 220, 40};
    Widget editor_{Kind::Editor, "", 0, 0, 760, 545};
    std::optional<POINT> editorPosition_;
    bool customizeOpen_ = false;
    bool desktopEditor_ = false;
    bool profilePageOpen_ = true, profileDialogOpen_ = false;
    int profilePage_ = 0;
    const wchar_t* profileMessage_ = nullptr;
    bool profileError_ = false;
    int editedWidget_ = 1;
    int selectedColor_ = Gain;
    int editorSlider_ = -1;
    bool confirmWidgetReset_ = false;
    bool editFonts_ = false;
    int selectedFont_ = DeltaFont;
    bool editMotecColors_ = false;
    int selectedMotecColor_ = MotecNormal;
    int selectedTireColor_ = TireCold;
    bool editTireFonts_ = false;
    int selectedPedalInputColor_ = 0;
    int shiftTolerance_ = defaultShiftTolerance;
    int revLimiterWarning_ = defaultRevLimiterWarning;
    int revLimiterFlash_ = defaultRevLimiterFlash;
    bool motecFlashOn_ = true;
    ShiftAdvisor shiftAdvisor_;
    std::optional<std::tuple<std::array<int, 5>, int, int>> shiftContext_;
    int lastShiftTick_ = -1, lastShiftGear_ = -1, gearSinceTick_ = -1;
    std::array<bool, OptionCount> displayOptions_ = defaultDisplayOptions;
    std::deque<PedalPoint> pedalHistory_;
    FuelTracker fuelTracker_;
    FuelDisplay fuelDisplay_;
    RelativeTracker relativeTracker_;
    RelativeDisplay relativeDisplay_;
    RelativeClassLogos relativeClassLogos_;
    std::array<int, 2> relativeLimits_{defaultRelativeRows, defaultRelativeRows};
    int pedalSeconds_ = defaultPedalSeconds;
    int selectedPedalColor_ = ThrottleColor;
    std::array<COLORREF, PedalColorCount> pedalColors_ = defaultPedalColors;
    std::array<COLORREF, 3> pedalInputColors_ = defaultPedalInputColors;
    std::optional<std::array<int, 5>> pedalSession_;
    std::array<COLORREF, ColorCount> deltaColors_ = defaultColors;
    std::array<COLORREF, MotecColorCount> motecColors_ = defaultMotecColors;
    std::array<COLORREF, TireColorCount> tireColors_ = defaultTireColors;
    std::array<int, TireFontCount> tireFontSizes_{tireFontOptions[TirePressureFont].initial, tireFontOptions[TireRemainingFont].initial,
        tireFontOptions[TireTemperatureFont].initial, tireFontOptions[TireBrakeFont].initial};
    std::array<TimingFont, FontRoleCount> timingFonts_{{{0, 27}, {0, 14}, {0, 14}, {0, 14}}};
    ULONGLONG noticeUntil_ = 0;
    int deltaSwitchKey_ = 0;
    WheelButtons wheelButtons_;
    std::optional<WheelButton> deltaWheelButton_;
    bool deltaSwitchDown_ = false, capturingDeltaKey_ = false;
    DeltaMode deltaMode_ = DeltaMode::SessionBest, preferredDeltaMode_ = DeltaMode::SessionBest;
    std::array<bool, 256> deltaCaptureKeys_{};
    ULONGLONG started_ = GetTickCount64();
    std::filesystem::path profileDirectory_;
    std::array<std::wstring, profileLimit + 1> profileNames_;
    int activeProfile_ = 0;
    SharedMemory source_;
    LapTiming timing_, demoTiming_;
    LastLapDelta lastLapTracker_;
    LastLapComparison lastLapComparison_;
    PersonalRecords personalRecords_;
    LastLapComparison recordComparison_;
    bool recordNeedsTrace_ = false;
    TimingLog timingLog_;
    std::optional<std::array<int, 23>> lastTimingLogState_;
    ULONGLONG nextTimingLogSample_ = 0;
    ULONGLONG lastTickStarted_ = 0, lastLoggedWheelPoll_ = 0;
    bool sourceTimingReset_ = false;
    std::optional<Frame> frame_;
    Seconds sessionPersonalBest_;
    std::array<Sector, 3> cards_{};
    std::wstring status_;
    HICON appIcon_ = nullptr;
    UINT taskbarCreated_ = 0;
    HHOOK wheelHook_ = nullptr;
    inline static Hud* wheelOwner_ = nullptr;

    NOTIFYICONDATAW trayData() const {
        NOTIFYICONDATAW data{};
        data.cbSize = sizeof(data);
        data.hWnd = widgets_.front().window;
        data.uID = trayIconId;
        return data;
    }

    void addTrayIcon() const {
        auto data = trayData();
        data.uFlags = NIF_MESSAGE | NIF_ICON | NIF_TIP | NIF_SHOWTIP;
        data.uCallbackMessage = trayMessage;
        data.hIcon = appIcon_;
        wcscpy_s(data.szTip, L"Taaque HUD");
        if (Shell_NotifyIconW(NIM_ADD, &data)) {
            data.uVersion = NOTIFYICON_VERSION_4;
            Shell_NotifyIconW(NIM_SETVERSION, &data);
        }
    }

    void showTrayMenu(POINT anchor) {
        const auto menu = CreatePopupMenu();
        if (!menu) return;
        if (!timingLog_.path().empty()) {
            AppendMenuW(menu, MF_STRING, trayLogs, L"Ouvrir le dossier des &journaux");
        }
        AppendMenuW(menu, MF_STRING, trayExit, L"&Quitter Taaque HUD");
        const auto owner = widgets_.front().window;
        SetForegroundWindow(owner);
        const UINT command = TrackPopupMenu(menu, TPM_RETURNCMD | TPM_NONOTIFY | TPM_RIGHTBUTTON,
                                            anchor.x, anchor.y, 0, owner, nullptr);
        DestroyMenu(menu);
        PostMessageW(owner, WM_NULL, 0, 0);
        if (command == trayExit) PostQuitMessage(0);
        if (command == trayLogs) {
            ShellExecuteW(owner, L"open", timingLog_.path().parent_path().c_str(), nullptr, nullptr, SW_SHOWNORMAL);
        }
    }

    void toggleTestMode() {
        demo_ = !demo_;
        standaloneDemo_ = false;
        relativeTracker_.reset();
        started_ = GetTickCount64();
        pedalHistory_.clear();
        fuelTracker_ = {};
        demoTiming_ = {};
        demoLapCounters_ = {};
        tractionNotice_ = {};
        previousStartLights_ = -1;
        greenUntil_ = 0;
        radarPreviewUntil_ = 0;
        radarLoop_.stop();
        headlightFlashStarted_.reset();
        tick();
        if (customizeOpen_) showEditor();
    }

    std::filesystem::path profilePath(int id) const {
        return profileDirectory_ / (id == 1 ? std::wstring(L"layout.json")
                                             : L"layout-profile-" + std::to_wstring(id) + L".json");
    }

    bool profileExists(int id) const {
        std::error_code error;
        return std::filesystem::is_regular_file(profilePath(id), error);
    }

    std::vector<int> availableProfiles() const {
        std::vector<int> profiles;
        if (profileDirectory_.empty()) return profiles;
        for (int id = 1; id <= profileLimit; ++id) {
            if (profileExists(id)) profiles.push_back(id);
        }
        return profiles;
    }

    int nextProfileId(const std::vector<int>& profiles) const {
        if (profileDirectory_.empty()) return 0;
        for (int id = 1; id <= profileLimit; ++id) {
            if (!std::binary_search(profiles.begin(), profiles.end(), id)) return id;
        }
        return 0;
    }

    static int lastProfilePage(const std::vector<int>& profiles) {
        return std::max(0, static_cast<int>(profiles.size()) - 1) / profilesPerPage;
    }

    static std::wstring defaultProfileName(int id) {
        return id == 1 ? L"Par défaut" : L"Profil " + std::to_wstring(id);
    }

    std::wstring profileName(int id) const {
        return profileNames_[id].empty() ? defaultProfileName(id) : profileNames_[id];
    }

    void showActiveProfilePage() {
        const auto profiles = availableProfiles();
        const auto active = std::find(profiles.begin(), profiles.end(), activeProfile_);
        profilePage_ = active == profiles.end() ? 0 : static_cast<int>(active - profiles.begin()) / profilesPerPage;
    }

    void initializeProfiles() {
        wchar_t local[MAX_PATH]{};
        const DWORD length = GetEnvironmentVariableW(L"LOCALAPPDATA", local, MAX_PATH);
        if (!length || length >= MAX_PATH) return;
        profileDirectory_ = std::filesystem::path(local) / L"Taaque HUD";
        const auto profiles = availableProfiles();
        if (profiles.empty()) return;
        activeProfile_ = profiles.front();
        std::ifstream selected(profileDirectory_ / L"active-profile.txt");
        int id{};
        if ((selected >> id) && std::binary_search(profiles.begin(), profiles.end(), id)) activeProfile_ = id;
        for (int profile : profiles) {
            if (const auto layout = profileFile::read(profilePath(profile)); layout && layout->name) {
                profileNames_[profile] = *layout->name;
            }
        }
    }

    static bool writeProfileFile(const std::filesystem::path& path, const std::string& content, bool replace) {
        auto temporary = path;
        temporary += L".taaque-" + std::to_wstring(GetCurrentProcessId()) + L".tmp";
        const auto file = CreateFileW(temporary.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW,
                                      FILE_ATTRIBUTE_NORMAL, nullptr);
        if (file == INVALID_HANDLE_VALUE) return false;
        DWORD written = 0;
        const auto size = static_cast<DWORD>(content.size());
        const bool saved = WriteFile(file, content.data(), size, &written, nullptr) && written == size;
        CloseHandle(file);
        const DWORD flags = MOVEFILE_WRITE_THROUGH | (replace ? MOVEFILE_REPLACE_EXISTING : 0);
        if (saved && MoveFileExW(temporary.c_str(), path.c_str(), flags)) return true;
        DeleteFileW(temporary.c_str());
        return false;
    }

    bool saveActiveProfile(int id) const {
        return writeProfileFile(profileDirectory_ / L"active-profile.txt", std::to_string(id) + '\n', true);
    }

    bool selectProfile(int id, bool create) {
        if (profileDirectory_.empty() || id < 1 || id > profileLimit || id == activeProfile_) return false;
        if (create && (activeProfile_ == 0 || profileExists(id))) return false;
        const auto path = profilePath(id);
        const auto target = create ? std::optional<profileFile::Layout>{} : profileFile::read(path);
        if (!create && !target) return false;
        if (!saveLayout()) return false;
        if (create && !writeProfileFile(path, serializeLayout(defaultProfileName(id)), false)) return false;
        if (!saveActiveProfile(id)) {
            if (create) DeleteFileW(path.c_str());
            return false;
        }
        activeProfile_ = id;
        deltaMode_ = preferredDeltaMode_;
        capturingDeltaKey_ = false;
        profileNames_[id] = target && target->name ? *target->name : L"";
        if (!create) {
            displayOptions_ = defaultDisplayOptions;
            deltaColors_ = defaultColors;
            motecColors_ = defaultMotecColors;
            motecBackgroundColor_[0] = background;
            tireColors_ = defaultTireColors;
            pedalColors_ = defaultPedalColors;
            pedalInputColors_ = defaultPedalInputColors;
            for (auto& widget : widgets_) {
                widget.scale = widget.verticalScale = 1.0;
            }
            applyLayout(*target);
            widgets_[1].height = currentDeltaLayout().height;
            for (auto& widget : widgets_) place(widget, false);
        }
        tick();
        if (customizeOpen_) showEditor();
        return true;
    }

    bool createDefaultProfile(int id, const std::wstring& name) {
        const auto quoted = profileFile::quoteName(name);
        if (!quoted || profileDirectory_.empty() || id < 1 || id > profileLimit || profileExists(id)) return false;
        std::error_code error;
        std::filesystem::create_directories(profileDirectory_, error);
        if (error) return false;
        const auto path = profilePath(id);
        if (!writeProfileFile(path, "{\n  \"profileName\": " + *quoted + "\n}\n", false)) return false;
        if (selectProfile(id, false)) return true;
        DeleteFileW(path.c_str());
        return false;
    }

    static bool validPlacement(const std::vector<double>* values) {
        if (!values || (values->size() != 3 && values->size() != 4)) return false;
        const auto coordinate = [](double value) {
            return value >= std::numeric_limits<int>::min() && value <= std::numeric_limits<int>::max() &&
                   std::trunc(value) == value;
        };
        return coordinate((*values)[0]) && coordinate((*values)[1]) &&
               std::all_of(values->begin() + 2, values->end(), [](double scale) { return scale >= 0.65 && scale <= 2.5; });
    }

    void applyLayout(const profileFile::Layout& layout) {
        layoutScreen_.reset();
        if (const auto bounds = layout.position("hudScreenBounds"); bounds && bounds->size() == 4 &&
            std::all_of(bounds->begin(), bounds->end(), [](double value) {
                return std::abs(value) <= 1'000'000 && std::trunc(value) == value;
            }) && (*bounds)[0] < (*bounds)[2] && (*bounds)[1] < (*bounds)[3]) {
            layoutScreen_ = RECT{static_cast<LONG>((*bounds)[0]), static_cast<LONG>((*bounds)[1]),
                                 static_cast<LONG>((*bounds)[2]), static_cast<LONG>((*bounds)[3])};
        }
        for (std::size_t i = 0; i < displayOptions_.size(); ++i) {
            displayOptions_[i] = layout.option(optionNames[i]).value_or(defaultDisplayOptions[i]);
        }
        const auto readColors = [&layout](const auto& names, auto& colors) {
            for (std::size_t i = 0; i < colors.size(); ++i) {
                const auto value = layout.number(names[i]);
                if (value && *value >= 0 && *value <= 0xffffff && std::trunc(*value) == *value) {
                    colors[i] = static_cast<COLORREF>(*value);
                }
            }
        };
        readColors(colorNames, deltaColors_);
        readColors(motecColorNames, motecColors_);
        readColors(motecBackgroundNames, motecBackgroundColor_);
        readColors(tireColorNames, tireColors_);
        readColors(pedalColorNames, pedalColors_);
        readColors(pedalInputColorNames, pedalInputColors_);
        const auto readInteger = [&layout](const char* field, int fallback, int minimum, int maximum) {
            const auto value = layout.number(field);
            return value && *value >= minimum && *value <= maximum && std::trunc(*value) == *value
                ? static_cast<int>(*value) : fallback;
        };
        for (std::size_t i = 0; i < timingFonts_.size(); ++i) {
            const auto& options = fontOptions[i];
            timingFonts_[i].family = readInteger(options.familyKey, 0, 0, static_cast<int>(fontFamilies.size()) - 1);
            timingFonts_[i].size = readInteger(options.sizeKey, options.initial, options.minimum, options.maximum);
        }
        for (std::size_t i = 0; i < tireFontSizes_.size(); ++i) {
            const auto& option = tireFontOptions[i];
            tireFontSizes_[i] = readInteger(option.key, option.initial, option.minimum, option.maximum);
        }
        const int previousLead = readInteger("yellowLead", defaultShiftTolerance, 0, maxShiftOffset);
        shiftTolerance_ = readInteger("shiftToleranceRpm", previousLead, 0, maxShiftOffset);
        revLimiterWarning_ = readInteger("revLimiterWarningRpm", defaultRevLimiterWarning, 0, maxShiftOffset);
        revLimiterFlash_ = readInteger("revLimiterFlashRpm", defaultRevLimiterFlash, 0, maxShiftOffset);
        motecBackgroundOpacity_ = readInteger("motecBackgroundOpacity", 0, 0, 100);
        pedalSeconds_ = readInteger("pedalSeconds", defaultPedalSeconds, minPedalSeconds, maxPedalSeconds);
        radarTone_ = readInteger("radarTone", 0, 0, static_cast<int>(radarSounds::names.size()) - 1);
        radarMinDb_ = readInteger("radarMinDb", defaultRadarMinDb, radarQuietestDb, radarLoudestDb);
        radarMaxDb_ = readInteger("radarMaxDb", defaultRadarMaxDb, radarQuietestDb, radarLoudestDb);
        if (radarMinDb_ > radarMaxDb_) std::swap(radarMinDb_, radarMaxDb_);
        radarPreviewUntil_ = 0;
        preferredDeltaMode_ = static_cast<DeltaMode>(readInteger("deltaMode", 0, 0,
                                                               static_cast<int>(deltaModeLabels.size()) - 1));
        deltaMode_ = preferredDeltaMode_;
        deltaSwitchKey_ = readInteger("deltaSwitchKey", 0, 0, 255);
        if (!supportedDeltaKey(deltaSwitchKey_)) deltaSwitchKey_ = 0;
        deltaSwitchDown_ = deltaSwitchKey_ && keyDown(deltaSwitchKey_);
        wheelButtons_.close();
        deltaWheelButton_.reset();
        const auto deviceId = layout.text("deltaWheelId");
        const int wheelButton = readInteger("deltaWheelButton", -1, 0, 127);
        if (deviceId && wheelButton >= 0 && validWheelId(*deviceId)) {
            const auto deviceName = layout.text("deltaWheelName");
            deltaWheelButton_ = WheelButton{*deviceId, deviceName ? *deviceName : L"", static_cast<unsigned>(wheelButton)};
            deltaSwitchKey_ = 0;
            deltaSwitchDown_ = false;
        }
        for (std::size_t side = 0; side < relativeLimits_.size(); ++side) {
            relativeLimits_[side] = readInteger(relativeLimitKeys[side], defaultRelativeRows, 0, maxRelativeRows);
        }
        for (auto& widget : widgets_) {
            if (widget.kind == Kind::PedalInputs) sizePedalInputs(widget);
            if (widget.kind == Kind::Tires) widget.width = tireWidgetWidth();
            const auto values = layout.position(widget.name);
            if (!validPlacement(values)) {
                setDefaultPosition(widget);
                continue;
            }
            widget.x = static_cast<int>((*values)[0]);
            widget.y = static_cast<int>((*values)[1]);
            widget.scale = (*values)[2];
            widget.verticalScale = values->back();
        }
        alignLayoutToScreenMode();
    }

    std::string serializeLayout(std::wstring_view name) const {
        std::ostringstream file;
        file.imbue(std::locale::classic());
        file << "{\n";
        if (const auto encoded = profileFile::quoteName(name)) file << "  \"profileName\": " << *encoded << ",\n";
        if (layoutScreen_) {
            const auto& bounds = *layoutScreen_;
            file << "  \"hudScreenBounds\": [" << bounds.left << ", " << bounds.top << ", "
                 << bounds.right << ", " << bounds.bottom << "],\n";
        }
        for (std::size_t i = 0; i < widgets_.size(); ++i) {
            const auto& widget = widgets_[i];
            file << "  \"" << widget.name << "\": [" << widget.x << ", " << widget.y
                 << ", " << widget.scale << ", " << widget.verticalScale << "],\n";
        }
        for (std::size_t i = 0; i < displayOptions_.size(); ++i) {
            file << "  \"" << optionNames[i] << "\": " << (displayOptions_[i] ? "true" : "false")
                 << ",\n";
        }
        for (std::size_t i = 0; i < deltaColors_.size(); ++i) {
            file << "  \"" << colorNames[i] << "\": " << deltaColors_[i] << ",\n";
        }
        for (std::size_t i = 0; i < motecColors_.size(); ++i) {
            file << "  \"" << motecColorNames[i] << "\": " << motecColors_[i] << ",\n";
        }
        for (std::size_t i = 0; i < tireColors_.size(); ++i) {
            file << "  \"" << tireColorNames[i] << "\": " << tireColors_[i] << ",\n";
        }
        for (std::size_t i = 0; i < tireFontSizes_.size(); ++i) {
            file << "  \"" << tireFontOptions[i].key << "\": " << tireFontSizes_[i] << ",\n";
        }
        for (std::size_t i = 0; i < timingFonts_.size(); ++i) {
            file << "  \"" << fontOptions[i].familyKey << "\": " << timingFonts_[i].family << ",\n"
                 << "  \"" << fontOptions[i].sizeKey << "\": " << timingFonts_[i].size << ",\n";
        }
        for (std::size_t i = 0; i < pedalColors_.size(); ++i) {
            file << "  \"" << pedalColorNames[i] << "\": " << pedalColors_[i] << ",\n";
        }
        for (std::size_t i = 0; i < pedalInputColors_.size(); ++i) {
            file << "  \"" << pedalInputColorNames[i] << "\": " << pedalInputColors_[i] << ",\n";
        }
        if (deltaWheelButton_) {
            if (const auto id = profileFile::quoteName(deltaWheelButton_->deviceId)) {
                file << "  \"deltaWheelId\": " << *id << ",\n"
                     << "  \"deltaWheelButton\": " << deltaWheelButton_->index << ",\n";
                if (const auto deviceName = profileFile::quoteName(deltaWheelButton_->deviceName)) {
                    file << "  \"deltaWheelName\": " << *deviceName << ",\n";
                }
            }
        }
        file << "  \"pedalSeconds\": " << pedalSeconds_ << ",\n"
             << "  \"radarTone\": " << radarTone_ << ",\n"
             << "  \"radarMinDb\": " << radarMinDb_ << ",\n"
             << "  \"radarMaxDb\": " << radarMaxDb_ << ",\n"
             << "  \"deltaMode\": " << static_cast<int>(preferredDeltaMode_) << ",\n"
             << "  \"deltaSwitchKey\": " << deltaSwitchKey_ << ",\n"
             << "  \"" << relativeLimitKeys[0] << "\": " << relativeLimits_[0] << ",\n"
             << "  \"" << relativeLimitKeys[1] << "\": " << relativeLimits_[1] << ",\n"
             << "  \"shiftToleranceRpm\": " << shiftTolerance_ << ",\n"
             << "  \"revLimiterWarningRpm\": " << revLimiterWarning_ << ",\n"
             << "  \"revLimiterFlashRpm\": " << revLimiterFlash_ << ",\n"
             << "  \"motecBackgroundOpacity\": " << motecBackgroundOpacity_ << ",\n"
             << "  \"motecBackgroundColor\": " << motecBackgroundColor_[0] << "\n";
        file << "}\n";
        return file.str();
    }

    bool saveLayout() const {
        if (activeProfile_ == 0) return true;
        if (profileDirectory_.empty()) return false;
        std::error_code error;
        std::filesystem::create_directories(profileDirectory_, error);
        return writeProfileFile(profilePath(activeProfile_), serializeLayout(profileName(activeProfile_)), true);
    }

    std::optional<std::string> namedProfileContent(int id, std::wstring_view name) const {
        if (id == activeProfile_) return serializeLayout(name);
        const auto layout = profileFile::read(profilePath(id));
        return layout ? profileFile::withName(*layout, name) : std::nullopt;
    }

    bool renameProfile(int id, const std::wstring& name) {
        if (!profileFile::quoteName(name)) return false;
        const auto content = namedProfileContent(id, name);
        if (!content || !writeProfileFile(profilePath(id), *content, true)) return false;
        profileNames_[id] = name;
        return true;
    }

    bool exportProfile(int id, const std::filesystem::path& destination) const {
        if (_wcsicmp(destination.extension().c_str(), L".json") != 0) return false;
        std::error_code error;
        if (std::filesystem::equivalent(destination.parent_path(), profileDirectory_, error)) {
            const auto filename = destination.filename();
            for (int profile = 1; profile <= profileLimit; ++profile) {
                if (_wcsicmp(filename.c_str(), profilePath(profile).filename().c_str()) == 0) return false;
            }
        }
        const auto content = namedProfileContent(id, profileName(id));
        return content && writeProfileFile(destination, *content, true);
    }

    const wchar_t* importProfile(int id, const std::filesystem::path& source) {
        const auto layout = profileFile::read(source);
        if (!layout || !std::any_of(widgets_.begin(), widgets_.end(), [&](const Widget& widget) {
                return validPlacement(layout->position(widget.name));
            })) return L"Ce fichier ne contient pas de profil Taaque HUD valide.";
        auto name = layout->name.value_or(profileDialogs::trimName(source.stem().wstring()));
        if (!profileFile::quoteName(name)) name = defaultProfileName(id);
        const auto content = profileFile::withName(*layout, name);
        const auto target = profilePath(id);
        std::error_code error;
        std::filesystem::create_directories(profileDirectory_, error);
        if (!content || error || !writeProfileFile(target, *content, false)) {
            return L"Impossible d’importer le profil.";
        }
        if (!selectProfile(id, false)) {
            DeleteFileW(target.c_str());
            return L"Impossible d’activer le profil importé.";
        }
        return nullptr;
    }

    void sizePedalInputs(Widget& widget) const {
        const bool vertical = displayOptions_[PedalInputsVertical];
        widget.width = vertical ? verticalPedalWidth : pedalInputsWidth;
        widget.height = vertical ? verticalPedalHeight : pedalInputsHeight;
    }

    int tireColumnWidth() const {
        return tireBaseColumnWidth + 4 * std::max(0, tireFontSizes_[TireTemperatureFont] - tireFontOptions[TireTemperatureFont].initial);
    }

    int tireWidgetWidth() const {
        return tiresBaseWidth + 6 * (tireColumnWidth() - tireBaseColumnWidth);
    }

    int hudScreenIndex() const {
        if (hudScreenDevice_.empty()) return 0;
        const auto display = std::find_if(displays_.begin(), displays_.end(), [this](const auto& candidate) {
            return candidate.device == hudScreenDevice_;
        });
        return display == displays_.end() ? -1 : 1 + static_cast<int>(display - displays_.begin());
    }

    const hudDisplays::Display* outputDisplay() const {
        if (hudScreenDevice_.empty() || displays_.empty()) return nullptr;
        const int index = hudScreenIndex();
        return index > 0 ? &displays_[index - 1] : &displays_.front();
    }

    static SIZE widgetSize(const Widget& widget) {
        return {std::lround(widget.width * widget.scale), std::lround(widget.height * widget.verticalScale)};
    }

    void alignLayoutToScreenMode(const hudDisplays::Display* previousDisplay = nullptr) {
        const auto display = outputDisplay();
        if (display && !layoutScreen_) {
            for (auto& widget : widgets_) {
                const POINT position{widget.x, widget.y};
                MONITORINFO source{};
                source.cbSize = sizeof(source);
                const auto monitor = MonitorFromPoint(position, MONITOR_DEFAULTTONEAREST);
                const auto size = widgetSize(widget);
                const auto relocated = GetMonitorInfoW(monitor, &source)
                    ? hudDisplays::relocate(position, size, source.rcWork, display->work)
                    : hudDisplays::constrain(position, size, display->work);
                widget.x = relocated.x;
                widget.y = relocated.y;
            }
            layoutScreen_ = display->work;
        } else if (hudScreenDevice_.empty() && layoutScreen_) {
            MONITORINFO source{};
            source.cbSize = sizeof(source);
            const auto monitor = MonitorFromRect(&*layoutScreen_, MONITOR_DEFAULTTONEAREST);
            const bool available = previousDisplay || GetMonitorInfoW(monitor, &source);
            if (available) {
                const RECT& area = previousDisplay ? previousDisplay->work : source.rcWork;
                for (auto& widget : widgets_) {
                    const auto position = hudDisplays::relocate({widget.x, widget.y}, widgetSize(widget),
                                                                 *layoutScreen_, area);
                    widget.x = position.x;
                    widget.y = position.y;
                }
            }
            layoutScreen_.reset();
        }
    }

    void updateDisplayPlacement() {
        for (auto& widget : widgets_) place(widget, false);
        if (IsWindowVisible(customize_.window)) showCustomizeButton();
        if (IsWindowVisible(notice_.window)) showLockNotice();
        if (customizeOpen_) showEditor();
    }

    void selectHudScreen(int index) {
        if (index < 0 || index > static_cast<int>(displays_.size())) return;
        const std::wstring device = index == 0 ? L"" : displays_[index - 1].device;
        const auto previousDisplay = outputDisplay();
        const auto quoted = profileFile::quoteName(device);
        const auto preference = quoted ? "{\"device\": " + *quoted + "}\n" : "{}\n";
        std::error_code error;
        if (!profileDirectory_.empty()) std::filesystem::create_directories(profileDirectory_, error);
        if (profileDirectory_.empty() || error || !writeProfileFile(profileDirectory_ / L"hud-display.json", preference, true)) {
            profileFeedback(L"Impossible d’enregistrer l’écran du HUD.", true);
            return;
        }
        hudScreenDevice_ = device;
        alignLayoutToScreenMode(previousDisplay);
        updateDisplayPlacement();
        if (!saveLayout()) profileFeedback(L"Impossible d’enregistrer la disposition des widgets.", true);
    }

    void setDefaultPosition(Widget& widget) const {
        const auto area = layoutScreen_.value_or(RECT{0, 0, GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN)});
        const int screenWidth = area.right - area.left, screenHeight = area.bottom - area.top;
        const int centered = (screenWidth - widget.width) / 2;
        switch (widget.kind) {
        case Kind::Best: widget.x = 40; widget.y = 65; break;
        case Kind::LastLap: widget.x = 40; widget.y = 168; break;
        case Kind::Relative: widget.x = 40; widget.y = 250; break;
        case Kind::Damage:
            widget.x = std::max(40, screenWidth - raceInfoWidth - widget.width - 36);
            widget.y = 30;
            break;
        case Kind::Delta: widget.x = centered; widget.y = screenHeight * 2 / 5; break;
        case Kind::DeltaMode: widget.x = centered; widget.y = std::max(0, screenHeight * 2 / 5 - widget.height - 8); break;
        case Kind::Motec: widget.x = centered; widget.y = screenHeight * 7 / 10; break;
        case Kind::Tires: widget.x = 40; widget.y = screenHeight * 3 / 4; break;
        case Kind::PedalGraph: widget.x = centered; widget.y = std::max(0, screenHeight * 7 / 10 - widget.height - 12); break;
        case Kind::PedalInputs:
            widget.x = std::max(0, screenWidth / 2 - pedalGraphWidth / 2 - 12 - widget.width);
            widget.y = std::max(0, screenHeight * 7 / 10 - pedalGraphHeight - 12 + (pedalGraphHeight - widget.height) / 2);
            break;
        case Kind::Fuel:
            widget.x = std::max(0, screenWidth - widget.width - 24);
            widget.y = std::max(0, screenHeight - widget.height - 40);
            break;
        case Kind::General:
            widget.x = std::max(0, screenWidth - widget.width - 24);
            widget.y = std::max(0, screenHeight - widget.height - 164);
            break;
        case Kind::Radar:
            widget.x = std::max(0, screenWidth - widget.width - 38);
            widget.y = screenHeight / 2 - widget.height / 2;
            break;
        case Kind::StartLights: widget.x = centered; widget.y = screenHeight / 5; break;
        case Kind::RaceInfo:
            widget.x = std::max(0, screenWidth - widget.width - 24);
            widget.y = 65;
            break;
        default: return;
        }
        widget.x += area.left;
        widget.y += area.top;
    }

    void resetEditedWidget() {
        auto& widget = widgets_[editedWidget_];
        const auto visibility = widgetOptions[editedWidget_];
        displayOptions_[visibility] = defaultDisplayOptions[visibility];
        switch (widget.kind) {
        case Kind::Delta:
            for (const auto option : deltaOptions) displayOptions_[option] = defaultDisplayOptions[option];
            deltaColors_ = defaultColors;
            for (std::size_t i = 0; i < timingFonts_.size(); ++i) timingFonts_[i] = {0, fontOptions[i].initial};
            widget.height = currentDeltaLayout().height;
            break;
        case Kind::DeltaMode:
            deltaSwitchKey_ = 0;
            deltaWheelButton_.reset();
            capturingDeltaKey_ = deltaSwitchDown_ = false;
            deltaMode_ = preferredDeltaMode_ = DeltaMode::SessionBest;
            break;
        case Kind::Motec:
            motecColors_ = defaultMotecColors;
            motecBackgroundColor_[0] = background;
            motecBackgroundOpacity_ = 0;
            shiftTolerance_ = defaultShiftTolerance;
            revLimiterWarning_ = defaultRevLimiterWarning;
            revLimiterFlash_ = defaultRevLimiterFlash;
            break;
        case Kind::Tires:
            tireColors_ = defaultTireColors;
            for (std::size_t i = 0; i < tireFontSizes_.size(); ++i) tireFontSizes_[i] = tireFontOptions[i].initial;
            widget.width = tireWidgetWidth();
            break;
        case Kind::PedalGraph:
            pedalColors_ = defaultPedalColors;
            pedalSeconds_ = defaultPedalSeconds;
            break;
        case Kind::PedalInputs:
            displayOptions_[PedalInputsVertical] = defaultDisplayOptions[PedalInputsVertical];
            pedalInputColors_ = defaultPedalInputColors;
            sizePedalInputs(widget);
            break;
        case Kind::Radar:
            for (const auto option : radarOptions) displayOptions_[option] = defaultDisplayOptions[option];
            radarTone_ = 0;
            radarMinDb_ = defaultRadarMinDb;
            radarMaxDb_ = defaultRadarMaxDb;
            radarPreviewUntil_ = 0;
            break;
        case Kind::Relative:
            relativeLimits_.fill(defaultRelativeRows);
            break;
        default:
            break;
        }
        widget.scale = widget.verticalScale = 1.0;
        setDefaultPosition(widget);
        place(widget, false);
        saveLayout();
        updateVisibility();
        refreshEditor();
    }

    void place(Widget& widget, bool raise = true) {
        auto size = widgetSize(widget);
        POINT position{widget.x, widget.y};
        if (const auto display = outputDisplay(); display && layoutScreen_) {
            const auto& area = display->work;
            position = hudDisplays::relocate(position, size, *layoutScreen_, area);
            const double fit = std::min({1.0, double(area.right - area.left) / size.cx,
                                        double(area.bottom - area.top) / size.cy});
            size = {std::max(1L, std::lround(size.cx * fit)), std::max(1L, std::lround(size.cy * fit))};
        } else {
            const LONG left = GetSystemMetrics(SM_XVIRTUALSCREEN), top = GetSystemMetrics(SM_YVIRTUALSCREEN);
            const RECT desktop{left, top, left + GetSystemMetrics(SM_CXVIRTUALSCREEN), top + GetSystemMetrics(SM_CYVIRTUALSCREEN)};
            position = hudDisplays::constrain(position, size, desktop);
            const RECT bounds{position.x, position.y, position.x + size.cx, position.y + size.cy};
            if (!MonitorFromRect(&bounds, MONITOR_DEFAULTTONULL)) {
                MONITORINFO info{};
                info.cbSize = sizeof(info);
                if (GetMonitorInfoW(MonitorFromRect(&bounds, MONITOR_DEFAULTTONEAREST), &info)) {
                    position = hudDisplays::constrain(position, size, info.rcMonitor);
                }
            }
            widget.x = position.x;
            widget.y = position.y;
        }
        SetWindowPos(widget.window, HWND_TOPMOST, position.x, position.y, size.cx, size.cy,
                     SWP_NOACTIVATE | (raise ? 0 : SWP_NOZORDER));
        InvalidateRect(widget.window, nullptr, FALSE);
    }

    void moveWidget(Widget& widget) {
        POINT cursor{};
        if (!GetCursorPos(&cursor)) return;
        POINT position{cursor.x - widget.grab.x, cursor.y - widget.grab.y};
        if (const auto display = outputDisplay(); display && layoutScreen_) {
            position = hudDisplays::relocate(position, widgetSize(widget), display->work, *layoutScreen_);
        }
        widget.x = position.x;
        widget.y = position.y;
        place(widget);
    }

    int editorDimensionAt(POINT screenPoint) const {
        if (profilePageOpen_) return -1;
        ScreenToClient(editor_.window, &screenPoint);
        const double x = screenPoint.x / editor_.scale;
        const double y = screenPoint.y / editor_.scale;
        if (x < 173 || x >= 421 || y < 275 || y >= 350) return -1;
        return y < 312 ? 0 : 1;
    }

    HWND wheelTarget(POINT point) const {
        const auto window = WindowFromPoint(point);
        if (window && window == editor_.window && (desktopEditor_ || (edit_ && visible_))) {
            return editorDimensionAt(point) >= 0 ? window : nullptr;
        }
        if (!edit_ || !visible_) return nullptr;
        for (const auto& widget : widgets_) {
            if (widget.window == window && !widget.dragging) return window;
        }
        return nullptr;
    }

    static LRESULT CALLBACK routeWheel(int code, WPARAM message, LPARAM data) {
        if (code == HC_ACTION && message == WM_MOUSEWHEEL && wheelOwner_) {
            const auto& mouse = *reinterpret_cast<const MSLLHOOKSTRUCT*>(data);
            if (const auto window = wheelOwner_->wheelTarget(mouse.pt)) {
                const auto position = MAKELPARAM(mouse.pt.x, mouse.pt.y);
                if (PostMessageW(window, WM_MOUSEWHEEL, mouse.mouseData, position)) return 1;
            }
        }
        return CallNextHookEx(nullptr, code, message, data);
    }

    void updateWheelHook(bool enable) {
        if (enable) {
            wheelHook_ = SetWindowsHookExW(WH_MOUSE_LL, routeWheel, GetModuleHandleW(nullptr), 0);
            if (wheelHook_) wheelOwner_ = this;
        } else if (wheelHook_) {
            UnhookWindowsHookEx(wheelHook_);
            wheelHook_ = nullptr;
            wheelOwner_ = nullptr;
        }
    }

    void resizeFromWheel(Widget& target, POINT point, int delta) {
        if (delta == 0 || wheelTarget(point) != target.window) return;
        const double factor = std::pow(1.1, delta / double(WHEEL_DELTA));
        const auto resize = [factor](double& scale) { scale = std::clamp(scale * factor, 0.65, 2.5); };
        if (target.kind == Kind::Editor) {
            auto& widget = widgets_[editedWidget_];
            resize(editorDimensionAt(point) == 0 ? widget.scale : widget.verticalScale);
            place(widget);
            if (!desktopEditor_) {
                SetWindowPos(editor_.window, HWND_TOPMOST, 0, 0, 0, 0,
                             SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
            }
            refreshEditor();
        } else {
            resize(target.scale);
            resize(target.verticalScale);
            place(target);
        }
        saveLayout();
    }

    void applyMode(Widget& widget) const {
        const auto style = GetWindowLongPtrW(widget.window, GWL_EXSTYLE) | WS_EX_NOACTIVATE;
        SetWindowLongPtrW(widget.window, GWL_EXSTYLE,
                          edit_ ? style & ~WS_EX_TRANSPARENT : style | WS_EX_TRANSPARENT);
        if (widget.dragging) saveLayout();
        widget.dragging = false;
        if (GetCapture() == widget.window) ReleaseCapture();
        InvalidateRect(widget.window, nullptr, FALSE);
    }

    Frame preview() {
        const double elapsed = (GetTickCount64() - started_) / 1000.0;
        constexpr double demoLapSeconds = 18.0;
        Frame result{};
        result.lap = 1 + static_cast<int>(elapsed / demoLapSeconds);
        result.pitStops = result.lap / 4;
        result.valid = true;
        const float scenario = static_cast<float>(std::fmod(elapsed, 12.0));
        const auto sectorTimes = [](int lap) {
            return std::array{30.871f, 25.918f, 34.563f + (lap % 2) * 0.2f};
        };
        const auto times = sectorTimes(result.lap);
        const auto progress = static_cast<float>(std::fmod(elapsed, demoLapSeconds) / demoLapSeconds);
        result.currentLap = std::max(0.001f, progress * (times[0] + times[1] + times[2]));
        result.trackSector = 1;
        if (*result.currentLap >= times[0]) {
            result.current[0] = times[0];
            result.trackSector = 2;
        }
        if (*result.currentLap >= times[0] + times[1]) {
            result.current[1] = times[1];
            result.trackSector = 3;
        }
        const int tractionLevel = 2 + (static_cast<int>(elapsed / 8.0) % 3);
        result.raceInfo = {scenario >= 4.f, scenario >= 8.f, 135, 200, 40.f + 10.f * tractionLevel};
        result.startLights = scenario < 5.f ? 1 + static_cast<int>(scenario) : (scenario < 7.f ? 6 : -1);
        result.radar.cars[0] = {3.4f, 42.f - scenario * 7.f};
        result.radar.cars[1] = {-8.f, -42.f + scenario * 7.f};
        result.radar.count = 2;
        const int headlights = scenario < 2.f ? 0 : (scenario < 8.f ? headlightsOn : headlightsStrobing);
        result.vehicle = {2, 1, tractionLevel, headlights, 58.5f, 93.f, BoostState::Ready, BoostState::Idle};
        result.best = 92.614f;
        result.personalBest = 93.214f;
        result.delta = static_cast<float>(std::sin(elapsed * 0.9) * 1.65);
        result.reference = {31.210f, 26.225f, 34.503f};
        result.records = {30.620f, 26.018f, 34.390f};
        const auto previous = sectorTimes(result.lap - 1);
        result.previous = {previous[0], previous[1], previous[2]};
        result.previousLap = previous[0] + previous[1] + previous[2];
        result.lastLapValid = true;
        result.maxEngineRpm = 9200.f;
        result.speedKmh = 84.f + static_cast<float>(std::fmod(elapsed * 12, 160.0));
        result.shiftRpm = 8300.f;
        const int demoGear = 2 + (static_cast<int>(elapsed / 2.5) % 5);
        result.gear = demoGear;
        result.engineRpm = 3400.f + static_cast<float>(std::fmod(elapsed, 2.5) / 2.5) * 5500.f;
        const float phase = static_cast<float>(std::fmod(elapsed, 4.0));
        result.pedals = {std::clamp((phase - 1.3f) * 0.7f, 0.f, 1.f),
                         std::clamp(0.8f - std::abs(phase - 0.65f), 0.f, 1.f),
                         phase > 2.4f && phase < 2.85f, phase > 0.45f && phase < 0.8f,
                         std::clamp(1.f - std::abs(phase - 1.2f) * 3.f, 0.f, 1.f)};
        const auto demoLaps = static_cast<float>(elapsed / demoLapSeconds);
        result.fuel = {{std::max(0.f, 18.4f - demoLaps * 2.8f), 2.8f},
                       {std::max(0.f, 61.f - demoLaps * 9.f), 9.f}, progress, {}, 12, 1, true};
        result.tires = sampleTires;
        const float heat = static_cast<float>(std::sin(elapsed * 0.7)) * 2.3f;
        for (auto& tire : result.tires) {
            for (auto& band : tire.tread) *band += heat;
            *tire.pressure += heat * 0.14f;
            *tire.dust *= 1.f - static_cast<float>(std::fmod(elapsed, 10.0) / 10.0);
            *tire.brakeTemp += heat * 28.f;
        }
        status_ = L"Mode démonstration";
        return result;
    }

    static std::wstring processName(DWORD pid) {
        const auto process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
        if (!process) return {};
        wchar_t path[1024]{};
        DWORD length = static_cast<DWORD>(std::size(path));
        const bool gotPath = QueryFullProcessImageNameW(process, 0, path, &length) != FALSE;
        CloseHandle(process);
        if (!gotPath) return {};
        const auto separator = wcsrchr(path, L'\\');
        return separator ? separator + 1 : path;
    }

    static bool isRaceRoomProcess(DWORD pid) {
        const auto name = processName(pid);
        return _wcsicmp(name.c_str(), L"RRRE64.exe") == 0 || _wcsicmp(name.c_str(), L"RRRE.exe") == 0;
    }

    static bool displayedBounds(HWND window, RECT& bounds) {
        if (!IsWindowVisible(window) || IsIconic(window)) return false;
        DWORD cloaked = 0;
        if (SUCCEEDED(DwmGetWindowAttribute(window, DWMWA_CLOAKED, &cloaked, sizeof(cloaked))) && cloaked) {
            return false;
        }
        if (FAILED(DwmGetWindowAttribute(window, DWMWA_EXTENDED_FRAME_BOUNDS, &bounds, sizeof(bounds))) &&
            !GetWindowRect(window, &bounds)) return false;
        return !IsRectEmpty(&bounds) && MonitorFromRect(&bounds, MONITOR_DEFAULTTONULL);
    }

    static bool coversGame(HWND window, const RECT& bounds, const RECT& overlap) {
        const auto style = GetWindowLongPtrW(window, GWL_EXSTYLE);
        if (style & (WS_EX_TRANSPARENT | WS_EX_TOOLWINDOW)) return false;
        if ((style & WS_EX_NOACTIVATE) && !(style & WS_EX_APPWINDOW)) return false;
        if (style & WS_EX_LAYERED) {
            BYTE alpha{};
            DWORD flags{};
            const bool uniformOpacity = GetLayeredWindowAttributes(window, nullptr, &alpha, &flags) != FALSE;
            if (uniformOpacity && (flags & LWA_ALPHA) && alpha == 0) return false;
            // A per-pixel overlay without an application frame or title can have a full-screen rectangle.
            if (!uniformOpacity && !(style & WS_EX_APPWINDOW) && GetForegroundWindow() != window &&
                (GetWindowLongPtrW(window, GWL_STYLE) & WS_CAPTION) != WS_CAPTION && !GetWindowTextLengthW(window)) {
                return false;
            }
        }

        const auto dpi = GetDpiForWindow(window);
        const int margin = MulDiv(8, dpi ? static_cast<int>(dpi) : 96, 96);
        const auto width = overlap.right - overlap.left, height = overlap.bottom - overlap.top;
        // Ignore a window's thin fringe extending onto a neighbouring screen.
        return !(width <= margin && width < bounds.right - bounds.left) &&
               !(height <= margin && height < bounds.bottom - bounds.top);
    }

    RaceExposure raceRoomExposure() {
        RECT raceBounds{};
        DWORD pid = 0;
        if (!raceWindow_ || !GetWindowThreadProcessId(raceWindow_, &pid) || pid != racePid_ ||
            !displayedBounds(raceWindow_, raceBounds)) {
            raceWindow_ = nullptr;
            const auto now = GetTickCount64();
            if (now < nextRaceWindowSearch_) return RaceExposure::WindowUnavailable;
            nextRaceWindowSearch_ = now + 300;
            struct Candidate { HWND window = nullptr; DWORD pid = 0; LONGLONG area = 0; } best;
            EnumWindows([](HWND window, LPARAM data) -> BOOL {
                auto& candidate = *reinterpret_cast<Candidate*>(data);
                RECT bounds{};
                if (GetWindow(window, GW_OWNER) || !displayedBounds(window, bounds)) return TRUE;
                const auto area = static_cast<LONGLONG>(bounds.right - bounds.left) * (bounds.bottom - bounds.top);
                if (area <= candidate.area) return TRUE;
                DWORD owner = 0;
                if (GetWindowThreadProcessId(window, &owner) && isRaceRoomProcess(owner)) {
                    candidate = {window, owner, area};
                }
                return TRUE;
            }, reinterpret_cast<LPARAM>(&best));
            raceWindow_ = best.window;
            racePid_ = best.pid;
            if (!raceWindow_ || !displayedBounds(raceWindow_, raceBounds)) return RaceExposure::WindowUnavailable;
        }

        RECT client{};
        POINT origin{};
        if (GetClientRect(raceWindow_, &client) && ClientToScreen(raceWindow_, &origin)) {
            OffsetRect(&client, origin.x, origin.y);
            if (!IntersectRect(&raceBounds, &raceBounds, &client) ||
                !MonitorFromRect(&raceBounds, MONITOR_DEFAULTTONULL)) return RaceExposure::WindowUnavailable;
        }

        const DWORD hudPid = GetCurrentProcessId();
        const HWND shell = GetShellWindow();
        HWND window = GetWindow(raceWindow_, GW_HWNDPREV);
        for (int visited = 0; window && visited < 4096; ++visited, window = GetWindow(window, GW_HWNDPREV)) {
            DWORD owner = 0;
            GetWindowThreadProcessId(window, &owner);
            if (!owner || owner == racePid_ || (owner == hudPid && !(desktopEditor_ && window == editor_.window))) continue;
            RECT bounds{}, intersection{};
            if (!displayedBounds(window, bounds) || !IntersectRect(&intersection, &raceBounds, &bounds) ||
                !MonitorFromRect(&intersection, MONITOR_DEFAULTTONULL)) continue;
            wchar_t className[64]{};
            GetClassNameW(window, className, static_cast<int>(std::size(className)));
            if (wcscmp(className, L"Shell_TrayWnd") == 0 || wcscmp(className, L"Shell_SecondaryTrayWnd") == 0) continue;
            // Show Desktop raises the shell's desktop surface above windows it cannot minimize.
            if (window == shell || wcscmp(className, L"Progman") == 0) return RaceExposure::Desktop;
            if (wcscmp(className, L"WorkerW") == 0) {
                const auto icons = FindWindowExW(window, nullptr, L"SHELLDLL_DefView", nullptr);
                if (icons && IsWindowVisible(icons)) return RaceExposure::Desktop;
                continue;
            }
            if (coversGame(window, bounds, intersection)) {
                coveringWindow_ = window;
                coveringSize_ = {intersection.right - intersection.left, intersection.bottom - intersection.top};
                return RaceExposure::Covered;
            }
        }
        return window ? RaceExposure::WindowUnavailable : RaceExposure::Uncovered;
    }

    static bool radarClose(const RadarCar& car) {
        return std::abs(car.lateral) <= 4.5f && std::abs(car.ahead) <= 9.f;
    }

    float radarRangeFraction(const RadarCar& car) const {
        if (!std::isfinite(car.lateral) || !std::isfinite(car.ahead)) return std::numeric_limits<float>::infinity();
        if (displayOptions_[RadarRound]) return std::hypot(car.lateral, car.ahead) / 30.f;
        return std::max(std::abs(car.lateral) / 12.f, std::abs(car.ahead) / 30.f);
    }

    bool radarInRange(const RadarCar& car) const { return radarRangeFraction(car) <= 1.f; }

    int displayedStartLights() const {
        if (!frame_) return -1;
        if (frame_->startLights >= 1 && frame_->startLights <= 5) return frame_->startLights;
        return greenUntil_ && GetTickCount64() < greenUntil_ ? 6 : -1;
    }

    void resetShiftAdvice() {
        shiftAdvisor_.reset();
        shiftContext_.reset();
        lastShiftTick_ = lastShiftGear_ = gearSinceTick_ = -1;
    }

    void updateShiftAdvice(Frame& frame) {
        if (frame.modelId <= 0 || frame.simulationTicks < 0) {
            if (shiftContext_) resetShiftAdvice();
            return;
        }
        const auto context = std::make_tuple(frame.session, frame.modelId, frame.vehicle.engineMap);
        if (shiftContext_ != context || frame.simulationTicks < lastShiftTick_) {
            resetShiftAdvice();
            shiftContext_ = context;
        }
        const int gear = frame.gear.value_or(-1);
        if (frame.simulationTicks != lastShiftTick_) {
            lastShiftTick_ = frame.simulationTicks;
            if (gear != lastShiftGear_) {
                lastShiftGear_ = gear;
                gearSinceTick_ = frame.simulationTicks;
            }
            const auto& pedals = frame.pedals;
            const float throttle = pedals.throttle.value_or(0.f);
            const float left = std::abs(frame.rearWheelAngularSpeed[0]);
            const float right = std::abs(frame.rearWheelAngularSpeed[1]);
            const float mean = (left + right) * 0.5f;
            if (gear > 0 && lastShiftTick_ - gearSinceTick_ >= 60 && frame.engineRpm &&
                throttle >= 0.98f && pedals.brake.value_or(1.f) <= 0.025f &&
                frame.clutch >= 0.f && frame.clutch < 0.025f && !pedals.tractionActive &&
                std::abs(frame.steering) <= 0.16f && mean > 10.f && std::abs(left - right) < mean * 0.045f &&
                std::isfinite(frame.engineTorque) && frame.engineTorque > 0.0) {
                shiftAdvisor_.observe(gear, *frame.engineRpm, mean, static_cast<float>(frame.engineTorque), throttle);
            }
        }
        if (gear > 0 && (frame.numGears <= 0 || gear < frame.numGears)) {
            const auto target = shiftAdvisor_.upshiftRpm(gear);
            if (target && (!frame.maxEngineRpm || *target <= *frame.maxEngineRpm)) {
                frame.advisedShiftRpm = target;
            }
        }
    }

    RelativeDisplay relativePreview() const {
        RelativeDisplay display;
        const auto player = sampleRelative.begin() + maxRelativeRows;
        display.rows.assign(player - relativeLimits_[0], player + 1 + relativeLimits_[1]);
        return display;
    }

    void advanceDeltaMode() {
        deltaMode_ = static_cast<DeltaMode>((static_cast<std::size_t>(deltaMode_) + 1) % deltaModeLabels.size());
        if (customizeOpen_) refreshEditor();
    }

    void updateDeltaShortcut() {
        const bool modifiers = keyDown(VK_CONTROL) || keyDown(VK_SHIFT) || keyDown(VK_MENU) ||
                               keyDown(VK_LWIN) || keyDown(VK_RWIN);
        const std::vector<WheelButton>* wheelPresses = nullptr;
        if (capturingDeltaKey_ || deltaWheelButton_) wheelPresses = &wheelButtons_.poll(widgets_.front().window);
        else wheelButtons_.close();
        if (capturingDeltaKey_) {
            const bool canCapture = desktopEditor_ ? GetForegroundWindow() == editor_.window : visible_ && edit_;
            if (!canCapture || !customizeOpen_ || profilePageOpen_ || editedWidget_ != deltaModeWidgetIndex || keyDown(VK_ESCAPE)) {
                capturingDeltaKey_ = false;
                if (customizeOpen_) refreshEditor();
            } else {
                const auto button = std::find_if(wheelPresses->begin(), wheelPresses->end(),
                    [](const WheelButton& value) { return value.rising; });
                if (button != wheelPresses->end()) {
                    deltaWheelButton_ = *button;
                    deltaSwitchKey_ = 0;
                    deltaSwitchDown_ = capturingDeltaKey_ = false;
                    saveLayout();
                    refreshEditor();
                    return;
                }
                for (int key = 0; key < static_cast<int>(deltaCaptureKeys_.size()); ++key) {
                    if (!supportedDeltaKey(key)) continue;
                    const bool pressed = keyDown(key);
                    const bool wasDown = std::exchange(deltaCaptureKeys_[key], pressed);
                    if (pressed && !wasDown && !modifiers) {
                        deltaSwitchKey_ = key;
                        deltaWheelButton_.reset();
                        deltaSwitchDown_ = true;
                        capturingDeltaKey_ = false;
                        saveLayout();
                        refreshEditor();
                        break;
                    }
                }
                return;
            }
        }
        const bool pressed = deltaSwitchKey_ && keyDown(deltaSwitchKey_);
        const bool wasDown = std::exchange(deltaSwitchDown_, pressed);
        const bool keyboardEdge = pressed && !wasDown && !modifiers;
        const bool wheelEdge = deltaWheelButton_ && wheelPresses && std::any_of(wheelPresses->begin(), wheelPresses->end(),
            [this](const WheelButton& button) {
                return button.rising && button.index == deltaWheelButton_->index &&
                       _wcsicmp(button.deviceId.c_str(), deltaWheelButton_->deviceId.c_str()) == 0;
            });
        if ((keyboardEdge || wheelEdge) && frame_ && frame_->playerControlled != false && !profileDialogOpen_) {
            advanceDeltaMode();
        }
    }

    std::optional<float> radarSoundLevel(ULONGLONG now) const {
        const bool canPreview = desktopEditor_ ? GetForegroundWindow() == editor_.window : visible_;
        if (canPreview && customizeOpen_ && !profilePageOpen_ && editedWidget_ == 7 && now < radarPreviewUntil_) {
            return static_cast<float>(radarMaxDb_);
        }
        if (!visible_ || !frame_) return {};
        if ((!demo_ && !displayOptions_[ShowRadar]) || !displayOptions_[RadarSound]) return {};
        const auto& radar = frame_->radar;
        float nearest = std::numeric_limits<float>::infinity();
        for (std::size_t i = 0; i < radar.count; ++i) {
            nearest = std::min(nearest, radarRangeFraction(radar.cars[i]));
        }
        if (nearest > 1.f) return {};
        return radarMaxDb_ + nearest * (radarMinDb_ - radarMaxDb_);
    }

    void updateRadarSound(ULONGLONG now) {
        if (const auto level = radarSoundLevel(now)) radarLoop_.update(radarTone_, *level);
        else radarLoop_.stop();
    }

    void updateHeadlightFlash(ULONGLONG now) {
        const int lights = frame_ ? frame_->vehicle.headlights : -1;
        if (lights == headlightsStrobing) {
            if (!headlightFlashStarted_) headlightFlashStarted_ = now;
        } else if (headlightFlashStarted_ && (lights < 0 || now - *headlightFlashStarted_ >= 2 * headlightFlashHalfPeriod)) {
            headlightFlashStarted_.reset();
        }
    }

    bool headlightsLit(ULONGLONG now) const {
        if (headlightFlashStarted_) return ((now - *headlightFlashStarted_) / headlightFlashHalfPeriod) % 2 == 0;
        return frame_ && frame_->vehicle.headlights == headlightsOn;
    }

    LastLapComparison sessionBestComparison(const Frame& frame, const LapTiming& timing, Seconds best) const {
        if (!best || frame.playerControlled == false) return {};
        const bool compare = frame.personalBest == best && !timing.waitingForLap() && !timing.checkingClockReset() &&
            !timing.waitingForDelta() && !lapReferenceDetail::beforeLapStart(frame, timing.sectorClock()) && frame.inPitLane != 1 &&
            (!frame.lapInvalid || displayOptions_[KeepInvalidDelta]);
        return {compare ? frame.delta : Seconds{}, best};
    }

    void updateLapComparisons(const Frame& frame, const LapTiming& timing, ULONGLONG now, bool restarted,
                              Seconds officialSessionBest) {
        const bool anotherDriver = frame.playerControlled == false;
        if (restarted || anotherDriver) lastLapTracker_.restartLap();
        const bool compare = !anotherDriver && !timing.waitingForLap() && !timing.checkingClockReset();
        const bool keepInvalid = displayOptions_[KeepInvalidDelta];
        const auto clock = timing.sectorClock();
        lastLapComparison_ = compare ? lastLapTracker_.update(frame, keepInvalid, now, clock) : LastLapComparison{};
        if (!anotherDriver && !lastLapComparison_.lapTime) {
            lastLapComparison_.lapTime = lastLapTracker_.referenceTime(frame);
            if (!lastLapComparison_.lapTime) lastLapComparison_.lapTime = previousValidLap(&frame);
        }

        const auto sessionComparison = sessionBestComparison(frame, timing, officialSessionBest);
        const auto& [first, second, third] = frame.personalBestSplits;
        const bool coherentSplits = officialSessionBest && first && second && third &&
            std::abs(*first + *second + *third - *officialSessionBest) <= 0.05f;
        const LapReference sessionRecord{officialSessionBest, coherentSplits ? frame.personalBestSplits : Splits{}, {}};
        const auto& lastReference = lastLapTracker_.reference();
        const LapReference* candidate = nullptr;
        if (frame.playerControlled.value_or(false)) {
            if (sessionRecord.time) candidate = &sessionRecord;
            if (compare && lastLapTracker_.referenceConfirmed() && lastReference.time &&
                (!candidate || lastReference.time < sessionRecord.time ||
                 (lastReference.time == sessionRecord.time && (!lastReference.trace.empty() || !coherentSplits)))) {
                candidate = &lastReference;
            }
        }
        const auto record = personalRecords_.update({frame.session[0], frame.session[1], frame.modelId}, candidate);
        const bool sameSessionReference = record && record->time == sessionComparison.lapTime;
        recordNeedsTrace_ = record && record->trace.empty() && !sameSessionReference;
        if (!record || (sameSessionReference && sessionComparison.delta)) {
            recordComparison_ = sessionComparison;
        } else {
            recordComparison_ = compare && !record->trace.empty()
                ? compareLapReference(*record, frame, keepInvalid, clock) : LastLapComparison{};
            recordComparison_.lapTime = record->time;
        }
    }

    void tick() {
        const auto now = GetTickCount64();
        const auto previousTick = std::exchange(lastTickStarted_, now);
        const bool wasOnTrack = frame_.has_value();
        auto& displayTiming = demo_ ? demoTiming_ : timing_;
        auto& lapCounters = demo_ ? demoLapCounters_ : lapCounters_;
        bool timingReset = false;
        frame_ = standaloneDemo_ ? std::optional<Frame>(preview()) : source_.read(status_, timingReset);
        const auto officialSessionBest = frame_ ? frame_->personalBest : Seconds{};
        const auto readMs = GetTickCount64() - now;
        if (timingReset && !sourceTimingReset_) {
            timing_.reset();
            lastLapTracker_.restartLap();
            if (!demo_) {
                cards_ = {};
                tractionNotice_ = {};
            }
            lapCounters_.enteredGarage();
        }
        sourceTimingReset_ = timingReset;
        if (demo_ && !standaloneDemo_ && frame_) {
            timing_.update(*frame_, displayOptions_[KeepInvalidDelta], now);
            const bool restarted = restartsStint(timing_.takeResetReason());
            updateLapComparisons(*frame_, timing_, now, restarted, officialSessionBest);
            lapCounters_.update(*frame_, now, restarted);
            frame_ = preview();
        }
        const auto rawDelta = frame_ ? frame_->delta : Seconds{};
        sessionPersonalBest_ = frame_ ? frame_->personalBest : Seconds{};
        const bool onTrack = frame_.has_value();
        if (onTrack && !demo_) updateShiftAdvice(*frame_);
        else if (shiftContext_) resetShiftAdvice();
        if (onTrack) cards_ = displayTiming.update(*frame_, displayOptions_[KeepInvalidDelta], now);
        const auto lapReset = displayTiming.takeResetReason();
        updateHeadlightFlash(now);
        if (onTrack) {
            if (demo_) {
                const auto exampleComparison = [this](Seconds lap) -> LastLapComparison {
                    return {lap && frame_->currentLap && frame_->fuel.progress
                        ? Seconds{*frame_->currentLap - *lap * *frame_->fuel.progress} : Seconds{}, lap};
                };
                lastLapComparison_ = exampleComparison(previousValidLap(&*frame_));
                recordComparison_ = exampleComparison(exampleRecordLap);
                recordNeedsTrace_ = false;
            } else {
                updateLapComparisons(*frame_, displayTiming, now, restartsStint(lapReset), officialSessionBest);
            }
            tractionNotice_.update(*frame_, now);
            lapCounters.update(*frame_, now, restartsStint(lapReset));
            fuelDisplay_ = fuelTracker_.update(*frame_);
            relativeDisplay_ = demo_ ? relativePreview() : relativeTracker_.update(*frame_, relativeLimits_[0], relativeLimits_[1]);
            auto& relative = widgets_[relativeWidgetIndex];
            const int relativeHeight = relativeHeaderHeight + relativeRowHeight *
                std::max(1, static_cast<int>(relativeDisplay_.rows.size()));
            if (relative.height != relativeHeight) {
                relative.height = relativeHeight;
                place(relative, false);
            }
            if (pedalSession_ != frame_->session || (!pedalHistory_.empty() &&
                now - pedalHistory_.back().time > 250)) pedalHistory_.clear();
            pedalSession_ = frame_->session;
            pedalHistory_.push_back({now, frame_->pedals});
            while (now - pedalHistory_.front().time > maxPedalSeconds * 1000ULL) pedalHistory_.pop_front();
        } else {
            pedalHistory_.clear();
            pedalSession_.reset();
            relativeTracker_.reset();
            relativeDisplay_ = {};
            lastLapComparison_ = {};
            recordComparison_ = {};
            recordNeedsTrace_ = false;
        }
        const bool flashOn = (now / motecFlashHalfPeriod) % 2 == 0;
        if (flashOn != motecFlashOn_) {
            motecFlashOn_ = flashOn;
            if (customizeOpen_ && editedWidget_ == 2 && !editMotecColors_ && !editMotecBackground_) {
                InvalidateRect(editor_.window, nullptr, FALSE);
            }
        }
        const int lights = onTrack ? frame_->startLights : -1;
        if (lights == 6 && previousStartLights_ >= 0 && previousStartLights_ < 6) greenUntil_ = now + 2000;
        if (!onTrack || (lights >= 1 && lights <= 5)) greenUntil_ = 0;
        previousStartLights_ = lights;
        coveringWindow_ = nullptr;
        const auto visibilityStarted = GetTickCount64();
        auto exposure = !onTrack ? RaceExposure::NotDriving : (standaloneDemo_ ? RaceExposure::Demo : raceRoomExposure());
        const auto visibilityMs = GetTickCount64() - visibilityStarted;
        visible_ = exposure == RaceExposure::Uncovered || exposure == RaceExposure::Demo;
        updateDeltaShortcut();
        if (onTrack) {
            auto& delta = widgets_[1];
            const int height = currentDeltaLayout().height;
            if (delta.height != height) {
                delta.height = height;
                place(delta, false);
            }
        }
        updateRadarSound(now);
        if (radarSoundMenuOpen_ && keyDown(VK_ESCAPE)) {
            radarSoundMenuOpen_ = false;
            refreshEditor();
        }
        if (visible_) {
            for (auto& widget : widgets_) {
                if (widget.dragging) {
                    if (GetAsyncKeyState(VK_LBUTTON) & 0x8000) {
                        moveWidget(widget);
                    } else {
                        widget.dragging = false;
                        if (GetCapture() == widget.window) ReleaseCapture();
                        saveLayout();
                    }
                }
                InvalidateRect(widget.window, nullptr, FALSE);
            }
        }
        const bool editChord = keyDown(VK_CONTROL) && keyDown(VK_SHIFT) && keyDown(VK_MENU) && keyDown('L');
        if (editChord && !editChordDown_) {
            edit_ = !edit_;
            if (edit_ && desktopEditor_ && !profileDialogOpen_ && coveringWindow_ == editor_.window) {
                closeEditor();
                coveringWindow_ = nullptr;
                exposure = raceRoomExposure();
                visible_ = exposure == RaceExposure::Uncovered;
            }
            for (auto& widget : widgets_) applyMode(widget);
            if (visible_) showLockNotice();
        }
        editChordDown_ = editChord;
        updateVisibility();
        if (editor_.dragging) {
            if (keyDown(VK_LBUTTON)) {
                POINT cursor{};
                if (GetCursorPos(&cursor)) moveEditor(cursor);
            } else {
                stopEditorDrag();
            }
        }
        logTiming(now, rawDelta, sessionPersonalBest_, exposure, lapReset, lapCounters);
        if (personalRecords_.takeStorageError()) timingLog_.write("personal_record_storage_error");
        if (noticeUntil_ && (!visible_ || GetTickCount64() >= noticeUntil_)) {
            noticeUntil_ = 0;
            ShowWindow(notice_.window, SW_HIDE);
        }
        const auto finished = GetTickCount64();
        const auto interval = previousTick ? now - previousTick : 0;
        if ((onTrack || wasOnTrack) && (interval >= slowHudOperationMs || finished - now >= slowHudOperationMs)) {
            timingLog_.write("slow_tick interval_ms=" + std::to_string(interval) +
                " work_ms=" + std::to_string(finished - now) + " telemetry_ms=" + std::to_string(readMs) +
                " visibility_ms=" + std::to_string(visibilityMs));
        }
        const auto wheelPoll = wheelButtons_.pollingSince();
        if (wheelPoll && wheelPoll != lastLoggedWheelPoll_ && wheelPoll <= finished &&
            finished - wheelPoll >= slowHudOperationMs) {
            lastLoggedWheelPoll_ = wheelPoll;
            timingLog_.write("slow_controller duration_ms=" + std::to_string(finished - wheelPoll));
        }
    }

    void logTiming(ULONGLONG now, Seconds rawDelta, Seconds rawBest, RaceExposure exposure,
                   LapReset reset, const LapCounters& counters) {
        const auto& timing = displayedTiming();
        if (timingLog_.path().empty()) return;
        const auto delta = deltaForDisplay();
        const auto clock = frame_ ? frame_->currentLap : Seconds{};
        const int lap = frame_ ? frame_->lap : -1;
        const int sector = frame_ ? frame_->trackSector : -1;
        const int lapValid = !frame_ ? -1 : (frame_->valid ? 1 : (frame_->lapInvalid ? 0 : -1));
        const int lastLapValid = frame_ ? static_cast<int>(frame_->lastLapValid) : -1;
        const bool runup = frame_ && frame_->beforeTimeAttackLine;
        const bool widgetVisible = IsWindowVisible(widgets_[1].window) != FALSE;
        const bool barVisible = widgetVisible && liveDeltaVisible();
        const bool holdingDelta = deltaMode_ == DeltaMode::SessionBest && delta && delta != rawDelta;
        const std::array<int, 23> state{lap, sector, lapValid, demo_, frame_.has_value(), visible_, widgetVisible, barVisible,
            runup, clock.has_value(), rawBest.has_value(), rawDelta.has_value(), holdingDelta, timing.waitingForLap(),
            timing.checkingClockReset(), timing.waitingForDelta(), displayOptions_[KeepInvalidDelta], activeProfile_,
            static_cast<int>(exposure), counters.sessionLaps(), counters.stintLaps(), lastLapValid, static_cast<int>(deltaMode_)};
        const bool changed = lastTimingLogState_ != state || lastLoggedCoveringWindow_ != coveringWindow_;
        if (reset == LapReset::None && !changed && (!frame_ || now < nextTimingLogSample_)) return;
        lastTimingLogState_ = state;
        lastLoggedCoveringWindow_ = coveringWindow_;
        nextTimingLogSample_ = now + 5000;

        std::ostringstream line;
        line.imbue(std::locale::classic());
        line << std::fixed << std::setprecision(3);
        const auto value = [&](const char* key, Seconds seconds) {
            line << ' ' << key << '=';
            if (seconds) line << *seconds;
            else line << "n/a";
        };
        if (reset != LapReset::None) line << "reset=" << lapResetNames[static_cast<int>(reset)];
        else line << (changed ? "change" : "sample");
        line << " demo=" << demo_ << " profile=" << activeProfile_ << " on_track=" << frame_.has_value()
             << " hud_visible=" << visible_ << " visibility=" << raceExposureNames[static_cast<int>(exposure)]
             << " widget_visible=" << widgetVisible << " bar_visible=" << barVisible
             << " lap=" << lap << " sector=" << sector << " valid=" << lapValid << " runup=" << runup
             << " last_lap_valid=" << lastLapValid << " session_laps=" << counters.sessionLaps()
             << " stint_laps=" << counters.stintLaps()
             << " waiting_clock=" << timing.waitingForLap() << " clock_check=" << timing.checkingClockReset()
             << " waiting_delta=" << timing.waitingForDelta()
             << " keep_invalid=" << displayOptions_[KeepInvalidDelta] << " held_delta=" << holdingDelta
             << " all_time_needs_trace=" << recordNeedsTrace_
             << " delta_reference=" << deltaModeLogNames[static_cast<std::size_t>(deltaMode_)];
        if (coveringWindow_) {
            DWORD pid{};
            char windowClass[128]{};
            GetWindowThreadProcessId(coveringWindow_, &pid);
            GetClassNameA(coveringWindow_, windowClass, static_cast<int>(std::size(windowClass)));
            line << " covering_process=" << std::quoted(std::filesystem::path(processName(pid)).u8string())
                 << " covering_class=" << std::quoted(windowClass)
                 << " overlap=" << coveringSize_.cx << 'x' << coveringSize_.cy;
        }
        value("clock", clock);
        value("sector_clock", frame_ ? timing.sectorClock() : Seconds{});
        value("best", rawBest);
        value("previous_lap", frame_ ? frame_->previousLap : Seconds{});
        value("last_reference_lap", lastLapComparison_.lapTime);
        value("all_time_reference_lap", recordComparison_.lapTime);
        value("active_reference_lap", activeDeltaComparison().lapTime);
        value("raw_delta", rawDelta);
        value("shown_delta", barVisible ? delta : Seconds{});
        timingLog_.write(line.str());
    }

    bool showRaceTraction() const {
        return frame_ && tractionNotice_.visible(GetTickCount64()) &&
            (frame_->vehicle.traction >= 0 || frame_->raceInfo.tractionPercent.has_value());
    }

    bool shouldShowWidget(std::size_t index) const {
        if (!visible_) return false;
        if (demo_) return true;
        if (!displayOptions_[widgetOptions[index]]) return false;
        const auto& widget = widgets_[index];
        switch (widget.kind) {
        case Kind::Delta: return !displayedTiming().waitingForLap() && widget.height > 2;
        case Kind::LastLap: return previousValidLap(&*frame_).has_value();
        case Kind::Relative: return edit_ || !relativeDisplay_.rows.empty();
        case Kind::Damage: return frame_->damage.available();
        case Kind::Fuel: return frame_->fuel.usageEnabled;
        case Kind::StartLights: return displayedStartLights() > 0;
        case Kind::RaceInfo: {
            const auto& info = frame_->raceInfo;
            return edit_ || info.currentLapInvalid || info.nextLapInvalid || info.incidentPoints >= 0 || showRaceTraction();
        }
        case Kind::Radar: {
            const auto& radar = frame_->radar;
            return !displayOptions_[RadarHideEmpty] || std::any_of(radar.cars.begin(), radar.cars.begin() + radar.count,
                                      [this](const RadarCar& car) { return radarInRange(car); });
        }
        default: return true;
        }
    }

    void updateVisibility() {
        for (std::size_t i = 0; i < widgets_.size(); ++i) {
            auto& widget = widgets_[i];
            const bool show = shouldShowWidget(i);
            if (show != (IsWindowVisible(widget.window) != FALSE)) {
                if (!show && GetCapture() == widget.window) ReleaseCapture();
                ShowWindow(widget.window, show ? SW_SHOWNOACTIVATE : SW_HIDE);
            }
        }
        const bool showButton = visible_ && edit_;
        if (!showButton && customizeOpen_ && !desktopEditor_ && !profileDialogOpen_) closeEditor();
        if (showButton == (IsWindowVisible(customize_.window) != FALSE)) return;
        updateWheelHook(showButton);
        if (showButton) showCustomizeButton();
        else ShowWindow(customize_.window, SW_HIDE);
    }

    void showCustomizeButton() {
        const auto anchor = !standaloneDemo_ && raceWindow_ ? raceWindow_ : widgets_[1].window;
        const auto display = outputDisplay();
        const auto monitor = display ? display->handle : MonitorFromWindow(anchor, MONITOR_DEFAULTTOPRIMARY);
        MONITORINFO info{};
        info.cbSize = sizeof(info);
        if (!GetMonitorInfoW(monitor, &info)) return;
        const auto dpi = display ? dpiOnDisplay(customize_.window, *display) : GetDpiForWindow(anchor);
        customize_.scale = dpi ? dpi / 96.0 : 1.0;
        const auto area = info.rcWork;
        const int width = static_cast<int>(std::lround(customize_.width * customize_.scale));
        const int height = static_cast<int>(std::lround(customize_.height * customize_.scale));
        const int margin = static_cast<int>(std::lround(12 * customize_.scale));
        SetWindowPos(customize_.window, HWND_TOPMOST, area.left + margin,
                     area.top + (area.bottom - area.top - height) / 2,
                     width, height,
                     SWP_NOACTIVATE | SWP_SHOWWINDOW);
        InvalidateRect(customize_.window, nullptr, FALSE);
    }

    void leaveProfileSettings() {
        confirmWidgetReset_ = false;
        capturingDeltaKey_ = false;
        radarSoundMenuOpen_ = false;
        radarPreviewUntil_ = 0;
        profileMessage_ = nullptr;
        profilePageOpen_ = true;
        if (editorSlider_ >= 0) {
            editorSlider_ = -1;
            if (GetCapture() == editor_.window) ReleaseCapture();
            saveLayout();
        }
    }

    void stopEditorDrag() {
        editor_.dragging = false;
        if (GetCapture() == editor_.window) ReleaseCapture();
    }

    void closeEditor() {
        leaveProfileSettings();
        if (editor_.dragging) stopEditorDrag();
        customizeOpen_ = false;
        desktopEditor_ = false;
        ShowWindow(editor_.window, SW_HIDE);
        InvalidateRect(customize_.window, nullptr, FALSE);
    }

    static POINT clampEditorPosition(POINT position, const RECT& area, LONG width, LONG height) {
        return {std::clamp(position.x, area.left, std::max(area.left, area.right - width)),
                std::clamp(position.y, area.top, std::max(area.top, area.bottom - height))};
    }

    void moveEditor(POINT cursor) {
        const auto monitor = MonitorFromPoint(cursor, MONITOR_DEFAULTTONEAREST);
        MONITORINFO info{};
        info.cbSize = sizeof(info);
        RECT bounds{};
        if (!GetMonitorInfoW(monitor, &info) || !GetWindowRect(editor_.window, &bounds)) return;
        const RECT& area = desktopEditor_ ? info.rcWork : info.rcMonitor;
        const POINT position = clampEditorPosition({cursor.x - editor_.grab.x, cursor.y - editor_.grab.y},
                                                   area, bounds.right - bounds.left, bounds.bottom - bounds.top);
        if (position.x == bounds.left && position.y == bounds.top) return;
        const bool changedMonitor = monitor != MonitorFromWindow(editor_.window, MONITOR_DEFAULTTONEAREST);
        if (SetWindowPos(editor_.window, nullptr, position.x, position.y, 0, 0,
                         SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE)) {
            editorPosition_ = position;
            if (changedMonitor) showEditor();
        }
    }

    void showEditor() {
        if (activeProfile_ == 0 && !profilePageOpen_) leaveProfileSettings();
        const bool opening = !customizeOpen_;
        if (opening) showActiveProfilePage();
        const auto anchor = desktopEditor_ ? (opening ? GetForegroundWindow() : editor_.window) : customize_.window;
        const auto monitor = editorPosition_ ? MonitorFromPoint(*editorPosition_, MONITOR_DEFAULTTONEAREST)
                                             : MonitorFromWindow(anchor, MONITOR_DEFAULTTOPRIMARY);
        MONITORINFO info{};
        info.cbSize = sizeof(info);
        if (!GetMonitorInfoW(monitor, &info)) return;
        const RECT area = desktopEditor_ ? info.rcWork : info.rcMonitor;
        const UINT dpi = desktopEditor_ ? GetDpiForWindow(editorPosition_ ? editor_.window : anchor) : 0;
        const double scale = desktopEditor_ ? (dpi ? dpi / 96.0 : 1.0) : customize_.scale;
        const double previousScale = editor_.scale;
        editor_.scale = std::min({scale, double(area.right - area.left) / editor_.width,
                                 double(area.bottom - area.top) / editor_.height});
        if (editor_.dragging && editor_.scale != previousScale) {
            const double ratio = editor_.scale / previousScale;
            editor_.grab = {std::lround(editor_.grab.x * ratio), std::lround(editor_.grab.y * ratio)};
        }
        const int width = static_cast<int>(std::lround(editor_.width * editor_.scale));
        const int height = static_cast<int>(std::lround(editor_.height * editor_.scale));
        const POINT center{area.left + (area.right - area.left - width) / 2,
                           area.top + (area.bottom - area.top - height) / 2};
        const auto position = clampEditorPosition(editorPosition_.value_or(center), area, width, height);
        if (editorPosition_) editorPosition_ = position;
        constexpr LONG_PTR styleMask = WS_EX_APPWINDOW | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE;
        const auto oldStyle = GetWindowLongPtrW(editor_.window, GWL_EXSTYLE);
        const auto style = (oldStyle & ~styleMask) | (desktopEditor_ ? WS_EX_APPWINDOW : WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE);
        if (style != oldStyle) SetWindowLongPtrW(editor_.window, GWL_EXSTYLE, style);
        SetWindowPos(editor_.window, desktopEditor_ ? HWND_NOTOPMOST : HWND_TOPMOST,
            position.x, position.y, width, height,
            SWP_NOACTIVATE | SWP_SHOWWINDOW | (style != oldStyle ? SWP_FRAMECHANGED : 0));
        customizeOpen_ = true;
        if (desktopEditor_ && opening) {
            ShowWindow(editor_.window, SW_RESTORE);
            SetForegroundWindow(editor_.window);
        }
        InvalidateRect(editor_.window, nullptr, FALSE);
        InvalidateRect(customize_.window, nullptr, FALSE);
    }

    void openDesktopProfiles() {
        if (profileDialogOpen_) return;
        if (customizeOpen_) closeEditor();
        desktopEditor_ = true;
        profilePageOpen_ = true;
        showEditor();
    }

    void refreshEditor() {
        InvalidateRect(editor_.window, nullptr, FALSE);
        InvalidateRect(widgets_[editedWidget_].window, nullptr, FALSE);
    }

    COLORREF& editedColor() {
        if (widgets_[editedWidget_].kind == Kind::PedalInputs) return pedalInputColors_[selectedPedalInputColor_];
        if (editedWidget_ == 4) return pedalColors_[selectedPedalColor_];
        if (editedWidget_ == 3) return tireColors_[selectedTireColor_];
        if (editedWidget_ == 2) return editMotecBackground_ ? motecBackgroundColor_[0] : motecColors_[selectedMotecColor_];
        return deltaColors_[selectedColor_];
    }

    void editSlider(int x) {
        if (editorSlider_ == radarMinVolumeSlider || editorSlider_ == radarMaxVolumeSlider) {
            const auto ratio = std::clamp((x - 476) / 236.0, 0.0, 1.0);
            const int db = radarQuietestDb + static_cast<int>(std::lround(ratio * (radarLoudestDb - radarQuietestDb)));
            if (editorSlider_ == radarMinVolumeSlider) radarMinDb_ = std::min(db, radarMaxDb_);
            else radarMaxDb_ = std::max(db, radarMinDb_);
        } else if (editorSlider_ >= tireFontSliderBase && editorSlider_ < tireFontSliderBase + TireFontCount) {
            const auto index = editorSlider_ - tireFontSliderBase;
            const auto& option = tireFontOptions[index];
            const double ratio = std::clamp((x - 476) / 236.0, 0.0, 1.0);
            tireFontSizes_[index] = option.minimum + static_cast<int>(std::lround(ratio * (option.maximum - option.minimum)));
            auto& widget = widgets_[editedWidget_];
            const int width = tireWidgetWidth();
            if (widget.width != width) {
                widget.width = width;
                place(widget, false);
            }
        } else if (editorSlider_ == motecOpacitySlider) {
            motecBackgroundOpacity_ = static_cast<int>(std::clamp(std::lround((x - 476) * 100.0 / 236), 0L, 100L));
        } else if (editorSlider_ == pedalDurationSlider) {
            const double ratio = std::clamp((x - 182) / 212.0, 0.0, 1.0);
            pedalSeconds_ = minPedalSeconds + static_cast<int>(std::lround(ratio * (maxPedalSeconds - minPedalSeconds)));
        } else if (editorSlider_ < 5) {
            const int shift = (editorSlider_ - 2) * 8;
            const auto value = static_cast<COLORREF>(std::clamp(std::lround((x - 476) * 255.0 / 236), 0L, 255L));
            auto& color = editedColor();
            color = (color & ~(0xffUL << shift)) | (value << shift);
        } else if (editorSlider_ == 5) {
            const double ratio = std::clamp((x - 476) / 236.0, 0.0, 1.0);
            const auto& options = fontOptions[selectedFont_];
            timingFonts_[selectedFont_].size = options.minimum +
                static_cast<int>(std::lround(ratio * (options.maximum - options.minimum)));
        } else if (editorSlider_ == shiftToleranceSlider || editorSlider_ == revLimiterWarningSlider ||
                   editorSlider_ == revLimiterFlashSlider) {
            const double ratio = std::clamp((x - 476) / 236.0, 0.0, 1.0);
            const int offset = static_cast<int>(std::lround(ratio * (maxShiftOffset / 25))) * 25;
            if (editorSlider_ == shiftToleranceSlider) shiftTolerance_ = offset;
            else if (editorSlider_ == revLimiterWarningSlider) revLimiterWarning_ = offset;
            else revLimiterFlash_ = offset;
        }
        refreshEditor();
    }

    POINT editorPoint(POINT clientPoint) const {
        return {static_cast<LONG>(clientPoint.x / editor_.scale), static_cast<LONG>(clientPoint.y / editor_.scale)};
    }

    bool editorTitleAt(POINT point) const {
        return point.y >= 0 && point.y < editorTitleHeight && point.x >= 0 && point.x < editorCloseLeft &&
               !PtInRect(profilePageOpen_ ? &hudScreenPicker : &profilePageButton, point);
    }

    void editorPress(int x, int y) {
        if (x >= editorCloseLeft && y < editorTitleHeight) {
            closeEditor();
            return;
        }
        const POINT point{x, y};
        if (!profilePageOpen_ && PtInRect(&profilePageButton, point)) {
            leaveProfileSettings();
            showActiveProfilePage();
            refreshEditor();
            return;
        }
        if (profilePageOpen_) {
            profileSettingsPress(point);
            return;
        }

        auto& widget = widgets_[editedWidget_];
        const bool editDelta = editedWidget_ == 1;
        const bool editDeltaMode = widget.kind == Kind::DeltaMode;
        const bool editPedalInputs = widget.kind == Kind::PedalInputs;
        const bool editTires = widget.kind == Kind::Tires;
        const bool editRangeColors = editPedalInputs || (editTires && !editTireFonts_) || (editedWidget_ == 2 && editMotecColors_);
        if (widget.kind == Kind::Radar && editRadarSound(point)) return;
        if (editDeltaMode && PtInRect(&deltaModeButton, point) && !capturingDeltaKey_) {
            advanceDeltaMode();
            preferredDeltaMode_ = deltaMode_;
            saveLayout();
            return;
        }
        if (editDeltaMode && PtInRect(&bindDeltaKeyButton, point)) {
            capturingDeltaKey_ = !capturingDeltaKey_;
            if (capturingDeltaKey_) {
                wheelButtons_.poll(widgets_.front().window);
                for (int key = 0; key < static_cast<int>(deltaCaptureKeys_.size()); ++key) {
                    deltaCaptureKeys_[key] = supportedDeltaKey(key) && keyDown(key);
                }
            }
            refreshEditor();
            return;
        }
        if (editDeltaMode && PtInRect(&clearDeltaKeyButton, point)) {
            if (deltaSwitchKey_ || deltaWheelButton_) {
                deltaSwitchKey_ = 0;
                deltaWheelButton_.reset();
                capturingDeltaKey_ = deltaSwitchDown_ = false;
                saveLayout();
                refreshEditor();
            }
            return;
        }
        if (x >= 18 && x < 147 && y >= 484 && y < 521) {
            if (!confirmWidgetReset_) {
                confirmWidgetReset_ = true;
            } else {
                confirmWidgetReset_ = false;
                if (x < 83) resetEditedWidget();
            }
            refreshEditor();
        } else if (x >= 12 && x < 154 && y >= 76 && y < 76 + editorTabHeight * static_cast<int>(editorTabs.size())) {
            confirmWidgetReset_ = false;
            editedWidget_ = editorTabs[(y - 76) / editorTabHeight];
            if (editedWidget_ != deltaModeWidgetIndex) capturingDeltaKey_ = false;
            if (editedWidget_ != 7) radarPreviewUntil_ = 0;
            refreshEditor();
        } else if (widget.kind == Kind::Relative && adjustRelativeLimit(point)) {
            return;
        } else if (editedWidget_ == 7 && x >= 178 && x < 443 && y >= 137 && y < 233) {
            const auto option = radarOptions[(y - 137) / 32];
            displayOptions_[option] = !displayOptions_[option];
            saveLayout();
            refreshEditor();
        } else if (widget.kind == Kind::Radar && x >= 465 && x < 727 &&
                   (std::abs(y - radarMinVolumeY) <= 12 || std::abs(y - radarMaxVolumeY) <= 12)) {
            editorSlider_ = y < radarMaxVolumeY - 12 ? radarMinVolumeSlider : radarMaxVolumeSlider;
        } else if (x >= 178 && x < 443 && (editDelta
                    ? y >= deltaOptionTop && y < deltaOptionTop + deltaOptionHeight * static_cast<int>(deltaOptions.size())
                    : y >= widgetOptionTop && y < widgetOptionTop + widgetOptionHeight * (editPedalInputs ? 2 : 1))) {
            int option = widgetOptions[editedWidget_];
            if (editDelta) option = deltaOptions[(y - deltaOptionTop) / deltaOptionHeight];
            else if (y >= widgetOptionTop + widgetOptionHeight) option = PedalInputsVertical;
            if (option == TimedSectorsOnly && !displayOptions_[ShowSectors]) return;
            displayOptions_[option] = !displayOptions_[option];
            if (option == PedalInputsVertical) {
                sizePedalInputs(widget);
                place(widget, false);
            }
            saveLayout();
            updateVisibility();
            refreshEditor();
        } else if (editedWidget_ == 4 && x >= 173 && x < 407 && y >= 177 && y < 211) {
            editorSlider_ = pedalDurationSlider;
        } else if (editedWidget_ == 4 && x >= 454 && x < 738 && y >= 105 && y < 173) {
            selectedPedalColor_ = ((y - 105) / 34) * 2 + (x >= 596 ? 1 : 0);
            refreshEditor();
        } else if (editedWidget_ == 4 && x >= 465 && x < 727 && y >= 225 && y < 333) {
            editorSlider_ = 2 + (y - 225) / 36;
        } else if (editTires && x >= 454 && x < 738 && y >= 67 && y < 103) {
            editTireFonts_ = x >= 596;
            refreshEditor();
        } else if (editTires && editTireFonts_ && x >= 465 && x < 727 &&
                   y >= tireFontRowTop && y < tireFontRowTop + tireFontRowHeight * TireFontCount) {
            const int offset = y - tireFontRowTop;
            if (offset % tireFontRowHeight >= 23 && offset % tireFontRowHeight < 46) {
                editorSlider_ = tireFontSliderBase + offset / tireFontRowHeight;
            }
        } else if (editedWidget_ == 2 && x >= 454 && x < 738 && y >= 67 && y < 103) {
            editMotecBackground_ = x >= 644;
            editMotecColors_ = x >= 550 && !editMotecBackground_;
            refreshEditor();
        } else if (editedWidget_ == 2 && editMotecBackground_ && x >= 465 && x < 727 && y >= 163 && y < 207) {
            editorSlider_ = motecOpacitySlider;
        } else if (editedWidget_ == 2 && editMotecBackground_ && x >= 465 && x < 727 && y >= 225 && y < 333) {
            editorSlider_ = 2 + (y - 225) / 36;
        } else if (editRangeColors && x >= 454 && x < 738 && y >= 105 && y < 207) {
            const int selected = (y - 105) / 34;
            if (editPedalInputs) selectedPedalInputColor_ = selected;
            else if (editTires) selectedTireColor_ = selected;
            else selectedMotecColor_ = selected;
            refreshEditor();
        } else if (editRangeColors && x >= 465 && x < 727 && y >= 225 && y < 333) {
            editorSlider_ = 2 + (y - 225) / 36;
        } else if (editedWidget_ == 2 && !editMotecColors_ && !editMotecBackground_ && x >= 465 && x < 727 &&
                   ((y >= 130 && y < 165) || (y >= 192 && y < 227) || (y >= 254 && y < 289))) {
            editorSlider_ = y < 165 ? shiftToleranceSlider : (y < 227 ? revLimiterWarningSlider : revLimiterFlashSlider);
        } else if (editDelta && x >= 454 && x < 738 && y >= 67 && y < 103) {
            editFonts_ = x >= 596;
            refreshEditor();
        } else if (editDelta && editFonts_ && x >= 454 && x < 738 && y >= 105 && y < 335) {
            if (y < 173) {
                selectedFont_ = ((y - 105) / 34) * 2 + (x >= 596 ? 1 : 0);
                refreshEditor();
            } else if (y >= 192 && y < 222) {
                timingFonts_[selectedFont_].family = std::min((x - 454) / 94,
                    static_cast<int>(fontFamilies.size()) - 1);
                saveLayout();
                refreshEditor();
            } else if (y >= 248 && y < 281) {
                editorSlider_ = 5;
            }
        } else if (editDelta && !editFonts_ && x >= 454 && x < 738 && y >= 105 && y < 207) {
            selectedColor_ = ((y - 105) / 34) * 2 + (x >= 596 ? 1 : 0);
            refreshEditor();
        } else if (editDelta && !editFonts_ && x >= 465 && x < 727 && y >= 225 && y < 333) {
            editorSlider_ = 2 + (y - 225) / 36;
        }
        if (editorSlider_ >= 0) {
            SetCapture(editor_.window);
            editSlider(x);
        }
    }

    bool adjustRelativeLimit(POINT point) {
        for (int row = 0; row < static_cast<int>(relativeLimits_.size()); ++row) {
            const auto minus = relativeCountButton(row, false);
            const auto plus = relativeCountButton(row, true);
            const int change = PtInRect(&minus, point) ? -1 : (PtInRect(&plus, point) ? 1 : 0);
            if (!change) continue;
            auto& count = relativeLimits_[row];
            const int updated = std::clamp(count + change, 0, maxRelativeRows);
            if (updated != count) {
                count = updated;
                saveLayout();
                refreshEditor();
            }
            return true;
        }
        return false;
    }

    bool editRadarSound(POINT point) {
        if (PtInRect(&radarSoundSelector, point)) {
            radarSoundMenuOpen_ = !radarSoundMenuOpen_;
            refreshEditor();
            return true;
        }
        if (radarSoundMenuOpen_) {
            radarSoundMenuOpen_ = false;
            for (int i = 0; i < static_cast<int>(radarSounds::names.size()); ++i) {
                const auto row = radarSoundRow(i);
                if (!PtInRect(&row, point)) continue;
                if (radarTone_ != i) {
                    radarTone_ = i;
                    radarPreviewUntil_ = 0;
                    saveLayout();
                }
                refreshEditor();
                return true;
            }
            refreshEditor();
            return false;
        }
        if (PtInRect(&radarSoundPreviewButton, point)) {
            const auto now = GetTickCount64();
            radarPreviewUntil_ = now + static_cast<ULONGLONG>(std::max(350, radarSounds::durationMs(radarTone_)));
            updateRadarSound(now);
            return true;
        }
        return false;
    }

    void profileFeedback(const wchar_t* message, bool error = false) {
        profileMessage_ = message;
        profileError_ = error;
        refreshEditor();
    }

    template <typename OpenDialog>
    auto showProfileDialog(OpenDialog open) {
        profileDialogOpen_ = true;
        auto value = open();
        profileDialogOpen_ = false;
        return value;
    }

    void openProfileEditor() {
        profilePageOpen_ = activeProfile_ == 0;
        profileMessage_ = nullptr;
        refreshEditor();
    }

    bool canToggleTestMode() const { return demo_ || frame_.has_value(); }

    void profileSettingsPress(POINT point) {
        const int screen = hudScreenIndex();
        if (PtInRect(&previousHudScreen, point)) {
            if (screen != 0) selectHudScreen(std::max(0, screen - 1));
            return;
        }
        if (PtInRect(&nextHudScreen, point)) {
            if (!displays_.empty()) selectHudScreen(std::max(0, screen) + 1);
            return;
        }
        if (PtInRect(&testModeButton, point)) {
            if (!canToggleTestMode()) return;
            if (!demo_) closeEditor();
            toggleTestMode();
            return;
        }
        if (profileDirectory_.empty()) return;

        const auto profiles = availableProfiles();
        const int lastPage = lastProfilePage(profiles);
        profilePage_ = std::clamp(profilePage_, 0, lastPage);
        if (PtInRect(&previousProfilePageButton, point) && profilePage_ > 0) {
            --profilePage_;
            refreshEditor();
            return;
        }
        if (PtInRect(&nextProfilePageButton, point) && profilePage_ < lastPage) {
            ++profilePage_;
            refreshEditor();
            return;
        }
        if (PtInRect(&newProfileButton, point)) {
            const int id = nextProfileId(profiles);
            if (!id) return;
            const auto name = showProfileDialog([&] {
                return profileDialogs::createProfile(editor_.window, defaultProfileName(id));
            });
            if (!name) return;
            if (!createDefaultProfile(id, *name)) {
                profileFeedback(L"Impossible de créer le profil.", true);
                return;
            }
            editedWidget_ = editorTabs.front();
            openProfileEditor();
            return;
        }
        const bool copy = PtInRect(&copyProfileButton, point);
        if (copy || PtInRect(&importProfileButton, point)) {
            const int id = nextProfileId(profiles);
            if (!id) return;
            if (copy) {
                if (activeProfile_ == 0) return;
                if (!selectProfile(id, true)) {
                    profileFeedback(L"Impossible de copier le profil.", true);
                    return;
                }
            } else {
                const auto source = showProfileDialog([this] { return profileDialogs::chooseImport(editor_.window); });
                if (!source) return;
                if (const auto error = importProfile(id, *source)) {
                    profileFeedback(error, true);
                    return;
                }
            }
            showActiveProfilePage();
            profileFeedback(copy ? L"Profil copié." : L"Profil importé.");
            return;
        }

        const int start = profilePage_ * profilesPerPage;
        const int count = std::min(profilesPerPage, static_cast<int>(profiles.size()) - start);
        for (int row = 0; row < count; ++row) {
            const auto bounds = profileRow(row);
            if (!PtInRect(&bounds, point)) continue;
            const int id = profiles[start + row];
            if (point.x < 484) {
                if (id != activeProfile_ && !selectProfile(id, false)) {
                    profileFeedback(L"Impossible d’ouvrir le profil.", true);
                    return;
                }
                openProfileEditor();
            } else if (point.x >= 494 && point.x < 602) {
                const auto name = showProfileDialog([&] { return profileDialogs::rename(editor_.window, profileName(id)); });
                if (!name) return;
                if (renameProfile(id, *name)) profileFeedback(L"Profil renommé.");
                else profileFeedback(L"Impossible de renommer le profil.", true);
            } else if (point.x >= 613 && point.x < 722) {
                const auto destination = showProfileDialog([&] { return profileDialogs::chooseExport(editor_.window, profileName(id)); });
                if (!destination) return;
                if (exportProfile(id, *destination)) profileFeedback(L"Profil exporté.");
                else profileFeedback(L"Impossible d’exporter le profil à cet emplacement.", true);
            }
            return;
        }
    }

    static UINT dpiOnDisplay(HWND window, const hudDisplays::Display& display) {
        if (MonitorFromWindow(window, MONITOR_DEFAULTTONULL) != display.handle) {
            SetWindowPos(window, nullptr, display.work.left, display.work.top, 0, 0,
                         SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
        }
        return GetDpiForWindow(window);
    }

    void showLockNotice() {
        const auto active = GetForegroundWindow();
        const auto display = outputDisplay();
        const auto monitor = display ? display->handle : MonitorFromWindow(active, MONITOR_DEFAULTTOPRIMARY);
        MONITORINFO info{};
        info.cbSize = sizeof(info);
        if (!GetMonitorInfoW(monitor, &info)) return;
        const auto area = info.rcMonitor;
        const UINT dpi = display ? dpiOnDisplay(notice_.window, *display) : (active ? GetDpiForWindow(active) : 0);
        notice_.scale = dpi ? dpi / 96.0 : 1.0;
        const int width = static_cast<int>(std::lround(notice_.width * notice_.scale));
        const int height = static_cast<int>(std::lround(notice_.height * notice_.scale));
        const int x = area.left + (area.right - area.left - width) / 2;
        const int y = area.top + (area.bottom - area.top - height) / 2;
        SetWindowPos(notice_.window, HWND_TOPMOST, x, y, width, height,
                     SWP_NOACTIVATE | SWP_SHOWWINDOW);
        InvalidateRect(notice_.window, nullptr, FALSE);
        noticeUntil_ = GetTickCount64() + 2400;
    }

    static void drawSlider(const Canvas& canvas, int left, int right, int y, double ratio, COLORREF color) {
        const int position = left + static_cast<int>(std::lround((right - left) * ratio));
        canvas.rect(left, y - 2, right, y + 2, RGB(62, 79, 95));
        canvas.rect(left, y - 2, position, y + 2, color);
        canvas.rect(position - 4, y - 6, position + 4, y + 6, white);
    }

    static void drawProfileButton(const Canvas& canvas, const RECT& button, const wchar_t* label,
                                  bool enabled = true, bool highlighted = false) {
        canvas.rect(button.left, button.top, button.right, button.bottom,
                    enabled && highlighted ? RGB(40, 65, 78) : RGB(33, 48, 64));
        canvas.text((button.left + button.right) / 2, (button.top + button.bottom) / 2, label,
                    13, enabled ? (highlighted ? accent : white) : muted, true, true);
    }

    void drawProfileSettings(const Canvas& canvas) const {
        const int screen = hudScreenIndex();
        canvas.rect(hudScreenPicker.left, hudScreenPicker.top, hudScreenPicker.right, hudScreenPicker.bottom, panel);
        drawProfileButton(canvas, previousHudScreen, L"‹", screen != 0);
        drawProfileButton(canvas, nextHudScreen, L"›", std::max(0, screen) < static_cast<int>(displays_.size()));
        canvas.text(441, 20, L"Écran du HUD", 11, muted, false, true);
        const auto label = screen < 0 ? L"Écran déconnecté" : (screen == 0 ? L"Placement libre" : displays_[screen - 1].label);
        canvas.text(441, 36, label, 12, white, true, true);
        const auto profiles = availableProfiles();
        const int lastPage = lastProfilePage(profiles);
        const int page = std::clamp(profilePage_, 0, lastPage);
        const int start = page * profilesPerPage;
        const int count = std::min(profilesPerPage, static_cast<int>(profiles.size()) - start);
        const bool canAdd = nextProfileId(profiles) != 0;
        canvas.text(26, 81, L"Profils", 18, white, true);
        drawProfileButton(canvas, newProfileButton, L"Nouveau profil", canAdd, true);
        drawProfileButton(canvas, copyProfileButton, L"Copier le profil actif", canAdd && activeProfile_ != 0);
        drawProfileButton(canvas, importProfileButton, L"Importer…", canAdd);
        if (profiles.empty() && canAdd) {
            canvas.text(43, (profileRow(0).top + profileRow(0).bottom) / 2, L"Aucun profil enregistré", 15, muted);
        }
        for (int row = 0; row < count; ++row) {
            const int id = profiles[start + row];
            const auto bounds = profileRow(row);
            const bool active = id == activeProfile_;
            canvas.rect(bounds.left, bounds.top, bounds.right, bounds.bottom, active ? RGB(40, 65, 78) : panel);
            if (active) canvas.rect(bounds.left, bounds.top, bounds.left + 3, bounds.bottom, accent);
            const int y = (bounds.top + bounds.bottom) / 2;
            canvas.text(43, y, profileName(id), 15, active ? accent : white, true,
                        false, false, L"Segoe UI", 726, true);
            if (active) canvas.text(452, y, L"Actif", 12, accent, true, true);
            drawProfileButton(canvas, {494, bounds.top + 3, 602, bounds.bottom - 3}, L"Renommer…");
            drawProfileButton(canvas, {613, bounds.top + 3, 722, bounds.bottom - 3}, L"Exporter…");
        }
        if (profileMessage_) canvas.text(26, 431, profileMessage_, 13, profileError_ ? red : accent);
        else if (!canAdd) canvas.text(26, 431, profiles.empty() ? L"Profils indisponibles." : L"Limite de 24 profils atteinte.", 13, muted);
        if (lastPage > 0) {
            drawProfileButton(canvas, previousProfilePageButton, L"‹", page > 0);
            drawProfileButton(canvas, nextProfilePageButton, L"›", page < lastPage);
            canvas.text(649, 431, std::to_wstring(page + 1) + L" / " + std::to_wstring(lastPage + 1),
                        13, muted, false, true);
        }

        canvas.rect(26, 462, 734, 528, panel);
        canvas.text(43, 483, L"Mode test", 16, white, true);
        const bool canTest = canToggleTestMode();
        canvas.text(43, 506, canTest ? L"Affiche tous les widgets avec des données simulées." : L"Disponible en piste.", 13, muted);
        drawProfileButton(canvas, testModeButton, demo_ ? L"Arrêter le test" : L"Lancer le test", canTest, true);
    }

    void drawEditor(const Canvas& canvas) const {
        const auto& [major, minor, patch] = updater::currentVersion;
        static const auto versionLabel = L"Version " + std::to_wstring(major) + L"." +
            std::to_wstring(minor) + L"." + std::to_wstring(patch);
        const bool editDelta = editedWidget_ == 1;
        canvas.text(20, 28, profilePageOpen_ ? L"Personnaliser le HUD" : profileName(activeProfile_), 22, white, true,
                    false, false, L"Segoe UI", 584, true);
        if (!profilePageOpen_) drawProfileButton(canvas, profilePageButton, L"← Retour aux profils");
        canvas.text(640, 28, versionLabel, 13, muted, false, true);
        canvas.rect(editorCloseLeft, 9, 748, 49, panel);
        canvas.text(726, 28, L"×", 24, white, false, true);
        if (profilePageOpen_) {
            drawProfileSettings(canvas);
            return;
        }
        canvas.rect(12, 67, 153, 529, panel);
        for (int tab = 0; tab < static_cast<int>(editorTabs.size()); ++tab) {
            const int y = 76 + tab * editorTabHeight;
            const bool active = editedWidget_ == editorTabs[tab];
            if (active) canvas.rect(18, y, 147, y + editorTabHeight - 2, RGB(40, 65, 78));
            canvas.text(29, y + editorTabHeight / 2, editorLabels[tab], 15, active ? accent : white, true);
        }
        if (confirmWidgetReset_) {
            canvas.text(83, 471, L"Réinitialiser le widget ?", 11, white, true, true);
            canvas.rect(18, 484, 80, 521, RGB(96, 42, 52));
            canvas.rect(85, 484, 147, 521, RGB(43, 57, 70));
            canvas.text(49, 502, L"Confirmer", 11, white, true, true);
            canvas.text(116, 502, L"Annuler", 11, white, true, true);
        } else {
            canvas.rect(18, 484, 147, 521, RGB(43, 57, 70));
            canvas.text(83, 502, L"Réglages par défaut", 11, white, true, true);
        }
        canvas.text(178, 85, L"Affichage", 18, white, true);
        const auto& widget = widgets_[editedWidget_];
        const int rows = editDelta ? static_cast<int>(deltaOptions.size()) : (widget.kind == Kind::PedalInputs ? 2 : 1);
        for (int row = 0; row < rows; ++row) {
            const int option = editDelta ? deltaOptions[row] : (row == 0 ? widgetOptions[editedWidget_] : PedalInputsVertical);
            const int y = editDelta ? deltaOptionTop + deltaOptionHeight / 2 + row * deltaOptionHeight
                                    : widgetOptionTop + widgetOptionHeight / 2 + row * widgetOptionHeight;
            const bool checked = displayOptions_[option];
            const bool enabled = option != TimedSectorsOnly || displayOptions_[ShowSectors];
            canvas.rect(182, y - 8, 198, y + 8, checked && enabled ? accent : RGB(62, 79, 95));
            if (checked) canvas.text(190, y, L"✓", 13, background, true, true);
            canvas.text(208, y, optionLabels[option],
                        option == TimedSectorsOnly || option == KeepInvalidDelta ? 13 : 14, enabled ? white : muted);
        }
        canvas.text(178, 252, L"Dimensions", 18, white, true);
        canvas.text(405, 252, L"Molette", 12, muted, false, true);
        for (int axis = 0; axis < 2; ++axis) {
            const int y = 287 + axis * 38;
            const double scale = axis == 0 ? widget.scale : widget.verticalScale;
            canvas.text(182, y - 2, axis == 0 ? L"Largeur" : L"Hauteur", 13, white);
            canvas.text(394, y - 2, std::to_wstring(std::lround(100 * scale)) + L" %", 13, muted, false, true);
            drawSlider(canvas, 182, 394, y + 13, (scale - 0.65) / 1.85, accent);
        }
        if (widget.kind == Kind::Relative) {
            drawRelativeSettings(canvas);
            return;
        }
        canvas.rect(175, 369, 742, 531, panel);
        canvas.text(widget.kind == Kind::DeltaMode ? 451 : 188, 388, L"Aperçu", 13, muted, true);
        if (editedWidget_ == 7) {
            RadarTelemetry example{};
            example.cars[0] = {3.5f, 6.f};
            example.cars[1] = {-5.f, -19.f};
            example.count = 2;
            for (int i = 0; i < static_cast<int>(radarOptions.size()); ++i) {
                const int y = 153 + i * 32;
                const auto option = radarOptions[i];
                canvas.rect(182, y - 8, 198, y + 8, displayOptions_[option] ? accent : RGB(62, 79, 95));
                if (displayOptions_[option]) canvas.text(190, y, L"✓", 13, background, true, true);
                canvas.text(208, y, optionLabels[option], 14, white);
            }
            canvas.text(454, 85, L"Son du radar", 18, white, true);
            canvas.rect(radarSoundSelector.left, radarSoundSelector.top, radarSoundSelector.right,
                        radarSoundSelector.bottom, RGB(40, 65, 78));
            canvas.text(468, 124, radarSounds::names[radarTone_], 14, white, true);
            canvas.text(717, 124, radarSoundMenuOpen_ ? L"▴" : L"▾", 15, accent, true, true);
            drawProfileButton(canvas, radarSoundPreviewButton, L"Écouter au niveau max.");
            drawRadarLevel(canvas, radarMinVolumeY, L"Niveau minimum", radarMinDb_);
            drawRadarLevel(canvas, radarMaxVolumeY, L"Niveau maximum", radarMaxDb_);
            drawRadar(canvas.translated(387, 372).rescaled(0.79), example);
            if (radarSoundMenuOpen_) drawRadarSoundMenu(canvas);
            return;
        }
        if (widget.kind == Kind::RaceInfo) {
            drawRaceInfo(canvas.translated(283, 391), RaceInformation{true, true, 135, 200, 60.f}, 3, true, false);
            return;
        }
        if (widget.kind == Kind::Damage) {
            drawDamage(canvas.translated(341, 401).rescaled(0.84), sampleDamage);
            return;
        }
        if (widget.kind == Kind::PedalInputs) {
            canvas.text(454, 85, L"Couleurs des barres", 18, white, true);
            drawRangeColors(canvas, pedalInputColorLabels, pedalInputColors_, selectedPedalInputColor_);
            const double scale = std::min(1.0, 120.0 / widget.height);
            const int x = 458 - static_cast<int>(std::lround(widget.width * scale / 2));
            const int y = 462 - static_cast<int>(std::lround(widget.height * scale / 2));
            drawPedalInputs(canvas.translated(x, y).rescaled(scale), Pedals{0.36f, 0.07f, false, false, 0.48f});
            return;
        }
        if (widget.kind == Kind::LastLap) {
            drawLapTime(canvas.translated(320, 396), L"DERNIER TOUR", 93.047f);
            return;
        }
        if (widget.kind == Kind::DeltaMode) {
            drawDeltaShortcutSettings(canvas);
            drawDeltaMode(canvas.translated(465, 422), widget, exampleRecordLap);
            return;
        }
        if (editedWidget_ == 8) {
            drawStartLights(canvas.translated(309, 433), 3);
            return;
        }
        if (editedWidget_ == 6) {
            drawGeneral(canvas.translated(296, 401),
                        VehicleStatus{2, 1, 1, headlightsOn, 58.5f, 93.f, BoostState::Ready, BoostState::Idle}, {}, 18, 6, true);
            return;
        }
        if (editedWidget_ == 5) {
            drawFuel(canvas.translated(183, 405), fuelDisplay_);
            return;
        }
        if (editedWidget_ == 4) {
            canvas.text(182, 161, L"Durée affichée", 14, white, true);
            canvas.text(394, 161, std::to_wstring(pedalSeconds_) + L" s", 13, muted, false, true);
            drawSlider(canvas, 182, 394, 194, (pedalSeconds_ - minPedalSeconds) /
                       double(maxPedalSeconds - minPedalSeconds), accent);
            canvas.text(182, 216, L"2 s", 11, muted);
            canvas.text(394, 216, L"30 s", 11, muted, false, true);
            canvas.text(454, 85, L"Couleurs des courbes", 18, white, true);
            for (int i = 0; i < PedalColorCount; ++i) {
                const int x = 454 + (i % 2) * 142;
                const int y = 105 + (i / 2) * 34;
                canvas.rect(x + 2, y + 2, x + 138, y + 32, selectedPedalColor_ == i ? RGB(40, 65, 78) : panel);
                canvas.rect(x + 8, y + 9, x + 24, y + 25, pedalColors_[i]);
                canvas.text(x + 30, y + 17, pedalColorLabels[i], 11, white);
            }
            drawRgbSliders(canvas, pedalColors_[selectedPedalColor_]);
            drawTelemetry(canvas.translated(265, 402));
            return;
        }
        if (widget.kind == Kind::Tires) {
            drawEditorTabs(canvas, L"Couleurs", L"Polices", editTireFonts_);
            if (editTireFonts_) {
                for (int i = 0; i < TireFontCount; ++i) {
                    const auto& option = tireFontOptions[i];
                    const int y = tireFontRowTop + i * tireFontRowHeight;
                    canvas.text(476, y + 10, option.label, 14, white);
                    canvas.text(712, y + 10, std::to_wstring(tireFontSizes_[i]), 13, muted, false, true);
                    drawSlider(canvas, 476, 712, y + 35,
                               double(tireFontSizes_[i] - option.minimum) / (option.maximum - option.minimum), accent);
                }
            } else {
                drawRangeColors(canvas, tireColorLabels, tireColors_, selectedTireColor_);
            }
            canvas.text(454, 344, L"E extérieur   ·   M milieu   ·   I intérieur", 12, muted);
            drawTires(canvas.translated(458 - tireWidgetWidth() / 2, 379), sampleTires);
            return;
        }
        if (editedWidget_ == 2) {
            drawMotecEditor(canvas);
            return;
        }
        if (!editDelta) {
            drawLapTime(canvas.translated(306, 396), L"MEILLEUR TOUR PERSONNEL", 93.214f);
            return;
        }
        drawEditorTabs(canvas, L"Couleurs", L"Polices", editFonts_);
        if (editFonts_) drawTimingFonts(canvas);
        else drawDeltaColors(canvas);
        Frame example{};
        example.delta = !editFonts_ && selectedColor_ == Loss ? 0.425f : -0.425f;
        example.personalBest = 92.614f;
        example.previousLap = 93.214f;
        example.lastLapValid = true;
        const std::array<Sector, 3> sample{{{30.871f, Pace::Gain}, {25.918f, Pace::Record}, {35.825f}}};
        const auto exampleTime = deltaMode_ == DeltaMode::PersonalRecord ? Seconds{exampleRecordLap}
            : deltaMode_ == DeltaMode::LastValid ? example.previousLap : example.personalBest;
        drawDelta(canvas.translated(314, 392), &example, sample, true, false, example.delta, exampleTime);
    }

    void drawRadarSoundMenu(const Canvas& canvas) const {
        const auto first = radarSoundRow(0);
        const auto last = radarSoundRow(static_cast<int>(radarSounds::names.size()) - 1);
        canvas.rect(first.left - 1, first.top - 1, last.right + 1, last.bottom + 1, RGB(62, 79, 95));
        for (int i = 0; i < static_cast<int>(radarSounds::names.size()); ++i) {
            const auto row = radarSoundRow(i);
            const bool selected = i == radarTone_;
            const int y = (row.top + row.bottom) / 2;
            canvas.rect(row.left, row.top, row.right, row.bottom, selected ? RGB(40, 65, 78) : background);
            canvas.text(468, y, radarSounds::names[i], 13, selected ? accent : white, selected);
            if (selected) canvas.text(716, y, L"✓", 12, accent, true, true);
        }
    }

    static void drawRadarLevel(const Canvas& canvas, int y, const wchar_t* label, int db) {
        canvas.text(476, y - 21, label, 14, white);
        canvas.text(694, y - 21, std::to_wstring(db) + L" dBFS", 13, muted, false, true);
        drawSlider(canvas, 476, 712, y, double(db - radarQuietestDb) / (radarLoudestDb - radarQuietestDb), accent);
    }

    void drawDeltaShortcutSettings(const Canvas& canvas) const {
        canvas.text(188, 388, L"Référence du delta", 13, muted, true);
        drawProfileButton(canvas, deltaModeButton, deltaModeLabels[static_cast<std::size_t>(deltaMode_)], !capturingDeltaKey_);
        canvas.text(188, 438, capturingDeltaKey_ ? L"Appuie sur une touche ou un bouton" : L"Raccourci du delta", 13, muted, true);
        std::wstring label = L"Associer une touche";
        if (capturingDeltaKey_) label = L"Annuler";
        else if (deltaWheelButton_) label = L"Bouton " + std::to_wstring(deltaWheelButton_->index + 1);
        else if (deltaSwitchKey_) label = deltaKeyName(deltaSwitchKey_);
        canvas.rect(bindDeltaKeyButton.left, bindDeltaKeyButton.top, bindDeltaKeyButton.right, bindDeltaKeyButton.bottom,
                    RGB(40, 65, 78));
        canvas.text(260, 469, label, 13, accent, true, true, false, L"Segoe UI", 132);
        drawProfileButton(canvas, clearDeltaKeyButton, L"Effacer", deltaSwitchKey_ || deltaWheelButton_);
        if (deltaWheelButton_ && !capturingDeltaKey_) {
            const auto& name = deltaWheelButton_->deviceName;
            canvas.text(188, 505, name.empty() ? L"Volant / contrôleur" : name, 11, muted, false,
                        false, false, L"Segoe UI", 232, true);
        }
    }

    void drawRelativeSettings(const Canvas& canvas) const {
        for (int row = 0; row < static_cast<int>(relativeLimits_.size()); ++row) {
            const int count = relativeLimits_[row];
            const auto minus = relativeCountButton(row, false);
            const auto plus = relativeCountButton(row, true);
            const int centerY = (minus.top + minus.bottom) / 2;
            canvas.text(182, centerY, relativeLimitLabels[row], 14, white, true);
            drawProfileButton(canvas, minus, L"−", count > 0);
            drawProfileButton(canvas, plus, L"+", count < maxRelativeRows);
            canvas.text((minus.right + plus.left) / 2, centerY, std::to_wstring(count), 16, accent, true, true);
        }
        canvas.rect(454, 67, 742, 531, panel);
        canvas.text(469, 88, L"Aperçu", 13, muted, true);
        drawRelative(canvas.translated(459, 105).rescaled(0.72), relativePreview());
    }

    static void drawEditorTabs(const Canvas& canvas, const wchar_t* left, const wchar_t* right, bool selectRight) {
        constexpr auto selected = RGB(40, 65, 78);
        canvas.rect(454, 67, 592, 101, selectRight ? panel : selected);
        canvas.rect(596, 67, 738, 101, selectRight ? selected : panel);
        canvas.text(523, 84, left, 15, selectRight ? white : accent, true, true);
        canvas.text(667, 84, right, 15, selectRight ? accent : white, true, true);
    }

    void drawMotecEditor(const Canvas& canvas) const {
        const int selected = editMotecBackground_ ? 2 : (editMotecColors_ ? 1 : 0);
        constexpr std::array tabs{L"Seuils", L"Couleurs", L"Fond"};
        for (int i = 0; i < 3; ++i) {
            const int x = 454 + i * 95;
            canvas.rect(x, 67, x + 92, 101, i == selected ? RGB(40, 65, 78) : panel);
            canvas.text(x + 46, 84, tabs[i], 15, i == selected ? accent : white, true, true);
        }
        constexpr float target = 8200.f;
        float previewRpm = target;
        if (editMotecBackground_) {
            canvas.rect(476, 121, 500, 145, motecBackgroundColor_[0]);
            canvas.text(510, 133, L"Couleur du fond", 14, white, true);
            canvas.text(476, 163, L"Opacité", 13, white);
            canvas.text(712, 163, std::to_wstring(motecBackgroundOpacity_) + L" %", 13, muted, false, true);
            drawSlider(canvas, 476, 712, 187, motecBackgroundOpacity_ / 100.0, accent);
            drawRgbSliders(canvas, motecBackgroundColor_[0]);
        } else if (editMotecColors_) {
            drawRangeColors(canvas, motecColorLabels, motecColors_, selectedMotecColor_);
            if (selectedMotecColor_ == MotecNormal) previewRpm = 5300.f;
            if (selectedMotecColor_ == MotecExceeded) previewRpm = target + shiftTolerance_ + 100.f;
        } else {
            canvas.text(476, 119, L"Plage autour de la cible", 13, white);
            canvas.text(702, 119, L"±" + std::to_wstring(shiftTolerance_) + L" tr/min", 13, muted, false, true);
            drawSlider(canvas, 476, 712, 146, shiftTolerance_ / double(maxShiftOffset), motecColors_[MotecApproach]);
            canvas.text(476, 181, L"Alerte avant le rupteur", 13, white);
            canvas.text(702, 181, std::to_wstring(revLimiterWarning_) + L" tr/min", 13, red, false, true);
            drawSlider(canvas, 476, 712, 208, revLimiterWarning_ / double(maxShiftOffset), red);
            canvas.text(476, 243, L"Rouge clignotant", 13, white);
            canvas.text(702, 243, std::to_wstring(revLimiterFlash_) + L" tr/min", 13, red, false, true);
            drawSlider(canvas, 476, 712, 270, revLimiterFlash_ / double(maxShiftOffset), red);
            canvas.text(476, 306, L"Les alertes sont réglées avant le rupteur.", 13, muted);
        }
        Frame example{};
        example.gear = 4;
        example.engineRpm = previewRpm;
        example.speedKmh = 186.f;
        example.maxEngineRpm = std::max(9000.f, previewRpm + std::max(revLimiterWarning_, revLimiterFlash_) + 100.f);
        if (selected == 0) {
            example.maxEngineRpm = 9000.f;
            example.engineRpm = *example.maxEngineRpm - revLimiterFlash_;
        }
        example.shiftRpm = target;
        drawMotec(canvas.translated(351, 380), &example, true);
    }

    static void drawRangeColors(const Canvas& canvas, const std::array<const wchar_t*, 3>& labels,
                                const std::array<COLORREF, 3>& colors, int selected) {
        for (int i = 0; i < static_cast<int>(colors.size()); ++i) {
            const int y = 105 + i * 34;
            canvas.rect(456, y + 2, 736, y + 32, selected == i ? RGB(40, 65, 78) : panel);
            canvas.rect(463, y + 9, 479, y + 25, colors[i]);
            canvas.text(486, y + 17, labels[i], 13, white);
        }
        drawRgbSliders(canvas, colors[selected]);
    }

    void drawTimingFonts(const Canvas& canvas) const {
        for (int i = 0; i < FontRoleCount; ++i) {
            const int x = 454 + (i % 2) * 142;
            const int y = 105 + (i / 2) * 34;
            const bool selected = selectedFont_ == i;
            canvas.rect(x, y + 2, x + 138, y + 32, selected ? RGB(40, 65, 78) : panel);
            canvas.text(x + 11, y + 17, fontOptions[i].label, 13, selected ? accent : white, true);
        }
        const auto& font = timingFonts_[selectedFont_];
        const auto& options = fontOptions[selectedFont_];
        canvas.text(454, 183, L"Famille de police", 13, muted);
        for (int i = 0; i < static_cast<int>(fontFamilies.size()); ++i) {
            const int x = 454 + i * 94;
            canvas.rect(x, 192, x + 90, 222, font.family == i ? RGB(40, 65, 78) : panel);
            canvas.text(x + 45, 207, fontFamilies[i], 13, font.family == i ? accent : white,
                        true, true, false, fontFamilies[i]);
        }
        canvas.text(476, 242, L"Taille du texte", 13, muted);
        canvas.text(712, 242, std::to_wstring(font.size) + L" px", 13, muted, false, true);
        drawSlider(canvas, 476, 712, 263,
                   (font.size - options.minimum) / double(options.maximum - options.minimum), accent);
    }

    void drawDeltaColors(const Canvas& canvas) const {
        for (int i = 0; i < ColorCount; ++i) {
            const int x = 454 + (i % 2) * 142;
            const int y = 105 + (i / 2) * 34;
            canvas.rect(x + 2, y + 2, x + 138, y + 32, selectedColor_ == i ? RGB(40, 65, 78) : panel);
            canvas.rect(x + 9, y + 9, x + 25, y + 25, deltaColors_[i]);
            canvas.text(x + 32, y + 17, colorLabels[i], 12, white);
        }
        drawRgbSliders(canvas, deltaColors_[selectedColor_]);
    }

    static void drawRgbSliders(const Canvas& canvas, COLORREF chosen) {
        const std::array channels{GetRValue(chosen), GetGValue(chosen), GetBValue(chosen)};
        constexpr std::array<const wchar_t*, 3> channelNames{L"Rouge", L"Vert", L"Bleu"};
        constexpr std::array channelColors{red, green, RGB(114, 161, 255)};
        for (int i = 0; i < 3; ++i) {
            const int y = 234 + i * 36;
            canvas.text(476, y, channelNames[i], 13, white);
            canvas.text(712, y, std::to_wstring(channels[i]), 13, muted, false, true);
            drawSlider(canvas, 476, 712, y + 12, channels[i] / 255.0, channelColors[i]);
        }
    }

    const LapTiming& displayedTiming() const { return demo_ ? demoTiming_ : timing_; }

    LastLapComparison activeDeltaComparison() const {
        switch (deltaMode_) {
        case DeltaMode::LastValid:
            if (lastLapComparison_.lapTime) return lastLapComparison_;
            return frame_ ? sessionBestComparison(*frame_, displayedTiming(), frame_->personalBest) : LastLapComparison{};
        case DeltaMode::PersonalRecord: return recordComparison_;
        default: return frame_ ? LastLapComparison{frame_->delta, frame_->personalBest} : LastLapComparison{};
        }
    }

    Seconds deltaForDisplay() const { return activeDeltaComparison().delta; }

    bool liveDeltaVisible() const {
        if (deltaMode_ != DeltaMode::SessionBest) return deltaForDisplay().has_value() && !displayedTiming().checkingClockReset();
        return demo_ || !displayedTiming().restarted() || (frame_ && frame_->delta);
    }

    DeltaLayout currentDeltaLayout() const {
        return deltaLayout(frame_ ? &*frame_ : nullptr, cards_, liveDeltaVisible(), displayedTiming().firstLapAfterReset());
    }

    DeltaLayout deltaLayout(const Frame* frame, const std::array<Sector, 3>& cards,
                            bool showLive, bool freshSectorsOnly) const {
        const int deltaSize = timingFonts_[DeltaFont].size;
        DeltaLayout layout{2 + deltaSize / 2, deltaSize + 6, deltaSize + 19};
        int rowTop = showLive ? layout.barBottom : 0;
        const auto addRow = [&](FontRole role) {
            const int size = timingFonts_[role].size;
            const int center = rowTop + (size + 5) / 2;
            rowTop += size + 5;
            return center;
        };
        const bool showUnavailable = !freshSectorsOnly && !displayOptions_[TimedSectorsOnly];
        if (displayOptions_[ShowSectors] && std::any_of(cards.begin(), cards.end(), [showUnavailable](const Sector& sector) {
            return sector.time || sector.pace == Pace::Invalid || (sector.active && showUnavailable);
        })) {
            layout.sectorY = addRow(SectorFont);
        }
        if (showLive && displayOptions_[ShowEstimate]) layout.estimateY = addRow(EstimateFont);
        if (displayOptions_[ShowLast] && previousValidLap(frame)) {
            layout.lastY = addRow(LastLapFont);
        }
        layout.height = rowTop + 2;
        return layout;
    }

    void drawDelta(const Canvas& canvas, const Frame* frame, const std::array<Sector, 3>& cards,
                   bool showLive, bool freshSectorsOnly, Seconds delta, Seconds referenceTime, bool estimated = false) const {
        const int w = widgets_[1].width;
        const auto layout = deltaLayout(frame, cards, showLive, freshSectorsOnly);
        if (showLive) {
            const auto color = !delta || *delta == 0 ? deltaColors_[Text] : (*delta < 0 ? deltaColors_[Gain] : deltaColors_[Loss]);
            const auto& deltaFont = timingFonts_[DeltaFont];
            const auto text = (estimated && delta ? L"≈ " : L"") + timeText(delta, true);
            canvas.text(w / 2, layout.deltaY, text, deltaFont.size, color, true, true, true,
                        fontFamilies[deltaFont.family], w - 6);
            const double center = w / 2.0;
            canvas.rect(0, layout.barBottom - 2, w, layout.barBottom, deltaColors_[Track]);
            if (delta && *delta != 0) {
                const double fraction = std::clamp(*delta / 2.0, -1.0, 1.0);
                const double edge = center - fraction * center;
                canvas.rect(std::min(center, edge), layout.barTop, std::max(center, edge), layout.barBottom, color);
            }
            canvas.rect(center, layout.barTop, center + 1, layout.barBottom, deltaColors_[Text]);
        }
        constexpr std::array sectorNames{L"S1: ", L"S2: ", L"S3: "};
        const auto& sectorFont = timingFonts_[SectorFont];
        const int cellWidth = w / static_cast<int>(sectorNames.size());
        const bool showUnavailable = !freshSectorsOnly && !displayOptions_[TimedSectorsOnly];
        for (std::size_t i = 0; layout.sectorY >= 0 && i < cards.size(); ++i) {
            const auto [time, pace, active] = cards[i];
            if (!time && pace != Pace::Invalid && !(active && showUnavailable)) continue;
            const int x = static_cast<int>(i) * cellWidth + cellWidth / 2;
            const auto sectorColor = pace == Pace::Invalid ? red : pace == Pace::Record ? deltaColors_[Record]
                : pace == Pace::Gain ? deltaColors_[SectorGain] : deltaColors_[Text];
            canvas.text(x, layout.sectorY, sectorNames[i] + timeText(time), sectorFont.size,
                        sectorColor, true, true, true, fontFamilies[sectorFont.family], cellWidth - 4);
        }
        Seconds estimate;
        const auto last = previousValidLap(frame);
        const auto personal = frame ? frame->personalBest : Seconds{};
        if (delta && referenceTime) estimate = positive(*referenceTime + *delta);
        const bool personalRecord = last && personal && std::abs(*last - *personal) < 0.0005f;
        const auto drawLine = [&](FontRole role, int y, const wchar_t* label, Seconds value, COLORREF color) {
            const auto& font = timingFonts_[role];
            const auto family = fontFamilies[font.family];
            const int valueX = std::max(98, font.size * 7 + 4);
            canvas.text(2, y, label, font.size, deltaColors_[Text], true, false, true, family);
            canvas.text(valueX, y, timeText(value), font.size, color, true, false, true, family);
        };
        if (layout.estimateY >= 0) {
            drawLine(EstimateFont, layout.estimateY, L"Temps est.", estimate, deltaColors_[Text]);
        }
        if (layout.lastY >= 0) {
            drawLine(LastLapFont, layout.lastY, L"Dernier tour", last,
                     personalRecord ? deltaColors_[Record] : deltaColors_[Text]);
        }
    }

    void drawMotec(const Canvas& canvas, const Frame* frame, bool preview = false) const {
        if (motecBackgroundOpacity_ > 0) {
            const auto fill = preview ? mixColor(panel, motecBackgroundColor_[0], motecBackgroundOpacity_ / 100.f)
                                      : motecBackgroundMarker;
            canvas.roundedRect(0, 0, 216, 140, 16, fill);
        }
        const auto rpm = frame ? frame->engineRpm : std::nullopt;
        const auto maximum = frame ? frame->maxEngineRpm : std::nullopt;
        const auto gear = frame ? frame->gear : std::nullopt;
        const double progress = rpm && maximum ? std::clamp(double(*rpm / *maximum), 0.0, 1.0) : 0;
        const bool canUpshift = frame && (!gear || (*gear > 0 && (frame->numGears <= 0 || *gear < frame->numGears)));
        const float fallback = frame && frame->shiftRpm ? *frame->shiftRpm : (maximum ? *maximum * 0.92f : 0.f);
        const float target = canUpshift ? frame->advisedShiftRpm.value_or(fallback) : 0.f;
        const bool aboveTarget = rpm && target > 0 && *rpm > target + shiftTolerance_;
        const bool nearTarget = rpm && target > 0 && *rpm >= std::max(0.f, target - shiftTolerance_);
        const auto reachedLimiterWarning = [rpm, maximum](int offset) {
            return rpm && maximum && *rpm >= std::max(0.f, *maximum - offset);
        };
        const bool flashing = reachedLimiterWarning(revLimiterFlash_);
        const bool nearLimiter = flashing || reachedLimiterWarning(revLimiterWarning_);
        const bool dimmed = flashing && !motecFlashOn_;
        const bool showRed = nearLimiter || aboveTarget;
        const auto lit = nearLimiter ? red
            : motecColors_[aboveTarget ? MotecExceeded : (nearTarget ? MotecApproach : MotecNormal)];
        constexpr int segments = 34;
        constexpr int center = 108, baseline = 101;
        for (int i = 0; i < segments; ++i) {
            const double start = (i + 0.12) / segments;
            const double end = (i + 0.88) / segments;
            canvas.arcSegment(center, baseline, 75, 91, start, end, RGB(51, 66, 82));
            if (!dimmed && progress > start) canvas.arcSegment(center, baseline, 75, 91, start, std::min(end, progress), lit);
        }
        std::wstring gearLabel = L"—";
        if (gear) gearLabel = *gear == -1 ? L"R" : (*gear == 0 ? L"N" : std::to_wstring(*gear));
        canvas.text(center, 74, gearLabel, 61, !dimmed && showRed ? lit : white, true, true, true);
        const auto rpmLabel = rpm ? std::to_wstring(std::lround(*rpm)) + L"  tr/min" : L"—  tr/min";
        canvas.text(center, 115, rpmLabel, 15, !dimmed && (showRed || nearTarget) ? lit : white, true, true, true);
        const auto speed = frame ? frame->speedKmh : std::nullopt;
        const auto speedLabel = speed ? std::to_wstring(std::lround(*speed)) : L"—";
        canvas.text(center, 132, speedLabel + L" km/h", 12, white, true, true, true);
    }

    static COLORREF mixColor(COLORREF from, COLORREF to, float weight) {
        const auto mix = [weight](BYTE low, BYTE high) {
            return static_cast<BYTE>(std::lround(low + (high - low) * weight));
        };
        return RGB(mix(GetRValue(from), GetRValue(to)), mix(GetGValue(from), GetGValue(to)),
                   mix(GetBValue(from), GetBValue(to)));
    }

    static COLORREF temperatureColor(std::optional<float> temperature, std::optional<float> cold,
                                     std::optional<float> hot, const std::array<COLORREF, 3>& colors,
                                     float transition = 0.f) {
        if (!temperature || !cold || !hot) return muted;
        if (*temperature < *cold) {
            if (transition <= 0.f) return colors[TireCold];
            return mixColor(colors[TireInRange], colors[TireCold], std::min(1.f, (*cold - *temperature) / transition));
        }
        if (*temperature > *hot) {
            if (transition <= 0.f) return colors[TireHot];
            return mixColor(colors[TireInRange], colors[TireHot], std::min(1.f, (*temperature - *hot) / transition));
        }
        return colors[TireInRange];
    }

    static std::wstring temperatureText(std::optional<float> temperature) {
        return temperature ? std::to_wstring(std::lround(*temperature)) + L"°" : L"—";
    }

    void drawTires(const Canvas& canvas, const std::array<Tire, 4>& tires) const {
        constexpr std::array leftBands{L"E ", L"M ", L"I "};
        constexpr std::array rightBands{L"I ", L"M ", L"E "};
        constexpr auto rubber = RGB(19, 30, 39);
        constexpr auto dustRed = RGB(249, 52, 70);
        constexpr float tireTransitionCelsius = 15.f;
        const int columnWidth = tireColumnWidth();
        const int tireWidth = 3 * columnWidth + 10;
        for (std::size_t index = 0; index < tires.size(); ++index) {
            const bool right = index % 2 != 0;
            const bool front = index < 2;
            const auto tireCanvas = canvas.translated(right ? 71 + tireWidth : 53, front ? 17 : 78);
            const auto& tire = tires[index];
            const auto& labels = right ? rightBands : leftBands;
            const auto rim = mixColor(rubber, dustRed, tire.dust.value_or(0.f));
            tireCanvas.roundedRect(0, 0, tireWidth, 51, 9, rim);
            tireCanvas.roundedRect(3, 3, tireWidth - 3, 48, 6, rubber);
            for (std::size_t band = 0; band < tire.tread.size(); ++band) {
                const int x = 5 + static_cast<int>(band) * columnWidth;
                const auto temperature = tire.tread[band];
                const auto color = temperatureColor(temperature, tire.cold, tire.hot, tireColors_, tireTransitionCelsius);
                tireCanvas.rect(x, 6, x + columnWidth - 1, 45, mixColor(rubber, color, 0.38f));
                tireCanvas.text(x + columnWidth / 2, front ? -9 : 62, std::wstring(labels[band]) + temperatureText(temperature),
                                tireFontSizes_[TireTemperatureFont], color, true, true, true, L"Segoe UI", columnWidth - 1);
            }
            wchar_t pressure[32] = L"— kPa";
            if (tire.pressure) swprintf_s(pressure, L"%.1f kPa", *tire.pressure);
            tireCanvas.text(tireWidth / 2, 19, pressure, tireFontSizes_[TirePressureFont], white, true, true, true,
                            L"Segoe UI", tireWidth - 10);
            const auto remaining = tire.remaining ? std::to_wstring(std::lround(*tire.remaining * 100.f)) + L" %" : L"—";
            tireCanvas.text(tireWidth / 2, 37, remaining, tireFontSizes_[TireRemainingFont], white, true, true, true);

            const auto brakeColor = temperatureColor(tire.brakeTemp, tire.brakeCold, tire.brakeHot, defaultTireColors);
            const int brakeX = right ? tireWidth + 26 : -26;
            const int railX = right ? tireWidth + 5 : -9;
            tireCanvas.roundedRect(railX, 11, railX + 4, 40, 3, brakeColor);
            tireCanvas.text(brakeX, 17, L"FREIN", 9, muted, true, true, true);
            tireCanvas.text(brakeX, 33, temperatureText(tire.brakeTemp), tireFontSizes_[TireBrakeFont], brakeColor,
                            true, true, true, L"Segoe UI", 46);
        }
    }

    void drawRadar(const Canvas& canvas, const RadarTelemetry& data) const {
        const bool round = displayOptions_[RadarRound];
        constexpr auto guide = RGB(49, 67, 83);
        if (round) {
            canvas.roundedRect(1, 28, 143, 170, 142, background);
            canvas.rect(13, 99, 131, 100, guide);
            canvas.rect(71, 40, 72, 159, guide);
        } else {
            canvas.roundedRect(0, 0, 144, 194, 12, background);
            canvas.text(72, 12, L"RADAR", 10, muted, true, true);
            canvas.rect(24, 99, 120, 100, guide);
            canvas.rect(71, 23, 72, 176, guide);
        }
        canvas.roundedRect(65, 87, 79, 111, 5, accent);
        for (std::size_t i = 0; i < data.count; ++i) {
            const auto& car = data.cars[i];
            if (!radarInRange(car)) continue;
            const int x = 72 + static_cast<int>(std::lround(car.lateral * (round ? 1.95f : 4.5f)));
            const int y = 99 - static_cast<int>(std::lround(car.ahead * (round ? 1.95f : 2.35f)));
            canvas.roundedRect(x - 5, y - 9, x + 6, y + 10, 4, radarClose(car) ? red : white);
        }
    }

    static void drawStartLights(const Canvas& canvas, int state) {
        canvas.roundedRect(0, 0, 292, 54, 12, background);
        for (int i = 0; i < 5; ++i) {
            const int x = 18 + 53 * i;
            const auto color = state == 6 ? green : (i < state ? RGB(252, 53, 69) : RGB(55, 67, 80));
            canvas.roundedRect(x, 9, x + 39, 47, 38, color);
        }
    }

    void drawRelative(const Canvas& canvas, const RelativeDisplay& display) const {
        const int rows = std::max(1, static_cast<int>(display.rows.size()));
        canvas.roundedRect(0, 0, relativeWidth, relativeHeaderHeight + rows * relativeRowHeight, 7, background);
        canvas.text(11, 14, L"RELATIF", 12, accent, true);
        canvas.text(345, 14, L"Écart", 12, muted, true, true);
        if (display.rows.empty()) {
            canvas.text(11, relativeHeaderHeight + relativeRowHeight / 2, L"En attente des pilotes", 12, muted);
            return;
        }
        int top = relativeHeaderHeight;
        for (const auto& row : display.rows) {
            const int y = top + relativeRowHeight / 2;
            const COLORREF color = row.lapStatus == RelativeLapStatus::LappingPlayer ? red :
                (row.lapStatus == RelativeLapStatus::LappedByPlayer ? lappedDriverColor : (row.player ? accent : white));
            canvas.rect(2, top, relativeWidth - 2, top + relativeRowHeight - 1, row.player ? RGB(40, 65, 78) : panel);
            if (color != white) canvas.rect(2, top, 5, top + relativeRowHeight - 1, color);
            canvas.text(19, y, row.position > 0 ? std::to_wstring(row.position) : L"—", 13, color, true, true);
            const COLORREF classBackground = row.classStatus == RelativeClassStatus::Higher ? RGB(139, 38, 53) :
                (row.classStatus == RelativeClassStatus::Lower ? RGB(31, 74, 128) : background);
            canvas.roundedRect(35, top + 2, 103, top + 22, 4, classBackground);
            if (!canvas.classLogo(relativeClassLogos_, row.classId, 39, top + 3, 60, 18)) {
                canvas.text(69, y, relativeClassLabel(row.classId), 11, white, true, true, false, L"Segoe UI", 62, true);
            }
            canvas.text(114, y, row.name, 14, color, row.player, false, false, L"Segoe UI", 380, true);
            std::wstring gap = row.player ? L"VOUS" : L"—";
            if (row.gapSeconds) {
                const float value = *row.gapSeconds;
                wchar_t text[24]{};
                swprintf_s(text, L"%ls%ls%.1f s", row.approximate ? L"~" : L"", std::signbit(value) ? L"−" : L"+", std::abs(value));
                gap = text;
            }
            canvas.text(345, y, gap, 13, color, true, true, false, L"Segoe UI", 74);
            top += relativeRowHeight;
        }
    }

    static void drawDamage(const Canvas& canvas, const VehicleDamage& damage) {
        constexpr std::array labels{L"Moteur", L"Transmission", L"Aérodynamique", L"Suspension"};
        constexpr COLORREF amber = RGB(255, 202, 92);
        const std::array amounts{damage.engine, damage.transmission, damage.aerodynamics, damage.suspension};
        canvas.roundedRect(0, 0, damageWidth, damageHeight, 7, background);
        canvas.text(11, 14, L"DÉGÂTS", 12, accent, true);
        for (int row = 0; row < static_cast<int>(amounts.size()); ++row) {
            const int top = damageHeaderHeight + row * damageRowHeight;
            const int y = top + damageRowHeight / 2;
            const auto amount = amounts[row];
            const COLORREF color = !amount ? muted : (*amount >= 0.4f ? red : (*amount > 0.f ? amber : green));
            canvas.rect(2, top, damageWidth - 2, top + damageRowHeight - 1, panel);
            canvas.text(11, y, labels[row], 13, white);
            canvas.rect(139, y - 2, 220, y + 2, RGB(54, 72, 90));
            if (amount) canvas.rect(139, y - 2, 139 + *amount * 81, y + 2, color);
            canvas.text(249, y, amount ? std::to_wstring(std::lround(*amount * 100.f)) + L" %" : L"—",
                        13, color, true, true);
        }
    }

    static void drawRaceInfo(const Canvas& canvas, const RaceInformation& info, int traction,
                             bool showTraction, bool active) {
        constexpr COLORREF amber = RGB(255, 221, 72);
        constexpr COLORREF blue = RGB(89, 177, 255);
        int y = 0;
        const auto row = [&](const std::wstring& label, COLORREF color, bool warning = false, bool highlighted = false) {
            canvas.roundedRect(0, y, raceInfoWidth, y + 31, 7, background);
            canvas.roundedRect(9, y + 6, 28, y + 25, 4, color);
            canvas.text(18, y + 15, warning ? L"!" : L"i", 13, background, true, true);
            canvas.text(39, y + 15, label, 16, highlighted ? color : white, warning);
            y += 35;
        };
        if (info.currentLapInvalid) row(L"Ce tour ne comptera pas", amber, true);
        if (info.nextLapInvalid) row(L"Prochain tour non comptabilisé", amber, true);
        if (showTraction) {
            std::wstring label = L"Contrôle de traction : ";
            if (traction >= 0) label += std::to_wstring(traction);
            if (info.tractionPercent) {
                const auto amount = std::to_wstring(std::lround(*info.tractionPercent)) + L" %";
                label += traction >= 0 ? L" [" + amount + L"]" : amount;
            }
            row(label, blue, false, active);
        }
        if (info.incidentPoints >= 0) {
            std::wstring label = L"Incidents : " + std::to_wstring(info.incidentPoints);
            if (info.incidentLimit > 0) label += L" / " + std::to_wstring(info.incidentLimit);
            row(label, blue);
        }
        if (y == 0) row(L"Informations de course", blue);
    }

    static void drawGeneral(const Canvas& canvas, const VehicleStatus& data, const Pedals& aids, int laps, int stint,
                            bool lightsLit) {
        constexpr auto blue = RGB(89, 177, 255);
        constexpr auto amber = RGB(255, 221, 72);
        canvas.roundedRect(0, 0, 324, 128, 8, background);
        canvas.rect(1, 35, 323, 66, panel);
        canvas.rect(163, 38, 164, 63, RGB(53, 68, 82));
        const auto setting = [&](int x, const wchar_t* label, int value, COLORREF color) {
            canvas.text(x, 18, std::wstring(label) + (value >= 0 ? L" " + std::to_wstring(value) : L" —"),
                        14, value >= 0 ? color : muted, true, true);
        };
        setting(36, L"EM", data.engineMap, white);
        wchar_t bias[24] = L"BB —";
        if (data.frontBrakeBias) swprintf_s(bias, L"BB %.1f%%", *data.frontBrakeBias);
        canvas.text(112, 18, bias, 14, data.frontBrakeBias ? white : muted, true, true);
        setting(203, L"ABS", data.abs, aids.absActive ? amber : white);
        setting(282, L"TC", data.traction, aids.tractionActive ? blue : white);
        const auto temperature = data.engineTemperature
            ? std::to_wstring(std::lround(*data.engineTemperature)) + L" °C" : L"—";
        canvas.text(82, 51, L"Moteur  " + temperature, 14, data.engineTemperature ? white : muted, true, true);
        const auto icon = canvas.translated(226, 41);
        const COLORREF lamp = lightsLit ? blue : RGB(92, 111, 130);
        icon.roundedRect(17, 0, 35, 20, 19, lamp);
        icon.roundedRect(19, 2, 33, 18, 16, panel);
        icon.rect(17, 2, 19, 18, lamp);
        for (int y : {5, 10, 15}) icon.line(12, y, 2, y + 2, 2, lamp);
        const auto boost = [&](int x, const wchar_t* label, BoostState state) {
            const wchar_t* suffix = L" —";
            COLORREF color = muted;
            switch (state) {
            case BoostState::Idle: suffix = L"  Inactif"; break;
            case BoostState::Ready: suffix = L"  Prêt"; color = green; break;
            case BoostState::Active: suffix = L"  Actif"; color = blue; break;
            case BoostState::Charging: suffix = L"  Recharge"; color = amber; break;
            default: break;
            }
            canvas.text(x, 83, std::wstring(label) + suffix, 14, color, true, true);
        };
        boost(82, L"DRS", data.drs);
        boost(244, L"P2P", data.pushToPass);
        canvas.rect(1, 100, 323, 126, panel);
        const auto lapCount = [](int count) { return count >= 0 ? std::to_wstring(count) : L"—"; };
        canvas.text(82, 113, L"Session  " + lapCount(laps), 13, white, true, true);
        canvas.text(244, 113, L"Relais  " + lapCount(stint), 13, white, true, true);
    }

    static void drawFuel(const Canvas& canvas, const FuelDisplay& data) {
        constexpr int columns = 8, columnWidth = 69;
        constexpr std::array headers{L"", L"Restant", L"Par tour", L"Dern. tour", L"Jusq. fin",
                                     L"Tours est.", L"Temps est.", L"À ajouter"};
        const auto number = [](std::optional<float> amount) -> std::wstring {
            if (!amount || !std::isfinite(*amount)) return L"—";
            wchar_t buffer[24]{};
            swprintf_s(buffer, L"%.1f", *amount);
            return buffer;
        };
        canvas.roundedRect(0, 0, 552, 112, 8, background);
        canvas.rect(1, 27, 551, 54, panel);
        canvas.rect(1, 82, 551, 109, RGB(21, 32, 45));
        canvas.text(12, 14, L"CARBURANT", 12, accent, true);
        canvas.text(235, 14, L"Moy.  " + timeText(data.averagePace), 12, muted, true);
        canvas.text(405, 14, L"Meil.  " + timeText(data.bestPace), 12, muted, true);
        for (int i = 1; i < columns; ++i) {
            int x = i * columnWidth;
            canvas.rect(x, 28, x + 1, 108, RGB(42, 57, 72));
            canvas.text(x + columnWidth / 2, 41, headers[i], 11, muted, true, true);
        }
        const auto row = [&](const FuelRow& values, const wchar_t* label, int y) {
            const std::array cells{std::wstring(label), number(values.remaining), number(values.perLap),
                number(values.lastLap), number(values.toFinish), number(values.lapsLeft),
                values.timeLeft ? timeText(values.timeLeft) : L"—", number(values.toAdd)};
            for (int i = 0; i < columns; ++i) {
                const auto color = i == 7 && values.toAdd && *values.toAdd > 0.05f ? red : white;
                canvas.text(i * columnWidth + columnWidth / 2, y, cells[i], 13, color, true, true,
                            false, L"Segoe UI", columnWidth - 4);
            }
        };
        row(data.fuel, L"Carb. (L)", 68);
        row(data.energy, L"V.E. (%)", 96);
    }

    static void drawLapTime(const Canvas& canvas, const wchar_t* label, Seconds value) {
        canvas.text(14, 20, label, 11, white, true, false, true);
        canvas.text(14, 49, timeText(value), 30, white, true, false, true);
    }

    void drawDeltaMode(const Canvas& canvas, const Widget& widget, Seconds referenceTime, bool needsTrace = false) const {
        const auto mode = deltaMode_ == DeltaMode::PersonalRecord ? L"Record personnel · All time"
            : deltaModeLabels[static_cast<std::size_t>(deltaMode_)];
        const auto time = referenceTime ? timeText(referenceTime) + (needsTrace ? L" · Trace à enregistrer" : L"")
            : deltaMode_ == DeltaMode::PersonalRecord ? L"Aucun record enregistré" : L"En attente d’un tour valide";
        canvas.text(widget.width / 2, 14, mode, 14, accent, true, true, true, L"Segoe UI", widget.width - 12);
        canvas.text(widget.width / 2, 35, time, referenceTime && !needsTrace ? 20 : 13, white, true, true, true,
                    L"Segoe UI", widget.width - 12);
    }

    void drawPedalInputs(const Canvas& canvas, const Pedals& pedals) const {
        constexpr int barLeft = 54, barRight = pedalInputsWidth - 4;
        constexpr int barTop = 29, barBottom = verticalPedalHeight - 5;
        constexpr COLORREF pedalBackground = RGB(13, 16, 20);
        const std::array levels{pedals.throttle, pedals.brake, pedals.clutch};
        // Settings store colors in throttle, brake, clutch order. Display pedals in their physical order.
        constexpr std::array pedalOrder{2, 1, 0};
        for (int i = 0; i < static_cast<int>(levels.size()); ++i) {
            const auto pedal = pedalOrder[i];
            const double fill = levels[pedal].value_or(0.f);
            const auto text = levels[pedal] ? std::to_wstring(std::lround(fill * 100)) : L"—";
            const auto color = pedalInputColors_[pedal] == transparentKey ? RGB(1, 0, 2) : pedalInputColors_[pedal];
            if (displayOptions_[PedalInputsVertical]) {
                const int x = i * (pedalColumnWidth + pedalRowGap);
                canvas.rect(x, 0, x + pedalColumnWidth, verticalPedalHeight, pedalBackground);
                canvas.rect(x + 5, barTop, x + pedalColumnWidth - 5, barBottom, RGB(27, 34, 41));
                if (fill > 0) {
                    canvas.rect(x + 5, barBottom - fill * (barBottom - barTop), x + pedalColumnWidth - 5, barBottom, color);
                }
                canvas.text(x + pedalColumnWidth / 2, 15, text, 18, white, true, true, false,
                            L"Segoe UI", pedalColumnWidth - 4);
            } else {
                const int y = i * (pedalRowHeight + pedalRowGap);
                canvas.rect(0, y, pedalInputsWidth, y + pedalRowHeight, pedalBackground);
                if (fill > 0) {
                    canvas.rect(barLeft, y + 4, barLeft + fill * (barRight - barLeft), y + pedalRowHeight - 4, color);
                }
                canvas.text(28, y + pedalRowHeight / 2, text, 18, white, true, true);
            }
        }
    }

    void drawTelemetry(const Canvas& canvas) const {
        canvas.roundedRect(0, 0, pedalGraphWidth, pedalGraphHeight, 10, background);
        canvas.text(15, 14, L"Accélérateur", 12, pedalColors_[ThrottleColor], true);
        canvas.text(120, 14, L"Frein", 12, pedalColors_[BrakeColor], true);
        canvas.text(208, 14, L"TC", 11, pedalColors_[TractionColor], true);
        canvas.text(246, 14, L"ABS", 11, pedalColors_[AbsColor], true);
        canvas.text(351, 14, std::to_wstring(pedalSeconds_) + L" s", 11, muted, false, true);
        for (int y : {28, 48, 69, 89, 110}) canvas.rect(15, y, 366, y + 1, RGB(45, 58, 73));
        const auto windowMs = pedalSeconds_ * 1000ULL;
        canvas.pedalTrace(pedalHistory_, &Pedals::brake, &Pedals::absActive,
                          pedalColors_[BrakeColor], pedalColors_[AbsColor], windowMs);
        canvas.pedalTrace(pedalHistory_, &Pedals::throttle, &Pedals::tractionActive,
                          pedalColors_[ThrottleColor], pedalColors_[TractionColor], windowMs);
    }

    static HBITMAP dib32(HDC target, SIZE size, void** pixels) {
        BITMAPINFO bitmap{};
        bitmap.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
        bitmap.bmiHeader.biWidth = size.cx;
        bitmap.bmiHeader.biHeight = -size.cy;
        bitmap.bmiHeader.biPlanes = 1;
        bitmap.bmiHeader.biBitCount = 32;
        bitmap.bmiHeader.biCompression = BI_RGB;
        return CreateDIBSection(target, &bitmap, DIB_RGB_COLORS, pixels, nullptr, 0);
    }

    void paint(const Widget& widget) const {
        PAINTSTRUCT paint{};
        const auto target = BeginPaint(widget.window, &paint);
        RECT client{};
        GetClientRect(widget.window, &client);
        const auto buffer = CreateCompatibleDC(target);
        const bool solid = !isWidget(widget.kind);
        const bool graphicsOnly = widget.kind == Kind::StartLights || (widget.kind == Kind::Radar && displayOptions_[RadarRound]);
        const bool smooth = !solid && !graphicsOnly;
        const int minimum = widget.kind == Kind::Motec || widget.kind == Kind::Delta ? 3 : 2;
        const double scale = std::max(double(client.right) / widget.width, double(client.bottom) / widget.height);
        const int factor = smooth ? std::clamp(static_cast<int>(std::ceil(scale)) + 1, minimum, 4) : 1;
        const SIZE original{widget.width * factor, widget.height * factor};
        void* samples = nullptr;
        const auto bitmap = smooth ? dib32(target, original, &samples)
            : CreateCompatibleBitmap(target, solid ? client.right : original.cx,
                                     solid ? client.bottom : original.cy);
        if (!buffer || !bitmap) {
            if (bitmap) DeleteObject(bitmap);
            if (buffer) DeleteDC(buffer);
            EndPaint(widget.window, &paint);
            return;
        }
        const auto old = SelectObject(buffer, bitmap);
        const Canvas canvas(buffer, solid ? widget.scale : factor, solid);
        const int w = widget.width;
        const int h = widget.height;
        canvas.rect(0, 0, w, h, solid ? background : transparentKey);
        if (widget.kind == Kind::Customize) {
            canvas.rect(0, 0, 3, h, accent);
            canvas.text(14, h / 2, demo_ ? L"Personnaliser · Mode test" : L"Personnaliser le HUD", 14, white, true);
            canvas.text(w - 18, h / 2, customizeOpen_ && !desktopEditor_ ? L"−" : L"+", 19, accent, true, true);
        } else if (widget.kind == Kind::Editor) {
            drawEditor(canvas);
        } else if (widget.kind == Kind::Notice) {
            canvas.text(w / 2, h / 2,
                        edit_ ? L"Widgets déverrouillés · Glisser avec le clic gauche"
                              : L"Widgets verrouillés · Ctrl + Maj + Alt + L",
                        17, white, true, true, false, L"Segoe UI", w - 24);
        } else if (widget.kind == Kind::Best) {
            drawLapTime(canvas, L"MEILLEUR TOUR PERSONNEL", sessionPersonalBest_);
            canvas.text(14, 75, edit_ ? L"Glisser · Taille à la molette" : status_, 11, white, false, false, true);
        } else if (widget.kind == Kind::LastLap) {
            drawLapTime(canvas, L"DERNIER TOUR", previousValidLap(frame_ ? &*frame_ : nullptr));
        } else if (widget.kind == Kind::Motec) {
            drawMotec(canvas, frame_ ? &*frame_ : nullptr);
        } else if (widget.kind == Kind::Tires) {
            drawTires(canvas, frame_ ? frame_->tires : std::array<Tire, 4>{});
        } else if (widget.kind == Kind::PedalGraph) {
            drawTelemetry(canvas);
        } else if (widget.kind == Kind::PedalInputs) {
            drawPedalInputs(canvas, frame_ ? frame_->pedals : Pedals{});
        } else if (widget.kind == Kind::Fuel) {
            drawFuel(canvas, fuelDisplay_);
        } else if (widget.kind == Kind::General) {
            const auto& counters = demo_ ? demoLapCounters_ : lapCounters_;
            drawGeneral(canvas, frame_ ? frame_->vehicle : VehicleStatus{}, frame_ ? frame_->pedals : Pedals{},
                        counters.sessionLaps(), counters.stintLaps(), headlightsLit(GetTickCount64()));
        } else if (widget.kind == Kind::RaceInfo) {
            drawRaceInfo(canvas, frame_ ? frame_->raceInfo : RaceInformation{},
                         frame_ ? frame_->vehicle.traction : -1, showRaceTraction(), frame_ && frame_->pedals.tractionActive);
        } else if (widget.kind == Kind::Relative) {
            drawRelative(canvas, relativeDisplay_);
        } else if (widget.kind == Kind::Damage) {
            drawDamage(canvas, demo_ ? sampleDamage : (frame_ ? frame_->damage : VehicleDamage{}));
        } else if (widget.kind == Kind::Radar) {
            drawRadar(canvas, frame_ ? frame_->radar : RadarTelemetry{});
        } else if (widget.kind == Kind::StartLights) {
            drawStartLights(canvas, displayedStartLights());
        } else if (widget.kind == Kind::DeltaMode) {
            drawDeltaMode(canvas, widget, activeDeltaComparison().lapTime,
                          deltaMode_ == DeltaMode::PersonalRecord && recordNeedsTrace_);
        } else {
            const auto comparison = activeDeltaComparison();
            drawDelta(canvas, frame_ ? &*frame_ : nullptr, cards_, liveDeltaVisible(), displayedTiming().firstLapAfterReset(),
                      comparison.delta, comparison.lapTime, comparison.estimated);
        }
        if (solid) {
            BitBlt(target, 0, 0, client.right, client.bottom, buffer, 0, 0, SRCCOPY);
        } else {
            presentWidget(widget, target, buffer, original, {client.right, client.bottom},
                          static_cast<const DWORD*>(samples));
        }
        SelectObject(buffer, old);
        DeleteObject(bitmap);
        DeleteDC(buffer);
        EndPaint(widget.window, &paint);
    }

    void presentWidget(const Widget& widget, HDC target, HDC source, SIZE original, SIZE size,
                       const DWORD* samples) const {
        void* pixels = nullptr;
        const auto surface = dib32(target, size, &pixels);
        if (!surface) return;
        const auto layer = CreateCompatibleDC(target);
        if (layer) {
            const auto old = SelectObject(layer, surface);
            SetStretchBltMode(layer, COLORONCOLOR);
            if (!samples && widget.kind == Kind::Radar && displayOptions_[RadarRound]) {
                Canvas(layer, 1.0).rect(0, 0, size.cx, size.cy, transparentKey);
                const auto scale = std::min(double(size.cx) / original.cx, double(size.cy) / original.cy);
                const int width = static_cast<int>(std::lround(original.cx * scale));
                const int height = static_cast<int>(std::lround(original.cy * scale));
                StretchBlt(layer, (size.cx - width) / 2, (size.cy - height) / 2, width, height,
                           source, 0, 0, original.cx, original.cy, SRCCOPY);
            } else if (!samples) {
                StretchBlt(layer, 0, 0, size.cx, size.cy, source, 0, 0, original.cx, original.cy, SRCCOPY);
            }
            GdiFlush();
            // Alpha 1 registers mouse hits over visually transparent pixels in edit mode.
            const DWORD hitAlpha = edit_ ? 0x01000000 : 0;
            const DWORD alpha = static_cast<DWORD>((motecBackgroundOpacity_ * 255 + 50) / 100);
            const auto backgroundColor = motecBackgroundColor_[0];
            const DWORD motecPixel = (alpha << 24) | ((GetRValue(backgroundColor) * alpha / 255) << 16) |
                ((GetGValue(backgroundColor) * alpha / 255) << 8) | (GetBValue(backgroundColor) * alpha / 255);
            const bool motec = widget.kind == Kind::Motec;
            const auto premultiply = [=](DWORD value) -> DWORD {
                const DWORD color = value & 0x00ffffff;
                if (color == 0x00010001) return hitAlpha;
                if (motec && color == 0x00020002) return motecPixel;
                return color | 0xff000000;
            };
            auto* output = static_cast<DWORD*>(pixels);
            if (samples) {
                // Blend subpixel samples after resolving transparency to eliminate colored fringes.
                constexpr DWORD channels = 0x00ff00ff;
                const auto average = [channels](DWORD a, DWORD b, DWORD c, DWORD d) {
                    return (((a & channels) + (b & channels) + (c & channels) + (d & channels) + 0x00020002)
                            >> 2) & channels;
                };
                std::vector<std::array<LONG, 2>> columns(size.cx);
                for (LONG x = 0; x < size.cx; ++x) {
                    columns[x] = {(4 * x + 1) * original.cx / (4 * size.cx),
                                  (4 * x + 3) * original.cx / (4 * size.cx)};
                }
                for (LONG y = 0; y < size.cy; ++y) {
                    const auto rowA = (4 * y + 1) * original.cy / (4 * size.cy) * original.cx;
                    const auto rowB = (4 * y + 3) * original.cy / (4 * size.cy) * original.cx;
                    for (LONG x = 0; x < size.cx; ++x) {
                        const auto [a, b] = columns[x];
                        const DWORD p = premultiply(samples[rowA + a]), q = premultiply(samples[rowA + b]);
                        const DWORD r = premultiply(samples[rowB + a]), s = premultiply(samples[rowB + b]);
                        output[y * size.cx + x] = average(p, q, r, s) |
                            (average(p >> 8, q >> 8, r >> 8, s >> 8) << 8);
                    }
                }
            } else {
                for (LONG i = 0; i < size.cx * size.cy; ++i) output[i] = premultiply(output[i]);
            }
            POINT origin{};
            BLENDFUNCTION blend{AC_SRC_OVER, 0, 255, AC_SRC_ALPHA};
            UpdateLayeredWindow(widget.window, nullptr, nullptr, &size, layer, &origin, 0, &blend, ULW_ALPHA);
            SelectObject(layer, old);
            DeleteDC(layer);
        }
        DeleteObject(surface);
    }

    LRESULT message(Widget& widget, UINT msg, WPARAM wParam, LPARAM lParam) {
        if (taskbarCreated_ && msg == taskbarCreated_ && widget.kind == Kind::Best) {
            addTrayIcon();
            return 0;
        }
        switch (msg) {
        case openProfilesMessage:
            openDesktopProfiles();
            return 0;
        case trayMessage: {
            const UINT event = LOWORD(lParam);
            if (event == WM_CONTEXTMENU || event == NIN_KEYSELECT || event == WM_RBUTTONUP) {
                POINT anchor{GET_X_LPARAM(wParam), GET_Y_LPARAM(wParam)};
                if (event == WM_RBUTTONUP || (anchor.x == -1 && anchor.y == -1)) GetCursorPos(&anchor);
                showTrayMenu(anchor);
            }
            return 0;
        }
        case WM_PAINT: {
            const auto started = GetTickCount64();
            paint(widget);
            const auto duration = GetTickCount64() - started;
            if (duration >= slowHudOperationMs) {
                timingLog_.write("slow_paint widget=" + std::string(widget.name[0] ? widget.name : "controls") +
                    " duration_ms=" + std::to_string(duration));
            }
            return 0;
        }
        case WM_TIMER:
            tick();
            return 0;
        case WM_HOTKEY:
            if (wParam == exitKey) PostQuitMessage(0);
            return 0;
        case WM_CLOSE:
            if (widget.kind == Kind::Editor) {
                closeEditor();
                return 0;
            }
            break;
        case WM_NCHITTEST:
            if (widget.kind == Kind::Editor && desktopEditor_) return HTCLIENT;
            if (!edit_ || widget.kind == Kind::Notice) return HTTRANSPARENT;
            break;
        case WM_MOUSEACTIVATE:
            return widget.kind == Kind::Editor && desktopEditor_ ? MA_ACTIVATE : MA_NOACTIVATE;
        case WM_POINTERACTIVATE:
            return widget.kind == Kind::Editor && desktopEditor_ ? PA_ACTIVATE : PA_NOACTIVATE;
        case WM_SETCURSOR:
            if (widget.kind == Kind::Editor) {
                POINT cursor{};
                const bool onTitle = GetCursorPos(&cursor) && ScreenToClient(widget.window, &cursor) &&
                                     editorTitleAt(editorPoint(cursor));
                SetCursor(LoadCursorW(nullptr, widget.dragging || onTitle ? IDC_SIZEALL : IDC_HAND));
                return TRUE;
            }
            if (widget.kind == Kind::Customize) {
                SetCursor(LoadCursorW(nullptr, IDC_HAND));
                return TRUE;
            }
            if (edit_ && widget.kind != Kind::Notice) {
                SetCursor(LoadCursorW(nullptr, IDC_SIZEALL));
                return TRUE;
            }
            break;
        case WM_LBUTTONDOWN:
            if (widget.kind == Kind::Customize) return 0;
            if (widget.kind == Kind::Editor) {
                const POINT client{GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
                const auto point = editorPoint(client);
                if (editorTitleAt(point)) {
                    widget.grab = client;
                    widget.dragging = true;
                    SetCapture(widget.window);
                } else {
                    editorPress(point.x, point.y);
                }
                return 0;
            }
            if (edit_) {
                widget.grab = {GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
                widget.dragging = true;
                SetCapture(widget.window);
            }
            return 0;
        case WM_MOUSEMOVE:
            if (widget.kind == Kind::Editor) {
                if (wParam & MK_LBUTTON) {
                    POINT cursor{GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
                    if (widget.dragging && ClientToScreen(widget.window, &cursor)) {
                        moveEditor(cursor);
                    } else if (editorSlider_ >= 0) {
                        editSlider(editorPoint(cursor).x);
                    }
                }
                return 0;
            }
            if (widget.dragging) moveWidget(widget);
            return 0;
        case WM_LBUTTONUP:
            if (widget.kind == Kind::Customize && edit_ && visible_) {
                if (profileDialogOpen_) return 0;
                if (customizeOpen_ && !desktopEditor_) closeEditor();
                else {
                    if (desktopEditor_) closeEditor();
                    showEditor();
                }
                return 0;
            }
            if (widget.kind == Kind::Editor) {
                if (widget.dragging) {
                    stopEditorDrag();
                } else if (editorSlider_ >= 0) {
                    editSlider(static_cast<int>(GET_X_LPARAM(lParam) / widget.scale));
                    editorSlider_ = -1;
                    if (GetCapture() == widget.window) ReleaseCapture();
                    saveLayout();
                }
                return 0;
            }
            if (widget.dragging) {
                widget.dragging = false;
                ReleaseCapture();
                saveLayout();
            }
            return 0;
        case WM_MOUSEWHEEL:
            resizeFromWheel(widget, {GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)}, GET_WHEEL_DELTA_WPARAM(wParam));
            return 0;
        case WM_CAPTURECHANGED:
            if (widget.kind == Kind::Editor) {
                widget.dragging = false;
                if (editorSlider_ >= 0) {
                    editorSlider_ = -1;
                    saveLayout();
                }
                return 0;
            }
            if (widget.dragging) saveLayout();
            widget.dragging = false;
            return 0;
        case WM_DISPLAYCHANGE:
            if (widget.kind == Kind::Best) {
                displays_ = hudDisplays::enumerate();
                alignLayoutToScreenMode();
                updateDisplayPlacement();
            }
            return 0;
        }
        return DefWindowProcW(widget.window, msg, wParam, lParam);
    }

    struct Binding { Hud& hud; Widget& widget; };

    static LRESULT CALLBACK dispatch(HWND window, UINT msg, WPARAM wParam, LPARAM lParam) {
        if (msg == WM_NCCREATE) {
            const auto params = reinterpret_cast<CREATESTRUCTW*>(lParam);
            const auto binding = static_cast<Binding*>(params->lpCreateParams);
            binding->widget.window = window;
            SetWindowLongPtrW(window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(binding));
        }
        const auto binding = reinterpret_cast<Binding*>(GetWindowLongPtrW(window, GWLP_USERDATA));
        if (binding) return binding->hud.message(binding->widget, msg, wParam, lParam);
        return DefWindowProcW(window, msg, wParam, lParam);
    }

public:
    explicit Hud(bool demo) : demo_(demo), standaloneDemo_(demo), edit_(demo) {}

    int run(HINSTANCE instance) {
        initializeProfiles();
        if (!profileDirectory_.empty()) personalRecords_.open(profileDirectory_ / L"records");
        displays_ = hudDisplays::enumerate();
        if (!profileDirectory_.empty()) {
            if (const auto preference = profileFile::read(profileDirectory_ / L"hud-display.json")) {
                if (const auto device = preference->text("device")) hudScreenDevice_ = *device;
            }
        }
        if (const auto display = outputDisplay()) layoutScreen_ = display->work;
        for (auto& widget : widgets_) setDefaultPosition(widget);
        timingLog_.open(profileDirectory_);
        const auto& [major, minor, patch] = updater::currentVersion;
        timingLog_.write("start version=" + std::to_string(major) + "." + std::to_string(minor) + "." + std::to_string(patch));
        if (activeProfile_ != 0) {
            if (const auto layout = profileFile::read(profilePath(activeProfile_))) applyLayout(*layout);
        }
        appIcon_ = static_cast<HICON>(LoadImageW(instance, MAKEINTRESOURCEW(appIconResource), IMAGE_ICON,
            GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON), LR_SHARED));
        taskbarCreated_ = RegisterWindowMessageW(L"TaskbarCreated");
        WNDCLASSW cls{};
        cls.hInstance = instance;
        cls.lpfnWndProc = dispatch;
        cls.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        cls.hIcon = appIcon_;
        cls.lpszClassName = hudWindowClass;
        if (!RegisterClassW(&cls)) return 1;
        std::array<Binding, widgetOptions.size() + 3> bindings{{
            {*this, widgets_[0]}, {*this, widgets_[1]}, {*this, widgets_[2]}, {*this, notice_}, {*this, customize_},
            {*this, editor_}, {*this, widgets_[3]}, {*this, widgets_[4]}, {*this, widgets_[5]}, {*this, widgets_[6]},
            {*this, widgets_[7]}, {*this, widgets_[8]}, {*this, widgets_[9]}, {*this, widgets_[10]}, {*this, widgets_[11]},
            {*this, widgets_[relativeWidgetIndex]}, {*this, widgets_[damageWidgetIndex]}, {*this, widgets_[deltaModeWidgetIndex]},
        }};
        for (auto& binding : bindings) {
            auto& widget = binding.widget;
            const DWORD passThrough = widget.kind == Kind::Notice ? WS_EX_TRANSPARENT : 0;
            const auto window = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_LAYERED |
                                                WS_EX_NOACTIVATE | passThrough,
                cls.lpszClassName, L"Taaque HUD", WS_POPUP, widget.x, widget.y,
                widget.width, widget.height, nullptr, nullptr, instance, &binding);
            if (!window) return 1;
            if (!isWidget(widget.kind)) {
                SetLayeredWindowAttributes(window, 0, 245, LWA_ALPHA);
            } else {
                applyMode(widget);
                place(widget);
            }
        }
        const auto control = widgets_.front().window;
        constexpr UINT modifiers = MOD_CONTROL | MOD_SHIFT | MOD_NOREPEAT;
        RegisterHotKey(control, exitKey, modifiers, VK_F9);
        tick();
        if (!standaloneDemo_) openDesktopProfiles();
        if (!SetTimer(control, 1, 33, nullptr)) return 1;
        addTrayIcon();
        MSG event{};
        BOOL result;
        while ((result = GetMessageW(&event, nullptr, 0, 0)) > 0) {
            TranslateMessage(&event);
            DispatchMessageW(&event);
        }
        updateWheelHook(false);
        radarLoop_.stop();
        wheelButtons_.close();
        auto data = trayData();
        Shell_NotifyIconW(NIM_DELETE, &data);
        KillTimer(control, 1);
        UnregisterHotKey(control, exitKey);
        DestroyWindow(notice_.window);
        DestroyWindow(customize_.window);
        DestroyWindow(editor_.window);
        for (auto& widget : widgets_) DestroyWindow(widget.window);
        personalRecords_.finish();
        if (personalRecords_.takeStorageError()) timingLog_.write("personal_record_storage_error");
        timingLog_.write("stop");
        return result == -1 ? 1 : 0;
    }
};
}

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR, int) {
    int argc = 0;
    const auto argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    if (argv && argc == 3 && std::wstring(argv[1]) == L"--apply-update") {
        const int result = updater::apply(argv[2]);
        LocalFree(argv);
        return result;
    }
    const bool demo = argv && argc == 2 && std::wstring(argv[1]) == L"--demo";
    const bool skipUpdate = argv && argc == 2 && std::wstring(argv[1]) == L"--skip-update";
    if (argv) LocalFree(argv);
    const auto processGuard = CreateMutexW(nullptr, FALSE, L"Local\\TaaqueHUD.SingleInstance");
    const DWORD mutexStatus = GetLastError();
    if (!processGuard) return 1;
    if (mutexStatus == ERROR_ALREADY_EXISTS) {
        if (const auto window = FindWindowW(hudWindowClass, nullptr)) {
            DWORD process = 0;
            GetWindowThreadProcessId(window, &process);
            if (process) AllowSetForegroundWindow(process);
            PostMessageW(window, openProfilesMessage, 0, 0);
        }
        CloseHandle(processGuard);
        return 0;
    }
    if (!demo && !skipUpdate && updater::checkAndStage()) {
        CloseHandle(processGuard);
        return 0;
    }
    if (skipUpdate) {
        const auto staged = updater::currentPath().parent_path() / updater::staging;
        for (int attempt = 0; attempt < 5; ++attempt) {
            if (DeleteFileW(staged.c_str()) || GetLastError() == ERROR_FILE_NOT_FOUND) break;
            Sleep(50);
        }
    }
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    const int result = Hud(demo).run(instance);
    CloseHandle(processGuard);
    return result;
}
