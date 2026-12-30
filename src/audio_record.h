#pragma once
#include <d2d1.h>
#include <wrl/client.h>
#include <algorithm>
#include <cmath>
#include <vector>

namespace AudioView {
// The original design has TWO specular layers. Only the cuts and the
// label turn. Light from above stays fixed relative to the viewer.
struct RecordArt {
    template<class T>using Ptr=Microsoft::WRL::ComPtr<T>;
    using Point=D2D1_POINT_2F;
    Ptr<ID2D1Bitmap> cut,light,sleeve;
    Ptr<ID2D1RadialGradientBrush> grooves,halo;
    struct Stop {float angle;unsigned rgba;};

    // Direct2D 1.0 has no conic brush. Precompute the small, premultiplied
    // texture once per render target. Interpolate transparent stops in
    // premultiplied space to preserve the warm colour of the reflections.
    static void Conic(ID2D1RenderTarget* c,Ptr<ID2D1Bitmap>& dst,float origin,
                      std::initializer_list<Stop> stops,bool fixed){
        using namespace D2D1;
        constexpr int n=256;
        std::vector<unsigned> pixels(n*n);
        for(int y=0;y<n;y++)for(int x=0;x<n;x++){
            const float dx=(x+.5f)*2/n-1,dy=(y+.5f)*2/n-1;
            const float r=std::sqrt(dx*dx+dy*dy);
            if(r>=1||r<.33f)continue;
            float a=std::atan2(dx,-dy)*57.29578f-origin;
            if(a<0)a+=360;
            auto next=stops.begin()+1;
            while(next+1!=stops.end()&&a>next->angle)++next;
            const auto& p=next[-1];const auto& q=*next;
            const float t=(a-p.angle)/(q.angle-p.angle);
            float mask=std::clamp((1-r)/.05f,0.f,1.f);
            if(fixed)mask*=.8f*std::clamp((r-.35f)/.07f,0.f,1.f);
            const float l=mask*(1-t)*(p.rgba&255),h=mask*t*(q.rgba&255);
            auto channel=[&](int bit){return unsigned((l*((p.rgba>>bit)&255)+h*((q.rgba>>bit)&255))/255+.5f);};
            pixels[y*n+x]=(unsigned(l+h+.5f)<<24)|(channel(24)<<16)|(channel(16)<<8)|channel(8);
        }
        auto props=BitmapProperties(PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM,D2D1_ALPHA_MODE_PREMULTIPLIED),96,96);
        c->CreateBitmap(SizeU(n,n),pixels.data(),4*n,props,&dst);
    }

    static void Radial(ID2D1RenderTarget* c,Ptr<ID2D1RadialGradientBrush>& dst,
                       const std::vector<D2D1_GRADIENT_STOP>& stops){
        using namespace D2D1;
        Ptr<ID2D1GradientStopCollection> shades;
        if(SUCCEEDED(c->CreateGradientStopCollection(stops.data(),(UINT)stops.size(),&shades)))
            c->CreateRadialGradientBrush(RadialGradientBrushProperties(Point2F(),Point2F(),1,1),shades.Get(),&dst);
    }
    void Init(ID2D1RenderTarget* c){
        using namespace D2D1;
        if(!cut)Conic(c,cut,25,{{0,0x00000022},{26,0},{31,0x8873671f},{60,0},{100,0x00000033},{135,0},
            {152,0x98776527},{162,0},{188,0x00000022},{263,0},{278,0xffffff0b},{360,0x00000022}},false);
        if(!light)Conic(c,light,17,{{0,0},{32,0xfff1d726},{45,0xfff7ed0f},{65,0},{115,0},
            {140,0xffd69b12},{164,0},{180,0},{212,0xffecd624},{245,0},{287,0},{306,0xffdda215},{328,0},{360,0}},true);
        if(!grooves){
            std::vector<D2D1_GRADIENT_STOP> stops;
            for(int i=0;i<21;++i){
                const float f=i*.0465f;
                stops.insert(stops.end(),{{f,ColorF(0x101012)},{f+.016f,ColorF(0x19191b)},
                    {f+.0265f,ColorF(0x303033)},{f+.038f,ColorF(0x161618)}});
            }
            stops.insert(stops.end(),{{.975f,ColorF(0x161618)},{.988f,ColorF(0x1a191a)},{1,ColorF(0x111113)}});
            Radial(c,grooves,stops);
        }
        if(!halo)Radial(c,halo,{{0,ColorF(0x000000,0.f)},{.52f,ColorF(0xff5526,.12f)},
            {.568f,ColorF(0xff5c2f,.32f)},{.605f,ColorF(0xff5c2f,.14f)},
            {.69f,ColorF(0xff4017,.06f)},{1,ColorF(0xff4017,0.f)}});
        if(!sleeve)Mountains(c);
    }

    // Render the small twilight illustration only once, then use the same
    // bitmap clipping and rotation as a real embedded album cover.
    void Mountains(ID2D1RenderTarget* c){
        using namespace D2D1;
        Ptr<ID2D1BitmapRenderTarget> t;
        // The illustration spans 15–48 DIPs. Filter its fine mountain lines
        // at icon resolution first so they do not sparkle as the disc turns.
        if(FAILED(c->CreateCompatibleRenderTarget(SizeF(200,200),SizeU(64,64),&t)))return;
        Ptr<ID2D1SolidColorBrush> brush;
        if(FAILED(t->CreateSolidColorBrush(ColorF(0xe1a581),&brush)))return;
        Ptr<ID2D1Factory> f;t->GetFactory(&f);
        t->BeginDraw();t->Clear(ColorF(0x251b1b));
        Ptr<ID2D1RadialGradientBrush> sky;
        Radial(t.Get(),sky,{{0,ColorF(0xaa5134)},{.4f,ColorF(0x683424)},{1,ColorF(0x251b1b)}});
        if(sky){
            sky->SetCenter(Point2F(124,94));sky->SetRadiusX(122);sky->SetRadiusY(122);
            t->FillRectangle(RectF(0,0,200,200),sky.Get());
        }
        for(const auto pt:{Point2F(55,44),Point2F(84,26),Point2F(92,61)})
            t->FillEllipse(Ellipse(pt,1.8f,1.8f),brush.Get());
        Ptr<ID2D1GradientStopCollection> stops;
        Ptr<ID2D1LinearGradientBrush> sun;
        D2D1_GRADIENT_STOP shades[]={{0,ColorF(0xffb074,.84f)},{1,ColorF(0xd56d45,.84f)}};
        if(SUCCEEDED(t->CreateGradientStopCollection(shades,2,&stops))&&SUCCEEDED(t->CreateLinearGradientBrush(
            LinearGradientBrushProperties(Point2F(134,57),Point2F(134,91)),stops.Get(),&sun)))
            t->FillEllipse(Ellipse(Point2F(134,74),17,17),sun.Get());
        auto ridge=[&](unsigned base,unsigned edge,std::initializer_list<Point> points){
            Ptr<ID2D1PathGeometry> path;
            Ptr<ID2D1GeometrySink> pen;
            if(FAILED(f->CreatePathGeometry(&path))||FAILED(path->Open(&pen)))return;
            pen->BeginFigure(*points.begin(),D2D1_FIGURE_BEGIN_FILLED);
            pen->AddLines(points.begin()+1,(UINT)points.size()-1);
            if(edge){pen->AddLine(Point2F(204,205));pen->AddLine(Point2F(-4,205));}
            pen->EndFigure(D2D1_FIGURE_END_CLOSED);
            if(FAILED(pen->Close()))return;
            brush->SetColor(ColorF(base));t->FillGeometry(path.Get(),brush.Get());
            if(edge){brush->SetColor(ColorF(edge));t->DrawGeometry(path.Get(),brush.Get(),2.6f);}
        };
        ridge(0x603121,0x9e5033,{{-4,78},{17,89},{41,61},{54,72},{69,67},{104,97},{120,91},{137,100},{159,83},{169,89},{204,69}});
        ridge(0x3c211b,0xce6336,{{-4,114},{17,102},{28,103},{56,76},{74,93},{81,94},{95,108},{108,111},{124,120},{149,108},{173,84},{183,94},{202,86}});
        ridge(0x984326,0,{{56,76},{74,93},{81,94},{95,108},{73,100},{60,89},{65,101},{51,90}});
        ridge(0x984326,0,{{173,84},{177,97},{169,103},{171,97},{149,108}});
        ridge(0x251a19,0x8c3d26,{{-3,116},{19,120},{37,116},{52,128},{65,125},{110,144},{134,139},{156,126},{165,129},{203,112}});
        ridge(0x181719,0x67301f,{{-2,144},{23,141},{60,151},{71,148},{110,165},{142,151},{161,154},{202,138}});
        if(SUCCEEDED(t->EndDraw()))t->GetBitmap(&sleeve);
    }

    template<class Label>
    void Draw(ID2D1RenderTarget* c,ID2D1SolidColorBrush* ink,Point center,float r,float angle,Label drawLabel){
        using namespace D2D1;
        auto fill=[&](float radius,unsigned rgb,float a=1.f){
            ink->SetColor(ColorF(rgb,a));c->FillEllipse(Ellipse(center,radius,radius),ink);
        };
        auto ring=[&](float radius,float width,unsigned rgb,float a){
            ink->SetColor(ColorF(rgb,a));c->DrawEllipse(Ellipse(center,radius,radius),ink,width);
        };
        auto radial=[&](ID2D1RadialGradientBrush* brush,float radius){
            if(!brush)return;
            brush->SetCenter(center);brush->SetRadiusX(radius);brush->SetRadiusY(radius);
            c->FillEllipse(Ellipse(center,radius,radius),brush);
        };
        auto layer=[&](ID2D1Bitmap* bitmap,float k){
            if(bitmap)c->DrawBitmap(bitmap,RectF(center.x-k,center.y-k,center.x+k,center.y+k));
        };
        const float rotor=.96f*r;
        radial(halo.Get(),1.76f*r);
        fill(r-.6f,0x111113);
        ring(r-.85f,1.35f,0xa94b2b,.29f);
        radial(grooves.Get(),rotor);
        for(int i=2;i<7;++i)ring(rotor*(i*.136f+.13f),rotor*.012f,0x040404,.48f);
        D2D1_MATRIX_3X2_F saved{};c->GetTransform(&saved);
        c->SetTransform(Matrix3x2F::Rotation(angle,center)*saved);
        layer(cut.Get(),rotor);
        ring(rotor*.41f+.5f,1,0x969696,.15f);
        ring(rotor*.41f-.5f,1,0x060607,.65f);
        drawLabel(.34f*rotor);
        c->SetTransform(saved);
        layer(light.Get(),.98f*r);
        const float pin=(std::max)(r*.028f,.7f);
        ink->SetColor(ColorF(0xffbc84,.35f));
        c->FillEllipse(Ellipse(Point2F(center.x,center.y+.6f),pin+.5f,pin+.5f),ink);
        fill(pin+.6f,0x160e0a,.84f);fill(pin,0x0b0a0a);
    }
};
} // namespace AudioView
