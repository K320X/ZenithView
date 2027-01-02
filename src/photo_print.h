#pragma once
#include "image_loader.h"
#include "dialogs.h"
#include <winspool.h>
#include <atomic>
#include <functional>
#include <thread>

namespace PhotoPrint {

// Full sheet and printable area are in device pixels. Printer pixels need
// not be square. Use exactly the same placement in the preview and in GDI.
struct Paper {
    int w=0,h=0,x=0,y=0,cx=0,cy=0,dx=0,dy=0;
    bool operator==(const Paper&) const = default;
    bool Landscape() const { return double(w)*dy>double(h)*dx; }
    bool Square() const { return double(w)*dy==double(h)*dx; }
    static Paper From(HDC dc) {
        auto get=[&](int cap){ return GetDeviceCaps(dc,cap); };
        return {get(PHYSICALWIDTH),get(PHYSICALHEIGHT),get(PHYSICALOFFSETX),get(PHYSICALOFFSETY),
                get(HORZRES),get(VERTRES),get(LOGPIXELSX),get(LOGPIXELSY)};
    }
    bool Valid() const {
        return dx>0 && dy>0 && cx>0 && cy>0 && w>0 && h>0 && x<w && y<h &&
               int64_t(x)+cx>0 && int64_t(y)+cy>0;
    }
    RECT Place(UINT width,UINT height,int limit) const {
        if (!width || !height || !Valid()) return {};
        // Some borderless drivers expose a printable area beyond the paper.
        const int x0=std::max(0,x),y0=std::max(0,y);
        const int x1=int(std::min<int64_t>(w,int64_t(x)+cx)),y1=int(std::min<int64_t>(h,int64_t(y)+cy));
        double mx=double(x1-x0)/dx, my=double(y1-y0)/dy;
        constexpr double sizes[][2]={{0,0},{10,15},{13,18},{15,20},{20,25}};
        if (limit>0 && limit<(int)std::size(sizes)) {
            mx=std::min(mx,sizes[limit][width>height]/2.54);
            my=std::min(my,sizes[limit][width<=height]/2.54);
        }
        const double scale=std::min(mx/width,my/height);
        const int pw=std::clamp(int(std::lround(width*scale*dx)),1,x1-x0);
        const int ph=std::clamp(int(std::lround(height*scale*dy)),1,y1-y0);
        const int left=std::clamp((w-pw)/2,x0,x1-pw);
        const int top=std::clamp((h-ph)/2,y0,y1-ph);
        return {left,top,left+pw,top+ph};
    }
};

// Read-only WIC view over our already decoded pixels. A full-size
// CreateBitmapFromMemory would duplicate 192 MB for a 48 MP photograph.
class SourcePixels final : public IWICBitmapSource {
    const DecodedFrame& f_;
    LONG refs_=1;
public:
    explicit SourcePixels(const DecodedFrame& frame) : f_(frame) {}
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid,void** out) override {
        if (!out) return E_POINTER;
        *out=nullptr;
        if (riid!=IID_IUnknown && riid!=IID_IWICBitmapSource) return E_NOINTERFACE;
        *out=static_cast<IWICBitmapSource*>(this);
        AddRef();
        return S_OK;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return InterlockedIncrement(&refs_); }
    ULONG STDMETHODCALLTYPE Release() override {
        const auto n=InterlockedDecrement(&refs_);
        if (!n) delete this;
        return n;
    }
    HRESULT STDMETHODCALLTYPE GetSize(UINT* w,UINT* h) override {
        if (!w || !h) return E_POINTER;
        *w=f_.width; *h=f_.height; return S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetPixelFormat(WICPixelFormatGUID* fmt) override {
        if (!fmt) return E_POINTER;
        *fmt=GUID_WICPixelFormat32bppPBGRA; return S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetResolution(double* x,double* y) override {
        if (!x || !y) return E_POINTER;
        *x=*y=96; return S_OK;
    }
    HRESULT STDMETHODCALLTYPE CopyPalette(IWICPalette*) override { return WINCODEC_ERR_PALETTEUNAVAILABLE; }
    HRESULT STDMETHODCALLTYPE CopyPixels(const WICRect* box,UINT stride,UINT size,BYTE* out) override {
        const auto r=box ? *box : WICRect{0,0,(INT)f_.width,(INT)f_.height};
        if (!out || r.X<0 || r.Y<0 || r.Width<=0 || r.Height<=0 ||
            uint64_t(r.X)+r.Width>f_.width || uint64_t(r.Y)+r.Height>f_.height ||
            stride<4ULL*r.Width || size<uint64_t(stride)*(r.Height-1)+4ULL*r.Width) return E_INVALIDARG;
        for (int i=0;i<r.Height;++i)
            memcpy(out+size_t(stride)*i,f_.pixels.data()+4*(size_t(r.Y+i)*f_.width+r.X),4*r.Width);
        return S_OK;
    }
};

inline bool Scale(IWICImagingFactory* wic,const DecodedFrame& src,UINT w,UINT h,BYTE* dest) {
    ComPtr<IWICBitmapSource> view;
    view.Attach(new SourcePixels(src));
    ComPtr<IWICBitmapScaler> scaler;
    return SUCCEEDED(wic->CreateBitmapScaler(&scaler)) &&
           SUCCEEDED(scaler->Initialize(view.Get(),w,h,WICBitmapInterpolationModeFant)) &&
           SUCCEEDED(scaler->CopyPixels(nullptr,w*4,w*h*4,dest));
}

struct Sheet {
    DecodedFrame image;
    ThumbnailBitmapData preview;

    bool Prepare(IWICImagingFactory* wic,DecodedFrame frame,UINT orientation,const std::atomic<bool>& cancel) {
        if (!frame.width || !frame.height || uint64_t(frame.width)*frame.height>kMaxDecodedBytes/4 ||
            size_t(frame.width)*frame.height*4!=frame.pixels.size()) return false;
        // WIC already applied EXIF. Apply only the viewer's remaining
        // transform, and composite premultiplied BGRA onto white paper.
        const auto m=OrientationMatrix(orientation);
        image.width=m.a ? frame.width : frame.height;
        image.height=m.a ? frame.height : frame.width;
        const UINT x0=(m.a<0 || m.c<0) ? frame.width-1 : 0;
        const UINT y0=(m.b<0 || m.d<0) ? frame.height-1 : 0;
        if (orientation==1) image.pixels=std::move(frame.pixels);
        else if (!image.pixels.allocate(frame.pixels.size())) return false;
        const auto* src=orientation==1 ? image.pixels.data() : frame.pixels.data();
        auto* out=image.pixels.data();
        for (UINT y=0;y<image.height;++y) {
            if (cancel) return false;
            UINT sx=x0+m.c*y, sy=y0+m.d*y;
            for (UINT x=0;x<image.width;++x,sx+=m.a,sy+=m.b,out+=4) {
                const auto* px=src+(size_t(sy)*frame.width+sx)*4;
                if (out==px && px[3]==255) continue;
                for (int c=0;c<3;++c) out[c]=BYTE(px[c]+255-px[3]);
                out[3]=255;
            }
        }
        frame.pixels.clear();
        // Keep only a small bitmap on the animated Direct2D card.
        const double scale=std::min(1.0,720.0/std::max(image.width,image.height));
        preview.width=std::max(1u,UINT(std::lround(image.width*scale)));
        preview.height=std::max(1u,UINT(std::lround(image.height*scale)));
        preview.pixels.resize(size_t(preview.width)*preview.height*4);
        return !cancel && Scale(wic,image,preview.width,preview.height,preview.pixels.data());
    }

    bool Raster(const Paper& page,int limit,DecodedFrame& reduced) const {
        const auto r=page.Place(image.width,image.height,limit);
        if (IsRectEmpty(&r)) return false;
        const UINT w=std::min(image.width,UINT(r.right-r.left));
        const UINT h=std::min(image.height,UINT(r.bottom-r.top));
        if (w==image.width && h==image.height) return true;
        reduced.width=w;
        reduced.height=h;
        ComPtr<IWICImagingFactory> wic;
        return SUCCEEDED(CoCreateInstance(CLSID_WICImagingFactory,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&wic))) &&
               reduced.pixels.allocate(size_t(w)*h*4) && Scale(wic.Get(),image,w,h,reduced.pixels.data());
    }

    bool Draw(HDC dc,const Paper& page,int limit,const DecodedFrame* reduced=nullptr) const {
        const auto& pixels=reduced && !reduced->pixels.empty() ? *reduced : image;
        const RECT r=page.Place(image.width,image.height,limit);
        BITMAPINFO info{};
        info.bmiHeader.biSize=sizeof(BITMAPINFOHEADER);
        info.bmiHeader.biWidth=pixels.width;
        info.bmiHeader.biHeight=-LONG(pixels.height);
        info.bmiHeader.biPlanes=1;
        info.bmiHeader.biBitCount=32;
        info.bmiHeader.biCompression=BI_RGB;
        if (IsRectEmpty(&r) || !SetStretchBltMode(dc,HALFTONE) || !SetBrushOrgEx(dc,0,0,nullptr)) return false;
        return StretchDIBits(dc,r.left-page.x,r.top-page.y,r.right-r.left,r.bottom-r.top,0,0,
                             pixels.width,pixels.height,pixels.pixels.data(),&info,DIB_RGB_COLORS,SRCCOPY)>0;
    }
};

struct Source {
    std::wstring path;
    Edit::Stamp stamp;
    int gifFrame=-1;
    UINT orientation=1;
    DecodedFrame captured;

    bool Capture(const LoadedImage& image,size_t frameIndex,int turns,bool mirror) {
        if (image.frames.empty() || image.path.empty()) return false;
        orientation=ComposeOrientation(1,turns,mirror);
        if (DevicePhotos::IsDevice(image.path)) {
            // A USB item has no disk path. Do not reconnect to the device.
            const auto& f=image.frames[std::min(frameIndex,image.frames.size()-1)];
            if (image.isPreview || !captured.pixels.assignFrom(f.pixels.data(),f.pixels.size())) return false;
            captured.width=f.width;
            captured.height=f.height;
        } else {
            path=image.path;
            stamp=image.stamp;
            if (image.isAnimated && image.container==GUID_ContainerFormatGif) gifFrame=(int)frameIndex;
        }
        return true;
    }
    bool Load(Sheet& sheet,const std::atomic<bool>& cancel) {
        ComPtr<IWICImagingFactory> wic;
        if (cancel || FAILED(CoCreateInstance(CLSID_WICImagingFactory,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&wic))))
            return false;
        if (!captured.pixels.empty()) return sheet.Prepare(wic.Get(),std::move(captured),orientation,cancel);
        LoadedImage original;
        LoadOptions options;
        options.onlyFrame=gifFrame;
        if (!stamp.Matches(path) || !LoadImageFile(wic.Get(),path,original,options) ||
            original.frames.empty() || original.stamp!=stamp || !stamp.Matches(path) || cancel) return false;
        return sheet.Prepare(wic.Get(),std::move(original.frames.front()),orientation,cancel);
    }
};

struct Printer {
    HANDLE handle=nullptr;
    explicit Printer(std::wstring& name) { OpenPrinterW(name.data(),&handle,nullptr); }
    ~Printer() { if (handle) ClosePrinter(handle); }
    Printer(const Printer&)=delete;
};
struct PrinterDC {
    HDC dc;
    ~PrinterDC() { if (dc) DeleteDC(dc); }
};

inline std::vector<std::wstring> Printers() {
    constexpr DWORD flags=PRINTER_ENUM_LOCAL|PRINTER_ENUM_CONNECTIONS;
    DWORD size=0,count=0;
    EnumPrintersW(flags,nullptr,4,nullptr,0,&size,&count);
    std::vector<BYTE> bytes(size);
    if (!size || !EnumPrintersW(flags,nullptr,4,bytes.data(),size,&size,&count)) return {};
    std::vector<std::wstring> result;
    for (DWORD i=0;i<count;++i) {
        const auto name=reinterpret_cast<PRINTER_INFO_4W*>(bytes.data())[i].pPrinterName;
        if (name && *name) result.emplace_back(name);
    }
    wchar_t current[1024]{};
    DWORD len=std::size(current);
    if (GetDefaultPrinterW(current,&len)) {
        const auto it=std::find(result.begin(),result.end(),current);
        if (it!=result.end()) std::rotate(result.begin(),it,it+1);
    }
    return result;
}

// DEVMODE contains driver-private bytes after the public fields. All changes
// are per-document. Never call SetPrinter or change the Windows defaults.
struct Profile {
    std::wstring name;
    Paper page;
    std::vector<BYTE> settings;
    std::vector<std::wstring> forms;
    std::vector<WORD> ids;
    int selected=-1;
    bool canRotate=false;
    DEVMODEW* Mode() { return reinterpret_cast<DEVMODEW*>(settings.data()); }

    std::wstring suffix;
    void DetectOutput(HANDLE handle) {
        DWORD size=0;
        GetPrinterW(handle,2,nullptr,0,&size);
        if (!size) return;
        std::vector<BYTE> bytes(size);
        if (!GetPrinterW(handle,2,bytes.data(),size,&size)) return;
        const auto info=reinterpret_cast<PRINTER_INFO_2W*>(bytes.data());
        if (!info->pPortName || (_wcsicmp(info->pPortName,L"PORTPROMPT:") &&
                                _wcsicmp(info->pPortName,L"FILE:"))) return;
        const auto driver=ToLowerW(info->pDriverName ? info->pDriverName : L"");
        suffix=driver.find(L"pdf")!=std::wstring::npos ? L"pdf" :
               driver.find(L"xps")!=std::wstring::npos ? L"oxps" : L"prn";
    }

    // Ask for the output on the owning UI thread. A driver prompting from
    // StartDoc on a background thread can hide the dialog behind the viewer.
    HRESULT Output(HWND owner,std::wstring& path) const {
        if (suffix.empty()) return S_OK;
        ComPtr<IFileSaveDialog> save;
        auto hr=CoCreateInstance(CLSID_FileSaveDialog,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&save));
        if (FAILED(hr)) return hr;
        const auto pattern=L"*."+suffix;
        const COMDLG_FILTERSPEC form{suffix==L"pdf" ? L"PDF" : suffix==L"oxps" ? L"OpenXPS" : L"Archivo de impresora",
                                     pattern.c_str()};
        if (FAILED(save->SetOptions(FOS_OVERWRITEPROMPT|FOS_FORCEFILESYSTEM|FOS_STRICTFILETYPES|
                                    FOS_PATHMUSTEXIST|FOS_NOCHANGEDIR)) ||
            FAILED(save->SetFileTypes(1,&form)) || FAILED(save->SetDefaultExtension(suffix.c_str()))) return E_FAIL;
        save->SetFileName(L"Foto");
        save->SetTitle(L"Guardar impresión");
        hr=save->Show(owner);
        if (FAILED(hr)) return hr;
        ComPtr<IShellItem> item;
        PWSTR out=nullptr;
        if (FAILED(save->GetResult(&item)) || FAILED(item->GetDisplayName(SIGDN_FILESYSPATH,&out))) return E_FAIL;
        path=out;
        CoTaskMemFree(out);
        return ToLowerW(std::filesystem::path(path).extension().wstring())==L"."+suffix ? S_OK : E_INVALIDARG;
    }

    static void SingleSided(DEVMODEW& mode) {
        if (mode.dmFields&DM_COPIES) mode.dmCopies=1;
        if (mode.dmFields&DM_DUPLEX) mode.dmDuplex=DMDUP_SIMPLEX;
    }
    bool UseDriverCopies(int copies) {
        if (copies<2 || !suffix.empty() || !(Mode()->dmFields&DM_COPIES) ||
            DeviceCapabilitiesW(name.c_str(),nullptr,DC_COPIES,nullptr,Mode())<copies) return false;
        Printer p(name);
        Profile checked;
        checked.name=name;
        if (!p.handle || !checked.Read(p.handle) || settings.size()!=checked.settings.size()) return false;
        auto in=settings;
        auto request=reinterpret_cast<DEVMODEW*>(in.data());
        request->dmCopies=(short)copies;
        if (DocumentPropertiesW(nullptr,p.handle,name.data(),checked.Mode(),request,DM_IN_BUFFER|DM_OUT_BUFFER)!=IDOK ||
            !(checked.Mode()->dmFields&DM_COPIES) || checked.Mode()->dmCopies!=copies ||
            ((checked.Mode()->dmFields&DM_DUPLEX) && checked.Mode()->dmDuplex!=DMDUP_SIMPLEX)) return false;
        settings.swap(checked.settings);
        return true;
    }

    bool Read(HANDLE h) {
        const LONG size=DocumentPropertiesW(nullptr,h,name.data(),nullptr,nullptr,0);
        if (size<(LONG)sizeof(DEVMODEW) || size>(1<<24)) return false;
        settings.resize(size);
        return DocumentPropertiesW(nullptr,h,name.data(),Mode(),nullptr,DM_OUT_BUFFER)==IDOK;
    }
    // "Advanced" is the only route to a native driver dialog.
    int Advanced(HWND owner,int& copies) {
        Printer p(name);
        Profile next;
        next.name=name;
        if (!p.handle || !next.Read(p.handle) || settings.size()!=next.settings.size()) return -1;
        auto input=settings;
        auto m=reinterpret_cast<DEVMODEW*>(input.data());
        if (m->dmFields&DM_COPIES) m->dmCopies=(short)copies;
        const auto result=DocumentPropertiesW(owner,p.handle,name.data(),next.Mode(),m,
                                              DM_IN_PROMPT|DM_IN_BUFFER|DM_OUT_BUFFER);
        if (result==IDCANCEL) return 0;
        if (result!=IDOK) return -1;
        settings.swap(next.settings);
        if (Mode()->dmFields&DM_COPIES) copies=std::clamp(int(Mode()->dmCopies),1,99);
        return 1;
    }
    // A driver flag is relative to the stock's native axes. Some forms are
    // landscape already. Keep the measured dimensions and the validated
    // DEVMODE together, and retry at most once if the physical axes disagree.
    template<class Probe>
    bool Measure(bool landscape,bool choose,bool requireMatch,Probe probe) {
        auto evaluate=[&](bool wide) {
            auto bytes=settings;
            auto actual=probe(wide,reinterpret_cast<DEVMODEW*>(bytes.data()));
            return std::pair{actual,std::move(bytes)};
        };
        auto best=evaluate(landscape);
        if (choose && (!best.first.Valid() || (!best.first.Square() && best.first.Landscape()!=landscape))) {
            auto alternate=evaluate(!landscape);
            if (alternate.first.Valid() && (!best.first.Valid() || alternate.first.Landscape()==landscape))
                best=std::move(alternate);
        }
        if (!best.first.Valid() || (requireMatch && (best.first.Square() || best.first.Landscape()!=landscape))) return false;
        page=best.first;
        settings=std::move(best.second);
        return true;
    }
    bool Configure(bool landscape,int form=-1,bool rotate=false) {
        Printer p(name);
        if (!p.handle) return false;
        const bool initial=settings.empty();
        auto old=std::move(settings);
        if (!Read(p.handle) || (!initial && old.size()!=settings.size())) return false;
        if (initial) {
            old=settings;
            DetectOutput(p.handle);
        }
        auto m=reinterpret_cast<DEVMODEW*>(old.data());
        const bool choose=(initial || rotate || form>=0) && (m->dmFields&DM_ORIENTATION);
        if (form>=0) {
            if (form>=(int)ids.size()) return false;
            m->dmFields&=~(DM_PAPERLENGTH|DM_PAPERWIDTH|DM_FORMNAME);
            m->dmFields|=DM_PAPERSIZE;
            m->dmPaperSize=short(ids[form]);
        }
        // Copies must be on separate sheets even on a duplex printer.
        SingleSided(*m);
        if (!Measure(landscape,choose,rotate,[&](bool wide,DEVMODEW* output)->Paper {
            auto input=old;
            auto requested=reinterpret_cast<DEVMODEW*>(input.data());
            if (choose) requested->dmOrientation=wide ? DMORIENT_LANDSCAPE : DMORIENT_PORTRAIT;
            if (DocumentPropertiesW(nullptr,p.handle,name.data(),output,requested,DM_IN_BUFFER|DM_OUT_BUFFER)!=IDOK ||
                ((output->dmFields&DM_COPIES) && output->dmCopies>1) ||
                (form>=0 && WORD(output->dmPaperSize)!=ids[form])) return {};
            PrinterDC info{CreateICW(L"WINSPOOL",name.c_str(),nullptr,output)};
            return info.dc ? Paper::From(info.dc) : Paper{};
        })) return false;
        canRotate=(Mode()->dmFields&DM_ORIENTATION)!=0 && !page.Square();
        forms.clear(); ids.clear(); selected=-1;
        auto query=[&](WORD what,LPWSTR out) {
            return DeviceCapabilitiesW(name.c_str(),nullptr,what,out,Mode());
        };
        const int count=query(DC_PAPERS,nullptr);
        if (count>0 && count<=65535 && query(DC_PAPERNAMES,nullptr)==count) {
            std::vector<WCHAR> labels(size_t(count)*64);
            std::vector<WORD> codes(count);
            if (query(DC_PAPERS,reinterpret_cast<LPWSTR>(codes.data()))==count &&
                query(DC_PAPERNAMES,labels.data())==count) {
                for (int i=0;i<count;++i) {
                    const auto* s=labels.data()+64*i;
                    if (!*s) continue;
                    if (codes[i]==WORD(Mode()->dmPaperSize)) selected=(int)ids.size();
                    forms.emplace_back(s,std::find(s,s+64,L'\0'));
                    ids.push_back(codes[i]);
                }
            }
        }
        return true;
    }
};

enum class Outcome { NotSent, Cancelled, Partial, Sent };

// Single exit for a failed or cancelled page. Only a successfully started
// document is aborted. Once EndDoc succeeds, cancellation cannot recall it.
template<class Driver>
Outcome Pages(Driver& driver,int pages,const std::atomic<bool>& cancel) {
    if (cancel) return Outcome::Cancelled;
    if (pages<1 || pages>99) return Outcome::NotSent;
    const auto start=driver.Begin();
    if (start!=Outcome::Sent) return start;
    for (int i=0;i<pages;++i) {
        if (cancel || !driver.Start() || cancel || !driver.Draw() || cancel || !driver.Finish() || cancel) {
            driver.Abort();
            return cancel && !i ? Outcome::Cancelled : Outcome::Partial;
        }
    }
    return driver.End() ? Outcome::Sent : Outcome::Partial;
}

#ifndef ZENITH_SMOKE_TESTS
inline thread_local const std::atomic<bool>* abortFlag=nullptr;
inline BOOL CALLBACK ContinuePrint(HDC,int) { return !abortFlag || !abortFlag->load(); }

struct Driver {
    HDC dc;
    const Sheet& sheet;
    const Paper& paper;
    int limit;
    const DecodedFrame& raster;
    const std::wstring& output;
    Outcome Begin() {
        DOCINFOW doc{sizeof(doc),L"ZenithView",output.empty() ? nullptr : output.c_str()};
        if (SetAbortProc(dc,ContinuePrint)<=0) return Outcome::NotSent;
        SetLastError(ERROR_SUCCESS);
        if (StartDocW(dc,&doc)>0) return Outcome::Sent;
        return GetLastError()==ERROR_CANCELLED ? Outcome::Cancelled : Outcome::NotSent;
    }
    bool Start() { return StartPage(dc)>0; }
    bool Draw() { return sheet.Draw(dc,paper,limit,&raster); }
    bool Finish() { return EndPage(dc)>0; }
    void Abort() { AbortDoc(dc); }
    bool End() { return EndDoc(dc)>0; }
};

inline Outcome Spool(Profile printer,const Sheet& sheet,int limit,int copies,const std::atomic<bool>& cancel,
                     const std::wstring& output) {
    if (copies<1 || copies>99 || printer.suffix.empty()!=output.empty()) return Outcome::NotSent;
    if (copies>1 && (printer.Mode()->dmFields&DM_DUPLEX) && printer.Mode()->dmDuplex!=DMDUP_SIMPLEX)
        return Outcome::NotSent;
    const int pages=printer.UseDriverCopies(copies) ? 1 : copies;
    PrinterDC device{CreateDCW(L"WINSPOOL",printer.name.c_str(),nullptr,printer.Mode())};
    DecodedFrame raster;
    if (!device.dc || Paper::From(device.dc)!=printer.page || cancel ||
        !sheet.Raster(printer.page,limit,raster)) return Outcome::NotSent;
    Driver driver{device.dc,sheet,printer.page,limit,raster,output};
    abortFlag=&cancel;
    const auto result=Pages(driver,pages,cancel);
    abortFlag=nullptr;
    return result;
}
#endif

// Reading a remote file or printer can block inside a driver. A cancelled
// read keeps only its data alive, never the owner's window. Submissions are
// joined before the viewer exits, including when a job is being cancelled.
class Job : public std::enable_shared_from_this<Job> {
    enum class Task { Load, Configure, Send };
    Task task_=Task::Load;
    std::thread worker_;
    std::atomic<bool> done_{false},cancel_{false};
    bool ok_=false,busy_=false,adoptOrientation_=false;
    Outcome outcome_=Outcome::NotSent;
    Profile next_;
    Source source_;
    bool landscape_=false;
    template<class Fn> void Run(Task task,Fn work) {
        task_=task;
        error=nullptr;
        done_=false;
        ok_=false;
        try {
            auto execute=[this,work] {
                if (SUCCEEDED(CoInitializeEx(nullptr,COINIT_MULTITHREADED))) {
                    try { ok_=work(); } catch (...) { ok_=false; }
                    CoUninitialize();
                }
                done_=true;
            };
            if (task==Task::Send) worker_=std::thread(std::move(execute));
            else std::thread([self=shared_from_this(),execute] { execute(); }).detach();
            busy_=true;
        } catch (...) { error=L"No se pudo iniciar la operación."; }
    }
    bool Configure(int form,bool rotate=false) {
        if (cancel_ || next_.name.empty()) return false;
#ifdef ZENITH_SMOKE_TESTS
        if (testRead) testRead();
        next_.forms={L"A4",L"A5",L"Carta",L"Sobre",L"A3",L"10 × 15 cm"};
        for (int i=6;i<84;++i) next_.forms.push_back(L"Papel "+std::to_wstring(i+1));
        next_.canRotate=true;
        if (form<0) form=std::max(0,next_.selected);
        next_.selected=form;
        int w=form==1 ? 1480 : 2100,h=form==1 ? 2100 : 2970;
        if (landscape_) std::swap(w,h);
        next_.page={w,h,40,40,w-80,h-80,254,254};
        return true;
#else
        return next_.Configure(landscape_,form,rotate);
#endif
    }
public:
    Sheet sheet;
    Profile printer;
    std::vector<std::wstring> printers;
    int selected=0,limit=0,copies=1;
    const wchar_t* error=nullptr;
    bool sent=false,advanced=false;
    static constexpr const wchar_t* Sizes[]={L"Ajustar al papel",L"Hasta 10 × 15 cm",L"Hasta 13 × 18 cm",
                                              L"Hasta 15 × 20 cm",L"Hasta 20 × 25 cm"};
#ifdef ZENITH_SMOKE_TESTS
    inline static std::function<bool(const Job&)> testSend;
    std::function<void()> testRead;
#endif
    ~Job() {
        cancel_=true;
        if (worker_.joinable()) worker_.join();
    }
    bool Busy() const { return busy_; }
    bool Loading() const { return Busy() && task_==Task::Load; }
    bool Sending() const { return Busy() && task_==Task::Send; }
    bool Stopping() const { return cancel_; }
    bool Ready() const { return !Busy() && !advanced && !cancel_ && printer.page.Valid(); }

    bool Start(const LoadedImage& image,size_t frameIndex,int turns,bool mirror) {
        if (!source_.Capture(image,frameIndex,turns,mirror)) return false;
        Run(Task::Load,[this] {
            if (!source_.Load(sheet,cancel_) || cancel_) return false;
            landscape_=sheet.image.width>sheet.image.height;
#ifdef ZENITH_SMOKE_TESTS
            printers={L"Impresora de ejemplo",L"Microsoft Print to PDF"};
#else
            printers=Printers();
#endif
            if (!printers.empty()) next_.name=printers.front();
            return Configure(-1);
        });
        return Busy();
    }
    void Change(int index,int form=-1) {
        if (Busy() || advanced || cancel_ || index<0 || index>=(int)printers.size()) return;
        next_=index==selected && Ready() ? printer : Profile{};
        next_.name=printers[index];
        selected=index;
        Run(Task::Configure,[this,form] { return Configure(form); });
    }
    void Orient(bool landscape) {
        if (!Ready() || !printer.canRotate) return;
        landscape_=landscape;
        if (printer.page.Landscape()==landscape) return;
        next_=printer;
        Run(Task::Configure,[this] { return Configure(-1,true); });
    }
    void Properties(HWND owner) {
        if (!Ready()) return;
        next_=printer;
        advanced=true;
#ifdef ZENITH_SMOKE_TESTS
        const int result=0;
#else
        const int result=next_.Advanced(owner,copies);
#endif
        advanced=false;
        if (result>0) {
            adoptOrientation_=true;
            Run(Task::Configure,[this] { return Configure(-1); });
        }
        else if (result<0) error=L"No se pudieron abrir las opciones.";
    }
    void Submit(HWND owner) {
        if (!Ready()) return;
        std::wstring output;
#ifndef ZENITH_SMOKE_TESTS
        advanced=true;
        const auto hr=printer.Output(owner,output);
        advanced=false;
        if (hr==HRESULT_FROM_WIN32(ERROR_CANCELLED)) return;
        if (FAILED(hr)) { error=L"No se pudo elegir el archivo de salida."; return; }
#endif
        outcome_=Outcome::NotSent;
        Run(Task::Send,[this,output] {
#ifdef ZENITH_SMOKE_TESTS
            outcome_=testSend && testSend(*this) ? Outcome::Sent : Outcome::NotSent;
#else
            outcome_=Spool(printer,sheet,limit,copies,cancel_,output);
#endif
            return outcome_==Outcome::Sent;
        });
    }
    void Cancel() { if (!advanced) cancel_=true; }
    // Return false once the panel can safely close.
    bool Poll() {
        if (!Busy()) return !cancel_;
        if (cancel_ && task_!=Task::Send) return false;
        if (!done_) return true;
        busy_=false;
        if (task_==Task::Send) {
            worker_.join();
            sent=ok_;
            if (outcome_==Outcome::Partial) {
                cancel_=false;
                error=L"Impresión interrumpida. Revisa la cola antes de repetir.";
            } else if (outcome_==Outcome::NotSent) error=L"No se ha enviado la foto. Revisa la impresora.";
            return !sent && !cancel_;
        }
        if (cancel_) return false;
        const bool changedInDriver=std::exchange(adoptOrientation_,false);
        if (ok_) {
            printer=std::move(next_);
            if (changedInDriver && !printer.page.Square()) landscape_=printer.page.Landscape();
        } else if (printer.page.Valid() && printer.name==next_.name) {
            // Keep the user's choice for the next printer. The preview
            // continues to show this printer's last usable sheet.
            error=L"Esta impresora no admite el ajuste.";
        }
        else {
            printer={};
            if (sheet.preview.pixels.empty()) error=L"No se pudo abrir la foto a tamaño completo.";
            else if (printers.empty()) error=L"No hay impresoras disponibles.";
            else error=L"Revisa la impresora o elige otra.";
        }
        return true;
    }
};

inline const wchar_t* Show(HWND owner,const LoadedImage& image,size_t frame,int turns,bool mirror) {
    auto job=std::make_shared<Job>();
    if (!job->Start(image,frame,turns,mirror)) return L"No se pudo preparar la foto para imprimir";
    Dialogs::Prompt prompt{Dialogs::Kind::Print,L"Imprimir foto",L"",L"Imprimir"};
    prompt.print=job.get();
    Dialogs::Show(owner,std::move(prompt));
    if (job->Busy()) job->Cancel();
    return job->sent ? L"Foto enviada a la cola de impresión" : nullptr;
}
} // namespace PhotoPrint
