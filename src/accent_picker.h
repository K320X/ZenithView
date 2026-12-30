#pragma once

#include "appearance.h"
#include "color_ids.h"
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

struct Picker {
    RGB24 rgb;
    bool valid=true;

    void Update(HWND dlg) {
        wchar_t text[65]{};
        GetDlgItemTextW(dlg,IDC_HEX,text,65);
        const auto value=Parse(std::wstring_view(text));
        valid=value.has_value();
        if (valid) rgb=*value;
        EnableWindow(GetDlgItem(dlg,IDOK),valid);
        InvalidateRect(GetDlgItem(dlg,IDC_SAMPLE),nullptr,FALSE);
    }

    void PaletteDialog(HWND dlg) {
        COLORREF custom[16]{};
        for (size_t i=0;i<std::size(custom);++i)
            custom[i]=i<std::size(Presets) ? Native(Presets[i].rgb) : RGB(255,255,255);
        CHOOSECOLORW cc{sizeof(cc)};
        cc.hwndOwner=dlg;
        cc.rgbResult=Native(rgb);
        cc.lpCustColors=custom;
        cc.Flags=CC_FULLOPEN | CC_RGBINIT;
        if (ChooseColorW(&cc)) {
            const auto c=cc.rgbResult;
            SetDlgItemTextW(dlg,IDC_HEX,Hex((GetRValue(c)<<16)|(GetGValue(c)<<8)|GetBValue(c)).c_str());
        }
    }

    void Paint(HWND dlg, DRAWITEMSTRUCT& item) const {
        auto dc=item.hDC;
        const int saved=SaveDC(dc);
        const auto bg=valid ? rgb : 0xe9eaed;
        SetDCBrushColor(dc,Native(bg));
        FillRect(dc,&item.rcItem,(HBRUSH)GetStockObject(DC_BRUSH));
        FrameRect(dc,&item.rcItem,GetSysColorBrush(COLOR_3DSHADOW));
        SetBkMode(dc,TRANSPARENT);
        SetTextColor(dc,Native(Ink(bg)));
        SelectObject(dc,(HFONT)SendMessageW(dlg,WM_GETFONT,0,0));
        const auto label=valid ? L"Vista previa   "+Hex(rgb) : std::wstring(L"Usa un código como #FF4017");
        DrawTextW(dc,label.c_str(),-1,&item.rcItem,DT_SINGLELINE|DT_CENTER|DT_VCENTER|DT_NOPREFIX);
        RestoreDC(dc,saved);
    }

    static INT_PTR CALLBACK Proc(HWND dlg,UINT msg,WPARAM wp,LPARAM lp) {
        auto self=reinterpret_cast<Picker*>(GetWindowLongPtrW(dlg,DWLP_USER));
        if (msg==WM_INITDIALOG) {
            self=reinterpret_cast<Picker*>(lp);
            SetWindowLongPtrW(dlg,DWLP_USER,lp);
            SendDlgItemMessageW(dlg,IDC_HEX,EM_SETLIMITTEXT,64,0);
            SetDlgItemTextW(dlg,IDC_HEX,Hex(self->rgb).c_str());
            SendDlgItemMessageW(dlg,IDC_HEX,EM_SETSEL,0,-1);
            return TRUE;
        }
        if (!self) return FALSE;
        if (msg==WM_DRAWITEM && wp==IDC_SAMPLE) {
            self->Paint(dlg,*reinterpret_cast<DRAWITEMSTRUCT*>(lp));
            return TRUE;
        }
        if (msg==WM_COMMAND) {
            switch (LOWORD(wp)) {
                case IDC_HEX: if (HIWORD(wp)==EN_CHANGE) self->Update(dlg); return TRUE;
                case IDC_PICK: self->PaletteDialog(dlg); return TRUE;
                case IDOK: if (self->valid) EndDialog(dlg,IDOK); return TRUE;
                case IDCANCEL: EndDialog(dlg,IDCANCEL); return TRUE;
            }
        }
        return FALSE;
    }

    std::optional<RGB24> Show(HWND owner) {
        if (DialogBoxParamW(GetModuleHandleW(nullptr),MAKEINTRESOURCEW(IDD_ACCENT),owner,Proc,(LPARAM)this)==IDOK)
            return rgb;
        return {};
    }
};
}
