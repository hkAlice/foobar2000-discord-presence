#pragma once

#include "presence.h"
#include "resource.h"

namespace dpresence {

class CPresencePreview : public CDialogImpl<CPresencePreview> {
public:
    enum { IDD = IDD_PREVIEW };
    void set_settings(const PresenceSettings& settings);
    BEGIN_MSG_MAP_EX(CPresencePreview)
        MSG_WM_INITDIALOG(OnInitDialog)
        MSG_WM_PAINT(OnPaint)
        MSG_WM_TIMER(OnTimer)
        MSG_WM_CLOSE(OnClose)
        MSG_WM_DESTROY(OnDestroy)
        COMMAND_ID_HANDLER_EX(IDCANCEL, OnDismiss)
        COMMAND_HANDLER_EX(IDC_COPY_DETAILS, BN_CLICKED, OnCopyDetails)
    END_MSG_MAP()
private:
    BOOL OnInitDialog(CWindow, LPARAM);
    void OnPaint(CDCHandle);
    void OnTimer(UINT_PTR);
    void OnClose();
    void OnDestroy();
    void OnDismiss(UINT, int, CWindow) { OnClose(); }
    void refresh();
    void OnCopyDetails(UINT, int, CWindow);
    PresenceSettings m_settings;
    PresencePreview m_preview;
    std::string m_error;
};

} // namespace dpresence
