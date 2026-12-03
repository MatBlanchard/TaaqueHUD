#pragma once

#include <windows.h>
#include <commdlg.h>
#include <array>
#include <filesystem>
#include <iterator>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace profileDialogs {
inline constexpr int maxNameLength = 80;

inline std::wstring trimName(std::wstring name) {
    constexpr auto spaces = L" \t\r\n\v\f\u00a0\u1680\u2000\u2001\u2002\u2003\u2004\u2005\u2006\u2007\u2008\u2009\u200a\u2028\u2029\u202f\u205f\u3000";
    const auto first = name.find_first_not_of(spaces);
    if (first == std::wstring::npos) return {};
    name.erase(name.find_last_not_of(spaces) + 1);
    name.erase(0, first);
    return name;
}

namespace detail {
constexpr WORD nameInput = 100;

inline std::vector<WORD> nameTemplate(const wchar_t* title, const wchar_t* confirm) {
    std::vector<WORD> words;
    const auto dword = [&words](DWORD value) {
        words.push_back(LOWORD(value));
        words.push_back(HIWORD(value));
    };
    const auto string = [&words](const wchar_t* value) {
        while (*value) words.push_back(*value++);
        words.push_back(0);
    };
    struct Item {
        DWORD style, exStyle;
        WORD x, y, width, height, id, windowClass;
        const wchar_t* title;
    };
    constexpr DWORD control = WS_CHILD | WS_VISIBLE;
    const Item items[]{
        {control | SS_LEFT, 0, 12, 10, 236, 10, 0xffff, 0x0082, L"Nom du profil"},
        {control | WS_TABSTOP | ES_AUTOHSCROLL, WS_EX_CLIENTEDGE, 12, 22, 236, 15, nameInput, 0x0081, L""},
        {control | WS_TABSTOP | BS_DEFPUSHBUTTON, 0, 126, 50, 58, 16, IDOK, 0x0080, confirm},
        {control | WS_TABSTOP | BS_PUSHBUTTON, 0, 190, 50, 58, 16, IDCANCEL, 0x0080, L"Annuler"},
    };

    dword(WS_POPUP | WS_CAPTION | WS_SYSMENU | DS_MODALFRAME | DS_SETFONT | DS_CENTER);
    dword(WS_EX_TOPMOST);
    words.insert(words.end(), {static_cast<WORD>(std::size(items)), 0, 0, 260, 76, 0, 0});
    string(title);
    words.push_back(9);
    string(L"Segoe UI");
    // Each DLGITEMTEMPLATE starts on a DWORD boundary.
    for (const auto& item : items) {
        if (words.size() % 2) words.push_back(0);
        dword(item.style);
        dword(item.exStyle);
        words.insert(words.end(), {item.x, item.y, item.width, item.height, item.id, 0xffff, item.windowClass});
        string(item.title);
        words.push_back(0);
    }
    return words;
}

inline std::wstring enteredName(HWND dialog) {
    std::array<wchar_t, maxNameLength + 1> name{};
    const auto length = GetDlgItemTextW(dialog, nameInput, name.data(), static_cast<int>(name.size()));
    return trimName(std::wstring(name.data(), length));
}

inline INT_PTR CALLBACK nameProcedure(HWND dialog, UINT message, WPARAM command, LPARAM argument) {
    if (message == WM_INITDIALOG) {
        auto name = reinterpret_cast<std::wstring*>(argument);
        SetWindowLongPtrW(dialog, DWLP_USER, argument);
        const auto input = GetDlgItem(dialog, nameInput);
        SendMessageW(input, EM_LIMITTEXT, maxNameLength, 0);
        SetWindowTextW(input, name->c_str());
        SetFocus(input);
        SendMessageW(input, EM_SETSEL, 0, -1);
        return FALSE;
    }
    if (message == WM_COMMAND) {
        if (LOWORD(command) == nameInput && HIWORD(command) == EN_CHANGE) {
            EnableWindow(GetDlgItem(dialog, IDOK), !enteredName(dialog).empty());
            return TRUE;
        }
        if (LOWORD(command) == IDOK) {
            auto name = enteredName(dialog);
            if (!name.empty()) {
                auto output = reinterpret_cast<std::wstring*>(GetWindowLongPtrW(dialog, DWLP_USER));
                *output = std::move(name);
                EndDialog(dialog, IDOK);
            }
            return TRUE;
        }
        if (LOWORD(command) == IDCANCEL) {
            EndDialog(dialog, IDCANCEL);
            return TRUE;
        }
    }
    return FALSE;
}

inline std::optional<std::wstring> promptName(HWND owner, std::wstring name, const wchar_t* title, const wchar_t* confirm) {
    const auto layout = nameTemplate(title, confirm);
    const auto result = DialogBoxIndirectParamW(GetModuleHandleW(nullptr), reinterpret_cast<const DLGTEMPLATE*>(layout.data()),
                                             owner, nameProcedure, reinterpret_cast<LPARAM>(&name));
    if (result != IDOK) return std::nullopt;
    return name;
}

inline UINT_PTR CALLBACK fileDialogHook(HWND child, UINT message, WPARAM, LPARAM) {
    if (message == WM_INITDIALOG) {
        SetWindowPos(GetParent(child), HWND_TOPMOST, 0, 0, 0, 0,
                     SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    }
    return 0;
}

inline std::optional<std::filesystem::path> chooseFile(HWND owner, bool save, std::wstring filename = {}) {
    std::array<wchar_t, 32768> path{};
    filename.copy(path.data(), path.size() - 1);
    OPENFILENAMEW request{};
    request.lStructSize = sizeof(request);
    request.hwndOwner = owner;
    request.lpstrFilter = L"Profils Taaque HUD (*.json)\0*.json\0Tous les fichiers (*.*)\0*.*\0";
    request.nFilterIndex = 1;
    request.lpstrFile = path.data();
    request.nMaxFile = static_cast<DWORD>(path.size());
    request.lpstrTitle = save ? L"Exporter le profil" : L"Importer un profil";
    request.lpstrDefExt = L"json";
    request.Flags = OFN_EXPLORER | OFN_ENABLEHOOK | OFN_NOCHANGEDIR | OFN_PATHMUSTEXIST | OFN_HIDEREADONLY |
                    (save ? OFN_OVERWRITEPROMPT : OFN_FILEMUSTEXIST);
    request.lpfnHook = fileDialogHook;
    const BOOL selected = save ? GetSaveFileNameW(&request) : GetOpenFileNameW(&request);
    if (!selected) return std::nullopt;
    return std::filesystem::path(path.data());
}
}

inline std::optional<std::wstring> rename(HWND owner, std::wstring currentName) {
    return detail::promptName(owner, std::move(currentName), L"Renommer le profil", L"Renommer");
}

inline std::optional<std::wstring> createProfile(HWND owner, std::wstring suggestedName) {
    return detail::promptName(owner, std::move(suggestedName), L"Nouveau profil", L"Créer");
}

inline std::optional<std::filesystem::path> chooseImport(HWND owner) {
    return detail::chooseFile(owner, false);
}

inline std::optional<std::filesystem::path> chooseExport(HWND owner, std::wstring suggestedName) {
    constexpr auto invalidFilenameCharacters = L"<>:\"/\\|?*";
    for (auto& character : suggestedName) {
        if (character < 32 || std::wstring_view(invalidFilenameCharacters).find(character) != std::wstring_view::npos) {
            character = L'_';
        }
    }
    return detail::chooseFile(owner, true, L"Taaque HUD - " + suggestedName + L".json");
}
}
