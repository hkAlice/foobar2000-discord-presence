#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include "preferences_layout.h"
#include "resource.h"
#include <array>
#include <cstring>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

namespace {
void check(bool condition, const std::string& message) {
    if (!condition) throw std::runtime_error(message);
}

struct Window {
    HWND handle = nullptr;
    ~Window() { if (handle && IsWindow(handle)) DestroyWindow(handle); }
};

INT_PTR CALLBACK dialog_proc(HWND, UINT, WPARAM, LPARAM) { return FALSE; }

WORD word(const std::vector<BYTE>& data, size_t offset) {
    check(offset + sizeof(WORD) <= data.size(), "Invalid dialog template");
    WORD value;
    std::memcpy(&value, data.data() + offset, sizeof(value));
    return value;
}

void skip_string(const std::vector<BYTE>& data, size_t& offset) {
    const WORD first = word(data, offset);
    offset += sizeof(WORD);
    if (first == 0xffff) offset += sizeof(WORD);
    else if (first != 0) {
        while (word(data, offset) != 0) offset += sizeof(WORD);
        offset += sizeof(WORD);
    }
}

std::vector<BYTE> dialog_template(HMODULE module, int id, int scale) {
    const auto resource = FindResourceW(module, MAKEINTRESOURCEW(id), RT_DIALOG);
    check(resource != nullptr, "Missing dialog " + std::to_string(id));
    const auto loaded = LoadResource(module, resource);
    const auto* data = static_cast<const BYTE*>(LockResource(loaded));
    check(data != nullptr, "Cannot read dialog resource");
    std::vector<BYTE> copy(data, data + SizeofResource(module, resource));
    check(word(copy, 0) == 1 && word(copy, 2) == 0xffff, "Expected DIALOGEX template");
    // Change only the font point size. Windows then lays out real controls using
    // the scaled font's actual metrics, rather than multiplying resource bounds.
    size_t font = 26;
    skip_string(copy, font); // menu
    skip_string(copy, font); // window class
    skip_string(copy, font); // title
    const WORD points = static_cast<WORD>(word(copy, font) * scale / 100);
    std::memcpy(copy.data() + font, &points, sizeof(points));
    return copy;
}

HWND create_dialog(HMODULE module, int id, int scale, HWND parent) {
    auto data = dialog_template(module, id, scale);
    const auto result = CreateDialogIndirectParamW(GetModuleHandleW(nullptr),
        reinterpret_cast<const DLGTEMPLATE*>(data.data()), parent, dialog_proc, 0);
    check(result != nullptr, "Cannot create dialog " + std::to_string(id));
    return result;
}

void check_children(HWND parent) {
    RECT client{};
    GetClientRect(parent, &client);
    for (HWND child = GetWindow(parent, GW_CHILD); child; child = GetWindow(child, GW_HWNDNEXT)) {
        RECT bounds{};
        GetWindowRect(child, &bounds);
        MapWindowPoints(nullptr, parent, reinterpret_cast<POINT*>(&bounds), 2);
        const int id = GetDlgCtrlID(child);
        check(bounds.left >= 0 && bounds.top >= 0 && bounds.right <= client.right && bounds.bottom <= client.bottom,
              "Control clipped: " + std::to_string(id));
    }
}

void fixed_pane(HMODULE module, int scale, int width, int height) {
    // Resource-only dialogs: no component code, foobar services, or live Discord.
    Window host{CreateWindowExW(0, L"STATIC", L"", WS_POPUP, 0, 0, 1, 1,
                               nullptr, nullptr, GetModuleHandleW(nullptr), nullptr)};
    check(host.handle != nullptr, "Cannot create test host");
    Window root{create_dialog(module, IDD_PREFERENCES, scale, host.handle)};
    RECT pane{0, 0, width, height};
    MapDialogRect(root.handle, &pane);
    RECT preferred{};
    GetWindowRect(root.handle, &preferred);
    check(preferred.right - preferred.left <= pane.right && preferred.bottom - preferred.top <= pane.bottom,
          "Preferences exceed the fixed host pane");
    SetWindowPos(host.handle, nullptr, 0, 0, pane.right, pane.bottom, SWP_NOACTIVATE | SWP_NOZORDER);
    SetWindowPos(root.handle, nullptr, 0, 0, pane.right, pane.bottom, SWP_NOACTIVATE | SWP_NOZORDER);

    HWND tabs = GetDlgItem(root.handle, IDC_SETTINGS_TABS);
    check(tabs != nullptr, "Missing tab control");
    const std::array<const wchar_t*, 3> labels{L"Display", L"Folders", L"Advanced"};
    for (size_t i = 0; i < labels.size(); ++i) {
        TCITEMW item{};
        item.mask = TCIF_TEXT;
        item.pszText = const_cast<wchar_t*>(labels[i]);
        SendMessageW(tabs, TCM_INSERTITEMW, i, reinterpret_cast<LPARAM>(&item));
    }
    Window display{create_dialog(module, IDD_SETTINGS_DISPLAY, scale, root.handle)};
    Window folders{create_dialog(module, IDD_SETTINGS_FOLDERS, scale, root.handle)};
    Window advanced{create_dialog(module, IDD_SETTINGS_ADVANCED, scale, root.handle)};
    const HWND pages[] = {display.handle, folders.handle, advanced.handle};
    dpresence::layout_preferences(root.handle, tabs, pages, 3);
    check_children(root.handle);
    for (const HWND page : pages) check_children(page);
    for (const int id : {IDC_PREVIEW, IDC_ENABLED, IDC_SHOWART}) {
        check(GetDlgItem(root.handle, id) != nullptr, "Missing common control");
    }
    for (const int id : {IDC_ACTIVITYTYPE, IDC_PAUSEMODE, IDC_DETAILS, IDC_STATE, IDC_LARGETEXT, IDC_QUALITY, IDC_TFHELP}) {
        check(GetDlgItem(display.handle, id) != nullptr, "Missing display setting");
    }
    for (const int id : {IDC_FOLDERMODE, IDC_INCLUDED, IDC_EXCLUDED, IDC_ADD_INCLUDED, IDC_ADD_EXCLUDED}) {
        check(GetDlgItem(folders.handle, id) != nullptr, "Missing folder setting");
    }
    check(GetDlgItem(advanced.handle, IDC_SKIP) != nullptr && GetDlgItem(advanced.handle, IDC_APPID) != nullptr,
          "Missing advanced setting");
    Window preview{create_dialog(module, IDD_PREVIEW, scale, host.handle)};
    check_children(preview.handle);
    check(GetDlgItem(preview.handle, IDC_COPY_DETAILS) != nullptr, "Missing diagnostic copy button");
}
} // namespace

int wmain(int argc, wchar_t** argv) {
    HMODULE module = nullptr;
    try {
        check(argc == 2, "Pass the built component DLL");
        INITCOMMONCONTROLSEX controls{sizeof(controls), ICC_TAB_CLASSES};
        check(InitCommonControlsEx(&controls) != FALSE, "Cannot initialize tab controls");
        module = LoadLibraryExW(argv[1], nullptr, LOAD_LIBRARY_AS_DATAFILE | LOAD_LIBRARY_AS_IMAGE_RESOURCE);
        check(module != nullptr, "Cannot load component resources");
        for (const int scale : {100, 125, 150, 200}) {
            fixed_pane(module, scale, 270, 246);
            fixed_pane(module, scale, 288, 280);
            std::cout << "PASS fixed preferences panes at " << scale << "% font scaling\n";
        }
        FreeLibrary(module);
    } catch (const std::exception& error) {
        if (module) FreeLibrary(module);
        std::cerr << "FAIL " << error.what() << '\n';
        return 1;
    }
}
