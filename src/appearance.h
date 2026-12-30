#pragma once

#include <cmath>
#include <cstdio>
#include <cwchar>
#include <optional>
#include <string>
#include <string_view>

namespace Appearance {
using RGB24 = unsigned; // 0xRRGGBB, never a Win32 COLORREF
constexpr RGB24 ZenithOrange = 0xff4017;
constexpr RGB24 Sky = 0x9cdafa;

// Independent phases shared by the welcome sky and the update dialogs.
inline float StarPulse(unsigned long long elapsed, unsigned index) {
    const unsigned period=1450+(index*269)%1270;
    return .5f-.5f*std::cos((elapsed%period)*6.2831853f/period+index*2.35f);
}

template<class C>
inline std::optional<RGB24> Parse(std::basic_string_view<C> text) {
    auto space=[](C c) { return c==' ' || c=='\t' || c=='\n' || c=='\r'; };
    while (!text.empty() && space(text.front())) text.remove_prefix(1);
    while (!text.empty() && space(text.back())) text.remove_suffix(1);
    if (!text.empty() && text.front()=='#') text.remove_prefix(1);
    if (text.size()!=3 && text.size()!=6) return {};
    RGB24 rgb=0;
    for (C c : text) {
        unsigned d;
        if (c>='0' && c<='9') d=c-'0';
        else if (c>='A' && c<='F') d=c-'A'+10;
        else if (c>='a' && c<='f') d=c-'a'+10;
        else return {};
        rgb=text.size()==3 ? (rgb<<8) | (d*17) : (rgb<<4) | d;
    }
    return rgb;
}

inline std::wstring Hex(RGB24 rgb) {
    wchar_t text[8]{};
    std::swprintf(text,8,L"#%06X",rgb & 0xffffff);
    return text;
}

inline double Luminance(RGB24 rgb) {
    auto linear=[](unsigned n) {
        const double s=(n & 255)/255.;
        return s<=.04045 ? s/12.92 : std::pow((s+.055)/1.055,2.4);
    };
    return .2126*linear(rgb>>16)+.7152*linear(rgb>>8)+.0722*linear(rgb);
}
inline double Contrast(RGB24 a, RGB24 b) {
    const double x=Luminance(a)+.05, y=Luminance(b)+.05;
    return x>y ? x/y : y/x;
}
inline RGB24 Ink(RGB24 bg) {
    const double l=Luminance(bg)+.05;
    return l/.05 >= 1.05/l ? 0x000000 : 0xffffff;
}
inline RGB24 Mix(RGB24 bg, RGB24 fg, unsigned percent) {
    auto channel=[&](unsigned shift) {
        return ((((bg>>shift)&255)*(100-percent)+((fg>>shift)&255)*percent+50)/100)<<shift;
    };
    return channel(16) | channel(8) | channel(0);
}

// Keep the chosen RGB intact. When it cannot serve as legible ink on a
// tinted selection, swap roles and draw contrasting ink on that exact RGB.
struct Style {
    static constexpr RGB24 Card=0x202124;
    RGB24 accent, accentText, selected, selectedText;
    bool edge=false, railEdge=false;

    explicit Style(RGB24 rgb=ZenithOrange) {
        accent=rgb;
        accentText=Ink(rgb);
        selected=rgb==Sky ? 0x394650 : Mix(Card,rgb,20);
        selectedText=rgb;
        edge=Contrast(rgb,Card)<3;
        if (Contrast(rgb,selected)<4.5 || edge) {
            selected=rgb;
            selectedText=accentText;
        }
        railEdge=edge || Contrast(rgb,0x56595f)<3 || Contrast(rgb,0x646b75)<2;
    }
};
}
