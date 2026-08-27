#include "stdafx.h"
#include "config.h"
#include "presence.h"
#include "resource.h"

#include <SDK/menu_helpers.h>
#include <helpers/atl-misc.h>
#include <helpers/DarkMode.h>

namespace dpresence {

namespace {

struct ComboItem {
    const char* label;
    unsigned value;
};

const ComboItem k_activityTypes[] = {
    { "Listening to", activity_listening },
    { "Playing", activity_playing },
};

const ComboItem k_pauseModes[] = {
    { "Show as paused", pause_show_paused },
    { "Hide the presence", pause_clear },
};

void fill_combo(CWindow combo, const ComboItem* items, size_t count, unsigned selected) {
    for (size_t i = 0; i < count; ++i) {
        ::uSendMessageText(combo, CB_ADDSTRING, 0, items[i].label);
        combo.SendMessage(CB_SETITEMDATA, i, static_cast<LPARAM>(items[i].value));
        if (items[i].value == selected) combo.SendMessage(CB_SETCURSEL, i, 0);
    }
    if (combo.SendMessage(CB_GETCURSEL, 0, 0) == CB_ERR) combo.SendMessage(CB_SETCURSEL, 0, 0);
}

unsigned combo_value(CWindow combo, const ComboItem* items, size_t count) {
    const LRESULT index = combo.SendMessage(CB_GETCURSEL, 0, 0);
    if (index == CB_ERR || static_cast<size_t>(index) >= count) return items[0].value;
    return items[index].value;
}

void select_combo(CWindow combo, const ComboItem* items, size_t count, unsigned value) {
    for (size_t i = 0; i < count; ++i) {
        if (items[i].value == value) {
            combo.SendMessage(CB_SETCURSEL, i, 0);
            return;
        }
    }
}

pfc::string8 get_text(CWindow dialog, int control) {
    pfc::string8 text;
    uGetDlgItemText(dialog, control, text);
    return text;
}

class CPreferences : public CDialogImpl<CPreferences>, public preferences_page_instance {
public:
    CPreferences(preferences_page_callback::ptr callback) : m_callback(callback) {}

    enum { IDD = IDD_PREFERENCES };

    t_uint32 get_state() override;
    void apply() override;
    void reset() override;

    BEGIN_MSG_MAP_EX(CPreferences)
        MSG_WM_INITDIALOG(OnInitDialog)
        COMMAND_HANDLER_EX(IDC_ENABLED, BN_CLICKED, OnChanged)
        COMMAND_HANDLER_EX(IDC_SHOWART, BN_CLICKED, OnChanged)
        COMMAND_HANDLER_EX(IDC_ACTIVITYTYPE, CBN_SELCHANGE, OnChanged)
        COMMAND_HANDLER_EX(IDC_PAUSEMODE, CBN_SELCHANGE, OnChanged)
        COMMAND_HANDLER_EX(IDC_DETAILS, EN_CHANGE, OnChanged)
        COMMAND_HANDLER_EX(IDC_STATE, EN_CHANGE, OnChanged)
        COMMAND_HANDLER_EX(IDC_LARGETEXT, EN_CHANGE, OnChanged)
        COMMAND_HANDLER_EX(IDC_QUALITY, EN_CHANGE, OnChanged)
        COMMAND_HANDLER_EX(IDC_APPID, EN_CHANGE, OnChanged)
        COMMAND_HANDLER_EX(IDC_TFHELP, BN_CLICKED, OnTitleformatHelp)
    END_MSG_MAP()

private:
    BOOL OnInitDialog(CWindow, LPARAM);
    void OnChanged(UINT, int, CWindow);
    void OnTitleformatHelp(UINT, int, CWindow);
    bool HasChanged();

    void LoadValues(bool enabled, bool showArt, unsigned activityType, unsigned pauseMode,
                    const char* details, const char* state, const char* largeText,
                    const char* quality, const char* appId);

    const preferences_page_callback::ptr m_callback;
    fb2k::CDarkModeHooks m_dark;
};

BOOL CPreferences::OnInitDialog(CWindow, LPARAM) {
    m_dark.AddDialogWithControls(*this);

    fill_combo(GetDlgItem(IDC_ACTIVITYTYPE), k_activityTypes, PFC_TABSIZE(k_activityTypes),
               static_cast<unsigned>(cfg_activityType.get()));
    fill_combo(GetDlgItem(IDC_PAUSEMODE), k_pauseModes, PFC_TABSIZE(k_pauseModes),
               static_cast<unsigned>(cfg_pauseMode.get()));

    LoadValues(cfg_enabled.get(), cfg_showArt.get(),
               static_cast<unsigned>(cfg_activityType.get()),
               static_cast<unsigned>(cfg_pauseMode.get()),
               cfg_fmtDetails.get().c_str(), cfg_fmtState.get().c_str(),
               cfg_fmtLargeText.get().c_str(), cfg_fmtQuality.get().c_str(),
               cfg_appId.get().c_str());

    return FALSE;
}

void CPreferences::LoadValues(bool enabled, bool showArt, unsigned activityType,
                              unsigned pauseMode, const char* details, const char* state,
                              const char* largeText, const char* quality, const char* appId) {
    CheckDlgButton(IDC_ENABLED, enabled ? BST_CHECKED : BST_UNCHECKED);
    CheckDlgButton(IDC_SHOWART, showArt ? BST_CHECKED : BST_UNCHECKED);

    select_combo(GetDlgItem(IDC_ACTIVITYTYPE), k_activityTypes, PFC_TABSIZE(k_activityTypes),
                 activityType);
    select_combo(GetDlgItem(IDC_PAUSEMODE), k_pauseModes, PFC_TABSIZE(k_pauseModes), pauseMode);

    uSetDlgItemText(*this, IDC_DETAILS, details);
    uSetDlgItemText(*this, IDC_STATE, state);
    uSetDlgItemText(*this, IDC_LARGETEXT, largeText);
    uSetDlgItemText(*this, IDC_QUALITY, quality);
    uSetDlgItemText(*this, IDC_APPID, appId);
}

void CPreferences::OnChanged(UINT, int, CWindow) {
    m_callback->on_state_changed();
}

void CPreferences::OnTitleformatHelp(UINT, int, CWindow) {
    standard_commands::main_titleformat_help();
}

t_uint32 CPreferences::get_state() {
    t_uint32 state = preferences_state::resettable | preferences_state::dark_mode_supported;
    if (HasChanged()) state |= preferences_state::changed;
    return state;
}

void CPreferences::reset() {
    LoadValues(default_enabled, default_showArt, default_activityType, default_pauseMode,
               default_fmtDetails, default_fmtState, default_fmtLargeText, default_fmtQuality,
               default_appId);
    OnChanged(0, 0, nullptr);
}

void CPreferences::apply() {
    cfg_enabled = IsDlgButtonChecked(IDC_ENABLED) == BST_CHECKED;
    cfg_showArt = IsDlgButtonChecked(IDC_SHOWART) == BST_CHECKED;
    cfg_activityType = combo_value(GetDlgItem(IDC_ACTIVITYTYPE), k_activityTypes,
                                   PFC_TABSIZE(k_activityTypes));
    cfg_pauseMode = combo_value(GetDlgItem(IDC_PAUSEMODE), k_pauseModes,
                                PFC_TABSIZE(k_pauseModes));
    cfg_fmtDetails = get_text(*this, IDC_DETAILS);
    cfg_fmtState = get_text(*this, IDC_STATE);
    cfg_fmtLargeText = get_text(*this, IDC_LARGETEXT);
    cfg_fmtQuality = get_text(*this, IDC_QUALITY);

    // An empty or nonsense application ID would leave the presence unable to
    // connect, so fall back to the default rather than storing it.
    pfc::string8 appId = get_text(*this, IDC_APPID);
    if (appId.length() < 10) appId = default_appId;
    cfg_appId = appId;

    refresh_presence();
    OnChanged(0, 0, nullptr);
}

bool CPreferences::HasChanged() {
    if ((IsDlgButtonChecked(IDC_ENABLED) == BST_CHECKED) != cfg_enabled.get()) return true;
    if ((IsDlgButtonChecked(IDC_SHOWART) == BST_CHECKED) != cfg_showArt.get()) return true;
    if (combo_value(GetDlgItem(IDC_ACTIVITYTYPE), k_activityTypes, PFC_TABSIZE(k_activityTypes)) !=
        static_cast<unsigned>(cfg_activityType.get())) return true;
    if (combo_value(GetDlgItem(IDC_PAUSEMODE), k_pauseModes, PFC_TABSIZE(k_pauseModes)) !=
        static_cast<unsigned>(cfg_pauseMode.get())) return true;
    if (get_text(*this, IDC_DETAILS) != cfg_fmtDetails.get()) return true;
    if (get_text(*this, IDC_STATE) != cfg_fmtState.get()) return true;
    if (get_text(*this, IDC_LARGETEXT) != cfg_fmtLargeText.get()) return true;
    if (get_text(*this, IDC_QUALITY) != cfg_fmtQuality.get()) return true;
    if (get_text(*this, IDC_APPID) != cfg_appId.get()) return true;
    return false;
}

class preferences_page_presence : public preferences_page_impl<CPreferences> {
public:
    const char* get_name() override { return "Discord Presence"; }
    GUID get_guid() override {
        return GUID { 0x7350272e,0xa42d,0x4042,{0xb1,0x69,0xdf,0x25,0x4b,0x60,0x1d,0x84} };
    }
    GUID get_parent_guid() override { return guid_tools; }
};

static preferences_page_factory_t<preferences_page_presence> g_preferences_page_factory;

} // namespace

} // namespace dpresence
