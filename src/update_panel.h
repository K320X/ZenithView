#pragma once
#include "video_mode.h"
#include "updates.h"
#include "installer.h"

namespace Updates {

// Both layers are children of the viewer, above either Direct2D or mpv.
// Keep the dimmer static and redraw just the small panel while visible.
class Panel {
    using Surface=pachiri_video::LayeredSurface;
    template<class T> using Ptr=Microsoft::WRL::ComPtr<T>;
    static constexpr float Width=360,Height=254,Pad=16;
    static constexpr auto Class=PACHIRI_APP_ID L"UpdatePanel";
    HWND owner_=nullptr,shade_=nullptr;
    Surface card_;
    ID2D1Factory* factory_=nullptr;
    Ptr<IDWriteTextFormat> heading_,body_,label_,pathFont_,reasonFont_;
    Appearance::Style style_;
    Channel channel_,background_,pending_;
    State backgroundState_=State::Checking;
    std::wstring pendingVersion_,step_,installError_;
    bool backgroundAuto_=false,pendingAuto_=false;
    bool noticePending_=false;
    ULONGLONG checkAfter_=0;
    long long openedAt_=0;
    bool setupRequested_=false,restartRequested_=false;
    State state_=State::Checking;
    std::wstring title_,detail_,action_,version_;
    ButtonPress<int> press_;
    float scale_=1;
    int hover_=0,focus_=1;
    bool keyboard_=false,motion_=true;
    ULONGLONG born_=0,entered_=0;
    UINT interval_=0;

    static float Unit(float value) { return std::clamp(value,0.f,1.f); }
    static float Reveal(float age) {
        float u=1-Unit((age-60)/370);
        return 1-u*u*u;
    }
    static float Shake(float age) {
        float u=Unit((age-325)/230);
        return 4.2f*std::sin(u*18.849556f)*(1-u);
    }
    bool Error() const {
        return state_==State::Failed || state_==State::Preference || state_==State::Recovery || state_==State::InstallError;
    }
    void Schedule() {
        if (!Active()) return;
        const bool moving=motion_ && !IsIconic(owner_);
        const UINT ms=moving ? (ViewerBar::Milliseconds()-entered_<700 || Busy() ? 15 : 33) : (Busy() ? 120 : 0);
        if (ms==interval_) return;
        interval_=ms;
        if (!ms) KillTimer(card_.hwnd,1);
        else if (!SetTimer(card_.hwnd,1,ms,nullptr)) {
            motion_=false;
            if (Busy()) Set(State::Failed);
        }
    }

    bool Busy() const {
        return state_==State::Checking || state_==State::Downloading || state_==State::Verifying;
    }
    bool Offer() const { return state_==State::Offer; }
    bool InstallChoice() const {
        return state_==State::Install || state_==State::Upgrade || state_==State::InstallError;
    }
    bool Choice() const { return Offer() || state_==State::Ready || InstallChoice(); }
    bool Success() const { return state_==State::Current || state_==State::Ready || state_==State::Installed; }
    const wchar_t* Secondary() const {
        return state_==State::Ready ? L"Al cerrar" : InstallChoice() ? L"Seguir probando" : L"Ahora no";
    }
    D2D1_RECT_F Button(int id) const {
        float mid=Width/2+(Choice() ? (id==1 ? 73.f : -73.f) : 0.f);
        return D2D1::RectF(mid-68,192,mid+68,229);
    }
    int Hit(LPARAM lp) const {
        if (state_==State::Installing) return 0;
        const float x=GET_X_LPARAM(lp)/scale_-Pad,y=GET_Y_LPARAM(lp)/scale_-Pad;
        return InButton(Button(1),x,y) ? 1 : (Choice() && InButton(Button(2),x,y) ? 2 : 0);
    }
    void Set(State next) {
        Cancel();
        state_=next;
        entered_=ViewerBar::Milliseconds();
        hover_=0; focus_=Choice() ? 2 : 1; keyboard_=Choice();
        action_=L"Aceptar";
        switch (state_) {
        case State::Checking:
            title_=L"Buscando actualizaciones";
            detail_=L"Versión instalada " PACHIRI_WIDE(PACHIRI_VERSION);
            action_=L"Cancelar"; break;
        case State::Current:
            title_=ZENITH_TITLE L" está al día";
            detail_=L"Versión " PACHIRI_WIDE(PACHIRI_VERSION); break;
        case State::Offer:
            title_=L"Nueva versión disponible";
            detail_=L"Versión "+version_+L". Podrás reiniciar ZenithView\nahora o instalarla al cerrar.";
            action_=L"Descargar"; break;
        case State::Downloading:
            title_=L"Descargando la actualización";
            detail_=L"Versión "+version_;
            action_=L"Ocultar"; break;
        case State::Verifying:
            title_=L"Verificando la actualización";
            detail_=L"Versión "+version_;
            action_=L"Ocultar"; break;
        case State::Ready:
            if (channel_.answer) {
                pending_.Take(channel_);
                pendingVersion_=version_;
                pendingAuto_=false;
            }
            title_=L"Actualización lista";
            detail_=L"Versión "+pendingVersion_+L". Al reiniciar ZenithView\nvolverás al archivo que estás viendo.";
            action_=L"Reiniciar ahora"; break;
        case State::Install:
        case State::Upgrade:
            title_=state_==State::Install ? L"Instalar " ZENITH_TITLE : L"Actualizar " ZENITH_TITLE;
            detail_=state_==State::Install ? L"Se añadirá al menú Inicio de tu cuenta." : L"Se conservarán tus preferencias.";
            action_=state_==State::Install ? L"Instalar" : L"Actualizar"; break;
        case State::Installing:
            title_=L"Instalando " ZENITH_TITLE;
            step_=L"Copiando los archivos…";
            detail_.clear(); action_.clear(); break;
        case State::Installed:
            title_=ZENITH_TITLE L" está instalado";
            detail_=L"Ya está en el menú Inicio.\nTus aplicaciones predeterminadas siguen igual.";
            action_=L"Continuar"; break;
        case State::InstallError:
            title_=L"No se pudo instalar";
            detail_=installError_.empty() ? L"Comprueba los permisos y el espacio disponible." : installError_;
            action_=L"Reintentar"; break;
        case State::Busy:
            title_=L"Actualizador en uso";
            detail_=L"Hay otra comprobación o una actualización\npendiente de instalar al cerrar el visor."; break;
        case State::Trial:
            title_=L"Edición de prueba";
            detail_=L"Esta edición de ZenithView se actualiza\nde forma manual."; break;
        case State::Preference:
            title_=L"No se guardó la preferencia";
            detail_=L"Comprueba los permisos de la carpeta\nde configuración de ZenithView."; break;
        case State::Recovery:
            title_=L"No se completó la instalación";
            detail_=L"Copia anterior junto al visor, en\n"+version_+L"\\previous"; break;
        case State::Failed:
            title_=L"No se pudo actualizar";
            detail_=L"Conservas la versión " PACHIRI_WIDE(PACHIRI_VERSION) L".\nInténtalo de nuevo más tarde."; break;
        }
        if (!Busy() && !Offer()) channel_.Close();
        std::wstring accessible=title_+L". "+(state_==State::Installing ? step_ : detail_);
        if (state_==State::Install || state_==State::Upgrade) accessible+=L" "+pachiri_setup::InstallDir();
        if (Choice()) accessible+=std::wstring(L". ")+Secondary();
        SetWindowTextW(card_.hwnd,(accessible+L". "+action_).c_str());
        NotifyWinEvent(EVENT_SYSTEM_ALERT,card_.hwnd,OBJID_CLIENT,CHILDID_SELF);
        Draw();
        Schedule();
    }
    void Choose(int id) {
        if (state_==State::Installing) return;
        if (id==1 && Offer()) Set(channel_.Approve() ? State::Downloading : State::Failed);
        else if (id==1 && state_==State::Ready && pending_.answer) {
            restartRequested_=PostMessageW(owner_,RestartViewer,0,0)!=FALSE;
        } else if (id==1 && InstallChoice()) {
            Close();
            setupRequested_=PostMessageW(owner_,ConfirmSetup,0,0)!=FALSE;
        } else if (id) Dismiss();
    }
    void Dismiss() {
        if (state_==State::Downloading || state_==State::Verifying) {
            background_.Take(channel_);
            backgroundState_=state_;
            backgroundAuto_=false;
            pendingVersion_=version_;
            if (!SetTimer(owner_,BackgroundTimer,160,nullptr)) background_.Close();
        }
        Close();
    }
    void Tick() {
        if (Busy()) {
            auto next=channel_.Poll(state_,version_);
            if (next!=state_) { Set(next); return; }
        }
        Schedule();
        if ((motion_ || state_==State::Downloading) && !IsIconic(owner_)) Draw();
    }
    static LRESULT CALLBACK Proc(HWND h,UINT m,WPARAM w,LPARAM l) {
        auto p=(Panel*)GetWindowLongPtrW(h,GWLP_USERDATA);
        if (m==WM_NCCREATE) {
            p=(Panel*)((CREATESTRUCTW*)l)->lpCreateParams;
            SetWindowLongPtrW(h,GWLP_USERDATA,(LONG_PTR)p);
        }
        if (m==WM_SETCURSOR) {
            POINT pt{}; GetCursorPos(&pt); ScreenToClient(h,&pt);
            SetCursor(LoadCursorW(nullptr,p && p->Hit(MAKELPARAM(pt.x,pt.y)) ? IDC_HAND : IDC_ARROW));
            return TRUE;
        }
        if (m==WM_CONTEXTMENU || m==WM_MOUSEWHEEL || m==WM_MOUSEHWHEEL) return 0;
        if (!p) return DefWindowProcW(h,m,w,l); // dimmer
        switch (m) {
        case WM_TIMER: p->Tick(); return 0;
        case WM_LBUTTONDOWN: {
            const int id=p->Hit(l);
            if (id) {
                p->keyboard_=false;
                p->hover_=id;
                p->press_.Begin(h,id);
                p->Draw();
            }
            return 0;
        }
        case WM_LBUTTONUP: {
            const int id=p->Hit(l);
            if (p->press_.Finish(h,id)) p->Choose(id);
            else p->Draw();
            return 0;
        }
        case WM_CAPTURECHANGED: p->press_.CaptureChanged(h); p->Draw(); return 0;
        case WM_CANCELMODE: p->Cancel(); return 0;
        case WM_MOUSEMOVE: {
            TRACKMOUSEEVENT track{sizeof(track),TME_LEAVE,h,0};
            TrackMouseEvent(&track);
            const int id=p->Hit(l);
            if (id!=p->hover_) { p->hover_=id; p->Draw(); }
            return 0;
        }
        case WM_MOUSELEAVE: p->hover_=0; p->Draw(); return 0;
        }
        return DefWindowProcW(h,m,w,l);
    }

    // The sun over two ridges echoes ZenithView's icon. All of the artwork is
    // drawn in DIPs, with the selected accent as the light source.
    void Landscape(ID2D1RenderTarget* t,ID2D1SolidColorBrush* b,ULONGLONG now) {
        using namespace D2D1;
        // The sky keeps its own clock through a status change. Only the
        // symbol restarts. Draw the final pose if system animations are off.
        const auto elapsed=motion_ ? now-born_ : 2400ULL;
        const auto age=motion_ ? (float)std::min<ULONGLONG>(now-entered_,1000) : 1000.f;
        const auto color=style_.edge ? Appearance::Mix(style_.accent,0xffffff,60) : style_.accent;
        const auto c=Point2F(180,61);
        D2D1_GRADIENT_STOP stops[]={{0,ColorF(color,.34f)},{.46f,ColorF(color,.11f)},{1,ColorF(color,0)}};
        Ptr<ID2D1GradientStopCollection> shades;
        Ptr<ID2D1RadialGradientBrush> glow;
        if (SUCCEEDED(t->CreateGradientStopCollection(stops,3,&shades)) &&
            SUCCEEDED(t->CreateRadialGradientBrush(RadialGradientBrushProperties(Point2F(180,85),Point2F(),198,105),
                                                     shades.Get(),&glow)))
            t->FillRoundedRectangle(RoundedRect(RectF(1,1,359,118),15,15),glow.Get());

        for (unsigned delay:{240,1380,2520}) {
            if (elapsed<delay) break;
            const float q=((elapsed-delay)%3420)/3420.f,r=24+36*q;
            b->SetColor(ColorF(color,.36f*Unit(q*10)*std::pow(1-q,1.45f)));
            t->DrawEllipse(Ellipse(c,r,r),b,.92f);
        }
        constexpr D2D1_POINT_2F stars[]={{33,50},{91,40},{116,64},{140,27},{232,38},{259,22},
                                         {275,56},{324,33},{65,32},{236,58},{301,42}};
        for (unsigned i=0;i<std::size(stars);++i) {
            const auto p=stars[i];
            const float f=Appearance::StarPulse(elapsed,i);
            b->SetColor(ColorF(Appearance::Mix(color,0xffffff,(unsigned)std::lround(34*f*f)),.2f+.8f*f));
            const float r=.95f*(.75f+.62f*f);
            t->FillEllipse(Ellipse(p,r,r),b);
            if (i>=8) {
                const float s=.64f+.9f*f;
                UiIcons::Line(t,b,p.x-2.5f*s,p.y,p.x+2.5f*s,p.y,.9f*s);
                UiIcons::Line(t,b,p.x,p.y-3.2f*s,p.x,p.y+3.2f*s,.9f*s);
            }
        }
        auto ridge=[&](std::initializer_list<D2D1_POINT_2F> points,unsigned tint,float edge) {
            Ptr<ID2D1PathGeometry> path;
            Ptr<ID2D1GeometrySink> sink;
            if (FAILED(factory_->CreatePathGeometry(&path)) || FAILED(path->Open(&sink))) return;
            sink->BeginFigure(Point2F(0,122),D2D1_FIGURE_BEGIN_FILLED);
            sink->AddLines(points.begin(),(UINT)points.size());
            sink->AddLine(Point2F(360,122));
            sink->EndFigure(D2D1_FIGURE_END_CLOSED);
            if (FAILED(sink->Close())) return;
            b->SetColor(ColorF(Appearance::Mix(0x1c1c1c,color,tint)));
            t->FillGeometry(path.Get(),b);
            b->SetColor(ColorF(color,edge));
            auto prev=*points.begin();
            for (auto q:points) { t->DrawLine(prev,q,b,1); prev=q; }
        };
        ridge({{0,63},{24,69},{46,75},{69,68},{89,56},{100,68},{107,67},{128,81},{134,79},
               {151,89},{169,92},{186,100},{219,86},{231,84},{253,66},{260,70},{281,54},
               {297,68},{320,72},{346,63},{360,66}},21,.34f);
        ridge({{0,66},{20,76},{36,70},{62,50},{79,64},{86,66},{95,77},{100,76},{118,87},
               {135,86},{164,99},{185,105},{212,98},{224,92},{235,94},{262,79},{272,80},{290,67},
               {299,64},{312,54},{325,63},{329,62},{346,75},{360,69}},8,.50f);
        // The two faces that catch the light are turned towards the sun.
        auto face=[&](std::initializer_list<D2D1_POINT_2F> pts) {
            Ptr<ID2D1PathGeometry> path;
            Ptr<ID2D1GeometrySink> sink;
            if (FAILED(factory_->CreatePathGeometry(&path)) || FAILED(path->Open(&sink))) return;
            sink->BeginFigure(*pts.begin(),D2D1_FIGURE_BEGIN_FILLED);
            sink->AddLines(pts.begin()+1,(UINT)pts.size()-1);
            sink->EndFigure(D2D1_FIGURE_END_CLOSED);
            if (FAILED(sink->Close())) return;
            b->SetColor(ColorF(color,.19f)); t->FillGeometry(path.Get(),b);
        };
        face({{62,50},{79,64},{86,66},{95,77},{113,87},{85,79},{70,67},{72,75},{59,64}});
        face({{312,54},{299,64},{290,67},{272,80},{283,78},{271,86},{304,72},{299,71}});
        ridge({{0,85},{16,83},{39,87},{46,86},{65,93},{80,93},{103,99},{121,100},{140,107},
               {185,113},{221,108},{239,101},{256,100},{284,88},{300,91},{321,82},{342,83},{360,77}},0,.16f);
        const auto scale=Reveal(age);
        if (scale<=0) return;
        D2D1_MATRIX_3X2_F saved;
        t->GetTransform(&saved);
        t->SetTransform(Matrix3x2F::Scale(scale,scale,c) *
                        Matrix3x2F::Translation(Error() ? Shake(age) : 0,0) * saved);
        if (Busy() || state_==State::Installing) {
            b->SetColor(ColorF(color,.24f)); t->DrawEllipse(Ellipse(c,23,23),b,3);
            b->SetColor(ColorF(color));
            const float a=(elapsed%1000)*.0062831853f;
            auto at=[&](float angle){ return Point2F(c.x+23*std::cos(angle),c.y+23*std::sin(angle)); };
            Ptr<ID2D1PathGeometry> arc;
            Ptr<ID2D1GeometrySink> sink;
            if (SUCCEEDED(factory_->CreatePathGeometry(&arc)) && SUCCEEDED(arc->Open(&sink))) {
                sink->BeginFigure(at(a),D2D1_FIGURE_BEGIN_HOLLOW);
                sink->AddArc(ArcSegment(at(a+2.4f),SizeF(23,23),0,D2D1_SWEEP_DIRECTION_CLOCKWISE,D2D1_ARC_SIZE_SMALL));
                sink->EndFigure(D2D1_FIGURE_END_OPEN);
                if (SUCCEEDED(sink->Close())) t->DrawGeometry(arc.Get(),b,3);
                for (auto v:{a,a+2.4f}) t->FillEllipse(Ellipse(at(v),1.5f,1.5f),b);
            }
            t->SetTransform(saved);
            return;
        }
        b->SetColor(ColorF(color)); t->FillEllipse(Ellipse(c,24,24),b);
        b->SetColor(ColorF(Appearance::Ink(color)));
        const float u=Unit((age-260)/390);
        const auto ease=[](float v) { return 1-std::pow(1-Unit(v),1.5f); };
        auto stroke=[&](float x,float y,float a,float d,float start,float end) {
            const float f=Success() ?
                Unit((ease(u)-start)/(end-start)) : ease((u-start)/(end-start));
            if (!f) return;
            a=x+(a-x)*f; d=y+(d-y)*f;
            UiIcons::Line(t,b,x,y,a,d,3.2f);
            for (auto p:{Point2F(x,y),Point2F(a,d)}) t->FillEllipse(Ellipse(p,1.6f,1.6f),b);
        };
        if (Success()) {
            // One third of the check's length is the short downstroke.
            constexpr float turn=1.f/3;
            stroke(170,61,177,68,0,turn); stroke(177,68,191,54,turn,1);
        } else if (Offer() || state_==State::Install || state_==State::Upgrade) {
            stroke(180,50,180,67,0,.39f);
            stroke(180,67,172,59,.36f,.71f); stroke(180,67,188,59,.36f,.71f);
            stroke(171,72,189,72,.69f,1);
        } else {
            stroke(180,51,180,63,0,.67f); stroke(180,70,180,70,.8f,1);
        }
        t->SetTransform(saved);
    }

    void Draw(ULONGLONG now=ViewerBar::Milliseconds()) {
        using namespace D2D1;
        if (!Active() || !card_.Begin(factory_,(int)std::lround((Width+2*Pad)*scale_),
                (int)std::lround((Height+2*Pad)*scale_),96*scale_,1)) return;
        auto t=card_.rt.Get();
        auto b=card_.brush.Get();
        t->SetTransform(Matrix3x2F::Translation(Pad,Pad));
        for (int i=1;i<=12;++i) {
            b->SetColor(ColorF(0x000000,.042f-.0028f*i));
            t->FillRoundedRectangle(RoundedRect(RectF(-i,3-i,Width+i,Height+3+i),16+i,16+i),b);
        }
        auto box=RoundedRect(RectF(0,0,Width,Height),16,16);
        b->SetColor(ColorF(0x1c1c1c)); t->FillRoundedRectangle(box,b);
        Landscape(t,b,now);
        b->SetColor(ColorF(0xffffff,.16f)); t->DrawRoundedRectangle(box,b,1);
        auto text=[&](const std::wstring& s,auto font,D2D1_RECT_F bounds,unsigned rgb) {
            b->SetColor(ColorF(rgb));
            t->DrawText(s.c_str(),(UINT)s.size(),font,bounds,b);
        };
        const bool installing=state_==State::Installing;
        const bool destination=state_==State::Install || state_==State::Upgrade;
        const bool downloading=state_==State::Downloading || installing;
        const bool failure=state_==State::InstallError;
        const bool single=!downloading && !destination && !failure && detail_.find(L'\n')==std::wstring::npos;
        text(title_,heading_.Get(),RectF(6,115,Width-6,single ? 156 : installing ? 154 : failure ? 139 : 146),0xf7f7f7);
        if (downloading) {
            const float top=installing ? 160.f : 145.f;
            text(installing ? step_ : (channel_.progress.empty() ? detail_ : channel_.progress),body_.Get(),RectF(5,top,355,top+20),0xbcbcbc);
            const float y=installing ? 202.f : 174.f;
            b->SetColor(Palette::Active());
            t->FillRoundedRectangle(RoundedRect(RectF(64,y,296,y+3),1.5f,1.5f),b);
            const auto part=installing ? -1 : channel_.percent;
            const float x=part>=0 ? 64.f : 144.f-80.f*std::cos((motion_ ? (now-entered_)%1800 : 450)*.00349066f);
            b->SetColor(style_.edge ? Palette::PrimaryFill() : ColorF(style_.accent));
            t->FillRoundedRectangle(RoundedRect(RectF(x,y,x+(part<0 ? 72.f : 2.32f*part),y+3),1.5f,1.5f),b);
        } else if (failure) {
            text(detail_,reasonFont_.Get(),RectF(10,138,350,186),0xd2d2d2);
        } else if (destination) {
            text(detail_,body_.Get(),RectF(5,143,355,163),0xbcbcbc);
            text(pachiri_setup::InstallDir(),pathFont_.Get(),RectF(8,163,352,184),0xf0f0f0);
        } else text(detail_,body_.Get(),RectF(5,single ? 137 : 145,Width-5,183),0xbcbcbc);
        for (int id=1;!installing && id<=(Choice() ? 2 : 1);++id) {
            auto r=Button(id);
            auto btn=RoundedRect(r,8,8);
            unsigned bg=id==1 && !Busy() && !installing ? style_.accent : 0x343434;
            if (hover_==id && press_.CanHighlight(id))
                bg=Appearance::Mix(bg,Appearance::Ink(bg),press_.Pressed(id) ? 18 : 9);
            b->SetColor(ColorF(bg)); t->FillRoundedRectangle(btn,b);
            if (keyboard_ && focus_==id) {
                b->SetColor(Palette::PrimaryHover());
                t->DrawRoundedRectangle(RoundedRect(RectF(r.left-3,r.top-3,r.right+3,r.bottom+3),11,11),b,1.5f);
            } else if (Appearance::Contrast(bg,0x1c1c1c)<3) {
                b->SetColor(ColorF(0xffffff,id==1 && !Busy() ? .52f : .14f));
                t->DrawRoundedRectangle(btn,b,1.f);
            }
            text(id==1 ? action_ : Secondary(),label_.Get(),r,Appearance::Ink(bg));
        }
        card_.EndAndPresent();
    }

public:
    void OnStartup(HWND owner) {
        ShowRecoveryIfNeeded(owner);
#if !defined(PACHIRI_TEST_BUILD) && !defined(ZENITH_SMOKE_TESTS)
        // A quick look closes without starting a helper or a network request.
        openedAt_=std::time(nullptr);
        checkAfter_=GetTickCount64()+StartupDelayMs;
        SetTimer(owner,DailyTimer,StartupDelayMs,nullptr);
#endif
    }

    // Only the brief network transfer polls. A dormant viewer sets one
    // deadline for all the remaining time. Other windows share LastCheck.
    void Automatic(HWND owner) {
#if !defined(PACHIRI_TEST_BUILD) && !defined(ZENITH_SMOKE_TESTS)
        KillTimer(owner,DailyTimer);
        const auto ticks=GetTickCount64();
        if (ticks<checkAfter_) { // clock change or resume during startup
            SetTimer(owner,DailyTimer,UINT(checkAfter_-ticks),nullptr);
            return;
        }
        if (!Enabled()) {
            if (pendingAuto_) pending_.Close();
            if (backgroundAuto_) background_.Close();
            return;
        }
        auto now=std::time(nullptr);
        if (!pending_.answer && !background_.status && !Active() && ClaimCheck(now,false,openedAt_)) {
            backgroundState_=State::Checking;
            backgroundAuto_=true;
            pendingVersion_.clear();
            if (!Launch(background_,false) || !SetTimer(owner,BackgroundTimer,200,nullptr)) background_.Close();
        }
        const auto last=LastCheck();
        if (last>=openedAt_ || now<openedAt_) openedAt_=0;
        auto delay=Delay(last,now,openedAt_);
        SetTimer(owner,DailyTimer,delay ? delay : (pending_.answer ? 86400000 : 60000),nullptr);
#endif
    }
    // Automatic transfers never interrupt viewing. Only a download explicitly
    // started and then hidden by the user brings the manual panel back.
    void PollBackground(HWND owner,bool canShow) {
        if (background_.status) {
            backgroundState_=background_.Poll(backgroundState_,pendingVersion_);
            if (backgroundState_==State::Checking || backgroundState_==State::Downloading ||
                backgroundState_==State::Verifying) return;
            if (backgroundState_==State::Ready && (!backgroundAuto_ || Enabled())) {
                pendingAuto_=backgroundAuto_;
                pending_.Take(background_);
                noticePending_=!backgroundAuto_;
            } else background_.Close();
        }
        if (noticePending_ && pending_.answer && (Active() || !canShow)) {
            SetTimer(owner,BackgroundTimer,1000,nullptr);
            return;
        }
        KillTimer(owner,BackgroundTimer);
        if (std::exchange(noticePending_,false) && pending_.answer) Show(owner,State::Ready);
    }
    void Restart(const Resume& resume) {
        if (!std::exchange(restartRequested_,false) || !Active() || state_!=State::Ready || !pending_.answer) return;
        if (!pachiri_setup::OpenCopies(pachiri_setup::SelfExe()).empty()) {
            detail_=L"Cierra las otras ventanas de ZenithView\ny vuelve a pulsar «Reiniciar ahora».";
            Draw();
            return;
        }
        const bool sent=pending_.Restart(resume);
        pending_.Close();
        if (!sent) { Set(State::Failed); return; }
        Close();
        PostMessageW(owner_,WM_CLOSE,0,0);
    }
    bool TakeSetupRequest() { return std::exchange(setupRequested_,false); }
    void Progress(pachiri_setup::InstallStep step) {
        if (!Active() || state_!=State::Installing) return;
        step_=step==pachiri_setup::InstallStep::Files ? L"Copiando los archivos…" :
              step==pachiri_setup::InstallStep::Registry ? L"Añadiendo «Abrir con»…" : L"Creando el acceso de Inicio…";
        Draw();
    }
    void EndInstall(const std::wstring& reason={}) {
        installError_=reason;
        if (Active() && state_==State::Installing) Close();
    }
    bool Active() const { return card_.hwnd!=nullptr; }
    ~Panel() { Close(); }
    void Cancel() { press_.Cancel(); }
    void Close() {
        channel_.Close();
        if (!Active() && !shade_) return;
        Cancel();
        HWND child=card_.hwnd;
        if (child) KillTimer(child,1);
        interval_=0;
        card_.hwnd=nullptr;
        if (child) DestroyWindow(child);
        if (shade_) DestroyWindow(shade_);
        shade_=nullptr;
        card_.Release();
        if (IsWindow(owner_)) InvalidateRect(owner_,nullptr,FALSE);
    }
    void Key(WPARAM key,LPARAM flags) {
        if (state_==State::Installing || (flags & (1L<<30))) return;
        if (key==VK_ESCAPE) Dismiss();
        else if (key==VK_RETURN || key==VK_SPACE) Choose(focus_);
        else if (key==VK_TAB || key==VK_LEFT || key==VK_RIGHT) {
            focus_=Choice() ? 3-focus_ : 1;
            keyboard_=true;
            Draw();
        }
    }
    void Layout(float dpi) {
        if (!Active()) return;
        Schedule();
        RECT rc{};
        GetClientRect(owner_,&rc);
        if (!rc.right || !rc.bottom) return;
        scale_=std::min({dpi/96,rc.right/(Width+2*Pad),rc.bottom/(Height+2*Pad)});
        const int w=(int)std::lround((Width+2*Pad)*scale_),h=(int)std::lround((Height+2*Pad)*scale_);
        SetWindowPos(shade_,HWND_TOP,0,0,rc.right,rc.bottom,SWP_NOACTIVATE | SWP_SHOWWINDOW);
        SetWindowPos(card_.hwnd,HWND_TOP,(rc.right-w)/2,(rc.bottom-h)/2,w,h,SWP_NOACTIVATE | SWP_SHOWWINDOW);
        Draw();
    }
    bool Open(HWND owner,ID2D1Factory* factory,IDWriteFactory* write,float dpi,
              const Appearance::Style& style,State initial) {
        if (Active()) return true;
        owner_=owner;
        factory_=factory;
        style_=style;
        auto font=[&](Ptr<IDWriteTextFormat>& out,float size,DWRITE_FONT_WEIGHT weight) {
            if (out) return true;
            if (FAILED(write->CreateTextFormat(UiFontFamily(),nullptr,weight,DWRITE_FONT_STYLE_NORMAL,
                       DWRITE_FONT_STRETCH_NORMAL,size,L"es-ES",&out))) return false;
            out->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
            out->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
            return true;
        };
        if (!factory || !write || !font(pathFont_,13,DWRITE_FONT_WEIGHT_NORMAL) ||
            !font(reasonFont_,12,DWRITE_FONT_WEIGHT_NORMAL) ||
            !font(heading_,20,DWRITE_FONT_WEIGHT_SEMI_BOLD) ||
            !font(body_,14,DWRITE_FONT_WEIGHT_NORMAL) || !font(label_,14,DWRITE_FONT_WEIGHT_SEMI_BOLD)) return false;
        pathFont_->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
        DWRITE_TRIMMING trim{DWRITE_TRIMMING_GRANULARITY_CHARACTER,L'\\',1};
        Ptr<IDWriteInlineObject> dots;
        if (SUCCEEDED(write->CreateEllipsisTrimmingSign(pathFont_.Get(),&dots)))
            pathFont_->SetTrimming(&trim,dots.Get());
        DWRITE_TRIMMING end{DWRITE_TRIMMING_GRANULARITY_CHARACTER,0,0};
        reasonFont_->SetTrimming(&end,dots.Get());
        const auto inst=GetModuleHandleW(nullptr);
        WNDCLASSW cls{};
        cls.lpfnWndProc=Proc;
        cls.lpszClassName=Class;
        cls.hInstance=inst;
        cls.hbrBackground=(HBRUSH)GetStockObject(BLACK_BRUSH);
        if (!RegisterClassW(&cls) && GetLastError()!=ERROR_CLASS_ALREADY_EXISTS) return false;
        auto child=[&](Panel* self) {
            return CreateWindowExW(WS_EX_LAYERED | WS_EX_NOPARENTNOTIFY | WS_EX_NOACTIVATE,
                Class,L"",WS_CHILD | WS_CLIPSIBLINGS,0,0,0,0,owner_,nullptr,inst,self);
        };
        shade_=child(nullptr);
        card_.hwnd=child(this);
        if (!shade_ || !card_.hwnd || !SetLayeredWindowAttributes(shade_,0,146,LWA_ALPHA)) {
            Close();
            return false;
        }
        version_.clear();
        BOOL animation=TRUE;
        SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION,0,&animation,0);
        motion_=animation!=FALSE;
        born_=ViewerBar::Milliseconds();
        if (initial==State::Recovery) {
            wchar_t name[48]{};
            GetPrivateProfileStringW(L"Updates",L"LastFailure",L"",name,48,StateFile().c_str());
            version_=name;
            if (version_.size()!=40 || !version_.starts_with(L".update-") ||
                version_.find_first_not_of(L"0123456789abcdef",8)!=std::wstring::npos) initial=State::Failed;
            Write(L"LastFailure",nullptr);
        }
        if (pendingAuto_ && !Enabled()) pending_.Close();
        if (initial==State::Checking && pending_.answer) {
            noticePending_=false;
            initial=State::Ready;
        }
        if (initial==State::Checking && background_.status) initial=State::Busy;
        if (initial==State::Checking) {
            if (auto running=OpenMutexW(SYNCHRONIZE,FALSE,L"Local\\ZenithView-Update")) {
                CloseHandle(running);
                initial=State::Busy;
            } else if (!ClaimCheck(std::time(nullptr),true) || !Launch(channel_,true)) initial=State::Failed;
        }
        Set(initial);
        Layout(dpi);
        return true;
    }
#ifdef ZENITH_SMOKE_TESTS
    friend struct ::CaptionTests;
#endif
};
} // namespace Updates
