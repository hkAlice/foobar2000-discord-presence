#pragma once

#include <windows.h>
#include <commctrl.h>
#include <cstddef>

namespace dpresence {

// Dialog units follow the dialog font, including Windows display scaling.
inline void layout_preferences(HWND dialog, HWND tabs, const HWND* pages, size_t count) {
    RECT client{}, margins{7, 47, 7, 7};
    GetClientRect(dialog, &client);
    MapDialogRect(dialog, &margins);
    const int width = client.right - margins.left - margins.right;
    const int height = client.bottom - margins.top - margins.bottom;
    if (width <= 0 || height <= 0) return;
    SetWindowPos(tabs, nullptr, margins.left, margins.top, width, height,
                 SWP_NOACTIVATE | SWP_NOZORDER);
    RECT content{};
    GetClientRect(tabs, &content);
    SendMessageW(tabs, TCM_ADJUSTRECT, FALSE, reinterpret_cast<LPARAM>(&content));
    MapWindowPoints(tabs, dialog, reinterpret_cast<POINT*>(&content), 2);
    for (size_t i = 0; i < count; ++i) {
        if (pages[i]) SetWindowPos(pages[i], nullptr, content.left, content.top,
            content.right - content.left, content.bottom - content.top,
            SWP_NOACTIVATE | SWP_NOZORDER);
    }
}

} // namespace dpresence
