#pragma once

#include "appearance.h"
#include "dialogs.h"
#include <windows.h>
#include <commdlg.h>
#include <algorithm>
#include <cmath>
#include <iterator>

namespace Appearance {
struct Preset { const wchar_t* name; RGB24 rgb; };
inline constexpr Preset Presets[]={
    {L"Naranja ZenithView (predeterminado)",ZenithOrange},
    {L"Azul cielo",Sky}, {L"Azul intenso",0x559bff},
    {L"Turquesa",0x4fe0d1}, {L"Verde",0x87da8d}, {L"Ámbar",0xffc460},
    {L"Coral",0xff785e}, {L"Rosa",0xff89bd}, {L"Violeta",0xba9aff}
};
inline COLORREF Native(RGB24 rgb) { return RGB(rgb>>16,rgb>>8,rgb); }

// Menu bitmaps are borrowed by Win32. The caller keeps this owner alive
// until DestroyMenu, including while a submenu is displayed on another DPI.
struct Swatches {
    HBITMAP items[std::size(Presets)+1]{};
    Swatches()=default;
    Swatches(const Swatches&)=delete;
    Swatches& operator=(const Swatches&)=delete;
    ~Swatches() { for (auto h:items) if (h) DeleteObject(h); }

    void Attach(HMENU menu, UINT command, size_t i, RGB24 rgb, float dpi) {
        const int n=std::clamp((int)std::lround(15*dpi/96),12,96);
        BITMAPINFO bi{};
        bi.bmiHeader={sizeof(BITMAPINFOHEADER),n,-n,1,32,BI_RGB};
        void* data=nullptr;
        auto& handle=items[i];
        handle=CreateDIBSection(nullptr,&bi,DIB_RGB_COLORS,&data,nullptr,0);
        if (!handle) return;
        auto pixels=static_cast<unsigned*>(data);
        const float mid=(n-1)*.5f;
        const auto rim=Mix(rgb,Ink(rgb),36);
        for (int y=0;y<n;++y) for (int x=0;x<n;++x) {
            const float dist=std::hypot(x-mid,y-mid);
            const unsigned a=(unsigned)(255*std::clamp(n*.4f+.5f-dist,0.f,1.f));
            const auto c=dist>n*.34f ? rim : rgb;
            auto channel=[&](int bit){ return (((c>>bit)&255)*a/255)<<bit; };
            pixels[y*n+x]=(a<<24)|channel(16)|channel(8)|channel(0);
        }
        MENUITEMINFOW info{sizeof(info)};
        info.fMask=MIIM_BITMAP;
        info.hbmpItem=handle;
        SetMenuItemInfoW(menu,command,FALSE,&info);
    }
};

inline std::optional<RGB24> PaletteDialog(HWND owner, RGB24 rgb) {
    COLORREF custom[16]{};
    for (size_t i=0;i<std::size(custom);++i)
        custom[i]=i<std::size(Presets) ? Native(Presets[i].rgb) : RGB(255,255,255);
    CHOOSECOLORW cc{sizeof(cc)};
    cc.hwndOwner=owner;
    cc.rgbResult=Native(rgb);
    cc.lpCustColors=custom;
    cc.Flags=CC_FULLOPEN | CC_RGBINIT;
    if (!ChooseColorW(&cc)) return {};
    const auto c=cc.rgbResult;
    return (GetRValue(c)<<16)|(GetGValue(c)<<8)|GetBValue(c);
}

struct Picker {
    RGB24 rgb;
    std::optional<RGB24> Show(HWND owner) {
        Dialogs::Prompt prompt{Dialogs::Kind::Accent,L"Color de acento",L"Código hexadecimal",L"Aplicar"};
        prompt.color=&rgb;
        if (Dialogs::Show(owner,std::move(prompt))==Dialogs::Accept) return rgb;
        return {};
    }
};
}
