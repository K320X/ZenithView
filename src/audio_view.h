#pragma once

#include "ui_draw.h"
#include "welcome.h"
#include "audio_queue.h"
#include "audio_library.h"
#include "audio_record.h"
#include <dwrite.h>
#include <filesystem>
#include <string>

namespace AudioView {
inline std::wstring Channels(const std::wstring& label) {
    if (label==L"stereo") return L"Estéreo";
    if (label==L"mono") return L"Mono";
    return label;
}

inline std::wstring Format(const std::wstring& path,int64_t hz=0,const std::wstring& channels={}) {
    auto label=std::filesystem::path(path).extension().wstring();
    if (!label.empty()) label.erase(0,1);
    CharUpperBuffW(label.data(),(DWORD)label.size());
    if (hz>0) {
        std::wstring rate=std::to_wstring(hz/1000);
        auto fraction=std::to_wstring(1000+hz%1000).substr(1);
        while (!fraction.empty() && fraction.back()==L'0') fraction.pop_back();
        if (!fraction.empty()) rate+=L","+fraction;
        label+=L"   ·   "+rate+L" kHz";
    }
    if (!channels.empty()) label+=L"   ·   "+Channels(channels);
    return label;
}

struct Scene {
    using Point=D2D1_POINT_2F;
    static constexpr float Row=36.f;
    static constexpr double Period=189./31;
    ListMotion motion;
    Library library;
    RecordArt vinyl;
    void ResetDrawing(){vinyl={};library.ResetBitmaps();}
    static constexpr float Head=37,Controls=66;
    float scroll=0,width=0,height=0,top=0,first=0,bottom=0,cx=0,cy=0,radius=0;
    float hero=0,capacity=0,closeY=0,titleY=0,titleLeft=0,titleSize=0;
    int hover=-1,press=-1,drop=-1;
    bool grabbing=false,showStars=true,showWaves=true;
    bool wasRunning=false;
    double needle=0;
    static constexpr int Close=-2,Disc=-3,Surface=-4,ScrollThumb=-5,ScrollTrack=-6;
    // Leave the outer six DIPs to the window resize grip. The invisible
    // part of the target extends inward, away from that grip.
    static constexpr float ScrollInset=6,ThumbWidth=6,ScrollTarget=12;
    float scrollStart=0,grabY=0;
    struct Scrollbar {float y=0,height=0,travel=0,range=0;};
    struct Wave {ULONGLONG born,fade;float alpha=0;};
    std::vector<Wave> waves;
    std::unordered_map<int,Microsoft::WRL::ComPtr<IDWriteTextFormat>> fonts;

    float Limit()const{return height-Controls;}
    bool SheetVisible()const{return top-hero<Limit() && motion.value>0;}
    void Measure(float w,float h){
        width=w;height=h;
        const float u=float(motion.value),v=1-u;
        // Slide the whole sheet, including the caption and its close button.
        // The clip ends ABOVE the player. The parked sheet starts below it.
        const float travel=(std::max)(0.f,Limit()-Head);
        hero=std::clamp(travel-142.f,52.f,100.f);
        const float columns=std::clamp(travel-213,29.f,37.f);
        // The 297-DIP minimum is 371 px at 125% (296.8 DIPs). Absorb
        // subpixel rounding in the 5-DIP bottom gap, not in the row count.
        const float spaceForRows=std::round(travel-hero-columns)-5;
        capacity=Row*std::floor((std::max)(0.f,spaceForRows)/Row);
        top=Head+hero+v*travel;
        closeY=top-hero*.5f;
        first=top+columns;
        bottom=(std::min)(first+capacity,Limit());
        const float arc=4*u*v;
        const float full=std::clamp(.125f*h,52.f,73.f);
        const float small=(std::min)(w<647?29.f:36.5f,hero*.5f-3);
        const float left=w<600?13.f:w<647?20.f:31.f;
        const float gap=w<600?10.f:w<647?12.f:19.f;
        const float title=std::clamp(.03f*w,22.f,28.f);
        const float space=h<365?15.f:20.f;
        const float middle=h*.5f-11.5f-(space+title*1.26f+20)*.5f;
        radius=full*v+small*u;
        cx=w*.5f*v+(left+small)*u-25.42f*arc;
        cy=middle*v+(Head+hero*.5f)*u-17.36f*arc;
        titleLeft=22*v+u*(left+2*small+gap)+15.58f*arc;
        titleY=(middle+full+space)*v+(Head+hero*.5f-21)*u+10.64f*arc;
        titleSize=title*v+(w<647?18:21)*u;
    }
    void Clamp(size_t count){
        scroll=std::clamp(scroll,0.f,(std::max)(0.f,Row*count-capacity));
    }
    Scrollbar Bar(size_t count)const{
        const float total=Row*count;
        if(capacity<=0||total<=capacity)return {};
        const float size=(std::max)(16.f,capacity*capacity/total);
        const float travel=capacity-size,range=total-capacity;
        return {first+scroll/range*travel,size,travel,range};
    }
    bool Scrolling()const{return press==ScrollThumb||press==ScrollTrack;}
    void BeginScroll(float y,size_t count){
        const auto bar=Bar(count);
        scrollStart=scroll;
        grabY=y-bar.y;
        if(press==ScrollTrack){
            scroll+=y<bar.y?-capacity:capacity;
            Clamp(count);
        }
    }
    void DragScroll(float y,size_t count){
        const auto bar=Bar(count);
        if(bar.travel>0)scroll=std::clamp((y-first-grabY)/bar.travel,0.f,1.f)*bar.range;
        else Clamp(count);
    }
    void Reveal(size_t count,size_t i){
        const float span=capacity;
        if(i*Row<scroll)scroll=i*Row;
        if((i+1)*Row>scroll+span)scroll=(i+1)*Row-span;
        Clamp(count);
    }
    int Hit(float x,float y,size_t n)const{
        if(motion.to&&y<Limit()&&x>=width-50&&x<width-12&&std::abs(y-closeY)<17)return Close;
        if(std::hypot(x-cx,y-cy)<=radius)return Disc;
        if(!motion.to||y>=Limit())return -1;
        if(y>=first&&y<bottom){
            if(x>=width-ScrollInset-ScrollTarget&&x<width-ScrollInset){
                const auto bar=Bar(n);
                if(bar.travel>0)return y>=bar.y&&y<bar.y+bar.height?ScrollThumb:ScrollTrack;
            }
            const int row=int((y-first+scroll)/Row);
            if(row>=0&&row<(int)n)return row;
        }
        if(y>=top&&motion.value>0)return Surface;
        return -1;
    }
    void Pulse(ULONGLONG now,bool running,double rate){
        if(!showWaves)waves.clear();
        running=running&&showWaves;
        if(!running&&wasRunning)for(auto& w:waves)if(!w.fade)w.fade=now;
        if(running&&(!wasRunning||waves.empty()||now-waves.back().born>=845/std::sqrt(std::clamp(rate,.5,2.))))waves.push_back({now,0});
        wasRunning=running;
        std::erase_if(waves,[=](const Wave& w){return now-w.born>=2560||(w.fade&&now-w.fade>=180);});
    }
    void Draw(ID2D1RenderTarget* c,ID2D1Factory* factory,IDWriteFactory* text,
        ID2D1SolidColorBrush* ink,const Appearance::Style& style,const std::vector<std::wstring>& files,
        size_t active,const std::wstring& title,const std::wstring& artist,double duration,
        double position,bool running,ULONGLONG now,double rate=1.) {
        using namespace D2D1;
        using Microsoft::WRL::ComPtr;
        const auto size=c->GetSize();const float w=size.width,h=size.height;
        c->Clear(ColorF(0x141414));if(h<155||w<200||active>=files.size())return;
        motion.Tick(now);Measure(w,h);Clamp(files.size());Pulse(now,running,rate);library.Update();
        const float u=float(motion.value),v=1-u;
        const unsigned accent=style.edge?Appearance::Mix(style.accent,0xffffff,55):style.accent;
        const unsigned light=Appearance::Mix(accent,0xffffff,33);
        const auto paint=[&](unsigned rgb,float opacity=1){ink->SetColor(ColorF(rgb,opacity));};
        auto stroke=[&](float x,float y,float a,float b,float weight=1.f){c->DrawLine(Point2F(x,y),Point2F(a,b),ink,weight);};
        auto fill=[&](D2D1_RECT_F r,unsigned rgb,float opacity=1.f,float curve=0.f){
            paint(rgb,opacity);if(curve)c->FillRoundedRectangle(RoundedRect(r,curve,curve),ink);else c->FillRectangle(r,ink);
        };
        auto line=[&](const std::wstring& s,float left,float right,float y,float tall,float px,unsigned rgb,
                      bool bold=false,int align=0,float centerMix=0.f) {
            if(s.empty()||right<=left)return;
            const int unit=int(std::round(px*4)),key=unit*2+bold;
            auto& font=fonts[key];
            if(!font){
                if(FAILED(text->CreateTextFormat(UiFontFamily(),nullptr,bold?DWRITE_FONT_WEIGHT_SEMI_BOLD:DWRITE_FONT_WEIGHT_NORMAL,
                    DWRITE_FONT_STYLE_NORMAL,DWRITE_FONT_STRETCH_NORMAL,float(unit)*.25f,L"",&font)))return;
                font->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
                font->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
                ComPtr<IDWriteInlineObject> dots;
                if(SUCCEEDED(text->CreateEllipsisTrimmingSign(font.Get(),&dots))){
                    DWRITE_TRIMMING trim{DWRITE_TRIMMING_GRANULARITY_CHARACTER,0,0};
                    font->SetTrimming(&trim,dots.Get());
                }
            }
            font->SetTextAlignment(align==1?DWRITE_TEXT_ALIGNMENT_TRAILING:DWRITE_TEXT_ALIGNMENT_LEADING);
            if(centerMix>0){
                ComPtr<IDWriteTextLayout> layout;DWRITE_TEXT_METRICS m{};
                if(SUCCEEDED(text->CreateTextLayout(s.data(),(UINT)s.size(),font.Get(),right-left,tall,&layout))&&
                    SUCCEEDED(layout->GetMetrics(&m)))left+=centerMix*(std::max)(0.f,right-left-m.width)*.5f;
            }
            paint(rgb);c->DrawTextW(s.data(),(UINT)s.size(),font.Get(),RectF(left,y,right,y+tall),ink,D2D1_DRAW_TEXT_OPTIONS_CLIP);
        };
        vinyl.Init(c);
        auto cover=[&](Track* track,float x,float y,float r,bool circle) {
            auto image=track&&track->bitmap?track->bitmap.Get():vinyl.sleeve.Get();
            if(!image)return false;
            const auto sz=image->GetSize();
            const auto scale=2*r/(std::min)(sz.width,sz.height);
            ComPtr<ID2D1BitmapBrush> brush;
            if(FAILED(c->CreateBitmapBrush(image,&brush)))return false;
            brush->SetTransform(Matrix3x2F::Scale(scale,scale)*Matrix3x2F::Translation(x-sz.width*scale*.5f,y-sz.height*scale*.5f));
            if(circle)c->FillEllipse(Ellipse(Point2F(x,y),r,r),brush.Get());
            else c->FillRoundedRectangle(RoundedRect(RectF(x-r,y-r,x+r,y+r),4,4),brush.Get());
            return true;
        };
        Welcome::Panorama(c,factory,ink,size,style,showStars?now:0,u*(.42f*h-80));
        auto current=library.Get(files[active],c,true);
        const auto center=Point2F(cx,cy);
        for(auto& wave:waves){
            float q=(now-wave.born)/2560.f;
            const float natural=(std::min)(1.f,q*12)*std::pow(1-q,1.52f);
            if(!wave.fade)wave.alpha=natural;
            const float a=wave.fade?(std::min)(wave.alpha,natural)*std::pow(1.f-(now-wave.fade)/180.f,2.f):natural;
            const float rad=radius*(1.015f+.818f*(1-std::pow(1-q,1.17f)));
            paint(accent,.076f*a);c->DrawEllipse(Ellipse(center,rad,rad),ink,4.5f);
            paint(Appearance::Mix(accent,0xfffcab,21),.69f*a);c->DrawEllipse(Ellipse(center,rad,rad),ink,1.05f);
        }
        vinyl.Draw(c,ink,center,radius,float(std::fmod(position/Period,1.)*360.),
                   [&](float label){cover(current,cx,cy,label,true);});
        const float l=titleLeft,r=w-22-u*(w<600?142.f:208.f);
        const float y=titleY;
        const auto& by=artist.empty()&&current?current->artist:artist;
        line(title,l,r,y+(by.empty()?u*10:0),titleSize*1.26f,titleSize,0xf7f6f5,true,0,v);
        line(by,l,r,y+titleSize*1.26f+2,18,14-u,0xdad2ce,false,0,v);
        if(!SheetVisible())return;
        c->PushAxisAlignedClip(RectF(0,Head,w,Limit()),D2D1_ANTIALIAS_MODE_ALIASED);
        if(w>=600)line(L"Lista de reproducción",w-230,w-64,closeY-23,24,15,0xf4f3f2,true,1);
        line(std::to_wstring(files.size())+(files.size()==1?L" canción":L" canciones"),
             w-225,w-64,closeY+(w>=600?1:-9),18,12,0xbab9bc,false,1);
        fill(RectF(w-47,closeY-15,w-17,closeY+15),0xffffff,hover==Close?.17f:.07f,7);
        paint(0xdddddf);stroke(w-37,closeY-5,w-27,closeY+5,1.4f);stroke(w-27,closeY-5,w-37,closeY+5,1.4f);
        fill(RectF(0,top,w,h),0x19191b);
        const bool performer=w>=472,album=w>730,type=w>=600;
        const float end=w-90,fmt=type?end-74:end,alb=album?fmt-(fmt-65)*.267f:fmt;
        const float art=performer?alb-(alb-65)*(album?.413f:.39f):alb;
        constexpr unsigned muted=0xaaaab1;
        line(L"#",20,42,top,29,12,muted);
        line(L"Título",54,art-5,top,29,12,muted);
        if(performer)line(L"Artista",art,alb-8,top,29,12,muted);
        if(album)line(L"Álbum",alb,fmt-7,top,29,12,muted);
        if(type)line(L"Formato",fmt,end-3,top,29,12,muted);
        paint(muted);const auto clock=Point2F(w-49,top+14);
        c->DrawEllipse(Ellipse(clock,5.6f,5.6f),ink,1.15f);stroke(clock.x,clock.y-3,clock.x,clock.y);stroke(clock.x,clock.y,clock.x+2.5f,clock.y+1);
        fill(RectF(10,first-2,w-10,first-1),0xffffff,.09f);
        c->PopAxisAlignedClip();
        if(bottom<=first)return;
        c->PushAxisAlignedClip(RectF(0,first,w,bottom),D2D1_ANTIALIAS_MODE_ALIASED);
        const auto bar=Bar(files.size());
        const float rowRight=w-(bar.travel>0?ScrollInset+ThumbWidth+4:9);
        const auto start=size_t(scroll/Row);
        for(size_t i=start;i<files.size();++i){
            const float y=first+Row*i-scroll;
            if(y>=bottom)break;
            const bool selected=i==active,over=hover==int(i);
            const auto& file=files[i];
            auto meta=library.Get(file,c);
            const std::filesystem::path path(file);
            const float mid=y+Row*.5f;
            if(selected||over)fill(RectF(9,y+1,rowRight,y+Row-1),selected?accent:0xffffff,selected?(over?.21f:.125f):.065f,6);
            const unsigned fg=selected?light:0xeeeeef;
            if(selected){
                fill(RectF(9,y+7,12,y+Row-7),accent,1,1.5f);
                paint(accent);
                for(int k=0;k<3;++k){
                    const float high=running?3+10*float(.5+.5*std::sin(now*.009+k*2)):k==1?11.f:5.f;
                    fill(RectF(20+5.f*k,mid-high*.5f,23+5.f*k,mid+high*.5f),accent,1,1.2f);
                }
            }else line(std::to_wstring(i+1),10,34,y,Row,12,muted,false,1);
            cover(meta,58,mid,13,false);
            const std::wstring name=selected?title:meta&&!meta->title.empty()?meta->title:path.stem().wstring();
            const std::wstring who=selected?by:meta?meta->artist:L"";
            const bool stacked=!performer&&!who.empty();
            line(name,81,art-8,y+(stacked?1:0),stacked?18:Row,13,fg,selected);
            if(stacked)line(who,81,art-8,y+18,15,11,muted);
            if(performer)line(who,art,alb-8,y,Row,12,0xcccbd0);
            if(album&&meta)line(meta->album,alb,fmt-8,y,Row,12,muted);
            if(type)line(Format(file),fmt,end-3,y,Row,11,muted);
            const int sec=int(selected&&duration>0?duration:meta?meta->seconds:0);
            line(sec>0?std::to_wstring(sec/60)+L":"+(sec%60<10?L"0":L"")+std::to_wstring(sec%60):L"—",end,w-40,y,Row,12,selected?light:muted,false,1);
            if(over)for(float x:{w-26,w-22})for(float d:{-4.f,0.f,4.f}){
                paint(0xbdbdc4);c->FillEllipse(Ellipse(Point2F(x,mid+d),1,1),ink);
            }
            if(drop==int(i)&&press!=drop)fill(RectF(12,y+(press<drop?Row-2:0),rowRight-3,y+(press<drop?Row:2)),accent);
        }
        if(bar.travel>0){
            const float right=w-ScrollInset;
            fill(RectF(right-ThumbWidth,bar.y,right,bar.y+bar.height),0xffffff,
                press==ScrollThumb?.52f:hover==ScrollThumb?.39f:.24f,ThumbWidth*.5f);
        }
        c->PopAxisAlignedClip();
    }
};
} // namespace AudioView
