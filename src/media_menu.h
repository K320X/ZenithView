#pragma once

#include <windows.h>
#include <cmath>
#include <functional>
#include "ui_draw.h"
#include "accent_picker.h"
#include "updates.h"

namespace MediaMenu {
// Leave the low IDs to each viewer's own playback and navigation commands.
enum Command : UINT { Copy = 101, Info, Left, Right, Mirror, CopyH264, CopyLossless, CheckUpdates, AutoUpdates,
                      FixMirror, PhotoFolders, StopSearch, ExitFolders, PinWindow, PrintPhoto, OpenIPhone, ColorBase=120, CustomColor=140 };

inline void AddPhotoFolders(HMENU menu,bool scanning,bool active) {
    AppendMenuW(menu,MF_STRING,PhotoFolders,L"Ver fotos de subcarpetas…");
    if (scanning) AppendMenuW(menu,MF_STRING,StopSearch,L"Cancelar búsqueda\tEsc");
    if (active) AppendMenuW(menu,MF_STRING,ExitFolders,L"Salir de la vista de subcarpetas");
}

// The top-level HWND survives photo/video switches. Read the actual Windows
// flag on every menu open so even changes made by another tool are reflected.
inline bool Pinned(HWND owner) {
    return (GetWindowLongPtrW(owner,GWL_EXSTYLE)&WS_EX_TOPMOST)!=0;
}

inline void AddWindowOptions(HMENU menu,HWND owner,bool backup) {
    AppendMenuW(menu,MF_SEPARATOR,0,nullptr);
    if (backup) AppendMenuW(menu,MF_STRING,OpenIPhone,L"Abrir Backup de iPhone");
    AppendMenuW(menu,MF_STRING|(Pinned(owner) ? MF_CHECKED : 0),PinWindow,L"Fijar siempre encima");
    HMENU sub=CreatePopupMenu();
    if (!sub) return;
    AppendMenuW(sub,MF_GRAYED,0,ZENITH_TITLE L" " ZENITH_WIDE(ZENITH_VERSION));
    AppendMenuW(sub,MF_STRING,CheckUpdates,L"Buscar actualizaciones…");
    AppendMenuW(sub,MF_STRING|(Updates::Enabled() ? MF_CHECKED : 0),AutoUpdates,L"Buscar al abrir e instalar al cerrar");
    if (!AppendMenuW(menu,MF_POPUP,(UINT_PTR)sub,L"Actualizaciones")) DestroyMenu(sub);
}

inline bool WindowCommand(HWND owner,UINT cmd) {
    if (cmd==PinWindow) {
        SetWindowPos(owner,Pinned(owner) ? HWND_NOTOPMOST : HWND_TOPMOST,0,0,0,0,
                     SWP_NOMOVE|SWP_NOSIZE|SWP_NOACTIVATE|SWP_NOOWNERZORDER);
    } else if (cmd==CheckUpdates) Updates::Check(owner,true);
    else if (cmd==AutoUpdates) {
        const bool enable=!Updates::Enabled();
        if (!Updates::Write(L"Automatic",enable ? L"1" : L"0"))
            Updates::Show(owner,Updates::State::Preference);
        else Updates::Check(owner,false);
    } else return false;
    return true;
}

inline bool IsColor(UINT cmd) {
    return cmd==CustomColor || (cmd>=ColorBase && cmd<ColorBase+std::size(Appearance::Presets));
}

inline void AddColors(HMENU menu, unsigned current, float dpi, Appearance::Swatches* swatches) {
    HMENU sub=CreatePopupMenu();
    if (!sub) return;
    bool preset=false;
    // Some native themes use the checkmark column for the swatch itself.
    // Put the current value on the selected row even on these themes.
    const auto value=L"\t"+Appearance::Hex(current)+L"   ✓";
    for (UINT i=0;i<std::size(Appearance::Presets);++i) {
        const auto& choice=Appearance::Presets[i];
        const bool active=choice.rgb==current;
        preset|=active;
        auto label=std::wstring(choice.name);
        if (active) label+=value;
        AppendMenuW(sub,MF_STRING | (active ? MF_CHECKED : 0),ColorBase+i,label.c_str());
        if (swatches) swatches->Attach(sub,ColorBase+i,i,choice.rgb,dpi);
    }
    AppendMenuW(sub,MF_SEPARATOR,0,nullptr);
    auto custom=std::wstring(L"Personalizado…");
    if (!preset) custom+=value;
    AppendMenuW(sub,MF_STRING | (!preset ? MF_CHECKED : 0),CustomColor,custom.c_str());
    if (!preset && swatches) swatches->Attach(sub,CustomColor,std::size(Appearance::Presets),current,dpi);
    if (GetMenuItemCount(menu)>0) AppendMenuW(menu,MF_SEPARATOR,0,nullptr);
    if (!AppendMenuW(menu,MF_POPUP | MF_STRING,(UINT_PTR)sub,L"Color de acento")) DestroyMenu(sub);
}

// Standard Win32 popup menus need an opt-in separate from the DWM frame.
// These optional UxTheme exports are undocumented (also used by PowerToys
// ZoomIt). Ordinal 135 had a different signature before Windows 10 1903.
class NativePopupTheme {
    enum Mode : int { Default, AllowDark };
    using SetMode = Mode (WINAPI*)(Mode);
    using Flush = void (WINAPI*)();
    using Refresh = bool (WINAPI*)();
    struct Api {
        SetMode set = nullptr;
        Flush flush = nullptr;
        Refresh refresh = nullptr;
        Api() {
            if (WindowsBuildNumber()<18362) return;
            auto dll=LoadLibraryExW(L"uxtheme.dll",nullptr,LOAD_LIBRARY_SEARCH_SYSTEM32);
            if (!dll) return;
            set=reinterpret_cast<SetMode>(GetProcAddress(dll,MAKEINTRESOURCEA(135)));
            flush=reinterpret_cast<Flush>(GetProcAddress(dll,MAKEINTRESOURCEA(136)));
            refresh=reinterpret_cast<Refresh>(GetProcAddress(dll,MAKEINTRESOURCEA(104)));
        }
    };
    const Api* api_=nullptr;
    Mode previous_=Default;
public:
    NativePopupTheme() {
        static const Api api;
        if (!api.set || !api.flush) return;
        HIGHCONTRASTW contrast{sizeof(contrast)};
        if (!SystemParametersInfoW(SPI_GETHIGHCONTRAST,sizeof(contrast),&contrast,0) ||
            (contrast.dwFlags & HCF_HIGHCONTRASTON)) return;
        // Let Windows select its app theme afresh, including after a change
        // while the viewer was open. No user preference is written.
        if (api.refresh) api.refresh();
        previous_=api.set(AllowDark);
        api.flush();
        api_=&api;
    }
    ~NativePopupTheme() {
        if (api_) { api_->set(previous_); api_->flush(); }
    }
    NativePopupTheme(const NativePopupTheme&)=delete;
    NativePopupTheme& operator=(const NativePopupTheme&)=delete;
};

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
    NativePopupTheme followWindows;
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

inline void Append(HMENU menu, bool info, bool mirrored, unsigned rgb, float dpi,
                   Appearance::Swatches* swatches, bool canTransform = true, bool showTransforms = true) {
    const UINT enabled = canTransform ? MF_STRING : MF_STRING | MF_GRAYED;
    AppendMenuW(menu, MF_STRING, Copy, L"Copiar\tCtrl+C");
    AppendMenuW(menu, MF_STRING | (info ? MF_CHECKED : 0), Info, L"Información\tI");
    if (showTransforms) {
        AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
        AppendMenuW(menu, enabled, Left, L"Girar 90° a la izquierda\tL");
        AppendMenuW(menu, enabled, Right, L"Girar 90° a la derecha\tR");
        AppendMenuW(menu, enabled | (mirrored ? MF_CHECKED : 0), Mirror, L"Voltear horizontalmente\tH");
    }
    AddColors(menu,rgb,dpi,swatches);
}
}
