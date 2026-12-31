#pragma once

#include "ui_draw.h"
#include "appearance.h"
#include <algorithm>
#include <chrono>
#include <dwrite.h>
#include <string>
#include <wrl/client.h>

namespace ViewerBar {
inline constexpr wchar_t PreviousTip[]=L"Archivo anterior (Re Pág)";
inline constexpr wchar_t NextTip[]=L"Archivo siguiente (Av Pág)";
inline ULONGLONG Milliseconds() {
    using namespace std::chrono;
    return duration_cast<milliseconds>(steady_clock::now().time_since_epoch()).count();
}

// A direction change starts at the current position. Ease-out reaches the
// destination with zero velocity and cannot overshoot it, even on a late tick.
struct Motion {
    float value = 0, from = 0, to = 0;
    ULONGLONG start = 0, duration = 0;
    bool gentleOpen = false;
    void Reset(float v) { value = from = to = v; duration = 0; }
    bool Moving() const { return duration != 0; }
    bool Tick(ULONGLONG now) {
        if (!Moving()) return false;
        const float u = (float)(now - start) / duration;
        if (u >= 1.f) Reset(to);
        else {
            const float remaining=1-u;
            // A quadratic opening makes a smaller first step. Keep the
            // original cubic curve for closing and for the player HUD.
            value = to + (from-to)*remaining*remaining*(gentleOpen && to==1.f ? 1.f : remaining);
        }
        return true;
    }
    void Aim(float target, ULONGLONG now, ULONGLONG ms = 180) {
        if (target == to) return;
        Tick(now);
        from = value;
        to = target;
        start = now;
        duration = from == to ? 0 : ms;
    }
};

struct StripMotion : Motion {
    StripMotion() { gentleOpen=true; }
};

inline D2D1_COLOR_F Hover() { return D2D1::ColorF(0x42454a); }

inline void Highlight(ID2D1RenderTarget* t, ID2D1SolidColorBrush* b, D2D1_RECT_F r,
                      const Appearance::Style& style, float alpha, bool hover, bool solid=false) {
    const auto box=D2D1::RoundedRect(r,6,6);
    b->SetColor(D2D1::ColorF(solid ? style.accent : style.selected,alpha));
    t->FillRoundedRectangle(box,b);
    if (style.edge || hover) {
        b->SetColor(D2D1::ColorF(style.edge ? 0xffffff : (solid ? style.accentText : style.selectedText),
                                 alpha*(style.edge ? .8f : .45f)));
        t->DrawRoundedRectangle(box,b,1.f);
    }
}

inline void MoreVertical(ID2D1RenderTarget* t,ID2D1Brush* b,float x,float y) {
    for (float dy : {-5.f,0.f,5.f})
        t->FillEllipse(D2D1::Ellipse(D2D1::Point2F(x,y+dy),1.48f,1.48f),b);
}

inline void CompactIcon(ID2D1RenderTarget* t,ID2D1Brush* b,float x,float y) {
    t->DrawRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(x-7.5f,y-6.f,x+7.5f,y+6.f),2.f,2.f),b,1.25f);
    t->DrawLine({x-4.5f,y-3.f},{x+4.5f,y-3.f},b,1.9f);
    t->DrawLine({x,y-1.f},{x,y+4.f},b,1.25f);
    for(float side : {-1.f,1.f}) t->DrawLine({x,y-1.f},{x+side*2.7f,y+1.5f},b,1.25f);
}

inline void MoreDots(ID2D1RenderTarget* t, ID2D1Brush* b, float x, float y) {
    for (float dx : {-4.75f,0.f,4.75f})
        t->FillEllipse(D2D1::Ellipse(D2D1::Point2F(x+dx,y),1.45f,1.45f),b);
}

// The caption hit area is the same width as Minimize. Only the smaller
// rounded square is highlighted, leaving the three dots visually centered.
inline void More(ID2D1RenderTarget* t, ID2D1SolidColorBrush* b, IDWriteTextFormat* font,
                 D2D1_RECT_F r, float alpha, bool hover, bool tooltip) {
    const float x=(r.left+r.right)/2, y=(r.top+r.bottom)/2;
    auto color=[&](D2D1_COLOR_F c) { c.a*=alpha; b->SetColor(c); };
    if (hover) {
        color(Hover());
        t->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(x-16,y-15,x+16,y+15),5,5),b);
    }
    color(hover ? Palette::PrimaryHover() : Palette::IconNormal());
    MoreDots(t,b,x,y);
    if (!hover || !tooltip || !font || alpha<.7f) return;
    const auto tip=D2D1::RectF(x-23,r.bottom+6,x+23,r.bottom+34);
    color(Palette::SurfaceSolid());
    t->FillRoundedRectangle(D2D1::RoundedRect(tip,5,5),b);
    color(Palette::Border());
    t->DrawRoundedRectangle(D2D1::RoundedRect(tip,5,5),b);
    color(Palette::TextPrimary());
    t->DrawTextW(L"Más",3,font,tip,b);
}

// Smallest whole 16:9 rectangle that keeps the toolbar on one row.
inline constexpr float IdealWidth=596.f;
inline constexpr float OuterSpace=20.f;
inline constexpr float SingleRowWidth=IdealWidth*.84f+OuterSpace;
inline constexpr int MinWidth=528, MinHeight=MinWidth*9/16;
static_assert(MinWidth>=SingleRowWidth && MinWidth-16<SingleRowWidth);
inline SIZE MinimumWindow(UINT dpi) {
    return {MulDiv(MinWidth,dpi,96),MulDiv(MinHeight,dpi,96)};
}

// Coordinates in the 596 DIP design. Navigation and file actions stay in
// the same slots when switching formats. Only the middle row is format-specific.
struct Layout {
    D2D1_RECT_F box{};
    float scale, middleScale;
    bool stacked, compact=false;

    Layout(float width, float bottom) {
        const float w = std::clamp(width - OuterSpace, 1.f, IdealWidth);
        stacked = width < SingleRowWidth;
        scale = w / IdealWidth;
        middleScale = stacked ? (std::min)(1.f, (std::max)(w - 16.f,1.f) / 349.f) : scale;
        const float y = bottom - 12.f;
        box = D2D1::RectF((width - w)/2, y - (stacked ? 72.f : 38.f), (width + w)/2, y);
    }
    float MiddleX(float x) const {
        return stacked ? (box.left + box.right)/2 + (x - 273.5f)*middleScale
                       : box.left + x * scale;
    }
    D2D1_RECT_F Middle(float x, float width = 34.f) const {
        const float cx = MiddleX(x), half = middleScale * width / 2;
        return D2D1::RectF(cx - half, box.bottom - 33, cx + half, box.bottom - 5);
    }
    D2D1_RECT_F Common(float x) const {
        const bool right = x > 300;
        const float s = stacked ? (std::min)(1.f, (box.right - box.left)/246.f) : scale;
        const float cx = right ? box.right - (IdealWidth - x)*s : box.left + x*s;
        return D2D1::RectF(cx - 17*s, box.top + 5, cx + 17*s, box.top + 33);
    }
    float CompactCenter() const { return (box.top+box.bottom)*.5f; }
    D2D1_RECT_F CompactRow(float left,float right) const {
        return D2D1::RectF(left,CompactCenter()-11,right,CompactCenter()+11);
    }
    D2D1_RECT_F Seek() const {
        if (compact) return D2D1::RectF(box.left+1, 0, box.right-1, CompactCenter()-11);
        return D2D1::RectF(box.left + 10, box.top - 13, box.right - 10, box.top + 4);
    }
};

inline constexpr unsigned FrameEdge=0x494b4e;
inline void Frame(ID2D1RenderTarget* t, ID2D1SolidColorBrush* b, D2D1_RECT_F r, float alpha) {
    b->SetColor(D2D1::ColorF(0x000000, .26f*alpha));
    t->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(r.left,r.top+3,r.right,r.bottom+4),10,10),b);
    b->SetColor(D2D1::ColorF(0x202124,alpha));
    t->FillRoundedRectangle(D2D1::RoundedRect(r,10,10),b);
    b->SetColor(D2D1::ColorF(FrameEdge,alpha));
    t->DrawRoundedRectangle(D2D1::RoundedRect(r,10,10),b,1);
}

inline void Dividers(ID2D1RenderTarget* t, ID2D1SolidColorBrush* b, const Layout& l, bool photo, float alpha) {
    b->SetColor(D2D1::ColorF(0x3b3d41,alpha));
    auto divider = [&](float x, float cy) { UiIcons::Line(t,b,x,cy-9,x,cy+9,1); };
    if (!l.stacked) {
        divider(l.box.left + 89.5f*l.scale, l.box.top + 19);
        divider(l.box.right - 138.5f*l.scale, l.box.top + 19);
    } else {
        UiIcons::Line(t,b,l.box.left+10,l.box.top+36,l.box.right-10,l.box.top+36,1);
    }
    divider((l.Common(520).right+l.Common(569).left)/2,l.box.top+19);
    if (photo) {
        divider(l.MiddleX(220),l.box.bottom-19);
        divider(l.MiddleX(372),l.box.bottom-19);
    } else divider(l.MiddleX(332),l.box.bottom-19);
}

// Match the centre of the printed digits to the centre of the vector icons.
inline void Digits(ID2D1RenderTarget* t, ID2D1Brush* b, IDWriteFactory* dw, IDWriteTextFormat* fmt,
                   const std::wstring& text, D2D1_RECT_F r) {
    Microsoft::WRL::ComPtr<IDWriteTextLayout> line;
    if (!dw || !fmt || FAILED(dw->CreateTextLayout(text.c_str(), (UINT32)text.size(), fmt,
        r.right-r.left, r.bottom-r.top, &line))) return;
    line->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
    line->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
    DWRITE_TEXT_METRICS size{};
    if (SUCCEEDED(line->GetMetrics(&size)) && size.width > r.right-r.left)
        line->SetFontSize(fmt->GetFontSize()*(r.right-r.left)/size.width, {0, (UINT32)text.size()});
    DWRITE_OVERHANG_METRICS ink{};
    line->GetOverhangMetrics(&ink);
    t->DrawTextLayout(D2D1::Point2F(r.left + (ink.left-ink.right)*.5f, r.top + (ink.top-ink.bottom)*.5f),
                      line.Get(), b, D2D1_DRAW_TEXT_OPTIONS_NO_SNAP);
}
} // namespace ViewerBar
