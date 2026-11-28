#define UNICODE
#define _UNICODE
#define NOMINMAX
#include "raceroom.hpp"
#include "fuel.hpp"
#include "shift_advisor.hpp"
#include "updater.hpp"
#include <windowsx.h>
#include <shellapi.h>
#include <dwmapi.h>
#include <algorithm>
#include <deque>
#include <filesystem>
#include <fstream>
#include <locale>
#include <regex>
#include <utility>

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
constexpr UINT trayExit = 1;
constexpr UINT trayNewProfile = 100;
constexpr UINT trayProfileBase = 200;
constexpr int profileLimit = 24;

enum class Kind { Best, Delta, Motec, Tires, PedalGraph, Fuel, General, Radar, StartLights, RaceInfo, Notice, Customize, Editor };

bool isWidget(Kind kind) {
    return kind == Kind::Best || kind == Kind::Delta || kind == Kind::Motec ||
           kind == Kind::Tires || kind == Kind::PedalGraph || kind == Kind::Fuel || kind == Kind::General ||
           kind == Kind::Radar || kind == Kind::StartLights || kind == Kind::RaceInfo;
}

enum DisplayOption { ShowBest, ShowDelta, ShowSectors, ShowEstimate, ShowLast, ShowMotec, ShowTires,
                     TimedSectorsOnly, ShowPedals, ShowFuel, ShowGeneral, ShowRadar, ShowStartLights, RadarSound,
                     RadarRound, RadarHideEmpty, KeepInvalidDelta, ShowRaceInfo, OptionCount };
constexpr std::array<bool, OptionCount> defaultDisplayOptions{true, true, true, true, true, true, true, false,
                                                               true, true, true, true, true, true, false, false, false, true};
constexpr std::array radarOptions{RadarSound, RadarRound, RadarHideEmpty};
constexpr std::array widgetOptions{ShowBest, ShowDelta, ShowMotec, ShowTires, ShowPedals, ShowFuel, ShowGeneral,
                                   ShowRadar, ShowStartLights, ShowRaceInfo};
constexpr std::array deltaOptions{ShowDelta, ShowSectors, TimedSectorsOnly, ShowEstimate, ShowLast, KeepInvalidDelta};
constexpr int deltaOptionTop = 104, deltaOptionHeight = 24;
constexpr int editorTabHeight = 40;
constexpr std::array editorTabs{1, 0, 2, 3, 4, 5, 6, 7, 8, 9};
constexpr std::array editorLabels{L"Barre delta", L"Meilleur tour", L"MoTeC", L"Pneus", L"Pédales", L"Carburant", L"Informations",
                                  L"Radar", L"Feux de départ", L"Info de course"};
constexpr std::array optionNames{"showBest", "showDelta", "showSectors", "showEstimate", "showLast", "showMotec", "showTires",
                                 "timedSectorsOnly", "showPedals", "showFuel", "showGeneral", "showRadar", "showStartLights",
                                 "radarSound", "radarRound", "radarHideEmpty", "keepInvalidDelta", "showRaceInfo"};
constexpr std::array optionLabels{
    L"Meilleur tour de la session", L"Widget delta", L"Secteurs", L"Temps au tour estimé", L"Dernier tour", L"Widget MoTeC",
    L"Widget pneus", L"Secteurs chronométrés seulement", L"Graphique des pédales", L"Tableau de carburant",
    L"Informations générales", L"Radar de proximité", L"Feux de départ", L"Bip de proximité",
    L"Radar rond", L"Masquer sans adversaire à portée", L"Garder le delta si le tour est invalide", L"Informations de course",
};
constexpr int raceInfoWidth = 350, raceInfoHeight = 136;
constexpr COLORREF motecBackgroundMarker = RGB(2, 0, 2);
constexpr int motecOpacitySlider = 10;
constexpr UINT trayTest = 2;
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
constexpr int shiftToleranceSlider = 7;
constexpr int revLimiterWarningSlider = 8;
constexpr int maxShiftOffset = 1500;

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
    {{68.f, 79.f, 88.f}, 157.4f, 0.08f, 75.f, 100.f, 0.92f, 318.f, 400.f, 790.f},
    {{108.f, 96.f, 89.f}, 162.8f, 0.13f, 75.f, 100.f, 0.27f, 840.f, 400.f, 790.f},
    {{73.f, 80.f, 90.f}, 155.6f, 0.06f, 75.f, 100.f, 0.58f, 523.f, 400.f, 790.f},
    {{103.f, 98.f, 91.f}, 163.1f, 0.19f, 75.f, 100.f, 0.f, 611.f, 400.f, 790.f},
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
              const wchar_t* family = L"Segoe UI", int cellWidth = 0) const {
        x += x_;
        y += y_;
        const auto create = [&](int height) {
            return CreateFontW(-height, 0, 0, 0, bold ? FW_BOLD : FW_NORMAL,
                FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                outlined ? (opaque_ ? ANTIALIASED_QUALITY : NONANTIALIASED_QUALITY) : CLEARTYPE_QUALITY,
                DEFAULT_PITCH, family);
        };
        auto font = create(pixel(size));
        const auto old = SelectObject(dc_, font);
        const int halfWidth = cellWidth ? cellWidth / 2 : 400;
        RECT area{pixel(x), pixel(y - size), pixel(x + halfWidth), pixel(y + size)};
        if (centered) area.left = pixel(x - halfWidth);
        if (cellWidth) {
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
        const UINT flags = DT_SINGLELINE | DT_VCENTER | DT_NOPREFIX | (centered ? DT_CENTER : DT_LEFT);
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
        {Kind::Tires, "tires", 40, 0, 324, 148},
        {Kind::PedalGraph, "pedals", 0, 0, 380, 122},
        {Kind::Fuel, "fuel", 0, 0, 552, 112},
        {Kind::General, "general", 0, 0, 324, 128},
        {Kind::Radar, "radar", 0, 0, 144, 194},
        {Kind::StartLights, "startLights", 0, 0, 292, 54},
        {Kind::RaceInfo, "raceInfo", 0, 0, raceInfoWidth, raceInfoHeight},
    }};
    bool demo_;
    int previousStartLights_ = -1;
    int observedLap_ = -1, observedPitStops_ = -1, stintStart_ = 0;
    bool pitServiceSeen_ = false;
    std::optional<std::array<int, 5>> stintSession_;
    ULONGLONG greenUntil_ = 0, nextRadarBeep_ = 0;
    bool editMotecBackground_ = false;
    int motecBackgroundOpacity_ = 0;
    std::array<COLORREF, 1> motecBackgroundColor_{background};
    bool edit_;
    bool visible_ = false;
    HWND raceWindow_ = nullptr;
    DWORD racePid_ = 0;
    ULONGLONG nextRaceWindowSearch_ = 0;
    bool editChordDown_ = false;
    Widget notice_{Kind::Notice, "", 0, 0, 520, 54};
    Widget customize_{Kind::Customize, "", 0, 0, 220, 40};
    Widget editor_{Kind::Editor, "", 0, 0, 760, 545};
    bool customizeOpen_ = false;
    int editedWidget_ = 1;
    int selectedColor_ = Gain;
    int editorSlider_ = -1;
    bool confirmWidgetReset_ = false;
    bool editFonts_ = false;
    int selectedFont_ = DeltaFont;
    bool editMotecColors_ = false;
    int selectedMotecColor_ = MotecNormal;
    int selectedTireColor_ = TireCold;
    int shiftTolerance_ = defaultShiftTolerance;
    int revLimiterWarning_ = defaultRevLimiterWarning;
    ShiftAdvisor shiftAdvisor_;
    std::optional<std::pair<std::array<int, 5>, int>> shiftContext_;
    int lastShiftTick_ = -1, lastShiftGear_ = -1, gearSinceTick_ = -1;
    std::array<bool, OptionCount> displayOptions_ = defaultDisplayOptions;
    std::deque<PedalPoint> pedalHistory_;
    FuelTracker fuelTracker_;
    FuelDisplay fuelDisplay_;
    int pedalSeconds_ = defaultPedalSeconds;
    int selectedPedalColor_ = ThrottleColor;
    std::array<COLORREF, PedalColorCount> pedalColors_ = defaultPedalColors;
    std::optional<std::array<int, 5>> pedalSession_;
    std::array<COLORREF, ColorCount> deltaColors_ = defaultColors;
    std::array<COLORREF, MotecColorCount> motecColors_ = defaultMotecColors;
    std::array<COLORREF, TireColorCount> tireColors_ = defaultTireColors;
    std::array<TimingFont, FontRoleCount> timingFonts_{{{0, 27}, {0, 14}, {0, 14}, {0, 14}}};
    ULONGLONG noticeUntil_ = 0;
    ULONGLONG started_ = GetTickCount64();
    std::filesystem::path layout_;
    std::filesystem::path profileDirectory_;
    int activeProfile_ = 1;
    SharedMemory source_;
    Sectors sectors_;
    LapDelta lapDelta_;
    std::optional<Frame> frame_;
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
        if (!profileDirectory_.empty()) {
            if (const auto profiles = CreatePopupMenu()) {
                int next = 0;
                for (int id = 1; id <= profileLimit; ++id) {
                    if (id != 1 && !profileExists(id)) {
                        if (!next) next = id;
                        continue;
                    }
                    const auto label = id == 1 ? std::wstring(L"Profil par défaut") : L"Profil " + std::to_wstring(id);
                    AppendMenuW(profiles, MF_STRING | (id == activeProfile_ ? MF_CHECKED : MF_UNCHECKED),
                                trayProfileBase + id, label.c_str());
                }
                AppendMenuW(profiles, MF_SEPARATOR, 0, nullptr);
                AppendMenuW(profiles, MF_STRING | (next ? MF_ENABLED : MF_GRAYED), trayNewProfile,
                            L"Nouveau profil (copier le profil actif)");
                if (!AppendMenuW(menu, MF_POPUP, reinterpret_cast<UINT_PTR>(profiles), L"&Profils")) {
                    DestroyMenu(profiles);
                }
            }
        }
        AppendMenuW(menu, MF_STRING | (demo_ ? MF_CHECKED : MF_UNCHECKED), trayTest, L"Mode &test");
        AppendMenuW(menu, MF_STRING, trayExit, L"&Quitter Taaque HUD");
        const auto owner = widgets_.front().window;
        SetForegroundWindow(owner);
        const UINT command = TrackPopupMenu(menu, TPM_RETURNCMD | TPM_NONOTIFY | TPM_RIGHTBUTTON,
                                            anchor.x, anchor.y, 0, owner, nullptr);
        DestroyMenu(menu);
        PostMessageW(owner, WM_NULL, 0, 0);
        if (command == trayExit) PostQuitMessage(0);
        if (command == trayNewProfile) {
            for (int id = 2; id <= profileLimit; ++id) {
                if (!profileExists(id)) {
                    selectProfile(id, true);
                    break;
                }
            }
        } else if (command > trayProfileBase && command <= trayProfileBase + profileLimit) {
            selectProfile(static_cast<int>(command - trayProfileBase), false);
        }
        if (command == trayTest) {
            demo_ = !demo_;
            edit_ = demo_;
            closeEditor();
            for (auto& widget : widgets_) applyMode(widget);
            started_ = GetTickCount64();
            pedalHistory_.clear();
            fuelTracker_ = {};
            sectors_ = {};
            lapDelta_ = {};
            stintSession_.reset();
            previousStartLights_ = -1;
            greenUntil_ = nextRadarBeep_ = 0;
            tick();
        }
    }

    std::filesystem::path profilePath(int id) const {
        return profileDirectory_ / (id == 1 ? std::wstring(L"layout.json")
                                             : L"layout-profile-" + std::to_wstring(id) + L".json");
    }

    bool profileExists(int id) const {
        std::error_code error;
        return std::filesystem::is_regular_file(profilePath(id), error);
    }

    void initializeProfiles() {
        wchar_t local[MAX_PATH]{};
        const DWORD length = GetEnvironmentVariableW(L"LOCALAPPDATA", local, MAX_PATH);
        if (!length || length >= MAX_PATH) return;
        profileDirectory_ = std::filesystem::path(local) / L"Taaque HUD";
        std::ifstream selected(profileDirectory_ / L"active-profile.txt");
        int id{};
        if ((selected >> id) && id >= 2 && id <= profileLimit && profileExists(id)) activeProfile_ = id;
        layout_ = profilePath(activeProfile_);
    }

    bool saveActiveProfile(int id) const {
        std::error_code error;
        std::filesystem::create_directories(profileDirectory_, error);
        const auto temp = profileDirectory_ / L"active-profile.tmp";
        std::ofstream output(temp);
        output << id << '\n';
        output.close();
        const auto target = profileDirectory_ / L"active-profile.txt";
        return output && MoveFileExW(temp.c_str(), target.c_str(), MOVEFILE_REPLACE_EXISTING);
    }

    void selectProfile(int id, bool create) {
        if (profileDirectory_.empty() || id < 1 || id > profileLimit || id == activeProfile_ ||
            (create ? profileExists(id) : id != 1 && !profileExists(id))) return;
        closeEditor();
        if (!saveLayout()) return;
        const auto previous = layout_;
        layout_ = profilePath(id);
        if ((create && !saveLayout()) || !saveActiveProfile(id)) {
            layout_ = previous;
            return;
        }
        activeProfile_ = id;
        if (!create) {
            displayOptions_ = defaultDisplayOptions;
            deltaColors_ = defaultColors;
            motecColors_ = defaultMotecColors;
            motecBackgroundColor_[0] = background;
            tireColors_ = defaultTireColors;
            pedalColors_ = defaultPedalColors;
            for (auto& widget : widgets_) {
                widget.scale = widget.verticalScale = 1.0;
                setDefaultPosition(widget);
            }
            readLayout();
            widgets_[1].height = deltaLayout(cards_).height;
            for (auto& widget : widgets_) place(widget, false);
        }
        tick();
    }

    void readLayout() {
        std::ifstream file(layout_);
        const std::string content{std::istreambuf_iterator<char>(file), {}};
        for (std::size_t i = 0; i < displayOptions_.size(); ++i) {
            const std::regex field(std::string("\"") + optionNames[i] + R"("\s*:\s*(true|false))");
            std::smatch match;
            if (std::regex_search(content, match, field)) displayOptions_[i] = match[1] == "true";
        }
        const auto readColors = [&content](const auto& names, auto& colors) {
            for (std::size_t i = 0; i < colors.size(); ++i) {
                const std::regex field(std::string("\"") + names[i] + R"("\s*:\s*(\d{1,8})\b)");
                std::smatch match;
                if (std::regex_search(content, match, field)) {
                    const auto value = std::stoul(match[1]);
                    if (value <= 0xffffff) colors[i] = value;
                }
            }
        };
        readColors(colorNames, deltaColors_);
        readColors(motecColorNames, motecColors_);
        readColors(motecBackgroundNames, motecBackgroundColor_);
        readColors(tireColorNames, tireColors_);
        readColors(pedalColorNames, pedalColors_);
        const auto readInteger = [&content](const char* field, int fallback, int minimum, int maximum) {
            const std::regex pattern(std::string("\"") + field + R"("\s*:\s*(\d{1,4})\b)");
            std::smatch match;
            if (!std::regex_search(content, match, pattern)) return fallback;
            const int value = std::stoi(match[1]);
            return value >= minimum && value <= maximum ? value : fallback;
        };
        for (std::size_t i = 0; i < timingFonts_.size(); ++i) {
            const auto& options = fontOptions[i];
            timingFonts_[i].family = readInteger(options.familyKey, 0, 0, static_cast<int>(fontFamilies.size()) - 1);
            timingFonts_[i].size = readInteger(options.sizeKey, options.initial, options.minimum, options.maximum);
        }
        const int previousLead = readInteger("yellowLead", defaultShiftTolerance, 0, maxShiftOffset);
        shiftTolerance_ = readInteger("shiftToleranceRpm", previousLead, 0, maxShiftOffset);
        revLimiterWarning_ = readInteger("revLimiterWarningRpm", defaultRevLimiterWarning, 0, maxShiftOffset);
        motecBackgroundOpacity_ = readInteger("motecBackgroundOpacity", 0, 0, 100);
        pedalSeconds_ = readInteger("pedalSeconds", defaultPedalSeconds, minPedalSeconds, maxPedalSeconds);
        for (auto& widget : widgets_) {
            const std::regex field(std::string("\"") + widget.name +
                R"("\s*:\s*\[\s*(-?\d+)\s*,\s*(-?\d+)\s*,\s*([0-9.]+)(?:\s*,\s*([0-9.]+))?\s*\])");
            std::smatch match;
            if (!std::regex_search(content, match, field)) continue;
            try {
                const auto x = std::stoi(match[1]);
                const auto y = std::stoi(match[2]);
                const auto scale = std::stod(match[3]);
                const auto verticalScale = match[4].matched ? std::stod(match[4]) : scale;
                if (scale >= 0.65 && scale <= 2.5 && verticalScale >= 0.65 && verticalScale <= 2.5) {
                    widget.x = x;
                    widget.y = y;
                    widget.scale = scale;
                    widget.verticalScale = verticalScale;
                }
            } catch (const std::exception&) {
                // Keep defaults when a saved entry cannot be read.
            }
        }
    }

    bool saveLayout() const {
        if (layout_.empty()) return false;
        std::error_code error;
        std::filesystem::create_directories(layout_.parent_path(), error);
        auto temp = layout_;
        temp.replace_extension(L".cpp.tmp");
        std::ofstream file(temp);
        file.imbue(std::locale::classic());
        file << "{\n";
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
        for (std::size_t i = 0; i < timingFonts_.size(); ++i) {
            file << "  \"" << fontOptions[i].familyKey << "\": " << timingFonts_[i].family << ",\n"
                 << "  \"" << fontOptions[i].sizeKey << "\": " << timingFonts_[i].size << ",\n";
        }
        for (std::size_t i = 0; i < pedalColors_.size(); ++i) {
            file << "  \"" << pedalColorNames[i] << "\": " << pedalColors_[i] << ",\n";
        }
        file << "  \"pedalSeconds\": " << pedalSeconds_ << ",\n"
             << "  \"shiftToleranceRpm\": " << shiftTolerance_ << ",\n"
             << "  \"revLimiterWarningRpm\": " << revLimiterWarning_ << ",\n"
             << "  \"motecBackgroundOpacity\": " << motecBackgroundOpacity_ << ",\n"
             << "  \"motecBackgroundColor\": " << motecBackgroundColor_[0] << "\n";
        file << "}\n";
        file.close();
        return file && MoveFileExW(temp.c_str(), layout_.c_str(), MOVEFILE_REPLACE_EXISTING);
    }

    static void setDefaultPosition(Widget& widget) {
        const int screenHeight = GetSystemMetrics(SM_CYSCREEN);
        const int centered = (GetSystemMetrics(SM_CXSCREEN) - widget.width) / 2;
        switch (widget.kind) {
        case Kind::Best: widget.x = 40; widget.y = 65; break;
        case Kind::Delta: widget.x = centered; widget.y = screenHeight * 2 / 5; break;
        case Kind::Motec: widget.x = centered; widget.y = screenHeight * 7 / 10; break;
        case Kind::Tires: widget.x = 40; widget.y = screenHeight * 3 / 4; break;
        case Kind::PedalGraph: widget.x = centered; widget.y = std::max(0, screenHeight * 7 / 10 - widget.height - 12); break;
        case Kind::Fuel:
            widget.x = std::max(0, GetSystemMetrics(SM_CXSCREEN) - widget.width - 24);
            widget.y = std::max(0, screenHeight - widget.height - 40);
            break;
        case Kind::General:
            widget.x = std::max(0, GetSystemMetrics(SM_CXSCREEN) - widget.width - 24);
            widget.y = std::max(0, screenHeight - widget.height - 164);
            break;
        case Kind::Radar:
            widget.x = std::max(0, GetSystemMetrics(SM_CXSCREEN) - widget.width - 38);
            widget.y = screenHeight / 2 - widget.height / 2;
            break;
        case Kind::StartLights: widget.x = centered; widget.y = screenHeight / 5; break;
        case Kind::RaceInfo:
            widget.x = std::max(0, GetSystemMetrics(SM_CXSCREEN) - widget.width - 24);
            widget.y = 65;
            break;
        default: break;
        }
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
            widget.height = deltaLayout(cards_).height;
            break;
        case Kind::Motec:
            motecColors_ = defaultMotecColors;
            motecBackgroundColor_[0] = background;
            motecBackgroundOpacity_ = 0;
            shiftTolerance_ = defaultShiftTolerance;
            revLimiterWarning_ = defaultRevLimiterWarning;
            break;
        case Kind::Tires:
            tireColors_ = defaultTireColors;
            break;
        case Kind::PedalGraph:
            pedalColors_ = defaultPedalColors;
            pedalSeconds_ = defaultPedalSeconds;
            break;
        case Kind::Radar:
            for (const auto option : radarOptions) displayOptions_[option] = defaultDisplayOptions[option];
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

    static void place(Widget& widget, bool raise = true) {
        const int width = static_cast<int>(std::lround(widget.width * widget.scale));
        const int height = static_cast<int>(std::lround(widget.height * widget.verticalScale));
        const int left = GetSystemMetrics(SM_XVIRTUALSCREEN);
        const int top = GetSystemMetrics(SM_YVIRTUALSCREEN);
        const int right = left + GetSystemMetrics(SM_CXVIRTUALSCREEN);
        const int bottom = top + GetSystemMetrics(SM_CYVIRTUALSCREEN);
        widget.x = std::clamp(widget.x, left, std::max(left, right - width));
        widget.y = std::clamp(widget.y, top, std::max(top, bottom - height));
        SetWindowPos(widget.window, HWND_TOPMOST, widget.x, widget.y, width, height,
                     SWP_NOACTIVATE | (raise ? 0 : SWP_NOZORDER));
        InvalidateRect(widget.window, nullptr, FALSE);
    }

    static void moveWidget(Widget& widget) {
        POINT cursor{};
        if (!GetCursorPos(&cursor)) return;
        widget.x = cursor.x - widget.grab.x;
        widget.y = cursor.y - widget.grab.y;
        place(widget);
    }

    int editorDimensionAt(POINT screenPoint) const {
        ScreenToClient(editor_.window, &screenPoint);
        const double x = screenPoint.x / editor_.scale;
        const double y = screenPoint.y / editor_.scale;
        if (x < 173 || x >= 421 || y < 275 || y >= 350) return -1;
        return y < 312 ? 0 : 1;
    }

    HWND wheelTarget(POINT point) const {
        if (!edit_ || !visible_) return nullptr;
        const auto window = WindowFromPoint(point);
        if (window == editor_.window) return editorDimensionAt(point) >= 0 ? window : nullptr;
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
            SetWindowPos(editor_.window, HWND_TOPMOST, 0, 0, 0, 0,
                         SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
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
        Frame result{};
        result.lap = static_cast<int>(elapsed / 12);
        result.pitStops = result.lap / 4;
        result.valid = true;
        const float scenario = static_cast<float>(std::fmod(elapsed, 12.0));
        result.raceInfo = {scenario >= 4.f, scenario >= 8.f, 135, 200, 60.f};
        result.startLights = scenario < 5.f ? 1 + static_cast<int>(scenario) : (scenario < 7.f ? 6 : -1);
        result.radar.cars[0] = {3.4f, 18.f - scenario * 4.f};
        result.radar.cars[1] = {-5.f, -19.f + scenario};
        result.radar.count = 2;
        result.vehicle = {2, 1, 3, 1, 58.5f, 93.f, BoostState::Ready, BoostState::Idle};
        result.best = 92.614f;
        result.personalBest = 93.214f;
        result.delta = static_cast<float>(std::sin(elapsed * 0.9) * 1.65);
        result.reference = {31.210f, 26.225f, 34.503f};
        result.records = {30.620f, 26.018f, 34.390f};
        const Splits times{30.871f, 25.918f, 34.563f};
        if (result.lap) result.previous = times;
        result.previousLap = 93.214f;
        result.maxEngineRpm = 9200.f;
        result.speedKmh = 84.f + static_cast<float>(std::fmod(elapsed * 12, 160.0));
        result.shiftRpm = 8300.f;
        const int demoGear = 2 + (static_cast<int>(elapsed / 2.5) % 5);
        result.gear = demoGear;
        result.engineRpm = 3400.f + static_cast<float>(std::fmod(elapsed, 2.5) / 2.5) * 5500.f;
        const float phase = static_cast<float>(std::fmod(elapsed, 4.0));
        result.pedals = {std::clamp((phase - 1.3f) * 0.7f, 0.f, 1.f),
                         std::clamp(0.8f - std::abs(phase - 0.65f), 0.f, 1.f),
                         phase > 2.4f && phase < 2.85f, phase > 0.45f && phase < 0.8f};
        result.fuel = {{std::max(0.f, 18.4f - static_cast<float>(elapsed / 12) * 2.8f), 2.8f},
                       {std::max(0.f, 61.f - static_cast<float>(elapsed / 12) * 9.f), 9.f},
                       static_cast<float>(std::fmod(elapsed, 12.0) / 12.0), {}, 12, 1, true, true};
        result.tires = sampleTires;
        const float heat = static_cast<float>(std::sin(elapsed * 0.7)) * 2.3f;
        for (auto& tire : result.tires) {
            for (auto& band : tire.tread) *band += heat;
            *tire.pressure += heat * 0.14f;
            *tire.dust *= 1.f - static_cast<float>(std::fmod(elapsed, 10.0) / 10.0);
            *tire.brakeTemp += heat * 28.f;
        }
        if (std::fmod(elapsed, 12.0) >= 4) result.current[0] = times[0];
        if (std::fmod(elapsed, 12.0) >= 8) result.current[1] = times[1];
        status_ = L"Mode démonstration";
        return result;
    }

    static bool isRaceRoomProcess(DWORD pid) {
        const auto process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
        if (!process) return false;
        wchar_t path[1024]{};
        DWORD length = static_cast<DWORD>(std::size(path));
        const bool gotPath = QueryFullProcessImageNameW(process, 0, path, &length) != FALSE;
        CloseHandle(process);
        if (!gotPath) return false;
        const auto separator = wcsrchr(path, L'\\');
        const auto name = separator ? separator + 1 : path;
        return _wcsicmp(name, L"RRRE64.exe") == 0 || _wcsicmp(name, L"RRRE.exe") == 0;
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

    static bool desktopIsActive() {
        const auto foreground = GetForegroundWindow();
        if (!foreground || foreground == GetDesktopWindow() || foreground == GetShellWindow()) return true;
        const auto root = GetAncestor(foreground, GA_ROOT);
        wchar_t className[64]{};
        GetClassNameW(root ? root : foreground, className, static_cast<int>(std::size(className)));
        return wcscmp(className, L"Progman") == 0 || wcscmp(className, L"WorkerW") == 0 ||
               wcscmp(className, L"Shell_TrayWnd") == 0 || wcscmp(className, L"Shell_SecondaryTrayWnd") == 0;
    }

    bool raceRoomInFront() {
        if (desktopIsActive()) return false;
        RECT raceBounds{};
        DWORD pid = 0;
        if (!raceWindow_ || !GetWindowThreadProcessId(raceWindow_, &pid) || pid != racePid_ ||
            !displayedBounds(raceWindow_, raceBounds)) {
            raceWindow_ = nullptr;
            const auto now = GetTickCount64();
            if (now < nextRaceWindowSearch_) return false;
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
            if (!raceWindow_ || !displayedBounds(raceWindow_, raceBounds)) return false;
        }

        const DWORD hudPid = GetCurrentProcessId();
        HWND window = GetWindow(raceWindow_, GW_HWNDPREV);
        for (int visited = 0; window && visited < 4096; ++visited, window = GetWindow(window, GW_HWNDPREV)) {
            DWORD owner = 0;
            GetWindowThreadProcessId(window, &owner);
            if (!owner || owner == hudPid || owner == racePid_ || window == GetShellWindow()) continue;
            const auto style = GetWindowLongPtrW(window, GWL_EXSTYLE);
            // Floating utility and overlay windows don't cover the game as an application does.
            if (style & (WS_EX_TRANSPARENT | WS_EX_TOOLWINDOW)) continue;
            RECT bounds{}, intersection{};
            if (!displayedBounds(window, bounds) || !IntersectRect(&intersection, &raceBounds, &bounds) ||
                !MonitorFromRect(&intersection, MONITOR_DEFAULTTONULL)) continue;
            wchar_t className[64]{};
            GetClassNameW(window, className, static_cast<int>(std::size(className)));
            if (wcscmp(className, L"Shell_TrayWnd") == 0 || wcscmp(className, L"Shell_SecondaryTrayWnd") == 0 ||
                wcscmp(className, L"WorkerW") == 0) continue;
            return false;
        }
        return !window;
    }

    void updateStint(const Frame& frame) {
        if (frame.lap < 0) return;
        if (stintSession_ != frame.session || observedLap_ > frame.lap) {
            stintSession_ = frame.session;
            stintStart_ = frame.pitStops == 0 ? 0 : frame.lap;
            observedPitStops_ = frame.pitStops;
            pitServiceSeen_ = false;
        }
        if (frame.pitState == 3 || (observedPitStops_ >= 0 && frame.pitStops > observedPitStops_)) {
            pitServiceSeen_ = true;
        }
        if (pitServiceSeen_ && frame.inPitLane != 1 && frame.pitState != 3) {
            stintStart_ = frame.lap;
            pitServiceSeen_ = false;
        }
        observedLap_ = frame.lap;
        if (frame.pitStops >= 0) observedPitStops_ = frame.pitStops;
    }

    static bool radarClose(const RadarCar& car) {
        return std::abs(car.lateral) <= 4.5f && std::abs(car.ahead) <= 9.f;
    }

    bool radarInRange(const RadarCar& car) const {
        if (displayOptions_[RadarRound]) return std::hypot(car.lateral, car.ahead) <= 30.f;
        return std::abs(car.lateral) <= 12.f && std::abs(car.ahead) <= 30.f;
    }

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
        const auto context = std::make_pair(frame.session, frame.modelId);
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
            const float left = std::abs(frame.rearWheelAngularSpeed[0]);
            const float right = std::abs(frame.rearWheelAngularSpeed[1]);
            const float mean = (left + right) * 0.5f;
            const auto& pedals = frame.pedals;
            const float throttle = pedals.throttle.value_or(0.f);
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

    void tick() {
        frame_ = demo_ ? std::optional<Frame>(preview()) : source_.read(status_);
        const bool onTrack = frame_.has_value();
        if (onTrack && !demo_) updateShiftAdvice(*frame_);
        else if (shiftContext_) resetShiftAdvice();
        if (onTrack) {
            frame_->delta = lapDelta_.update(*frame_, displayOptions_[KeepInvalidDelta]);
            updateStint(*frame_);
            fuelDisplay_ = fuelTracker_.update(*frame_);
            const auto now = GetTickCount64();
            if (pedalSession_ != frame_->session || (!pedalHistory_.empty() &&
                now - pedalHistory_.back().time > 250)) pedalHistory_.clear();
            pedalSession_ = frame_->session;
            pedalHistory_.push_back({now, frame_->pedals});
            while (now - pedalHistory_.front().time > maxPedalSeconds * 1000ULL) pedalHistory_.pop_front();
            cards_ = sectors_.update(frame_);
            auto& delta = widgets_[1];
            const int height = deltaLayout(cards_).height;
            if (delta.height != height) {
                delta.height = height;
                place(delta, false);
            }
        } else {
            lapDelta_ = {};
            pedalHistory_.clear();
            pedalSession_.reset();
        }
        const auto now = GetTickCount64();
        const int lights = onTrack ? frame_->startLights : -1;
        if (lights == 6 && previousStartLights_ >= 0 && previousStartLights_ < 6) greenUntil_ = now + 2000;
        if (!onTrack || (lights >= 1 && lights <= 5)) greenUntil_ = 0;
        previousStartLights_ = lights;
        visible_ = onTrack && (demo_ || raceRoomInFront());
        const bool radarAlert = visible_ && displayOptions_[ShowRadar] && displayOptions_[RadarSound] &&
            std::any_of(frame_->radar.cars.begin(), frame_->radar.cars.begin() + frame_->radar.count, radarClose);
        if (radarAlert && now >= nextRadarBeep_) {
            MessageBeep(MB_OK);
            nextRadarBeep_ = now + 750;
        } else if (!radarAlert) {
            nextRadarBeep_ = 0;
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
        const auto down = [](int key) { return (GetAsyncKeyState(key) & 0x8000) != 0; };
        const bool editChord = down(VK_CONTROL) && down(VK_SHIFT) && down(VK_MENU) && down('L');
        if (editChord && !editChordDown_) {
            edit_ = !edit_;
            for (auto& widget : widgets_) applyMode(widget);
            if (visible_) showNotice();
        }
        editChordDown_ = editChord;
        updateVisibility();
        if (noticeUntil_ && (!visible_ || GetTickCount64() >= noticeUntil_)) {
            noticeUntil_ = 0;
            ShowWindow(notice_.window, SW_HIDE);
        }
    }

    void updateVisibility() {
        for (std::size_t i = 0; i < widgets_.size(); ++i) {
            auto& widget = widgets_[i];
            bool show = visible_ && displayOptions_[widgetOptions[i]];
            if (show && widget.kind == Kind::Fuel) show = frame_->fuel.usageEnabled;
            if (show && widget.kind == Kind::StartLights) show = displayedStartLights() > 0;
            if (show && widget.kind == Kind::RaceInfo && !edit_) {
                const auto& info = frame_->raceInfo;
                show = info.currentLapInvalid || info.nextLapInvalid || info.incidentPoints >= 0 ||
                       frame_->vehicle.traction >= 0 || info.tractionPercent.has_value();
            }
            if (show && widget.kind == Kind::Radar && displayOptions_[RadarHideEmpty]) {
                const auto& radar = frame_->radar;
                show = std::any_of(radar.cars.begin(), radar.cars.begin() + radar.count,
                                   [this](const RadarCar& car) { return radarInRange(car); });
            }
            if (show != (IsWindowVisible(widget.window) != FALSE)) {
                if (!show && GetCapture() == widget.window) ReleaseCapture();
                ShowWindow(widget.window, show ? SW_SHOWNOACTIVATE : SW_HIDE);
            }
        }
        const bool showButton = visible_ && edit_;
        if (showButton == (IsWindowVisible(customize_.window) != FALSE)) return;
        updateWheelHook(showButton);
        if (showButton) showCustomizeButton();
        else {
            closeEditor();
            ShowWindow(customize_.window, SW_HIDE);
        }
    }

    void showCustomizeButton() {
        const auto monitor = MonitorFromWindow(widgets_[1].window, MONITOR_DEFAULTTOPRIMARY);
        MONITORINFO info{};
        info.cbSize = sizeof(info);
        if (!GetMonitorInfoW(monitor, &info)) return;
        const auto dpi = GetDpiForWindow(widgets_[1].window);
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

    void closeEditor() {
        confirmWidgetReset_ = false;
        if (editorSlider_ >= 0) {
            editorSlider_ = -1;
            if (GetCapture() == editor_.window) ReleaseCapture();
            saveLayout();
        }
        customizeOpen_ = false;
        ShowWindow(editor_.window, SW_HIDE);
        InvalidateRect(customize_.window, nullptr, FALSE);
    }

    void showEditor() {
        const auto monitor = MonitorFromWindow(customize_.window, MONITOR_DEFAULTTOPRIMARY);
        MONITORINFO info{};
        info.cbSize = sizeof(info);
        if (!GetMonitorInfoW(monitor, &info)) return;
        const RECT area = info.rcMonitor;
        editor_.scale = std::min({customize_.scale, double(area.right - area.left) / editor_.width,
                                 double(area.bottom - area.top) / editor_.height});
        const int width = static_cast<int>(std::lround(editor_.width * editor_.scale));
        const int height = static_cast<int>(std::lround(editor_.height * editor_.scale));
        SetWindowPos(editor_.window, HWND_TOPMOST,
            area.left + (area.right - area.left - width) / 2,
            area.top + (area.bottom - area.top - height) / 2, width, height,
            SWP_NOACTIVATE | SWP_SHOWWINDOW);
        customizeOpen_ = true;
        InvalidateRect(editor_.window, nullptr, FALSE);
        InvalidateRect(customize_.window, nullptr, FALSE);
    }

    void refreshEditor() {
        InvalidateRect(editor_.window, nullptr, FALSE);
        InvalidateRect(widgets_[editedWidget_].window, nullptr, FALSE);
    }

    COLORREF& editedColor() {
        if (editedWidget_ == 4) return pedalColors_[selectedPedalColor_];
        if (editedWidget_ == 3) return tireColors_[selectedTireColor_];
        if (editedWidget_ == 2) return editMotecBackground_ ? motecBackgroundColor_[0] : motecColors_[selectedMotecColor_];
        return deltaColors_[selectedColor_];
    }

    void editSlider(int x) {
        if (editorSlider_ == motecOpacitySlider) {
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
        } else if (editorSlider_ == shiftToleranceSlider || editorSlider_ == revLimiterWarningSlider) {
            const double ratio = std::clamp((x - 476) / 236.0, 0.0, 1.0);
            const int offset = static_cast<int>(std::lround(ratio * (maxShiftOffset / 25))) * 25;
            if (editorSlider_ == shiftToleranceSlider) shiftTolerance_ = offset;
            else revLimiterWarning_ = offset;
        }
        refreshEditor();
    }

    void editorPress(int x, int y) {
        const bool editDelta = editedWidget_ == 1;
        const bool editRangeColors = editedWidget_ == 3 || (editedWidget_ == 2 && editMotecColors_);
        if (x >= 704 && y < 61) {
            closeEditor();
        } else if (x >= 18 && x < 147 && y >= 484 && y < 521) {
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
            refreshEditor();
        } else if (editedWidget_ == 7 && x >= 178 && x < 443 && y >= 137 && y < 233) {
            const auto option = radarOptions[(y - 137) / 32];
            displayOptions_[option] = !displayOptions_[option];
            saveLayout();
            refreshEditor();
        } else if (x >= 178 && x < 443 && (editDelta
                    ? y >= deltaOptionTop && y < deltaOptionTop + deltaOptionHeight * static_cast<int>(deltaOptions.size())
                    : y >= 105 && y < 137)) {
            const int option = editDelta ? deltaOptions[(y - deltaOptionTop) / deltaOptionHeight]
                                         : widgetOptions[editedWidget_];
            if (option == TimedSectorsOnly && !displayOptions_[ShowSectors]) return;
            displayOptions_[option] = !displayOptions_[option];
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
        } else if (editedWidget_ == 2 && x >= 454 && x < 738 && y >= 67 && y < 103) {
            editMotecBackground_ = x >= 644;
            editMotecColors_ = x >= 550 && !editMotecBackground_;
            refreshEditor();
        } else if (editedWidget_ == 2 && editMotecBackground_ && x >= 465 && x < 727 && y >= 163 && y < 207) {
            editorSlider_ = motecOpacitySlider;
        } else if (editedWidget_ == 2 && editMotecBackground_ && x >= 465 && x < 727 && y >= 225 && y < 333) {
            editorSlider_ = 2 + (y - 225) / 36;
        } else if (editRangeColors && x >= 454 && x < 738 && y >= 105 && y < 207) {
            auto& selected = editedWidget_ == 3 ? selectedTireColor_ : selectedMotecColor_;
            selected = (y - 105) / 34;
            refreshEditor();
        } else if (editRangeColors && x >= 465 && x < 727 && y >= 225 && y < 333) {
            editorSlider_ = 2 + (y - 225) / 36;
        } else if (editedWidget_ == 2 && !editMotecColors_ && !editMotecBackground_ && x >= 465 && x < 727 &&
                   ((y >= 130 && y < 165) || (y >= 192 && y < 227))) {
            editorSlider_ = y < 165 ? shiftToleranceSlider : revLimiterWarningSlider;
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

    void showNotice() {
        const auto active = GetForegroundWindow();
        const auto monitor = MonitorFromWindow(active, MONITOR_DEFAULTTOPRIMARY);
        MONITORINFO info{};
        info.cbSize = sizeof(info);
        if (!GetMonitorInfoW(monitor, &info)) return;
        const auto area = info.rcMonitor;
        const UINT dpi = active ? GetDpiForWindow(active) : 0;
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

    void drawEditor(const Canvas& canvas) const {
        const bool editDelta = editedWidget_ == 1;
        canvas.text(20, 28, L"Personnaliser le HUD", 22, white, true);
        canvas.rect(704, 9, 748, 49, panel);
        canvas.text(726, 28, L"×", 24, white, false, true);
        canvas.rect(12, 67, 153, 529, panel);
        for (int tab = 0; tab < static_cast<int>(editorTabs.size()); ++tab) {
            const int y = 76 + tab * editorTabHeight;
            const bool active = editedWidget_ == editorTabs[tab];
            if (active) canvas.rect(18, y, 147, y + editorTabHeight - 2, RGB(40, 65, 78));
            canvas.text(29, y + 20, editorLabels[tab], 15, active ? accent : white, true);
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
        for (int row = 0; row < (editDelta ? static_cast<int>(deltaOptions.size()) : 1); ++row) {
            const int option = editDelta ? deltaOptions[row] : widgetOptions[editedWidget_];
            const int y = editDelta ? deltaOptionTop + deltaOptionHeight / 2 + row * deltaOptionHeight : 121;
            const bool checked = displayOptions_[option];
            const bool enabled = option != TimedSectorsOnly || displayOptions_[ShowSectors];
            canvas.rect(182, y - 8, 198, y + 8, checked && enabled ? accent : RGB(62, 79, 95));
            if (checked) canvas.text(190, y, L"✓", 13, background, true, true);
            canvas.text(208, y, optionLabels[option],
                        option == TimedSectorsOnly || option == KeepInvalidDelta ? 13 : 14, enabled ? white : muted);
        }
        canvas.text(178, 252, L"Dimensions", 18, white, true);
        canvas.text(405, 252, L"Molette", 12, muted, false, true);
        const auto& widget = widgets_[editedWidget_];
        for (int axis = 0; axis < 2; ++axis) {
            const int y = 287 + axis * 38;
            const double scale = axis == 0 ? widget.scale : widget.verticalScale;
            canvas.text(182, y - 2, axis == 0 ? L"Largeur" : L"Hauteur", 13, white);
            canvas.text(394, y - 2, std::to_wstring(std::lround(100 * scale)) + L" %", 13, muted, false, true);
            drawSlider(canvas, 182, 394, y + 13, (scale - 0.65) / 1.85, accent);
        }
        canvas.rect(175, 369, 742, 531, panel);
        canvas.text(188, 388, L"Aperçu", 13, muted, true);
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
            drawRadar(canvas.translated(387, 372).rescaled(0.79), example);
            return;
        }
        if (widget.kind == Kind::RaceInfo) {
            drawRaceInfo(canvas.translated(283, 391), RaceInformation{true, true, 135, 200, 60.f}, 3, false);
            return;
        }
        if (editedWidget_ == 8) {
            drawStartLights(canvas.translated(309, 433), 3);
            return;
        }
        if (editedWidget_ == 6) {
            drawGeneral(canvas.translated(296, 401),
                        VehicleStatus{2, 1, 1, 1, 58.5f, 93.f, BoostState::Ready, BoostState::Idle}, {}, 18, 6);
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
            drawPedals(canvas.translated(265, 402));
            return;
        }
        if (editedWidget_ == 3) {
            canvas.text(454, 85, L"Couleurs de température", 18, white, true);
            drawRangeColors(canvas, tireColorLabels, tireColors_, selectedTireColor_);
            canvas.text(454, 344, L"E extérieur   ·   M milieu   ·   I intérieur", 12, muted);
            drawTires(canvas.translated(315, 379), sampleTires);
            return;
        }
        if (editedWidget_ == 2) {
            drawMotecEditor(canvas);
            return;
        }
        if (!editDelta) {
            canvas.text(320, 416, L"MEILLEUR TOUR · SESSION", 11, white, true);
            canvas.text(320, 447, L"1:32.614", 30, white, true);
            return;
        }
        drawEditorTabs(canvas, L"Couleurs", L"Polices", editFonts_);
        if (editFonts_) drawTimingFonts(canvas);
        else drawDeltaColors(canvas);
        Frame example{};
        example.delta = !editFonts_ && selectedColor_ == Loss ? 0.425f : -0.425f;
        example.personalBest = example.previousLap = 92.614f;
        const std::array<Sector, 3> sample{{{30.871f, Pace::Gain}, {25.918f, Pace::Record}, {35.825f}}};
        drawDelta(canvas.translated(314, 392), &example, sample);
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
            canvas.text(476, 242, L"Le rouge du rupteur est prioritaire.", 13, muted);
        }
        Frame example{};
        example.gear = 4;
        example.engineRpm = previewRpm;
        example.speedKmh = 186.f;
        example.maxEngineRpm = std::max(9000.f, previewRpm + revLimiterWarning_ + 100.f);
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

    DeltaLayout deltaLayout(const std::array<Sector, 3>& cards) const {
        const int deltaSize = timingFonts_[DeltaFont].size;
        DeltaLayout layout{2 + deltaSize / 2, deltaSize + 6, deltaSize + 19};
        int rowTop = layout.barBottom;
        const auto addRow = [&](FontRole role) {
            const int size = timingFonts_[role].size;
            const int center = rowTop + (size + 5) / 2;
            rowTop += size + 5;
            return center;
        };
        if (displayOptions_[ShowSectors] && (!displayOptions_[TimedSectorsOnly] ||
            std::any_of(cards.begin(), cards.end(), [](const Sector& sector) { return sector.time.has_value(); }))) {
            layout.sectorY = addRow(SectorFont);
        }
        if (displayOptions_[ShowEstimate]) layout.estimateY = addRow(EstimateFont);
        if (displayOptions_[ShowLast]) layout.lastY = addRow(LastLapFont);
        layout.height = rowTop + 2;
        return layout;
    }

    void drawDelta(const Canvas& canvas, const Frame* frame, const std::array<Sector, 3>& cards) const {
        const int w = widgets_[1].width;
        const auto layout = deltaLayout(cards);
        const auto delta = frame ? frame->delta : Seconds{};
        const auto color = !delta || *delta == 0 ? deltaColors_[Text] : (*delta < 0 ? deltaColors_[Gain] : deltaColors_[Loss]);
        const auto& deltaFont = timingFonts_[DeltaFont];
        canvas.text(w / 2, layout.deltaY, timeText(delta, true), deltaFont.size, color, true, true, true,
                    fontFamilies[deltaFont.family], w - 6);
        const double center = w / 2.0;
        canvas.rect(0, layout.barBottom - 2, w, layout.barBottom, deltaColors_[Track]);
        if (delta && *delta != 0) {
            const double fraction = std::clamp(*delta / 2.0, -1.0, 1.0);
            const double edge = center - fraction * center;
            canvas.rect(std::min(center, edge), layout.barTop, std::max(center, edge), layout.barBottom, color);
        }
        canvas.rect(center, layout.barTop, center + 1, layout.barBottom, deltaColors_[Text]);
        constexpr std::array sectorNames{L"S1: ", L"S2: ", L"S3: "};
        const auto& sectorFont = timingFonts_[SectorFont];
        const int cellWidth = w / static_cast<int>(sectorNames.size());
        for (std::size_t i = 0; layout.sectorY >= 0 && i < cards.size(); ++i) {
            const auto [time, pace] = cards[i];
            if (!time && displayOptions_[TimedSectorsOnly]) continue;
            const int x = static_cast<int>(i) * cellWidth + cellWidth / 2;
            const auto sectorColor = pace == Pace::Record ? deltaColors_[Record] : (pace == Pace::Gain ? deltaColors_[SectorGain] : deltaColors_[Text]);
            canvas.text(x, layout.sectorY, sectorNames[i] + timeText(time), sectorFont.size,
                        sectorColor, true, true, true, fontFamilies[sectorFont.family], cellWidth - 4);
        }
        Seconds estimate;
        const auto last = frame ? frame->previousLap : Seconds{};
        const auto personal = frame ? frame->personalBest : Seconds{};
        if (delta && personal) estimate = positive(*personal + *delta);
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
        const bool nearLimiter = rpm && maximum && *rpm >= std::max(0.f, *maximum - revLimiterWarning_);
        const bool showRed = nearLimiter || aboveTarget;
        const auto lit = nearLimiter ? red
            : motecColors_[aboveTarget ? MotecExceeded : (nearTarget ? MotecApproach : MotecNormal)];
        constexpr int segments = 34;
        constexpr int center = 108, baseline = 101;
        for (int i = 0; i < segments; ++i) {
            const double start = (i + 0.12) / segments;
            const double end = (i + 0.88) / segments;
            canvas.arcSegment(center, baseline, 75, 91, start, end, RGB(51, 66, 82));
            if (progress > start) canvas.arcSegment(center, baseline, 75, 91, start, std::min(end, progress), lit);
        }
        std::wstring gearLabel = L"—";
        if (gear) gearLabel = *gear == -1 ? L"R" : (*gear == 0 ? L"N" : std::to_wstring(*gear));
        canvas.text(center, 74, gearLabel, 61, showRed ? lit : white, true, true, true);
        const auto rpmLabel = rpm ? std::to_wstring(std::lround(*rpm)) + L"  tr/min" : L"—  tr/min";
        canvas.text(center, 115, rpmLabel, 15, showRed || nearTarget ? lit : white, true, true, true);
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
                                     std::optional<float> hot, const std::array<COLORREF, 3>& colors) {
        if (!temperature || !cold || !hot) return muted;
        if (*temperature < *cold) return colors[TireCold];
        if (*temperature > *hot) return colors[TireHot];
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
        for (std::size_t index = 0; index < tires.size(); ++index) {
            const bool right = index % 2 != 0;
            const bool front = index < 2;
            const auto tireCanvas = canvas.translated(right ? 171 : 53, front ? 17 : 78);
            const auto& tire = tires[index];
            const auto& labels = right ? rightBands : leftBands;
            const auto rim = mixColor(rubber, dustRed, tire.dust.value_or(0.f));
            tireCanvas.roundedRect(0, 0, 100, 51, 9, rim);
            tireCanvas.roundedRect(3, 3, 97, 48, 6, rubber);
            for (std::size_t band = 0; band < tire.tread.size(); ++band) {
                const int x = 5 + static_cast<int>(band) * 30;
                const auto temperature = tire.tread[band];
                const auto color = temperatureColor(temperature, tire.cold, tire.hot, tireColors_);
                tireCanvas.rect(x, 6, x + 29, 45, mixColor(rubber, color, 0.38f));
                tireCanvas.text(x + 14, front ? -9 : 62, std::wstring(labels[band]) + temperatureText(temperature),
                                10, color, true, true, true);
            }
            wchar_t pressure[32] = L"— kPa";
            if (tire.pressure) swprintf_s(pressure, L"%.1f kPa", *tire.pressure);
            tireCanvas.text(50, 19, pressure, 17, white, true, true, true);
            const auto wearText = tire.wear ? std::to_wstring(std::lround(*tire.wear * 100.f)) + L" %" : L"—";
            tireCanvas.text(50, 37, L"Usure " + wearText, 10, white, true, true, true);

            const auto brakeColor = temperatureColor(tire.brakeTemp, tire.brakeCold, tire.brakeHot, defaultTireColors);
            const int brakeX = right ? 126 : -26;
            const int railX = right ? 105 : -9;
            tireCanvas.roundedRect(railX, 11, railX + 4, 40, 3, brakeColor);
            tireCanvas.text(brakeX, 17, L"FREIN", 9, muted, true, true, true);
            tireCanvas.text(brakeX, 33, temperatureText(tire.brakeTemp), 13, brakeColor, true, true, true);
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

    static void drawRaceInfo(const Canvas& canvas, const RaceInformation& info, int traction, bool active) {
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
        if (traction >= 0 || info.tractionPercent) {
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

    static void drawGeneral(const Canvas& canvas, const VehicleStatus& data, const Pedals& aids, int laps, int stint) {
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
        const bool lightsOn = data.headlights == 1 || data.headlights == 2;
        const wchar_t* lights = data.headlights < 0 ? L"Feux  —" : (lightsOn ? L"Feux  allumés" : L"Feux  éteints");
        canvas.text(244, 51, lights, 14, lightsOn ? blue : muted, true, true);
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

    void drawPedals(const Canvas& canvas) const {
        canvas.roundedRect(0, 0, 380, 122, 10, background);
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
        const bool smooth = widget.kind == Kind::Motec || widget.kind == Kind::Delta;
        const int factor = smooth ? 3 : 1;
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
            canvas.text(14, h / 2, L"Personnaliser le HUD", 14, white, true);
            canvas.text(w - 18, h / 2, customizeOpen_ ? L"−" : L"+", 19, accent, true, true);
        } else if (widget.kind == Kind::Editor) {
            drawEditor(canvas);
        } else if (widget.kind == Kind::Notice) {
            canvas.text(w / 2, h / 2,
                        edit_ ? L"Widgets déverrouillés · Glisser avec le clic gauche"
                              : L"Widgets verrouillés · Ctrl + Maj + Alt + L",
                        17, white, true, true);
        } else if (widget.kind == Kind::Best) {
            canvas.text(14, 20, L"MEILLEUR TOUR · SESSION", 11, white, true, false, true);
            canvas.text(14, 49, timeText(frame_ ? frame_->best : Seconds{}), 30, white, true, false, true);
            canvas.text(14, 75, edit_ ? L"Glisser · Taille à la molette" : status_, 11, white, false, false, true);
        } else if (widget.kind == Kind::Motec) {
            drawMotec(canvas, frame_ ? &*frame_ : nullptr);
        } else if (widget.kind == Kind::Tires) {
            drawTires(canvas, frame_ ? frame_->tires : std::array<Tire, 4>{});
        } else if (widget.kind == Kind::PedalGraph) {
            drawPedals(canvas);
        } else if (widget.kind == Kind::Fuel) {
            drawFuel(canvas, fuelDisplay_);
        } else if (widget.kind == Kind::General) {
            const int laps = frame_ ? frame_->lap : -1;
            drawGeneral(canvas, frame_ ? frame_->vehicle : VehicleStatus{}, frame_ ? frame_->pedals : Pedals{},
                        laps, laps < 0 ? -1 : std::max(0, laps - stintStart_));
        } else if (widget.kind == Kind::RaceInfo) {
            drawRaceInfo(canvas, frame_ ? frame_->raceInfo : RaceInformation{},
                         frame_ ? frame_->vehicle.traction : -1, frame_ && frame_->pedals.tractionActive);
        } else if (widget.kind == Kind::Radar) {
            drawRadar(canvas, frame_ ? frame_->radar : RadarTelemetry{});
        } else if (widget.kind == Kind::StartLights) {
            drawStartLights(canvas, displayedStartLights());
        } else {
            drawDelta(canvas, frame_ ? &*frame_ : nullptr, cards_);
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
                for (LONG y = 0; y < size.cy; ++y) {
                    const auto rowA = (4 * y + 1) * original.cy / (4 * size.cy) * original.cx;
                    const auto rowB = (4 * y + 3) * original.cy / (4 * size.cy) * original.cx;
                    for (LONG x = 0; x < size.cx; ++x) {
                        const auto a = (4 * x + 1) * original.cx / (4 * size.cx);
                        const auto b = (4 * x + 3) * original.cx / (4 * size.cx);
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
        case trayMessage: {
            const UINT event = LOWORD(lParam);
            if (event == WM_CONTEXTMENU || event == NIN_KEYSELECT || event == WM_RBUTTONUP) {
                POINT anchor{GET_X_LPARAM(wParam), GET_Y_LPARAM(wParam)};
                if (event == WM_RBUTTONUP || (anchor.x == -1 && anchor.y == -1)) GetCursorPos(&anchor);
                showTrayMenu(anchor);
            }
            return 0;
        }
        case WM_PAINT:
            paint(widget);
            return 0;
        case WM_TIMER:
            tick();
            return 0;
        case WM_HOTKEY:
            if (wParam == exitKey) PostQuitMessage(0);
            return 0;
        case WM_NCHITTEST:
            if (!edit_ || widget.kind == Kind::Notice) return HTTRANSPARENT;
            break;
        case WM_MOUSEACTIVATE:
            return MA_NOACTIVATE;
        case WM_POINTERACTIVATE:
            return PA_NOACTIVATE;
        case WM_SETCURSOR:
            if (widget.kind == Kind::Customize || widget.kind == Kind::Editor) {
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
                editorPress(static_cast<int>(GET_X_LPARAM(lParam) / widget.scale),
                            static_cast<int>(GET_Y_LPARAM(lParam) / widget.scale));
                return 0;
            }
            if (edit_) {
                widget.grab = {GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
                widget.dragging = true;
                SetCapture(widget.window);
            }
            return 0;
        case WM_MOUSEMOVE:
            if (widget.kind == Kind::Editor && editorSlider_ >= 0 && (wParam & MK_LBUTTON)) {
                editSlider(static_cast<int>(GET_X_LPARAM(lParam) / widget.scale));
            }
            if (widget.dragging) moveWidget(widget);
            return 0;
        case WM_LBUTTONUP:
            if (widget.kind == Kind::Customize && edit_ && visible_) {
                if (customizeOpen_) closeEditor();
                else showEditor();
                return 0;
            }
            if (widget.kind == Kind::Editor) {
                if (editorSlider_ >= 0) {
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
            if (widget.kind == Kind::Editor && editorSlider_ >= 0) {
                editorSlider_ = -1;
                saveLayout();
            }
            if (widget.dragging) saveLayout();
            widget.dragging = false;
            return 0;
        case WM_DISPLAYCHANGE:
            if (widget.kind == Kind::Customize) {
                if (IsWindowVisible(widget.window)) showCustomizeButton();
            } else if (widget.kind == Kind::Editor) {
                if (customizeOpen_) showEditor();
            } else {
                place(widget);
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
    explicit Hud(bool demo) : demo_(demo), edit_(demo) {}

    int run(HINSTANCE instance) {
        for (auto& widget : widgets_) setDefaultPosition(widget);
        initializeProfiles();
        readLayout();
        appIcon_ = static_cast<HICON>(LoadImageW(instance, MAKEINTRESOURCEW(appIconResource), IMAGE_ICON,
            GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON), LR_SHARED));
        taskbarCreated_ = RegisterWindowMessageW(L"TaskbarCreated");
        WNDCLASSW cls{};
        cls.hInstance = instance;
        cls.lpfnWndProc = dispatch;
        cls.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        cls.hIcon = appIcon_;
        cls.lpszClassName = L"TaaqueHudWidget";
        if (!RegisterClassW(&cls)) return 1;
        std::array<Binding, widgetOptions.size() + 3> bindings{{
            {*this, widgets_[0]}, {*this, widgets_[1]}, {*this, widgets_[2]}, {*this, notice_}, {*this, customize_},
            {*this, editor_}, {*this, widgets_[3]}, {*this, widgets_[4]}, {*this, widgets_[5]}, {*this, widgets_[6]},
            {*this, widgets_[7]}, {*this, widgets_[8]}, {*this, widgets_[9]},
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
        if (!SetTimer(control, 1, 33, nullptr)) return 1;
        addTrayIcon();
        MSG event{};
        BOOL result;
        while ((result = GetMessageW(&event, nullptr, 0, 0)) > 0) {
            TranslateMessage(&event);
            DispatchMessageW(&event);
        }
        updateWheelHook(false);
        auto data = trayData();
        Shell_NotifyIconW(NIM_DELETE, &data);
        KillTimer(control, 1);
        UnregisterHotKey(control, exitKey);
        DestroyWindow(notice_.window);
        DestroyWindow(customize_.window);
        DestroyWindow(editor_.window);
        for (auto& widget : widgets_) DestroyWindow(widget.window);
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
