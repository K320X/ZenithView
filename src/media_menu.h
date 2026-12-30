#pragma once

#include <windows.h>
#include <cmath>
#include <functional>

namespace MediaMenu {
// Leave the low IDs to each viewer's own playback and navigation commands.
enum Command : UINT { Copy = 101, Info, Left, Right, Mirror };

#ifdef ZENITH_SMOKE_TESTS
inline std::function<UINT(HMENU,POINT,bool)> testSelection;
#endif
// A mouse context click uses the pointer. The caption button anchors the
// same menu under its right edge so it fits next to the window controls.
inline POINT BelowButton(HWND owner, float right, float bottom, float dpi) {
    POINT pt{(LONG)std::lround(right*dpi/96.f),(LONG)std::lround((bottom+4)*dpi/96.f)};
    ClientToScreen(owner,&pt);
    return pt;
}

inline UINT Track(HMENU menu, POINT pt, HWND owner, bool fromButton=false) {
#ifdef ZENITH_SMOKE_TESTS
    if (testSelection) return testSelection(menu,pt,fromButton);
#endif
    const UINT flags=TPM_RETURNCMD | TPM_RIGHTBUTTON | TPM_NONOTIFY | (fromButton ? TPM_RIGHTALIGN : TPM_LEFTALIGN);
    return (UINT)TrackPopupMenuEx(menu,flags,pt.x,pt.y,owner,nullptr);
}

inline UINT Shortcut(WPARAM key, bool ctrl) {
    if (ctrl) return key == 'C' ? Copy : 0;
    switch (key) {
        case 'I': return Info;
        case 'L': return Left;
        case 'R': return Right;
        case 'H': return Mirror;
        default: return 0;
    }
}

inline void Append(HMENU menu, bool info, bool mirrored, bool canTransform = true) {
    const UINT enabled = canTransform ? MF_STRING : MF_STRING | MF_GRAYED;
    AppendMenuW(menu, MF_STRING, Copy, L"Copiar\tCtrl+C");
    AppendMenuW(menu, MF_STRING | (info ? MF_CHECKED : 0), Info, L"Información\tI");
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(menu, enabled, Left, L"Girar 90° a la izquierda\tL");
    AppendMenuW(menu, enabled, Right, L"Girar 90° a la derecha\tR");
    AppendMenuW(menu, enabled | (mirrored ? MF_CHECKED : 0), Mirror, L"Voltear horizontalmente\tH");
}
}
