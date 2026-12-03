#include "stdafx.h"
#include "config.h"
#include "presence.h"
#include "preview.h"
#include "preferences_layout.h"
#include "resource.h"
#include <SDK/menu_helpers.h>
#include <helpers/atl-misc.h>
#include <helpers/DarkMode.h>
#include <shobjidl.h>

namespace dpresence {
namespace {

struct ComboItem { const char* label; unsigned value; };
const ComboItem k_activityTypes[] = {{"Listening to", activity_listening}, {"Playing", activity_playing}};
const ComboItem k_pauseModes[] = {{"Keep activity", pause_show_paused}, {"Hide", pause_clear}};
const ComboItem k_folderModes[] = {{"All folders", folders_all}, {"Blacklist", folders_blacklist},
                                  {"Whitelist", folders_whitelist}};

void fill_combo(CWindow combo, const ComboItem* items, size_t count) {
    for (size_t i = 0; i < count; ++i) {
        ::uSendMessageText(combo, CB_ADDSTRING, 0, items[i].label);
        combo.SendMessage(CB_SETITEMDATA, i, items[i].value);
    }
}

unsigned combo_value(CWindow combo) {
    const auto index = combo.SendMessage(CB_GETCURSEL);
    if (index == CB_ERR) return 0;
    return static_cast<unsigned>(combo.SendMessage(CB_GETITEMDATA, index));
}

void select_combo(CWindow combo, unsigned value) {
    const auto count = combo.SendMessage(CB_GETCOUNT);
    for (LRESULT i = 0; i < count; ++i) {
        if (static_cast<unsigned>(combo.SendMessage(CB_GETITEMDATA, i)) == value) {
            combo.SendMessage(CB_SETCURSEL, i);
            return;
        }
    }
    combo.SendMessage(CB_SETCURSEL, 0);
}

std::string get_text(CWindow control) {
    pfc::string8 text;
    uGetDlgItemText(control.GetParent(), control.GetDlgCtrlID(), text);
    return text.c_str();
}

std::string choose_folder(HWND parent) {
    const HRESULT initialized = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    std::string result;
    {
        ATL::CComPtr<IFileOpenDialog> picker;
        if (SUCCEEDED(picker.CoCreateInstance(CLSID_FileOpenDialog))) {
            DWORD options = 0;
            picker->GetOptions(&options);
            picker->SetOptions(options | FOS_PICKFOLDERS | FOS_FORCEFILESYSTEM | FOS_NOCHANGEDIR);
            if (SUCCEEDED(picker->Show(parent))) {
                ATL::CComPtr<IShellItem> item;
                PWSTR path = nullptr;
                if (SUCCEEDED(picker->GetResult(&item)) && SUCCEEDED(item->GetDisplayName(SIGDN_FILESYSPATH, &path))) {
                    const int length = WideCharToMultiByte(CP_UTF8, 0, path, -1, nullptr, 0, nullptr, nullptr);
                    if (length > 0) {
                        result.resize(length);
                        WideCharToMultiByte(CP_UTF8, 0, path, -1, result.data(), length, nullptr, nullptr);
                        result.pop_back();
                    }
                    CoTaskMemFree(path);
                }
            }
        }
    }
    if (SUCCEEDED(initialized)) CoUninitialize();
    return result;
}

class CPreferences : public CDialogImpl<CPreferences>, public preferences_page_instance {
public:
    explicit CPreferences(preferences_page_callback::ptr callback) : m_callback(callback) {}
    ~CPreferences() { if (m_preview.IsWindow()) m_preview.DestroyWindow(); }
    enum { IDD = IDD_PREFERENCES };
    t_uint32 get_state() override;
    void apply() override;
    void reset() override;
    BEGIN_MSG_MAP_EX(CPreferences)
        MSG_WM_INITDIALOG(OnInitDialog)
        MSG_WM_SIZE(OnSize)
        NOTIFY_HANDLER_EX(IDC_SETTINGS_TABS, TCN_SELCHANGE, OnTabChanged)
        COMMAND_HANDLER_EX(IDC_ENABLED, BN_CLICKED, OnChanged)
        COMMAND_HANDLER_EX(IDC_SHOWART, BN_CLICKED, OnChanged)
        COMMAND_HANDLER_EX(IDC_ACTIVITYTYPE, CBN_SELCHANGE, OnChanged)
        COMMAND_HANDLER_EX(IDC_PAUSEMODE, CBN_SELCHANGE, OnChanged)
        COMMAND_HANDLER_EX(IDC_FOLDERMODE, CBN_SELCHANGE, OnChanged)
        COMMAND_HANDLER_EX(IDC_DETAILS, EN_CHANGE, OnChanged)
        COMMAND_HANDLER_EX(IDC_STATE, EN_CHANGE, OnChanged)
        COMMAND_HANDLER_EX(IDC_LARGETEXT, EN_CHANGE, OnChanged)
        COMMAND_HANDLER_EX(IDC_QUALITY, EN_CHANGE, OnChanged)
        COMMAND_HANDLER_EX(IDC_APPID, EN_CHANGE, OnChanged)
        COMMAND_HANDLER_EX(IDC_INCLUDED, EN_CHANGE, OnChanged)
        COMMAND_HANDLER_EX(IDC_EXCLUDED, EN_CHANGE, OnChanged)
        COMMAND_HANDLER_EX(IDC_SKIP, EN_CHANGE, OnChanged)
        COMMAND_HANDLER_EX(IDC_ADD_INCLUDED, BN_CLICKED, OnAddFolder)
        COMMAND_HANDLER_EX(IDC_ADD_EXCLUDED, BN_CLICKED, OnAddFolder)
        COMMAND_HANDLER_EX(IDC_PREVIEW, BN_CLICKED, OnPreview)
        COMMAND_HANDLER_EX(IDC_TFHELP, BN_CLICKED, OnTitleformatHelp)
    ALT_MSG_MAP(1)
        MESSAGE_HANDLER(WM_COMMAND, OnPageCommand)
    END_MSG_MAP()

private:
    BOOL OnInitDialog(CWindow, LPARAM);
    void OnSize(UINT, CSize);
    LRESULT OnTabChanged(LPNMHDR);
    LRESULT OnPageCommand(UINT, WPARAM, LPARAM, BOOL&);
    void Layout();
    void ShowTab();
    CWindow Control(int id);
    void SetText(int id, const std::string& text);
    void OnChanged(UINT, int, CWindow);
    void OnTitleformatHelp(UINT, int, CWindow);
    void OnAddFolder(UINT, int, CWindow);
    void OnPreview(UINT, int, CWindow);
    PresenceSettings Values();
    void LoadValues(const PresenceSettings& settings);
    void UpdateControls();
    bool HasChanged();
    bool m_loading = false;
    const preferences_page_callback::ptr m_callback;
    fb2k::CDarkModeHooks m_dark;
    CPresencePreview m_preview;
    CTabCtrl m_tabs;
    CEmbeddedDialog m_display{this, 1, IDD_SETTINGS_DISPLAY};
    CEmbeddedDialog m_folders{this, 1, IDD_SETTINGS_FOLDERS};
    CEmbeddedDialog m_advanced{this, 1, IDD_SETTINGS_ADVANCED};
};

BOOL CPreferences::OnInitDialog(CWindow, LPARAM) {
    m_tabs = GetDlgItem(IDC_SETTINGS_TABS);
    m_tabs.InsertItem(0, L"Display");
    m_tabs.InsertItem(1, L"Folders");
    m_tabs.InsertItem(2, L"Advanced");
    m_display.Create(m_hWnd);
    m_folders.Create(m_hWnd);
    m_advanced.Create(m_hWnd);
    m_dark.AddDialogWithControls(*this);
    m_dark.AddDialogWithControls(m_display);
    m_dark.AddDialogWithControls(m_folders);
    m_dark.AddDialogWithControls(m_advanced);
    fill_combo(Control(IDC_ACTIVITYTYPE), k_activityTypes, PFC_TABSIZE(k_activityTypes));
    fill_combo(Control(IDC_PAUSEMODE), k_pauseModes, PFC_TABSIZE(k_pauseModes));
    fill_combo(Control(IDC_FOLDERMODE), k_folderModes, PFC_TABSIZE(k_folderModes));
    // Folder lists and expressions should not silently truncate pasted rules.
    for (const int id : {IDC_INCLUDED, IDC_EXCLUDED, IDC_SKIP}) Control(id).SendMessage(EM_SETLIMITTEXT, 1024 * 1024);
    LoadValues(read_settings());
    m_tabs.SetCurSel(0);
    Layout();
    ShowTab();
    return FALSE;
}

CWindow CPreferences::Control(int id) {
    if (const HWND control = GetDlgItem(id)) return control;
    for (const HWND page : {m_display.m_hWnd, m_folders.m_hWnd, m_advanced.m_hWnd}) {
        if (page) if (const HWND control = ::GetDlgItem(page, id)) return control;
    }
    return nullptr;
}

void CPreferences::SetText(int id, const std::string& text) {
    const auto control = Control(id);
    uSetDlgItemText(control.GetParent(), id, text.c_str());
}

void CPreferences::Layout() {
    if (!m_tabs.IsWindow()) return;
    const HWND pages[] = {m_display, m_folders, m_advanced};
    layout_preferences(m_hWnd, m_tabs, pages, PFC_TABSIZE(pages));
}

void CPreferences::OnSize(UINT, CSize) { Layout(); }

void CPreferences::ShowTab() {
    const HWND pages[] = {m_display, m_folders, m_advanced};
    for (int i = 0; i < 3; ++i) ::ShowWindow(pages[i], i == m_tabs.GetCurSel() ? SW_SHOW : SW_HIDE);
}

LRESULT CPreferences::OnTabChanged(LPNMHDR) { ShowTab(); return 0; }

LRESULT CPreferences::OnPageCommand(UINT message, WPARAM wparam, LPARAM lparam, BOOL&) {
    return SendMessage(message, wparam, lparam);
}

PresenceSettings CPreferences::Values() {
    auto value = read_settings();
    value.enabled = IsDlgButtonChecked(IDC_ENABLED) == BST_CHECKED;
    value.showArt = IsDlgButtonChecked(IDC_SHOWART) == BST_CHECKED;
    value.activityType = combo_value(Control(IDC_ACTIVITYTYPE));
    value.pauseMode = combo_value(Control(IDC_PAUSEMODE));
    value.folderMode = combo_value(Control(IDC_FOLDERMODE));
    value.fmtDetails = get_text(Control(IDC_DETAILS));
    value.fmtState = get_text(Control(IDC_STATE));
    value.fmtLargeText = get_text(Control(IDC_LARGETEXT));
    value.fmtQuality = get_text(Control(IDC_QUALITY));
    value.appId = get_text(Control(IDC_APPID));
    value.includedFolders = get_text(Control(IDC_INCLUDED));
    value.excludedFolders = get_text(Control(IDC_EXCLUDED));
    value.skipExpression = get_text(Control(IDC_SKIP));
    return value;
}

void CPreferences::LoadValues(const PresenceSettings& value) {
    m_loading = true;
    CheckDlgButton(IDC_ENABLED, value.enabled ? BST_CHECKED : BST_UNCHECKED);
    CheckDlgButton(IDC_SHOWART, value.showArt ? BST_CHECKED : BST_UNCHECKED);
    select_combo(Control(IDC_ACTIVITYTYPE), value.activityType);
    select_combo(Control(IDC_PAUSEMODE), value.pauseMode);
    select_combo(Control(IDC_FOLDERMODE), value.folderMode);
    SetText(IDC_DETAILS, value.fmtDetails);
    SetText(IDC_STATE, value.fmtState);
    SetText(IDC_LARGETEXT, value.fmtLargeText);
    SetText(IDC_QUALITY, value.fmtQuality);
    SetText(IDC_APPID, value.appId);
    SetText(IDC_INCLUDED, value.includedFolders);
    SetText(IDC_EXCLUDED, value.excludedFolders);
    SetText(IDC_SKIP, value.skipExpression);
    m_loading = false;
    UpdateControls();
}

void CPreferences::UpdateControls() {
    const auto mode = combo_value(Control(IDC_FOLDERMODE));
    Control(IDC_INCLUDED).EnableWindow(mode == folders_whitelist);
    Control(IDC_ADD_INCLUDED).EnableWindow(mode == folders_whitelist);
    Control(IDC_EXCLUDED).EnableWindow(mode != folders_all);
    Control(IDC_ADD_EXCLUDED).EnableWindow(mode != folders_all);
    m_preview.set_settings(Values());
}

void CPreferences::OnChanged(UINT, int, CWindow) {
    if (m_loading) return;
    UpdateControls();
    m_callback->on_state_changed();
}

void CPreferences::OnTitleformatHelp(UINT, int, CWindow) { standard_commands::main_titleformat_help(); }

void CPreferences::OnAddFolder(UINT, int control, CWindow) {
    const auto folder = choose_folder(m_hWnd);
    if (folder.empty()) return;
    const int target = control == IDC_ADD_INCLUDED ? IDC_INCLUDED : IDC_EXCLUDED;
    auto folders = get_text(Control(target));
    if (!folders.empty() && folders.back() != '\n') folders += "\r\n";
    folders += folder;
    SetText(target, folders);
}

void CPreferences::OnPreview(UINT, int, CWindow) {
    m_preview.set_settings(Values());
    if (!m_preview.IsWindow()) m_preview.Create(m_hWnd);
    m_preview.ShowWindow(SW_SHOWNORMAL);
    m_preview.BringWindowToTop();
}

t_uint32 CPreferences::get_state() {
    t_uint32 state = preferences_state::resettable | preferences_state::dark_mode_supported;
    if (HasChanged()) state |= preferences_state::changed;
    return state;
}

void CPreferences::reset() {
    PresenceSettings defaults;
    defaults.appId = default_appId;
    defaults.fmtDetails = default_fmtDetails;
    defaults.fmtState = default_fmtState;
    defaults.fmtLargeText = default_fmtLargeText;
    defaults.fmtQuality = default_fmtQuality;
    LoadValues(defaults);
    OnChanged(0, 0, nullptr);
}

void CPreferences::apply() {
    const auto value = Values();
    std::string error;
    if (!validate_settings(value, error)) {
        pfc::stringcvt::string_wide_from_utf8 wide(error.c_str());
        MessageBoxW(wide, L"Discord Presence", MB_OK | MB_ICONWARNING);
        return;
    }
    cfg_enabled = value.enabled;
    cfg_showArt = value.showArt;
    cfg_activityType = value.activityType;
    cfg_pauseMode = value.pauseMode;
    cfg_folderMode = value.folderMode;
    cfg_fmtDetails = value.fmtDetails.c_str();
    cfg_fmtState = value.fmtState.c_str();
    cfg_fmtLargeText = value.fmtLargeText.c_str();
    cfg_fmtQuality = value.fmtQuality.c_str();
    cfg_appId = value.appId.c_str();
    cfg_includedFolders = value.includedFolders.c_str();
    cfg_excludedFolders = value.excludedFolders.c_str();
    cfg_skipExpression = value.skipExpression.c_str();
    refresh_presence();
    OnChanged(0, 0, nullptr);
}

bool CPreferences::HasChanged() {
    return !same_settings(Values(), read_settings());
}

class preferences_page_presence : public preferences_page_impl<CPreferences> {
public:
    const char* get_name() override { return "Discord Presence"; }
    GUID get_guid() override { return {0x7350272e,0xa42d,0x4042,{0xb1,0x69,0xdf,0x25,0x4b,0x60,0x1d,0x84}}; }
    GUID get_parent_guid() override { return guid_tools; }
};
static preferences_page_factory_t<preferences_page_presence> g_preferences_page_factory;

} // namespace
} // namespace dpresence
