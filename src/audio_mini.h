#pragma once
#include <windows.h>
#include <dwmapi.h>
#include <algorithm>

namespace AudioMini {
inline constexpr int Width=338, Height=32, Range=10000;

// Keep the real player HWND and audio session, saving the normal frame
// separately. Position is a fraction of the available horizontal travel.
struct Window {
    bool active=false, pinnedBefore=false;
    int position=Range/2;
    WINDOWPLACEMENT saved{sizeof(WINDOWPLACEMENT)};
    LONG style=0;
    RECT work{};

    // The full-size viewer deliberately extends its frame to get the Windows
    // shadow. A 32-DIP player uses only its own outline, inside the window.
    static void Frame(HWND owner,bool compact) {
        DWMNCRENDERINGPOLICY policy=compact?DWMNCRP_DISABLED:DWMNCRP_USEWINDOWSTYLE;
        DwmSetWindowAttribute(owner,DWMWA_NCRENDERING_POLICY,&policy,sizeof(policy));
        MARGINS margins{0,0,compact?0:1,0};
        DwmExtendFrameIntoClientArea(owner,&margins);
    }

    static RECT Bounds(RECT area,UINT dpi,int fraction) {
        const LONG width=(std::min)(area.right-area.left,(LONG)MulDiv(Width,dpi,96));
        const LONG x=area.left+MulDiv(area.right-area.left-width,std::clamp(fraction,0,Range),Range);
        return {x,area.top,x+width,area.top+MulDiv(Height,dpi,96)};
    }
    bool Place(HWND owner,UINT dpi,bool entering=false) {
        MONITORINFO m{sizeof(m)};
        if(!GetMonitorInfoW(MonitorFromWindow(owner,MONITOR_DEFAULTTONEAREST),&m))return false;
        work=m.rcWork;
        RECT r=Bounds(work,dpi,position);
        if(!SetWindowPos(owner,entering?HWND_TOPMOST:nullptr,r.left,r.top,r.right-r.left,r.bottom-r.top,
            SWP_NOACTIVATE | SWP_NOOWNERZORDER | (entering?SWP_FRAMECHANGED:SWP_NOZORDER)))return false;
        // A window region also prevents DWM from recreating a shadow when
        // WS_EX_LAYERED is cleared at the end of the fade. Keep rounded corners.
        const int d=MulDiv(12,dpi,96);
        auto shape=CreateRoundRectRgn(0,0,r.right-r.left+1,r.bottom-r.top+1,d,d);
        if(shape && !SetWindowRgn(owner,shape,TRUE))DeleteObject(shape);
        return true;
    }
    bool Enter(HWND owner,UINT dpi,int fraction) {
        if(active || !GetWindowPlacement(owner,&saved))return false;
        // GetWindowPlacement reports SW_SHOWNORMAL even for a hidden window.
        if(!IsWindowVisible(owner)) saved.showCmd=SW_HIDE;
        pinnedBefore=(GetWindowLongPtrW(owner,GWL_EXSTYLE)&WS_EX_TOPMOST)!=0;
        if(IsZoomed(owner)) ShowWindow(owner,SW_RESTORE);
        style=GetWindowLongW(owner,GWL_STYLE);
        position=std::clamp(fraction,0,Range);
        active=true;
        SetWindowLongW(owner,GWL_STYLE,(style & ~WS_OVERLAPPEDWINDOW) | WS_POPUP);
        Frame(owner,true);
        if(Place(owner,dpi,true))return true;
        Leave(owner);
        return false;
    }
    void Leave(HWND owner) {
        if(!active)return;
        active=false;
        SetWindowRgn(owner,nullptr,FALSE);
        SetWindowLongW(owner,GWL_STYLE,style);
        Frame(owner,false);
        SetWindowPlacement(owner,&saved);
        SetWindowPos(owner,pinnedBefore?HWND_TOPMOST:HWND_NOTOPMOST,0,0,0,0,
            SWP_NOACTIVATE|SWP_NOMOVE|SWP_NOSIZE|SWP_NOOWNERZORDER|SWP_FRAMECHANGED);
    }
    void Slide(HWND owner,LONG wanted) {
        RECT r{};
        if(!active||!GetWindowRect(owner,&r))return;
        const int span=(std::max)(0L,work.right-work.left-(r.right-r.left));
        const int x=std::clamp<int>(wanted-work.left,0,span);
        if(span>0)position=MulDiv(x,Range,span);
        if(r.left!=x+work.left || r.top!=work.top)
            SetWindowPos(owner,nullptr,x+work.left,work.top,0,0,SWP_NOACTIVATE|SWP_NOSIZE|SWP_NOZORDER|SWP_NOOWNERZORDER);
    }
};
} // namespace AudioMini
