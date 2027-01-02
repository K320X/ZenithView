#pragma once
#include "photo_print.h"

namespace PhotoPrint {
// Extra fields on the viewer's card. No popup windows: dropdowns, preview,
// focus and press/release hit testing share the card's coordinate system.
class Controls {
    using Rect=D2D1_RECT_F;
    enum { Print=1, Cancel, PrinterList, PaperList, SizeList, Minus, Plus, Advanced, Vertical, Horizontal, Outside, First };
    ComPtr<ID2D1Bitmap> bitmap_;
    ID2D1RenderTarget* target_=nullptr;
    Job* job_=nullptr;
    int list_=0,first_=0,marked_=0,wheel_=0;
    static constexpr int Rows=5;
    static constexpr float Pitch=30;
    int Count(int id) const {
        return id==PrinterList ? (int)job_->printers.size() :
               id==PaperList ? (int)job_->printer.forms.size() : (int)std::size(Job::Sizes);
    }
    int Value(int id) const {
        return id==PrinterList ? job_->selected : id==PaperList ? job_->printer.selected : job_->limit;
    }
    std::wstring Label(int id,int item) const {
        if (item<0 || item>=Count(id)) return id==PrinterList ? L"Sin impresoras" : L"Predeterminado";
        return id==PrinterList ? job_->printers[item] : id==PaperList ? job_->printer.forms[item] : Job::Sizes[item];
    }
    bool Enabled(int id) const {
        if (job_->advanced || job_->Stopping()) return false;
        if (id==Cancel) return true;
        if (id==Print && !bitmap_) return false;
        if (job_->Busy()) return false;
        if (id==PrinterList) return Count(id)>0;
        if (!job_->Ready()) return false;
        if (id==PaperList) return Count(id)>0;
        if (id==Vertical || id==Horizontal) return job_->printer.canRotate;
        if (id==Minus) return job_->copies>1;
        if (id==Plus) return job_->copies<99;
        return true;
    }
    Rect ListBox() const {
        const auto anchor=Button(list_);
        const float h=std::min(Rows,Count(list_))*Pitch+8;
        const float y=std::clamp(anchor.bottom+h+8<Height ? anchor.bottom+4 : anchor.top-h-4,101.f,389.f-h);
        return {anchor.left,y,anchor.right,y+h};
    }
    void Reveal() {
        first_=std::clamp(first_,marked_-Rows+1,marked_);
        first_=std::clamp(first_,0,std::max(0,Count(list_)-Rows));
    }
public:
    static constexpr float Width=624,Height=454;
    void Attach(Job* job) {
        bitmap_.Reset();
        target_=nullptr;
        job_=job;
        list_=0;
    }
    static Rect Button(int id) {
        switch (id) {
        case Print: return {468,396,602,433};
        case Cancel: return {324,396,458,433};
        case Minus: return {482,342,518,374};
        case Plus: return {566,342,602,374};
        case Vertical: return {324,232,458,264};
        case Horizontal: return {468,232,602,264};
        case Advanced: return {22,396,217,433};
        default: {
            const float top=129+(id-PrinterList)*60+(id==SizeList ? 44 : 0);
            return {324,top,602,top+34};
        }}
    }
    int Hit(float x,float y) const {
        if (list_) {
            auto r=ListBox();
            if (InButton(r,x,y) && y>=r.top+4 && y<r.bottom-4)
                return First+first_+int((y-r.top-4)/Pitch);
            return Outside;
        }
        for (int id=1;id<=Horizontal;++id) if (Enabled(id) && InButton(Button(id),x,y)) return id;
        return 0;
    }
    bool Clickable(int id) const { return id!=Outside; }
    void Scroll(int delta) {
        if (!list_) return;
        wheel_+=delta;
        first_=std::clamp(first_-2*(wheel_/WHEEL_DELTA),0,std::max(0,Count(list_)-Rows));
        wheel_%=WHEEL_DELTA;
        marked_=std::clamp(marked_,first_,std::min(Count(list_)-1,first_+Rows-1));
    }
    void Choose(HWND owner,int id,int& focus) {
        auto& job=*job_;
        if (list_) {
            const int was=std::exchange(list_,0),value=id-First;
            focus=was;
            if (value<0 || value>=Count(was)) return;
            if (was==PrinterList) job.Change(value);
            if (was==PaperList) job.Change(job.selected,value);
            if (was==SizeList) job.limit=value;
            return;
        }
        if (!id || id>Horizontal || !Enabled(id)) return;
        // Never arm the print button by opening or closing a selector.
        focus=Cancel;
        if (id==Cancel) job.Cancel();
        else if (id==Print) job.Submit(owner);
        else if (id==Advanced) job.Properties(owner);
        else if (id==Vertical || id==Horizontal) {
            job.Orient(id==Horizontal);
            focus=id;
        }
        else if (id==Minus || id==Plus) {
            job.copies+=id==Plus ? 1 : -1;
            focus=Enabled(id) ? id : (id==Plus ? Minus : Plus);
        } else {
            list_=id;
            wheel_=0;
            marked_=std::max(0,Value(id));
            first_=marked_-Rows/2;
            Reveal();
        }
    }
    int Key(WPARAM key,int& focus) {
        if (list_) {
            if (key==VK_ESCAPE || key==VK_TAB) return Outside;
            if (key==VK_RETURN || key==VK_SPACE) return First+marked_;
            if (key==VK_UP) --marked_;
            if (key==VK_DOWN) ++marked_;
            if (key==VK_NEXT) marked_+=Rows;
            if (key==VK_PRIOR) marked_-=Rows;
            if (key==VK_HOME) marked_=0;
            if (key==VK_END) marked_=Count(list_)-1;
            marked_=std::clamp(marked_,0,Count(list_)-1);
            Reveal();
        } else if (key==VK_ESCAPE) return Cancel;
        else if (key==VK_RETURN || key==VK_SPACE) return focus;
        else if (key==VK_TAB || key==VK_LEFT || key==VK_RIGHT || key==VK_UP || key==VK_DOWN) {
            const int order[]={Cancel,PrinterList,PaperList,Vertical,Horizontal,SizeList,Minus,Plus,Advanced,Print};
            const bool back=key==VK_LEFT || key==VK_UP || (key==VK_TAB && (GetKeyState(VK_SHIFT)&0x8000));
            int i=int(std::find(std::begin(order),std::end(order),focus)-std::begin(order));
            const int count=(int)std::size(order);
            for (int n=0;n<count;++n) {
                i=(i+(back ? count-1 : 1))%count;
                if (Enabled(order[i])) { focus=order[i]; break; }
            }
        }
        return 0;
    }

    bool CanPrint() const { return Enabled(Print) && bitmap_; }
    void Draw(ID2D1RenderTarget* t,ID2D1SolidColorBrush* b,IDWriteTextFormat* regular,
              IDWriteTextFormat* small,unsigned accent,int hover,int focus,const ButtonPress<int>& press,bool compact) {
        using namespace D2D1;
        auto& job=*job_;
        const unsigned highlight=Appearance::Contrast(accent,0x1c1c1c)<3 ? Appearance::Mix(accent,0xffffff,55) : accent;
        auto txt=[&](const std::wstring& s,Rect box,unsigned color,bool left=true, bool tiny=false) {
            auto font=tiny ? small : regular;
            if (left) font->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_LEADING);
            b->SetColor(ColorF(color));
            t->DrawText(s.c_str(),(UINT)s.size(),font,box,b,D2D1_DRAW_TEXT_OPTIONS_CLIP);
            if (left) font->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
        };
        auto line=[&](float x,float y,float a,float d) { UiIcons::Line(t,b,x,y,a,d,1.5f); };
        auto box=[&](Rect r,unsigned rgb,float radius=7) {
            b->SetColor(ColorF(rgb)); t->FillRoundedRectangle(RoundedRect(r,radius,radius),b);
        };
        auto hot=[&](int id){ return hover==id && press.CanHighlight(id) && Enabled(id); };
        auto edge=[&](int id) {
            b->SetColor(ColorF(focus==id || list_==id ? highlight : hot(id) ? 0x686868 : 0x424242));
            t->DrawRoundedRectangle(RoundedRect(Button(id),7,7),b,1);
        };
        if (job.Loading()) {
            txt(job.Stopping() ? L"Cancelando…" : L"Preparando la foto…",{22,110,602,374},0xeeeeee,false);
            return;
        }
        box({22,compact ? 137.f : 109.f,304,374},0x141414,10);
        const auto& sheet=job.sheet;
        const auto& device=job.printer;
        const bool page=device.page.Valid();
        if (target_!=t || !bitmap_) {
            target_=t;
            bitmap_.Reset();
            const auto& p=sheet.preview;
            if (!p.pixels.empty()) t->CreateBitmap(SizeU(p.width,p.height),p.pixels.data(),4*p.width,
                BitmapProperties(PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM,D2D1_ALPHA_MODE_PREMULTIPLIED)),&bitmap_);
        }
        if (bitmap_) {
            const auto& f=sheet.image;
            const auto paper=page ? device.page : Paper{int(f.width),int(f.height),0,0,int(f.width),int(f.height),1,1};
            const auto photo=paper.Place(f.width,f.height,page ? job.limit : 0);
            const float scale=std::min(244.f*paper.dx/paper.w,(compact ? 186.f : 214.f)*paper.dy/paper.h);
            const float sx=scale/paper.dx,sy=scale/paper.dy;
            const float x=163.f-sx*paper.w/2,y=(compact ? 247.f : 233.f)-sy*paper.h/2;
            b->SetColor(ColorF(0x000000,.55f));
            t->FillRectangle(RectF(x-1,y+2,x+sx*paper.w+1,y+sy*paper.h+3),b);
            b->SetColor(ColorF(0xffffff));
            t->FillRectangle(RectF(x,y,x+sx*paper.w,y+sy*paper.h),b);
            t->DrawBitmap(bitmap_.Get(),RectF(x+sx*photo.left,y+sy*photo.top,x+sx*photo.right,y+sy*photo.bottom));
            const auto mm=[](LONG px,int dpi) { return std::to_wstring(std::lround(25.4*px/dpi)); };
            std::wstring note=page ? L"Foto de "+mm(photo.right-photo.left,paper.dx)+L" × "+
                mm(photo.bottom-photo.top,paper.dy)+L" mm" : L"Vista previa";
            if (job.Busy()) note=job.Stopping() ? L"Cancelando…" : job.Sending() ? L"Enviando a la impresora…" : L"Ajustando el papel…";
            if (!job.error) txt(note,{23,343,303,369},0xc5c5c5,false,true);
        } else txt(L"Vista previa no disponible",{22,110,304,374},0xeeeeee,false);
        const wchar_t* labels[]={L"Impresora",L"Tamaño del papel",L"Tamaño de la foto"};
        for (int id=PrinterList;id<=SizeList;++id) {
            const auto r=Button(id);
            const float y=r.top+17;
            txt(labels[id-PrinterList],{r.left,r.top-22,r.right,r.top-3},0xc3c3c3,true,true);
            box(r,hot(id) ? 0x383838 : 0x282828);
            edge(id);
            txt(Label(id,Value(id)),{r.left+12,r.top,r.right-34,r.bottom},Enabled(id) ? 0xf6f6f6 : 0x999999);
            line(578,y-2,582,y+2); line(582,y+2,586,y-2);
        }
        for (int id:{Vertical,Horizontal}) {
            const bool wide=id==Horizontal;
            const auto r=Button(id);
            const bool active=page && !device.page.Square() && device.page.Landscape()==wide;
            const unsigned ink=active ? highlight : Enabled(id) ? 0xeeeeee : 0x949494;
            box(r,active ? Appearance::Mix(0x282828,highlight,hot(id) ? 24 : 14) : hot(id) ? 0x3c3c3c : 0x282828);
            if (active) {
                b->SetColor(ColorF(highlight));
                t->DrawRoundedRectangle(RoundedRect(r,7,7),b,1);
                if (focus==id) t->DrawRoundedRectangle(RoundedRect(RectF(r.left-3,r.top-3,r.right+3,r.bottom+3),10,10),b,1);
            } else edge(id);
            const float x=r.left+(wide ? 26 : 34),y=r.top+16;
            const float a=wide ? 8 : 5,d=wide ? 5 : 8;
            b->SetColor(ColorF(ink));
            t->DrawRoundedRectangle(RoundedRect(RectF(x-a,y-d,x+a,y+d),1.6f,1.6f),b,1.4f);
            txt(wide ? L"Horizontal" : L"Vertical",{x+a+9,r.top,r.right-4,r.bottom},active ? 0xffffff : ink);
        }
        txt(L"Copias",{324,342,475,374},0xd8d8d8);
        txt(std::to_wstring(job.copies),{518,342,566,374},0xffffff,false);
        for (int id:{Minus,Plus}) {
            auto r=Button(id);
            box(r,hot(id) ? 0x3c3c3c : 0x282828); edge(id);
            b->SetColor(ColorF(Enabled(id) ? 0xffffff : 0x787878));
            const float x=r.left+18;
            line(x-5,358,x+5,358);
            if (id==Plus) line(x,353,x,363);
        }
        if (job.error) txt(job.error,{26,337,300,374},0xffb49e,false,true);
        {
            if (hot(Advanced) || focus==Advanced) box(Button(Advanced),0x2d2d2d);
            b->SetColor(ColorF(Enabled(Advanced) ? highlight : 0x878787));
            line(34,411,48,411); line(34,419,48,419);
            t->FillEllipse(Ellipse(Point2F(39,411),2.6f,2.6f),b);
            t->FillEllipse(Ellipse(Point2F(44,419),2.6f,2.6f),b);
            txt(L"Opciones avanzadas…",{59,396,220,433},Enabled(Advanced) ? 0xe9e9e9 : 0x919191);
        }
        if (list_) {
            auto r=ListBox();
            box({r.left-3,r.top-2,r.right+3,r.bottom+5},0x111111,10);
            box(r,0x262626);
            b->SetColor(ColorF(0x525252)); t->DrawRoundedRectangle(RoundedRect(r,7,7),b,1);
            const int count=Count(list_);
            for (int i=first_;i<std::min(first_+Rows,count);++i) {
                const float y=r.top+4+(i-first_)*Pitch;
                if (i==marked_ || hover==First+i)
                    box({r.left+4,y,r.right-6,y+Pitch},hover==First+i ? 0x474747 : 0x383838,5);
                if (i==Value(list_)) {
                    b->SetColor(ColorF(highlight));
                    line(338,y+15,341,y+18); line(341,y+18,347,y+11);
                }
                txt(Label(list_,i),{355,y,r.right-13,y+Pitch},0xf4f4f4);
            }
            if (count>Rows) {
                const float step=Rows*Pitch/count,y=r.top+4+step*first_;
                box({r.right-5,y,r.right-2,y+step*Rows},0x949494,1.5f);
            }
        }
    }
};
}
