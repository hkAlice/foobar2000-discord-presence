#include "stdafx.h"
#include "preview.h"
#include <algorithm>
#include <ctime>
#include "config.h"
#include "version.h"

namespace dpresence {

void CPresencePreview::set_settings(const PresenceSettings& settings) {
    m_settings = settings;
    if (IsWindow()) refresh();
}

BOOL CPresencePreview::OnInitDialog(CWindow, LPARAM) {
    modeless_dialog_manager::g_add(m_hWnd);
    SetTimer(1, 1000);
    refresh();
    return TRUE;
}

void CPresencePreview::refresh() {
    if (validate_settings(m_settings, m_error)) m_preview = preview_presence(m_settings);
    else m_preview = {};
    Invalidate(FALSE);
}

void CPresencePreview::OnTimer(UINT_PTR) { refresh(); }

void CPresencePreview::OnCopyDetails(UINT, int, CWindow) {
    refresh();
    const auto saved = read_settings();
    const auto live = preview_presence(saved);
    const auto mode = [](unsigned value) {
        return value == folders_whitelist ? "Whitelist" : value == folders_blacklist ? "Blacklist" : "All folders";
    };
    const std::string details = std::string("Discord Presence " DPRESENCE_VERSION "\r\n") +
        "Preview: " + (m_error.empty() ? visibility_text(m_preview.visibility) : m_error) + "\r\n" +
        "Applied presence: " + visibility_text(live.sample ? Visibility::stopped : live.visibility) + "\r\n" +
        "Unapplied changes: " + (m_preview.unapplied ? "yes" : "no") + "\r\n" +
        "Discord: " + live.discordStatus + "\r\n" +
        "App ID: " + saved.appId + "\r\n" +
        "Source: " + m_preview.sourcePath + "\r\n" +
        "Native path: " + m_preview.nativePath + "\r\n" +
        "Path check: " + (m_preview.pathProblem.empty() ? "OK" : m_preview.pathProblem) + "\r\n" +
        "Mode: " + mode(m_settings.folderMode) + "\r\n" +
        "Included:\r\n" + m_settings.includedFolders + "\r\n" +
        "Excluded:\r\n" + m_settings.excludedFolders + "\r\n" +
        "Skip: " + m_settings.skipExpression + "\r\n";
    const int chars = MultiByteToWideChar(CP_UTF8, 0, details.c_str(), -1, nullptr, 0);
    if (chars <= 0 || !::OpenClipboard(m_hWnd)) return;
    HGLOBAL memory = GlobalAlloc(GMEM_MOVEABLE, static_cast<SIZE_T>(chars) * sizeof(wchar_t));
    if (memory) {
        auto* buffer = static_cast<wchar_t*>(GlobalLock(memory));
        if (buffer) {
            MultiByteToWideChar(CP_UTF8, 0, details.c_str(), -1, buffer, chars);
            GlobalUnlock(memory);
            if (EmptyClipboard() && SetClipboardData(CF_UNICODETEXT, memory)) memory = nullptr;
        }
        if (memory) GlobalFree(memory);
    }
    CloseClipboard();
}
void CPresencePreview::OnClose() { DestroyWindow(); }
void CPresencePreview::OnDestroy() {
    KillTimer(1);
    modeless_dialog_manager::g_remove(m_hWnd);
}

void CPresencePreview::OnPaint(CDCHandle) {
    PAINTSTRUCT paint{};
    HDC dc = BeginPaint(&paint);
    RECT client{};
    GetClientRect(&client);
    HBRUSH background = CreateSolidBrush(RGB(30, 31, 34));
    FillRect(dc, &client, background);
    DeleteObject(background);
    using DpiForWindow = UINT (WINAPI*)(HWND);
    static const auto windowDpi = reinterpret_cast<DpiForWindow>(
        GetProcAddress(GetModuleHandleW(L"user32.dll"), "GetDpiForWindow"));
    const UINT dpi = windowDpi ? windowDpi(m_hWnd) : static_cast<UINT>(GetDeviceCaps(dc, LOGPIXELSX));
    const auto px = [dpi](int n) { return MulDiv(n, dpi, 96); };
    SetBkMode(dc, TRANSPARENT);
    const auto text = [&](const std::string& value, int x, int y, int width, int size,
                          COLORREF color = RGB(242, 243, 245), bool bold = false) {
        const int length = MultiByteToWideChar(CP_UTF8, 0, value.data(), static_cast<int>(value.size()), nullptr, 0);
        std::wstring wide(length, L'\0');
        if (length) MultiByteToWideChar(CP_UTF8, 0, value.data(), static_cast<int>(value.size()), wide.data(), length);
        HFONT font = CreateFontW(-MulDiv(size, dpi, 72), 0, 0, 0, bold ? FW_SEMIBOLD : FW_NORMAL,
            FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
            CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Segoe UI");
        HGDIOBJ previous = SelectObject(dc, font);
        SetTextColor(dc, color);
        RECT bounds{px(x), px(y), px(x + width), px(y + size * 2 + 4)};
        DrawTextW(dc, wide.c_str(), length, &bounds, DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
        SelectObject(dc, previous);
        DeleteObject(font);
    };
    const COLORREF muted = RGB(181, 186, 193);
    const int width = MulDiv(client.right, 96, dpi);
    const auto box = [&](int x, int y, int w, int h, COLORREF color) {
        RECT bounds{px(x), px(y), px(x + w), px(y + h)};
        HBRUSH brush = CreateSolidBrush(color);
        FillRect(dc, &bounds, brush);
        DeleteObject(brush);
    };
    text("Preview", 16, 12, width - 32, 10, muted);
    if (!m_error.empty()) {
        text(m_error, 16, 56, width - 32, 11);
    } else if (!m_preview.view.visible) {
        text(visibility_text(m_preview.visibility), 16, 56, width - 32, 12);
        text("Presence hidden", 16, 88, width - 32, 9, muted);
        if (!m_preview.pathProblem.empty()) text(m_preview.pathProblem, 16, 120, width - 32, 9, muted);
        if (!m_preview.nativePath.empty()) text(m_preview.nativePath, 16, 152, width - 32, 8, muted);
    } else {
        const auto& view = m_preview.view;
        const std::string heading = (view.type == activity_listening ? "Listening to " : "Playing ") + view.name;
        text("\xe2\x99\xab  " + view.name, 16, 38, width - 32, 11, RGB(242, 243, 245), true);
        box(12, 76, width - 24, 158, RGB(43, 45, 49));
        text(heading, 24, 86, width - 48, 9, muted, true);
        box(24, 117, 86, 86, RGB(58, 61, 67));
        text("\xe2\x99\xab", 53, 126, 48, 24, muted);
        text("Cover", 48, 174, 60, 8, muted);
        text(view.details, 124, 116, width - 148, 11, RGB(242, 243, 245), true);
        text(view.state, 124, 145, width - 148, 10);
        text(view.coverText, 124, 170, width - 148, 8, muted);
        if (view.startEpoch != 0 && view.endEpoch > view.startEpoch) {
            const auto length = view.endEpoch - view.startEpoch;
            const int64_t position = (std::max)(int64_t{0}, (std::min)(length,
                static_cast<int64_t>(time(nullptr)) - view.startEpoch));
            const int barWidth = width - 48;
            box(24, 218, barWidth, 3, RGB(78, 80, 88));
            box(24, 218, static_cast<int>(barWidth * position / length), 3, RGB(181, 186, 193));
        }
    }
    text(m_preview.sample ? "Sample - approximate" : "Approximate - cover placeholder", 16, 252, width - 32, 8, muted);
    text(m_preview.unapplied ? "Apply pending changes" : "Discord: " + m_preview.discordStatus,
         16, 276, width - 32, 8, muted);
    EndPaint(&paint);
}

} // namespace dpresence
