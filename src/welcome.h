#pragma once
#include "appearance.h"
#include <d2d1.h>
#include <wrl/client.h>
#include <initializer_list>
#include <algorithm>

// The same sky on every redraw. Only the brightness and size of stars change.
namespace Welcome {
inline float Twinkle(ULONGLONG elapsed,unsigned index,float radius) {
    // Keep the smallest points lively. The large four-point stars vary less.
    const float strength=1-.64f*std::clamp((radius-.95f)/.61f,0.f,1.f);
    return .5f+(Appearance::StarPulse(elapsed,index)-.5f)*strength;
}

inline void Panorama(ID2D1RenderTarget* canvas,ID2D1Factory* factory,ID2D1SolidColorBrush* ink,
                     D2D1_SIZE_F size,const Appearance::Style& style,ULONGLONG elapsed,float mountainLift=0) {
    using namespace D2D1;
    using Microsoft::WRL::ComPtr;
    if (!factory || !canvas || !ink || size.width<=0 || size.height<=0) return;
    const auto color=style.edge ? Appearance::Mix(style.accent,0xffffff,60) : style.accent;
    const auto tint=[&](unsigned amount) { return Appearance::Mix(0x141414,color,amount); };
    const float sx=size.width/1200, sy=size.height/700;
    const auto area=RectF(0,0,size.width,size.height);
    auto wash=[&](float y,float rx,float ry,std::initializer_list<D2D1_GRADIENT_STOP> stops) {
        ComPtr<ID2D1GradientStopCollection> shades;
        ComPtr<ID2D1RadialGradientBrush> brush;
        if (SUCCEEDED(canvas->CreateGradientStopCollection(stops.begin(),(UINT)stops.size(),&shades)) &&
            SUCCEEDED(canvas->CreateRadialGradientBrush(RadialGradientBrushProperties(
                Point2F(size.width*.5f,y),Point2F(),rx,ry),shades.Get(),&brush)))
            canvas->FillRectangle(area,brush.Get());
    };
    wash(511*sy,864*sx,504*sy,{{0,ColorF(tint(37))},{.46f,ColorF(tint(15))},{1,ColorF(0x141417)}});
    unsigned seed=17;
    auto random=[&] { seed=1664525u*seed+1013904223u; return (seed>>8)/16777216.f; };
    const auto starlight=Appearance::Mix(color,0xffe6d3,61);
    for (int i=0;i<196;++i) {
        const float x=random()*size.width,y=random()*(430*sy),f=random(),opacity=.18f+.69f*random();
        if (std::abs(x-size.width*.5f)<188 && y>size.height*.5f-161) continue;
        const bool point=i%17!=0;
        const float radius=point ? .42f+f*f*f*1.14f : 4.5f;
        const float light=Twinkle(elapsed,i,radius);
        const float alpha=(.2f+.8f*light)*(point ? .34f+.75f*opacity : 1.f);
        ink->SetColor(ColorF(Appearance::Mix(starlight,0xffffff,(unsigned)std::lround(34*light*light)),alpha));
        if (point) {
            const float r=radius*(.75f+.62f*light);
            canvas->FillEllipse(Ellipse(Point2F(x,y),r,r),ink);
        } else {
            const float s=.64f+.9f*light;
            canvas->FillEllipse(Ellipse(Point2F(x,y),s,s),ink);
            canvas->DrawLine(Point2F(x-3.6f*s,y),Point2F(x+3.6f*s,y),ink,s);
            canvas->DrawLine(Point2F(x,y-4.5f*s),Point2F(x,y+4.5f*s),ink,s);
        }
    }

    // Coordinates in a 1200 x 700 artboard. Keep the edges one DIP wide,
    // including on wide monitors. Negative depths are sunlit rock faces.
    auto ridge=[&](std::initializer_list<D2D1_POINT_2F> pts,int depth,float opacity) {
        ComPtr<ID2D1PathGeometry> path;
        ComPtr<ID2D1GeometrySink> sink;
        if (FAILED(factory->CreatePathGeometry(&path)) || FAILED(path->Open(&sink))) return;
        // The music list moves the ridgeline while the sky and stars stay put.
        auto at=[&](D2D1_POINT_2F v) { return Point2F(v.x*sx,v.y*sy-(v.y<700?mountainLift:0)); };
        sink->BeginFigure(at(*pts.begin()),D2D1_FIGURE_BEGIN_FILLED);
        for (auto v=pts.begin()+1;v!=pts.end();++v) sink->AddLine(at(*v));
        sink->EndFigure(D2D1_FIGURE_END_CLOSED);
        if (FAILED(sink->Close())) return;
        ink->SetColor(depth<0 ? ColorF(color,opacity) : ColorF(tint(depth)));
        canvas->FillGeometry(path.Get(),ink);
        if (depth>=0) {
            ink->SetColor(ColorF(color,opacity));
            canvas->DrawGeometry(path.Get(),ink,1);
        }
    };
    ridge({{-2,356},{35,338},{65,346},{114,311},{147,337},{184,329},{208,338},{264,299},{278,309},
           {291,305},{342,352},{366,347},{413,382},{448,389},{463,407},{509,429},{570,455},{618,458},
           {679,439},{737,412},{752,415},{808,383},{849,366},{899,327},{915,331},{969,282},{987,299},
           {1001,297},{1033,325},{1072,346},{1118,321},{1144,338},{1162,333},{1202,355},{1202,702},{-2,702}},20,.23f);
    ridge({{-2,336},{37,367},{61,371},{98,400},{148,375},{175,368},{212,354},{264,379},{291,371},
           {336,402},{350,400},{379,426},{419,438},{449,460},{491,470},{517,486},{599,502},{648,491},
           {698,477},{715,482},{773,447},{810,431},{826,414},{856,410},{898,380},{929,370},{951,351},
           {982,374},{1005,371},{1058,344},{1072,346},{1131,304},{1166,337},{1202,318},{1202,702},{-2,702}},13,.39f);
    ridge({{-2,396},{21,401},{63,359},{76,360},{130,315},{157,285},{185,311},{205,317},{238,348},
           {260,357},{284,390},{305,386},{347,422},{369,425},{414,462},{426,459},{459,482},{516,498},
           {559,521},{631,533},{718,513},{751,492},{769,494},{806,463},{836,454},{883,419},{906,416},
           {947,388},{967,384},{990,356},{1003,358},{1053,309},{1073,321},{1081,319},{1118,354},{1133,356},
           {1164,390},{1202,366},{1202,702},{-2,702}},7,.58f);
    ridge({{157,285},{185,311},{205,317},{238,348},{260,357},{284,390},{245,364},{228,361},{182,325},
           {169,312},{177,342},{148,317}},-1,.24f);
    ridge({{182,325},{215,372},{209,359},{249,393},{273,408},{245,364},{228,361}},-1,.1f);
    ridge({{305,386},{347,422},{369,425},{414,462},{382,448},{355,432},{338,431}},-1,.16f);
    ridge({{1053,309},{1003,358},{990,356},{967,384},{947,388},{906,416},{968,401},{1005,371},{1022,365},
           {1045,339},{1039,359},{1061,337}},-1,.24f);
    ridge({{1022,365},{1005,371},{968,401},{941,421},{984,407},{1016,390},{1006,390}},-1,.1f);
    ridge({{-2,426},{49,420},{73,431},{104,427},{138,446},{155,444},{218,459},{237,473},{291,465},
           {361,496},{376,493},{436,523},{524,543},{555,561},{603,563},{644,553},{688,557},{731,548},
           {784,524},{810,525},{849,500},{903,498},{967,477},{985,480},{1053,450},{1071,456},{1111,440},
           {1157,432},{1202,394},{1202,702},{-2,702}},3,.29f);
    ridge({{-2,498},{64,507},{132,534},{209,541},{261,565},{302,564},{384,587},{482,590},{533,603},
           {618,602},{762,580},{808,580},{874,556},{906,561},{935,544},{999,539},{1064,508},{1095,509},
           {1202,468},{1202,702},{-2,702}},0,.15f);
    wash(378*sy,(std::max)(432*sx,323.f),(std::max)(252*sy,238.f),
         {{0,ColorF(0x151415,.94f)},{.58f,ColorF(0x151415,.73f)},{1,ColorF(0x151415,0.f)}});
}
} // namespace Welcome
