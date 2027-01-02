#pragma once

// ZenithView shares controls between photos, audio and video. It loads libmpv on the first
// video or audio file and destroys the player when returning to a photo.
//
// Window layout while a video is open (all children of ZenithView's main window, bottom to top):
//   host    - receives the video (mpv creates its own child window inside it, on mpv's thread)
//   input   - solid canvas during loading, then alpha 1/255 to catch mouse input over the video, so mpv's
//             window never takes the keyboard focus from ZenithView
//   strip   - a single, full-height thumbnail surface clipped by the parent
//   preview - click-through thumbnail, created on hover
//   bottom  - floating controls and the time badge over the thumbnail
//   timeline - transparent progress layer above the controls
//   top     - layered window with the title, window buttons and messages
//   info    - optional side panel, shared with the photo viewer

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <windowsx.h>
#include <shlwapi.h>
#include <commdlg.h>
#include <d2d1.h>
#include <dwrite.h>
#include <wrl/client.h>

#include <string>
#include <vector>
#include <functional>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <algorithm>
#include <cstring>
#include <filesystem>
#include <thread>

#include <mpv/client.h>
#include "app_id.h"
#include "button_press.h"
#include "ui_draw.h"
#include "viewer_bar.h"
#include "audio_mini.h"
#include "media_menu.h"
#include "image_props.h"
#include "movie_orientation.h"
#include "movie_copy.h"
#include "audio_view.h"

constexpr UINT WM_APP_MPV_WAKEUP = WM_APP + 120;

namespace zenith_video {

using Microsoft::WRL::ComPtr;

inline std::string ToUtf8(const std::wstring& w) {
    if (w.empty()) return {};
    int n = WideCharToMultiByte(CP_UTF8, 0, w.c_str(), (int)w.size(), nullptr, 0, nullptr, nullptr);
    std::string s((size_t)n, '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.c_str(), (int)w.size(), s.data(), n, nullptr, nullptr);
    return s;
}

inline std::wstring FromUtf8(const char* s) {
    if (!s || !*s) return {};
    int n = MultiByteToWideChar(CP_UTF8, 0, s, -1, nullptr, 0);
    std::wstring w((size_t)(n > 0 ? n - 1 : 0), L'\0');
    if (n > 1) MultiByteToWideChar(CP_UTF8, 0, s, -1, w.data(), n);
    return w;
}

inline std::wstring FormatTime(double sec) {
    if (!(sec >= 0.0) || !std::isfinite(sec)) sec = 0.0;
    long long t = (long long)std::floor(sec + 0.0001);
    long long h = t / 3600, m = (t / 60) % 60, s = t % 60;
    wchar_t buf[32];
    if (h > 0) swprintf(buf, 32, L"%lld:%02lld:%02lld", h, m, s);
    else swprintf(buf, 32, L"%lld:%02lld", m, s);
    return buf;
}

// ---------------------------------------------------------------------------------------------
// libmpv, loaded on demand from the folder of ZenithView.exe
// ---------------------------------------------------------------------------------------------
struct MpvApi {
    HMODULE dll = nullptr;
    decltype(&mpv_create) create = nullptr;
    decltype(&mpv_initialize) initialize = nullptr;
    decltype(&mpv_terminate_destroy) terminate_destroy = nullptr;
    decltype(&mpv_set_option_string) set_option_string = nullptr;
    decltype(&mpv_command) command = nullptr;
    decltype(&mpv_command_ret) command_ret = nullptr;
    decltype(&mpv_free_node_contents) free_node_contents = nullptr;
    decltype(&mpv_get_property) get_property = nullptr;
    decltype(&mpv_get_property_string) get_property_string = nullptr;
    decltype(&mpv_free) free_data = nullptr;
    decltype(&mpv_set_property) set_property = nullptr;
    decltype(&mpv_set_property_string) set_property_string = nullptr;
    decltype(&mpv_observe_property) observe_property = nullptr;
    decltype(&mpv_wait_event) wait_event = nullptr;
    decltype(&mpv_set_wakeup_callback) set_wakeup_callback = nullptr;
    decltype(&mpv_error_string) error_string = nullptr;

    bool Load(std::wstring& error) {
        if (dll) return true;
        wchar_t exe[MAX_PATH * 4]{};
        DWORD n = GetModuleFileNameW(nullptr, exe, (DWORD)(sizeof(exe) / sizeof(exe[0])));
        if (n == 0 || n >= sizeof(exe) / sizeof(exe[0])) { error = L"No se encontró la carpeta de " ZENITH_TITLE; return false; }
        PathRemoveFileSpecW(exe);
        std::wstring path = std::wstring(exe) + L"\\libmpv-2.dll";
        if (GetFileAttributesW(path.c_str()) == INVALID_FILE_ATTRIBUTES) {
            error = L"Falta el motor de vídeo (libmpv-2.dll) junto a " ZENITH_FILENAME;
            return false;
        }
        // libmpv needs vulkan-1.dll (the Vulkan loader, installed with the graphics driver) just to load,
        // even though ZenithView plays through Direct3D 11. If Windows has none (no graphics driver installed,
        // some virtual machines), use the copy that ships with ZenithView. It lives in a subfolder so it never
        // replaces a newer one from the driver; once loaded, libmpv uses it.
        HMODULE vulkan = LoadLibraryExW(L"vulkan-1.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
        if (!vulkan) {
            std::wstring bundled = std::wstring(exe) + L"\\vulkan\\vulkan-1.dll";
            vulkan = LoadLibraryExW(bundled.c_str(), nullptr, LOAD_WITH_ALTERED_SEARCH_PATH);
        }
        // Full path + altered search path: never picks up a libmpv from somewhere else on the PC
        dll = LoadLibraryExW(path.c_str(), nullptr, LOAD_WITH_ALTERED_SEARCH_PATH);
        if (!dll) {
            DWORD code = GetLastError();
            if (!vulkan) {
                error = L"No se pueden reproducir vídeos: falta Vulkan (vulkan-1.dll). "
                        L"Instala o actualiza el controlador de la tarjeta gráfica, o reinstala " ZENITH_TITLE L".";
            } else if (code == ERROR_BAD_EXE_FORMAT) {
                error = L"El motor de vídeo (libmpv-2.dll) no es para este Windows de 64 bits. Reinstala " ZENITH_TITLE L".";
            } else {
                error = L"No se pudo cargar el motor de vídeo (error " + std::to_wstring(code) + L"). Reinstala " ZENITH_TITLE L".";
            }
            return false;
        }
        bool ok = true;
        auto get = [&](auto& fn, const char* name) {
            fn = reinterpret_cast<std::remove_reference_t<decltype(fn)>>(reinterpret_cast<void*>(GetProcAddress(dll, name)));
            if (!fn) ok = false;
        };
        get(create, "mpv_create");
        get(initialize, "mpv_initialize");
        get(terminate_destroy, "mpv_terminate_destroy");
        get(set_option_string, "mpv_set_option_string");
        get(command, "mpv_command");
        // Optional. Even an older engine must still be able to play a file.
        command_ret=reinterpret_cast<decltype(command_ret)>(GetProcAddress(dll,"mpv_command_ret"));
        free_node_contents=reinterpret_cast<decltype(free_node_contents)>(GetProcAddress(dll,"mpv_free_node_contents"));
        get(get_property, "mpv_get_property");
        get(get_property_string, "mpv_get_property_string");
        get(free_data, "mpv_free");
        get(set_property, "mpv_set_property");
        get(set_property_string, "mpv_set_property_string");
        get(observe_property, "mpv_observe_property");
        get(wait_event, "mpv_wait_event");
        get(set_wakeup_callback, "mpv_set_wakeup_callback");
        get(error_string, "mpv_error_string");
        if (!ok) {
            FreeLibrary(dll);
            dll = nullptr;
            error = L"La versión de libmpv-2.dll no es compatible";
        }
        return ok;
    }
};

inline MpvApi& Api() {
    static MpvApi api; // the DLL stays mapped once loaded (unloading libmpv is not supported)
    return api;
}

} // namespace zenith_video
#include "video_preview.h"
namespace zenith_video {

// ---------------------------------------------------------------------------------------------
// A layered (per-pixel alpha) child window drawn with Direct2D into a DIB
// ---------------------------------------------------------------------------------------------
struct LayeredSurface {
    HWND hwnd = nullptr;
    HDC memDC = nullptr;
    HBITMAP bmp = nullptr;
    HGDIOBJ oldBmp = nullptr;
    void* bits = nullptr;
    int w = 0, h = 0;
    ComPtr<ID2D1DCRenderTarget> rt;
    ComPtr<ID2D1SolidColorBrush> brush;
    ComPtr<ID2D1LinearGradientBrush> scrim;
    ComPtr<ID2D1RadialGradientBrush> seekLight;
    bool scrimFromBottom = false;

    void ReleaseBitmap() {
        if (memDC) {
            if (oldBmp) SelectObject(memDC, oldBmp);
            DeleteDC(memDC);
        }
        if (bmp) DeleteObject(bmp);
        memDC = nullptr; bmp = nullptr; oldBmp = nullptr; bits = nullptr; w = h = 0;
    }
    void ReleaseTarget() {
        seekLight.Reset();
        scrim.Reset();
        brush.Reset();
        rt.Reset();
    }
    void Release() {
        ReleaseBitmap();
        ReleaseTarget();
    }

    bool Begin(ID2D1Factory* f, int width, int height, float dpi, float scrimDips) {
        if (width <= 0 || height <= 0) return false;
        if (width != w || height != h || !memDC) {
            ReleaseBitmap();
            BITMAPINFO bi{};
            bi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
            bi.bmiHeader.biWidth = width;
            bi.bmiHeader.biHeight = -height;
            bi.bmiHeader.biPlanes = 1;
            bi.bmiHeader.biBitCount = 32;
            bi.bmiHeader.biCompression = BI_RGB;
            HDC screen = GetDC(nullptr);
            memDC = CreateCompatibleDC(screen);
            ReleaseDC(nullptr, screen);
            if (!memDC) return false;
            bmp = CreateDIBSection(memDC, &bi, DIB_RGB_COLORS, &bits, nullptr, 0);
            if (!bmp) { ReleaseBitmap(); return false; }
            oldBmp = SelectObject(memDC, bmp);
            w = width; h = height;
        }
        if (!rt) {
            D2D1_RENDER_TARGET_PROPERTIES props = D2D1::RenderTargetProperties(
                D2D1_RENDER_TARGET_TYPE_DEFAULT,
                D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED));
            if (FAILED(f->CreateDCRenderTarget(&props, &rt))) return false;
            rt->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE); // no ClearType on transparent pixels
            rt->CreateSolidColorBrush(Palette::TextPrimary(), &brush);
            D2D1_GRADIENT_STOP stops[2] = {
                { 0.0f, Palette::CanvasBg(.72f) },
                { 1.0f, Palette::CanvasBg(0.f) }
            };
            ComPtr<ID2D1GradientStopCollection> col;
            if (SUCCEEDED(rt->CreateGradientStopCollection(stops, 2, &col))) {
                rt->CreateLinearGradientBrush(D2D1::LinearGradientBrushProperties(D2D1::Point2F(0, 0), D2D1::Point2F(0, 1)), col.Get(), &scrim);
            }
        }
        rt->SetDpi(dpi, dpi);
        RECT rc{ 0, 0, w, h };
        if (FAILED(rt->BindDC(memDC, &rc))) return false;
        if (scrim) {
            float hd = h * 96.0f / dpi;
            if (scrimFromBottom) {
                scrim->SetStartPoint(D2D1::Point2F(0, hd));
                scrim->SetEndPoint(D2D1::Point2F(0, (std::max)(0.0f, hd - scrimDips)));
            } else {
                scrim->SetStartPoint(D2D1::Point2F(0, 0));
                scrim->SetEndPoint(D2D1::Point2F(0, scrimDips));
            }
        }
        rt->BeginDraw();
        rt->SetTransform(D2D1::Matrix3x2F::Identity());
        rt->Clear(D2D1::ColorF(0, 0, 0, 0));
        return true;
    }

    // A soft patch of light on the existing rail, independent of the frame
    // decoder. Reuse the brush while the pointer and playhead move.
    void LightTrack(float x, D2D1_RECT_F rail) {
        using namespace D2D1;
        constexpr float radius=38.f;
        const auto center=Point2F(x,(rail.top+rail.bottom)*.5f);
        if (!seekLight) {
            const D2D1_GRADIENT_STOP stops[]{
                {0.f,ColorF(0xffffff)}, {.23f,ColorF(0xffffff,.79f)},
                {.52f,ColorF(0xffffff,.34f)}, {.80f,ColorF(0xffffff,.055f)}, {1.f,ColorF(0xffffff,0.f)}
            };
            ComPtr<ID2D1GradientStopCollection> shades;
            if (FAILED(rt->CreateGradientStopCollection(stops,(UINT)std::size(stops),&shades)) ||
                FAILED(rt->CreateRadialGradientBrush(RadialGradientBrushProperties(
                    center,Point2F(),radius,6.5f),shades.Get(),&seekLight))) return;
        }
        rail.left=(std::max)(rail.left,x-radius);
        rail.right=(std::min)(rail.right,x+radius);
        seekLight->SetCenter(center);
        seekLight->SetRadiusY(6.5f);
        seekLight->SetOpacity(.13f);
        rt->FillRectangle(RectF(rail.left,center.y-6.5f,rail.right,center.y+6.5f),seekLight.Get());
        seekLight->SetRadiusY(16.f);
        seekLight->SetOpacity(.31f);
        rt->FillRectangle(rail,seekLight.Get());
    }

#ifdef ZENITH_SMOKE_TESTS
    int presentedAlpha = -1;
#endif
    bool EndAndPresent(BYTE opacity = 255) {
        HRESULT hr = rt->EndDraw();
        if (FAILED(hr)) {
            if (hr == D2DERR_RECREATE_TARGET) ReleaseTarget();
            return false;
        }
        SIZE sz{ w, h };
        POINT src{ 0, 0 };
        BLENDFUNCTION bf{ AC_SRC_OVER, 0, opacity, AC_SRC_ALPHA };
        const BOOL ok = UpdateLayeredWindow(hwnd, nullptr, nullptr, &sz, memDC, &src, 0, &bf, ULW_ALPHA);
#ifdef ZENITH_SMOKE_TESTS
        presentedAlpha = ok ? bf.SourceConstantAlpha : -1;
#endif
        return ok!=FALSE;
    }
};

struct TrackInfo {
    long long id = 0;
    std::string type;          // "video" / "audio" / "sub"
    std::wstring title;
    std::wstring lang;
    std::wstring codec;
    bool selected = false;
    bool external = false;
};

class VideoMode {
#ifdef ZENITH_SMOKE_TESTS
    friend struct ::CaptionTests;
#endif
public:
    // What the video mode needs from the rest of ZenithView
    struct Host {
        const Appearance::Style* accent=nullptr;
        std::function<void(UINT)> chooseAccent;
        std::function<void(UINT)> photoFolders;
        std::function<void()> openIPhone;
        std::function<bool()> findingPhotos;
        std::function<void(int)> navigate;              // previous (-1) / next (+1) file of the folder
        std::function<int()> fileCount;
        std::function<std::wstring()> indexText;        // "3 / 10" (empty for a single file)
        std::function<void()> toggleFullscreen;
        std::function<bool()> isFullscreen;
        std::function<void()> minimize;
        std::function<void()> toggleMaximize;
        std::function<bool()> isMaximized;
        std::function<void()> close;
        std::function<int(POINT)> frameHitTest;         // main-window client px -> HTCAPTION / HTLEFT / ... / HTCLIENT
        std::function<void(double, bool)> volumeChanged;
        std::function<void()> revealInExplorer;
        std::function<int()> bottomInset;               // requested strip height, in physical pixels
        std::function<void(ID2D1RenderTarget*, ID2D1SolidColorBrush*, float)> paintStrip;
        std::function<void(const ViewerBar::Motion&)> scheduleStrip;
        std::function<bool()> stripScheduled;
        std::function<bool()> thumbnailsOn;
        std::function<void()> toggleThumbnails;
        AudioMini::Window* mini=nullptr;
        const std::vector<std::wstring>* audioFiles=nullptr;
        AudioView::Queue* audioQueue=nullptr;
        std::function<void(WPARAM,LPARAM)> audioEvent;
        std::function<void(size_t,size_t)> reorder;
        std::function<void()> toggleCompact,rememberMini;
        std::function<bool()> thumbnailPressed;
        std::function<void()> copyVideo;
        std::function<void()> orientationSaved;
        std::function<void(const std::wstring&)> copySaved;
        std::function<void()> toggleInfo;
        std::function<bool()> showInfo;
        std::function<void(ID2D1RenderTarget*, ID2D1SolidColorBrush*, bool)> paintInfo;
        std::function<bool(POINT)> hoverInfo;
    };

    explicit VideoMode(Host host) : host_(std::move(host)) {}
    ~VideoMode() { Close(); }
    VideoMode(const VideoMode&) = delete;
    VideoMode& operator=(const VideoMode&) = delete;

    bool IsActive() const { return mpv_ != nullptr; }
    bool IsAudio() const { return audioOnly_; }
    bool ListVisible() const { return scene_.motion.to>0; }
    void RevealTrack(){
        if(!audioOnly_||!host_.audioQueue||Compact())return;
        RECT r{};GetClientRect(inputWnd_,&r);
        scene_.Measure(Dip(r.right),Dip(r.bottom));
        scene_.Reveal(host_.audioQueue->count,host_.audioQueue->current);
        InvalidateRect(inputWnd_,nullptr,FALSE);
    }
    void ToggleList(){
        if(!audioOnly_)return;
        if(scene_.Scrolling())EndAudioGesture(false,-1);
        scene_.motion.Aim(!ListVisible(),ViewerBar::Milliseconds());
        if(ListVisible())RevealTrack();
        StartAnim();DrawBottom();
    }
    bool AudioEnded(LPARAM serial) const {
        return audioOnly_ && loaded_ && serial==audioSerial_ && eof_ && !scene_.grabbing &&
               !buttonPress_.Pressed(ItemSeek) && errorText_.empty();
    }
    void RestartAudio(bool automatic){
        if(!audioOnly_||!loaded_)return;
        const bool play=automatic||!Paused();
        seekSent_=-1;SeekAbsolute(0);eof_=false;
        if(play){Api().set_property_string(mpv_,"pause","no");paused_=false;}
        StartAnim();DrawBottom();
    }
    bool Compact() const { return host_.mini && host_.mini->active; }
    int StripPixels() const { return stripPx_; }
    void AdvanceStripFrame() { OnAnimTimer(); }
    void RefreshStrip() {
        stripDirty_=true;
        if (stripPx_ && !stripMotion_.Moving()) PaintStrip();
    }
    void StripChanged() {
        Activity();
        UpdateStrip(true);
        if (audioOnly_) InvalidateRect(inputWnd_,nullptr,FALSE);
        DrawBottom();
        DrawInfo();
    }
    void ContinueStrip(float shown) {
        stripMotion_.Reset(std::clamp(shown,0.f,1.f));
    }
    // Both the strip and the player report points in the parent's client space.
    // A layer moving under a stationary mouse must not restart the idle timer.
    bool PointerActivity(POINT pc) {
        if (pc.x == lastMouse_.x && pc.y == lastMouse_.y) return false;
        lastMouse_ = pc;
        Activity();
        return true;
    }
    const std::wstring& Path() const { return path_; }
    bool MenuOpen() const { return menuOpen_; }

    bool CancelButtonPress() {
        HidePreview();
        if(scene_.press!=-1){EndAudioGesture(false,-1);return true;}
        if (miniGrab_) {
            if (Compact() && miniMoved_) host_.mini->Slide(parent_,miniStartLeft_);
            miniGrab_=miniMoved_=false;
        }
        if (!buttonPress_.Active()) return false;
        const bool top = buttonPress_.Owns(topWnd_);
        const bool seek = buttonPress_.Pressed(ItemSeek);
        buttonPress_.Cancel();
        if (seek) FinishScrub(false);
        draggingVolume_=false;
        if (top) DrawTop(); else DrawBottom();
        return true;
    }

    // Opens (or switches to) a video. The first call loads libmpv-2.dll.
    bool Open(HWND parent, const std::wstring& path, float dpi, double volume, bool muted, std::wstring& error,
              double startAt = 0.0, bool startPaused = false) {
        if (!Api().Load(error)) return false;
        parent_ = parent;
        dpi_ = dpi;
        if (!mpv_) {
            if (!CreateDeviceIndependent()) { error = L"No se pudo iniciar el dibujo de los controles"; return false; }
            if (!CreateWindows()) { DestroyWindows(); error = L"No se pudo crear la ventana de vídeo"; return false; }
            if (!StartMpv(volume, muted, error)) { DestroyWindows(); return false; }
        }
        SetWaitingForFrame(true);
        const bool nextAudio=IsAudioFile(path);
        ResetFileState(audioOnly_ && nextAudio);
        path_ = path;
        audioOnly_=nextAudio;
        if (audioOnly_) {
            audioTitle_=std::filesystem::path(path).stem().wstring();
            audioFormat_=AudioView::Format(path);
            stripMotion_.Reset(0);
        }else{
            scene_.library.Clear();
        }
        InvalidateRect(inputWnd_,nullptr,FALSE);
        movie_=Edit::Movie::Open(path);
        // A reflected track can look like a 180-degree rotation to mpv.
        // Decide before the first frame and keep that policy until unload.
        if (movie_.Reflected() && !BeginReflectedTrack()) {
            ResetFileState();
            error=L"No se pudo mostrar el espejo del archivo";
            return false;
        }
        pendingSeek_ = startAt > 0 ? startAt : 0.0;
        ResetZoom(); // zoom and pan are mpv options: they would carry over to the next file
        std::string u = ToUtf8(path);
        const char* cmd[] = { "loadfile", u.c_str(), "replace", nullptr };
        if (Api().command(mpv_, cmd) < 0) {
            error = audioOnly_ ? L"No se pudo abrir el audio" : L"No se pudo abrir el vídeo";
            return false;
        }
        Api().set_property_string(mpv_, "pause", startPaused ? "yes" : "no");
        // mpv can omit the notification if pause already had this value.
        paused_=startPaused;
        // A file change replaces the contents of the existing toolbar. It
        // must never run the two-phase return from the idle progress line.
        ShowFileControls();
        Activity();
        Layout();
        if(audioOnly_)RevealTrack();
        // The first frame of the controls is already presented before a
        // newly created player can cover the photo underneath.
        constexpr UINT reveal=SWP_NOZORDER | SWP_NOACTIVATE | SWP_NOMOVE | SWP_NOSIZE | SWP_SHOWWINDOW;
        SetWindowPos(inputWnd_,nullptr,0,0,0,0,reveal);
        UpdateWindow(inputWnd_);
        SetWindowPos(hostWnd_,nullptr,0,0,0,0,reveal);
        return true;
    }

    // Destroys the player and its windows: back to zero cost for photos.
    void Close() {
        HidePreview();
        scene_.library.Clear();
        if (mpv_) {
            mpv_handle* h = mpv_;
            mpv_ = nullptr;
            Api().set_wakeup_callback(h, nullptr, nullptr);
            SetWaitingForFrame(true);
            if (hostWnd_) ShowWindow(hostWnd_, SW_HIDE);
            TerminatePlayer(h);
        }
        DestroyWindows();
        ResetFileState();
        path_.clear();
        toastText_.clear();
        toastAlpha_ = 0.0f;
        hudAlpha_ = 0.0f;
        hudMotion_.Reset(0);
        stripMotion_.Reset(0);
        stripPx_ = stripFullPx_ = controlsInset_ = 0;
        pinControls_ = false;
    }

    void Layout() {
        if (!parent_ || !hostWnd_) return;
        HidePreview();
        if (Compact()) {
            speedMenu_=false;
            ShowFileControls();
            ContinueStrip(0);
            UpdateStrip(true);
            if (topWnd_) ShowWindow(topWnd_,SW_HIDE);
        }
        RECT rc{};
        GetClientRect(parent_, &rc);
        int cw = rc.right, ch = ControlsHeight();
        int topH = Px(kTopH), botH = (std::min)(ch, Px(kBotH));
        HDWP dwp = BeginDeferWindowPos(4);
        dwp = DeferWindowPos(dwp, hostWnd_, HWND_BOTTOM, 0, 0, cw, rc.bottom, SWP_NOACTIVATE);
        dwp = DeferWindowPos(dwp, inputWnd_, nullptr, 0, 0, cw, rc.bottom, SWP_NOACTIVATE | SWP_NOZORDER);
        dwp = DeferWindowPos(dwp, bottomWnd_, nullptr, 0, ch - botH, cw, botH, SWP_NOACTIVATE | SWP_NOZORDER);
        dwp = DeferWindowPos(dwp, topWnd_, nullptr, 0, 0, cw, topH, SWP_NOACTIVATE | SWP_NOZORDER);
        if (dwp) EndDeferWindowPos(dwp);
        UpdateStrip(true);
        if (audioOnly_) InvalidateRect(inputWnd_,nullptr,FALSE);
        ClampPan();
        PushZoom();
        UpdateSubtitleMargin(true);
        RedrawAll();
        DrawInfo();
    }

    // True when the click being handled is the one that closed one of our menus: Windows passes that
    // click on to the window under it, and it must not pause the video or press anything.
    bool ClickClosedMenu() const {
        return menuDismissTick_ != 0 && (LONG)((DWORD)GetMessageTime() - menuDismissTick_) <= 0;
    }

    void SetDpi(float dpi) {
        dpi_ = dpi;
        Layout();
    }

    void RefreshHeader() { RedrawAll(); }

    void DrawInfo(bool refresh = false) {
        if (Compact() || !loaded_ || !host_.showInfo || !host_.showInfo() || !host_.paintInfo) {
            if (info_.hwnd) {
                ShowWindow(info_.hwnd,SW_HIDE);
                info_.Release();
            }
            return;
        }
        if (!factory_ || !parent_) return;
        RECT rc{};
        GetClientRect(parent_,&rc);
        const int width=(std::min)((int)rc.right,Px(400));
        if (width<=0 || rc.bottom<=0) return;
        if (!info_.hwnd) {
            info_.hwnd=CreateWindowExW(WS_EX_LAYERED | WS_EX_NOPARENTNOTIFY | WS_EX_NOACTIVATE,
                ZENITH_APP_ID L"VideoOverlay", L"", WS_CHILD | WS_CLIPSIBLINGS,
                0,0,width,rc.bottom,parent_,nullptr,GetModuleHandleW(nullptr),this);
            if (!info_.hwnd) return;
            SetWindowPos(info_.hwnd,HWND_TOP,0,0,0,0,SWP_NOACTIVATE | SWP_NOMOVE | SWP_NOSIZE);
        }
        if (!info_.Begin(factory_.Get(),width,rc.bottom,dpi_,0)) return;
        host_.paintInfo(info_.rt.Get(),info_.brush.Get(),refresh);
        info_.EndAndPresent();
        if (!IsWindowVisible(info_.hwnd)) ShowWindow(info_.hwnd,SW_SHOWNA);
    }

    // Read the current file only when opening or refreshing the information
    // panel. No second decoder or shell thumbnail pass on a network drive.
    std::vector<PropSection> Details() const {
        if (!mpv_ || !loaded_) return {};
        PropSection video{L"VÍDEO",{}}, audio{L"AUDIO",{}}, tags{L"GRABACIÓN",{}}, file{L"ARCHIVO",{}};
        auto add = [](PropSection& s, const wchar_t* name, const std::wstring& value) {
            if (!value.empty()) s.rows.push_back({name, value});
        };
        auto dimensions = [](int64_t w, int64_t h) -> std::wstring {
            if (w<=0 || h<=0) return {};
            return std::to_wstring(w)+L" × "+std::to_wstring(h)+L" px";
        };
        const auto original = dimensions(Integer("width"), Integer("height"));
        const auto display = dimensions(Integer("dwidth"), Integer("dheight"));
        add(video, L"Dimensiones", original);
        if (display != original) add(video, L"En pantalla", display);
        double duration=0, fps=0;
        if (Api().get_property(mpv_, "duration", MPV_FORMAT_DOUBLE, &duration)>=0 && duration>0)
            add(audioOnly_ ? audio : video, L"Duración", FormatTime(duration));
        if (Api().get_property(mpv_, "container-fps", MPV_FORMAT_DOUBLE, &fps)>=0 && fps>0) {
            std::wostringstream rate;
            rate << std::setprecision(5) << fps << L" fps";
            auto text=rate.str();
            std::replace(text.begin(),text.end(),L'.',L',');
            add(video, L"Frecuencia", text);
        }
        add(video, L"Códec", Property("video-format"));
        add(video, L"Espacio de color", Property("video-params/primaries"));
        const auto sourceRotation = movie_.Valid() ? movie_.Angle() : Integer("video-dec-params/rotate");
        if (sourceRotation) add(video, L"Giro de origen", std::to_wstring(sourceRotation)+L"°");
        if (rotation_ && !movie_.Valid()) add(video, L"Giro del visor", std::to_wstring(rotation_)+L"°");
        if (mirrored_) add(video, L"Espejo", L"Horizontal");
        if (audioOnly_) {
            video.rows.clear();
            add(audio,L"Título",audioTitle_);
            add(audio,L"Artista",audioArtist_);
            add(audio,L"Álbum",Property("metadata/by-key/album"));
        }
        add(audio, L"Códec", Property("audio-codec-name"));
        add(audio, L"Canales", AudioView::Channels(Property("audio-params/hr-channels")));
        const auto hz = Integer("audio-params/samplerate");
        if (hz>0) add(audio, L"Muestreo", std::to_wstring(hz)+L" Hz");
        auto metadata = [&](const char* key, const char* alternative) {
            auto value=Property(key);
            return value.empty() ? Property(alternative) : value;
        };
        add(tags, L"Fecha", metadata("metadata/by-key/com.apple.quicktime.creationdate","metadata/by-key/creation_time"));
        add(tags, L"Fabricante", metadata("metadata/by-key/com.apple.quicktime.make","metadata/by-key/make"));
        add(tags, L"Modelo", metadata("metadata/by-key/com.apple.quicktime.model","metadata/by-key/model"));
        const std::filesystem::path path(path_);
        add(file, L"Nombre", path.filename().wstring());
        add(file, L"Formato", Property("file-format"));
        const auto bytes=Integer("file-size");
        if (bytes>0) add(file, L"Tamaño", FormatBytesHuman(bytes));
        add(file, L"Carpeta", path.parent_path().wstring());
        std::vector<PropSection> result;
        for (auto s : {&video,&audio,&tags,&file})
            if (!s->rows.empty()) result.push_back(std::move(*s));
        return result;
    }

    // Messages from ZenithView (e.g. "Enviado a la Papelera") shown over the video
    void Toast(const std::wstring& text) { if (IsActive()) ShowToast(text); }

    // Current position, to resume after something had to close the file (e.g. a cancelled delete)
    double Position() const { return loaded_ ? timePos_ : 0.0; }
    bool Paused() const { return paused_ || eof_; }

    // Keyboard shortcuts while a video is open. Returns false for keys ZenithView itself should handle.
    bool HandleKey(WPARAM vk, bool ctrl, bool shift) {
        if (!mpv_) return false;
        if (buttonPress_.Pressed(ItemSeek) &&
            (vk==VK_SPACE || vk=='K' || vk==VK_LEFT || vk==VK_RIGHT)) return true;
        if (ctrl && vk=='Z') { UndoVideo(); return true; }
        if (speedMenu_ && vk == VK_ESCAPE) { CloseSpeedMenu(); return true; }
        if (const UINT cmd = MediaMenu::Shortcut(vk, ctrl)) {
            MediaCommand(cmd);
            return true;
        }
        switch (vk) {
            case VK_SPACE: case 'K': TogglePause(); return true;
            case VK_LEFT:  SeekRelative(ctrl ? -30.0 : shift ? -1.0 : -5.0, shift); return true;
            case VK_RIGHT: SeekRelative(ctrl ? 30.0 : shift ? 1.0 : 5.0, shift); return true;
            case VK_UP:    ChangeVolume(+5.0); return true;
            case VK_DOWN:  ChangeVolume(-5.0); return true;
            case 'M':      ToggleMute(); return true;
            case VK_PRIOR: if (host_.navigate) host_.navigate(-1); return true;
            case VK_NEXT:  if (host_.navigate) host_.navigate(+1); return true;
            case VK_OEM_COMMA:
                if (shift) StepSpeed(-1); else if (!audioOnly_) { Command({ "frame-back-step" }); Activity(); }
                return true;
            case VK_OEM_PERIOD:
                if (shift) StepSpeed(1); else if (!audioOnly_) { Command({ "frame-step" }); Activity(); }
                return true;
            // Zoom, same keys as photos
            case VK_ADD: case VK_OEM_PLUS: ZoomBy(1.25, 0.0, 0.0); return true;
            case VK_SUBTRACT: case VK_OEM_MINUS: ZoomBy(1.0 / 1.25, 0.0, 0.0); return true;
            case '0': case VK_NUMPAD0: ZoomFit(); return true;
            case '1': case VK_NUMPAD1: Zoom100(); return true;
            case 'S': if (!ctrl && !audioOnly_) { CycleTrack("sub", L"Subtítulos"); return true; } return false;
            case 'A': if (!ctrl) { CycleTrack("audio", L"Audio"); return true; } return false;
            default: return false;
        }
    }

    // Wheel over the picture zooms at the cursor (like photos); over the controls bar it changes the volume
    void OnWheel(int delta, POINT screenPt) {
        if (!mpv_ || scene_.Scrolling()) return;
        bool overBar = false;
        if (bottomWnd_ && IsWindowVisible(bottomWnd_) && hudAlpha_ > 0.01f) {
            RECT br{};
            GetWindowRect(bottomWnd_, &br);
            const auto bar = Bar();
            overBar = screenPt.x >= br.left + Px(bar.box.left) && screenPt.x < br.left + Px(bar.box.right) &&
                      screenPt.y >= br.top + Px(bar.Seek().top) && screenPt.y < br.top + Px(bar.box.bottom);
        }
        if(!overBar && audioOnly_ && ListVisible() && !Compact() && host_.audioQueue){
            POINT pc=screenPt;
            ScreenToClient(inputWnd_,&pc);
            if(Dip(pc.y)>=scene_.top && Dip(pc.y)<scene_.bottom){
                scene_.scroll-=delta*AudioView::Scene::Row*3.f/WHEEL_DELTA;
                scene_.Clamp(host_.audioQueue->count);
                scene_.hover=AudioHit(pc);
                InvalidateRect(inputWnd_,nullptr,FALSE);
                return;
            }
        }
        if (overBar || !CanZoom()) {
            ChangeVolume(delta > 0 ? 5.0 : -5.0);
            return;
        }
        POINT pt = screenPt;
        ScreenToClient(hostWnd_, &pt);
        RECT rc{};
        GetClientRect(hostWnd_, &rc);
        ZoomBy(delta > 0 ? 1.18 : 1.0 / 1.18, pt.x - rc.right * 0.5, pt.y - rc.bottom * 0.5);
    }

private:
    // ---- sizes (DIPs) ----
    static constexpr float kTopH = 88.0f;      // title bar + room for messages
    static constexpr float kTopBarH = 36.0f;
    static constexpr float kBotH = 136.0f;
    static constexpr double kSpeeds[] = { .5, 1., 1.25, 1.5, 2. };
    static constexpr ULONGLONG kIdleMs = 3000;
    static constexpr ULONGLONG kFadeOutMs = 50;
    static constexpr ULONGLONG kReturnMs = kFadeOutMs + 100;
    static constexpr float kWinBtnW = 44.0f;
    static constexpr float kWinBtnH = 34.0f;
    static constexpr UINT_PTR kTimerAnim = 1;
    static constexpr UINT_PTR kTimerPreview = 2;
    static constexpr UINT_PTR kTimerHover = 3;

    enum Item { ItemNone, ItemPrev, ItemPlay, ItemNext, ItemVolume, ItemVolSlider, ItemSeek, ItemSubs,
                ItemAudio, ItemInfo, ItemShuffle, ItemRepeat, ItemSpeed, ItemFullscreen, ItemCompact, ItemThumbs, ItemOptions, ItemWinMore, ItemWinMin, ItemWinMax, ItemWinClose,
                ItemRate0, ItemRate1, ItemRate2, ItemRate3, ItemRate4 };
    static_assert(ItemRate4 - ItemRate0 + 1 == std::size(kSpeeds));
    struct HudItem { Item id; D2D1_RECT_F r; const wchar_t* tip; };

    enum class Part { Input, Top, Bottom };

    int Px(float dips) const { return (int)std::lround(dips * dpi_ / 96.0f); }
    float Dip(int px) const { return px * 96.0f / dpi_; }

    // ---------------------------------------------------------------------------------------
    // mpv
    // ---------------------------------------------------------------------------------------
    static void LocaleLanguages(std::string& out) {
        wchar_t two[16]{}, three[16]{};
        GetLocaleInfoEx(LOCALE_NAME_USER_DEFAULT, LOCALE_SISO639LANGNAME, two, 16);
        GetLocaleInfoEx(LOCALE_NAME_USER_DEFAULT, LOCALE_SISO639LANGNAME2, three, 16);
        out.clear();
        if (*two) out += ToUtf8(two);
        if (*three) { if (!out.empty()) out += ","; out += ToUtf8(three); }
        if (out.find("en") == std::string::npos) { if (!out.empty()) out += ","; out += "en,eng"; }
    }

    bool StartMpv(double volume, bool muted, std::wstring& error) {
        auto& api = Api();
        mpv_ = api.create();
        if (!mpv_) { error = L"No se pudo crear el reproductor de vídeo"; return false; }
        auto opt = [&](const char* k, const char* v) { api.set_option_string(mpv_, k, v); };
        char wid[32];
        snprintf(wid, sizeof(wid), "%lld", (long long)(intptr_t)hostWnd_);
        opt("wid", wid);
        opt("config", "no");                 // never read an mpv.conf from the user's profile
        opt("terminal", "no");
        opt("idle", "yes");
        opt("keep-open", "yes");             // stop on the last frame instead of closing
        opt("force-window", "yes");
        opt("input-default-bindings", "no"); // ZenithView handles keyboard and mouse
        opt("input-vo-keyboard", "no");
        opt("input-cursor", "no");
        opt("cursor-autohide", "no");
        opt("osc", "no");
        opt("load-scripts", "no");
        opt("ytdl", "no");
        opt("osd-level", "0");
        opt("audio-client-name", ZENITH_NAME);
#ifdef ZENITH_SMOKE_TESTS
        opt("ao","null"); // Decode and advance normally even on a CI worker without speakers.
#endif
        opt("title", "${?media-title:${media-title} - }" ZENITH_NAME);
        opt("hwdec", "auto-safe");           // GPU decoding when it is reliable
        char canvas[8]{};
        snprintf(canvas,sizeof(canvas),"#%06X",Palette::CanvasRGB);
        opt("background-color",canvas);
        opt("background","color");
        opt("border-background","color");
        opt("volume-max", "100");
        opt("sub-auto", "fuzzy");            // also load "video.es.srt" next to the video
        std::string langs;
        LocaleLanguages(langs);
        opt("alang", langs.c_str());
        opt("slang", langs.c_str());
        char vol[32];
        snprintf(vol, sizeof(vol), "%d", (int)std::lround(std::clamp(volume, 0.0, 100.0)));
        opt("volume", vol);
        opt("mute", muted ? "yes" : "no");

        if (api.initialize(mpv_) < 0) {
            api.terminate_destroy(mpv_);
            mpv_ = nullptr;
            error = L"No se pudo iniciar el reproductor de vídeo";
            return false;
        }
        api.observe_property(mpv_, 1, "time-pos", MPV_FORMAT_DOUBLE);
        api.observe_property(mpv_, 2, "duration", MPV_FORMAT_DOUBLE);
        api.observe_property(mpv_, 3, "pause", MPV_FORMAT_FLAG);
        api.observe_property(mpv_, 4, "eof-reached", MPV_FORMAT_FLAG);
        api.observe_property(mpv_, 5, "volume", MPV_FORMAT_DOUBLE);
        api.observe_property(mpv_, 6, "mute", MPV_FORMAT_FLAG);
        api.observe_property(mpv_, 7, "track-list", MPV_FORMAT_NODE);
        api.observe_property(mpv_, 8, "dwidth", MPV_FORMAT_INT64);
        api.observe_property(mpv_, 9, "dheight", MPV_FORMAT_INT64);
        api.observe_property(mpv_, 10, "speed", MPV_FORMAT_DOUBLE);
        subMargin_ = 34;          // mpv's default sub-margin-y
        subsRaised_ = false;
        wakeupPending_ = false;
        api.set_wakeup_callback(mpv_, &VideoMode::WakeupThunk, this);
        return true;
    }

    // mpv destroys its video window on its own thread; that window is a child of ours, so Windows may need
    // this (UI) thread to answer messages meanwhile. Wait on another thread and keep answering them.
    static void TerminatePlayer(mpv_handle* h) {
        HANDLE done = CreateEventW(nullptr, TRUE, FALSE, nullptr);
        if (!done) { Api().terminate_destroy(h); return; }
        std::thread t([h, done] { Api().terminate_destroy(h); SetEvent(done); });
        for (;;) {
            DWORD r = MsgWaitForMultipleObjects(1, &done, FALSE, INFINITE, QS_SENDMESSAGE);
            if (r != WAIT_OBJECT_0 + 1) break;
            MSG m;
            PeekMessageW(&m, nullptr, 0, 0, PM_NOREMOVE | PM_QS_SENDMESSAGE); // answers sent messages only
        }
        t.join();
        CloseHandle(done);
    }

    static void WakeupThunk(void* d) {
        // Runs on an mpv thread: only post a message (once until it is handled)
        auto* self = static_cast<VideoMode*>(d);
        bool expected = false;
        if (self->wakeupPending_.compare_exchange_strong(expected, true)) {
            HWND h = self->inputWnd_;
            if (h) PostMessageW(h, WM_APP_MPV_WAKEUP, 0, 0);
        }
    }

    void ProcessEvents() {
        wakeupPending_ = false;
        if (!mpv_) return;
        auto& api = Api();
        bool redrawBottom = false, redrawTop = false, refreshInfo = false;
        for (int guard = 0; guard < 1000; ++guard) {
            mpv_event* e = api.wait_event(mpv_, 0);
            if (!e || e->event_id == MPV_EVENT_NONE) break;
            switch (e->event_id) {
            case MPV_EVENT_PROPERTY_CHANGE: {
                auto* p = static_cast<mpv_event_property*>(e->data);
                switch (e->reply_userdata) {
                case 1: {
                    if (scene_.grabbing || buttonPress_.Pressed(ItemSeek) || GetTickCount64()<settlingUntil_) break;
                    double v = (p->format == MPV_FORMAT_DOUBLE) ? *static_cast<double*>(p->data) : 0.0;
                    double old = timePos_;
                    Sample(v,GetTickCount64());
                    if (paused_ || (hudAlpha_ > 0.01f && std::floor(old) != std::floor(timePos_))) redrawBottom = true;
                    break;
                }
                case 2: duration_ = (p->format == MPV_FORMAT_DOUBLE) ? *static_cast<double*>(p->data) : 0.0; redrawBottom = true; StartAnim(); break;
                case 3:
                    if (scene_.grabbing || buttonPress_.Pressed(ItemSeek)) break;
                    paused_ = (p->format == MPV_FORMAT_FLAG) && *static_cast<int*>(p->data);
                    clockPos_ = timePos_;
                    clockTick_ = GetTickCount64();
                    redrawBottom = true;
                    Activity();
                    break;
                case 4: {
                    const bool ended=(p->format==MPV_FORMAT_FLAG)&&*static_cast<int*>(p->data);
                    if(ended&&!eof_&&loaded_&&audioOnly_&&host_.audioEvent&&!scene_.grabbing&&!buttonPress_.Pressed(ItemSeek))
                        host_.audioEvent(2,audioSerial_);
                    eof_=ended;redrawBottom=true;if(eof_)Activity();break;
                }
                case 5: if (p->format == MPV_FORMAT_DOUBLE) volume_ = *static_cast<double*>(p->data); redrawBottom = true; break;
                case 6: muted_ = (p->format == MPV_FORMAT_FLAG) && *static_cast<int*>(p->data); redrawBottom = true; break;
                case 7: ParseTracks(p); redrawBottom = refreshInfo = true; break;
                case 8: width_ = (p->format == MPV_FORMAT_INT64) ? *static_cast<int64_t*>(p->data) : 0; redrawTop = true; ClampPan(); PushZoom(); break;
                case 9: height_ = (p->format == MPV_FORMAT_INT64) ? *static_cast<int64_t*>(p->data) : 0; redrawTop = true; ClampPan(); PushZoom(); break;
                case 10: if (p->format == MPV_FORMAT_DOUBLE) speed_ = *static_cast<double*>(p->data); redrawBottom = true; StartAnim(); break;
                }
                break;
            }
            case MPV_EVENT_START_FILE:
                eof_=false;
                // Rapid navigation can leave a restart event for the previous
                // file in the queue. Cover the new entry until its own frame.
                loaded_=false;
                SetWaitingForFrame(true);
                break;
            case MPV_EVENT_FILE_LOADED:
                loaded_ = true;
                refreshInfo = true;
                Activity();
                errorText_.clear();
                if (pendingSeek_ > 0.0) {
                    char buf[32];
                    snprintf(buf, sizeof(buf), "%.3f", pendingSeek_);
                    Command({ "seek", buf, "absolute+exact" });
                    pendingSeek_ = 0.0;
                }
                redrawTop = redrawBottom = true;
                break;
            case MPV_EVENT_PLAYBACK_RESTART:
                // FILE_LOADED can arrive before the first frame is presented.
                if (loaded_) SetWaitingForFrame(false);
                // Discard position events queued by earlier previews. A restart
                // for a superseded frame must not unlock the final seek.
                if (settlingUntil_ && loaded_) {
                    int seeking=0;
                    if (api.get_property(mpv_,"seeking",MPV_FORMAT_FLAG,&seeking)>=0 && !seeking) {
                        settlingUntil_=0;
                        clockTick_=GetTickCount64();
                        redrawBottom=true;
                    }
                }
                break;
            case MPV_EVENT_VIDEO_RECONFIG:
            case MPV_EVENT_AUDIO_RECONFIG:
                refreshInfo = true;
                if (e->event_id==MPV_EVENT_VIDEO_RECONFIG) KeepFocusOnViewer();
                break;
            case MPV_EVENT_END_FILE: {
                auto* ef = static_cast<mpv_event_end_file*>(e->data);
                if (ef && ef->reason == MPV_END_FILE_REASON_ERROR) {
                    SetWaitingForFrame(true);
                    if (audioOnly_) {
                        errorText_ = L"No se pudo reproducir este archivo de audio";
                    } else if (movie_.truncated) {
                        errorText_ = L"Vídeo incompleto. Falta parte del archivo.";
                    } else {
                        errorText_ = L"No se pudo reproducir este vídeo";
                        const char* why = api.error_string(ef->error);
                        if (why && *why) errorText_ += L" (" + FromUtf8(why) + L")";
                    }
                    loaded_ = false;
                    refreshInfo = true;
                    Activity();
                    redrawTop = redrawBottom = true;
                }
                break;
            }
            default: break;
            }
        }
        if (redrawTop) DrawTop();
        if (redrawBottom) DrawBottom();
        if (refreshInfo) {
            if (audioOnly_ && loaded_) RefreshAudio();
            DrawInfo(true);
        }
    }

    void ParseTracks(mpv_event_property* p) {
        tracks_.clear();
        if (p->format != MPV_FORMAT_NODE || !p->data) return;
        auto* root = static_cast<mpv_node*>(p->data);
        if (root->format != MPV_FORMAT_NODE_ARRAY || !root->u.list) return;
        for (int i = 0; i < root->u.list->num; ++i) {
            mpv_node& item = root->u.list->values[i];
            if (item.format != MPV_FORMAT_NODE_MAP || !item.u.list) continue;
            TrackInfo t;
            for (int k = 0; k < item.u.list->num; ++k) {
                const char* key = item.u.list->keys[k];
                mpv_node& v = item.u.list->values[k];
                if (!strcmp(key, "id") && v.format == MPV_FORMAT_INT64) t.id = v.u.int64;
                else if (!strcmp(key, "type") && v.format == MPV_FORMAT_STRING) t.type = v.u.string;
                else if (!strcmp(key, "title") && v.format == MPV_FORMAT_STRING) t.title = FromUtf8(v.u.string);
                else if (!strcmp(key, "lang") && v.format == MPV_FORMAT_STRING) t.lang = FromUtf8(v.u.string);
                else if (!strcmp(key, "codec") && v.format == MPV_FORMAT_STRING) t.codec = FromUtf8(v.u.string);
                else if (!strcmp(key, "selected") && v.format == MPV_FORMAT_FLAG) t.selected = v.u.flag != 0;
                else if (!strcmp(key, "external") && v.format == MPV_FORMAT_FLAG) t.external = v.u.flag != 0;
            }
            tracks_.push_back(std::move(t));
        }
    }

    void Command(std::initializer_list<const char*> args) {
        if (!mpv_) return;
        std::vector<const char*> v(args);
        v.push_back(nullptr);
        Api().command(mpv_, v.data());
    }

    void TogglePause() {
        if (!mpv_ || !loaded_) return;
        lastToggleRestarted_ = eof_;
        if (eof_) {
            Command({ "seek", "0", "absolute+exact" });
            Api().set_property_string(mpv_, "pause", "no");
        } else {
            Command({ "cycle", "pause" });
        }
        Activity();
    }

    void SeekRelative(double sec, bool exact) {
        if (!mpv_ || !loaded_) return;
        char buf[32];
        snprintf(buf, sizeof(buf), "%.3f", sec);
        Command({ "seek", buf, exact ? "relative+exact" : "relative" });
        Activity();
    }

    void SeekAbsolute(double sec) {
        if (!mpv_ || !loaded_ || duration_ <= 0.0) return;
        sec = std::clamp(sec, 0.0, duration_);
        timePos_=sec;
        // A click already sought on press. Releasing at the same position
        // must not make the decoder seek a second time and restart playback.
        if (sec==seekSent_) return;
        seekSent_=sec;
        char buf[32];
        snprintf(buf, sizeof(buf), "%.3f", sec);
        Command({ "seek", buf, "absolute+exact" });
        clockPos_ = sec;
        clockTick_ = lastSeekTick_ = GetTickCount64();
        // Clear on PLAYBACK_RESTART, including while held. Limit the guard
        // for formats that never notify for an already displayed frame.
        settlingUntil_=clockTick_+750;
    }

    void SetVolume(double v, bool notify) {
        if (!mpv_) return;
        v = std::clamp(v, 0.0, 100.0);
        Api().set_property(mpv_, "volume", MPV_FORMAT_DOUBLE, &v);
        volume_ = v;
        if (muted_ && v > 0.0) { int f = 0; Api().set_property(mpv_, "mute", MPV_FORMAT_FLAG, &f); muted_ = false; }
        if (notify && host_.volumeChanged) host_.volumeChanged(volume_, muted_);
    }

    void ChangeVolume(double delta) {
        SetVolume(volume_ + delta, true);
        ShowToast(L"Volumen " + std::to_wstring((int)std::lround(volume_)) + L" %");
        Activity();
        DrawBottom();
    }

    void ToggleMute() {
        if (!mpv_) return;
        int f = muted_ ? 0 : 1;
        Api().set_property(mpv_, "mute", MPV_FORMAT_FLAG, &f);
        muted_ = f != 0;
        if (host_.volumeChanged) host_.volumeChanged(volume_, muted_);
        ShowToast(muted_ ? L"Silenciado" : L"Sonido activado");
        Activity();
        DrawBottom();
    }

    void StepSpeed(int step) {
        int i = 0;
        for (int j=1; j<(int)std::size(kSpeeds); ++j)
            if (std::abs(kSpeeds[j]-speed_) < std::abs(kSpeeds[i]-speed_)) i = j;
        SetSpeed(kSpeeds[std::clamp(i+step,0,(int)std::size(kSpeeds)-1)]);
    }

    void SetSpeed(double s) {
        if (!mpv_) return;
        const auto now = GetTickCount64();
        clockPos_ = DisplayTime(now);
        clockTick_ = now;
        Api().set_property(mpv_, "speed", MPV_FORMAT_DOUBLE, &s);
        speed_ = s;
        ShowToast(L"Velocidad " + SpeedLabel(s));
        Activity();
        DrawBottom();
    }

    // ---- Zoom and pan (mpv's video-zoom / video-pan-x / video-pan-y) ----
    // zoom_ is relative to "fit in the window" (1 = fit); pan is a fraction of the zoomed video size.
    bool CanZoom() const { return !audioOnly_ && loaded_ && width_ > 0 && height_ > 0 && hostWnd_; }
    bool IsZoomed() const { return CanZoom() && std::fabs(zoom_ - 1.0) > 0.001; }

    double FitScale() const { // screen px per video px when the video fits the area
        if (width_ <= 0 || height_ <= 0 || !hostWnd_) return 1.0;
        RECT rc{};
        GetClientRect(hostWnd_, &rc);
        double f = (std::min)(rc.right / (double)width_, rc.bottom / (double)height_);
        return f > 0.0 ? f : 1.0;
    }
    double MinZoom() const { return (std::min)(1.0, 1.0 / FitScale()); }   // fit, or real size if smaller
    double MaxZoom() const { return (std::max)(4.0, 16.0 / FitScale()); }  // up to 16 video px per screen px

    void ClampPan() {
        if (!CanZoom()) { panX_ = panY_ = 0.0; return; }
        RECT rc{};
        GetClientRect(hostWnd_, &rc);
        double fit = FitScale();
        auto clampAxis = [](double& p, double size, double win) {
            if (size <= win + 0.5) { p = 0.0; return; }   // smaller than the window: centered
            double lim = (size - win) / (2.0 * size);    // never leave an empty border
            p = std::clamp(p, -lim, lim);
        };
        clampAxis(panX_, width_ * fit * zoom_, rc.right);
        clampAxis(panY_, height_ * fit * zoom_, rc.bottom);
    }

    void PushZoom() {
        if (!mpv_) return;
        double z = std::log2(zoom_ > 0.0 ? zoom_ : 1.0);
        if (z != pushedZoom_) { Api().set_property(mpv_, "video-zoom", MPV_FORMAT_DOUBLE, &z); pushedZoom_ = z; }
        if (panX_ != pushedPanX_) { double v = panX_; Api().set_property(mpv_, "video-pan-x", MPV_FORMAT_DOUBLE, &v); pushedPanX_ = v; }
        if (panY_ != pushedPanY_) { double v = panY_; Api().set_property(mpv_, "video-pan-y", MPV_FORMAT_DOUBLE, &v); pushedPanY_ = v; }
    }

    void ResetZoom() {
        zoom_ = zoomTarget_ = 1.0;
        panX_ = panY_ = 0.0;
        zoomAnim_ = false;
        pushedZoom_ = pushedPanX_ = pushedPanY_ = std::nan("");
        PushZoom();
    }

    // New zoom keeping the point at (ax, ay) px from the area's center under the cursor
    void ZoomAt(double newZoom, double ax, double ay) {
        if (!CanZoom()) return;
        double fit = FitScale();
        double w0 = width_ * fit * zoom_, h0 = height_ * fit * zoom_;
        double w1 = width_ * fit * newZoom, h1 = height_ * fit * newZoom;
        panX_ = ax / w1 - ax / w0 + panX_;
        panY_ = ay / h1 - ay / h0 + panY_;
        zoom_ = newZoom;
        ClampPan();
        PushZoom();
        if (hudAlpha_ > 0.01f) DrawTop(); // the header shows the zoom
    }

    void ZoomBy(double factor, double ax, double ay) {
        if (!CanZoom()) return;
        double base = zoomAnim_ ? zoomTarget_ : zoom_;
        double target = std::clamp(base * factor, MinZoom(), MaxZoom());
        if (std::fabs(target - zoom_) < 1e-4) return;
        AnimateZoomTo(target, ax, ay);
    }

    void AnimateZoomTo(double target, double ax, double ay) {
        zoomTarget_ = target;
        zoomAnchorX_ = ax;
        zoomAnchorY_ = ay;
        zoomAnim_ = true;
        SetAnimInterval(15);
        ShowZoomToast(target);
    }

    void ZoomFit() {
        if (!CanZoom()) return;
        zoomAnim_ = false;
        zoom_ = zoomTarget_ = 1.0;
        panX_ = panY_ = 0.0;
        PushZoom();
        ShowZoomToast(1.0);
    }

    void Zoom100() {
        if (!CanZoom()) return;
        AnimateZoomTo(std::clamp(1.0 / FitScale(), MinZoom(), MaxZoom()), 0.0, 0.0);
    }

    void PanBy(int dxPx, int dyPx) {
        double fit = FitScale();
        panX_ = panStartX_ + dxPx / (width_ * fit * zoom_);
        panY_ = panStartY_ + dyPx / (height_ * fit * zoom_);
        ClampPan();
        PushZoom();
    }

    int ZoomPercent(double z) const { return (int)std::lround(FitScale() * z * 100.0); } // vs. real video pixels

    void ShowZoomToast(double z) {
        std::wstring t = std::fabs(z - 1.0) < 0.001 ? L"Ajustado a la ventana" : L"Zoom " + std::to_wstring(ZoomPercent(z)) + L" %";
        ShowToast(t);
    }

    static std::wstring SpeedLabel(double s) {
        wchar_t buf[32];
        if (std::fabs(s - std::round(s)) < 0.001) swprintf(buf, 32, L"%d×", (int)std::lround(s));
        else {
            swprintf(buf, 32, L"%.2f", s);
            std::wstring t = buf;
            while (!t.empty() && t.back() == L'0') t.pop_back();
            for (auto& c : t) if (c == L'.') c = L','; // Spanish decimal comma
            return t + L"×";
        }
        return buf;
    }

    std::wstring TrackLabel(const TrackInfo& t, int ordinal) const {
        std::wstring s;
        if (!t.title.empty()) s = t.title;
        if (!t.lang.empty()) s += (s.empty() ? L"" : L" · ") + t.lang;
        if (s.empty()) s = L"Pista " + std::to_wstring(ordinal);
        if (!t.codec.empty()) s += L"  [" + t.codec + L"]";
        if (t.external) s += L"  (archivo)";
        return s;
    }

    int CountTracks(const char* type) const {
        int n = 0;
        for (auto& t : tracks_) if (t.type == type) ++n;
        return n;
    }

    void SelectTrack(const char* type, long long id) {
        if (!mpv_) return;
        const char* prop = !strcmp(type, "sub") ? "sid" : "aid";
        if (id <= 0) Api().set_property_string(mpv_, prop, "no");
        else { std::string v = std::to_string(id); Api().set_property_string(mpv_, prop, v.c_str()); }
    }

    void CycleTrack(const char* type, const wchar_t* what) {
        std::vector<const TrackInfo*> list;
        int sel = -1;
        for (auto& t : tracks_) if (t.type == type) { if (t.selected) sel = (int)list.size(); list.push_back(&t); }
        if (list.empty()) { ShowToast(std::wstring(what) + L": no hay pistas"); return; }
        bool isSub = !strcmp(type, "sub");
        int next = sel + 1;
        if (next >= (int)list.size()) next = isSub ? -1 : 0;   // subtitles cycle through "off" too
        if (next < 0) { SelectTrack(type, 0); ShowToast(std::wstring(what) + L": desactivados"); }
        else { SelectTrack(type, list[next]->id); ShowToast(std::wstring(what) + L": " + TrackLabel(*list[next], next + 1)); }
        Activity();
    }

    int64_t Integer(const char* key) const {
        int64_t value=0;
        return Api().get_property(mpv_,key,MPV_FORMAT_INT64,&value)>=0 ? value : 0;
    }

    std::wstring Property(const char* key) const {
        char* value=Api().get_property_string(mpv_,key);
        if (!value) return {};
        std::wstring result=FromUtf8(value);
        Api().free_data(value);
        return result;
    }

    bool SetMirrorFilter(int angle, bool enable) {
        // mpv filters see source pixels before the display rotation. A
        // vertical flip there becomes a horizontal mirror on a portrait clip.
        const int source=(int)Integer("video-dec-params/rotate");
        const bool sideways = (source+angle)%180 != 0;
        const char* filter = sideways ? "@zenith-mirror:vflip" : "@zenith-mirror:hflip";
        auto set = [&](const char* key, const char* value) {
            return Api().set_property_string(mpv_,key,value)>=0;
        };
        if (enable && !mirrored_ && !set("hwdec","auto-copy")) return false;
        // This player runs without mpv.conf or user scripts. The only vf
        // installed by the viewer is this reversible preview filter.
        if (!set("vf",enable ? filter : "")) {
            if (!mirrored_) set("hwdec","auto-safe");
            return false;
        }
        if (!enable) set("hwdec","auto-safe");
        return true;
    }

    bool SetDisplay(int angle,bool mirror) {
        auto rotate=[&](int n) {
            return Api().set_property_string(mpv_,"video-rotate",std::to_string(n).c_str())>=0;
        };
        if (angle!=rotation_ && !rotate(angle)) return false;
        if ((mirror || mirrored_) && !SetMirrorFilter(angle,mirror)) {
            rotate(rotation_);
            return false;
        }
        rotation_=angle;
        mirrored_=mirror;
        ResetZoom();
        return true;
    }

    bool SetTrackPixels(UINT orientation) {
        if (Api().set_property_string(mpv_,"vf",Edit::Movie::PixelFilter(orientation))<0) return false;
        mirrored_=Edit::Movie::IsReflection(orientation);
        ResetZoom();
        return true;
    }

    bool BeginReflectedTrack() {
        // Do not combine a relative correction with a decoder's guessed
        // rotation. In particular removing hflip must give identity, even
        // if the decoder reopens after the on-disk matrix has changed.
        explicitTrack_=true;
        auto& api=Api();
        return api.set_property_string(mpv_,"video-rotate","no")>=0 &&
               api.set_property_string(mpv_,"hwdec","auto-copy")>=0 &&
               SetTrackPixels(movie_.orientation);
    }

    void ApplyMovieEdit(UINT cmd,bool undo=false) {
        HidePreview();
        const bool flip=cmd==MediaMenu::Mirror;
        const int turns=flip ? 0 : cmd==MediaMenu::Right ? 1 : -1;
        const int oldAngle=rotation_;
        const bool oldMirror=mirrored_;
        const int angle=(rotation_+90*(mirrored_ ? -turns : turns)+360)%360;
        const UINT target=ComposeOrientation(movie_.orientation,turns,flip);
        if (!(explicitTrack_ ? SetTrackPixels(target) : SetDisplay(angle,mirrored_!=flip))) {
            ShowToast(L"No se pudo aplicar el cambio"); return;
        }
        if (!movie_.Valid()) {
            ShowToast(L"Solo vista · No hay orientación compatible en este archivo");
        } else {
            const auto prior=movie_.raw;
            const auto result=movie_.Save(path_,target,undo ? undoMatrix_ : movie_.Encode(target));
            if (result!=Edit::Movie::Result::Saved) {
                if (explicitTrack_) SetTrackPixels(movie_.orientation);
                else SetDisplay(oldAngle,oldMirror);
                using Result=Edit::Movie::Result;
                ShowToast(result==Result::CheckFile ? L"Error de escritura · Comprueba el archivo" :
                          result==Result::Busy ? L"No se guardó · Otra aplicación bloquea el vídeo" :
                          result==Result::Changed ? L"El vídeo ha cambiado · Vuelve a abrirlo" :
                          L"No se guardó · Comprueba los permisos del vídeo");
                return;
            }
            undoMatrix_=prior;
            undoCmd_=undo ? 0 : flip ? MediaMenu::Mirror : turns>0 ? MediaMenu::Left : MediaMenu::Right;
            if (host_.orientationSaved) host_.orientationSaved();
            ShowToast(undo ? L"Cambio deshecho" : movie_.Reflected() ?
                      L"Espejo por orientación · Algunos visores pueden mostrarlo girado" :
                      L"Guardado sin recomprimir · Ctrl+Z para deshacer");
        }
        DrawInfo(true);
    }

    void UndoVideo() {
        if (loaded_ && mpv_ && undoCmd_) ApplyMovieEdit(undoCmd_,true);
        else if (loaded_ && mpv_ && canUnmirror_) MirrorVideo(true);
        else ShowToast(L"No hay cambios que deshacer");
    }

    void MirrorVideo(bool undo=false,bool keepCurrent=false) {
        HidePreview();
        const auto source=path_;
        auto track=movie_;
        if (!track.stamp.Matches(source)) {
            ShowToast(L"El vídeo ha cambiado · Vuelve a abrirlo antes de voltear");
            return;
        }
        if (!Edit::Writable(source)) {
            ShowToast(L"Vídeo de solo lectura · Puedes guardar una copia compatible");
            return;
        }
        const bool paused=paused_ || eof_;
        const auto position=Position();
        const bool oldMirror=mirrored_;
        const bool previousUndo=canUnmirror_;
        if (!paused) Api().set_property_string(mpv_,"pause","yes");
        if (!keepCurrent) track.orientation=ComposeOrientation(track.orientation,0,true);
        const bool preview=!keepCurrent &&
            (explicitTrack_ ? SetTrackPixels(track.orientation) : SetDisplay(rotation_,!oldMirror));
        Edit::MovieCopy copy(source,track,duration_);
        copy.Run(parent_,keepCurrent);
        if (!IsActive() || path_!=source) return;
        if (!copy.Ready()) {
            if (preview) {
                if (explicitTrack_) SetTrackPixels(movie_.orientation);
                else SetDisplay(rotation_,oldMirror);
            }
            if (!paused) Api().set_property_string(mpv_,"pause","no");
            if (copy.error) ShowToast(copy.error);
            else ShowToast(L"Cancelado · Se conserva el original");
            return;
        }

        // Release the player's file handle without destroying the video UI.
        // Another reader can still veto replacement. Reopen the unchanged
        // source in that case, with no second file left in the folder.
        SetWaitingForFrame(true);
        Command({"stop"});
        int idle=0;
        const auto until=GetTickCount64()+750;
        while (GetTickCount64()<until) {
            if (Api().get_property(mpv_,"idle-active",MPV_FORMAT_FLAG,&idle)>=0 && idle) break;
            Sleep(5);
        }
        const bool committed=copy.Commit();
        std::wstring error;
        if (!Open(parent_,source,dpi_,volume_,muted_,error,position,paused)) {
            ShowToast(error);
            return;
        }
        canUnmirror_=committed ? !undo && !keepCurrent : (previousUndo && track.stamp==movie_.stamp);
        if (host_.orientationSaved) host_.orientationSaved();
        RefreshStrip();
        if (!committed) ShowToast(copy.error ? copy.error : L"No se pudo sustituir el vídeo");
        else if (keepCurrent) ShowToast(L"Espejo fijado sin pérdida en el mismo vídeo");
        else ShowToast(undo ? L"Espejo deshecho sin pérdida" : L"Espejo guardado sin pérdida · Ctrl+Z para deshacer");
    }

    void ExportVideo(bool lossless) {
        if (!Edit::CanExport(path_,movie_)) return;
        if (Edit::EncoderPath().empty()) {
            ShowToast(L"Para crear una copia necesitas FFmpeg en Archivos de programa");
            return;
        }
        const auto source=path_;
        const auto track=movie_;
        const bool resume=!paused_ && !eof_;
        if (resume) Api().set_property_string(mpv_,"pause","yes");
        const auto destination=Edit::ChooseCopyPath(parent_,source,lossless);
        if (!destination.empty()) {
            Edit::MovieCopy copy(source,track,destination,lossless,duration_);
            copy.Run(parent_);
            if (copy.saved) {
                if (host_.copySaved) host_.copySaved(destination);
                ShowToast(lossless ? L"Copia sin pérdida verificada · HEVC" : L"Copia compatible guardada · H.264");
            } else if (copy.error) {
                Dialogs::Show(parent_,{Dialogs::Kind::Error,L"No se pudo guardar la copia",copy.error});
            } else ShowToast(L"Copia cancelada");
        }
        if (resume && IsActive() && path_==source) Api().set_property_string(mpv_,"pause","no");
        Activity();
    }

    const Appearance::Style& AccentStyle() const {
        static const Appearance::Style fallback;
        return host_.accent ? *host_.accent : fallback;
    }

    void MediaCommand(UINT cmd) {
        Activity();
        if (cmd==MediaMenu::OpenIPhone) {
            if (host_.openIPhone) host_.openIPhone();
            return;
        }
        if (cmd==MediaMenu::PhotoFolders || cmd==MediaMenu::StopSearch) {
            if (host_.photoFolders) host_.photoFolders(cmd);
            return;
        }
        if (MediaMenu::WindowCommand(parent_,cmd)) return;
        if (MediaMenu::IsColor(cmd)) {
            if (host_.chooseAccent) host_.chooseAccent(cmd);
            if (audioOnly_) InvalidateRect(inputWnd_,nullptr,FALSE);
            Activity();
            DrawBottom();
            return;
        }
        if (cmd==MediaMenu::Copy) { if (host_.copyVideo) host_.copyVideo(); return; }
        if (cmd==MediaMenu::Info) { if (host_.toggleInfo) host_.toggleInfo(); return; }
        if (audioOnly_) return;
        if (!loaded_ || !mpv_) {
            if (cmd==MediaMenu::Mirror) ShowToast(L"Espera a que se abra el vídeo y vuelve a pulsar H");
            return;
        }
        if (cmd==MediaMenu::CopyH264 || cmd==MediaMenu::CopyLossless) {
            ExportVideo(cmd==MediaMenu::CopyLossless);
            return;
        }
        if (cmd==MediaMenu::Mirror && Edit::CanExport(path_,movie_)) {
            MirrorVideo();
            return;
        }
        if (cmd==MediaMenu::FixMirror && movie_.Reflected() && Edit::CanExport(path_,movie_)) {
            MirrorVideo(false,true);
            return;
        }
        if (cmd==MediaMenu::Mirror || cmd==MediaMenu::Left || cmd==MediaMenu::Right) ApplyMovieEdit(cmd);
    }

    void ResetFileState(bool keepAudioDrawing=false) {
        HidePreview();
        ++audioSerial_;
        if(scene_.press!=-1)EndAudioGesture(false,-1);
        scene_.hover=-1;
        // Consecutive tracks share the same window and device. Avoid rebuilding
        // the conic highlights, covers and brush collection for every skip.
        if(!keepAudioDrawing){
            scene_.ResetDrawing();
            audioTarget_.Reset();
            scene_.waves.clear();
            scene_.wasRunning=false;
        }
        audioOnly_=false;
        audioTitle_.clear();
        audioArtist_.clear();
        audioFormat_.clear();
        if (bottomWnd_) KillTimer(bottomWnd_,kTimerPreview);
        if (buttonPress_.Pressed(ItemSeek)) buttonPress_.Cancel();
        resumeAfterSeek_=false;
        settlingUntil_=lastSeekTick_=0;
        movie_={};
        undoCmd_=0;
        canUnmirror_=false;
        if (mpv_ && (mirrored_ || explicitTrack_)) SetMirrorFilter(0,false);
        if (mpv_ && (rotation_ || explicitTrack_)) Api().set_property_string(mpv_,"video-rotate","0");
        explicitTrack_=false;
        rotation_=0;
        mirrored_=false;
        loaded_ = false;
        timePos_ = 0.0;
        clockPos_ = 0;
        clockTick_ = 0;
        speedMenu_ = false;
        duration_ = 0.0;
        eof_ = false;
        paused_ = false;
        width_ = height_ = 0;
        tracks_.clear();
        errorText_.clear();
        draggingSeek_ = draggingVolume_ = false;
    }

    void KeepFocusOnViewer() {
        // mpv's own window (inside the host) must never take the keyboard from ZenithView
        if (!hostWnd_) return;
        HWND mpvWnd = FindWindowExW(hostWnd_, nullptr, L"mpv", nullptr);
        if (mpvWnd && IsWindowEnabled(mpvWnd)) EnableWindow(mpvWnd, FALSE);
        if (parent_ && GetForegroundWindow() == parent_ && GetFocus() != parent_) SetFocus(parent_);
    }

    // ---------------------------------------------------------------------------------------
    void RefreshAudio() {
        auto title=Property("metadata/by-key/title");
        if (!title.empty()) audioTitle_=std::move(title);
        audioArtist_=Property("metadata/by-key/artist");
        audioFormat_=AudioView::Format(path_,Integer("audio-params/samplerate"),Property("audio-params/hr-channels"));
        if (inputWnd_) InvalidateRect(inputWnd_,nullptr,FALSE);
    }

    bool PaintAudio(HDC dc) {
        RECT area{};
        if (!factory_ || !dwrite_ || !GetClientRect(inputWnd_,&area) || !area.right || !area.bottom) return false;
        if(Compact()){Palette::FillCanvas(dc,area);return true;}
        if(!host_.audioFiles||!host_.audioQueue)return false;
        if (!audioTarget_) {
            const auto props=D2D1::RenderTargetProperties(D2D1_RENDER_TARGET_TYPE_DEFAULT,
                D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM,D2D1_ALPHA_MODE_IGNORE));
            if (FAILED(factory_->CreateDCRenderTarget(&props,&audioTarget_))) return false;
        }
        audioTarget_->SetDpi(dpi_,dpi_);
        if (FAILED(audioTarget_->BindDC(dc,&area))) return false;
        ComPtr<ID2D1SolidColorBrush> ink;
        if (FAILED(audioTarget_->CreateSolidColorBrush(Palette::TextPrimary(),&ink))) return false;
        audioTarget_->BeginDraw();
        const auto now=ViewerBar::Milliseconds();
        scene_.Draw(audioTarget_.Get(),factory_.Get(),dwrite_.Get(),ink.Get(),AccentStyle(),
            *host_.audioFiles,host_.audioQueue->current,audioTitle_,audioArtist_,duration_,
            scene_.grabbing?timePos_:DisplayTime(GetTickCount64()),
            loaded_&&!Paused()&&!scene_.grabbing&&!buttonPress_.Pressed(ItemSeek),now,speed_);
        const auto result=audioTarget_->EndDraw();
        if (FAILED(result)){scene_.ResetDrawing();audioTarget_.Reset();}
        return SUCCEEDED(result);
    }

    // Windows
    // ---------------------------------------------------------------------------------------
    // Keep the controls and thumbnail strip interactive above the existing
    // input layer. Only the player below it is hidden during file switches.
    void SetWaitingForFrame(bool waiting) {
        if (inputWnd_ && waiting!=waitingForFrame_ &&
            SetLayeredWindowAttributes(inputWnd_,0,waiting || audioOnly_ ? 255 : 1,LWA_ALPHA))
            waitingForFrame_=waiting;
    }

    static LRESULT CALLBACK HostProc(HWND h, UINT m, WPARAM w, LPARAM l) {
        if (m == WM_ERASEBKGND) {
            RECT rc; GetClientRect(h, &rc);
            Palette::FillCanvas((HDC)w,rc);
            return 1;
        }
        if (m == WM_NCHITTEST) return HTTRANSPARENT;
        return DefWindowProcW(h, m, w, l);
    }

    static LRESULT CALLBACK OverlayProc(HWND h, UINT m, WPARAM w, LPARAM l) {
        if (m == WM_NCCREATE) {
            auto* cs = reinterpret_cast<CREATESTRUCTW*>(l);
            SetWindowLongPtrW(h, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(cs->lpCreateParams));
        }
        auto* self = reinterpret_cast<VideoMode*>(GetWindowLongPtrW(h, GWLP_USERDATA));
        if (self) return self->OverlayMsg(h, m, w, l);
        return DefWindowProcW(h, m, w, l);
    }

    bool CreateWindows() {
        HINSTANCE inst = GetModuleHandleW(nullptr);
        static bool registered = false;
        if (!registered) {
            WNDCLASSEXW wc{ sizeof(wc) };
            wc.lpfnWndProc = HostProc;
            wc.hInstance = inst;
            wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
            wc.lpszClassName = ZENITH_APP_ID L"VideoHost";
            RegisterClassExW(&wc);
            WNDCLASSEXW oc{ sizeof(oc) };
            oc.style = CS_DBLCLKS;
            oc.lpfnWndProc = OverlayProc;
            oc.hInstance = inst;
            oc.hCursor = nullptr; // set in WM_SETCURSOR (hidden while watching)
            oc.hbrBackground = CreateSolidBrush(Palette::CanvasRef);
            oc.lpszClassName = ZENITH_APP_ID L"VideoOverlay";
            RegisterClassExW(&oc);
            registered = true;
        }
        RECT rc{};
        GetClientRect(parent_, &rc);
        hostWnd_ = CreateWindowExW(WS_EX_NOPARENTNOTIFY, ZENITH_APP_ID L"VideoHost", L"", WS_CHILD | WS_CLIPCHILDREN | WS_CLIPSIBLINGS,
                                   0, 0, rc.right, rc.bottom, parent_, nullptr, inst, nullptr);
        inputWnd_ = CreateWindowExW(WS_EX_LAYERED | WS_EX_NOPARENTNOTIFY, ZENITH_APP_ID L"VideoOverlay", L"", WS_CHILD | WS_CLIPSIBLINGS,
                                    0, 0, rc.right, rc.bottom, parent_, nullptr, inst, this);
        strip_.hwnd = CreateWindowExW(WS_EX_LAYERED | WS_EX_NOPARENTNOTIFY, ZENITH_APP_ID L"VideoOverlay", L"", WS_CHILD | WS_CLIPSIBLINGS,
                                     0, rc.bottom, rc.right, 1, parent_, nullptr, inst, this);
        bottomWnd_ = CreateWindowExW(WS_EX_LAYERED | WS_EX_NOPARENTNOTIFY, ZENITH_APP_ID L"VideoOverlay", L"", WS_CHILD | WS_CLIPSIBLINGS,
                                     0, 0, rc.right, 10, parent_, nullptr, inst, this);
        topWnd_ = CreateWindowExW(WS_EX_LAYERED | WS_EX_NOPARENTNOTIFY, ZENITH_APP_ID L"VideoOverlay", L"", WS_CHILD | WS_CLIPSIBLINGS,
                                  0, 0, rc.right, 10, parent_, nullptr, inst, this);
        // A thin click-through layer lets the playhead advance without redrawing
        // the controls, the thumbnails or the video frame.
        timelineWnd_ = CreateWindowExW(WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_NOACTIVATE | WS_EX_NOPARENTNOTIFY,
            L"STATIC", L"", WS_CHILD | WS_CLIPSIBLINGS, 0, 0, rc.right, 10, parent_, nullptr, inst, nullptr);
        if (!hostWnd_ || !inputWnd_ || !strip_.hwnd || !bottomWnd_ || !topWnd_ || !timelineWnd_) return false;
        SetWaitingForFrame(true);
        top_.hwnd = topWnd_;
        bottom_.hwnd = bottomWnd_;
        timeline_.hwnd = timelineWnd_;
        SetWindowPos(hostWnd_, HWND_BOTTOM, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
        SetWindowPos(inputWnd_, HWND_TOP, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
        SetWindowPos(strip_.hwnd, HWND_TOP, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
        SetWindowPos(bottomWnd_, HWND_TOP, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
        SetWindowPos(timelineWnd_, HWND_TOP, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
        SetWindowPos(topWnd_, HWND_TOP, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
        return true;
    }

    void DestroyWindows() {
        HidePreview();
        preview_.Release();
        if (preview_.hwnd) DestroyWindow(preview_.hwnd);
        preview_.hwnd=nullptr;
        buttonPress_.Cancel();
        if (inputWnd_) KillTimer(inputWnd_, kTimerAnim);
        animTimer_ = false;
        top_.Release();
        bottom_.Release();
        timeline_.Release();
        info_.Release();
        strip_.Release();
        HWND wnds[] = { info_.hwnd, topWnd_, bottomWnd_, timelineWnd_, strip_.hwnd, inputWnd_, hostWnd_ };
        strip_.hwnd=nullptr;
        info_.hwnd = nullptr;
        topWnd_ = bottomWnd_ = timelineWnd_ = inputWnd_ = hostWnd_ = nullptr;
        waitingForFrame_=false;
        scene_.ResetDrawing();
        audioTarget_.Reset();
        for (HWND w : wnds) if (w) DestroyWindow(w);
        top_.hwnd = bottom_.hwnd = timeline_.hwnd = nullptr;
        lastRailY_ = -1;
        // New windows next time: forget the mouse state of these ones
        tracking_[0] = tracking_[1] = tracking_[2] = false;
        hoverPart_ = Part::Input;
        hoverItem_ = ItemNone;
        lastMouse_ = POINT{ -1, -1 };
        menuOpen_ = false;
    }

    // ---------------------------------------------------------------------------------------
    // Drawing
    // ---------------------------------------------------------------------------------------
    bool CreateDeviceIndependent() {
        if (factory_) return true;
        if (FAILED(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, factory_.GetAddressOf()))) return false;
        if (FAILED(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory), reinterpret_cast<IUnknown**>(dwrite_.GetAddressOf())))) return false;
        auto fmt = [&](DWRITE_FONT_WEIGHT wt, float sz, DWRITE_TEXT_ALIGNMENT ha, ComPtr<IDWriteTextFormat>& out) {
            dwrite_->CreateTextFormat(UiFontFamily(), nullptr, wt, DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, sz, L"", &out);
            if (out) {
                out->SetTextAlignment(ha);
                out->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
                out->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
            }
        };
        fmt(DWRITE_FONT_WEIGHT_SEMI_BOLD, 12.5f, DWRITE_TEXT_ALIGNMENT_LEADING, tfTitle_);
        fmt(DWRITE_FONT_WEIGHT_NORMAL, 12.5f, DWRITE_TEXT_ALIGNMENT_CENTER, tfUi_);
        fmt(DWRITE_FONT_WEIGHT_SEMI_BOLD, 12.5f, DWRITE_TEXT_ALIGNMENT_CENTER, tfUiBold_);
        fmt(DWRITE_FONT_WEIGHT_NORMAL, 12.5f, DWRITE_TEXT_ALIGNMENT_LEADING, tfTime_);
        if (!tfTitle_ || !tfUi_ || !tfTime_ || !tfUiBold_) return false;
        if (tfTitle_) {
            ComPtr<IDWriteInlineObject> ell;
            if (SUCCEEDED(dwrite_->CreateEllipsisTrimmingSign(tfTitle_.Get(), &ell))) {
                DWRITE_TRIMMING tr{ DWRITE_TRIMMING_GRANULARITY_CHARACTER, 0, 0 };
                tfTitle_->SetTrimming(&tr, ell.Get());
            }
        }
        // Play triangle and speaker shapes
        auto poly = [&](std::initializer_list<D2D1_POINT_2F> pts, ComPtr<ID2D1PathGeometry>& out) {
            if (FAILED(factory_->CreatePathGeometry(&out))) return;
            ComPtr<ID2D1GeometrySink> sink;
            if (FAILED(out->Open(&sink))) { out.Reset(); return; }
            auto it = pts.begin();
            sink->BeginFigure(*it, D2D1_FIGURE_BEGIN_FILLED);
            for (++it; it != pts.end(); ++it) sink->AddLine(*it);
            sink->EndFigure(D2D1_FIGURE_END_CLOSED);
            sink->Close();
        };
        poly({ D2D1::Point2F(-4.5f, -7.5f), D2D1::Point2F(7.5f, 0.0f), D2D1::Point2F(-4.5f, 7.5f) }, playGeo_);
        poly({ D2D1::Point2F(-8.0f, -2.6f), D2D1::Point2F(-4.4f, -2.6f), D2D1::Point2F(0.2f, -6.6f),
               D2D1::Point2F(0.2f, 6.6f), D2D1::Point2F(-4.4f, 2.6f), D2D1::Point2F(-8.0f, 2.6f) }, speakerGeo_);
        return true;
    }

    float HudW() const { RECT rc{}; if (parent_) GetClientRect(parent_, &rc); return Dip(rc.right); }

    struct BarFrame {
        float extension; // 0 at the lower edge, 1 docked to the toolbar
        BYTE opacity;
        bool outgoing;
    };

    // On wake, swap positions only at zero opacity. If input interrupts the
    // descent, fade the last frame in place instead of completing the slide.
    static BarFrame RevealFrame(ULONGLONG elapsed, float from) {
        const bool outgoing = elapsed < kFadeOutMs;
        const float t = outgoing ? 1.f - float(elapsed)/kFadeOutMs :
            (std::min)(1.f,float(elapsed-kFadeOutMs)/(kReturnMs-kFadeOutMs));
        const float smooth = t*t*(3-2*t);
        return {outgoing ? from : 1.f, (BYTE)std::lround(255*smooth), outgoing};
    }

    BarFrame CurrentFrame() const {
        return hudMotion_.Moving() && hudMotion_.to == 1.f ? returnFrame_ : BarFrame{hudAlpha_,255,false};
    }

    ViewerBar::Layout Bar() const {
        const float h = Dip((std::min)(Px(kBotH), ControlsHeight()));
        ViewerBar::Layout bar(HudW(), h);
        if (Compact()) {
            // Centre every control in the gap between the rail and the lower hairline.
            bar.compact=true;
            bar.box=D2D1::RectF(0,Dip(Px(3)),HudW(),h-Dip(Px(1)));
            bar.stacked=false;
            return bar;
        }
        const float shift = (h - bar.box.top)*(1.f-CurrentFrame().extension);
        bar.box.top += shift;
        bar.box.bottom += shift;
        return bar;
    }

    bool Enabled(Item item) const {
        if(audioOnly_&&item==ItemThumbs)return true;
        if(item==ItemShuffle)return host_.fileCount&&host_.fileCount()>1;
        return (item != ItemPrev && item != ItemNext && item != ItemThumbs) ||
            (host_.fileCount && host_.fileCount() > 1);
    }

    D2D1_RECT_F SpeedBox(const ViewerBar::Layout& l) const {
        const float width = (std::min)(224.f, l.box.right - l.box.left);
        const float right = (std::min)(l.box.right,l.MiddleX(431)+width/2);
        return D2D1::RectF(right-width, l.box.top-45, right, l.box.top-8);
    }

    std::vector<HudItem> BottomItems() const {
        const auto bar = Bar();
        if(Compact()){
            const float edge=duration_>=3600 ? 183.f : 213.f;
            return {
                {ItemSeek,bar.Seek(),nullptr},
                {ItemPrev,bar.CompactRow(7,35),ViewerBar::PreviousTip},
                {ItemNext,bar.CompactRow(38,66),ViewerBar::NextTip},
                {ItemPlay,bar.CompactRow(80,108),L"Reproducir o pausar"},
                {ItemVolume,bar.CompactRow(111,139),L"Silenciar"},
                {ItemVolSlider,bar.CompactRow(142,edge),L"Volumen"},
                {ItemOptions,bar.CompactRow(bar.box.right-35,bar.box.right-7),L"Más opciones"}
            };
        }
        std::vector<HudItem> items{
            {ItemPrev, bar.Common(27), ViewerBar::PreviousTip},
            {ItemNext, bar.Common(63), ViewerBar::NextTip},
            {ItemPlay, bar.Middle(116), paused_ || eof_ ? L"Reproducir (Espacio)" : L"Pausa (Espacio)"},
            {ItemVolume, bar.Middle(154), muted_ ? L"Activar sonido (M)" : L"Silenciar (M)"},
            {ItemVolSlider, duration_ >= 3600 ? bar.Middle(195,44) : bar.Middle(210,74), L"Volumen (↑ ↓, rueda)"},
            {audioOnly_ ? ItemShuffle : ItemAudio, bar.Middle(354), audioOnly_ ? L"Aleatorio" : L"Pista de audio (A)"},
            {audioOnly_ ? ItemRepeat : ItemSubs, bar.Middle(393), audioOnly_ ? RepeatTip() : L"Subtítulos (S)"},
            {ItemSpeed, bar.Middle(431), L"Velocidad"},
            {ItemThumbs, bar.Common(484), audioOnly_?L"Lista de reproducción (B)":L"Miniaturas (B)"},
            {audioOnly_ ? ItemCompact : ItemFullscreen, bar.Common(520), audioOnly_ ? L"Compactar" : L"Pantalla completa (F)"},
            {ItemOptions, bar.Common(569), L"Más opciones"}
        };
        if (speedMenu_) {
            const auto r = SpeedBox(bar);
            const float dx = (r.right-r.left-8)/std::size(kSpeeds);
            for (int i=0; i<(int)std::size(kSpeeds); ++i) {
                const float x = r.left + 4 + dx*i;
                items.push_back({Item(ItemRate0+i), D2D1::RectF(x,r.top+4,x+dx,r.bottom-4), nullptr});
            }
        }
        items.push_back({ItemSeek, bar.Seek(), nullptr});
        return items;
    }

    std::vector<HudItem> TopItems() const {
        std::vector<HudItem> items;
        float W = HudW();
        float x = W - kWinBtnW * 3.0f;
        items.push_back({ItemWinMore,D2D1::RectF(x-kWinBtnW,0,x,kWinBtnH),L"Más"});
        items.push_back({ ItemWinMin, D2D1::RectF(x, 0, x + kWinBtnW, kWinBtnH), nullptr }); x += kWinBtnW;
        items.push_back({ ItemWinMax, D2D1::RectF(x, 0, x + kWinBtnW, kWinBtnH), nullptr }); x += kWinBtnW;
        items.push_back({ ItemWinClose, D2D1::RectF(x, 0, x + kWinBtnW, kWinBtnH), nullptr });
        return items;
    }

    // Interpolate between mpv notifications instead of moving the line by
    // discrete frame steps. Stop predicting on stalls and snap on real seeks.
    double DisplayTime(ULONGLONG now) const {
        if (buttonPress_.Pressed(ItemSeek) || now<settlingUntil_) return timePos_;
        if (eof_) return duration_;
        if (!clockTick_ || paused_ || draggingSeek_ || !loaded_) return timePos_;
        const double dt = (std::min)(now-clockTick_, 220ULL)/1000.;
        return std::clamp(clockPos_ + dt*speed_, 0., duration_);
    }

    void Sample(double pos, ULONGLONG now) {
        const double estimate = DisplayTime(now);
        const double error = pos-estimate;
        if (clockTick_ && !paused_ && !draggingSeek_ && std::abs(error)<.2 && pos>=timePos_)
            clockPos_ = estimate + std::clamp(error*.15, -.003, .008);
        else clockPos_ = pos;
        clockTick_ = now;
        timePos_ = pos;
    }

    static constexpr float SliderRadius(bool active) { return active ? 5.5f : 4.5f; }
    // Both rails must cover the same whole device rows. A 3-DIP bar centred
    // on an integer pixel otherwise has two dark, half-covered edges at 96 dpi.
    float SliderThickness() const { return Dip(Px(3.f)); }

    void DrawTimeline(BarFrame frame, bool force = true) {
        if (!timelineWnd_ || !factory_) return;
        if (!loaded_ || duration_ <= 0.) {
            if (IsWindowVisible(timelineWnd_)) ShowWindow(timelineWnd_, SW_HIDE);
            return;
        }
        RECT rc{};
        GetClientRect(parent_, &rc);
        if (rc.right <= 0 || rc.bottom <= 0 || IsIconic(parent_)) return;
        const auto bar = Bar();
        const float width = Dip(rc.right), a = frame.extension;
        const float left = bar.Seek().left*a;
        const float right = width - left;
        const float x = left + (right-left)*(float)std::clamp(DisplayTime(GetTickCount64())/duration_,0.,1.);
        const float fillPx = x*dpi_/96;
        if (!force && std::abs(lastFillPx_-fillPx) < .09f) return;
        lastFillPx_ = fillPx;
        const int h = Px(14);
        const int areaHeight = (std::max)(1,(int)rc.bottom-controlsInset_);
        const int edge = areaHeight - (std::min)(Px(kBotH),areaHeight) + Px(bar.box.top);
        const int y = edge - Px(7) - Px(1.5f);
        const int origin = bar.compact ? 0 : (std::min)(y, (int)rc.bottom-h);
        if (origin != lastRailY_ || timeline_.w!=rc.right || timeline_.h!=h) {
            // A timer tick can skip the fully transparent frame. Never move
            // the old full-width bitmap into the toolbar before repainting.
            if (pinControls_ && !frame.outgoing) ShowWindow(timelineWnd_, SW_HIDE);
            SetWindowPos(timelineWnd_,nullptr,0,origin,rc.right,h,SWP_NOACTIVATE | SWP_NOZORDER);
            lastRailY_ = origin;
        }
        if (!timeline_.Begin(factory_.Get(), rc.right, h, dpi_, 0)) return;
        auto t = timeline_.rt.Get();
        auto b = timeline_.brush.Get();
        const float bottom = Dip(edge-origin);
        const float top = bottom-(Compact() ? Dip(Px(2.f)) : SliderThickness());
        b->SetColor(D2D1::ColorF(0x171a20,.64f));
        t->FillRectangle(D2D1::RectF(left,top,right,bottom),b);
        b->SetColor(D2D1::ColorF(0xb5bfcc,.50f*a));
        t->FillRectangle(D2D1::RectF(left,top,right,bottom),b);
        const auto& style=AccentStyle();
        const float radius = SliderRadius(buttonPress_.Pressed(ItemSeek))*a;
        const auto center=D2D1::Point2F(x,(top+bottom)*.5f);
        // The idle line can be superimposed on *any* video frame.
        if (!Compact() && (a<=.01f || style.accent!=Appearance::Sky)) {
            b->SetColor(D2D1::ColorF(style.accentText,.8f));
            if (x>left) t->FillRectangle(D2D1::RectF(left,top-1.f,x,bottom),b);
            if (a>.01f) t->FillEllipse(D2D1::Ellipse(center,radius+a,radius+a),b);
        }
        b->SetColor(D2D1::ColorF(style.accent));
        t->FillRectangle(D2D1::RectF(left,top,x,bottom),b);
        if (!bar.compact && hoverPart_==Part::Bottom && hoverItem_==ItemSeek && !speedMenu_ && !menuOpen_ && a>.95f)
            timeline_.LightTrack(mouseDipX_,D2D1::RectF(left,top,right,bottom));
        if (!Compact() && a>.01f) t->FillEllipse(D2D1::Ellipse(center,radius,radius),b);
        timeline_.EndAndPresent(frame.opacity);
        if (!IsWindowVisible(timelineWnd_)) ShowWindow(timelineWnd_, SW_SHOWNA);
    }

    void RedrawAll() { DrawTop(); DrawBottom(); }

    void DrawTop() {
        if(Compact())return;
        if (!topWnd_) return;
        float a = hudAlpha_;
        float ta = toastAlpha_;
        if (a < 0.01f && ta < 0.01f) { ShowWindow(topWnd_, SW_HIDE); return; }
        RECT rc{}; GetClientRect(topWnd_, &rc);
        if (!top_.Begin(factory_.Get(), rc.right, rc.bottom, dpi_, 58.0f)) return;
        ID2D1RenderTarget* t = top_.rt.Get();
        ID2D1SolidColorBrush* b = top_.brush.Get();
        float W = Dip(rc.right);
        if (a >= 0.01f) {
            if (top_.scrim) { top_.scrim->SetOpacity(a); t->FillRectangle(D2D1::RectF(0, 0, W, 58.0f), top_.scrim.Get()); }
            std::wstring header = std::filesystem::path(path_).filename().wstring();
            if (!audioOnly_ && width_ > 0 && height_ > 0) header += L"   ·   " + std::to_wstring(width_) + L" × " + std::to_wstring(height_);
            if (IsZoomed()) header += L"   ·   " + std::to_wstring(ZoomPercent(zoom_)) + L" %";
            std::wstring idx = host_.indexText ? host_.indexText() : L"";
            if (!idx.empty()) header += L"   ·   " + idx;
            D2D1_COLOR_F tc = Palette::TextPrimary(); tc.a *= a;
            b->SetColor(tc);
            t->DrawTextW(header.c_str(), (UINT32)header.size(), tfTitle_.Get(),
                         D2D1::RectF(16.0f, 0.0f, (std::max)(16.0f, W - kWinBtnW * 4.0f - 16.0f), kTopBarH), b);
            bool fs = host_.isFullscreen && host_.isFullscreen();
            bool maxed = host_.isMaximized && host_.isMaximized();
            for (auto& it : TopItems()) {
                bool hov = hoverPart_ == Part::Top && hoverItem_ == it.id && buttonPress_.CanHighlight(it.id);
                if (it.id==ItemWinMore) {
                    ViewerBar::More(t,b,tfUi_.Get(),it.r,a,hov,!menuOpen_ && !buttonPress_.Active());
                    continue;
                }
                if (hov) {
                    D2D1_COLOR_F f = it.id == ItemWinClose ? Palette::CloseHover() : Palette::Hover();
                    f.a *= a;
                    b->SetColor(f);
                    t->FillRectangle(it.r, b);
                }
                D2D1_COLOR_F ic = hov ? Palette::PrimaryHover() : Palette::IconNormal(); ic.a *= a;
                b->SetColor(ic);
                float cx = (it.r.left + it.r.right) * 0.5f, cy = (it.r.top + it.r.bottom) * 0.5f;
                if (it.id == ItemWinMin) UiIcons::WinMinimize(t, b, cx, cy);
                else if (it.id == ItemWinMax) UiIcons::WinMaximize(t, b, cx, cy, maxed || fs);
                else UiIcons::WinClose(t, b, cx, cy);
            }
        }
        // Messages (volume, speed, errors) show even while the rest of the bar is hidden
        std::wstring msg = !errorText_.empty() ? errorText_ : toastText_;
        float ma = !errorText_.empty() ? 1.0f : ta;
        if (!msg.empty() && ma > 0.01f) {
            float tw = (std::min)(W - 40.0f, (std::max)(150.0f, msg.size() * 7.2f + 32.0f));
            D2D1_RECT_F r = D2D1::RectF((W - tw) * 0.5f, 46.0f, (W + tw) * 0.5f, 78.0f);
            D2D1_COLOR_F bg = Palette::Surface(); bg.a *= ma;
            b->SetColor(bg);
            t->FillRoundedRectangle(D2D1::RoundedRect(r, 9.0f, 9.0f), b);
            D2D1_COLOR_F bd = Palette::Border(); bd.a *= ma;
            b->SetColor(bd);
            t->DrawRoundedRectangle(D2D1::RoundedRect(r, 9.0f, 9.0f), b, 1.0f);
            D2D1_COLOR_F tc = Palette::TextPrimary(); tc.a *= ma;
            b->SetColor(tc);
            t->DrawTextW(msg.c_str(), (UINT32)msg.size(), tfUi_.Get(), r, b);
        }
        top_.EndAndPresent();
        if (!IsWindowVisible(topWnd_)) ShowWindow(topWnd_, SW_SHOWNA);
    }

    void DrawBottom() {
        const auto frame = CurrentFrame();
        if (hoverArmed_ && !CanPreview()) HidePreview();
        DrawTimeline(frame);
        if (!bottomWnd_ || !factory_) return;
        const float a = frame.extension;
        if (a < .01f || !frame.opacity) { ShowWindow(bottomWnd_, SW_HIDE); return; }
        RECT rc{};
        GetClientRect(bottomWnd_, &rc);
        if (!bottom_.Begin(factory_.Get(), rc.right, rc.bottom, dpi_, 0)) return;
        auto t = bottom_.rt.Get();
        auto b = bottom_.brush.Get();
        const auto bar = Bar();
        const float W = Dip(rc.right);
        auto col = [&](D2D1_COLOR_F c) { c.a *= a; b->SetColor(c); };
        if (bar.compact) {
            t->Clear(D2D1::ColorF(0x202124));
            col(D2D1::ColorF(0x424348));
            const float edge=Dip(1)*.5f;
            t->DrawRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(edge,edge,W-edge,Dip(rc.bottom)-edge),6,6),b,2*edge);
            col(D2D1::ColorF(0x3c3d41));
            const float cy=bar.CompactCenter();
            for(float dx : {73.f,W-42.f})t->DrawLine({dx,cy-7},{dx,cy+7},b,1.f);
        }else{
            ViewerBar::Frame(t,b,bar.box,a);
            ViewerBar::Dividers(t,b,bar,false,a);
        }
        // Keep the entire hit area responsive above the border, even though
        // the coloured line itself lives on a separate, click-through layer.
        b->SetColor(Palette::CanvasBg(1.f/255.f));
        t->FillRectangle(bar.Seek(),b);
        if (speedMenu_) ViewerBar::Frame(t,b,SpeedBox(bar),a);
        const auto items = BottomItems();
        const HudItem* hovered = nullptr;
        const bool quiet = muted_ || volume_ <= 0.;
        const auto& style=AccentStyle();
        for (const auto& it : items) {
            const float cx = (it.r.left + it.r.right)/2, cy = (it.r.top + it.r.bottom)/2;
            const bool enabled = Enabled(it.id);
            const bool hov = enabled && hoverPart_ == Part::Bottom && hoverItem_ == it.id && buttonPress_.CanHighlight(it.id);
            if (hov) hovered = &it;
            if (it.id == ItemSeek) continue;
            if (it.id == ItemVolSlider) {
                const float start = it.r.left+4, end = it.r.right-4;
                const float x = start + (end-start)*(float)std::clamp(volume_/100.,0.,1.);
                const float half=SliderThickness()*.5f;
                const float mid=Dip(Px(cy-half))+half;
                col(D2D1::ColorF(quiet ? 0x474a50 : 0x56595f));
                t->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(start,mid-half,end,mid+half),half,half),b);
                const float radius = SliderRadius(hov || draggingVolume_);
                const auto center=D2D1::Point2F(x,mid);
                if (!quiet && style.railEdge) {
                    // The timeline sits on the light edge of the player frame.
                    // Match that edge only under the rail, behind the round knob.
                    if (x>start) {
                        col(D2D1::ColorF(style.accentText,.8f));
                        t->FillRoundedRectangle(D2D1::RoundedRect(
                            D2D1::RectF(start-1,mid-half-1,x,mid+half),half+.5f,half+.5f),b);
                        col(D2D1::ColorF(style.edge?style.accentText:ViewerBar::FrameEdge));
                        t->DrawLine({start,mid+half},{x,mid+half},b,1.f);
                    }
                    col(D2D1::ColorF(style.accentText));
                    t->FillEllipse(D2D1::Ellipse(center,radius+1,radius+1),b);
                }
                col(D2D1::ColorF(quiet ? 0x696d74 : style.accent));
                if (x>start) t->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(start,mid-half,x,mid+half),half,half),b);
                t->FillEllipse(D2D1::Ellipse(center,radius,radius),b);
                continue;
            }
            const bool rate = it.id >= ItemRate0 && it.id <= ItemRate4;
            const bool active = (it.id == ItemSubs && SubtitlesOn()) ||
                (it.id == ItemShuffle && host_.audioQueue && host_.audioQueue->shuffle) ||
                (it.id == ItemRepeat && host_.audioQueue && host_.audioQueue->repeat!=AudioView::Repeat::Off) ||
                (it.id == ItemInfo && host_.showInfo && host_.showInfo()) ||
                (it.id == ItemThumbs && enabled && host_.thumbnailsOn && host_.thumbnailsOn()) ||
                (it.id == ItemSpeed && speedMenu_) || (rate && std::abs(speed_-kSpeeds[it.id-ItemRate0]) < .01);
            const bool silent = it.id == ItemVolume && quiet;
            if (active) {
                ViewerBar::Highlight(t,b,it.r,style,a,hov);
            } else if (hov || silent) {
                col(silent ? D2D1::ColorF(hov ? 0x582b30 : 0x402529) : ViewerBar::Hover());
                t->FillRoundedRectangle(D2D1::RoundedRect(it.r,6,6),b);
            }
            col(!enabled ? Palette::IconDisabled() : active ? D2D1::ColorF(style.selectedText) :
                silent ? D2D1::ColorF(0xff5d62) : hov ? Palette::PrimaryHover() : Palette::IconNormal());
            if (rate || it.id == ItemSpeed) {
                ViewerBar::Digits(t,b,dwrite_.Get(),tfUi_.Get(),
                    SpeedLabel(rate ? kSpeeds[it.id-ItemRate0] : speed_), it.r);
            } else DrawItemIcon(t,b,it.id,cx,cy);
        }
        col(D2D1::ColorF(0xd4d8dc));
        const auto timeBox = bar.compact ? bar.CompactRow(duration_>=3600 ? 185.f : 215.f,W-45) :
            duration_ >= 3600 ? bar.Middle(273,106) : bar.Middle(288,76);
        ViewerBar::Digits(t,b,dwrite_.Get(),tfTime_.Get(),
            FormatTime(eof_ && !buttonPress_.Pressed(ItemSeek) ? duration_ : timePos_) + L" / " + FormatTime(duration_),timeBox);

        if (!Compact() && !speedMenu_ && !hudMotion_.Moving() && !stripMotion_.Moving() && a > .7f && !draggingVolume_ && (hovered || draggingSeek_)) {
            std::wstring tip;
            float cx = mouseDipX_;
            if (draggingSeek_) {
                tip = FormatTime(timePos_);
            } else if (hovered->id == ItemSeek && W>20) {
                // The time always belongs to the controls. It follows the pointer
                // even while a frame is decoding, fading in or being discarded.
                const auto text=FormatTime(TrackTime(cx));
                const float half=(std::min)(W/2-6,(std::max)(24.f,7.f+text.size()*3.65f));
                const float margin=(std::max)(half+6,PreviewMargin(W));
                cx=std::clamp(cx,margin,W-margin);
                const float y=(std::max)(1.f,bar.box.top-53.f);
                const auto label=D2D1::RectF(cx-half,y,cx+half,y+21);
                col(D2D1::ColorF(0x0b0b0d,.86f));
                t->FillRoundedRectangle(D2D1::RoundedRect(label,6,6),b);
                col(D2D1::ColorF(0xffffff));
                t->DrawTextW(text.c_str(),(UINT32)text.size(),tfUiBold_.Get(),label,b,D2D1_DRAW_TEXT_OPTIONS_CLIP);
            } else if (hovered->tip) {
                tip = hovered->tip;
                cx = (hovered->r.left+hovered->r.right)*.5f;
            }
            if (!tip.empty() && W > 20) {
                const float tw = (std::min)(W-12.f,(std::max)(70.f,tip.size()*6.8f+18));
                const float tx = std::clamp(cx-tw/2,6.f,(std::max)(6.f,W-tw-6));
                auto r = D2D1::RectF(tx,bar.box.top-38,tx+tw,bar.box.top-13);
                col(Palette::SurfaceSolid());
                t->FillRoundedRectangle(D2D1::RoundedRect(r,6,6),b);
                col(Palette::Border());
                t->DrawRoundedRectangle(D2D1::RoundedRect(r,6,6),b,1);
                col(Palette::TextPrimary());
                t->DrawTextW(tip.c_str(), (UINT32)tip.size(), tfUi_.Get(), r, b);
            }
        }
        bottom_.EndAndPresent(frame.opacity);
        if (!IsWindowVisible(bottomWnd_)) ShowWindow(bottomWnd_, SW_SHOWNA);
    }

    bool SubtitlesOn() const {
        for (auto& t : tracks_) if (t.type == "sub" && t.selected) return true;
        return false;
    }

    const wchar_t* RepeatTip()const{
        if(!host_.audioQueue)return L"Repetir";
        switch(host_.audioQueue->repeat){
            case AudioView::Repeat::One:return L"Repetir una canción";
            case AudioView::Repeat::All:return L"Repetir toda la lista";
            default:return L"Repetición desactivada";
        }
    }
    void DrawPlayMode(ID2D1RenderTarget* t,ID2D1SolidColorBrush* b,float x,float y,bool mix){
        auto line=[&](float a,float c,float d,float e){UiIcons::Line(t,b,x+a,y+c,x+d,y+e,1.35f);};
        auto arrow=[&](float a,float c,int dir){
            line(a-2.5f*dir,c-2.5f,a,c);line(a,c,a-2.5f*dir,c+2.5f);
        };
        if(mix){
            for(int d:{-1,1}){line(-7,4*d,-4,4*d);line(4,4*d,7,4*d);arrow(7,4*d,1);}
            line(-4,4,4,-4);line(-4,-4,-1.7f,-1.7f);line(1.7f,1.7f,4,4);
        }else{
            for(int d:{-1,1}){
                line(-7*d,0,-7*d,-3*d);line(-7*d,-3*d,-5*d,-5*d);
                line(-5*d,-5*d,6*d,-5*d);arrow(6*d,-5*d,d);
            }
            if(host_.audioQueue&&host_.audioQueue->repeat==AudioView::Repeat::One){
                line(-1.3f,-1.f,.5f,-2.4f);line(.5f,-2.4f,.5f,2.4f);
            }
        }
    }
    void DrawItemIcon(ID2D1RenderTarget* t, ID2D1SolidColorBrush* b, Item id, float cx, float cy) {
        auto fillGeo = [&](ID2D1Geometry* g) {
            if (!g) return;
            t->SetTransform(D2D1::Matrix3x2F::Translation(cx, cy));
            t->FillGeometry(g, b);
            t->SetTransform(D2D1::Matrix3x2F::Identity());
        };
        switch (id) {
        case ItemPrev: UiIcons::Prev(t, b, cx, cy); break;
        case ItemNext: UiIcons::Next(t, b, cx, cy); break;
        case ItemPlay:
            if (paused_ || eof_ || !loaded_) {
                fillGeo(playGeo_.Get());
            } else {
                t->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(cx - 6.0f, cy - 7.5f, cx - 1.8f, cy + 7.5f), 1.2f, 1.2f), b);
                t->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(cx + 1.8f, cy - 7.5f, cx + 6.0f, cy + 7.5f), 1.2f, 1.2f), b);
            }
            break;
        case ItemVolume: {
            fillGeo(speakerGeo_.Get());
            if (muted_ || volume_ <= 0.0) {
                UiIcons::Line(t, b, cx + 3.0f, cy - 3.5f, cx + 9.0f, cy + 3.5f, 1.5f);
                UiIcons::Line(t, b, cx + 9.0f, cy - 3.5f, cx + 3.0f, cy + 3.5f, 1.5f);
            } else {
                // Sound waves: one or two short arcs
                auto arc = [&](float r) {
                    ComPtr<ID2D1PathGeometry> g;
                    if (FAILED(factory_->CreatePathGeometry(&g))) return;
                    ComPtr<ID2D1GeometrySink> s;
                    if (FAILED(g->Open(&s))) return;
                    float ang = 0.85f;
                    s->BeginFigure(D2D1::Point2F(cx + r * std::cos(-ang) - 1.0f, cy + r * std::sin(-ang)), D2D1_FIGURE_BEGIN_HOLLOW);
                    s->AddArc(D2D1::ArcSegment(D2D1::Point2F(cx + r * std::cos(ang) - 1.0f, cy + r * std::sin(ang)), D2D1::SizeF(r, r), 0.0f,
                                               D2D1_SWEEP_DIRECTION_CLOCKWISE, D2D1_ARC_SIZE_SMALL));
                    s->EndFigure(D2D1_FIGURE_END_OPEN);
                    s->Close();
                    t->DrawGeometry(g.Get(), b, 1.5f);
                };
                arc(4.5f);
                if (volume_ > 50.0) arc(8.0f);
            }
            break;
        }
        case ItemInfo:
            t->DrawEllipse(D2D1::Ellipse(D2D1::Point2F(cx,cy),6.5f,6.5f),b,1.35f);
            t->FillEllipse(D2D1::Ellipse(D2D1::Point2F(cx,cy-2.8f),1.f,1.f),b);
            UiIcons::Line(t,b,cx,cy-.5f,cx,cy+3.8f,1.5f);
            break;
        case ItemSubs: {
            D2D1_RECT_F r = D2D1::RectF(cx - 8.0f, cy - 6.0f, cx + 8.0f, cy + 6.0f);
            t->DrawRoundedRectangle(D2D1::RoundedRect(r, 2.5f, 2.5f), b, 1.4f);
            UiIcons::Line(t, b, cx - 5.0f, cy + 1.0f, cx + 1.0f, cy + 1.0f, 1.4f);
            UiIcons::Line(t, b, cx + 3.0f, cy + 1.0f, cx + 5.0f, cy + 1.0f, 1.4f);
            UiIcons::Line(t, b, cx - 5.0f, cy + 3.8f, cx - 2.0f, cy + 3.8f, 1.4f);
            UiIcons::Line(t, b, cx, cy + 3.8f, cx + 5.0f, cy + 3.8f, 1.4f);
            break;
        }
        case ItemAudio: {
            // Headphones, centred on the same axis as subtitles and speed.
            t->PushAxisAlignedClip(D2D1::RectF(cx-9,cy-8,cx+9,cy+1),D2D1_ANTIALIAS_MODE_ALIASED);
            t->DrawEllipse(D2D1::Ellipse(D2D1::Point2F(cx,cy+.5f),6.5f,6.5f),b,1.4f);
            t->PopAxisAlignedClip();
            for (float x : {cx-6.5f,cx+3.5f})
                t->DrawRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(x,cy+.5f,x+3,cy+6),1,1),b,1.4f);
            break;
        }
        case ItemOptions: ViewerBar::MoreVertical(t,b,cx,cy); break;
        case ItemShuffle:
        case ItemRepeat:
            DrawPlayMode(t,b,cx,cy,id==ItemShuffle);break;
        case ItemCompact: ViewerBar::CompactIcon(t,b,cx,cy); break;
        case ItemThumbs:
            if(audioOnly_){
                for(int d:{-5,0,5}){
                    t->FillEllipse(D2D1::Ellipse(D2D1::Point2F(cx-6,cy+d),1.2f,1.2f),b);
                    UiIcons::Line(t,b,cx-2,cy+d,cx+7,cy+d,1.5f);
                }
            }else UiIcons::Thumbs(t, b, cx, cy);
            break;
        case ItemFullscreen:
            UiIcons::Fullscreen(t, b, cx, cy, host_.isFullscreen && host_.isFullscreen());
            break;
        default: break;
        }
    }

    // ---------------------------------------------------------------------------------------
    // HUD visibility
    // ---------------------------------------------------------------------------------------
    void ShowFileControls() {
        hudAlpha_=1.f;
        hudMotion_.Reset(1.f);
        returnFrame_={1.f,255,false};
        pinControls_=false;
    }

    void Activity() {
        lastActivity_ = ViewerBar::Milliseconds();
        StartAnim();
    }

    void ShowToast(const std::wstring& text) {
        toastText_ = text;
        toastAlpha_ = 1.0f;
        toastTick_ = ViewerBar::Milliseconds();
        StartAnim();
        DrawTop();
    }

    void StartAnim() { SetAnimInterval(15); }

    void SetAnimInterval(UINT ms) {
        if (!inputWnd_) return;
        if (!animTimer_ || animInterval_ != ms) {
            SetTimer(inputWnd_, kTimerAnim, ms, nullptr);
            animTimer_ = true;
            animInterval_ = ms;
        }
    }

    bool HudWanted(ULONGLONG now = ViewerBar::Milliseconds()) const {
        return audioOnly_ || !loaded_ || paused_ || eof_ || menuOpen_ || speedMenu_ || draggingSeek_ || draggingVolume_ ||
               !errorText_.empty() || videoPressed_ || buttonPress_.Active() ||
               (hoverPart_==Part::Bottom && hoverItem_==ItemSeek) ||
               (host_.thumbnailPressed && host_.thumbnailPressed()) || (now - lastActivity_ < kIdleMs);
    }

    // Text subtitles move up while the controls are shown, so the bar never covers them
    void UpdateSubtitleMargin(bool force = false) {
        if (!mpv_ || !parent_) return;
        bool raise = HudWanted();
        if (!force && raise == subsRaised_) return;
        subsRaised_ = raise;
        int areaH = VideoAreaHeight() + stripPx_;
        int64_t margin = 34; // mpv default (units: pixels at a window height of 720)
        if (raise && areaH > 0) {
            const auto bar = Bar();
            const int covered = Px(bar.box.bottom - bar.box.top + 17) + (host_.bottomInset ? host_.bottomInset() : 0);
            margin = (std::max)((int64_t)34, (int64_t)std::lround(720.0 * covered / areaH) + 10);
            margin = (std::min)(margin, (int64_t)600);
        }
        if (margin == subMargin_) return;
        subMargin_ = margin;
        Api().set_property(mpv_, "sub-margin-y", MPV_FORMAT_INT64, &margin);
    }

    // Keep an opaque, complete strip in one compositor surface. Moving its
    // origin never exposes old rows from the parent behind the mpv window.
    void PaintStrip() {
        if (!strip_.hwnd || !factory_ || !stripFullPx_ || !host_.paintStrip) return;
        RECT rc{};
        GetClientRect(parent_,&rc);
        if (!strip_.Begin(factory_.Get(),rc.right,stripFullPx_,dpi_,0)) return;
        strip_.rt->Clear(Palette::CanvasBg());
        host_.paintStrip(strip_.rt.Get(),strip_.brush.Get(),Dip((int)rc.bottom-stripPx_));
        strip_.EndAndPresent();
        stripDirty_=false;
    }

    bool UpdateStrip(bool layout = false, ULONGLONG now = ViewerBar::Milliseconds()) {
        if (!parent_ || !inputWnd_ || !hostWnd_) return false;
        const int requested = !audioOnly_ && !Compact() && host_.bottomInset ? host_.bottomInset() : 0;
        if (requested) stripFullPx_ = requested;
        const float target = requested && HudWanted(now) ? 1.f : 0.f;
        stripMotion_.Aim(target,now);
        stripMotion_.Tick(now);
        if (host_.scheduleStrip) host_.scheduleStrip(stripMotion_);
        if (layout && stripMotion_.Moving()) StartAnim();
        const int shown = (int)std::lround(stripMotion_.value*stripFullPx_);
        // The strip still slides for 180 ms. During the return fade, position
        // both controls and their hit boxes at the strip's final edge.
        if (!hudMotion_.Moving() && !stripMotion_.Moving()) pinControls_ = false;
        const int inset = pinControls_ ? (CurrentFrame().outgoing ? controlsInset_ : requested) : shown;
        const bool reposition = inset != controlsInset_;
        if (!layout && stripPx_ == shown && !reposition && !stripDirty_) return false;
        const int old = stripPx_;
        stripPx_ = shown;
        controlsInset_ = inset;
        RECT rc{};
        GetClientRect(parent_, &rc);
        if (layout || !old) stripDirty_=true;
        if (shown) {
            if (stripDirty_) PaintStrip();
        } else {
            if (old) ShowWindow(strip_.hwnd,SW_HIDE);
            stripDirty_=false;
        }
        HDWP batch=BeginDeferWindowPos(2);
        constexpr UINT flags=SWP_NOZORDER|SWP_NOACTIVATE|SWP_NOCOPYBITS;
        if (shown && (old!=shown || layout))
            batch=DeferWindowPos(batch,strip_.hwnd,nullptr,0,rc.bottom-shown,0,0,flags|SWP_NOSIZE|SWP_SHOWWINDOW);
        if (reposition && bottomWnd_) {
            const int anchor = ControlsHeight();
            const int botH = (std::min)(anchor,Px(kBotH));
            if (pinControls_ && !CurrentFrame().outgoing) ShowWindow(bottomWnd_, SW_HIDE);
            if (batch) batch=DeferWindowPos(batch,bottomWnd_,nullptr,0,anchor-botH,rc.right,botH,flags);
        }
        if (batch) EndDeferWindowPos(batch);
        if (layout) UpdateSubtitleMargin(true);
        return old != shown || reposition;
    }

    void OnAnimTimer(ULONGLONG now = ViewerBar::Milliseconds()) {
        UpdateSubtitleMargin();
        if (zoomAnim_) {
            double nz = zoom_ + (zoomTarget_ - zoom_) * 0.35;
            if (std::fabs(nz - zoomTarget_) <= zoomTarget_ * 0.003) {
                nz = zoomTarget_;
                zoomAnim_ = false;
            }
            ZoomAt(nz, zoomAnchorX_, zoomAnchorY_);
        }
        const bool show = HudWanted(now);
        if (show && hudMotion_.to == 0) {
            returnFrame_ = RevealFrame(0,hudAlpha_);
            pinControls_ = true;
        } else if (!show) pinControls_ = false;
        hudMotion_.Aim(show ? 1.f : 0.f,now,show ? kReturnMs : 180);
        hudMotion_.Tick(now);
        // Sample once for the bar, the seek line, and their hit boxes.
        if (show && hudMotion_.Moving())
            returnFrame_ = RevealFrame(now-hudMotion_.start,returnFrame_.extension);
        const bool changed = hudMotion_.value != hudAlpha_;
        hudAlpha_ = hudMotion_.value;
        const bool moved = UpdateStrip(false,now);
        // A pointer that stopped on the line during the reveal may not send
        // another move. Test its position against the settled controls.
        const bool settleHover=(changed || moved) && show && !hoverArmed_ && CanPreview();
        if (settleHover) {
            float x,y;
            PartCoords(Part::Bottom,lastMouse_,x,y);
            hoverItem_=HitItem(Part::Bottom,x,y);
            if (hoverItem_==ItemSeek) { mouseDipX_=x; HoverTimeline(); }
        }
        const bool toastFade = toastAlpha_ > 0 && now - toastTick_ > 1300;
        if (toastFade) {
            toastAlpha_ = (std::max)(0.f,toastAlpha_-.06f);
            if (toastAlpha_ <= 0) toastText_.clear();
        }
        if (changed || toastFade) DrawTop();
        if (changed || settleHover || (moved && bottom_.h!=(std::min)(ControlsHeight(),Px(kBotH)))) DrawBottom();
        else if (moved) DrawTimeline(CurrentFrame());
        else if (loaded_ && !paused_ && !eof_) DrawTimeline(CurrentFrame(),false);
        if (changed) UpdateCursor();

        const bool audioVisible=audioOnly_&&!Compact()&&!IsIconic(parent_)&&IsWindowVisible(inputWnd_);
        if(audioVisible)InvalidateRect(inputWnd_,nullptr,FALSE);
        if (zoomAnim_ || hudMotion_.Moving() || stripMotion_.Moving() || toastFade || (audioVisible&&scene_.motion.Moving())) {
            SetAnimInterval(15);
        } else if(audioVisible){
            SetAnimInterval(!Paused()||scene_.grabbing||!scene_.waves.empty()?30:70);
        } else if (loaded_ && !paused_ && !eof_ && duration_ > 0.) {
            // Aim for subpixel steps. Long clips with a nearly stationary line
            // don't need to wake up at the display refresh rate.
            const double pxPerSecond = Px(HudW()) * speed_ / duration_;
            SetAnimInterval((UINT)std::clamp(160./(std::max)(.01,pxPerSecond),15.,show ? 80. : 180.));
        } else if (toastAlpha_ > 0 || !show || (loaded_ && !paused_ && !eof_)) {
            SetAnimInterval(80);
        } else {
            KillTimer(inputWnd_, kTimerAnim);
            animTimer_ = false;
        }
    }

    void UpdateCursor() {
        POINT pt; GetCursorPos(&pt);
        HWND under = WindowFromPoint(pt);
        if (under == inputWnd_ || under == hostWnd_ || (hostWnd_ && IsChild(hostWnd_, under))) {
            SetCursor(hudAlpha_ <= 0.0f && !paused_ && loaded_ ? nullptr : LoadCursorW(nullptr, IDC_ARROW));
        }
    }

    // ---------------------------------------------------------------------------------------
    // Input
    // ---------------------------------------------------------------------------------------
    POINT ToParentClient(HWND from, LPARAM l) const {
        POINT p{ GET_X_LPARAM(l), GET_Y_LPARAM(l) };
        MapWindowPoints(from, parent_, &p, 1);
        return p;
    }

    bool OnResizeBorder(POINT pc) const {
        const int hit=host_.frameHitTest ? host_.frameHitTest(pc) : HTCLIENT;
        return hit>=HTLEFT && hit<=HTBOTTOMRIGHT;
    }

    Item HitItem(Part part, float x, float y) const {
        if (part == Part::Top) {
            // Mouse capture can deliver the release here even over the frame.
            if (OnResizeBorder({Px(x),Px(y)})) return ItemNone;
            for (auto& it : TopItems()) if (InButton(it.r, x, y)) return it.id;
        } else if (part == Part::Bottom) {
            for (auto& it : BottomItems()) if (Enabled(it.id) && InButton(it.r, x, y)) return it.id;
        }
        return ItemNone;
    }

    // Converts a parent-client point into the coordinates of a HUD part (DIPs)
    void PartCoords(Part part, POINT pc, float& x, float& y) const {
        x = Dip(pc.x);
        if (part == Part::Bottom) y = Dip(pc.y - (std::max)(0,ControlsHeight()-Px(kBotH)));
        else y = Dip(pc.y);
    }

    int ControlsHeight() const {
        RECT rc{};
        if (parent_) GetClientRect(parent_, &rc);
        return (std::max)(1, (int)rc.bottom - controlsInset_);
    }

    // Visible area above the sliding strip. The decoder always has a full-size host.
    int VideoAreaHeight() const {
        RECT rc{};
        if (parent_) GetClientRect(parent_, &rc);
        return (std::max)(1, (int)rc.bottom - stripPx_);
    }

    bool StartFrameAction(POINT pc, bool dbl) {
        int ht = host_.frameHitTest ? host_.frameHitTest(pc) : HTCLIENT;
        if (ht == HTCLIENT) return false;
        if (dbl) {
            if (ht == HTCAPTION && host_.toggleMaximize) host_.toggleMaximize();
            return true;
        }
        POINT sp = pc;
        ClientToScreen(parent_, &sp);
        ReleaseCapture();
        SendMessageW(parent_, WM_NCLBUTTONDOWN, (WPARAM)ht, MAKELPARAM(sp.x, sp.y));
        return true;
    }

    double TrackTime(float x) const {
        const auto track=Bar().Seek();
        return duration_*std::clamp(double(x-track.left)/(std::max)(1.f,track.right-track.left),0.,1.);
    }

    bool CanPreview() const {
        return !audioOnly_ && hoverPart_==Part::Bottom && hoverItem_==ItemSeek && !buttonPress_.Active() &&
               mpv_ && loaded_ && duration_>0 && std::isfinite(duration_) && !path_.empty() &&
               !speedMenu_ && !menuOpen_ && !hudMotion_.Moving() && !stripMotion_.Moving() &&
               hudAlpha_>.95f && !IsIconic(parent_) && ControlsHeight()>Px(182) && HudW()>148;
    }

    void HidePreview() {
        if (!hoverArmed_) return;
        if (bottomWnd_) KillTimer(bottomWnd_,kTimerHover);
        if (preview_.hwnd) ShowWindow(preview_.hwnd,SW_HIDE);
        previewReader_.Reset();
        previewFrame_.reset();
        hoverArmed_=previewShown_=previewFailed_=false;
        previewTarget_=-1;
        previewFade_=0;
        lastFillPx_=-1;
    }

    int PreviewLeft(int pixels) const {
        return std::clamp(Px(mouseDipX_)-pixels/2,0,(std::max)(0,Px(HudW())-pixels));
    }

    void HoverTimeline() {
        // A failed seek (e.g. at the last frame) must not disable the rest
        // of the line until the pointer leaves it. Debounce the next attempt.
        if (previewFailed_ && PreviewSeconds()!=previewTarget_) HidePreview();
        // Move the existing surface at pointer speed, independently of the
        // decoder. A new bitmap is uploaded only when it is ready.
        if (previewShown_) {
            const int left=PreviewLeft(preview_.w);
            if (left!=previewOrigin_.x && SetWindowPos(preview_.hwnd,nullptr,left,previewOrigin_.y,
                0,0,SWP_NOACTIVATE|SWP_NOSIZE|SWP_NOZORDER))
                previewOrigin_.x=left;
        }
        if (!hoverArmed_) {
            // Passing over the line on the way to a button is free.
            previewStart_=GetTickCount64();
            hoverArmed_=SetTimer(bottomWnd_,kTimerHover,110,nullptr)!=0;
        } else if (previewFrame_ && !previewFailed_ && previewFrame_->seconds==previewTarget_) {
            // A stationary preview has no polling timer. Re-arm it only
            // when the pointer moves, without resetting a running timer.
            if (!previewFade_) PreviewTick();
        }
    }

    double PreviewSeconds() const {
        return (std::min)(TrackTime(mouseDipX_),(std::max)(0.,duration_-.04));
    }

    void PreviewTick() {
        if (!hoverArmed_) return;
        if (!CanPreview()) { HidePreview(); return; }
        const auto now=GetTickCount64();
        if (now-previewStart_<100) return;
        const double seconds=PreviewSeconds();
        const bool changed=seconds!=previewTarget_;
        if (previewTarget_<0) {
            previewOrientation_=movie_.orientation;
            if (!movie_.Valid()) {
                const int angle=rotation_+(int)Integer("video-dec-params/rotate");
                previewOrientation_=ComposeOrientation(1,(angle/90+4)%4,mirrored_);
            }
        }
        auto fresh=previewReader_.Take();
        if (changed) {
            previewReader_.Request(path_,previewOrientation_,seconds);
            previewTarget_=seconds;
        }
        // Keep the last frame visible across large jumps. A late result after
        // reversing direction must not replace a better match. Only the first
        // frame after entering the track fades in.
        bool repaint=previewFade_!=0;
        if (fresh) {
            if (fresh->pixels.empty()) {
                previewFailed_=!changed;
            } else if (!previewFrame_ ||
                       std::abs(fresh->seconds-seconds)<=std::abs(previewFrame_->seconds-seconds)) {
                if (!previewFrame_) previewFade_=now;
                previewFrame_=std::move(fresh);
                repaint=true;
            }
        }
        const bool was=previewShown_;
        if (previewFrame_ && repaint && !previewFailed_) {
            const float p=previewFade_ ? (std::min)(1.f,(now-previewFade_+12)/105.f) : 1.f;
            if (p>=1.f) previewFade_=0;
            previewShown_=PaintPreview((BYTE)std::lround(255*p*(2.f-p)));
            if (!previewShown_) previewFailed_=true;
        }
        if (previewFailed_) {
            if (preview_.hwnd) ShowWindow(preview_.hwnd,SW_HIDE);
            previewShown_=false;
        }
        if (was!=previewShown_) DrawBottom();
        if (previewFailed_ || (previewFrame_ && previewFrame_->seconds==previewTarget_ && !previewFade_))
            KillTimer(bottomWnd_,kTimerHover);
        else SetTimer(bottomWnd_,kTimerHover,previewFade_ ? 15 : 30,nullptr);
    }

    float PreviewMargin(float width) const {
        if (!hoverArmed_) return 0.f;
        // Reserve the frame's half-width at either end before it arrives.
        if (previewShown_) return (std::min)(width/2,Dip(preview_.w)/2);
        const float aspect=height_>0 ? float(width_)/height_ : 16.f/9.f;
        return (std::min)({width/2-8,110.f,10.f+74.f*aspect});
    }

    bool PaintPreview(BYTE opacity) {
        const auto& f=*previewFrame_;
        const float width=HudW();
        const float rail=Dip(ControlsHeight()-(std::min)(Px(kBotH),ControlsHeight()))+Bar().box.top;
        const float maxW=(std::min)(200.f,width-36.f);
        const float maxH=(std::min)(148.f,rail-44.f);
        if (maxW<88 || maxH<48) return false;
        const float scale=(std::min)(maxW/f.width,maxH/f.height);
        const float w=std::round(f.width*scale), h=std::round(f.height*scale);
        if (w<56 || h<44) return false;
        constexpr float pad=10.f;
        const float boxW=w+2*pad,boxH=h+2*pad+4;
        previewOrigin_={PreviewLeft(Px(boxW)),Px(rail-12.f-boxH)};
        if (!preview_.hwnd)
            preview_.hwnd=CreateWindowExW(WS_EX_LAYERED|WS_EX_TRANSPARENT|WS_EX_NOACTIVATE|WS_EX_NOPARENTNOTIFY,
                L"STATIC",L"",WS_CHILD|WS_CLIPSIBLINGS,0,0,1,1,parent_,nullptr,GetModuleHandleW(nullptr),nullptr);
        if (!preview_.hwnd) return false;
        // Newly created child windows start behind the video. Keep this
        // click-through image below the time badge but above the video host.
        if (!SetWindowPos(preview_.hwnd,bottomWnd_,previewOrigin_.x,previewOrigin_.y,Px(boxW),Px(boxH),SWP_NOACTIVATE))
            return false;
        if (!preview_.Begin(factory_.Get(),Px(boxW),Px(boxH),dpi_,0)) return false;
        auto t=preview_.rt.Get();
        auto b=preview_.brush.Get();
        ComPtr<ID2D1Bitmap> bitmap;
        ComPtr<ID2D1BitmapBrush> image;
        const auto props=D2D1::BitmapProperties(D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM,D2D1_ALPHA_MODE_IGNORE),96,96);
        if (FAILED(t->CreateBitmap(D2D1::SizeU(f.width,f.height),f.pixels.data(),4*f.width,props,&bitmap)) ||
            FAILED(t->CreateBitmapBrush(bitmap.Get(),&image))) {
            t->EndDraw();
            return false;
        }
        image->SetTransform(D2D1::Matrix3x2F::Scale(w/f.width,h/f.height)*D2D1::Matrix3x2F::Translation(pad,pad));
        auto shape=[&](float inset,float offset=0.f) {
            return D2D1::RoundedRect(D2D1::RectF(pad-inset,pad-inset+offset,
                pad+w+inset,pad+h+inset+offset),7+inset,7+inset);
        };
        for (int i=9;i>=3;--i) {
            b->SetColor(D2D1::ColorF(0x000000,.015f*(10-i)));
            t->FillRoundedRectangle(shape((float)i,2),b);
        }
        b->SetColor(D2D1::ColorF(0x202022));
        t->FillRoundedRectangle(shape(3),b);
        b->SetColor(D2D1::ColorF(0xffffff,.30f));
        t->DrawRoundedRectangle(shape(3),b,1);
        t->FillRoundedRectangle(shape(0),image.Get());
        if (!preview_.EndAndPresent(opacity)) return false;
        if (!(GetWindowLongPtrW(preview_.hwnd,GWL_STYLE)&WS_VISIBLE)) ShowWindow(preview_.hwnd,SW_SHOWNA);
        return true;
    }

    void BeginScrub(float x) {
        // The last pause notification can predate a click on Play.
        int stopped=paused_;
        Api().get_property(mpv_,"pause",MPV_FORMAT_FLAG,&stopped);
        if (!stopped && Api().set_property_string(mpv_,"pause","yes")<0) {
            buttonPress_.Cancel();
            return;
        }
        resumeAfterSeek_=!stopped && !eof_;
        paused_=true;
        seekStart_=timePos_;
        seekSent_=-1;
        hoverPart_=Part::Bottom;
        hoverItem_=ItemSeek;
        mouseDipX_=x;
        SeekAbsolute(TrackTime(x));
        DrawBottom();
    }

    void PreviewScrub() {
        KillTimer(bottomWnd_,kTimerPreview);
        if (!buttonPress_.Pressed(ItemSeek) || !draggingSeek_) return;
        SeekAbsolute(timePos_);
    }

    void MoveScrub(float x) {
        timePos_=TrackTime(x);
        // Bound decoding work without losing the last position when the
        // pointer stops between previews. The thumb itself follows every move.
        const auto since=GetTickCount64()-lastSeekTick_;
        if (since>=50 || !SetTimer(bottomWnd_,kTimerPreview,UINT(50-since),nullptr)) PreviewScrub();
        DrawBottom();
    }

    void FinishScrub(bool commit,float x=0) {
        if (bottomWnd_) KillTimer(bottomWnd_,kTimerPreview);
        if (mpv_ && loaded_) {
            SeekAbsolute(commit ? TrackTime(x) : seekStart_);
        }
        draggingSeek_=false;
        if (resumeAfterSeek_ && mpv_ && loaded_ &&
            Api().set_property_string(mpv_,"pause","no")>=0) {
            paused_=false;
            clockTick_=GetTickCount64();
            StartAnim();
        }
        resumeAfterSeek_=false;
    }

    void ApplyVolumeDrag(float x) {
        for (auto& it : BottomItems()) if (it.id == ItemVolSlider) {
            float x0 = it.r.left + 4.0f, x1 = it.r.right - 4.0f;
            SetVolume(100.0 * std::clamp((x - x0) / (std::max)(1.0f, x1 - x0), 0.0f, 1.0f), false);
        }
        DrawBottom();
    }

#ifdef ZENITH_SMOKE_TESTS
    std::vector<Item>* testCommands_ = nullptr;
#endif
    void ClickItem(Item id) {
#ifdef ZENITH_SMOKE_TESTS
        if (testCommands_) { testCommands_->push_back(id); return; }
#endif
        if (id >= ItemRate0 && id <= ItemRate4) {
            speedMenu_ = false;
            SetSpeed(kSpeeds[id-ItemRate0]);
            return;
        }
        switch (id) {
        case ItemOptions: ShowContextMenu(Compact()); break;
        case ItemCompact: if(host_.toggleCompact)host_.toggleCompact(); break;
        case ItemPrev: if (host_.navigate) host_.navigate(-1); break;
        case ItemNext: if (host_.navigate) host_.navigate(+1); break;
        case ItemPlay: TogglePause(); break;
        case ItemVolume: ToggleMute(); break;
        case ItemInfo: MediaCommand(MediaMenu::Info); break;
        case ItemShuffle: if(host_.audioQueue&&Enabled(id)){host_.audioQueue->Mix();DrawBottom();} break;
        case ItemRepeat: if(host_.audioQueue){host_.audioQueue->Cycle();DrawBottom();} break;
        case ItemSubs: ShowTrackMenu("sub"); break;
        case ItemAudio: ShowTrackMenu("audio"); break;
        case ItemSpeed: ShowSpeedMenu(); break;
        case ItemFullscreen: if (host_.toggleFullscreen) host_.toggleFullscreen(); break;
        case ItemThumbs: if (host_.toggleThumbnails) host_.toggleThumbnails(); break;
        case ItemWinMore: ShowContextMenu(true); break;
        case ItemWinMin: if (host_.minimize) host_.minimize(); break;
        case ItemWinMax:
            if (host_.isFullscreen && host_.isFullscreen()) { if (host_.toggleFullscreen) host_.toggleFullscreen(); }
            else if (host_.toggleMaximize) host_.toggleMaximize();
            break;
        case ItemWinClose: if (host_.close) host_.close(); break;
        default: break;
        }
    }

    UINT PopupMenu(HMENU m, bool fromButton=false) {
        HidePreview();
        POINT pt{};
        if (fromButton && Compact()) pt=MediaMenu::BelowButton(parent_,HudW()-7,Dip(ControlsHeight()),dpi_);
        else if (fromButton) pt=MediaMenu::BelowButton(parent_,HudW()-3*kWinBtnW,kWinBtnH,dpi_);
        else GetCursorPos(&pt);
        menuOpen_ = true;
        if (fromButton) DrawTop();
        StartAnim();
        UINT cmd = MediaMenu::Track(m,pt,parent_,fromButton);
        menuOpen_ = false;
        if (fromButton) DrawTop();
        menuDismissTick_ = GetTickCount();
        if (menuDismissTick_ == 0) menuDismissTick_ = 1;
        Activity();
        return cmd;
    }

    void ShowTrackMenu(const char* type) {
        bool isSub = !strcmp(type, "sub");
        HMENU m = CreatePopupMenu();
        std::vector<long long> ids;
        if (isSub) {
            AppendMenuW(m, MF_STRING | (SubtitlesOn() ? 0 : MF_CHECKED), 1, L"Desactivados");
            ids.push_back(0);
        }
        int ord = 0;
        for (auto& t : tracks_) {
            if (t.type != type) continue;
            ++ord;
            AppendMenuW(m, MF_STRING | (t.selected ? MF_CHECKED : 0), (UINT_PTR)(ids.size() + 1), TrackLabel(t, ord).c_str());
            ids.push_back(t.id);
        }
        if (!isSub && ids.empty()) AppendMenuW(m, MF_STRING | MF_GRAYED, 0, L"Este vídeo no tiene audio");
        if (isSub) {
            AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
            AppendMenuW(m, MF_STRING, 900, L"Cargar subtítulos desde un archivo…");
        }
        UINT cmd = PopupMenu(m);
        DestroyMenu(m);
        if (cmd == 900) LoadSubtitleFile();
        else if (cmd >= 1 && cmd <= ids.size()) SelectTrack(type, ids[cmd - 1]);
    }

    void CloseSpeedMenu() {
        speedMenu_ = false;
        Activity();
        DrawBottom();
    }

    void ShowSpeedMenu() {
        speedMenu_ = !speedMenu_;
        Activity();
        DrawBottom();
    }

    HMENU BuildContextMenu(Appearance::Swatches* swatches=nullptr) const {
        HMENU m = CreatePopupMenu();
        if (!m) return nullptr;
        if (audioOnly_) {
            AppendMenuW(m,MF_STRING,9,Compact()?L"Volver al reproductor completo\tEsc":L"Compactar");
            if(Compact())AppendMenuW(m,MF_STRING,10,L"Centrar arriba");
            if(host_.audioQueue){
                const auto& q=*host_.audioQueue;
                AppendMenuW(m,MF_STRING|(q.shuffle?MF_CHECKED:0)|(Enabled(ItemShuffle)?0:MF_GRAYED),13,L"Aleatorio");
                if(auto repeat=CreatePopupMenu()){
                    AppendMenuW(repeat,MF_STRING|(q.repeat==AudioView::Repeat::Off?MF_CHECKED:0),14,L"Desactivado");
                    AppendMenuW(repeat,MF_STRING|(q.repeat==AudioView::Repeat::All?MF_CHECKED:0),15,L"Toda la lista");
                    AppendMenuW(repeat,MF_STRING|(q.repeat==AudioView::Repeat::One?MF_CHECKED:0),16,L"Una canción");
                    if(!AppendMenuW(m,MF_POPUP,(UINT_PTR)repeat,L"Repetir"))DestroyMenu(repeat);
                }
            }
            AppendMenuW(m,MF_STRING,11,ListVisible()&&!Compact()?L"Ocultar lista\tB":L"Lista de reproducción\tB");
            if(!Compact()){
                AppendMenuW(m,MF_STRING|(scene_.showStars?MF_CHECKED:0),17,L"Tintineo de estrellas");
                AppendMenuW(m,MF_STRING|(scene_.showWaves?MF_CHECKED:0),18,L"Ondas del vinilo");
            }
            AppendMenuW(m,MF_SEPARATOR,0,nullptr);
        }
        MediaMenu::Append(m, host_.showInfo && host_.showInfo(), mirrored_, AccentStyle().accent,dpi_,swatches,loaded_,!audioOnly_);
        if (loaded_ && Edit::CanExport(path_,movie_)) {
            if (HMENU copies=CreatePopupMenu()) {
                AppendMenuW(copies,MF_STRING,MediaMenu::CopyH264,L"Alta compatibilidad · H.264…");
                AppendMenuW(copies,MF_STRING,MediaMenu::CopyLossless,L"Sin pérdida · HEVC (archivo más grande)…");
                if (!AppendMenuW(m,MF_POPUP,(UINT_PTR)copies,L"Guardar copia compatible")) DestroyMenu(copies);
            }
            if (movie_.Reflected())
                AppendMenuW(m,MF_STRING,MediaMenu::FixMirror,L"Fijar el espejo actual sin pérdida");
        }
        AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
        AppendMenuW(m, MF_STRING, 1, (paused_ || eof_) ? L"Reproducir\tEspacio" : L"Pausa\tEspacio");
        AppendMenuW(m, MF_STRING, 2, (host_.isFullscreen && host_.isFullscreen()) ? L"Salir de pantalla completa\tF" : L"Pantalla completa\tF");
        AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
        if (!audioOnly_) AppendMenuW(m, MF_STRING, 3, L"Subtítulos…\tS");
        if (audioOnly_ || CountTracks("audio") > 1) AppendMenuW(m, MF_STRING, 4, L"Pista de audio…\tA");
        if(Compact()){
            if(auto rates=CreatePopupMenu()){
                for(int i=0;i<(int)std::size(kSpeeds);++i)
                    AppendMenuW(rates,MF_STRING|(std::abs(kSpeeds[i]-speed_)<.01?MF_CHECKED:0),
                                20+i,SpeedLabel(kSpeeds[i]).c_str());
                if(!AppendMenuW(m,MF_POPUP,(UINT_PTR)rates,L"Velocidad"))DestroyMenu(rates);
            }
        }else AppendMenuW(m, MF_STRING, 5, L"Velocidad…");
        if (CanZoom()) {
            AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
            AppendMenuW(m, MF_STRING | (IsZoomed() ? 0 : MF_GRAYED), 7, L"Ajustar a la ventana\t0");
            AppendMenuW(m, MF_STRING, 8, L"Tamaño real (100 %)\t1");
        }
        AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
        AppendMenuW(m, MF_STRING, 6, L"Mostrar en el Explorador\tCtrl+E");
        if (!audioOnly_) MediaMenu::AddPhotoFolders(m,host_.findingPhotos && host_.findingPhotos(),false);
        MediaMenu::AddWindowOptions(m,parent_,!!host_.openIPhone);
        if(Compact()){
            AppendMenuW(m,MF_SEPARATOR,0,nullptr);
            AppendMenuW(m,MF_STRING,12,L"Cerrar reproductor\tAlt+F4");
        }
        return m;
    }

    void ShowContextMenu(bool fromButton=false) {
        Appearance::Swatches swatches;
        HMENU m = BuildContextMenu(&swatches);
        if (!m) return;
        UINT cmd = PopupMenu(m,fromButton);
        DestroyMenu(m);
        if(cmd>=20 && cmd<20+std::size(kSpeeds)){SetSpeed(kSpeeds[cmd-20]);return;}
        switch (cmd) {
            case 1: TogglePause(); break;
            case 2: if (host_.toggleFullscreen) host_.toggleFullscreen(); break;
            case 3: ShowTrackMenu("sub"); break;
            case 4: ShowTrackMenu("audio"); break;
            case 5: ShowSpeedMenu(); break;
            case 6: if (host_.revealInExplorer) host_.revealInExplorer(); break;
            case 7: ZoomFit(); break;
            case 8: Zoom100(); break;
            case 9: if(host_.toggleCompact)host_.toggleCompact(); break;
            case 10:
                if(Compact()){
                    host_.mini->position=AudioMini::Range/2;
                    host_.mini->Place(parent_,(UINT)dpi_);
                    if(host_.rememberMini)host_.rememberMini();
                }
                break;
            case 11: if(host_.toggleThumbnails)host_.toggleThumbnails(); break;
            case 12: if(host_.close)host_.close(); break;
            case 13: ClickItem(ItemShuffle);break;
            case 14: case 15: case 16:
                if(host_.audioQueue){host_.audioQueue->repeat=AudioView::Repeat(cmd-14);DrawBottom();}
                break;
            case 17: scene_.showStars=!scene_.showStars;StartAnim();break;
            case 18: scene_.showWaves=!scene_.showWaves;StartAnim();break;
            default: if (cmd) MediaCommand(cmd); break;
        }
    }

    void LoadSubtitleFile() {
        wchar_t buf[MAX_PATH * 4]{};
        OPENFILENAMEW ofn{};
        ofn.lStructSize = sizeof(ofn);
        ofn.hwndOwner = parent_;
        ofn.lpstrFilter = L"Subtítulos\0*.srt;*.ass;*.ssa;*.vtt;*.sub;*.sup\0Todos los archivos\0*.*\0";
        ofn.lpstrFile = buf;
        ofn.nMaxFile = (DWORD)(sizeof(buf) / sizeof(buf[0]));
        ofn.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST;
        std::wstring dir = std::filesystem::path(path_).parent_path().wstring();
        ofn.lpstrInitialDir = dir.c_str();
        if (GetOpenFileNameW(&ofn)) {
            std::string u = ToUtf8(buf);
            Command({ "sub-add", u.c_str(), "select" });
            ShowToast(L"Subtítulos cargados");
        }
    }

    // Measure against the starting screen coordinate, not the moving client
    // origin. Once the drag threshold is crossed it can never become a click.
    bool MoveMini(POINT pc) {
        if(!miniGrab_ || !Compact())return false;
        ClientToScreen(parent_,&pc);
        const auto dx=pc.x-pressPt_.x,dy=pc.y-pressPt_.y;
        if(!miniMoved_ && std::max(std::abs(dx),std::abs(dy))<Px(4))return false;
        miniMoved_=true;
        host_.mini->Slide(parent_,miniStartLeft_+dx);
        return true;
    }

    int AudioHit(POINT pc)const{
        if(!audioOnly_||Compact()||!host_.audioQueue||OnResizeBorder(pc))return -1;
        return scene_.Hit(Dip(pc.x),Dip(pc.y),host_.audioQueue->count);
    }
    LPCWSTR AudioCursor(POINT pc)const{
        if(scene_.grabbing||scene_.Scrolling())return IDC_ARROW;
        const auto hit=AudioHit(pc);
        return hit>=0||hit==AudioView::Scene::Close?IDC_HAND:IDC_ARROW;
    }
    void EndAudioGesture(bool commit,int hit){
        const auto press=scene_.press;
        if(press==-1)return;
        const bool scrolling=scene_.Scrolling();
        const bool drag=scene_.grabbing;
        scene_.press=-1;scene_.grabbing=false;
        const auto drop=scene_.drop;scene_.drop=-1;
        if(GetCapture()==inputWnd_)ReleaseCapture();
        if(scrolling){
            if(!commit)scene_.scroll=scene_.scrollStart;
            if(host_.audioQueue)scene_.Clamp(host_.audioQueue->count);
            scene_.hover=hit;
        }else if(press==AudioView::Scene::Disc){
            if(drag&&loaded_){
                seekSent_=-1;SeekAbsolute(commit?timePos_:seekStart_);
                if(resumeAfterSeek_){Api().set_property_string(mpv_,"pause","no");paused_=false;}
                resumeAfterSeek_=false;StartAnim();DrawBottom();
            }
        }else if(commit&&press>=0&&drop>=0&&press!=drop&&hit==drop){
            if(host_.reorder)host_.reorder(press,drop);
        }else if(commit&&press==hit){
            if(press==AudioView::Scene::Close)ToggleList();
            else if(press>=0&&host_.audioQueue){
                if(size_t(press)==host_.audioQueue->current)TogglePause();
                else if(host_.audioEvent)host_.audioEvent(3,press);
            }
        }
        if(inputWnd_)InvalidateRect(inputWnd_,nullptr,FALSE);
    }
    bool AudioPointer(UINT m,WPARAM w,LPARAM l){
        if(!audioOnly_||Compact()||!host_.audioQueue)return false;
        if(m==WM_CAPTURECHANGED||m==WM_CANCELMODE){
            if(scene_.press!=-1)EndAudioGesture(false,-1);
            return false;
        }
        if(m==WM_MOUSELEAVE){scene_.hover=-1;return false;}
        if(m!=WM_LBUTTONDOWN&&m!=WM_LBUTTONDBLCLK&&m!=WM_LBUTTONUP&&m!=WM_MOUSEMOVE)return false;
        POINT pc{GET_X_LPARAM(l),GET_Y_LPARAM(l)};
        // A captured thumb follows the vertical pointer even over the resize
        // border or another row. Never turn its release into a song click.
        if(scene_.Scrolling()){
            if(scene_.press==AudioView::Scene::ScrollThumb){
                scene_.DragScroll(Dip(pc.y),host_.audioQueue->count);
                InvalidateRect(inputWnd_,nullptr,FALSE);
            }
            if(m==WM_LBUTTONUP)EndAudioGesture(true,AudioHit(pc));
            return true;
        }
        const auto hit=AudioHit(pc);
        const auto angle=std::atan2(Dip(pc.y)-scene_.cy,Dip(pc.x)-scene_.cx);
        if(m==WM_MOUSEMOVE){
            if(scene_.hover!=hit){scene_.hover=hit;InvalidateRect(inputWnd_,nullptr,FALSE);}
            if(scene_.grabbing){
                const double change=std::remainder(angle-scene_.needle,6.28318530718);
                scene_.needle=angle;
                timePos_=std::clamp(timePos_+change*AudioView::Scene::Period/6.28318530718,0.,duration_);
                InvalidateRect(inputWnd_,nullptr,FALSE);DrawBottom();return true;
            }
            if(scene_.press>=0){
                scene_.drop=hit>=0?hit:-1;return true;
            }
            return false;
        }
        if(m==WM_LBUTTONUP){
            if(scene_.press==-1)return false;
            EndAudioGesture(true,hit);return true;
        }
        if(hit==-1||speedMenu_||ClickClosedMenu())return false;
        scene_.press=hit;scene_.drop=-1;SetCapture(inputWnd_);
        if(scene_.Scrolling()){
            scene_.BeginScroll(Dip(pc.y),host_.audioQueue->count);
            InvalidateRect(inputWnd_,nullptr,FALSE);
        }else if(hit==AudioView::Scene::Disc&&loaded_&&duration_>0){
            scene_.grabbing=true;scene_.needle=angle;seekStart_=timePos_=DisplayTime(GetTickCount64());
            resumeAfterSeek_=!Paused();paused_=true;
            Api().set_property_string(mpv_,"pause","yes");DrawBottom();
        }
        return true;
    }
    LRESULT OverlayMsg(HWND h, UINT m, WPARAM w, LPARAM l) {
        // The caption (notably Close), the strip and the details panel must
        // leave all four resize grips to the underlying input window.
        if (m==WM_NCHITTEST && h!=inputWnd_) {
            POINT pc{GET_X_LPARAM(l),GET_Y_LPARAM(l)};
            ScreenToClient(parent_,&pc);
            if (OnResizeBorder(pc)) return HTTRANSPARENT;
        }
        if (h==strip_.hwnd) {
            switch (m) {
                case WM_MOUSEMOVE:
                case WM_LBUTTONDOWN:
                case WM_LBUTTONDBLCLK:
                case WM_LBUTTONUP: {
                    if (m==WM_MOUSEMOVE) {
                        TRACKMOUSEEVENT track{sizeof(track),TME_LEAVE,h,0};
                        TrackMouseEvent(&track);
                    } else Activity();
                    const auto pt=ToParentClient(h,l);
                    return SendMessageW(parent_,m,w,MAKELPARAM(pt.x,pt.y));
                }
                case WM_MOUSELEAVE:
                    if (host_.hoverInfo) host_.hoverInfo({-1,-1});
                    RefreshStrip();
                    return 0;
                case WM_MOUSEWHEEL: return SendMessageW(parent_,m,w,l);
                case WM_SETCURSOR: SetCursor(LoadCursorW(nullptr,IDC_ARROW)); return TRUE;
            }
        }
        // The panel shares the parent origin and its existing press/release
        // logic. Transparent pixels fall through to the video automatically.
        if (h==info_.hwnd) {
            switch (m) {
                case WM_MOUSEMOVE: {
                    POINT pt{GET_X_LPARAM(l),GET_Y_LPARAM(l)};
                    PointerActivity(pt);
                    TRACKMOUSEEVENT track{sizeof(track), TME_LEAVE, h, 0};
                    TrackMouseEvent(&track);
                    if (host_.hoverInfo && host_.hoverInfo(pt)) DrawInfo();
                    return 0;
                }
                case WM_MOUSELEAVE:
                    if (host_.hoverInfo && host_.hoverInfo({-1,-1})) DrawInfo();
                    return 0;
                case WM_LBUTTONDOWN:
                case WM_LBUTTONDBLCLK:
                    if (ClickClosedMenu()) return 0;
                    Activity();
                    return SendMessageW(parent_,WM_LBUTTONDOWN,w,l);
                case WM_LBUTTONUP:
                case WM_MOUSEWHEEL:
                    return SendMessageW(parent_,m,w,l);
                case WM_SETCURSOR:
                    SetCursor(LoadCursorW(nullptr,IDC_ARROW));
                    return TRUE;
            }
        }
        Part part = h == topWnd_ ? Part::Top : h == bottomWnd_ ? Part::Bottom : Part::Input;
        if(h==inputWnd_&&AudioPointer(m,w,l))return 0;
        switch (m) {
        case WM_APP_MPV_WAKEUP:
            ProcessEvents();
            return 0;
        case WM_TIMER:
            if (w==kTimerHover && h==bottomWnd_) { PreviewTick(); return 0; }
            if (w==kTimerPreview && h==bottomWnd_) { PreviewScrub(); return 0; }
            if (w == kTimerAnim) {
                // While the high-resolution one-shot is active it is the only
                // clock for these layers. Fall back inside nested modal loops.
                const auto now=ViewerBar::Milliseconds();
                if (!host_.stripScheduled || !host_.stripScheduled() ||
                    now-stripMotion_.start>stripMotion_.duration+24) OnAnimTimer(now);
            }
            return 0;
        case WM_MOUSEACTIVATE:
            return MA_ACTIVATE; // activates ZenithView's main window; the keyboard focus stays there
        case WM_SETCURSOR: {
            POINT sp; GetCursorPos(&sp);
            POINT pc = sp; ScreenToClient(parent_, &pc);
            int ht = host_.frameHitTest ? host_.frameHitTest(pc) : HTCLIENT;
            LPCWSTR cur = IDC_ARROW;
            if(h==inputWnd_&&audioOnly_){
                cur=AudioCursor(pc);
                if(scene_.grabbing||scene_.Scrolling())ht=HTCLIENT;
            }
            switch (ht) {
                case HTLEFT: case HTRIGHT: cur = IDC_SIZEWE; break;
                case HTTOP: case HTBOTTOM: cur = IDC_SIZENS; break;
                case HTTOPLEFT: case HTBOTTOMRIGHT: cur = IDC_SIZENWSE; break;
                case HTTOPRIGHT: case HTBOTTOMLEFT: cur = IDC_SIZENESW; break;
                default:
                    if (part == Part::Input && hudAlpha_ <= 0.0f && !paused_ && loaded_) { SetCursor(nullptr); return TRUE; }
                    break;
            }
            SetCursor(LoadCursorW(nullptr, cur));
            return TRUE;
        }
        case WM_MOUSEMOVE: {
            POINT pc = ToParentClient(h, l);
            if(buttonPress_.Owns(h) && MoveMini(pc))return 0;
            float x, y;
            PartCoords(part, pc, x, y);
            mouseDipX_ = x;
            if (!tracking_[(int)part]) {
                TRACKMOUSEEVENT tme{ sizeof(tme), TME_LEAVE, h, 0 };
                TrackMouseEvent(&tme);
                tracking_[(int)part] = true;
            }
            // Seeking tracks the first pixel. Volume keeps its click threshold.
            if (buttonPress_.Owns(h) && buttonPress_.Pressed(ItemSeek)) {
                hoverPart_=Part::Bottom;
                hoverItem_=InButton(Bar().Seek(),x,y) ? ItemSeek : ItemNone;
                if (pc.x!=pressPt_.x) draggingSeek_=true;
                if (draggingSeek_) MoveScrub(x);
                else DrawBottom();
                return 0;
            }
            if (buttonPress_.Owns(h) && buttonPress_.Pressed(ItemVolSlider) &&
                std::abs(pc.x-pressPt_.x)>=Px(3.f)) draggingVolume_=true;
            if (draggingVolume_) { ApplyVolumeDrag(x); return 0; }
            if (videoPressed_) {
                // Dragging a zoomed video moves it, like a photo
                int dx = pc.x - pressPt_.x, dy = pc.y - pressPt_.y;
                if (!videoPanning_ && IsZoomed() && (std::abs(dx) > Px(4.0f) || std::abs(dy) > Px(4.0f))) {
                    videoPanning_ = true;
                    zoomAnim_ = false;
                    SetCursor(LoadCursorW(nullptr, IDC_SIZEALL));
                }
                if (videoPanning_) PanBy(dx, dy);
                return 0;
            }
            // The caption can appear underneath a stationary pointer. Update
            // its hover hint without restarting the inactivity countdown.
            if (!PointerActivity(pc) && part==Part::Input) return 0;
            Item it = HitItem(part, x, y);
            Part hp = (part == Part::Input) ? Part::Input : part;
            bool hudPart = part != Part::Input && (it != ItemNone || part == Part::Bottom || y < kTopBarH);
            Part newHoverPart = hudPart ? hp : Part::Input;
            bool wasHidden = hudAlpha_ <= 0.0f;
            if (it != hoverItem_ || newHoverPart != hoverPart_ || part == Part::Bottom) {
                hoverItem_ = it;
                hoverPart_ = newHoverPart;
                if (CanPreview()) HoverTimeline();
                else HidePreview();
                if (part == Part::Top) DrawTop(); else DrawBottom();
            }
            if (wasHidden) UpdateCursor();
            return 0;
        }
        case WM_MOUSELEAVE:
            tracking_[(int)part] = false;
            if (part==Part::Bottom) HidePreview();
            if (hoverPart_ == part) {
                hoverPart_ = Part::Input;
                hoverItem_ = ItemNone;
                if (part == Part::Top) DrawTop(); else if (part == Part::Bottom) DrawBottom();
            }
            return 0;
        case WM_LBUTTONDOWN:
        case WM_LBUTTONDBLCLK: {
            if (ClickClosedMenu()) return 0; // this click only closed a menu
            HidePreview();
            bool dbl = m == WM_LBUTTONDBLCLK;
            POINT pc = ToParentClient(h, l);
            float x, y;
            PartCoords(part, pc, x, y);
            Activity();
            lastMouse_ = pc;
            Item it = HitItem(part, x, y);
            if (speedMenu_ && it != ItemSpeed && !(it >= ItemRate0 && it <= ItemRate4)) {
                CloseSpeedMenu();
                if (it != ItemWinMore) return 0;
            }
            if (Compact() && part==Part::Bottom && it!=ItemSeek && it!=ItemVolSlider) {
                RECT wr{};
                GetWindowRect(parent_,&wr);
                miniStartLeft_=wr.left;
                pressPt_=pc;
                ClientToScreen(parent_,&pressPt_);
                buttonPress_.Begin(h,it);
                miniGrab_=buttonPress_.Owns(h);
                miniMoved_=false;
                return 0;
            }
            if (it != ItemNone) {
                if (it == ItemSeek && (!mpv_ || !loaded_ || duration_ <= 0.0)) return 0;
                pressPt_ = pc;
                buttonPress_.Begin(h, it);
                if (buttonPress_.Pressed(ItemSeek)) BeginScrub(x);
                return 0;
            }
            if (part == Part::Bottom && InButton(Bar().box,x,y)) return 0;
            if (StartFrameAction(pc, dbl)) return 0;
            if (dbl) {
                // The first click already toggled pause: undo it and go fullscreen
                if (host_.toggleFullscreen) host_.toggleFullscreen();
                if (lastToggleRestarted_) {
                    // That click had restarted a finished video: put it back at the end
                    Command({ "seek", "100", "absolute-percent+exact" });
                    Api().set_property_string(mpv_, "pause", "yes");
                    lastToggleRestarted_ = false;
                } else {
                    TogglePause();
                }
            } else {
                // Pause on release: a drag over a zoomed video moves it instead
                videoPressed_ = true;
                videoPanning_ = false;
                pressPt_ = pc;
                panStartX_ = panX_;
                panStartY_ = panY_;
                SetCapture(h);
            }
            return 0;
        }
        case WM_LBUTTONUP:
            lastMouse_ = ToParentClient(h,l);
            Activity();
            if (buttonPress_.Owns(h)) {
                if(miniGrab_){
                    const bool dragged=MoveMini(lastMouse_);
                    miniGrab_=miniMoved_=false;
                    if(dragged){
                        buttonPress_.Cancel();
                        hoverItem_=ItemNone;
                        if(host_.rememberMini)host_.rememberMini();
                        DrawBottom();
                        return 0;
                    }
                }
                float x, y;
                PartCoords(part, ToParentClient(h, l), x, y);
                const auto button = HitItem(part, x, y);
                const bool seek = buttonPress_.Pressed(ItemSeek), volume = draggingVolume_;
                draggingVolume_ = false;
                const bool click = buttonPress_.Finish(h, button);
                if (seek) {
                    mouseDipX_=x;
                    hoverPart_=Part::Bottom;
                    hoverItem_=button==ItemSeek ? ItemSeek : ItemNone;
                    FinishScrub(draggingSeek_ || click,x);
                    DrawBottom();
                } else if (volume || (click && button == ItemVolSlider)) {
                    ApplyVolumeDrag(x);
                    if (host_.volumeChanged) host_.volumeChanged(volume_, muted_);
                } else {
                    if (part == Part::Top) DrawTop(); else DrawBottom();
                    if (click) ClickItem(button);
                }
                return 0;
            }
            if (videoPressed_) {
                bool panned = videoPanning_;
                videoPressed_ = videoPanning_ = false;
                ReleaseCapture();
                POINT pc = ToParentClient(h, l);
                float x, y;
                PartCoords(part, pc, x, y);
                if (!panned && std::abs(pc.x - pressPt_.x) <= Px(4.0f) &&
                    std::abs(pc.y - pressPt_.y) <= Px(4.0f) && HitItem(part, x, y) == ItemNone) TogglePause();
            }
            return 0;
        case WM_CANCELMODE:
            if (buttonPress_.Owns(h)) CancelButtonPress();
            break;
        case WM_CAPTURECHANGED:
            // Finish clears ownership before releasing capture. Only an
            // unexpected loss should roll back the seek and restore pause.
            if (buttonPress_.Owns(h)) CancelButtonPress();
            videoPressed_ = videoPanning_ = false;
            return 0;
        case WM_RBUTTONDOWN:
            HidePreview();
            if (speedMenu_) CloseSpeedMenu();
            rightDownClosedMenu_ = ClickClosedMenu();
            return 0;
        case WM_RBUTTONUP:
            if (rightDownClosedMenu_ || ClickClosedMenu()) { rightDownClosedMenu_ = false; return 0; }
            ShowContextMenu();
            return 0;
        case WM_XBUTTONUP:
            if (host_.navigate) host_.navigate(GET_XBUTTON_WPARAM(w) == XBUTTON1 ? -1 : +1);
            return TRUE;
        case WM_MOUSEWHEEL:
            OnWheel(GET_WHEEL_DELTA_WPARAM(w), POINT{ GET_X_LPARAM(l), GET_Y_LPARAM(l) });
            return 0;
        case WM_ERASEBKGND:
            return 1;
        case WM_PAINT: {
            PAINTSTRUCT ps;
            BeginPaint(h, &ps);
            if (h==inputWnd_ && (!audioOnly_ || !PaintAudio(ps.hdc))) Palette::FillCanvas(ps.hdc,ps.rcPaint);
            EndPaint(h, &ps);
            return 0;
        }
        }
        return DefWindowProcW(h, m, w, l);
    }

    Host host_;
    bool miniGrab_=false,miniMoved_=false;
    LONG miniStartLeft_=0;
    HWND parent_ = nullptr;
    HWND hostWnd_ = nullptr;
    HWND inputWnd_ = nullptr;
    bool waitingForFrame_=false;
    bool audioOnly_=false;
    std::wstring audioTitle_,audioArtist_,audioFormat_;
    AudioView::Scene scene_;
    LPARAM audioSerial_=0;
    ComPtr<ID2D1DCRenderTarget> audioTarget_;
    HWND bottomWnd_ = nullptr;
    HWND timelineWnd_ = nullptr;
    HWND topWnd_ = nullptr;
    float dpi_ = 96.0f;
    mpv_handle* mpv_ = nullptr;
    std::atomic<bool> wakeupPending_{ false };

    // File / playback state (mirrors of mpv properties)
    std::wstring path_;
    bool loaded_ = false;
    double timePos_ = 0.0;
    double duration_ = 0.0;
    bool paused_ = false;
    bool eof_ = false;
    double volume_ = 100.0;
    bool muted_ = false;
    double speed_ = 1.0;
    long long width_ = 0, height_ = 0;
    int rotation_ = 0;
    bool explicitTrack_ = false;
    Edit::Movie movie_;
    Edit::Movie::Matrix undoMatrix_{};
    UINT undoCmd_=0;
    bool canUnmirror_=false;
    bool mirrored_ = false;
    std::vector<TrackInfo> tracks_;
    std::wstring errorText_;

    // UI state
    float hudAlpha_ = 0.0f;
    ViewerBar::Motion hudMotion_;
    ViewerBar::StripMotion stripMotion_;
    int stripPx_ = 0, stripFullPx_ = 0;
    int controlsInset_ = 0;
    bool pinControls_ = false;
    BarFrame returnFrame_{0,255,false};
    int lastRailY_ = -1;
    float lastFillPx_ = -1;
    double clockPos_ = 0;
    ULONGLONG clockTick_ = 0;
    bool speedMenu_ = false;
    ULONGLONG lastActivity_ = 0;
    bool animTimer_ = false;
    UINT animInterval_ = 0;
    bool lastToggleRestarted_ = false;
    DWORD menuDismissTick_ = 0;
    bool rightDownClosedMenu_ = false;
    // zoom / pan
    double zoom_ = 1.0, zoomTarget_ = 1.0, zoomAnchorX_ = 0.0, zoomAnchorY_ = 0.0;
    bool zoomAnim_ = false;
    double panX_ = 0.0, panY_ = 0.0, panStartX_ = 0.0, panStartY_ = 0.0;
    double pushedZoom_ = 0.0, pushedPanX_ = 0.0, pushedPanY_ = 0.0;
    bool videoPressed_ = false, videoPanning_ = false;
    POINT pressPt_{ 0, 0 };
    bool subsRaised_ = false;
    int64_t subMargin_ = 34;
    double pendingSeek_ = 0.0;
    bool menuOpen_ = false;
    Part hoverPart_ = Part::Input;
    Item hoverItem_ = ItemNone;
    ButtonPress<Item> buttonPress_;
    bool tracking_[3] = { false, false, false };
    POINT lastMouse_{ -1, -1 };
    float mouseDipX_ = 0.0f;
    bool draggingSeek_ = false;
    bool resumeAfterSeek_ = false;
    double seekStart_ = 0;
    double seekSent_ = -1;
    ULONGLONG settlingUntil_ = 0;
    bool draggingVolume_ = false;
    ULONGLONG lastSeekTick_ = 0;
    std::wstring toastText_;
    float toastAlpha_ = 0.0f;
    ULONGLONG toastTick_ = 0;

    // Drawing resources
    ComPtr<ID2D1Factory> factory_;
    ComPtr<IDWriteFactory> dwrite_;
    ComPtr<IDWriteTextFormat> tfTitle_, tfUi_, tfUiBold_, tfTime_;
    ComPtr<ID2D1PathGeometry> playGeo_, speakerGeo_;
    LayeredSurface top_, bottom_, timeline_, info_, strip_;
    LayeredSurface preview_;
    PreviewFrames previewReader_;
    std::shared_ptr<PreviewFrames::Frame> previewFrame_;
    POINT previewOrigin_{};
    bool hoverArmed_=false, previewShown_=false, previewFailed_=false;
    UINT previewOrientation_=1;
    double previewTarget_=-1;
    ULONGLONG previewStart_=0,previewFade_=0;
    bool stripDirty_=false;
};

} // namespace zenith_video
