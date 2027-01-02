#ifndef UNICODE
#define UNICODE
#endif
#define _UNICODE
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX

#include <windows.h>
#include <windowsx.h>
#include <dwmapi.h>
#include <d2d1.h>
#include <d2d1_1.h>
#include <dwrite.h>
#include <wincodec.h>
#include <commdlg.h>
#include <shellapi.h>
#include <shlobj.h>
#include <shlwapi.h>
#include <shobjidl.h>
#include <commctrl.h>
#include <wrl/client.h>

#include <atomic>
#include <chrono>
#include <memory>
#include <string>
#include <vector>
#include <unordered_map>
#include <unordered_set>
#include <list>
#include <algorithm>
#include <cmath>
#include <filesystem>
#include <sstream>
#include <iomanip>
#include <thread>
#include <mutex>

#include "settings.h"
#include "installer.h"
#include "iphone_launcher.h"
#include "ui_draw.h"
#include "viewer_bar.h"
#include "button_press.h"
#include "video_mode.h"
#include "update_panel.h"
#include "welcome.h"
#include "image_loader.h"
#include "photo_print.h"
#include "media_open.h"
#include "photo_folders.h"
#include "image_props.h"
#include "thumb_worker.h"
#include "prefetcher.h"

#pragma comment(lib, "d2d1.lib")
#pragma comment(lib, "dwrite.lib")
#pragma comment(lib, "windowscodecs.lib")
#pragma comment(lib, "dwmapi.lib")
#pragma comment(lib, "shlwapi.lib")
#pragma comment(lib, "shell32.lib")
#pragma comment(lib, "comdlg32.lib")
#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "oleaut32.lib")
#pragma comment(lib, "user32.lib")
#pragma comment(lib, "gdi32.lib")
#pragma comment(lib, "winspool.lib")

#ifndef DWMWA_USE_IMMERSIVE_DARK_MODE
#define DWMWA_USE_IMMERSIVE_DARK_MODE 20
#endif
#ifndef DWMWA_WINDOW_CORNER_PREFERENCE
#define DWMWA_WINDOW_CORNER_PREFERENCE 33
#endif
#ifndef DWMWA_BORDER_COLOR
#define DWMWA_BORDER_COLOR 34
#endif

constexpr UINT WM_APP_FOLDER_READY = WM_APP + 102;
constexpr UINT WM_APP_FULLRES_READY = WM_APP + 103;
constexpr UINT WM_APP_VIDEO_NAV = WM_APP + 104;     // wParam: +1 / -1 (posted by the video controls)
constexpr UINT WM_APP_SETUP_DONE = WM_APP + 105;    // wParam: 1 = installed, 0 = failed (see StartSetup)
constexpr UINT WM_APP_SETUP_LAUNCHED = WM_APP + 106; // wParam: 1 = the installed copy is already opening

using Microsoft::WRL::ComPtr;

// Watches a Shell delete operation to know whether the file really went to the Recycle Bin
// (USB sticks, SD cards and network drives have no Recycle Bin: there the delete is permanent).
class DeleteProgressSink : public IFileOperationProgressSink {
public:
    bool deleted = false;
    bool recycled = false;

    IFACEMETHODIMP QueryInterface(REFIID riid, void** ppv) override {
        if (!ppv) return E_POINTER;
        if (riid == IID_IUnknown || riid == __uuidof(IFileOperationProgressSink)) {
            *ppv = static_cast<IFileOperationProgressSink*>(this);
            AddRef();
            return S_OK;
        }
        *ppv = nullptr;
        return E_NOINTERFACE;
    }
    IFACEMETHODIMP_(ULONG) AddRef() override { return (ULONG)InterlockedIncrement(&ref_); }
    IFACEMETHODIMP_(ULONG) Release() override { return (ULONG)InterlockedDecrement(&ref_); } // lives on the stack

    IFACEMETHODIMP StartOperations() override { return S_OK; }
    IFACEMETHODIMP FinishOperations(HRESULT) override { return S_OK; }
    IFACEMETHODIMP PreRenameItem(DWORD, IShellItem*, LPCWSTR) override { return S_OK; }
    IFACEMETHODIMP PostRenameItem(DWORD, IShellItem*, LPCWSTR, HRESULT, IShellItem*) override { return S_OK; }
    IFACEMETHODIMP PreMoveItem(DWORD, IShellItem*, IShellItem*, LPCWSTR) override { return S_OK; }
    IFACEMETHODIMP PostMoveItem(DWORD, IShellItem*, IShellItem*, LPCWSTR, HRESULT, IShellItem*) override { return S_OK; }
    IFACEMETHODIMP PreCopyItem(DWORD, IShellItem*, IShellItem*, LPCWSTR) override { return S_OK; }
    IFACEMETHODIMP PostCopyItem(DWORD, IShellItem*, IShellItem*, LPCWSTR, HRESULT, IShellItem*) override { return S_OK; }
    IFACEMETHODIMP PreDeleteItem(DWORD, IShellItem*) override { return S_OK; }
    IFACEMETHODIMP PostDeleteItem(DWORD, IShellItem*, HRESULT hr, IShellItem* newlyCreated) override {
        if (SUCCEEDED(hr)) {
            deleted = true;
            recycled = (newlyCreated != nullptr); // the item now living in the Recycle Bin
        }
        return S_OK;
    }
    IFACEMETHODIMP PreNewItem(DWORD, IShellItem*, LPCWSTR) override { return S_OK; }
    IFACEMETHODIMP PostNewItem(DWORD, IShellItem*, LPCWSTR, LPCWSTR, DWORD, HRESULT, IShellItem*) override { return S_OK; }
    IFACEMETHODIMP UpdateProgress(UINT, UINT) override { return S_OK; }
    IFACEMETHODIMP ResetTimer() override { return S_OK; }
    IFACEMETHODIMP PauseTimer() override { return S_OK; }
    IFACEMETHODIMP ResumeTimer() override { return S_OK; }

private:
    LONG ref_ = 1;
};

// Largest monitor (physical pixels): photos are decoded at most at this size until you zoom in
static void GetLargestMonitorSize(UINT& w, UINT& h) {
    struct Acc { UINT w = 0, h = 0; } acc;
    EnumDisplayMonitors(nullptr, nullptr, [](HMONITOR mon, HDC, LPRECT, LPARAM lp) -> BOOL {
        auto* a = reinterpret_cast<Acc*>(lp);
        MONITORINFO mi{ sizeof(mi) };
        if (GetMonitorInfoW(mon, &mi)) {
            a->w = (std::max)(a->w, (UINT)(mi.rcMonitor.right - mi.rcMonitor.left));
            a->h = (std::max)(a->h, (UINT)(mi.rcMonitor.bottom - mi.rcMonitor.top));
        }
        return TRUE;
    }, reinterpret_cast<LPARAM>(&acc));
    w = acc.w ? acc.w : 3840;
    h = acc.h ? acc.h : 2160;
}

// Cached DirectWrite layouts for the Details panel (built once per image, not every frame)
struct InfoRowLayout {
    std::wstring label;
    ComPtr<IDWriteTextLayout> valLayout;
    float height = 18.0f;
};
struct InfoSecLayout {
    std::wstring title;
    std::vector<InfoRowLayout> rows;
};
constexpr float SCRIM_HEIGHT = 54.0f;

enum class ToolAction {
    None,
    WinMore,
    WinMinimize,
    WinMaximize,
    WinClose,
    InfoClose,
    InfoCopy,
    CopyImage,
    Thumbnail,
    Prev,
    Next,
    ZoomOut,
    ZoomReset,
    ZoomIn,
    RotateLeft,
    RotateRight,
    FlipH,
    CropToggle,
    ThumbsToggle,
    CheckerToggle,
    InfoToggle,
    Fullscreen,
    MoreOptions,
    OpenFile,
    IPhoneBackup,
    // Welcome screen of a copy that is not installed, or has just been
    SetupInstall,
    SetupDefaults,
    // Crop bar actions
    CropAspectFree,
    CropAspect1_1,
    CropAspect16_9,
    CropAspect4_3,
    CropSaveCopy,
    CropOverwrite,
    CropCancel
};

// Two arrows may perform the same action without being the same button.
struct ButtonTarget {
    ToolAction action = ToolAction::None;
    size_t thumbnail = 0;
    bool operator==(const ButtonTarget&) const = default;
};

struct UiButton {
    ToolAction action = ToolAction::None;
    D2D1_RECT_F rect{};
    std::wstring label;
    std::wstring tooltip;
    bool toggled = false;
    bool primary = false;
    bool danger = false;
    bool enabled = true;
    bool isText = false;
};

enum class CropHandle {
    None,
    Move,
    NW, N, NE,
    W,     E,
    SW, S, SE,
    NewBox
};

constexpr UINT_PTR TIMER_ANIM_GIF = 1;
constexpr UINT_PTR TIMER_HUD_FADE = 2;
constexpr UINT_PTR TIMER_WELCOME = 3;
constexpr UINT_PTR TIMER_PHOTO_SEARCH = 4;
constexpr UINT_PTR TIMER_AUDIO_FADE = 5;

constexpr float TOPBAR_HEIGHT = 36.0f;
constexpr float WINBTN_W      = 44.0f;
constexpr float WINBTN_H      = 34.0f;
constexpr float STRIP_HEIGHT  = 82.0f;
constexpr float THUMB_W       = 86.0f;
constexpr float THUMB_H       = 58.0f;
constexpr float THUMB_GAP     = 8.0f;
constexpr float THUMB_STEP    = THUMB_W + THUMB_GAP;
constexpr size_t MAX_THUMB_CACHE = 72;

class ZenithViewApp {
    friend Dialogs::Result Dialogs::Show(HWND,Dialogs::Prompt);
#ifdef ZENITH_SMOKE_TESTS
    friend struct ::CaptionTests;
#endif
public:
    bool Init(HINSTANCE hInst, const std::wstring& initialFile, bool justInstalled = false,
              double startAt = 0.0, bool paused = false) {
        hInst_ = hInst;

        // Clean initial file path & kick off parallel image decode on a second core IMMEDIATELY,
        // overlapping disk/WIC decode with Win32 + D2D + DWM window creation!
        std::wstring cleanInit = initialFile;
        if (cleanInit.size() >= 2 && cleanInit.front() == L'"' && cleanInit.back() == L'"') {
            cleanInit = cleanInit.substr(1, cleanInit.size() - 2);
        }
        bool isInitDir = false;
        if (!cleanInit.empty()) {
            DWORD attr = GetFileAttributesW(cleanInit.c_str());
            isInitDir = (attr != INVALID_FILE_ATTRIBUTES && (attr & FILE_ATTRIBUTE_DIRECTORY) != 0);
        }

        GetLargestMonitorSize(previewMaxW_, previewMaxH_);
        const LoadOptions displayOpts = DisplayLoadOptions();

        LoadedImage parallelDecoded;
        bool parallelOk = false;
        std::thread parallelDecodeThread;
        if (!cleanInit.empty() && !isInitDir && !UsesPlayer(cleanInit)) {
            parallelDecodeThread = std::thread([&]() {
                HRESULT co = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
                ComPtr<IWICImagingFactory> wic;
                if (SUCCEEDED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&wic)))) {
                    parallelOk = LoadImageFile(wic.Get(), cleanInit, parallelDecoded, displayOpts);
                }
                wic.Reset();
                if (SUCCEEDED(co)) CoUninitialize();
            });
        }

        settings_.Load();
        accent_=Appearance::Style(settings_.accentRgb);

        if (FAILED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED))) {
            if (parallelDecodeThread.joinable()) parallelDecodeThread.join();
            return false;
        }
        comInitialized_ = true;
        zenith_setup::MigrateLegacyName();
        if (FAILED(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, d2dFactory_.GetAddressOf()))) {
            if (parallelDecodeThread.joinable()) parallelDecodeThread.join();
            return false;
        }

        CreateIconGeometries();

        WNDCLASSEXW wc{};
        wc.cbSize = sizeof(wc);
        wc.style = CS_HREDRAW | CS_VREDRAW | CS_DBLCLKS;
        wc.lpfnWndProc = StaticWndProc;
        wc.hInstance = hInst_;
        wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        wc.hIcon = LoadIconW(hInst_, MAKEINTRESOURCEW(101));
        wc.hIconSm = static_cast<HICON>(LoadImageW(hInst_,MAKEINTRESOURCEW(101),IMAGE_ICON,16,16,LR_SHARED));
        wc.hbrBackground = CreateSolidBrush(Palette::CanvasRef);
        wc.lpszClassName = ZENITH_WINDOW;
        if (!RegisterClassExW(&wc)) {
            if (parallelDecodeThread.joinable()) parallelDecodeThread.join();
            return false;
        }

        DWORD style = WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN;
        int x = settings_.windowX;
        int y = settings_.windowY;
        int w = settings_.windowW;
        int h = settings_.windowH;

        if (x != CW_USEDEFAULT && y != CW_USEDEFAULT) {
            int vx = GetSystemMetrics(SM_XVIRTUALSCREEN);
            int vy = GetSystemMetrics(SM_YVIRTUALSCREEN);
            int vw = GetSystemMetrics(SM_CXVIRTUALSCREEN);
            int vh = GetSystemMetrics(SM_CYVIRTUALSCREEN);
            if (x < vx - 100 || x > vx + vw - 100 || y < vy - 50 || y > vy + vh - 100) {
                x = CW_USEDEFAULT;
                y = CW_USEDEFAULT;
            }
        }

        hwnd_ = CreateWindowExW(
            WS_EX_ACCEPTFILES,
            wc.lpszClassName,
            ZENITH_TITLE,
            style,
            x, y, w, h,
            nullptr, nullptr, hInst_, this
        );
        if (!hwnd_) {
            if (parallelDecodeThread.joinable()) parallelDecodeThread.join();
            return false;
        }

        dpi_ = (float)GetDpiForWindow(hwnd_);
        SetWindowIcons();
        UpdateThumbDecodeSize();
        ApplyFramelessDwm();

        // Force WM_NCCALCSIZE before initial render so viewport dimensions are exact
        const auto minimum=ViewerBar::MinimumWindow((UINT)dpi_);
        SetWindowPos(hwnd_, nullptr, 0, 0, (std::max)(w,int(minimum.cx)), (std::max)(h,int(minimum.cy)),
            SWP_FRAMECHANGED | SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);

        if (parallelDecodeThread.joinable()) {
            // Direct2D belongs to this thread. Prepare the window surface while
            // WIC is still decoding into its own buffer, then upload only once.
            EnsureDeviceResources();
            parallelDecodeThread.join();
        }

        if (!cleanInit.empty()) {
            if (!isInitDir && parallelOk) {
                folderFiles_.push_back(cleanInit);
                currentIndex_ = 0;
                image_ = std::move(parallelDecoded);
                if (rt_) UploadCurrentImageBitmaps();
                ResetViewFit();
                UpdateWindowTitle();
                if (image_.isAnimated && !image_.frames.empty()) {
                    SetTimer(hwnd_, TIMER_ANIM_GIF, image_.frames[0].delayMs, nullptr);
                }
            } else {
                EnsureWicFactory();
                OpenPathFast(cleanInit, !rt_, startAt, paused);
            }
        } else {
            hudAlpha_ = 1.0f;
            winBtnsAlpha_ = 1.0f;
            PrepareWelcome(justInstalled);
        }

        // Check cursor-inside state BEFORE first paint so HUD shows cleanly on frame 1 if enabled
        POINT pt{};
        RECT wr{};
        if (GetCursorPos(&pt) && GetWindowRect(hwnd_, &wr) && PtInRect(&wr, pt)) {
            mouseInsideWindow_ = true;
            POINT cpt = pt;
            ScreenToClient(hwnd_, &cpt);
            mouseX_ = cpt.x * 96.0f / dpi_;
            mouseY_ = cpt.y * 96.0f / dpi_;
            if (!image_.frames.empty() && settings_.showHud) {
                hudAlpha_ = 1.0f;
                winBtnsAlpha_ = 1.0f;
            }
        }

        // Paint Frame 1 onto the screen IMMEDIATELY (before spawning background threads or scanning folder!)
        ShowWindow(hwnd_, settings_.maximized ? SW_SHOWMAXIMIZED : SW_SHOW);
        UpdateWindow(hwnd_);

        if (mouseInsideWindow_) {
            ArmMouseLeaveTracking(false);
        }

        // Now that Frame 1 is already visible on screen, spin up WIC, background workers, and async folder scan
        EnsureWicFactory();
        thumbWorker_.Start(hwnd_);
        SyncThumbWorker();
        prefetcher_.Start();
        fullRes_.Start(hwnd_, WM_APP_FULLRES_READY);
        // A folder opened at startup already asked for thumbnails while the worker was still off
        RequestVisibleThumbnails();

        if (!cleanInit.empty() && !isInitDir && parallelOk) {
            RefreshDetailsIfVisible();
            StartAsyncFolderScan(cleanInit);
        }

        if (justInstalled) Updates::Show(hwnd_,Updates::State::Installed);
        updatePanel_.OnStartup(hwnd_);
        KickAnim();
        return true;
    }

    int Run() {
        MSG msg{};
        for (;;) {
            if (PumpAnimationFrame()) continue;
            if (GetMessageW(&msg,nullptr,0,0)<=0) break;
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
        return (int)msg.wParam;
    }

    ~ZenithViewApp() {
        ClearPhotoFolders();
        updatePanel_.Close();
        StopFrameClock();
        if (setupThread_.joinable()) setupThread_.join(); // closed while installing: let it finish
        video_.reset();
        if (folderScanThread_.joinable()) folderScanThread_.join();
        prefetcher_.Stop();
        fullRes_.Stop();
        thumbWorker_.Stop();
        ReleaseDeviceResources();
        dwriteFactory_.Reset();
        d2dFactory_.Reset();
        wicFactory_.Reset();
        if (comInitialized_) CoUninitialize();
    }

private:
    // ---- Welcome screen: the copy you download offers to install itself (see installer.h) ----
    enum class Setup { None, Offer, Update, Incomplete, Working, Failed, Done };

    void PrepareWelcome(bool justInstalled) {
        if (justInstalled) {
            setup_ = Setup::Done;
            offerDefaults_ = !zenith_setup::IsDefaultApp();
            return;
        }
        const zenith_setup::State s = zenith_setup::Check();
        switch (s.status) {
            case zenith_setup::Status::CanInstall: setup_ = Setup::Offer; break;
            case zenith_setup::Status::CanUpdate:
                setup_ = Setup::Update;
                setupNote_ = L"Ahora tienes la " + s.installedVersion + L". Se conservan tus ajustes.";
                break;
            case zenith_setup::Status::Incomplete: setup_ = Setup::Incomplete; break;
            case zenith_setup::Status::Nothing: setup_ = Setup::None; break;
        }
    }

    void StartSetup() {
        if (setup_ != Setup::Offer && setup_ != Setup::Update && setup_ != Setup::Failed) return;
        if (!zenith_setup::CloseOpenCopies(hwnd_, false, L"Para instalar esta versión hay que cerrar las ventanas que tenga abiertas.")) return;
        if (setupThread_.joinable()) setupThread_.join();
        setup_ = Setup::Working;
        setupNote_.clear();
        Updates::Show(hwnd_,Updates::State::Installing);
        InvalidateRect(hwnd_, nullptr, FALSE);
        setupThread_ = std::thread([this, hwnd = hwnd_]() {
            HRESULT co = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
            const bool ok = zenith_setup::Install(setupError_,[](HWND owner,zenith_setup::InstallStep step) {
                PostMessageW(owner,Updates::SetupProgress,(WPARAM)step,0);
            },hwnd);
            if (SUCCEEDED(co)) CoUninitialize();
            PostMessageW(hwnd, WM_APP_SETUP_DONE, ok ? 1 : 0, 0);
        });
    }

    void OnSetupDone(bool ok) {
        if (setupThread_.joinable()) setupThread_.join();
        InvalidateRect(hwnd_, nullptr, FALSE);
        if (!ok) {
            setup_ = Setup::Failed;
            setupNote_ = setupError_;
            updatePanel_.EndInstall(setupError_);
            Updates::Show(hwnd_,Updates::State::InstallError);
            return;
        }
        if (!image_.frames.empty() || VideoActive()) { // something was opened meanwhile: do not take it away
            updatePanel_.EndInstall();
            setup_ = Setup::None;
            ShowToast(ZENITH_TITLE L" está instalado");
            return;
        }
        // Carry on in the installed copy, so that the downloaded folder can be deleted right away. It is opened from
        // another thread so that this window does not freeze if Windows takes its time to start it.
        RememberWindow();
        setupThread_ = std::thread([hwnd = hwnd_]() {
            const bool opened = zenith_setup::LaunchInstalled(L"--recien-instalado " + std::to_wstring(GetTickCount64()));
            PostMessageW(hwnd, WM_APP_SETUP_LAUNCHED, opened ? 1 : 0, 0);
        });
    }

    void OnSetupLaunched(bool opened) {
        if (setupThread_.joinable()) setupThread_.join();
        updatePanel_.EndInstall();
        if (opened && image_.frames.empty() && !VideoActive()) {
            PostMessageW(hwnd_, WM_CLOSE, 0, 0);
            return;
        }
        setup_ = Setup::Done;
        offerDefaults_ = !zenith_setup::IsDefaultApp();
        InvalidateRect(hwnd_, nullptr, FALSE);
    }

    void RememberWindow() {
        if (!fullscreen_ && !mini_.active) {
            WINDOWPLACEMENT wpInfo{ sizeof(wpInfo) };
            if (GetWindowPlacement(hwnd_, &wpInfo)) {
                settings_.maximized = (wpInfo.showCmd == SW_SHOWMAXIMIZED);
                settings_.windowX = wpInfo.rcNormalPosition.left;
                settings_.windowY = wpInfo.rcNormalPosition.top;
                settings_.windowW = wpInfo.rcNormalPosition.right - wpInfo.rcNormalPosition.left;
                settings_.windowH = wpInfo.rcNormalPosition.bottom - wpInfo.rcNormalPosition.top;
            }
        }
        settings_.Save();
    }

    LoadOptions DisplayLoadOptions() const {
        LoadOptions o;
        o.maxW = previewMaxW_;
        o.maxH = previewMaxH_;
        o.colorManage = true;
        return o;
    }

    void UpdateThumbDecodeSize() {
        float s = dpi_ / 96.0f;
        UINT w = (std::max)(140u, (UINT)std::ceil(THUMB_W * s));
        UINT h = (std::max)(100u, (UINT)std::ceil(THUMB_H * s));
        thumbWorker_.SetDecodeSize(w, h);
    }

    // The preview is decoded at screen size: once you zoom past it, load the real resolution in the background
    void MaybeRequestFullRes() {
        if (!image_.isPreview || fullResRequested_ || frameBitmaps_.empty() || image_.path.empty()) return;
        float bmpW = frameBitmaps_[0]->GetSize().width;
        if (bmpW <= 0.0f) return;
        float screenPxPerBmpPx = PhysZoom() * ((float)image_.width / bmpW);
        if (screenPxPerBmpPx > 1.02f) {
            fullResRequested_ = true;
            fullRes_.Request(image_.path);
        }
    }

    void OnFullResReady() {
        LoadedImage full;
        int r = fullRes_.Take(image_.path, full);
        if (devicePending_ && r) {
            devicePending_=false;
            const auto path=image_.path;
            PresentPhoto(path,std::move(full),r==1,false,false);
            return;
        }
        if (r == -1) {
            ShowToast(full.error.empty() ? L"No se pudo cargar a resolución completa" : full.error);
            return;
        }
        if (r != 1 || !image_.isPreview) return;
        image_.frames = std::move(full.frames);
        image_.isPreview = false;
        image_.hasAlpha = image_.hasAlpha || full.hasAlpha;
        UploadCurrentImageBitmaps();
        InvalidateRect(hwnd_, nullptr, FALSE);
    }

    void ApplyFramelessDwm() {
        BOOL dark = TRUE;
        DwmSetWindowAttribute(hwnd_, DWMWA_USE_IMMERSIVE_DARK_MODE, &dark, sizeof(dark));
        DWORD cornerPref = 2; // DWMWCP_ROUND
        DwmSetWindowAttribute(hwnd_, DWMWA_WINDOW_CORNER_PREFERENCE, &cornerPref, sizeof(cornerPref));
        COLORREF borderColor = RGB(44, 44, 44); // Neutral #2C2C2C
        DwmSetWindowAttribute(hwnd_, DWMWA_BORDER_COLOR, &borderColor, sizeof(borderColor));
        AudioMini::Window::Frame(hwnd_,mini_.active);
    }

    bool EnsureWicFactory() {
        if (wicFactory_) return true;
        return SUCCEEDED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&wicFactory_)));
    }

    // Lazy DirectWrite init: avoids loading FontCache IPC before Frame 1 when opening a photo cleanly
    bool EnsureTextFormats() {
        if (tfUi_) return true;
        if (!dwriteFactory_) {
            if (FAILED(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory),
                reinterpret_cast<IUnknown**>(dwriteFactory_.GetAddressOf())))) {
                return false;
            }
        }
        CreateTextFormats();
        return tfUi_ != nullptr;
    }

    void CreateTextFormats() {
        auto makeFmt = [&](const wchar_t* face, DWRITE_FONT_WEIGHT weight, float sz,
                           DWRITE_TEXT_ALIGNMENT hAlign, DWRITE_PARAGRAPH_ALIGNMENT vAlign,
                           ComPtr<IDWriteTextFormat>& out) {
            dwriteFactory_->CreateTextFormat(face, nullptr, weight,
                DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, sz, L"", &out);
            if (out) {
                out->SetTextAlignment(hAlign);
                out->SetParagraphAlignment(vAlign);
            }
        };

        makeFmt(UiFontFamily(), DWRITE_FONT_WEIGHT_NORMAL, 12.5f,
            DWRITE_TEXT_ALIGNMENT_CENTER, DWRITE_PARAGRAPH_ALIGNMENT_CENTER, tfUi_);
        makeFmt(UiFontFamily(), DWRITE_FONT_WEIGHT_SEMI_BOLD, 12.5f,
            DWRITE_TEXT_ALIGNMENT_CENTER, DWRITE_PARAGRAPH_ALIGNMENT_CENTER, tfUiBold_);
        makeFmt(UiFontFamily(), DWRITE_FONT_WEIGHT_SEMI_BOLD, 12.5f,
            DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER, tfTopTitle_);
        if (tfTopTitle_) {
            tfTopTitle_->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
            ComPtr<IDWriteInlineObject> ellipsis;
            if (SUCCEEDED(dwriteFactory_->CreateEllipsisTrimmingSign(tfTopTitle_.Get(), &ellipsis))) {
                DWRITE_TRIMMING tr{ DWRITE_TRIMMING_GRANULARITY_CHARACTER, 0, 0 };
                tfTopTitle_->SetTrimming(&tr, ellipsis.Get());
            }
        }
        makeFmt(L"Segoe UI", DWRITE_FONT_WEIGHT_NORMAL, 11.5f,
            DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_NEAR, tfSmallLeft_);
        makeFmt(UiFontFamily(), DWRITE_FONT_WEIGHT_SEMI_BOLD, 10.0f,
            DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER, tfSectionHdr_);
        makeFmt(UiFontFamily(), DWRITE_FONT_WEIGHT_LIGHT, 28.0f,
            DWRITE_TEXT_ALIGNMENT_CENTER, DWRITE_PARAGRAPH_ALIGNMENT_CENTER, tfTitle_);
    }

    // Device-independent icon geometries created ONCE (previously rebuilt on every frame)
    void CreateIconGeometries() {
        auto makeArc = [&](float sx, float sy, float ex, float ey, D2D1_SWEEP_DIRECTION dir, ComPtr<ID2D1PathGeometry>& out) {
            if (FAILED(d2dFactory_->CreatePathGeometry(&out))) return;
            ComPtr<ID2D1GeometrySink> sink;
            if (FAILED(out->Open(&sink))) { out.Reset(); return; }
            sink->BeginFigure(D2D1::Point2F(sx, sy), D2D1_FIGURE_BEGIN_HOLLOW);
            sink->AddArc(D2D1::ArcSegment(D2D1::Point2F(ex, ey), D2D1::SizeF(5.8f, 5.8f), 0.0f, dir, D2D1_ARC_SIZE_LARGE));
            sink->EndFigure(D2D1_FIGURE_END_OPEN);
            sink->Close();
        };
        makeArc(-4.8f, -2.5f, -2.5f, 5.2f, D2D1_SWEEP_DIRECTION_CLOCKWISE, rotLeftGeo_);
        makeArc(4.8f, -2.5f, 2.5f, 5.2f, D2D1_SWEEP_DIRECTION_COUNTER_CLOCKWISE, rotRightGeo_);
    }

    void DrawCachedGeometry(ID2D1Geometry* g, float cx, float cy, float sw) {
        if (!g) return;
        rt_->SetTransform(D2D1::Matrix3x2F::Translation(cx, cy));
        rt_->DrawGeometry(g, brush_.Get(), sw);
        rt_->SetTransform(D2D1::Matrix3x2F::Identity());
    }

    // Animation timer only runs while something is actually animating (0% CPU when idle)
    void KickAnim() {
        if (!animTimerOn_ && hwnd_) {
            SetTimer(hwnd_, TIMER_HUD_FADE, 15, nullptr);
            animTimerOn_ = true;
        }
    }

    float PhysZoom() const { return zoom_ * dpi_ / 96.0f; }     // real screen-pixel zoom (HiDPI aware)
    float OneToOneZoom() const { return 96.0f / dpi_; }        // zoom_ value for a true 1:1 pixel view

    bool EnsureDeviceResources() {
        if (rt_) return true;
        RECT rc{};
        GetClientRect(hwnd_, &rc);
        D2D1_SIZE_U size = D2D1::SizeU((UINT)(std::max)(1L, rc.right - rc.left), (UINT)(std::max)(1L, rc.bottom - rc.top));
        D2D1_RENDER_TARGET_PROPERTIES rtProps = D2D1::RenderTargetProperties();
        rtProps.dpiX = dpi_;
        rtProps.dpiY = dpi_;
        D2D1_HWND_RENDER_TARGET_PROPERTIES hwndProps = D2D1::HwndRenderTargetProperties(hwnd_, size, D2D1_PRESENT_OPTIONS_NONE);
        if (FAILED(d2dFactory_->CreateHwndRenderTarget(rtProps, hwndProps, &rt_))) return false;
        rt_->SetAntialiasMode(D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
        rt_.As(&dc_); // Direct2D 1.1 context for high-quality cubic downscaling
        rt_->CreateSolidColorBrush(Palette::TextPrimary(), &brush_);
        CreateCheckerBrush();
        {
            D2D1_GRADIENT_STOP stops[2] = {
                { 0.0f, Palette::CanvasBg(.80f) },
                { 1.0f, Palette::CanvasBg(0.f) }
            };
            ComPtr<ID2D1GradientStopCollection> stopCol;
            if (SUCCEEDED(rt_->CreateGradientStopCollection(stops, 2, &stopCol))) {
                rt_->CreateLinearGradientBrush(
                    D2D1::LinearGradientBrushProperties(D2D1::Point2F(0, 0), D2D1::Point2F(0, SCRIM_HEIGHT)),
                    stopCol.Get(), &scrimBrush_);
            }
        }
        UploadCurrentImageBitmaps();
        if (fitMode_) ResetViewFit();
        RequestVisibleThumbnails();
        return true;
    }

    void CreateCheckerBrush() {
        checkerBrush_.Reset();
        if (!rt_) return;
        const UINT sz = 16;
        std::vector<uint8_t> px(sz * sz * 4);
        for (UINT y = 0; y < sz; ++y) {
            for (UINT x = 0; x < sz; ++x) {
                bool dark = ((x / 8) + (y / 8)) % 2 == 0;
                uint8_t v = dark ? 28 : 40; // Pure neutral #1C1C1C / #282828
                size_t i = ((size_t)y * sz + x) * 4;
                px[i + 0] = v; px[i + 1] = v; px[i + 2] = v; px[i + 3] = 255;
            }
        }
        ComPtr<ID2D1Bitmap> bmp;
        D2D1_BITMAP_PROPERTIES bp = D2D1::BitmapProperties(D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED));
        if (SUCCEEDED(rt_->CreateBitmap(D2D1::SizeU(sz, sz), px.data(), sz * 4, bp, &bmp))) {
            D2D1_BITMAP_BRUSH_PROPERTIES bbp = D2D1::BitmapBrushProperties(D2D1_EXTEND_MODE_WRAP, D2D1_EXTEND_MODE_WRAP, D2D1_BITMAP_INTERPOLATION_MODE_NEAREST_NEIGHBOR);
            rt_->CreateBitmapBrush(bmp.Get(), bbp, &checkerBrush_);
        }
    }

    void ReleaseDeviceResources() {
        frameBitmaps_.clear();
        ClearThumbCache();
        checkerBrush_.Reset();
        scrimBrush_.Reset();
        brush_.Reset();
        dc_.Reset();
        rt_.Reset();
    }

    void ClearThumbCache() {
        thumbBitmaps_.clear();
        thumbPixels_.clear();
        thumbCanvas_=nullptr;
        thumbLru_.clear();
        thumbLoadedSet_.clear();
    }

    void UploadCurrentImageBitmaps() {
        frameBitmaps_.clear();
        if (!rt_ || image_.frames.empty()) return;

        // Self-heal: if device target was recreated (e.g. DPI/monitor/maximize) after CPU pixels were freed, re-decode on demand
        if (image_.frames[0].pixels.empty() && !image_.path.empty()) {
            EnsureWicFactory();
            LoadedImage reloaded;
            if (wicFactory_ && LoadImageFile(wicFactory_.Get(), image_.path, reloaded, DisplayLoadOptions())) {
                image_ = std::move(reloaded);
                fullResRequested_ = false; // zooming in will fetch the full resolution again
            }
        }

        D2D1_BITMAP_PROPERTIES bp = D2D1::BitmapProperties(
            D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED));
        const UINT maxSz = rt_->GetMaximumBitmapSize();
        for (auto& f : image_.frames) {
            if (f.pixels.empty()) continue;
            const uint8_t* data = f.pixels.data();
            UINT w = f.width, h = f.height;
            RawBuffer scaled;
            // Images larger than the GPU texture limit (e.g. panoramas > 16384 px) are downscaled for display only
            if (w > maxSz || h > maxSz) {
                EnsureWicFactory();
                double s = (std::min)((double)maxSz / w, (double)maxSz / h);
                UINT nw = (std::max)(1u, (UINT)(w * s));
                UINT nh = (std::max)(1u, (UINT)(h * s));
                ComPtr<IWICBitmap> srcBmp;
                ComPtr<IWICBitmapScaler> scaler;
                if (SUCCEEDED(wicFactory_->CreateBitmapFromMemory(w, h, GUID_WICPixelFormat32bppPBGRA, w * 4, (UINT)f.pixels.size(), f.pixels.data(), &srcBmp)) &&
                    SUCCEEDED(wicFactory_->CreateBitmapScaler(&scaler)) &&
                    SUCCEEDED(scaler->Initialize(srcBmp.Get(), nw, nh, WICBitmapInterpolationModeFant)) &&
                    scaled.allocate((size_t)nw * nh * 4)) {
                    if (SUCCEEDED(scaler->CopyPixels(nullptr, nw * 4, (UINT)scaled.size(), scaled.data()))) {
                        data = scaled.data();
                        w = nw;
                        h = nh;
                    }
                }
            }
            ComPtr<ID2D1Bitmap> bmp;
            if (SUCCEEDED(rt_->CreateBitmap(D2D1::SizeU(w, h), data, w * 4, bp, &bmp))) {
                frameBitmaps_.push_back(bmp);
            }
            // Free CPU pixels right after GPU upload (also for GIF frames) -> RAM stays minimal.
            // Save / crop / copy re-decode from disk on demand.
            f.pixels.clear();
        }
    }

    void StopFrameClock() {
        if (frameClock_) CloseHandle(frameClock_);
        frameClock_=nullptr;
    }

    void ScheduleFrame(const ViewerBar::Motion& motion) {
        if (!motion.Moving() || minimized_) { StopFrameClock(); return; }
        // A one-shot timer for this 180 ms transition only. Schedule against
        // the start time, so drawing a slow frame never adds delay to the rest.
        if (!frameClock_) {
            constexpr DWORD highResolution=0x2; // CREATE_WAITABLE_TIMER_HIGH_RESOLUTION
            frameClock_=CreateWaitableTimerExW(nullptr,nullptr,highResolution,TIMER_MODIFY_STATE|SYNCHRONIZE);
            if (!frameClock_) return; // older Windows: use the existing HUD timer
        }
        const auto elapsed=ViewerBar::Milliseconds()-motion.start;
        const auto frame=elapsed*60/1000+1;
        const auto next=(std::min)(motion.duration,(frame*1000+59)/60);
        LARGE_INTEGER due{};
        due.QuadPart=-10000LL*(LONGLONG)(next>elapsed ? next-elapsed : 1);
        if (!SetWaitableTimer(frameClock_,&due,0,nullptr,nullptr,FALSE)) StopFrameClock();
    }

    const ViewerBar::Motion& PhotoClock() const {
        // Advance both transitions on a single frame, finishing the earliest first.
        if (percentZoom_.Moving() && (!photoStrip_.Moving() || percentZoom_.start<photoStrip_.start))
            return percentZoom_;
        return photoStrip_;
    }

    void AnimateStrip(bool show) {
        photoStrip_.Aim(show ? 1.f : 0.f,ViewerBar::Milliseconds());
        ScheduleFrame(PhotoClock());
        KickAnim();
    }

    bool AdvancePhotoFrame(ULONGLONG now) {
        const bool stripChanged=photoStrip_.Tick(now);
        if (percentZoom_.Tick(now)) {
            // Sample the available space *after* moving the thumbnails. Zoom
            // and pan ease together so an off-centre view never snaps home.
            const float target=zoomToFit_ ? ComputeFitZoom() : OneToOneZoom();
            const float remaining=1.f-percentZoom_.value;
            zoom_=target+(zoomFrom_-target)*remaining;
            panX_=panFromX_*remaining;
            panY_=panFromY_*remaining;
            if (!percentZoom_.Moving()) fitMode_=zoomToFit_;
            return true;
        }
        if (stripChanged && fitMode_) ResetViewFit();
        return stripChanged;
    }

    bool PumpAnimationFrame() {
        if (!frameClock_) return false;
        const auto result=MsgWaitForMultipleObjectsEx(1,&frameClock_,50,QS_ALLINPUT,MWMO_INPUTAVAILABLE);
        if (result==WAIT_OBJECT_0+1) {
            MSG pending{};
            // Handle sent messages too, without blocking on GetMessage if
            // the queue contains no posted input after the callback returns.
            return !PeekMessageW(&pending,nullptr,0,0,PM_NOREMOVE);
        }
        if (result!=WAIT_OBJECT_0) { StopFrameClock(); return false; }
        if (VideoActive()) {
            video_->AdvanceStripFrame();
            return true;
        }
        const bool changed=AdvancePhotoFrame(ViewerBar::Milliseconds());
        ScheduleFrame(PhotoClock());
        if (changed) {
            InvalidateRect(hwnd_,nullptr,FALSE);
            UpdateWindow(hwnd_);
        }
        return true;
    }

    float GetViewportBottomMargin() const {
        if (cropMode_ || folderFiles_.size() <= 1) return 0;
        if (photoStrip_.Moving()) return STRIP_HEIGHT * photoStrip_.value;
        return settings_.showThumbnails ? STRIP_HEIGHT : 0;
    }

    D2D1_SIZE_F GetClientDips() const {
        if (rt_) return rt_->GetSize();
        RECT rc{};
        GetClientRect(hwnd_, &rc);
        return D2D1::SizeF((rc.right - rc.left) * 96.0f / dpi_, (rc.bottom - rc.top) * 96.0f / dpi_);
    }

    void GetDisplayedImageSize(float& w, float& h) const {
        if (image_.width == 0 || image_.height == 0) { w = h = 0; return; }
        int rot = ((rotationSteps_ % 4) + 4) % 4;
        if (rot % 2 == 1) {
            w = (float)image_.height;
            h = (float)image_.width;
        } else {
            w = (float)image_.width;
            h = (float)image_.height;
        }
    }

    D2D1_RECT_F GetViewportRect() const {
        D2D1_SIZE_F sz = GetClientDips();
        float top = cropMode_ ? 40.0f : 0.0f; // Full edge-to-edge height from y=0 in normal view!
        float bottom = sz.height - GetViewportBottomMargin();
        if (cropMode_) bottom -= 74.0f;
        return D2D1::RectF(0.0f, top, sz.width, (std::max)(top + 100.0f, bottom));
    }

    float ComputeFitZoom() const {
        float iw = 0, ih = 0;
        GetDisplayedImageSize(iw, ih);
        if (iw <= 0 || ih <= 0) return 1.0f;
        D2D1_RECT_F vp = GetViewportRect();
        float pad = cropMode_ ? 34.0f : 0.0f;
        float availW = (std::max)(64.0f, (vp.right - vp.left) - pad * 2.0f);
        float availH = (std::max)(64.0f, (vp.bottom - vp.top) - pad * 2.0f);
        float z = (std::min)(availW / iw, availH / ih);
        if (!cropMode_ && z > OneToOneZoom()) z = OneToOneZoom(); // never upscale small images beyond real 1:1 pixels
        return std::clamp(z, 0.02f, 32.0f);
    }

    void ResetViewFit() {
        CancelPercentZoom();
        zoomAnimActive_ = false;
        fitMode_ = true;
        zoom_ = ComputeFitZoom();
        panX_ = 0.0f;
        panY_ = 0.0f;
    }

    void GetImageScreenRect(D2D1_RECT_F& outRect) const {
        float iw = 0, ih = 0;
        GetDisplayedImageSize(iw, ih);
        D2D1_RECT_F vp = GetViewportRect();
        float cx = (vp.left + vp.right) * 0.5f + panX_;
        float cy = (vp.top + vp.bottom) * 0.5f + panY_;
        float sw = iw * zoom_;
        float sh = ih * zoom_;
        outRect = D2D1::RectF(cx - sw * 0.5f, cy - sh * 0.5f, cx + sw * 0.5f, cy + sh * 0.5f);
    }

    void StopPhotoSearch() {
        advanceWhenReady_=false;
        if (!photoSearch_) return;
        KillTimer(hwnd_,TIMER_PHOTO_SEARCH);
        photoSearch_->Stop();
        photoSearch_.reset();
        pendingPhotoRoot_.clear();
    }

    void ClearPhotoFolders() {
        StopPhotoSearch();
        photoRoot_.clear();
        DevicePhotos::Clear();
    }

    void ExitPhotoFolders() {
        if (photoRoot_.empty()) return;
        const auto current=image_.path;
        ClearPhotoFolders();
        if (!current.empty() && !DevicePhotos::IsDevice(current)) {
            // Keep the photo, zoom and undo state. Only the list changes.
            folderFiles_={current};
            currentIndex_=0;
            SetupThumbnailsForFolder();
            StartAsyncFolderScan(current);
        } else {
            folderFiles_.clear();
            currentIndex_=0;
            SetupThumbnailsForFolder();
            LoadCurrentIndex();
        }
        InvalidateRect(hwnd_,nullptr,FALSE);
    }

    void StartPhotoSearch(PhotoFolders::Entry root) {
        StopPhotoSearch();
        pendingPhotoRoot_=root.name;
        photoSearch_=PhotoFolders::Search::Start(std::move(root));
        if (!photoSearch_ || !SetTimer(hwnd_,TIMER_PHOTO_SEARCH,75,nullptr)) {
            StopPhotoSearch();
            ShowToast(L"No se pudo iniciar la búsqueda de fotos");
            return;
        }
        ShowToast(L"Buscando fotos en subcarpetas…  ·  Esc para cancelar");
    }

    void FolderCommand(UINT id) {
        if (id==MediaMenu::StopSearch) {
            StopPhotoSearch();
            ShowToast(L"Búsqueda cancelada");
            return;
        }
        if (id==MediaMenu::ExitFolders) { ExitPhotoFolders(); return; }
        if (id!=MediaMenu::PhotoFolders || (VideoActive() && video_->IsAudio())) return;
        PhotoFolders::Entry root;
        const auto hr=PhotoFolders::Pick(hwnd_,VideoActive() ? video_->Path() : image_.path,root);
        if (hr==HRESULT_FROM_WIN32(ERROR_CANCELLED)) return;
        if (FAILED(hr)) { ShowToast(L"No se pudo abrir la carpeta seleccionada"); return; }
        StartPhotoSearch(std::move(root));
    }

    void PollPhotoSearch() {
        // A modal picker, context menu or drag may own the current selection.
        if (!photoSearch_ || !IsWindowEnabled(hwnd_) || GetCapture() || photoMenuOpen_ ||
            cropMode_ || updatePanel_.Active() || (VideoActive() && video_->MenuOpen())) return;
        auto batch=photoSearch_->Take();
        const bool first=!pendingPhotoRoot_.empty();
        if (!batch.photos.empty()) {
            if (first) {
                ++folderScanGen_;
                photoRoot_=std::exchange(pendingPhotoRoot_,{});
                prefetcher_.Clear();
                DevicePhotos::Clear();
                folderFiles_.clear();
                navDir_=0;
                currentIndex_=0;
            }
            const auto prior=folderFiles_.size();
            for (auto& photo:batch.photos) {
                if (photo.id) folderFiles_.push_back(DevicePhotos::Register(std::move(photo.name),std::move(photo.id)));
                else folderFiles_.push_back(std::move(photo.name));
            }
            if (first || !prior) {
                SetupThumbnailsForFolder();
                if (!VideoActive()) AnimateStrip(settings_.showThumbnails && folderFiles_.size()>1);
                LoadCurrentIndex();
            } else {
                thumbWorker_.AppendPhotos(folderFiles_,prior);
                if (prior==1 && settings_.showThumbnails) AnimateStrip(true);
                if (advanceWhenReady_ && currentIndex_+1==prior) Navigate(1);
                else if (prior<=(size_t)(GetClientDips().width/THUMB_STEP)+12 || currentIndex_+12>=prior) {
                    CenterThumbStripOnCurrent();
                    RequestVisibleThumbnails();
                }
            }
            InvalidateRect(hwnd_,nullptr,FALSE);
        }
        if (!batch.done) return;
        const bool empty=!pendingPhotoRoot_.empty() || folderFiles_.empty();
        StopPhotoSearch();
        if (folderFiles_.empty()) photoRoot_.clear();
        if (empty) {
            ShowToast(batch.skipped ? L"No se pudo acceder a las fotos de esta ubicación"
                                    : L"No se encontraron fotos en la carpeta ni en sus subcarpetas");
        } else {
            std::wstring count=std::to_wstring(folderFiles_.size())+(folderFiles_.size()==1 ? L" foto" : L" fotos");
            if (batch.skipped) count+=L"  ·  Algunas ubicaciones no se pudieron leer";
            ShowToast(count);
        }
    }

    void OpenFromUser(const std::wstring& path) {
        MediaOpen::Launch launch;
        if (!launch.Forward(path, hwnd_)) OpenSelection(path);
    }

    MediaOpen::Kind PlayerKind() const {
        if (!VideoActive()) return MediaOpen::Kind::None;
        return video_->IsAudio() ? MediaOpen::Kind::Audio : MediaOpen::Kind::Video;
    }

    void OpenSelection(const std::wstring& path) {
        // Keep the gallery (or the reordered playlist) when it already
        // contains the selection. A different folder needs its own scan.
        if (VideoActive() && PlayerKind()==MediaOpen::FileKind(path)) {
            for (size_t i=0; i<folderFiles_.size(); ++i) {
                if (!SamePathI(folderFiles_[i], path)) continue;
                currentIndex_=i;
                LoadCurrentIndex();
                return;
            }
        }
        OpenPathFast(path);
    }

    void PlayIncomingMedia() {
        if (incomingMedia_.empty()) return;
        auto path=std::exchange(incomingMedia_, {});
        const auto kind=PlayerKind();
        if (kind==MediaOpen::Kind::None || kind!=MediaOpen::FileKind(path)) return;
        if (!zenith_setup::FileExists(path)) {
            ShowToast(kind==MediaOpen::Kind::Video ? L"No se encontró el vídeo" : L"No se encontró la canción");
            return;
        }
        OpenSelection(path);
        if (IsIconic(hwnd_)) ShowWindow(hwnd_,SW_RESTORE);
        if (IsWindowVisible(hwnd_)) SetForegroundWindow(hwnd_);
    }

    // Fast non-blocking open: loads target image immediately, scans sibling folder files asynchronously!
    void OpenPathFast(const std::wstring& path, bool deferGpuUpload = false, double startAt=0.0, bool paused=false) {
        navDir_ = 0; // no prefetching until the user actually browses
        std::error_code ec;
        std::wstring cleanPath = path;
        if (cleanPath.size() >= 2 && cleanPath.front() == L'"' && cleanPath.back() == L'"') {
            cleanPath = cleanPath.substr(1, cleanPath.size() - 2);
        }
        std::filesystem::path p(cleanPath);
        if (std::filesystem::is_directory(p, ec)) {
            ++folderScanGen_; // a scan still running for a previously opened file must not overwrite this folder
            auto files = ListImagesInDirectory(cleanPath);
            if (files.empty()) {
                ShowToast(L"No se encontraron imágenes en esta carpeta");
                return;
            }
            ClearPhotoFolders();
            folderFiles_ = std::move(files);
            currentIndex_ = 0;
            SetupThumbnailsForFolder();
            LoadCurrentIndex(deferGpuUpload);
            return;
        }

        // Put only this file first so decode + first render happens with ZERO folder scan latency!
        ClearPhotoFolders();
        folderFiles_.clear();
        folderFiles_.push_back(cleanPath);
        currentIndex_ = 0;
        ClearThumbCache();
        LoadCurrentIndex(deferGpuUpload,startAt,paused);

        StartAsyncFolderScan(cleanPath);
    }

    void StartAsyncFolderScan(const std::wstring& cleanPath) {
        uint64_t scanGen = ++folderScanGen_;
        HWND targetHwnd = hwnd_;
        if (folderScanThread_.joinable()) folderScanThread_.join();
        folderScanThread_ = std::thread([this, cleanPath, scanGen, targetHwnd]() {
            auto files = ListImagesInDirectory(cleanPath);
            {
                std::lock_guard<std::mutex> lk(folderScanMtx_);
                if (scanGen != folderScanGen_) return;
                pendingFolderFiles_ = std::move(files);
                pendingFolderTarget_ = cleanPath;
                pendingFolderGen_ = scanGen;
            }
            if (targetHwnd) PostMessageW(targetHwnd, WM_APP_FOLDER_READY, 0, 0);
        });
    }

    void OnFolderScanReady() {
        std::vector<std::wstring> files;
        std::wstring target;
        {
            std::lock_guard<std::mutex> lk(folderScanMtx_);
            if (pendingFolderGen_ != folderScanGen_) return;
            files = std::move(pendingFolderFiles_);
            target = pendingFolderTarget_;
        }
        if (files.empty()) return;

        bool found = false;
        size_t foundIdx = FindPathIndex(files, target, found);
        if (!found) {
            // Opened file not in listing: keep it, in natural order
            auto it = std::lower_bound(files.begin(), files.end(), target, [](const std::wstring& a, const std::wstring& b) {
                return StrCmpLogicalW(a.c_str(), b.c_str()) < 0;
            });
            foundIdx = (size_t)(it - files.begin());
            files.insert(it, target);
        }

        if (!VideoActive() && folderFiles_.size() <= 1 && files.size() > 1 && settings_.showThumbnails) {
            photoStrip_.Reset(0);
            AnimateStrip(true);
        }
        folderFiles_ = std::move(files);
        currentIndex_ = foundIdx;
        if (fitMode_) ResetViewFit();
        UpdateWindowTitle();
        SetupThumbnailsForFolder();
        if (VideoActive()) video_->Layout(); // "3 / 12", prev/next buttons and the strip below the video
        InvalidateRect(hwnd_, nullptr, FALSE);
    }

    void SetupThumbnailsForFolder() {
        if(!folderFiles_.empty()&&IsAudioFile(folderFiles_.front())){
            audioQueue_.Reset(folderFiles_.size(),currentIndex_);
            if(VideoActive()&&video_->IsAudio())video_->RevealTrack();
        }
        ClearThumbCache();
        thumbScrollX_ = 0.0f;
        thumbWorker_.ResetFolder(folderFiles_);
        CenterThumbStripOnCurrent();
        RequestVisibleThumbnails();
    }

    void LoadCurrentIndex(bool deferGpuUpload = false,double startAt=0.0,bool paused=false) {
        if (mini_.active && (currentIndex_>=folderFiles_.size() || !IsAudioFile(folderFiles_[currentIndex_])))
            ToggleCompact();
        advanceWhenReady_=false;
        CancelPercentZoom();
        zoomAnimActive_=false;
        photoUndo_.Clear();
        CancelButtonPress();
        KillTimer(hwnd_, TIMER_ANIM_GIF);
        cropMode_ = false;
        rotationSteps_ = 0;
        flipH_ = false;
        currentFrame_ = 0;
        fullResRequested_ = false;
        devicePending_=false;
        fullRes_.Cancel();
        loadFailed_ = false;
        loadErrorText_.clear();

        if (folderFiles_.empty() || currentIndex_ >= folderFiles_.size()) {
            image_ = LoadedImage{};
            frameBitmaps_.clear();
            infoSections_.clear();
            SetWindowTextW(hwnd_, ZENITH_TITLE);
            InvalidateRect(hwnd_, nullptr, FALSE);
            return;
        }

        const std::wstring filePath = folderFiles_[currentIndex_];
        if (UsesPlayer(filePath)) {
            if(IsAudioFile(filePath)){
                if(audioQueue_.count!=folderFiles_.size()||!VideoActive()||!video_->IsAudio())
                    audioQueue_.Reset(folderFiles_.size(),currentIndex_);
                else audioQueue_.Pick(currentIndex_);
            }
            LoadVideoCurrent(filePath,startAt,paused);
            return;
        }
        const bool fromVideo=VideoActive();
        if (DevicePhotos::IsDevice(filePath)) {
            // The phone may be locked or slow. Reuse the background decoder,
            // which keeps only the latest request and drops obsolete results.
            if (fromVideo) LeaveVideoForPhoto();
            image_=LoadedImage{};
            image_.path=filePath;
            frameBitmaps_.clear();
            infoSections_.clear();
            devicePending_=true;
            fullRes_.Request(filePath);
            SyncThumbWorker();
            CenterThumbStripOnCurrent();
            RequestVisibleThumbnails();
            UpdateWindowTitle();
            InvalidateRect(hwnd_,nullptr,FALSE);
            return;
        }
        const LoadOptions opts = DisplayLoadOptions();
        LoadedImage loaded;
        // Use the background-prefetched decode if available (instant navigation)
        bool ok = prefetcher_.TryTake(filePath, opts, loaded);
        if (!ok) {
            EnsureWicFactory();
            ok = wicFactory_ && LoadImageFile(wicFactory_.Get(), filePath, loaded, opts);
        }

        PresentPhoto(filePath,std::move(loaded),ok,fromVideo,deferGpuUpload);
    }

    void LeaveVideoForPhoto() {
        const float shown=video_->StripPixels()*96.f/dpi_/STRIP_HEIGHT;
        CloseVideo();
        photoStrip_.Reset(std::clamp(shown,0.f,1.f));
        AnimateStrip(settings_.showThumbnails && folderFiles_.size()>1);
        if (settings_.showHud) hudAlpha_=winBtnsAlpha_=1.f;
    }

    void PresentPhoto(const std::wstring& filePath,LoadedImage&& loaded,bool ok,bool fromVideo,bool deferGpuUpload) {
        // Keep the previous controls on screen through the photo decode.
        if (fromVideo) LeaveVideoForPhoto();
        SyncThumbWorker();

        if (ok) {
            image_ = std::move(loaded);
            if (!deferGpuUpload) {
                // (Bug fix) previously uploaded twice + re-decoded from disk when the render target was new
                if (rt_) UploadCurrentImageBitmaps();
                else EnsureDeviceResources();
            }
        } else {
            // Never keep showing the PREVIOUS photo: the index already points to this file, so
            // Supr / Ctrl+S would act on a file you are not seeing. Show an explicit error instead.
            loadFailed_ = true;
            loadErrorText_ = loaded.error.empty() ? L"No se pudo abrir la imagen" : loaded.error;
            image_ = LoadedImage{};
            image_.path = filePath;
            frameBitmaps_.clear();
            infoSections_.clear();
        }

        if (!DevicePhotos::IsDevice(filePath)) PrefetchNextPhoto(DisplayLoadOptions());
        ResetViewFit();
        UpdateWindowTitle();

        if (image_.isAnimated && !image_.frames.empty() && !minimized_) {
            SetTimer(hwnd_, TIMER_ANIM_GIF, image_.frames[0].delayMs, nullptr);
        }

        CenterThumbStripOnCurrent();
        RequestVisibleThumbnails();
        RefreshDetailsIfVisible();
        KickAnim();
        if (!deferGpuUpload) {
            InvalidateRect(hwnd_, nullptr, FALSE);
            if (fromVideo) UpdateWindow(hwnd_);
        }
    }

    // Prefetch the next image in the direction the user is browsing (videos are never decoded ahead)
    void PrefetchNextPhoto(const LoadOptions& opts) {
        if (navDir_ == 0 || folderFiles_.size() <= 1) return;
        size_t n = folderFiles_.size();
        size_t nextIdx = (currentIndex_ + n + (size_t)(navDir_ > 0 ? 1 : n - 1)) % n;
        if (!UsesPlayer(folderFiles_[nextIdx])) prefetcher_.Request(folderFiles_[nextIdx], opts);
    }

    bool VideoActive() const { return video_ && video_->IsActive(); }

    // Hide the intermediate restore/resize geometry, including the normal
    // window Windows creates temporarily when leaving maximized mode.
    void FinishPlayerFade() {
        KillTimer(hwnd_,TIMER_AUDIO_FADE);
        if(!playerFade_)return;
        playerFade_=false;
        SetLayeredWindowAttributes(hwnd_,0,255,LWA_ALPHA);
        SetWindowLongPtrW(hwnd_,GWL_EXSTYLE,GetWindowLongPtrW(hwnd_,GWL_EXSTYLE)&~WS_EX_LAYERED);
        if(mini_.active)AudioMini::Window::Frame(hwnd_,true);
        BOOL disabled=FALSE;
        DwmSetWindowAttribute(hwnd_,DWMWA_TRANSITIONS_FORCEDISABLED,&disabled,sizeof(disabled));
        RedrawWindow(hwnd_,nullptr,nullptr,RDW_INVALIDATE|RDW_ALLCHILDREN);
    }

    void ToggleCompact() {
        if (!mini_.active && (!VideoActive() || !video_->IsAudio())) return;
        if (video_) video_->CancelButtonPress();
        const auto ex=GetWindowLongPtrW(hwnd_,GWL_EXSTYLE);
        if(IsWindowVisible(hwnd_)&&(playerFade_||!(ex&WS_EX_LAYERED))){
            if(!playerFade_)SetWindowLongPtrW(hwnd_,GWL_EXSTYLE,ex|WS_EX_LAYERED);
            playerFade_=true;
            BOOL disabled=TRUE;
            DwmSetWindowAttribute(hwnd_,DWMWA_TRANSITIONS_FORCEDISABLED,&disabled,sizeof(disabled));
            if(!SetLayeredWindowAttributes(hwnd_,0,0,LWA_ALPHA))FinishPlayerFade();
        }
        if (mini_.active) {
            mini_.Leave(hwnd_);
        } else {
            if (fullscreen_) ToggleFullscreen();
            RememberWindow();
            AppSettings latest;
            latest.Load();
            if (!mini_.Enter(hwnd_,(UINT)dpi_,latest.miniPosition)) {
                FinishPlayerFade();
                ShowToast(L"No se pudo compactar la ventana");
                return;
            }
        }
        if (VideoActive()) video_->Layout();
        InvalidateRect(hwnd_,nullptr,FALSE);
        if(playerFade_){
            RedrawWindow(hwnd_,nullptr,nullptr,RDW_INVALIDATE|RDW_ALLCHILDREN|RDW_UPDATENOW);
            fadeStart_=ViewerBar::Milliseconds();
            if(!SetTimer(hwnd_,TIMER_AUDIO_FADE,10,nullptr))FinishPlayerFade();
        }
    }

    void CloseVideo() {
        MediaOpen::Advertise(hwnd_,MediaOpen::Kind::None);
        incomingMedia_.clear();
        if (video_ && video_->IsActive()) {
            StopFrameClock();
            thumbBitmaps_.clear();
            thumbCanvas_=nullptr;
            video_->Close();
            InvalidateRect(hwnd_, nullptr, FALSE);
        }
    }

    zenith_video::VideoMode::Host MakeVideoHost() {
        zenith_video::VideoMode::Host h;
        h.accent=&accent_;
        h.chooseAccent=[this](UINT cmd) { ChangeAccent(cmd); };
        h.findingPhotos=[this] { return !!photoSearch_; };
        h.photoFolders=[this](UINT cmd) { FolderCommand(cmd); };
        if (welcomeBackup_) h.openIPhone=[this] { ExecuteAction(ToolAction::IPhoneBackup); };
        // Navigation and closing are posted: they may destroy the very control that was clicked
        h.navigate = [this](int d) { PostMessageW(hwnd_, WM_APP_VIDEO_NAV, (WPARAM)(d > 0 ? 1 : 0), 0); };
        h.audioFiles=&folderFiles_;
        h.audioQueue=&audioQueue_;
        h.audioEvent=[this](WPARAM action,LPARAM value){PostMessageW(hwnd_,WM_APP_VIDEO_NAV,action,value);};
        h.reorder=[this](size_t from,size_t to){
            if(from>=folderFiles_.size()||to>=folderFiles_.size()||from==to)return;
            auto path=std::move(folderFiles_[from]);folderFiles_.erase(folderFiles_.begin()+from);
            folderFiles_.insert(folderFiles_.begin()+to,std::move(path));
            audioQueue_.Reorder(from,to);currentIndex_=audioQueue_.current;
            UpdateWindowTitle();video_->RefreshHeader();
        };
        h.fileCount = [this]() { return (int)folderFiles_.size(); };
        h.indexText = [this]() {
            return folderFiles_.size() > 1
                ? std::to_wstring(currentIndex_ + 1) + L" / " + std::to_wstring(folderFiles_.size())
                : std::wstring();
        };
        h.toggleFullscreen = [this]() { ToggleFullscreen(); };
        h.isFullscreen = [this]() { return fullscreen_; };
        h.minimize = [this]() { ShowWindow(hwnd_, SW_MINIMIZE); };
        h.toggleMaximize = [this]() { ExecuteAction(ToolAction::WinMaximize); };
        h.isMaximized = [this]() { return IsZoomed(hwnd_) != FALSE; };
        h.close = [this]() { PostMessageW(hwnd_, WM_CLOSE, 0, 0); };
        h.frameHitTest = [this](POINT pc) { return FrameHitTest(pc, true); };
        h.volumeChanged = [this](double v, bool muted) {
            settings_.videoVolume = (int)std::lround(std::clamp(v, 0.0, 100.0));
            settings_.videoMuted = muted;
        };
        h.revealInExplorer = [this]() { RevealInExplorer(); };
        h.bottomInset = [this]() { return VideoStripVisible() ? (int)std::lround(STRIP_HEIGHT * dpi_ / 96.0f) : 0; };
        h.scheduleStrip = [this](const ViewerBar::Motion& motion) {
            if (VideoActive()) ScheduleFrame(motion);
        };
        h.stripScheduled = [this]() { return frameClock_!=nullptr; };
        h.paintStrip = [this](ID2D1RenderTarget* canvas, ID2D1SolidColorBrush* ink, float parentY) {
            if (thumbsPending_) DrainReadyThumbnails();
            const auto size=canvas->GetSize();
            PaintThumbnails(canvas,ink,size,size.height,parentY);
            hoverKey_=ComputeHoverKey();
        };
        h.thumbnailsOn = [this]() { return VideoActive() && video_->IsAudio()? video_->ListVisible():StripOn(); };
        h.toggleThumbnails = [this]() { ToggleThumbnails(); };
        h.mini = &mini_;
        h.toggleCompact = [this]() { ToggleCompact(); };
        h.rememberMini = [this]() {
            settings_.miniPosition=mini_.position;
            if (!settings_.Save(false,true)) ShowToast(L"No se pudo guardar la posición");
        };
        h.thumbnailPressed = [this]() { return buttonPress_.Active(); };
        h.copyVideo = [this]() { CopyVideoToClipboard(); };
        h.copySaved = [this](const std::wstring& destination) {
            if (!VideoActive() || _wcsicmp(std::filesystem::path(destination).parent_path().c_str(),
                                           std::filesystem::path(video_->Path()).parent_path().c_str())) return;
            RefreshFolderKeepingCurrent(destination,false);
            UpdateWindowTitle();
            video_->Layout();
        };
        h.orientationSaved = [this]() {
            InvalidateThumbnailAt(currentIndex_);
            RequestVisibleThumbnails();
        };
        h.toggleInfo = [this]() { ToggleInfo(); };
        h.showInfo = [this]() { return settings_.showInfo; };
        h.paintInfo = [this](ID2D1RenderTarget* canvas, ID2D1SolidColorBrush* ink, bool refresh) {
            if (refresh) {
                const float scroll=infoScrollY_;
                RefreshDetailsIfVisible();
                infoScrollY_=scroll;
            }
            DrawInfoOverlay(canvas,ink);
        };
        h.hoverInfo = [this](POINT pt) {
            const int old=ComputeHoverKey();
            mouseX_=pt.x*96.f/dpi_;
            mouseY_=pt.y*96.f/dpi_;
            return old!=ComputeHoverKey();
        };
        return h;
    }

    // The video overlay handles its own buttons, but shares the main window's resize borders.
    int FrameHitTest(POINT pt, bool videoOverlay = false) const {
        if (mini_.active) return HTCLIENT;
        RECT rc{};
        GetClientRect(hwnd_, &rc);
        int w = rc.right - rc.left;
        int h = rc.bottom - rc.top;
        if (fullscreen_ && videoOverlay) return HTCLIENT;
        if (!fullscreen_ && !IsZoomed(hwnd_)) {
            const int border=MulDiv(6,(int)dpi_,96);
            const int corner=MulDiv(12,(int)dpi_,96);
            bool left = pt.x < border, right = pt.x >= w - border;
            bool top = pt.y < border, bottom = pt.y >= h - border;
            if (pt.y<corner && pt.x<corner)      return HTTOPLEFT;
            if (pt.y<corner && pt.x>=w-corner)   return HTTOPRIGHT;
            if (pt.y>=h-corner && pt.x<corner)   return HTBOTTOMLEFT;
            if (pt.y>=h-corner && pt.x>=w-corner) return HTBOTTOMRIGHT;
            if (left)            return HTLEFT;
            if (right)           return HTRIGHT;
            if (top)             return HTTOP;
            if (bottom)          return HTBOTTOM;
        }
        float dx = pt.x * 96.0f / dpi_;
        float dy = pt.y * 96.0f / dpi_;
        float clientW = w * 96.0f / dpi_;
        if (dy < TOPBAR_HEIGHT && dx < clientW - WINBTN_W * (videoOverlay || VideoActive() || HasPhotoMenu() ? 4.f : 3.f))
            return HTCAPTION;
        // Keep native Windows 11 Snap Layouts on hover.
        if (!videoOverlay && !fullscreen_ && dy >= 0 && dy < WINBTN_H &&
            dx >= clientW - WINBTN_W * 2.0f && dx < clientW - WINBTN_W) return HTMAXBUTTON;
        return HTCLIENT;
    }

    void LoadVideoCurrent(const std::wstring& filePath, double startAt = 0.0, bool paused = false) {
        if (mini_.active && !IsAudioFile(filePath)) ToggleCompact();
        const bool fromPhoto = !VideoActive() && !image_.frames.empty();
        StopFrameClock();
        image_ = LoadedImage{};
        image_.path = filePath;
        frameBitmaps_.clear();
        infoSections_.clear();
        infoPanelRect_ = {};
        infoScrollY_ = 0;
        if (!video_) video_ = std::make_unique<zenith_video::VideoMode>(MakeVideoHost());
        // Carry over only the animation position. Both renderers read the same preference.
        if (fromPhoto) video_->ContinueStrip(GetViewportBottomMargin() / STRIP_HEIGHT);
        std::wstring err;
        if (!video_->Open(hwnd_, filePath, dpi_, settings_.videoVolume, settings_.videoMuted, err, startAt, paused)) {
            if (mini_.active) ToggleCompact();
            video_->Close();
            loadFailed_ = true;
            loadErrorText_ = err.empty() ? L"No se pudo abrir el archivo" : err;
        }
        MediaOpen::Advertise(hwnd_,PlayerKind());
        SyncThumbWorker();
        PrefetchNextPhoto(DisplayLoadOptions());
        UpdateWindowTitle();
        CenterThumbStripOnCurrent();
        RequestVisibleThumbnails();
        KickAnim();
        InvalidateRect(hwnd_, nullptr, FALSE);
    }

    float InfoPanelWidth() const {
        return std::clamp(GetClientDips().width-32.f,224.f,368.f);
    }

    void BuildInfoLayouts() {
        infoLayouts_.clear();
        if (!EnsureTextFormats()) return;
        infoLayoutWidth_=InfoPanelWidth();
        const float valueWidth=infoLayoutWidth_-14.f*2-132.f-14.f;
        float contentH = 8.0f;
        for (size_t s = 0; s < infoSections_.size(); ++s) {
            InfoSecLayout ms;
            ms.title = infoSections_[s].title;
            if (s > 0) contentH += 10.0f;
            contentH += 22.0f;
            for (const auto& r : infoSections_[s].rows) {
                InfoRowLayout mr;
                mr.label = r.label;
                if (SUCCEEDED(dwriteFactory_->CreateTextLayout(
                    r.value.c_str(), (UINT32)r.value.size(), tfSmallLeft_.Get(), valueWidth, 200.0f, &mr.valLayout))) {
                    DWRITE_TEXT_METRICS tm{};
                    mr.valLayout->GetMetrics(&tm);
                    mr.height = (std::max)(18.0f, std::ceil(tm.height) + 4.0f);
                }
                contentH += mr.height + 2.0f;
                ms.rows.push_back(std::move(mr));
            }
            infoLayouts_.push_back(std::move(ms));
        }
        infoContentH_ = contentH + 10.0f;
    }

    void RefreshDetailsIfVisible() {
        infoScrollY_ = 0.0f;
        if (!settings_.showInfo || image_.path.empty() || (!VideoActive() && image_.frames.empty())) {
            infoSections_.clear();
            infoLayouts_.clear();
            infoPanelRect_={};
            return;
        }
        if (VideoActive()) {
            infoSections_=video_->Details();
            BuildInfoLayouts();
            return;
        }
        float iw = 0, ih = 0;
        GetDisplayedImageSize(iw, ih);
        infoSections_ = LoadImageDetails(
            image_.path, (UINT)iw, (UINT)ih, image_.fileSize, image_.isAnimated, image_.frames.size());
        BuildInfoLayouts();
    }

#ifdef ZENITH_SMOKE_TESTS
    // Inspect the exact payloads in the test process without touching Windows' clipboard.
    std::function<bool(UINT,HGLOBAL)> testClipboard_;
#endif
    // Each movable block is either transferred to Windows or freed here.
    bool PublishClipboard(std::initializer_list<std::pair<UINT,HGLOBAL>> formats) {
        bool copied=false;
#ifdef ZENITH_SMOKE_TESTS
        if (testClipboard_) {
            for (auto [format,block] : formats) if (block) {
                if (format && testClipboard_(format,block)) copied=true;
                GlobalFree(block);
            }
            return copied;
        }
#endif
        const bool open=OpenClipboard(hwnd_)!=FALSE;
        bool ready=open && EmptyClipboard();
        for (auto [format,block] : formats) if (block) {
            if (ready && format && SetClipboardData(format,block)) copied=true;
            else {
                if (format==CF_HDROP) ready=false; // Never publish the drop effect alone.
                GlobalFree(block);
            }
        }
        if (open) CloseClipboard();
        if (!copied) ShowToast(L"No se pudo copiar al portapapeles. Inténtalo de nuevo");
        return copied;
    }

    void CopyDetailsToClipboard() {
        if (infoSections_.empty()) return;
        std::wstring text = SerializeDetailsToText(infoSections_);
        size_t bytes = (text.size() + 1) * sizeof(wchar_t);
        HGLOBAL hMem = GlobalAlloc(GMEM_MOVEABLE, bytes);
        void* ptr = hMem ? GlobalLock(hMem) : nullptr;
        if (!ptr) {
            if (hMem) GlobalFree(hMem);
            ShowToast(L"No se pudo copiar la información");
            return;
        }
        memcpy(ptr, text.c_str(), bytes);
        GlobalUnlock(hMem);
        if (PublishClipboard({{CF_UNICODETEXT,hMem}})) ShowToast(L"Información copiada al portapapeles");
    }

    void CopyVideoToClipboard() {
        if (!VideoActive() || video_->Path().empty()) return;
        std::error_code error;
        const auto path=std::filesystem::absolute(video_->Path(),error);
        if (error || !std::filesystem::is_regular_file(path,error)) {
            ShowToast(L"El archivo no está disponible");
            return;
        }
        // Explorer's file list contains one absolute UTF-16 path and two NULs.
        // A copy references the source file, regardless of its size or playback transforms.
        const size_t bytes=(path.native().size()+1)*sizeof(wchar_t);
        HGLOBAL data=GlobalAlloc(GHND,sizeof(DROPFILES)+bytes+sizeof(wchar_t));
        auto* drop=data ? static_cast<DROPFILES*>(GlobalLock(data)) : nullptr;
        if (!drop) {
            if (data) GlobalFree(data);
            ShowToast(L"No se pudo copiar el archivo");
            return;
        }
        drop->pFiles=sizeof(DROPFILES);
        drop->fWide=TRUE;
        memcpy(drop+1,path.c_str(),bytes);
        GlobalUnlock(data);
        HGLOBAL effect=GlobalAlloc(GHND,sizeof(DWORD));
        if (effect) {
            if (auto* value=static_cast<DWORD*>(GlobalLock(effect))) {
                *value=DROPEFFECT_COPY;
                GlobalUnlock(effect);
            } else { GlobalFree(effect); effect=nullptr; }
        }
        if (PublishClipboard({{CF_HDROP,data},{RegisterClipboardFormatW(CFSTR_PREFERREDDROPEFFECT),effect}}))
            ShowToast(video_->IsAudio() ? L"Archivo de audio copiado al portapapeles" : L"Archivo de vídeo copiado al portapapeles");
    }

    std::wstring BuildTopHeaderText() const {
        if (image_.path.empty()) return ZENITH_TITLE;
        std::filesystem::path p(image_.path);
        auto label=p.filename().wstring();
        if (!photoRoot_.empty()) {
            const auto folder=p.parent_path().filename().wstring();
            if (!folder.empty()) label=folder+L"  ›  "+label;
        }
        if (photoSearch_) label=L"Buscando…   ·   "+label;
        if (image_.frames.empty()) {
            std::wstring t = label;
            if (folderFiles_.size() > 1) t += L"   ·   " + std::to_wstring(currentIndex_ + 1) + L" / " + std::to_wstring(folderFiles_.size());
            return t;
        }
        float iw = 0, ih = 0;
        GetDisplayedImageSize(iw, ih);
        std::wstringstream ss;
        ss << label
           << L"   ·   " << (int)iw << L" × " << (int)ih
           << L"   ·   " << (int)std::lround(PhysZoom() * 100.0f) << L"%";
        if (folderFiles_.size() > 1) {
            ss << L"   ·   " << (currentIndex_ + 1) << L" / " << folderFiles_.size();
        }
        if (rotationSteps_ != 0 || flipH_) {
            ss << L"   *";
        }
        return ss.str();
    }

    void UpdateWindowTitle() {
        if (image_.path.empty()) {
            SetWindowTextW(hwnd_, ZENITH_TITLE);
            return;
        }
        std::filesystem::path p(image_.path);
        SetWindowTextW(hwnd_, (p.filename().wstring() + L" — " ZENITH_TITLE).c_str());
    }

    void Navigate(int delta,bool automatic=false) {
        if(VideoActive() && video_->IsAudio() && currentIndex_<folderFiles_.size() &&
           IsAudioFile(folderFiles_[currentIndex_])){
            if(audioQueue_.count!=folderFiles_.size()||audioQueue_.current!=currentIndex_)
                audioQueue_.Reset(folderFiles_.size(),currentIndex_);
            if(!audioQueue_.Advance(delta,automatic))return;
            if(audioQueue_.current==currentIndex_){video_->RestartAudio(automatic);return;}
            currentIndex_=audioQueue_.current;
            LoadCurrentIndex();
            return;
        }
        // The last file discovered so far is not necessarily the last file
        // in the tree. Honour one pending Next instead of wrapping to photo 1.
        advanceWhenReady_=false;
        if (delta>0 && photoSearch_ && pendingPhotoRoot_.empty() && currentIndex_+1==folderFiles_.size()) {
            advanceWhenReady_=true;
            ShowToast(L"Buscando más fotos…");
            return;
        }
        if (folderFiles_.size() <= 1) return;
        navDir_ = (delta > 0) ? 1 : -1;
        int n = (int)folderFiles_.size();
        int next = ((int)currentIndex_ + delta) % n;
        if (next < 0) next += n;
        currentIndex_ = (size_t)next;
        LoadCurrentIndex();
    }

    void ApplyZoomAt(float newZoom, float anchorX, float anchorY) {
        D2D1_RECT_F vp = GetViewportRect();
        float cx = (vp.left + vp.right) * 0.5f + panX_;
        float cy = (vp.top + vp.bottom) * 0.5f + panY_;
        float oldZoom = zoom_;
        if (oldZoom <= 0.0f || std::fabs(newZoom - oldZoom) < 1e-6f) return;
        float ratio = newZoom / oldZoom;
        panX_ = (anchorX - cx) * (1.0f - ratio) + panX_;
        panY_ = (anchorY - cy) * (1.0f - ratio) + panY_;
        zoom_ = newZoom;
        ClampPan();
    }

    // Smooth animated zoom (accumulates fast wheel notches; anchor point stays under the cursor)
    void ZoomBy(float factor, float anchorX, float anchorY) {
        if (image_.frames.empty()) return;
        CancelPercentZoom();
        float base = zoomAnimActive_ ? zoomTarget_ : zoom_;
        float target = std::clamp(base * factor, 0.03f, 32.0f);
        if (!zoomAnimActive_ && std::fabs(target - zoom_) < 1e-5f) return;
        zoomTarget_ = target;
        zoomAnchorX_ = anchorX;
        zoomAnchorY_ = anchorY;
        zoomAnimActive_ = true;
        fitMode_ = false;
        KickAnim();
    }

    bool PercentGoesToActual() const {
        const float fit=ComputeFitZoom();
        return fit!=OneToOneZoom() && !zoomAnimActive_ && !percentZoom_.Moving() &&
               std::fabs(zoom_-fit)<=fit*.0001f && std::fabs(panX_)<.01f && std::fabs(panY_)<.01f;
    }

    void CancelPercentZoom() {
        if (!percentZoom_.Moving()) return;
        percentZoom_.Reset(0.f);
        if (!photoStrip_.Moving()) StopFrameClock();
    }

    void TogglePercentZoom() {
        if (image_.frames.empty() || cropMode_) return;
        if (percentZoom_.Moving() && zoomToFit_) return;
        zoomToFit_=!PercentGoesToActual();
        zoomAnimActive_=false;
        const float target=zoomToFit_ ? ComputeFitZoom() : OneToOneZoom();
        if (target==zoom_ && panX_==0 && panY_==0) {
            CancelPercentZoom();
            fitMode_=zoomToFit_;
            InvalidateRect(hwnd_,nullptr,FALSE);
            return;
        }
        fitMode_=false;
        zoomFrom_=zoom_;
        panFromX_=panX_;
        panFromY_=panY_;
        percentZoom_.Reset(0.f);
        percentZoom_.Aim(1.f,ViewerBar::Milliseconds(),180);
        ScheduleFrame(PhotoClock());
        KickAnim();
    }

    void SetZoom100() {
        if (image_.frames.empty()) return;
        CancelPercentZoom();
        zoomAnimActive_ = false;
        if (std::fabs(zoom_ - OneToOneZoom()) < 0.01f * OneToOneZoom() && !fitMode_) {
            ResetViewFit();
        } else {
            fitMode_ = false;
            zoom_ = OneToOneZoom();
            panX_ = 0.0f;
            panY_ = 0.0f;
        }
        InvalidateRect(hwnd_, nullptr, FALSE);
    }

    void ClampPan() {
        if (image_.frames.empty()) return;
        float iw = 0, ih = 0;
        GetDisplayedImageSize(iw, ih);
        D2D1_RECT_F vp = GetViewportRect();
        float vpW = vp.right - vp.left;
        float vpH = vp.bottom - vp.top;
        float sw = iw * zoom_;
        float sh = ih * zoom_;
        float maxPanX = (std::max)(0.0f, (sw - vpW) * 0.5f + 40.0f);
        float maxPanY = (std::max)(0.0f, (sh - vpH) * 0.5f + 40.0f);
        // Half a pixel of margin: a fitted image can come out a hair bigger than the viewport, and it must not move
        if (sw <= vpW + 0.5f) panX_ = 0.0f; else panX_ = std::clamp(panX_, -maxPanX, maxPanX);
        if (sh <= vpH + 0.5f) panY_ = 0.0f; else panY_ = std::clamp(panY_, -maxPanY, maxPanY);
    }

    bool DeviceReadOnly() {
        if (!DevicePhotos::IsDevice(image_.path)) return false;
        ShowToast(L"Solo lectura · Copia la foto al ordenador para editarla");
        return true;
    }

    void AutoPhoto(int turns, bool mirror) {
        if (DeviceReadOnly()) return;
        if (image_.frames.empty()) return;
        if (cropMode_) ExitCropMode();
        const auto path=image_.path;
        const auto fmt=SaveFormatForPath(path);
        const int angle=(rotationSteps_+(flipH_ ? -turns : turns)+4)%4;
        const bool flip=flipH_!=mirror;
        if (fmt.convertedToPng || image_.container!=fmt.container || image_.srcFrameCount!=1) {
            // Never flatten animations or multi-page originals.
            rotationSteps_=angle;
            flipH_=flip;
            ResetViewFit();
            RefreshDetailsIfVisible();
            ShowToast(L"Solo vista · Ctrl+Mayús+S para guardar una copia");
            return;
        }
        if (!Edit::Writable(path)) { ShowToast(L"No se guardó · Archivo de solo lectura"); return; }
        if (!image_.stamp.Matches(path)) { ShowToast(L"El archivo ha cambiado · Vuelve a abrirlo"); return; }
        if (!EnsureWicFactory()) { ShowToast(L"No se pudo iniciar el editor"); return; }
        Edit::Stage stage(path);
        if (stage.path.empty()) { ShowToast(L"No se puede escribir en esta carpeta"); return; }
        if (!WriteOrientation(wicFactory_.Get(),image_,angle,flip,stage.path)) {
            ShowToast(L"No se pudo guardar sin pérdidas · Se conserva el original");
            return;
        }
        LoadedImage checked;
        const bool swap=(angle&1)!=0;
        if (!LoadImageFile(wicFactory_.Get(),stage.path,checked,DisplayLoadOptions()) ||
            checked.container!=image_.container || checked.srcFrameCount!=1 ||
            checked.srcBitsPerChannel!=image_.srcBitsPerChannel ||
            checked.width!=(swap ? image_.height : image_.width) ||
            checked.height!=(swap ? image_.width : image_.height)) {
            ShowToast(L"No se pudo verificar el cambio · Se conserva el original");
            return;
        }
        fullRes_.Cancel();
        fullResRequested_=false;
        if (!photoUndo_.Commit(path,image_.stamp,stage)) {
            ShowToast(L"No se guardó · Comprueba el archivo y sus permisos");
            return;
        }
        checked.path=path;
        checked.stamp=photoUndo_.saved;
        image_=std::move(checked);
        rotationSteps_=0;
        flipH_=false;
        if (rt_) UploadCurrentImageBitmaps();
        InvalidateThumbnailAt(currentIndex_);
        RequestVisibleThumbnails();
        ResetViewFit();
        RefreshDetailsIfVisible();
        InvalidateRect(hwnd_, nullptr, FALSE);
        ShowToast(L"Guardado · Ctrl+Z para deshacer");
    }

    void UndoPhoto() {
        if (DeviceReadOnly()) return;
        if (!photoUndo_.Restore(image_.path)) { ShowToast(L"No se puede deshacer este cambio"); return; }
        InvalidateThumbnailAt(currentIndex_);
        LoadCurrentIndex();
        ShowToast(L"Cambio deshecho");
    }

    enum class OverwriteChoice { Overwrite, Copy, Cancel };

    // Asks before an overwrite that would lose something (quality, 16 bits, pages, HDR...)
    OverwriteChoice ConfirmOverwrite(const std::wstring& lossText) {
        const auto choice=Dialogs::Show(hwnd_,{Dialogs::Kind::Overwrite,L"¿Sobrescribir el original?",
                                               lossText,L"Guardar copia"});
        if (choice==Dialogs::Accept) return OverwriteChoice::Copy;
        if (choice==Dialogs::Alternative) return OverwriteChoice::Overwrite;
        return OverwriteChoice::Cancel;
    }

    // Explicit copy/export and crop still use the original save choices.
    // Returns true when something was saved.
    bool DoSave(bool overwrite, bool withCrop) {
        if (DeviceReadOnly()) return false;
        if (image_.frames.empty() || image_.path.empty()) return false;
        EnsureWicFactory();

        WICRect rc{ 0, 0, 0, 0 };
        if (withCrop) {
            float iw = 0, ih = 0;
            GetDisplayedImageSize(iw, ih);
            rc.X = (INT)std::lround(cropRect_.left);
            rc.Y = (INT)std::lround(cropRect_.top);
            rc.Width = (std::max)(1, (INT)std::lround(cropRect_.right - cropRect_.left));
            rc.Height = (std::max)(1, (INT)std::lround(cropRect_.bottom - cropRect_.top));
            if (rc.X <= 0 && rc.Y <= 0 && rc.Width >= (INT)iw && rc.Height >= (INT)ih) rc = WICRect{ 0, 0, 0, 0 }; // whole image
        }
        const bool hasCrop = rc.Width > 0 && rc.Height > 0;
        if (!hasCrop && rotationSteps_ == 0 && !flipH_) {
            ShowToast(L"No hay cambios que guardar");
            return false;
        }

        SaveAnalysis an = AnalyzeSave(image_, hasCrop);
        if (overwrite && !an.format.convertedToPng && !an.lossText.empty()) {
            OverwriteChoice c = ConfirmOverwrite(an.lossText);
            if (c == OverwriteChoice::Cancel) return false;
            if (c == OverwriteChoice::Copy) overwrite = false;
        }

        SaveResult sr = SaveImageEdit(wicFactory_.Get(), image_, currentFrame_, rotationSteps_, flipH_, rc, overwrite);
        if (!sr.ok) {
            ShowToast(sr.errorMsg);
            return false;
        }

        std::filesystem::path sp(sr.savedPath);
        if (overwrite && !sr.formatConvertedToPng) {
            rotationSteps_ = 0;
            flipH_ = false;
            InvalidateThumbnailAt(currentIndex_);
            LoadCurrentIndex();
            ShowToast(sr.unchanged ? L"No había cambios que guardar"
                    : sr.lossless ? L"Guardado sin perder calidad"
                    : L"Cambios guardados en el archivo original");
        } else {
            RefreshFolderKeepingCurrent(sr.savedPath, false);
            if (sr.formatConvertedToPng) ShowToast(L"Este formato no se puede reescribir: guardado como " + sp.filename().wstring());
            else ShowToast(L"Copia guardada: " + sp.filename().wstring());
        }
        InvalidateRect(hwnd_, nullptr, FALSE);
        return true;
    }

    void SaveCurrentTransform(bool overwrite) {
        if (cropMode_) return;
        DoSave(overwrite, false);
    }

    void EnterCropMode() {
        if (DeviceReadOnly()) return;
        if (image_.frames.empty()) return;
        cropMode_ = true;
        cropAspect_ = 0.0f;
        cropDragging_ = CropHandle::None;
        ResetViewFit();

        float iw = 0, ih = 0;
        GetDisplayedImageSize(iw, ih);
        float marginX = iw * 0.08f;
        float marginY = ih * 0.08f;
        cropRect_ = D2D1::RectF(marginX, marginY, iw - marginX, ih - marginY);
        KickAnim();
        InvalidateRect(hwnd_, nullptr, FALSE);
    }

    void ExitCropMode() {
        if (!cropMode_) return;
        cropMode_ = false;
        cropDragging_ = CropHandle::None;
        ResetViewFit();
        KickAnim();
        InvalidateRect(hwnd_, nullptr, FALSE);
    }

    void SetCropAspect(float aspect) {
        cropAspect_ = aspect;
        if (aspect <= 0.0f) {
            InvalidateRect(hwnd_, nullptr, FALSE);
            return;
        }
        float iw = 0, ih = 0;
        GetDisplayedImageSize(iw, ih);
        float cx = (cropRect_.left + cropRect_.right) * 0.5f;
        float cy = (cropRect_.top + cropRect_.bottom) * 0.5f;
        float w = cropRect_.right - cropRect_.left;
        float h = w / aspect;
        if (h > ih) { h = ih; w = h * aspect; }
        if (w > iw) { w = iw; h = w / aspect; }
        float l = std::clamp(cx - w * 0.5f, 0.0f, iw - w);
        float t = std::clamp(cy - h * 0.5f, 0.0f, ih - h);
        cropRect_ = D2D1::RectF(l, t, l + w, t + h);
        InvalidateRect(hwnd_, nullptr, FALSE);
    }

    void ApplyCrop(bool overwriteOriginal) {
        if (!cropMode_ || image_.frames.empty()) return;
        cropDragging_ = CropHandle::None;
        // Cancelled or failed: stay in crop mode with the same selection
        if (DoSave(overwriteOriginal, true)) {
            cropMode_ = false;
            ResetViewFit();
        }
        KickAnim();
        InvalidateRect(hwnd_, nullptr, FALSE);
    }

    void RefreshFolderKeepingCurrent(const std::wstring& newFile, bool jumpToNew) {
        if (!photoRoot_.empty()) {
            // A saved copy must not replace the gallery by a single directory.
            auto match=std::find_if(folderFiles_.begin(),folderFiles_.end(),
                [&](const auto& file) { return SamePathI(file,newFile); });
            bool found=match!=folderFiles_.end();
            auto index=(size_t)(match-folderFiles_.begin());
            if (!found && PhotoFolders::Photo(std::filesystem::path(newFile).filename().wstring())) {
                index=folderFiles_.size();
                folderFiles_.push_back(newFile);
                thumbWorker_.AppendPhotos(folderFiles_,index);
                if (index==1 && settings_.showThumbnails) AnimateStrip(true);
                found=true;
            }
            if (jumpToNew && found) { currentIndex_=index; LoadCurrentIndex(); }
            else { RequestVisibleThumbnails(); InvalidateRect(hwnd_,nullptr,FALSE); }
            return;
        }
        std::wstring target = jumpToNew ? newFile : (currentIndex_ < folderFiles_.size() ? folderFiles_[currentIndex_] : newFile);
        folderFiles_ = ListImagesInDirectory(target);
        bool found = false;
        currentIndex_ = FindPathIndex(folderFiles_, target, found);
        if (!found) {
            // e.g. a hidden file opened directly: keep it in the list, in natural order
            auto it = std::lower_bound(folderFiles_.begin(), folderFiles_.end(), target, [](const std::wstring& a, const std::wstring& b) {
                return StrCmpLogicalW(a.c_str(), b.c_str()) < 0;
            });
            currentIndex_ = (size_t)(it - folderFiles_.begin());
            folderFiles_.insert(it, target);
        }
        SetupThumbnailsForFolder();
        if (jumpToNew) LoadCurrentIndex();
    }

    void InvalidateThumbnailAt(size_t idx) {
        prefetcher_.Clear(); // file changed on disk: drop any stale prefetched decode
        thumbWorker_.ResetFolder(folderFiles_); // discard in-flight thumbnails from before the edit
        thumbBitmaps_.erase(idx);
        thumbPixels_.erase(idx);
        thumbLoadedSet_.erase(idx);
        thumbLru_.remove(idx);
    }

    void SetThumbnails(bool visible, bool persist) {
        if (visible == StripOn()) return;
        if (!VideoActive() && !photoStrip_.Moving()) photoStrip_.Reset(StripOn() ? 1.f : 0.f);
        settings_.showThumbnails = visible;
        const bool saved = !persist || settings_.Save(true);
        SyncThumbWorker();
        if (visible) {
            CenterThumbStripOnCurrent();
            RequestVisibleThumbnails();
        }
        // Start after settings I/O, so a slow write cannot skip the opening frames.
        if (VideoActive()) video_->StripChanged();
        else {
            AnimateStrip(visible && folderFiles_.size() > 1);
            if (fitMode_) ResetViewFit();
        }
        if (!saved) ShowToast(L"No se pudo guardar la preferencia de miniaturas");
        else if (persist) ShowToast(visible ? L"Miniaturas visibles" : L"Miniaturas ocultas");
        InvalidateRect(hwnd_, nullptr, FALSE);
    }

    void ToggleThumbnails() {
        if(VideoActive() && video_->IsAudio()){
            if(mini_.active){ToggleCompact();if(video_->ListVisible()){video_->RevealTrack();return;}}
            video_->ToggleList();
            return;
        }
        if (mini_.active) { ToggleCompact(); if (StripOn()) return; }
        SetThumbnails(!StripOn(),true);
    }

    void ToggleCheckerboard() {
        settings_.showCheckerboard = !settings_.showCheckerboard;
        settings_.Save();
        ShowToast(settings_.showCheckerboard ? L"Fondo de transparencia activado" : L"Fondo de transparencia oculto");
        InvalidateRect(hwnd_, nullptr, FALSE);
    }

    void ToggleInfo() {
        if (mini_.active) { ToggleCompact(); if (settings_.showInfo) return; }
        settings_.showInfo = !settings_.showInfo;
        settings_.Save();
        RefreshDetailsIfVisible();
        if (VideoActive()) video_->DrawInfo();
        InvalidateRect(hwnd_, nullptr, FALSE);
    }

    void ToggleFullscreen() {
        if (mini_.active) ToggleCompact();
        if (!fullscreen_) {
            savedStyle_ = GetWindowLongW(hwnd_, GWL_STYLE);
            GetWindowPlacement(hwnd_, &savedPlacement_);
            MONITORINFO mi{ sizeof(mi) };
            GetMonitorInfoW(MonitorFromWindow(hwnd_, MONITOR_DEFAULTTONEAREST), &mi);
            SetWindowLongW(hwnd_, GWL_STYLE, savedStyle_ & ~WS_OVERLAPPEDWINDOW);
            fullscreen_ = true;
            SetWindowPos(hwnd_, MediaMenu::Pinned(hwnd_) ? HWND_TOPMOST : HWND_TOP,
                mi.rcMonitor.left, mi.rcMonitor.top,
                mi.rcMonitor.right - mi.rcMonitor.left,
                mi.rcMonitor.bottom - mi.rcMonitor.top,
                SWP_NOOWNERZORDER | SWP_FRAMECHANGED);
        } else {
            fullscreen_ = false;
            SetWindowLongW(hwnd_, GWL_STYLE, savedStyle_);
            SetWindowPlacement(hwnd_, &savedPlacement_);
            SetWindowPos(hwnd_, nullptr, 0, 0, 0, 0,
                SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOOWNERZORDER | SWP_FRAMECHANGED);
        }
        if (fitMode_) ResetViewFit();
        if (VideoActive()) video_->Layout();
        InvalidateRect(hwnd_, nullptr, FALSE);
    }

    bool HasPhotoMenu() const { return !cropMode_; }

    void ChangeAccent(UINT cmd) {
        if (!MediaMenu::IsColor(cmd)) return;
        const auto chosen=cmd==MediaMenu::CustomColor ? Appearance::Picker{accent_.accent}.Show(hwnd_) :
            std::optional<unsigned>(Appearance::Presets[cmd-MediaMenu::ColorBase].rgb);
        if (!chosen || *chosen==accent_.accent) return;
        settings_.accentRgb=*chosen;
        accent_=Appearance::Style(*chosen);
        settings_.Save();
        if (VideoActive()) video_->RefreshStrip();
        InvalidateRect(hwnd_,nullptr,FALSE);
    }

    HMENU BuildPhotoMenu(Appearance::Swatches* swatches=nullptr) const {
        HMENU menu=CreatePopupMenu();
        if (!menu) return nullptr;
        if (image_.frames.empty()) {
            MediaMenu::AddPhotoFolders(menu,!!photoSearch_,!photoRoot_.empty());
            MediaMenu::AddColors(menu,accent_.accent,dpi_,swatches);
            MediaMenu::AddWindowOptions(menu,hwnd_,welcomeBackup_);
            return menu;
        }
        MediaMenu::Append(menu,settings_.showInfo,flipH_,accent_.accent,dpi_,swatches,!DevicePhotos::IsDevice(image_.path));
        AppendMenuW(menu,MF_SEPARATOR,0,nullptr);
        AppendMenuW(menu,MF_STRING,MediaMenu::PrintPhoto,L"Imprimir…\tCtrl+P");
        AppendMenuW(menu,MF_STRING,1,L"Mostrar en el Explorador\tCtrl+E");
        MediaMenu::AddPhotoFolders(menu,!!photoSearch_,!photoRoot_.empty());
        MediaMenu::AddWindowOptions(menu,hwnd_,welcomeBackup_);
        return menu;
    }

    void PhotoCommand(UINT id) {
        if (MediaMenu::WindowCommand(hwnd_,id)) return;
        if (MediaMenu::IsColor(id)) { ChangeAccent(id); return; }
        switch (id) {
            case MediaMenu::PhotoFolders:
            case MediaMenu::StopSearch:
            case MediaMenu::ExitFolders: FolderCommand(id); break;
            case MediaMenu::Copy: ExecuteAction(ToolAction::CopyImage); break;
            case MediaMenu::OpenIPhone: if (welcomeBackup_) ExecuteAction(ToolAction::IPhoneBackup); break;
            case MediaMenu::PrintPhoto:
                if (!VideoActive() && !cropMode_ && !image_.frames.empty() && !updatePanel_.Active())
                    if (const auto* status=PhotoPrint::Show(hwnd_,image_,currentFrame_,rotationSteps_,flipH_))
                        ShowToast(status);
                break;
            case MediaMenu::Info: ExecuteAction(ToolAction::InfoToggle); break;
            case MediaMenu::Left: ExecuteAction(ToolAction::RotateLeft); break;
            case MediaMenu::Right: ExecuteAction(ToolAction::RotateRight); break;
            case MediaMenu::Mirror: ExecuteAction(ToolAction::FlipH); break;
            case 1: RevealInExplorer(); break;
        }
    }

    void ShowPhotoMenu(POINT pt, bool fromButton = false) {
        if (!HasPhotoMenu() || photoMenuOpen_) return;
        Appearance::Swatches swatches;
        HMENU menu=BuildPhotoMenu(&swatches);
        if (!menu) return;
        photoMenuOpen_=true;
        InvalidateRect(hwnd_,nullptr,FALSE);
        const auto cmd=MediaMenu::Track(menu,pt,hwnd_,fromButton);
        photoMenuOpen_=false;
        DestroyMenu(menu);
        photoMenuDismissed_=GetTickCount();
        InvalidateRect(hwnd_,nullptr,FALSE);
        PhotoCommand(cmd);
    }

    void CopyImageToClipboard() {
        if (image_.frames.empty() || image_.path.empty()) return;
        EnsureWicFactory();
        if (!wicFactory_) return;

        // Always from the original file at full resolution (the screen may be showing a smaller preview).
        // Colors converted to sRGB: the clipboard carries no color profile.
        LoadedImage full;
        LoadOptions lo;
        if (image_.container == GUID_ContainerFormatGif && image_.isAnimated) lo.onlyFrame = (int)currentFrame_;
        if (!LoadImageFile(wicFactory_.Get(), image_.path, full, lo) || full.frames.empty()) {
            ShowToast(full.error.empty() ? L"No se pudo copiar la imagen" : full.error);
            return;
        }
        const DecodedFrame& f = full.frames[0];

        RawBuffer straight;
        if (!straight.allocate(f.pixels.size())) { ShowToast(L"No hay memoria libre suficiente"); return; }
        bool anyAlpha = false;
        size_t n = (size_t)f.width * f.height;
        for (size_t i = 0; i < n; ++i) {
            uint8_t b = f.pixels[i * 4 + 0], g = f.pixels[i * 4 + 1], r = f.pixels[i * 4 + 2], a = f.pixels[i * 4 + 3];
            if (a == 0) { straight[i*4] = straight[i*4+1] = straight[i*4+2] = 0; straight[i*4+3] = 0; anyAlpha = true; }
            else if (a == 255) { straight[i*4] = b; straight[i*4+1] = g; straight[i*4+2] = r; straight[i*4+3] = 255; }
            else {
                straight[i*4+0] = (uint8_t)(std::min)(255, (b*255 + a/2)/a);
                straight[i*4+1] = (uint8_t)(std::min)(255, (g*255 + a/2)/a);
                straight[i*4+2] = (uint8_t)(std::min)(255, (r*255 + a/2)/a);
                straight[i*4+3] = a;
                anyAlpha = true;
            }
        }

        ComPtr<IWICBitmap> bmp;
        if (FAILED(wicFactory_->CreateBitmapFromMemory(f.width, f.height, GUID_WICPixelFormat32bppBGRA, f.width * 4, (UINT)straight.size(), straight.data(), &bmp))) return;
        ComPtr<IWICBitmapSource> src = bmp;
        int rot = ((rotationSteps_ % 4) + 4) % 4;
        if (rot != 0) {
            WICBitmapTransformOptions opt = (rot == 1) ? WICBitmapTransformRotate90 : (rot == 2) ? WICBitmapTransformRotate180 : WICBitmapTransformRotate270;
            ComPtr<IWICBitmapFlipRotator> r;
            if (SUCCEEDED(wicFactory_->CreateBitmapFlipRotator(&r)) && SUCCEEDED(r->Initialize(src.Get(), opt))) src = r;
        }
        if (flipH_) {
            ComPtr<IWICBitmapFlipRotator> fl;
            if (SUCCEEDED(wicFactory_->CreateBitmapFlipRotator(&fl)) && SUCCEEDED(fl->Initialize(src.Get(), WICBitmapTransformFlipHorizontal))) src = fl;
        }
        UINT w = 0, h = 0;
        src->GetSize(&w, &h);
        RawBuffer outPx;
        if (!outPx.allocate((size_t)w * h * 4)) { ShowToast(L"No hay memoria libre suficiente"); return; }
        if (FAILED(src->CopyPixels(nullptr, w * 4, (UINT)outPx.size(), outPx.data()))) return;

        // PNG first: keeps transparency for the apps that understand it (Office, navegadores, editores)
        HGLOBAL hPng = nullptr;
        if (anyAlpha) {
            ComPtr<IStream> ms;
            if (SUCCEEDED(CreateStreamOnHGlobal(nullptr, FALSE, &ms))) {
                ComPtr<IWICBitmap> ob;
                ComPtr<IWICBitmapEncoder> enc;
                ComPtr<IWICBitmapFrameEncode> fe;
                WICPixelFormatGUID pf = GUID_WICPixelFormat32bppBGRA;
                bool ok = SUCCEEDED(wicFactory_->CreateBitmapFromMemory(w, h, GUID_WICPixelFormat32bppBGRA, w * 4, (UINT)outPx.size(), outPx.data(), &ob)) &&
                          SUCCEEDED(wicFactory_->CreateEncoder(GUID_ContainerFormatPng, nullptr, &enc)) &&
                          SUCCEEDED(enc->Initialize(ms.Get(), WICBitmapEncoderNoCache)) &&
                          SUCCEEDED(enc->CreateNewFrame(&fe, nullptr)) &&
                          SUCCEEDED(fe->Initialize(nullptr)) &&
                          SUCCEEDED(fe->SetSize(w, h)) &&
                          SUCCEEDED(fe->SetPixelFormat(&pf)) &&
                          SUCCEEDED(fe->WriteSource(ob.Get(), nullptr)) &&
                          SUCCEEDED(fe->Commit()) &&
                          SUCCEEDED(enc->Commit());
                HGLOBAL hg = nullptr;
                GetHGlobalFromStream(ms.Get(), &hg);
                if (ok) hPng = hg;
                else if (hg) GlobalFree(hg);
            }
        }

        // Classic bitmap for every other app. Transparent areas are flattened onto white so they
        // don't turn black in programs that ignore the alpha channel.
        size_t dibSize = sizeof(BITMAPINFOHEADER) + outPx.size();
        HGLOBAL hDib = GlobalAlloc(GMEM_MOVEABLE, dibSize);
        uint8_t* ptr = hDib ? (uint8_t*)GlobalLock(hDib) : nullptr;
        if (!ptr) {
            if (hDib) GlobalFree(hDib);
            if (hPng) GlobalFree(hPng);
            ShowToast(L"No hay memoria libre suficiente");
            return;
        }
        BITMAPINFOHEADER bih{};
        bih.biSize = sizeof(BITMAPINFOHEADER);
        bih.biWidth = (LONG)w;
        bih.biHeight = -(LONG)h;
        bih.biPlanes = 1;
        bih.biBitCount = 32;
        bih.biCompression = BI_RGB;
        memcpy(ptr, &bih, sizeof(bih));
        uint8_t* px = ptr + sizeof(bih);
        memcpy(px, outPx.data(), outPx.size());
        if (anyAlpha) {
            size_t np = (size_t)w * h;
            for (size_t i = 0; i < np; ++i) {
                uint32_t a = px[i * 4 + 3];
                if (a == 255) continue;
                for (int c = 0; c < 3; ++c) px[i * 4 + c] = (uint8_t)((px[i * 4 + c] * a + 255u * (255u - a) + 127u) / 255u);
                px[i * 4 + 3] = 255;
            }
        }
        GlobalUnlock(hDib);

        if (PublishClipboard({{RegisterClipboardFormatW(L"PNG"),hPng},{CF_DIB,hDib}}))
            ShowToast(L"Imagen copiada al portapapeles");
    }

    static const wchar_t* DeleteQuestion(const std::wstring& path) {
        if (IsAudioFile(path)) return L"¿Deseas eliminar esta canción?";
        return UsesPlayer(path) ? L"¿Deseas eliminar este vídeo?" : L"¿Deseas eliminar esta foto?";
    }

    bool ConfirmDelete(const std::wstring& path) {
        return Dialogs::Show(hwnd_,{Dialogs::Kind::Delete,DeleteQuestion(path),
                                      std::filesystem::path(path).filename().wstring(),L"Eliminar"})==Dialogs::Accept;
    }

    void DeleteCurrentToRecycleBin() {
        if (folderFiles_.empty() || currentIndex_ >= folderFiles_.size()) return;
        if (DeviceReadOnly() || DevicePhotos::IsDevice(folderFiles_[currentIndex_])) return;
        std::wstring path = folderFiles_[currentIndex_];
        if (confirmingDelete_ || path.empty() || (VideoActive() && video_->Path()!=path)) return;
        confirmingDelete_=true;
        const bool confirmed=ConfirmDelete(path);
        confirmingDelete_=false;
        if (!confirmed || currentIndex_>=folderFiles_.size() || folderFiles_[currentIndex_]!=path ||
            (VideoActive() && video_->Path()!=path)) return;

        // A playing video keeps its file open: stop the player first (resumed below if nothing is deleted)
        bool wasVideo = VideoActive();
        double resumeAt = wasVideo ? video_->Position() : 0.0;
        const bool paused=wasVideo && video_->Paused();
        if (wasVideo) CloseVideo();
        auto resumeVideo = [&]() { if (wasVideo) LoadVideoCurrent(path, resumeAt,paused); };

        ComPtr<IFileOperation> op;
        ComPtr<IShellItem> item;
        if (FAILED(CoCreateInstance(CLSID_FileOperation, nullptr, CLSCTX_ALL, IID_PPV_ARGS(&op))) ||
            FAILED(SHCreateItemFromParsingName(path.c_str(), nullptr, IID_PPV_ARGS(&item)))) {
            resumeVideo();
            ShowToast(L"No se pudo borrar el archivo");
            return;
        }
        // Recycle Bin when the drive has one. Where it doesn't (USB, tarjeta SD, unidad de red) Windows now
        // asks first instead of deleting forever in silence (FOF_WANTNUKEWARNING).
        op->SetOwnerWindow(hwnd_);
        op->SetOperationFlags(FOF_ALLOWUNDO | FOFX_RECYCLEONDELETE | FOF_NOCONFIRMATION | FOF_WANTNUKEWARNING | FOF_SILENT);
        DeleteProgressSink sink;
        DWORD cookie = 0;
        bool advised = SUCCEEDED(op->Advise(&sink, &cookie));
        HRESULT hr = op->DeleteItem(item.Get(), nullptr);
        if (SUCCEEDED(hr)) hr = op->PerformOperations();
        BOOL aborted = FALSE;
        op->GetAnyOperationsAborted(&aborted);
        if (advised) op->Unadvise(cookie);

        bool gone = GetFileAttributesW(path.c_str()) == INVALID_FILE_ATTRIBUTES;
        if (FAILED(hr) || aborted || !gone) {
            resumeVideo();
            if (!aborted && hr != HRESULT_FROM_WIN32(ERROR_CANCELLED)) ShowToast(L"No se pudo borrar el archivo");
            return;
        }

        prefetcher_.Clear();
        folderFiles_.erase(folderFiles_.begin() + currentIndex_);
        if (folderFiles_.empty() && !photoSearch_) ClearPhotoFolders();
        if (currentIndex_ >= folderFiles_.size() && !folderFiles_.empty()) {
            currentIndex_ = folderFiles_.size() - 1;
        }
        SetupThumbnailsForFolder();
        LoadCurrentIndex();
        ShowToast(!sink.deleted ? L"Archivo eliminado"
                : sink.recycled ? L"Enviado a la Papelera de reciclaje"
                : L"Eliminado definitivamente (esta unidad no tiene Papelera)");
    }

    void OpenFileDialog() {
        wchar_t buf[MAX_PATH * 4]{};
        OPENFILENAMEW ofn{};
        ofn.lStructSize = sizeof(ofn);
        ofn.hwndOwner = hwnd_;
        const std::wstring photos=L"*.jpg;*.jpeg;*.jfif;*.png;*.webp;*.gif;*.bmp;*.dib;*.tif;*.tiff;*.ico;*.heic;*.heif;*.avif;*.wdp;*.hdp;*.jxr";
        const std::wstring videos=L"*.mp4;*.m4v;*.mov;*.mkv;*.webm;*.avi;*.wmv;*.asf;*.flv;*.f4v;*.mpg;*.mpeg;*.m2v;*.ts;*.m2ts;*.mts;*.3gp;*.3g2;*.ogv;*.vob;*.divx";
        std::wstring audio,filters;
        for (auto ext:AudioExtensions) { audio+=audio.empty()?L"*":L";*"; audio+=ext; }
        auto filter=[&](const wchar_t* category,const std::wstring& patterns) {
            filters+=category; filters+=L'\0'; filters+=patterns; filters+=L'\0';
        };
        filter(L"Imágenes, vídeos y audio",photos+L";"+videos+L";"+audio);
        filter(L"Imágenes",photos);
        filter(L"Vídeos",videos);
        filter(L"Audio",audio);
        filter(L"Todos los archivos",L"*.*");
        ofn.lpstrFilter=filters.c_str();
        ofn.lpstrFile = buf;
        ofn.nMaxFile = (DWORD)(sizeof(buf) / sizeof(buf[0]));
        ofn.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST;
        if (GetOpenFileNameW(&ofn)) {
            OpenFromUser(buf);
        }
    }

    void RevealInExplorer() {
        if (image_.path.empty()) return;
        if (DevicePhotos::IsDevice(image_.path)) {
            auto item=DevicePhotos::Lookup(image_.path);
            if (!item || FAILED(SHOpenFolderAndSelectItems(item.get(),0,nullptr,0)))
                ShowToast(L"No se pudo abrir la carpeta del dispositivo");
            return;
        }
        std::wstring arg = L"/select,\"" + image_.path + L"\"";
        ShellExecuteW(hwnd_, L"open", L"explorer.exe", arg.c_str(), nullptr, SW_SHOWNORMAL);
    }

    void ShowToast(const std::wstring& text) {
        if (VideoActive()) { video_->Toast(text); return; }
        toastText_ = text;
        toastAlpha_ = 1.0f;
        toastTicks_ = GetTickCount64();
        KickAnim();
        InvalidateRect(hwnd_, nullptr, FALSE);
    }

    void ArmMouseLeaveTracking(bool nonClient) {
        bool& tracking = nonClient ? trackingNc_ : trackingClient_;
        if (tracking) return; // avoid a syscall on every mouse move
        tracking = true;
        TRACKMOUSEEVENT tme{};
        tme.cbSize = sizeof(tme);
        tme.dwFlags = TME_LEAVE | (nonClient ? TME_NONCLIENT : 0);
        tme.hwndTrack = hwnd_;
        TrackMouseEvent(&tme);
    }

    bool IsNearWindowButtons(D2D1_SIZE_F sz) const {
        if (!mouseInsideWindow_) return false;
        float zoneLeft = sz.width - (WINBTN_W * (HasPhotoMenu() ? 4.f : 3.f) + 36.0f);
        float zoneBottom = WINBTN_H + 28.0f;
        return mouseX_ >= zoneLeft && mouseX_ <= sz.width && mouseY_ >= 0.0f && mouseY_ <= zoneBottom;
    }

    void CheckMouseReallyLeft() {
        POINT pt{};
        GetCursorPos(&pt);
        RECT wr{};
        GetWindowRect(hwnd_, &wr);
        if (!PtInRect(&wr, pt)) {
            mouseInsideWindow_ = false;
            mouseX_ = -1000.0f;
            mouseY_ = -1000.0f;
            hoverKey_ = -1;
            nearWinPrev_ = false;
            KickAnim();
            InvalidateRect(hwnd_, nullptr, FALSE);
        }
    }

    // Identifies the interactive element under the cursor: we only repaint when this changes
    int ComputeHoverKey() const {
        float x = mouseX_, y = mouseY_;
        for (size_t i = 0; i < winButtons_.size(); ++i)
            if (InButton(winButtons_[i].rect, x, y)) return 100 + (int)i;
        if (settings_.showInfo && !cropMode_ && PtInRectF(infoPanelRect_, x, y)) {
            if (InButton(infoCopyBtnRect_, x, y)) return 201;
            if (InButton(infoCloseBtnRect_, x, y)) return 202;
            return 200;
        }
        for (size_t i = 0; i < buttons_.size(); ++i)
            if (InButton(buttons_[i].rect, x, y)) return 300 + (int)i;
        size_t t = 0;
        if (HitTestThumbStrip(x, y, t)) return 100000 + (int)t;
        return 0;
    }

    void CenterThumbStripOnCurrent() {
        if (folderFiles_.empty()) return;
        D2D1_SIZE_F sz = GetClientDips();
        float totalW = folderFiles_.size() * THUMB_STEP + 24.0f;
        if (totalW <= sz.width) {
            thumbScrollX_ = 0.0f;
            return;
        }
        float itemCenter = 12.0f + currentIndex_ * THUMB_STEP + THUMB_W * 0.5f;
        thumbScrollX_ = std::clamp(itemCenter - sz.width * 0.5f, 0.0f, (std::max)(0.0f, totalW - sz.width));
    }

    void RequestVisibleThumbnails() {
        if (!StripOn() || folderFiles_.size() <= 1 || IsAudioFile(folderFiles_.front())) return;
        D2D1_SIZE_F sz = GetClientDips();
        size_t firstVis = (size_t)(std::max)(0.0f, std::floor((thumbScrollX_ - 12.0f) / THUMB_STEP));
        size_t visCount = (size_t)std::ceil(sz.width / THUMB_STEP) + 4;
        size_t startIdx = (firstVis > 6) ? (firstVis - 6) : 0;
        size_t endIdx = (std::min)(folderFiles_.size(), firstVis + visCount + 6);
        size_t centerIdx = firstVis + visCount / 2;
        thumbWorker_.RequestRange(startIdx, endIdx, centerIdx, thumbLoadedSet_);
    }

    void DrainReadyThumbnails() {
        thumbsPending_=false;
        if (!StripOn()) return;
        auto ready = thumbWorker_.DrainReady();
        const auto generation=thumbWorker_.GetGeneration();
        for (auto& item:ready) {
            if (item.generation!=generation) continue;
            thumbBitmaps_.erase(item.index);
            thumbPixels_[item.index]=std::move(item.data);
            thumbLoadedSet_.insert(item.index);
            thumbLru_.remove(item.index);
            thumbLru_.push_back(item.index);
            while (thumbLru_.size()>MAX_THUMB_CACHE) {
                size_t evict=thumbLru_.front();
                thumbLru_.pop_front();
                thumbBitmaps_.erase(evict);
                thumbPixels_.erase(evict);
                thumbLoadedSet_.erase(evict);
            }
        }
    }

    // ---- Layout UI Buttons ----
    bool OverInfoPanel(float x, float y) const {
        return settings_.showInfo && !cropMode_ && (VideoActive() || !image_.frames.empty()) && InButton(infoPanelRect_, x, y);
    }

    // Both ends of the gesture use the live layout, including scrolling and disabled states.
    ButtonTarget ButtonAt(POINT pt) const {
        const float x = pt.x * 96.0f / dpi_, y = pt.y * 96.0f / dpi_;
        const auto sz = GetClientDips();
        if (x < 0 || y < 0 || x >= sz.width || y >= sz.height) return {};
        const bool toolbar = hudAlpha_ > 0.25f || cropMode_ || image_.frames.empty();
        if (y < WINBTN_H && (toolbar || winBtnsAlpha_ > 0.25f || buttonPress_.Active())) {
            const int hit = FrameHitTest(pt);
            if (hit == HTMAXBUTTON) return {ToolAction::WinMaximize};
            if (hit != HTCLIENT) return {};
            for (const auto& b : winButtons_) if (InButton(b.rect, x, y)) return {b.action};
        }
        if (OverInfoPanel(x, y)) {
            if (InButton(infoCloseBtnRect_, x, y)) return {ToolAction::InfoClose};
            if (InButton(infoCopyBtnRect_, x, y)) return {ToolAction::InfoCopy};
            return {};
        }
        if (toolbar) {
            for (const auto& b : buttons_) {
                if (b.enabled && InButton(b.rect, x, y)) return {b.action};
            }
        }
        size_t index = 0;
        if (HitTestThumbStrip(x, y, index)) return {ToolAction::Thumbnail, index};
        return {};
    }

    bool Hovered(ButtonTarget target, const D2D1_RECT_F& r) const {
        return buttonPress_.CanHighlight(target) && InButton(r, mouseX_, mouseY_);
    }

    bool CancelButtonPress() {
        if (buttonPress_.Active()) {
            buttonPress_.Cancel();
            KickAnim();
            InvalidateRect(hwnd_, nullptr, FALSE);
            return true;
        }
        return video_ && video_->CancelButtonPress();
    }

    void BuildWindowButtons(D2D1_SIZE_F sz) {
        winButtons_.clear();
        float x = sz.width - WINBTN_W * 3.0f;
        if (HasPhotoMenu())
            winButtons_.push_back({ToolAction::WinMore,D2D1::RectF(x-WINBTN_W,0,x,WINBTN_H),L"",L"Más"});
        winButtons_.push_back({ ToolAction::WinMinimize, D2D1::RectF(x, 0, x + WINBTN_W, WINBTN_H), L"", L"Minimizar", false, false, false, true, false });
        x += WINBTN_W;
        winButtons_.push_back({ ToolAction::WinMaximize, D2D1::RectF(x, 0, x + WINBTN_W, WINBTN_H), L"", IsZoomed(hwnd_) ? L"Restaurar" : L"Maximizar", false, false, false, true, false });
        x += WINBTN_W;
        winButtons_.push_back({ ToolAction::WinClose,    D2D1::RectF(x, 0, x + WINBTN_W, WINBTN_H), L"", L"Cerrar", false, false, true, true, false });
    }

    void BuildButtons() {
        buttons_.clear();
        D2D1_SIZE_F sz = GetClientDips();
        BuildWindowButtons(sz);

        if (image_.frames.empty() && (loadFailed_ || devicePending_)) {
            // Photo that could not be opened: browse on, or delete the broken file on purpose
            const float barH = 44.0f, btnS = 32.0f, gap = 3.0f, padX = 10.0f;
            float yCenter = sz.height - (GetViewportBottomMargin() + 18.0f) - barH * 0.5f;
            struct It { ToolAction act; float w; const wchar_t* tip; bool danger; };
            std::vector<It> its;
            if (folderFiles_.size() > 1) {
                its.push_back({ ToolAction::Prev, btnS, ViewerBar::PreviousTip, false });
                its.push_back({ ToolAction::Next, btnS, ViewerBar::NextTip, false });
                its.push_back({ ToolAction::None, 9.0f, L"", false });
            }
            its.push_back({ ToolAction::OpenFile, btnS, L"Abrir otro archivo (Ctrl+O)", false });
            its.push_back({ToolAction::MoreOptions,btnS,L"Más opciones",false});
            float totalW = padX * 2.0f;
            for (size_t i = 0; i < its.size(); ++i) totalW += its[i].w + (i + 1 < its.size() ? gap : 0.0f);
            float x = (sz.width - totalW) * 0.5f;
            toolbarRect_ = D2D1::RectF(x, yCenter - barH * 0.5f, x + totalW, yCenter + barH * 0.5f);
            float cx = x + padX;
            for (const auto& it : its) {
                if (it.act != ToolAction::None) {
                    UiButton b;
                    b.action = it.act;
                    b.rect = D2D1::RectF(cx, yCenter - btnS * 0.5f, cx + it.w, yCenter + btnS * 0.5f);
                    b.tooltip = it.tip;
                    b.danger = it.danger;
                    buttons_.push_back(b);
                }
                cx += it.w + gap;
            }
            return;
        }

        if (image_.frames.empty()) {
            struct Def { ToolAction act; const wchar_t* label; float w; bool enabled; };
            std::vector<Def> defs;
            switch (setup_) {
                case Setup::Offer:   defs.push_back({ ToolAction::SetupInstall, L"Instalar " ZENITH_TITLE, 184.0f, true }); break;
                case Setup::Update:  defs.push_back({ ToolAction::SetupInstall, L"Actualizar a la " ZENITH_WIDE(ZENITH_VERSION), 176.0f, true }); break;
                case Setup::Working: defs.push_back({ ToolAction::SetupInstall, L"Instalando…", 164.0f, false }); break;
                case Setup::Failed:  defs.push_back({ ToolAction::SetupInstall, L"Reintentar", 164.0f, true }); break;
                case Setup::Done:    if (offerDefaults_) defs.push_back({ ToolAction::SetupDefaults, L"Usarlo por defecto", 164.0f, true }); break;
                case Setup::None: case Setup::Incomplete: break;
            }
            const auto stack=WelcomeActions(sz);
            if(stack.active){
                defs.insert(defs.begin(),{ToolAction::IPhoneBackup,L"Abrir Backup de iPhone",stack.width,true});
                defs.insert(defs.begin(),{ToolAction::OpenFile,L"Abrir archivo",stack.width,true});
            }else{
                defs.push_back({ToolAction::OpenFile,L"Abrir archivo",defs.empty()?152.0f:132.0f,true});
            }
            // Opening a file is the primary action even in a portable build.
            if (!stack.active && setup_ == Setup::Offer) std::swap(defs.front(), defs.back());

            const float bh = 38.0f, gap = 10.0f;
            float total = gap * (float)(defs.size() - 1);
            for (const Def& d : defs) total += d.w;
            float x = (sz.width - total) * 0.5f;
            const float y = WelcomeCenter(sz) + 34.0f;
            for (size_t i = 0; i < defs.size(); ++i) {
                UiButton b;
                b.action = defs[i].act;
                b.rect = stack.active ? stack.Button(i) : D2D1::RectF(x, y, x + defs[i].w, y + bh);
                b.label = defs[i].label;
                b.primary = (i == 0); // the first one is what most people come for
                b.enabled = defs[i].enabled;
                b.isText = true;
                buttons_.push_back(b);
                x += defs[i].w + gap;
            }
            toolbarRect_ = D2D1::RectF(0, 0, 0, 0);
            return;
        }

        if (cropMode_) {
            const float barH = 46.0f;
            const float padX = 12.0f;
            const float gap = 6.0f;
            const float yCenter = sz.height - 36.0f;

            struct Def { ToolAction act; std::wstring lbl; float w; bool toggled; bool primary; };
            std::vector<Def> defs = {
                { ToolAction::CropAspectFree, L"Libre",         54.0f, cropAspect_ == 0.0f, false },
                { ToolAction::CropAspect1_1,  L"1:1",           40.0f, std::fabs(cropAspect_ - 1.0f) < 0.01f, false },
                { ToolAction::CropAspect16_9, L"16:9",          46.0f, std::fabs(cropAspect_ - 16.0f/9.0f) < 0.01f, false },
                { ToolAction::CropAspect4_3,  L"4:3",           42.0f, std::fabs(cropAspect_ - 4.0f/3.0f) < 0.01f, false },
                { ToolAction::None,           L"|",             10.0f, false, false },
                { ToolAction::CropSaveCopy,   L"Guardar copia", 114.0f, false, true },
                { ToolAction::CropOverwrite,  L"Sobrescribir",  104.0f, false, false },
                { ToolAction::CropCancel,     L"Cancelar",       78.0f, false, false },
            };

            float totalW = padX * 2.0f;
            for (size_t i = 0; i < defs.size(); ++i) {
                totalW += defs[i].w;
                if (i + 1 < defs.size()) totalW += gap;
            }
            float x = (sz.width - totalW) * 0.5f;
            toolbarRect_ = D2D1::RectF(x, yCenter - barH * 0.5f, x + totalW, yCenter + barH * 0.5f);

            float cx = x + padX;
            const float btnH = 30.0f;
            for (const auto& d : defs) {
                if (d.act != ToolAction::None) {
                    UiButton b;
                    b.action = d.act;
                    b.rect = D2D1::RectF(cx, yCenter - btnH * 0.5f, cx + d.w, yCenter + btnH * 0.5f);
                    b.label = d.lbl;
                    b.toggled = d.toggled;
                    b.primary = d.primary;
                    b.isText = true;
                    buttons_.push_back(b);
                }
                cx += d.w + gap;
            }
            return;
        }

        const bool multi = folderFiles_.size() > 1;
        const ViewerBar::Layout bar(sz.width, sz.height - GetViewportBottomMargin());
        toolbarRect_ = bar.box;
        auto add = [&](ToolAction action, D2D1_RECT_F rc, const wchar_t* tip, bool toggled = false,
                       std::wstring text = {}) {
            UiButton b;
            b.action = action;
            b.rect = rc;
            b.tooltip = tip;
            b.toggled = toggled;
            b.isText = !text.empty();
            b.label = std::move(text);
            b.enabled = multi || (action != ToolAction::Prev && action != ToolAction::Next && action != ToolAction::ThumbsToggle);
            if (DevicePhotos::IsDevice(image_.path) &&
                (action==ToolAction::CropToggle || action==ToolAction::RotateLeft ||
                 action==ToolAction::RotateRight || action==ToolAction::FlipH)) {
                b.enabled=false;
                b.tooltip=L"Solo lectura en el dispositivo";
            }
            buttons_.push_back(b);
        };
        add(ToolAction::Prev, bar.Common(27), ViewerBar::PreviousTip);
        add(ToolAction::Next, bar.Common(63), ViewerBar::NextTip);
        add(ToolAction::ZoomOut, bar.Middle(116), L"Alejar (-)");
        add(ToolAction::ZoomReset, bar.Middle(156,44),
            PercentGoesToActual() ? L"Ver al 100 % (1)" : L"Ajustar a la ventana (0)",
            false, std::to_wstring((int)std::lround(PhysZoom()*100)) + L"%");
        add(ToolAction::ZoomIn, bar.Middle(196), L"Acercar (+)");
        add(ToolAction::RotateLeft, bar.Middle(243), L"Rotar izquierda 90° (L)");
        add(ToolAction::RotateRight, bar.Middle(278), L"Rotar derecha 90° (R)");
        add(ToolAction::FlipH, bar.Middle(313), L"Voltear horizontal (H)", flipH_);
        add(ToolAction::CropToggle, bar.Middle(349), L"Recorte rápido (C)");
        add(ToolAction::CheckerToggle, bar.Middle(396), L"Fondo de transparencia (T)", settings_.showCheckerboard);
        add(ToolAction::InfoToggle, bar.Middle(431), L"Información (I)", settings_.showInfo);
        add(ToolAction::ThumbsToggle, bar.Common(484), L"Miniaturas (B)", multi && settings_.showThumbnails);
        add(ToolAction::Fullscreen, bar.Common(520), L"Pantalla completa (F)", fullscreen_);
        add(ToolAction::MoreOptions, bar.Common(569), L"Más opciones");
    }

    static bool PtInRectF(const D2D1_RECT_F& r, float x, float y) {
        return x >= r.left && x <= r.right && y >= r.top && y <= r.bottom;
    }

    // ---- Custom Crisp Vector Icons ----
    void DrawVectorIcon(ToolAction act, const D2D1_RECT_F& r, D2D1_COLOR_F col) {
        float cx = (r.left + r.right) * 0.5f;
        float cy = (r.top + r.bottom) * 0.5f;
        brush_->SetColor(col);
        const float sw = 1.55f;

        switch (act) {
        case ToolAction::Prev: {
            UiIcons::Prev(rt_.Get(), brush_.Get(), cx, cy, sw);
            break;
        }
        case ToolAction::Next: {
            UiIcons::Next(rt_.Get(), brush_.Get(), cx, cy, sw);
            break;
        }
        case ToolAction::ZoomOut: {
            rt_->DrawLine(D2D1::Point2F(cx - 5.0f, cy), D2D1::Point2F(cx + 5.0f, cy), brush_.Get(), sw);
            break;
        }
        case ToolAction::ZoomIn: {
            rt_->DrawLine(D2D1::Point2F(cx - 5.0f, cy), D2D1::Point2F(cx + 5.0f, cy), brush_.Get(), sw);
            rt_->DrawLine(D2D1::Point2F(cx, cy - 5.0f), D2D1::Point2F(cx, cy + 5.0f), brush_.Get(), sw);
            break;
        }
        case ToolAction::RotateLeft: {
            DrawCachedGeometry(rotLeftGeo_.Get(), cx, cy, sw);
            rt_->DrawLine(D2D1::Point2F(cx - 4.8f, cy - 2.5f), D2D1::Point2F(cx - 5.8f, cy - 6.8f), brush_.Get(), sw);
            rt_->DrawLine(D2D1::Point2F(cx - 4.8f, cy - 2.5f), D2D1::Point2F(cx - 0.5f, cy - 3.3f), brush_.Get(), sw);
            break;
        }
        case ToolAction::RotateRight: {
            DrawCachedGeometry(rotRightGeo_.Get(), cx, cy, sw);
            rt_->DrawLine(D2D1::Point2F(cx + 4.8f, cy - 2.5f), D2D1::Point2F(cx + 5.8f, cy - 6.8f), brush_.Get(), sw);
            rt_->DrawLine(D2D1::Point2F(cx + 4.8f, cy - 2.5f), D2D1::Point2F(cx + 0.5f, cy - 3.3f), brush_.Get(), sw);
            break;
        }
        case ToolAction::FlipH: {
            rt_->DrawLine(D2D1::Point2F(cx, cy - 6.5f), D2D1::Point2F(cx, cy + 6.5f), brush_.Get(), 1.2f);
            rt_->DrawLine(D2D1::Point2F(cx - 2.5f, cy - 4.5f), D2D1::Point2F(cx - 7.0f, cy + 4.5f), brush_.Get(), 1.4f);
            rt_->DrawLine(D2D1::Point2F(cx - 7.0f, cy + 4.5f), D2D1::Point2F(cx - 2.5f, cy + 4.5f), brush_.Get(), 1.4f);
            rt_->DrawLine(D2D1::Point2F(cx - 2.5f, cy + 4.5f), D2D1::Point2F(cx - 2.5f, cy - 4.5f), brush_.Get(), 1.4f);
            rt_->DrawLine(D2D1::Point2F(cx + 2.5f, cy - 4.5f), D2D1::Point2F(cx + 7.0f, cy + 4.5f), brush_.Get(), 1.4f);
            rt_->DrawLine(D2D1::Point2F(cx + 7.0f, cy + 4.5f), D2D1::Point2F(cx + 2.5f, cy + 4.5f), brush_.Get(), 1.4f);
            rt_->DrawLine(D2D1::Point2F(cx + 2.5f, cy + 4.5f), D2D1::Point2F(cx + 2.5f, cy - 4.5f), brush_.Get(), 1.4f);
            break;
        }
        case ToolAction::CropToggle: {
            rt_->DrawLine(D2D1::Point2F(cx - 4.0f, cy - 7.0f), D2D1::Point2F(cx - 4.0f, cy + 4.0f), brush_.Get(), sw);
            rt_->DrawLine(D2D1::Point2F(cx - 4.0f, cy + 4.0f), D2D1::Point2F(cx + 7.0f, cy + 4.0f), brush_.Get(), sw);
            rt_->DrawLine(D2D1::Point2F(cx - 7.0f, cy - 4.0f), D2D1::Point2F(cx + 4.0f, cy - 4.0f), brush_.Get(), sw);
            rt_->DrawLine(D2D1::Point2F(cx + 4.0f, cy - 4.0f), D2D1::Point2F(cx + 4.0f, cy + 7.0f), brush_.Get(), sw);
            break;
        }
        case ToolAction::ThumbsToggle: {
            UiIcons::Thumbs(rt_.Get(), brush_.Get(), cx, cy);
            break;
        }
        case ToolAction::CheckerToggle: {
            rt_->DrawRectangle(D2D1::RectF(cx - 6.0f, cy - 6.0f, cx + 6.0f, cy + 6.0f), brush_.Get(), 1.2f);
            rt_->FillRectangle(D2D1::RectF(cx - 6.0f, cy - 6.0f, cx, cy), brush_.Get());
            rt_->FillRectangle(D2D1::RectF(cx, cy, cx + 6.0f, cy + 6.0f), brush_.Get());
            break;
        }
        case ToolAction::InfoToggle: {
            rt_->DrawEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy), 6.5f, 6.5f), brush_.Get(), 1.35f);
            rt_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy - 2.8f), 1.0f, 1.0f), brush_.Get());
            rt_->DrawLine(D2D1::Point2F(cx, cy - 0.5f), D2D1::Point2F(cx, cy + 3.8f), brush_.Get(), 1.5f);
            break;
        }
        case ToolAction::Fullscreen: {
            UiIcons::Fullscreen(rt_.Get(), brush_.Get(), cx, cy, false, sw);
            break;
        }
        case ToolAction::OpenFile: {
            rt_->DrawLine(D2D1::Point2F(cx - 7.0f, cy - 5.0f), D2D1::Point2F(cx - 2.5f, cy - 5.0f), brush_.Get(), 1.35f);
            rt_->DrawLine(D2D1::Point2F(cx - 2.5f, cy - 5.0f), D2D1::Point2F(cx - 1.0f, cy - 3.2f), brush_.Get(), 1.35f);
            rt_->DrawLine(D2D1::Point2F(cx - 1.0f, cy - 3.2f), D2D1::Point2F(cx + 7.0f, cy - 3.2f), brush_.Get(), 1.35f);
            rt_->DrawRectangle(D2D1::RectF(cx - 7.0f, cy - 3.2f, cx + 7.0f, cy + 5.5f), brush_.Get(), 1.35f);
            break;
        }
        case ToolAction::MoreOptions: {
            ViewerBar::MoreVertical(rt_.Get(),brush_.Get(),cx,cy);
            break;
        }
        default: break;
        }
    }

    // ---- Render ----
    void Render() {
        if (thumbsPending_) DrainReadyThumbnails();
        // The player, thumbnail strip and controls have their own surfaces.
        // Opening a video doesn't need the photo canvas until we switch to one.
        if (VideoActive()) { RenderUnderVideo(); return; }
        if (!EnsureDeviceResources()) return;
        BuildButtons();

        D2D1_SIZE_F sz = rt_->GetSize();
        rt_->BeginDraw();
        rt_->SetTransform(D2D1::Matrix3x2F::Identity());
        rt_->Clear(Palette::CanvasBg());

        if (image_.frames.empty() && (loadFailed_ || devicePending_)) {
            DrawErrorState(sz);
            if (GetViewportBottomMargin() > 0) DrawThumbnailStrip(sz, GetViewportBottomMargin());
            DrawTopOverlay(sz, 1.0f, 1.0f);
            DrawToolbar();
        } else if (image_.frames.empty() && folderFiles_.empty()) {
            DrawEmptyState(rt_.Get(),sz);
            DrawTopOverlay(sz, 1.0f, 1.0f);
            // Only a visible welcome frame can request another. Opening media
            // or displaying the install/update panel stops the sequence.
            if (AnimateWelcome()) SetTimer(hwnd_,TIMER_WELCOME,33,nullptr);
        } else if (!image_.frames.empty() && !frameBitmaps_.empty()) {
            DrawImageCanvas();
            if (cropMode_) {
                DrawCropOverlay();
                DrawTopOverlay(sz, 1.0f, 1.0f);
            } else {
                if (settings_.showInfo) DrawInfoOverlay(rt_.Get(),brush_.Get());
                if (GetViewportBottomMargin() > 0) DrawThumbnailStrip(sz, GetViewportBottomMargin());
                DrawTopOverlay(sz, hudAlpha_, winBtnsAlpha_);
            }
            DrawToolbar();
        }

        DrawToast(sz);

        HRESULT hr = rt_->EndDraw();
        hoverKey_ = ComputeHoverKey(); // keep hover state in sync with what was just drawn
        if (hr == D2DERR_RECREATE_TARGET) {
            // GPU reset / driver update: rebuild everything and paint again
            ReleaseDeviceResources();
            InvalidateRect(hwnd_, nullptr, FALSE);
        } else {
            MaybeRequestFullRes();
        }
    }

    // The full-size player covers this surface. Thumbnails have their own
    // layer and must never be drawn here a second time.
    void RenderUnderVideo() {
        buttons_.clear();    // the photo toolbar and window buttons do not exist in video mode
        winButtons_.clear();
        video_->RefreshStrip();
        hoverKey_ = ComputeHoverKey();
    }

    bool VideoStripVisible() const { return !mini_.active && !(VideoActive()&&video_->IsAudio()) && StripOn() && folderFiles_.size() > 1; }

    // Auto-hiding the video controls changes only the animated height.
    bool StripOn() const { return settings_.showThumbnails; }

    void SyncThumbWorker() { thumbWorker_.SetEnabled(StripOn()); }

    void DrawErrorState(D2D1_SIZE_F sz) {
        if (!EnsureTextFormats()) return;
        D2D1_RECT_F vp = GetViewportRect();
        float cy = (vp.top + vp.bottom) * 0.5f;

        brush_->SetColor(Palette::TextPrimary());
        std::wstring title = devicePending_ ? L"Leyendo foto del dispositivo…" : L"No se puede mostrar esta imagen";
        D2D1_RECT_F titleRc = D2D1::RectF(24.0f, cy - 52.0f, sz.width - 24.0f, cy - 16.0f);
        rt_->DrawTextW(title.c_str(), (UINT32)title.size(), tfUiBold_.Get(), titleRc, brush_.Get());

        brush_->SetColor(Palette::TextMuted());
        std::wstring name = std::filesystem::path(image_.path).filename().wstring();
        D2D1_RECT_F nameRc = D2D1::RectF(24.0f, cy - 14.0f, sz.width - 24.0f, cy + 10.0f);
        rt_->DrawTextW(name.c_str(), (UINT32)name.size(), tfUi_.Get(), nameRc, brush_.Get());

        D2D1_RECT_F whyRc = D2D1::RectF(24.0f, cy + 12.0f, sz.width - 24.0f, cy + 36.0f);
        rt_->DrawTextW(loadErrorText_.c_str(), (UINT32)loadErrorText_.size(), tfUi_.Get(), whyRc, brush_.Get());
    }

    void DrawTopOverlay(D2D1_SIZE_F sz, float hudA, float winBtnsA) {
        if (hudA >= 0.02f && EnsureTextFormats()) {
            // Neutral gradient scrim: cached device brush, only its opacity changes per frame
            if (scrimBrush_) {
                scrimBrush_->SetOpacity(hudA);
                rt_->FillRectangle(D2D1::RectF(0, 0, sz.width, SCRIM_HEIGHT), scrimBrush_.Get());
            }

            // Left: filename & compact metadata
            std::wstring header = BuildTopHeaderText();
            float rightReserve = WINBTN_W * winButtons_.size() + 16.0f;
            D2D1_RECT_F titleRc = D2D1::RectF(16.0f, 0.0f, (std::max)(16.0f, sz.width - rightReserve), TOPBAR_HEIGHT);
            D2D1_COLOR_F tc = Palette::TextPrimary(); tc.a *= hudA;
            brush_->SetColor(tc);
            rt_->DrawTextW(header.c_str(), (UINT32)header.size(), tfTopTitle_.Get(), titleRc, brush_.Get());
        }

        DrawWindowButtons(rt_.Get(),brush_.Get(),hudA,winBtnsA);
    }

    void DrawWindowButtons(ID2D1RenderTarget* canvas, ID2D1SolidColorBrush* ink, float hudA, float winBtnsA) {
        const float btnA=(std::max)(hudA,winBtnsA);
        if (btnA<.02f) return;
        for (const auto& b : winButtons_) {
            const bool hov=Hovered({b.action},b.rect);
            const float x=(b.rect.left+b.rect.right)*.5f, y=(b.rect.top+b.rect.bottom)*.5f;
            auto glyph=[&](float cy) {
                switch (b.action) {
                    case ToolAction::WinMore: ViewerBar::MoreDots(canvas,ink,x,cy); break;
                    case ToolAction::WinMinimize: UiIcons::WinMinimize(canvas,ink,x,cy); break;
                    case ToolAction::WinMaximize: UiIcons::WinMaximize(canvas,ink,x,cy,IsZoomed(hwnd_)!=FALSE); break;
                    case ToolAction::WinClose: UiIcons::WinClose(canvas,ink,x,cy); break;
                    default: break;
                }
            };
            // Keep the photo visible between the controls. Only the strokes
            // get a fine shadow when the full-width header has faded away.
            if (!hov && btnA>hudA) {
                ink->SetColor(D2D1::ColorF(0x000000,.65f*(btnA-hudA)));
                glyph(y+1.f);
            }
            if (b.action==ToolAction::WinMore) {
                ViewerBar::More(canvas,ink,tfUi_.Get(),b.rect,btnA,hov,!photoMenuOpen_ && !buttonPress_.Active());
                continue;
            }
            if (hov) {
                auto fill=b.danger ? Palette::CloseHover() : Palette::Hover();
                fill.a*=btnA;
                ink->SetColor(fill);
                canvas->FillRectangle(b.rect,ink);
            }
            auto ic=hov ? Palette::PrimaryHover() : Palette::IconNormal();
            ic.a*=btnA;
            ink->SetColor(ic);
            glyph(y);
        }
    }

    // Shells may query WM_GETICON instead of falling back to the class icon.
    // Keep both sizes explicit. User32 owns the shared resource handles.
    void SetWindowIcons() {
        for (auto kind:{ICON_SMALL,ICON_BIG}) {
            const int px=GetSystemMetricsForDpi(kind==ICON_SMALL ? SM_CXSMICON : SM_CXICON,(UINT)dpi_);
            if (auto h=LoadImageW(hInst_,MAKEINTRESOURCEW(101),IMAGE_ICON,px,px,LR_SHARED))
                SendMessageW(hwnd_,WM_SETICON,kind,(LPARAM)h);
        }
    }

    // The portable iPhone bundle uses a shared column for hit testing
    // and painting. Leave the top-right window controls unobstructed.
    struct WelcomeColumn {
        bool active=false;
        float x=0,width=0,top=0,buttonHeight=0,step=0;
        float heading=0,sub=0,note=0;
        D2D1_RECT_F Button(size_t i) const {
            const float y=top+static_cast<float>(i)*step;
            return D2D1::RectF(x,y,x+width,y+buttonHeight);
        }
    };
    WelcomeColumn WelcomeActions(D2D1_SIZE_F sz) const {
        WelcomeColumn c;
        if(!welcomeBackup_ || setup_==Setup::Working || setup_==Setup::Done)return c;
        c.active=true;
        const bool compact=sz.height<354;
        const bool extra=setup_==Setup::Offer || setup_==Setup::Update || setup_==Setup::Failed;
        const bool note=setup_==Setup::Offer || setup_==Setup::Incomplete || !setupNote_.empty();
        c.width=std::min(236.f,sz.width-32.f);
        c.x=std::round((sz.width-c.width)*.5f);
        c.buttonHeight=compact?32.f:39.f;
        c.step=c.buttonHeight+(compact?6.f:9.f);
        const float header=compact?74.f:99.f;
        const float actions=c.buttonHeight+(extra?2:1)*c.step;
        const float height=header+actions+(note?(compact?44.f:56.f):0.f);
        c.heading=std::round(std::max(32.f,(sz.height-height)*.5f));
        c.sub=c.heading+(compact?39.f:54.f);
        c.top=c.heading+header;
        c.note=c.top+actions+(compact?2.f:10.f);
        return c;
    }

    // Keep the actual visible block centred. Use this same origin for
    // drawing and hit testing, including the shorter installed welcome.
    float WelcomeCenter(D2D1_SIZE_F sz) const {
        const bool note=setup_==Setup::Offer || setup_==Setup::Incomplete ||
                        (setup_==Setup::Done && offerDefaults_) || !setupNote_.empty();
        return sz.height*.5f-(note ? 32.f : 10.f);
    }

    bool AnimateWelcome() const {
        return welcomeMotion_ && !minimized_ && !updatePanel_.Active() &&
               !loadFailed_ && image_.frames.empty() && folderFiles_.empty() &&
               !VideoActive() && IsWindowVisible(hwnd_);
    }

    void DrawEmptyState(ID2D1RenderTarget* canvas,D2D1_SIZE_F sz,ULONGLONG now=ViewerBar::Milliseconds()) {
        if (!EnsureTextFormats()) return;
        Welcome::Panorama(canvas,d2dFactory_.Get(),brush_.Get(),sz,accent_,welcomeMotion_ ? now : 0);
        const float y=WelcomeCenter(sz);
        const auto stack=WelcomeActions(sz);
        const bool done = setup_ == Setup::Done;
        const std::wstring title = done ? ZENITH_TITLE L" " ZENITH_WIDE(ZENITH_VERSION) L" está instalado" : ZENITH_TITLE;
        const std::wstring sub = done ? L"Ya puedes abrirlo desde el menú Inicio."
                                      : L"Arrastra una foto, un vídeo o un audio aquí, o pulsa Ctrl+O para abrir";
        std::wstring note = setupNote_;
        if (setup_ == Setup::Offer) note = L"Puedes probarlo sin instalar.\nLa instalación lo añade a Inicio y a «Abrir con».";
        if (setup_ == Setup::Incomplete) note = L"Para instalarlo y ver vídeos, descomprime antes todo el zip.";
        if (done && offerDefaults_) note = L"Se abrirá Configuración de Windows para que lo confirmes.";

        brush_->SetColor(Palette::TextPrimary());
        const float titleTop=stack.active?stack.heading:y-64.f;
        D2D1_RECT_F titleRc = D2D1::RectF(0,titleTop,sz.width,titleTop+(stack.active && sz.height<354?40.f:50.f));
        canvas->DrawTextW(title.c_str(), (UINT32)title.size(), tfTitle_.Get(), titleRc, brush_.Get());

        brush_->SetColor(D2D1::ColorF(0xe0d9d7));
        const float subTop=stack.active?stack.sub:y-8.f;
        D2D1_RECT_F subRc = D2D1::RectF(0,subTop,sz.width,subTop+30.f);
        canvas->DrawTextW(sub.c_str(), (UINT32)sub.size(), tfUi_.Get(), subRc, brush_.Get());

        if (!note.empty()) {
            brush_->SetColor(D2D1::ColorF(0xccc4c2));
            const float w = (std::min)(sz.width - 40.0f, 420.0f);
            const float noteTop=stack.active?stack.note:y+80.f;
            D2D1_RECT_F noteRc = D2D1::RectF((sz.width-w)*.5f,noteTop,(sz.width+w)*.5f,noteTop+44.f);
            canvas->DrawTextW(note.c_str(), (UINT32)note.size(), tfUi_.Get(), noteRc, brush_.Get());
        }

        for (const auto& b : buttons_) {
            const bool hov = b.enabled && Hovered({b.action}, b.rect);
            const bool bright = b.primary && b.enabled;
            if (bright) {
                ViewerBar::Highlight(canvas,brush_.Get(),b.rect,accent_,1.f,hov,true);
                brush_->SetColor(D2D1::ColorF(accent_.accentText));
            } else {
                brush_->SetColor(hov ? Palette::Active() : Palette::Hover());
                canvas->FillRoundedRectangle(D2D1::RoundedRect(b.rect, 8.0f, 8.0f), brush_.Get());
                brush_->SetColor(b.enabled ? Palette::TextPrimary() : Palette::TextMuted());
            }
            canvas->DrawTextW(b.label.c_str(), (UINT32)b.label.size(), b.primary ? tfUiBold_.Get() : tfUi_.Get(), b.rect, brush_.Get());
        }
    }

    void DrawImageCanvas() {
        size_t fIdx = (std::min)(currentFrame_, frameBitmaps_.size() - 1);
        ID2D1Bitmap* bmp = frameBitmaps_[fIdx].Get();
        if (!bmp) return;

        D2D1_RECT_F vp = GetViewportRect();
        rt_->PushAxisAlignedClip(vp, D2D1_ANTIALIAS_MODE_ALIASED);

        D2D1_RECT_F screenImgRc{};
        GetImageScreenRect(screenImgRc);

        if (settings_.showCheckerboard && checkerBrush_) {
            rt_->FillRectangle(screenImgRc, checkerBrush_.Get());
        }

        float cx = (screenImgRc.left + screenImgRc.right) * 0.5f;
        float cy = (screenImgRc.top + screenImgRc.bottom) * 0.5f;
        D2D1_SIZE_F bmpSz = bmp->GetSize();
        int rot = ((rotationSteps_ % 4) + 4) % 4;

        // GPU bitmap may be downscaled for gigantic images: compensate so layout stays in original pixels
        float bmpScale = (bmpSz.width > 0.0f) ? (float)image_.width / bmpSz.width : 1.0f;
        float effZoom = zoom_ * bmpScale;

        D2D1::Matrix3x2F m =
            D2D1::Matrix3x2F::Translation(-bmpSz.width * 0.5f, -bmpSz.height * 0.5f) *
            D2D1::Matrix3x2F::Rotation(rot * 90.0f) *
            D2D1::Matrix3x2F::Scale(flipH_ ? -effZoom : effZoom, effZoom) *
            D2D1::Matrix3x2F::Translation(cx, cy);

        rt_->SetTransform(m);
        float physZoom = PhysZoom();
        D2D1_RECT_F dst = D2D1::RectF(0, 0, bmpSz.width, bmpSz.height);
        if (dc_) {
            // Crisp high-quality downscaling at rest; cheap linear while panning/zooming for max fluidity
            bool interacting = panning_ || zoomAnimActive_ || percentZoom_.Moving() || photoStrip_.Moving() || cropDragging_ != CropHandle::None;
            D2D1_INTERPOLATION_MODE im = D2D1_INTERPOLATION_MODE_LINEAR;
            if (physZoom >= 3.5f) im = D2D1_INTERPOLATION_MODE_NEAREST_NEIGHBOR;
            else if (!interacting && physZoom * bmpScale < 0.999f) im = D2D1_INTERPOLATION_MODE_HIGH_QUALITY_CUBIC;
            dc_->DrawBitmap(bmp, &dst, 1.0f, im, nullptr, nullptr);
        } else {
            rt_->DrawBitmap(bmp, dst, 1.0f, physZoom >= 3.5f
                ? D2D1_BITMAP_INTERPOLATION_MODE_NEAREST_NEIGHBOR : D2D1_BITMAP_INTERPOLATION_MODE_LINEAR);
        }
        rt_->SetTransform(D2D1::Matrix3x2F::Identity());

        rt_->PopAxisAlignedClip();
    }

    D2D1_RECT_F CropImgToScreen(const D2D1_RECT_F& imgCrop) const {
        D2D1_RECT_F imgScreen{};
        GetImageScreenRect(imgScreen);
        return D2D1::RectF(
            imgScreen.left + imgCrop.left * zoom_,
            imgScreen.top  + imgCrop.top  * zoom_,
            imgScreen.left + imgCrop.right * zoom_,
            imgScreen.top  + imgCrop.bottom * zoom_
        );
    }

    void DrawCropOverlay() {
        D2D1_RECT_F sel = CropImgToScreen(cropRect_);

        brush_->SetColor(Palette::CropMask());
        D2D1_SIZE_F sz = rt_->GetSize();
        rt_->FillRectangle(D2D1::RectF(0, 0, sz.width, sel.top), brush_.Get());
        rt_->FillRectangle(D2D1::RectF(0, sel.bottom, sz.width, sz.height), brush_.Get());
        rt_->FillRectangle(D2D1::RectF(0, sel.top, sel.left, sel.bottom), brush_.Get());
        rt_->FillRectangle(D2D1::RectF(sel.right, sel.top, sz.width, sel.bottom), brush_.Get());

        float sw = sel.right - sel.left;
        float sh = sel.bottom - sel.top;
        if (sw > 36.0f && sh > 36.0f) {
            brush_->SetColor(Palette::CropGrid());
            rt_->DrawLine(D2D1::Point2F(sel.left + sw / 3.0f, sel.top), D2D1::Point2F(sel.left + sw / 3.0f, sel.bottom), brush_.Get(), 1.0f);
            rt_->DrawLine(D2D1::Point2F(sel.left + 2.0f * sw / 3.0f, sel.top), D2D1::Point2F(sel.left + 2.0f * sw / 3.0f, sel.bottom), brush_.Get(), 1.0f);
            rt_->DrawLine(D2D1::Point2F(sel.left, sel.top + sh / 3.0f), D2D1::Point2F(sel.right, sel.top + sh / 3.0f), brush_.Get(), 1.0f);
            rt_->DrawLine(D2D1::Point2F(sel.left, sel.top + 2.0f * sh / 3.0f), D2D1::Point2F(sel.right, sel.top + 2.0f * sh / 3.0f), brush_.Get(), 1.0f);
        }

        brush_->SetColor(Palette::CropStroke());
        rt_->DrawRectangle(sel, brush_.Get(), 1.4f);

        const float L = (std::min)(16.0f, (std::min)(sw, sh) * 0.35f);
        const float th = 3.0f;
        rt_->DrawLine(D2D1::Point2F(sel.left - 1, sel.top), D2D1::Point2F(sel.left + L, sel.top), brush_.Get(), th);
        rt_->DrawLine(D2D1::Point2F(sel.left, sel.top - 1), D2D1::Point2F(sel.left, sel.top + L), brush_.Get(), th);
        rt_->DrawLine(D2D1::Point2F(sel.right + 1, sel.top), D2D1::Point2F(sel.right - L, sel.top), brush_.Get(), th);
        rt_->DrawLine(D2D1::Point2F(sel.right, sel.top - 1), D2D1::Point2F(sel.right, sel.top + L), brush_.Get(), th);
        rt_->DrawLine(D2D1::Point2F(sel.left - 1, sel.bottom), D2D1::Point2F(sel.left + L, sel.bottom), brush_.Get(), th);
        rt_->DrawLine(D2D1::Point2F(sel.left, sel.bottom + 1), D2D1::Point2F(sel.left, sel.bottom - L), brush_.Get(), th);
        rt_->DrawLine(D2D1::Point2F(sel.right + 1, sel.bottom), D2D1::Point2F(sel.right - L, sel.bottom), brush_.Get(), th);
        rt_->DrawLine(D2D1::Point2F(sel.right, sel.bottom + 1), D2D1::Point2F(sel.right, sel.bottom - L), brush_.Get(), th);

        float mx = (sel.left + sel.right) * 0.5f;
        float my = (sel.top + sel.bottom) * 0.5f;
        if (sw > 50.0f) {
            rt_->DrawLine(D2D1::Point2F(mx - 8, sel.top), D2D1::Point2F(mx + 8, sel.top), brush_.Get(), th);
            rt_->DrawLine(D2D1::Point2F(mx - 8, sel.bottom), D2D1::Point2F(mx + 8, sel.bottom), brush_.Get(), th);
        }
        if (sh > 50.0f) {
            rt_->DrawLine(D2D1::Point2F(sel.left, my - 8), D2D1::Point2F(sel.left, my + 8), brush_.Get(), th);
            rt_->DrawLine(D2D1::Point2F(sel.right, my - 8), D2D1::Point2F(sel.right, my + 8), brush_.Get(), th);
        }

        if (EnsureTextFormats()) {
            int cw = (std::max)(1, (int)std::lround(cropRect_.right - cropRect_.left));
            int ch = (std::max)(1, (int)std::lround(cropRect_.bottom - cropRect_.top));
            std::wstring dimTxt = std::to_wstring(cw) + L" × " + std::to_wstring(ch) + L" px";
            float bw = 112.0f, bh = 25.0f;
            float bx = sel.left;
            float by = (sel.top > 70.0f) ? (sel.top - bh - 8.0f) : (sel.top + 8.0f);
            D2D1_RECT_F badge = D2D1::RectF(bx, by, bx + bw, by + bh);
            brush_->SetColor(Palette::Surface());
            rt_->FillRoundedRectangle(D2D1::RoundedRect(badge, 6.0f, 6.0f), brush_.Get());
            brush_->SetColor(Palette::Border());
            rt_->DrawRoundedRectangle(D2D1::RoundedRect(badge, 6.0f, 6.0f), brush_.Get(), 1.0f);
            brush_->SetColor(Palette::TextPrimary());
            rt_->DrawTextW(dimTxt.c_str(), (UINT32)dimTxt.size(), tfUi_.Get(), badge, brush_.Get());
        }
    }

    void DrawToolbar() {
        float a = cropMode_ ? 1.0f : hudAlpha_;
        if (a < 0.02f || !EnsureTextFormats()) return;

        ViewerBar::Frame(rt_.Get(),brush_.Get(),toolbarRect_,a);
        const bool unified = !cropMode_ && !image_.frames.empty();
        if (unified) {
            const auto sz = GetClientDips();
            ViewerBar::Dividers(rt_.Get(), brush_.Get(),
                ViewerBar::Layout(sz.width, sz.height - GetViewportBottomMargin()), true, a);
        }

        const UiButton* hoveredBtn = nullptr;
        for (const auto& b : buttons_) {
            bool hov = b.enabled && Hovered({b.action}, b.rect);
            if (hov) hoveredBtn = &b;

            if (b.toggled) {
                ViewerBar::Highlight(rt_.Get(),brush_.Get(),b.rect,accent_,a,hov);
            } else if (b.primary) {
                D2D1_COLOR_F fill = hov ? Palette::PrimaryHover() : Palette::PrimaryFill();
                fill.a *= a;
                brush_->SetColor(fill);
                rt_->FillRoundedRectangle(D2D1::RoundedRect(b.rect, 7.0f, 7.0f), brush_.Get());
            } else if (hov) {
                D2D1_COLOR_F fill = b.danger ? Palette::DangerHover() : ViewerBar::Hover();
                fill.a *= a;
                brush_->SetColor(fill);
                rt_->FillRoundedRectangle(D2D1::RoundedRect(b.rect, 7.0f, 7.0f), brush_.Get());
            }

            if (b.isText) {
                D2D1_COLOR_F tc = b.toggled ? D2D1::ColorF(accent_.selectedText) :
                    b.primary ? Palette::PrimaryText() : Palette::TextPrimary();
                tc.a *= a;
                brush_->SetColor(tc);
                if (unified) ViewerBar::Digits(rt_.Get(),brush_.Get(),dwriteFactory_.Get(),
                    b.primary ? tfUiBold_.Get() : tfUi_.Get(),b.label,b.rect);
                else rt_->DrawTextW(b.label.c_str(), (UINT32)b.label.size(),
                    b.primary ? tfUiBold_.Get() : tfUi_.Get(), b.rect, brush_.Get());
            } else {
                D2D1_COLOR_F ic = b.enabled ? (b.toggled ? D2D1::ColorF(accent_.selectedText) : Palette::IconNormal()) : Palette::IconDisabled();
                ic.a *= a;
                DrawVectorIcon(b.action, b.rect, ic);
            }
        }

        for (size_t i = 0; !unified && i + 1 < buttons_.size(); ++i) {
            float gap = buttons_[i + 1].rect.left - buttons_[i].rect.right;
            if (gap > 8.0f) {
                float sx = (buttons_[i].rect.right + buttons_[i + 1].rect.left) * 0.5f;
                D2D1_COLOR_F sep = Palette::Border(); sep.a *= (a * 0.75f);
                brush_->SetColor(sep);
                rt_->DrawLine(D2D1::Point2F(sx, toolbarRect_.top + 11.0f),
                              D2D1::Point2F(sx, toolbarRect_.bottom - 11.0f), brush_.Get(), 1.0f);
            }
        }

        if (hoveredBtn && !hoveredBtn->tooltip.empty() && a > 0.7f) {
            float tw = (std::max)(80.0f, hoveredBtn->tooltip.size() * 6.8f + 18.0f);
            float th = 25.0f;
            float cx = (hoveredBtn->rect.left + hoveredBtn->rect.right) * 0.5f;
            D2D1_SIZE_F sz = rt_->GetSize();
            float tx = std::clamp(cx - tw * 0.5f, 8.0f, sz.width - tw - 8.0f);
            float ty = toolbarRect_.top - th - 8.0f;
            D2D1_RECT_F tr = D2D1::RectF(tx, ty, tx + tw, ty + th);
            brush_->SetColor(Palette::SurfaceSolid());
            rt_->FillRoundedRectangle(D2D1::RoundedRect(tr, 6.0f, 6.0f), brush_.Get());
            brush_->SetColor(Palette::Border());
            rt_->DrawRoundedRectangle(D2D1::RoundedRect(tr, 6.0f, 6.0f), brush_.Get(), 1.0f);
            brush_->SetColor(Palette::TextPrimary());
            rt_->DrawTextW(hoveredBtn->tooltip.c_str(), (UINT32)hoveredBtn->tooltip.size(), tfUi_.Get(), tr, brush_.Get());
        }
    }

    void DrawThumbnailStrip(D2D1_SIZE_F sz, float shown) {
        PaintThumbnails(rt_.Get(),brush_.Get(),sz,shown,0);
    }

    void PaintThumbnails(ID2D1RenderTarget* canvas, ID2D1SolidColorBrush* ink, D2D1_SIZE_F sz,
                         float shown, float parentY) {
        if (thumbCanvas_!=canvas) {
            thumbBitmaps_.clear();
            thumbCanvas_=canvas;
        }
        D2D1_RECT_F stripRc = D2D1::RectF(0.0f, sz.height - shown, sz.width, sz.height);
        ink->SetColor(Palette::StripBg());
        canvas->FillRectangle(stripRc, ink);
        ink->SetColor(Palette::BorderSubtle());
        canvas->DrawLine(D2D1::Point2F(0.0f, stripRc.top), D2D1::Point2F(sz.width, stripRc.top), ink, 1.0f);

        canvas->PushAxisAlignedClip(stripRc, D2D1_ANTIALIAS_MODE_ALIASED);

        float totalW = folderFiles_.size() * THUMB_STEP + 24.0f;
        float startOffset = (totalW < sz.width) ? (sz.width - totalW) * 0.5f + 12.0f : (12.0f - thumbScrollX_);
        float ty = stripRc.top + (STRIP_HEIGHT - THUMB_H) * 0.5f;

        size_t firstIdx = (size_t)(std::max)(0.0f, std::floor((0.0f - startOffset) / THUMB_STEP));
        size_t lastIdx = (std::min)(folderFiles_.size(), (size_t)std::ceil((sz.width - startOffset) / THUMB_STEP) + 1);

        const bool audio=VideoActive() && video_->IsAudio() && EnsureTextFormats();
        for (size_t i = firstIdx; i < lastIdx; ++i) {
            float tx = startOffset + i * THUMB_STEP;
            D2D1_RECT_F slot = D2D1::RectF(tx, ty, tx + THUMB_W, ty + THUMB_H);
            bool isSel = (i == currentIndex_);
            auto hit=slot;
            hit.top+=parentY;
            hit.bottom+=parentY;
            bool isHov = Hovered({ToolAction::Thumbnail, i}, hit);

            ink->SetColor(D2D1::ColorF(0.145f, 0.145f, 0.145f, 1.0f));
            canvas->FillRoundedRectangle(D2D1::RoundedRect(slot, 5.0f, 5.0f), ink);

            if (audio && tfUiBold_ && tfTopTitle_) {
                const auto num=std::to_wstring(i+1);
                const auto label=std::filesystem::path(folderFiles_[i]).stem().wstring();
                ink->SetColor(D2D1::ColorF(accent_.edge?0xffffff:accent_.accent));
                canvas->DrawTextW(num.c_str(),(UINT32)num.size(),tfUiBold_.Get(),
                    D2D1::RectF(tx,ty+5,slot.right,ty+28),ink);
                ink->SetColor(Palette::TextPrimary());
                canvas->DrawTextW(label.c_str(),(UINT32)label.size(),tfTopTitle_.Get(),
                    D2D1::RectF(tx+7,ty+28,slot.right-7,slot.bottom-4),ink,D2D1_DRAW_TEXT_OPTIONS_CLIP);
            }
            if (auto raw=thumbPixels_.find(i); raw!=thumbPixels_.end() && !thumbBitmaps_.contains(i)) {
                const auto& d=raw->second;
                auto props=D2D1::BitmapProperties(D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM,D2D1_ALPHA_MODE_PREMULTIPLIED));
                ComPtr<ID2D1Bitmap> bmp;
                if (SUCCEEDED(canvas->CreateBitmap(D2D1::SizeU(d.width,d.height),d.pixels.data(),d.width*4,props,&bmp)))
                    thumbBitmaps_[i]=std::move(bmp);
            }
            auto it = thumbBitmaps_.find(i);
            if (it != thumbBitmaps_.end() && it->second) {
                D2D1_SIZE_F bsz = it->second->GetSize();
                int rot = isSel ? (((rotationSteps_ % 4) + 4) % 4) : 0;
                bool fl = isSel ? flipH_ : false;
                float effW = (rot % 2 == 1) ? bsz.height : bsz.width;
                float effH = (rot % 2 == 1) ? bsz.width  : bsz.height;
                float s = (std::min)((THUMB_W - 4.0f) / effW, (THUMB_H - 4.0f) / effH);
                float opacity = isSel ? 1.0f : (isHov ? 0.92f : 0.72f);

                if (rot == 0 && !fl) {
                    float dw = bsz.width * s;
                    float dh = bsz.height * s;
                    D2D1_RECT_F dst = D2D1::RectF(
                        tx + (THUMB_W - dw) * 0.5f, ty + (THUMB_H - dh) * 0.5f,
                        tx + (THUMB_W + dw) * 0.5f, ty + (THUMB_H + dh) * 0.5f);
                    canvas->DrawBitmap(it->second.Get(), dst, opacity, D2D1_BITMAP_INTERPOLATION_MODE_LINEAR);
                } else {
                    float cx = tx + THUMB_W * 0.5f;
                    float cy = ty + THUMB_H * 0.5f;
                    D2D1::Matrix3x2F m =
                        D2D1::Matrix3x2F::Translation(-bsz.width * 0.5f, -bsz.height * 0.5f) *
                        D2D1::Matrix3x2F::Rotation(rot * 90.0f) *
                        D2D1::Matrix3x2F::Scale(fl ? -s : s, s) *
                        D2D1::Matrix3x2F::Translation(cx, cy);
                    canvas->SetTransform(m);
                    canvas->DrawBitmap(it->second.Get(), D2D1::RectF(0, 0, bsz.width, bsz.height),
                                    opacity, D2D1_BITMAP_INTERPOLATION_MODE_LINEAR);
                    canvas->SetTransform(D2D1::Matrix3x2F::Identity());
                }
            }

            if (isSel) {
                if (accent_.edge) {
                    ink->SetColor(D2D1::ColorF(0xffffff,.8f));
                    canvas->DrawRoundedRectangle(D2D1::RoundedRect(slot, 5.0f, 5.0f), ink, 4.0f);
                }
                ink->SetColor(D2D1::ColorF(accent_.accent));
                canvas->DrawRoundedRectangle(D2D1::RoundedRect(slot, 5.0f, 5.0f), ink, 2.0f);
            } else if (isHov) {
                ink->SetColor(Palette::TextMuted());
                canvas->DrawRoundedRectangle(D2D1::RoundedRect(slot, 5.0f, 5.0f), ink, 1.2f);
            } else {
                ink->SetColor(Palette::BorderSubtle());
                canvas->DrawRoundedRectangle(D2D1::RoundedRect(slot, 5.0f, 5.0f), ink, 1.0f);
            }
        }

        canvas->PopAxisAlignedClip();
    }

    void DrawInfoOverlay(ID2D1RenderTarget* canvas, ID2D1SolidColorBrush* ink) {
        if (image_.path.empty() || !EnsureTextFormats()) return;
        if (infoSections_.empty()) RefreshDetailsIfVisible();

        D2D1_SIZE_F sz = GetClientDips();
        const float panelW = InfoPanelWidth();
        if (infoLayoutWidth_ != panelW) BuildInfoLayouts();
        const float padX = 14.0f;
        const float headerH = 38.0f;
        const float labelW = 132.0f;
        const auto& measured = infoLayouts_;
        float contentH = infoContentH_;

        // On narrow windows leave space for the Más hint below the caption.
        float topY = sz.width<panelW+196.f ? 74.f : TOPBAR_HEIGHT+12.f;
        const float strip = VideoActive() ? (VideoStripVisible() ? STRIP_HEIGHT : 0.f) : GetViewportBottomMargin();
        float bottomLimit = sz.height - strip - (sz.width < 521 ? 106.f : 78.f);
        float maxPanelH = (std::max)(90.0f, bottomLimit - topY);
        float panelH = (std::min)(maxPanelH, headerH + contentH);

        infoPanelRect_ = D2D1::RectF(16.0f, topY, 16.0f + panelW, topY + panelH);
        float bodyH = panelH - headerH;
        infoMaxScrollY_ = (std::max)(0.0f, contentH - bodyH);
        infoScrollY_ = std::clamp(infoScrollY_, 0.0f, infoMaxScrollY_);

        // Subtle shadow + neutral dark card
        D2D1_RECT_F shRc = infoPanelRect_;
        shRc.top += 3.0f; shRc.bottom += 5.0f; shRc.left -= 1.0f; shRc.right += 1.0f;
        ink->SetColor(Palette::Shadow());
        canvas->FillRoundedRectangle(D2D1::RoundedRect(shRc, 12.0f, 12.0f), ink);

        ink->SetColor(Palette::Surface());
        canvas->FillRoundedRectangle(D2D1::RoundedRect(infoPanelRect_, 11.0f, 11.0f), ink);
        ink->SetColor(Palette::Border());
        canvas->DrawRoundedRectangle(D2D1::RoundedRect(infoPanelRect_, 11.0f, 11.0f), ink, 1.0f);

        // Header bar: "Información" + "Copiar" button + "×" close button
        D2D1_RECT_F titleRc = D2D1::RectF(infoPanelRect_.left + padX, infoPanelRect_.top, infoPanelRect_.right - 104.0f, infoPanelRect_.top + headerH);
        ink->SetColor(Palette::TextPrimary());
        canvas->DrawTextW(L"Información", 11, tfTopTitle_.Get(), titleRc, ink);

        infoCloseBtnRect_ = D2D1::RectF(infoPanelRect_.right - 32.0f, infoPanelRect_.top + 6.0f, infoPanelRect_.right - 8.0f, infoPanelRect_.top + headerH - 6.0f);
        infoCopyBtnRect_  = D2D1::RectF(infoCloseBtnRect_.left - 62.0f, infoPanelRect_.top + 6.0f, infoCloseBtnRect_.left - 6.0f, infoPanelRect_.top + headerH - 6.0f);

        bool copyHov = Hovered({ToolAction::InfoCopy}, infoCopyBtnRect_);
        ink->SetColor(copyHov ? Palette::Active() : Palette::Hover());
        canvas->FillRoundedRectangle(D2D1::RoundedRect(infoCopyBtnRect_, 6.0f, 6.0f), ink);
        ink->SetColor(Palette::TextPrimary());
        canvas->DrawTextW(L"Copiar", 6, tfUi_.Get(), infoCopyBtnRect_, ink);

        bool closeHov = Hovered({ToolAction::InfoClose}, infoCloseBtnRect_);
        if (closeHov) {
            ink->SetColor(Palette::Hover());
            canvas->FillRoundedRectangle(D2D1::RoundedRect(infoCloseBtnRect_, 6.0f, 6.0f), ink);
        }
        ink->SetColor(closeHov ? Palette::PrimaryHover() : Palette::IconNormal());
        UiIcons::WinClose(canvas,ink,(infoCloseBtnRect_.left+infoCloseBtnRect_.right)*.5f,
                          (infoCloseBtnRect_.top+infoCloseBtnRect_.bottom)*.5f);

        ink->SetColor(Palette::BorderSubtle());
        canvas->DrawLine(D2D1::Point2F(infoPanelRect_.left + 1.0f, infoPanelRect_.top + headerH),
                      D2D1::Point2F(infoPanelRect_.right - 1.0f, infoPanelRect_.top + headerH), ink, 1.0f);

        // Scrollable body
        D2D1_RECT_F bodyRc = D2D1::RectF(infoPanelRect_.left + 1.0f, infoPanelRect_.top + headerH + 1.0f,
                                         infoPanelRect_.right - 1.0f, infoPanelRect_.bottom - 1.0f);
        canvas->PushAxisAlignedClip(bodyRc, D2D1_ANTIALIAS_MODE_ALIASED);

        float y = bodyRc.top + 8.0f - infoScrollY_;
        for (size_t s = 0; s < measured.size(); ++s) {
            if (s > 0) {
                y += 4.0f;
                if (y >= bodyRc.top - 2.0f && y <= bodyRc.bottom + 2.0f) {
                    ink->SetColor(Palette::BorderSubtle());
                    canvas->DrawLine(D2D1::Point2F(infoPanelRect_.left + padX, y),
                                  D2D1::Point2F(infoPanelRect_.right - padX - 6.0f, y), ink, 1.0f);
                }
                y += 6.0f;
            }
            if (y + 22.0f >= bodyRc.top && y <= bodyRc.bottom) {
                ink->SetColor(Palette::TextMuted());
                D2D1_RECT_F shR = D2D1::RectF(infoPanelRect_.left + padX, y, infoPanelRect_.right - padX, y + 20.0f);
                canvas->DrawTextW(measured[s].title.c_str(), (UINT32)measured[s].title.size(), tfSectionHdr_.Get(), shR, ink);
            }
            y += 22.0f;

            for (const auto& mr : measured[s].rows) {
                if (y + mr.height >= bodyRc.top && y <= bodyRc.bottom) {
                    ink->SetColor(Palette::TextMuted());
                    D2D1_RECT_F lr = D2D1::RectF(infoPanelRect_.left + padX, y, infoPanelRect_.left + padX + labelW - 6.0f, y + mr.height);
                    canvas->DrawTextW(mr.label.c_str(), (UINT32)mr.label.size(), tfSmallLeft_.Get(), lr, ink);

                    if (mr.valLayout) {
                        ink->SetColor(Palette::TextPrimary());
                        canvas->DrawTextLayout(D2D1::Point2F(infoPanelRect_.left + padX + labelW, y), mr.valLayout.Get(), ink);
                    }
                }
                y += mr.height + 2.0f;
            }
        }

        // Sleek neutral thin scrollbar indicator when scrollable
        if (infoMaxScrollY_ > 1.0f) {
            float trackTop = bodyRc.top + 6.0f;
            float trackH = bodyH - 12.0f;
            float thumbH = (std::max)(26.0f, trackH * (bodyH / contentH));
            float thumbY = trackTop + (trackH - thumbH) * (infoScrollY_ / infoMaxScrollY_);
            D2D1_RECT_F sb = D2D1::RectF(infoPanelRect_.right - 7.0f, thumbY, infoPanelRect_.right - 3.5f, thumbY + thumbH);
            ink->SetColor(Palette::Active());
            canvas->FillRoundedRectangle(D2D1::RoundedRect(sb, 2.0f, 2.0f), ink);
        }

        canvas->PopAxisAlignedClip();
    }

    void DrawToast(D2D1_SIZE_F sz) {
        if (toastAlpha_ <= 0.01f || toastText_.empty() || !EnsureTextFormats()) return;
        float tw = (std::max)(150.0f, (std::min)(sz.width - 40.0f, toastText_.size() * 7.2f + 32.0f));
        float th = 32.0f;
        float topY = TOPBAR_HEIGHT + 10.0f;
        D2D1_RECT_F rc = D2D1::RectF((sz.width - tw) * 0.5f, topY, (sz.width + tw) * 0.5f, topY + th);
        D2D1_COLOR_F bg = Palette::Surface(); bg.a *= toastAlpha_;
        brush_->SetColor(bg);
        rt_->FillRoundedRectangle(D2D1::RoundedRect(rc, 9.0f, 9.0f), brush_.Get());
        D2D1_COLOR_F bd = Palette::Border(); bd.a *= toastAlpha_;
        brush_->SetColor(bd);
        rt_->DrawRoundedRectangle(D2D1::RoundedRect(rc, 9.0f, 9.0f), brush_.Get(), 1.0f);
        D2D1_COLOR_F tc = Palette::TextPrimary(); tc.a *= toastAlpha_;
        brush_->SetColor(tc);
        rt_->DrawTextW(toastText_.c_str(), (UINT32)toastText_.size(), tfUi_.Get(), rc, brush_.Get());
    }

    // ---- Crop Hit-Testing ----
    CropHandle HitTestCrop(float sx, float sy) const {
        D2D1_RECT_F sel = CropImgToScreen(cropRect_);
        const float tol = 10.0f;
        bool nearL = std::fabs(sx - sel.left) <= tol;
        bool nearR = std::fabs(sx - sel.right) <= tol;
        bool nearT = std::fabs(sy - sel.top) <= tol;
        bool nearB = std::fabs(sy - sel.bottom) <= tol;
        bool inX = sx >= sel.left - tol && sx <= sel.right + tol;
        bool inY = sy >= sel.top - tol && sy <= sel.bottom + tol;

        if (nearL && nearT) return CropHandle::NW;
        if (nearR && nearT) return CropHandle::NE;
        if (nearL && nearB) return CropHandle::SW;
        if (nearR && nearB) return CropHandle::SE;
        if (nearT && inX) return CropHandle::N;
        if (nearB && inX) return CropHandle::S;
        if (nearL && inY) return CropHandle::W;
        if (nearR && inY) return CropHandle::E;
        if (PtInRectF(sel, sx, sy)) return CropHandle::Move;
        return CropHandle::NewBox;
    }

    void UpdateCropCursor(float sx, float sy) {
        if (PtInRectF(toolbarRect_, sx, sy) || sy < TOPBAR_HEIGHT) {
            SetCursor(LoadCursorW(nullptr, IDC_ARROW));
            return;
        }
        CropHandle h = (cropDragging_ != CropHandle::None) ? cropDragging_ : HitTestCrop(sx, sy);
        LPCWSTR cid = IDC_CROSS;
        switch (h) {
            case CropHandle::NW: case CropHandle::SE: cid = IDC_SIZENWSE; break;
            case CropHandle::NE: case CropHandle::SW: cid = IDC_SIZENESW; break;
            case CropHandle::N:  case CropHandle::S:  cid = IDC_SIZENS;   break;
            case CropHandle::W:  case CropHandle::E:  cid = IDC_SIZEWE;   break;
            case CropHandle::Move: cid = IDC_SIZEALL; break;
            default: cid = IDC_CROSS; break;
        }
        SetCursor(LoadCursorW(nullptr, cid));
    }

    void ApplyCropDrag(float sx, float sy) {
        D2D1_RECT_F imgSc{};
        GetImageScreenRect(imgSc);
        float iw = 0, ih = 0;
        GetDisplayedImageSize(iw, ih);
        if (iw <= 0 || ih <= 0) return;

        float ix = std::clamp((sx - imgSc.left) / zoom_, 0.0f, iw);
        float iy = std::clamp((sy - imgSc.top) / zoom_, 0.0f, ih);
        const float minSz = (std::min)(16.0f, (std::min)(iw, ih));

        if (cropDragging_ == CropHandle::Move) {
            float dx = (sx - dragStartX_) / zoom_;
            float dy = (sy - dragStartY_) / zoom_;
            float w = cropStartRect_.right - cropStartRect_.left;
            float h = cropStartRect_.bottom - cropStartRect_.top;
            float nl = std::clamp(cropStartRect_.left + dx, 0.0f, iw - w);
            float nt = std::clamp(cropStartRect_.top + dy, 0.0f, ih - h);
            cropRect_ = D2D1::RectF(nl, nt, nl + w, nt + h);
            return;
        }

        if (cropDragging_ == CropHandle::NewBox) {
            float ax = std::clamp((dragStartX_ - imgSc.left) / zoom_, 0.0f, iw);
            float ay = std::clamp((dragStartY_ - imgSc.top) / zoom_, 0.0f, ih);
            float l = (std::min)(ax, ix), r = (std::max)(ax, ix);
            float t = (std::min)(ay, iy), b = (std::max)(ay, iy);
            if (cropAspect_ > 0.0f) {
                float w = r - l;
                float h = w / cropAspect_;
                if (iy < ay) t = (std::max)(0.0f, ay - h); else b = (std::min)(ih, ay + h);
                w = (b - t) * cropAspect_;
                if (ix < ax) l = (std::max)(0.0f, ax - w); else r = (std::min)(iw, ax + w);
            }
            if (r - l >= minSz && b - t >= minSz) {
                cropRect_ = D2D1::RectF(l, t, r, b);
            }
            return;
        }

        D2D1_RECT_F nr = cropStartRect_;
        if (cropDragging_ == CropHandle::NW || cropDragging_ == CropHandle::W || cropDragging_ == CropHandle::SW)
            nr.left = std::clamp(ix, 0.0f, nr.right - minSz);
        if (cropDragging_ == CropHandle::NE || cropDragging_ == CropHandle::E || cropDragging_ == CropHandle::SE)
            nr.right = std::clamp(ix, nr.left + minSz, iw);
        if (cropDragging_ == CropHandle::NW || cropDragging_ == CropHandle::N || cropDragging_ == CropHandle::NE)
            nr.top = std::clamp(iy, 0.0f, nr.bottom - minSz);
        if (cropDragging_ == CropHandle::SW || cropDragging_ == CropHandle::S || cropDragging_ == CropHandle::SE)
            nr.bottom = std::clamp(iy, nr.top + minSz, ih);

        if (cropAspect_ > 0.0f) {
            float w = nr.right - nr.left;
            float h = nr.bottom - nr.top;
            if (cropDragging_ == CropHandle::N || cropDragging_ == CropHandle::S) {
                float targetW = h * cropAspect_;
                float cx = (nr.left + nr.right) * 0.5f;
                nr.left = std::clamp(cx - targetW * 0.5f, 0.0f, iw - targetW);
                nr.right = nr.left + targetW;
            } else {
                float targetH = w / cropAspect_;
                if (cropDragging_ == CropHandle::NW || cropDragging_ == CropHandle::NE) {
                    nr.top = (std::max)(0.0f, nr.bottom - targetH);
                    float actualW = (nr.bottom - nr.top) * cropAspect_;
                    if (cropDragging_ == CropHandle::NW) nr.left = nr.right - actualW;
                    else nr.right = nr.left + actualW;
                } else {
                    nr.bottom = (std::min)(ih, nr.top + targetH);
                    float actualW = (nr.bottom - nr.top) * cropAspect_;
                    if (cropDragging_ == CropHandle::SW || cropDragging_ == CropHandle::W) nr.left = nr.right - actualW;
                    else nr.right = nr.left + actualW;
                }
            }
        }
        cropRect_ = nr;
    }

    // ---- Execute UI Action ----
#ifdef ZENITH_SMOKE_TESTS
    std::vector<ButtonTarget>* testCommands_ = nullptr;
#endif
    void ExecuteAction(ToolAction act, size_t thumbnail = 0) {
#ifdef ZENITH_SMOKE_TESTS
        if (testCommands_) { testCommands_->push_back({act, thumbnail}); return; }
#endif
        switch (act) {
            case ToolAction::WinMore:
                ShowPhotoMenu(MediaMenu::BelowButton(hwnd_,GetClientDips().width-3*WINBTN_W,WINBTN_H,dpi_),true);
                break;
            case ToolAction::WinMinimize: ShowWindow(hwnd_, SW_MINIMIZE); break;
            case ToolAction::WinMaximize:
                if (fullscreen_) ToggleFullscreen();
                else ShowWindow(hwnd_, IsZoomed(hwnd_) ? SW_RESTORE : SW_MAXIMIZE);
                break;
            case ToolAction::WinClose: PostMessageW(hwnd_, WM_CLOSE, 0, 0); break;
            case ToolAction::Prev: Navigate(-1); break;
            case ToolAction::Next: Navigate(1); break;
            case ToolAction::InfoClose: if (settings_.showInfo) ToggleInfo(); break;
            case ToolAction::InfoCopy: CopyDetailsToClipboard(); break;
            case ToolAction::CopyImage: CopyImageToClipboard(); break;
            case ToolAction::Thumbnail:
                if (thumbnail != currentIndex_ && thumbnail < folderFiles_.size()) {
                    navDir_ = thumbnail > currentIndex_ ? 1 : -1;
                    currentIndex_ = thumbnail;
                    LoadCurrentIndex();
                }
                break;
            case ToolAction::ZoomOut: {
                D2D1_RECT_F vp = GetViewportRect();
                ZoomBy(1.0f / 1.25f, (vp.left + vp.right) * 0.5f, (vp.top + vp.bottom) * 0.5f);
                break;
            }
            case ToolAction::ZoomIn: {
                D2D1_RECT_F vp = GetViewportRect();
                ZoomBy(1.25f, (vp.left + vp.right) * 0.5f, (vp.top + vp.bottom) * 0.5f);
                break;
            }
            case ToolAction::ZoomReset: TogglePercentZoom(); break;
            case ToolAction::RotateLeft: AutoPhoto(-1,false); break;
            case ToolAction::RotateRight: AutoPhoto(1,false); break;
            case ToolAction::FlipH: AutoPhoto(0,true); break;
            case ToolAction::CropToggle: if (cropMode_) ExitCropMode(); else EnterCropMode(); break;
            case ToolAction::ThumbsToggle: ToggleThumbnails(); break;
            case ToolAction::CheckerToggle: ToggleCheckerboard(); break;
            case ToolAction::InfoToggle: ToggleInfo(); break;
            case ToolAction::Fullscreen: ToggleFullscreen(); break;
            case ToolAction::MoreOptions: {
                POINT pt{}; GetCursorPos(&pt); ShowPhotoMenu(pt); break;
            }
            case ToolAction::OpenFile: OpenFileDialog(); break;
            case ToolAction::IPhoneBackup:
#ifdef ZENITH_IPHONE_PACKAGE
                if(welcomeBackup_ && !IPhoneBackup::Open())
                    ShowToast(L"No se pudo abrir Backup de iPhone. Comprueba los permisos y la versión de la aplicación.");
#endif
                break;
            case ToolAction::SetupInstall:
                Updates::Show(hwnd_,setup_==Setup::Update ? Updates::State::Upgrade : Updates::State::Install);
                break;
            case ToolAction::SetupDefaults: zenith_setup::OpenDefaultAppsSettings(hwnd_); break;
            case ToolAction::CropAspectFree: SetCropAspect(0.0f); break;
            case ToolAction::CropAspect1_1:  SetCropAspect(1.0f); break;
            case ToolAction::CropAspect16_9: SetCropAspect(16.0f / 9.0f); break;
            case ToolAction::CropAspect4_3:  SetCropAspect(4.0f / 3.0f); break;
            case ToolAction::CropSaveCopy:   ApplyCrop(false); break;
            case ToolAction::CropOverwrite:  ApplyCrop(true); break;
            case ToolAction::CropCancel:     ExitCropMode(); break;
            default: break;
        }
    }

    bool HitTestThumbStrip(float x, float y, size_t& outIdx) const {
        if (!StripOn() || cropMode_ || folderFiles_.size() <= 1) return false;
        D2D1_SIZE_F sz = GetClientDips();
        const float shown = VideoActive() ? video_->StripPixels() * 96.f / dpi_ : GetViewportBottomMargin();
        const float top = sz.height - shown + (STRIP_HEIGHT - THUMB_H) * 0.5f;
        if (x < 0 || x >= sz.width || y < top || y >= top + THUMB_H) return false;
        float totalW = folderFiles_.size() * THUMB_STEP + 24.0f;
        float startOffset = (totalW < sz.width) ? (sz.width - totalW) * 0.5f + 12.0f : (12.0f - thumbScrollX_);
        float relX = x - startOffset;
        if (relX < 0.0f) return false;
        size_t idx = (size_t)(relX / THUMB_STEP);
        float inSlot = relX - idx * THUMB_STEP;
        if (idx < folderFiles_.size() && inSlot < THUMB_W) {
            outIdx = idx;
            return true;
        }
        return false;
    }

    // ---- Window Procedure ----
    static LRESULT CALLBACK StaticWndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
        ZenithViewApp* app = nullptr;
        if (msg == WM_NCCREATE) {
            auto* cs = reinterpret_cast<CREATESTRUCTW*>(lp);
            app = reinterpret_cast<ZenithViewApp*>(cs->lpCreateParams);
            SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(app));
            app->hwnd_ = hwnd;
        } else {
            app = reinterpret_cast<ZenithViewApp*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
        }
        if (app) return app->WndProc(msg, wp, lp);
        return DefWindowProcW(hwnd, msg, wp, lp);
    }

    LRESULT WndProc(UINT msg, WPARAM wp, LPARAM lp) {
        if (updatePanel_.Prompting()) {
            if (msg==WM_CLOSE) { updatePanel_.Key(VK_ESCAPE,0); return 0; }
            if (msg==WM_APP_VIDEO_NAV) {
                // Keep the file in the question stable. Replay an end event
                // only for that same track once the question has been answered.
                if (wp==2) deferredAudioEnd_=lp;
                return 0;
            }
            if (msg==MediaOpen::Play) {
                // A progress panel may have opened since the request was
                // accepted. Dialogs::Show reposts it after the job finishes.
                if (!incomingMedia_.empty() && (confirmingDelete_ || PlayerKind()==MediaOpen::Kind::Audio))
                    updatePanel_.Key(VK_ESCAPE,0);
                return 0;
            }
            if (msg==Updates::ShowPanel) return 0;
            if (msg==WM_COMMAND && HIWORD(wp)==EN_CHANGE && updatePanel_.IsEditor((HWND)lp)) {
                updatePanel_.RefreshColor();
                return 0;
            }
            if (msg==WM_CTLCOLOREDIT && updatePanel_.IsEditor((HWND)lp)) {
                const auto dc=(HDC)wp;
                SetTextColor(dc,RGB(246,246,246));
                SetBkColor(dc,RGB(40,40,40));
                SetDCBrushColor(dc,RGB(40,40,40));
                return (LRESULT)GetStockObject(DC_BRUSH);
            }
        }
        if (updatePanel_.Active()) {
            if (msg==WM_KEYDOWN) { updatePanel_.Key(wp,lp); return 0; }
            if (msg==WM_CONTEXTMENU || msg==WM_CHAR || (msg>=WM_MOUSEFIRST && msg<=WM_MOUSELAST)) return 0;
            if (msg==WM_DROPFILES) { DragFinish((HDROP)wp); return 0; }
            if (msg==WM_CANCELMODE || msg==WM_KILLFOCUS) updatePanel_.Cancel();
        }
        switch (msg) {
        case WM_COPYDATA: {
            const auto kind=PlayerKind();
            if (kind==MediaOpen::Kind::None || !GetPropW(hwnd_,MediaOpen::Property(kind))) return FALSE;
            // A new launch must never cancel an export or take over a native
            // file dialog. A delete question can safely be dismissed.
            if (kind==MediaOpen::Kind::Video && (!IsWindowEnabled(hwnd_) ||
                (updatePanel_.Active() && !confirmingDelete_))) return FALSE;
            std::wstring path;
            if (!MediaOpen::Read((HWND)wp,(const COPYDATASTRUCT*)lp,kind,path)) return FALSE;
            // Copy before returning. Only the newest pending selection matters.
            if (incomingMedia_.empty() && !PostMessageW(hwnd_,MediaOpen::Play,0,0)) return FALSE;
            incomingMedia_=std::move(path);
            return TRUE;
        }
        case MediaOpen::Play:
            PlayIncomingMedia();
            return 0;
        case Updates::ConfirmSetup:
            if (updatePanel_.TakeSetupRequest()) StartSetup();
            return 0;
        case Updates::SetupProgress:
            updatePanel_.Progress((zenith_setup::InstallStep)wp);
            return 0;
        case Updates::AutoCheck:
            updatePanel_.Automatic(hwnd_);
            return 0;
        case WM_TIMECHANGE:
            Updates::Check(hwnd_,false);
            break;
        case WM_POWERBROADCAST:
            if (wp==PBT_APMRESUMEAUTOMATIC) Updates::Check(hwnd_,false);
            return TRUE;
        case Updates::RestartViewer: {
            std::error_code err;
            Updates::Resume resume;
            const auto path=VideoActive() ? video_->Path() : image_.path;
            if (!path.empty() && !DevicePhotos::IsDevice(path)) resume.path=std::filesystem::absolute(path,err).wstring();
            if (VideoActive()) {
                resume.seconds=video_->Position();
                resume.paused=video_->Paused();
            }
            updatePanel_.Restart(resume);
            return 0;
        }
        case Updates::ShowPanel:
            if (mini_.active) ToggleCompact();
            CancelButtonPress();
            if (!EnsureTextFormats() || !updatePanel_.Open(hwnd_,d2dFactory_.Get(),dwriteFactory_.Get(),
                                                            dpi_,accent_,(Updates::State)wp))
                ShowToast(L"No se pudo abrir el panel de actualizaciones");
            return 0;
        case WM_GETMINMAXINFO: {
            if(mini_.active) {
                auto mm=reinterpret_cast<MINMAXINFO*>(lp);
                const auto bounds=AudioMini::Window::Bounds(mini_.work,(UINT)dpi_,mini_.position);
                mm->ptMinTrackSize=mm->ptMaxTrackSize=POINT{bounds.right-bounds.left,bounds.bottom-bounds.top};
                return 0;
            }
            if (fullscreen_) break;
            auto& track=reinterpret_cast<MINMAXINFO*>(lp)->ptMinTrackSize;
            const auto minimum=ViewerBar::MinimumWindow((UINT)dpi_);
            track.x=(std::max)(track.x,minimum.cx);
            track.y=(std::max)(track.y,minimum.cy);
            return 0;
        }
        case WM_SYSCOMMAND:
            if (mini_.active && ((wp&0xfff0)==SC_MAXIMIZE || (wp&0xfff0)==SC_MOVE || (wp&0xfff0)==SC_SIZE))
                return 0;
            break;
        case WM_NCCALCSIZE: {
            if (wp == TRUE && !fullscreen_) {
                auto* params = reinterpret_cast<NCCALCSIZE_PARAMS*>(lp);
                if (IsZoomed(hwnd_)) {
                    UINT d = (UINT)dpi_;
                    int fx = GetSystemMetricsForDpi(SM_CXFRAME, d) + GetSystemMetricsForDpi(SM_CXPADDEDBORDER, d);
                    int fy = GetSystemMetricsForDpi(SM_CYFRAME, d) + GetSystemMetricsForDpi(SM_CXPADDEDBORDER, d);
                    params->rgrc[0].left   += fx;
                    params->rgrc[0].top    += fy;
                    params->rgrc[0].right  -= fx;
                    params->rgrc[0].bottom -= fy;
                }
                return 0;
            }
            break;
        }

        case WM_NCHITTEST: {
            POINT pt{ GET_X_LPARAM(lp), GET_Y_LPARAM(lp) };
            ScreenToClient(hwnd_, &pt);
            return FrameHitTest(pt);
        }

        // HTMAXBUTTON starts a non-client press. Capture normally routes its release to WM_LBUTTONUP.
        case WM_NCLBUTTONDOWN:
        case WM_NCLBUTTONDBLCLK:
            if (wp == HTMAXBUTTON) {
                buttonPress_.Begin(hwnd_, {ToolAction::WinMaximize});
                return 0;
            }
            break;

        case WM_CAPTURECHANGED:
            if (buttonPress_.Active()) KickAnim();
            buttonPress_.CaptureChanged(hwnd_);
            break;
        case WM_CANCELMODE:
        case WM_KILLFOCUS:
            CancelButtonPress();
            break;
        case WM_ACTIVATE:
            if (LOWORD(wp) == WA_INACTIVE) CancelButtonPress();
            else if (!folderFiles_.empty()) {
                if (GetPropW(hwnd_,MediaOpen::VideoProperty)) MediaOpen::TouchVideo(hwnd_);
                AppSettings latest;
                latest.showThumbnails = StripOn();
                latest.Load();
                SetThumbnails(latest.showThumbnails,false);
            }
            break;

        case WM_CREATE:
        case WM_SETTINGCHANGE:
        case WM_SHOWWINDOW:
            if(msg==WM_SETTINGCHANGE && wp==SPI_SETWORKAREA && mini_.active) mini_.Place(hwnd_,(UINT)dpi_);
            if (msg==WM_SHOWWINDOW && !wp) KillTimer(hwnd_,TIMER_WELCOME);
            else {
                SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION,0,&welcomeMotion_,0);
                if (folderFiles_.empty()) InvalidateRect(hwnd_,nullptr,FALSE);
            }
            break;
        case WM_DISPLAYCHANGE:
            GetLargestMonitorSize(previewMaxW_, previewMaxH_);
            if(mini_.active) mini_.Place(hwnd_,(UINT)dpi_);
            break;

        // Tell the shell where our self-drawn caption buttons are (Snap Layouts uses this to place its menu)
        case WM_GETTITLEBARINFOEX: {
            auto* ti = reinterpret_cast<TITLEBARINFOEX*>(lp);
            if (!ti || ti->cbSize < sizeof(TITLEBARINFOEX) || fullscreen_ || mini_.active) break;
            RECT cr{};
            GetClientRect(hwnd_, &cr);
            POINT o{ 0, 0 };
            ClientToScreen(hwnd_, &o);
            float s = dpi_ / 96.0f;
            LONG bw = (LONG)std::lround(WINBTN_W * s);
            LONG bh = (LONG)std::lround(WINBTN_H * s);
            LONG right = o.x + cr.right;
            ti->rcTitleBar = { o.x, o.y, right, o.y + (LONG)std::lround(TOPBAR_HEIGHT * s) };
            RECT rClose = { right - bw, o.y, right, o.y + bh };
            RECT rMax = { rClose.left - bw, o.y, rClose.left, o.y + bh };
            RECT rMin = { rMax.left - bw, o.y, rMax.left, o.y + bh };
            for (int i = 0; i < CCHILDREN_TITLEBAR + 1; ++i) { ti->rgstate[i] = STATE_SYSTEM_INVISIBLE; ti->rgrect[i] = RECT{}; }
            ti->rgstate[0] = 0;
            ti->rgrect[2] = rMin;   ti->rgstate[2] = 0;
            ti->rgrect[3] = rMax;   ti->rgstate[3] = 0;
            ti->rgrect[5] = rClose; ti->rgstate[5] = 0;
            return 0;
        }

        case WM_SETCURSOR:
            // Keeps crop cursors stable (default handler reset them to an arrow on every move -> flicker)
            if (cropMode_ && LOWORD(lp) == HTCLIENT) {
                UpdateCropCursor(mouseX_, mouseY_);
                return TRUE;
            }
            break;

        case WM_ERASEBKGND: {
            RECT area{};
            GetClientRect(hwnd_,&area);
            Palette::FillCanvas((HDC)wp,area);
            return 1;
        }

        case WM_PAINT: {
            PAINTSTRUCT ps{};
            BeginPaint(hwnd_, &ps);
            // Video draws into a child. Exposed parent pixels must also be
            // neutral while its children are being created or removed.
            if (VideoActive() || !rt_) Palette::FillCanvas(ps.hdc,ps.rcPaint);
            Render();
            EndPaint(hwnd_, &ps);
            return 0;
        }

        case WM_SIZE: {
            CancelButtonPress();
            if (wp == SIZE_MINIMIZED) {
                minimized_ = true;
                KillTimer(hwnd_,TIMER_WELCOME);
                KillTimer(hwnd_, TIMER_ANIM_GIF); // no GIF work while nobody can see it
                return 0;
            }
            if (minimized_) {
                minimized_ = false;
                if (image_.isAnimated && currentFrame_ < image_.frames.size()) {
                    SetTimer(hwnd_, TIMER_ANIM_GIF, image_.frames[currentFrame_].delayMs, nullptr);
                }
            }
            {
                UINT w = LOWORD(lp), h = HIWORD(lp);
                if (w > 0 && h > 0) {
                    if (rt_) rt_->Resize(D2D1::SizeU(w, h));
                    if (fitMode_) ResetViewFit();
                    else ClampPan();
                    CenterThumbStripOnCurrent();
                    RequestVisibleThumbnails();
                    if (VideoActive()) video_->Layout();
                    updatePanel_.Layout(dpi_);
                    InvalidateRect(hwnd_, nullptr, FALSE);
                }
            }
            return 0;
        }

        case WM_DPICHANGED: {
            dpi_ = (float)HIWORD(wp);
            if (rt_) rt_->SetDpi(dpi_, dpi_);
            auto* prc = reinterpret_cast<RECT*>(lp);
            const auto minimum=fullscreen_ || IsZoomed(hwnd_) ? SIZE{} : ViewerBar::MinimumWindow((UINT)dpi_);
            if (mini_.active) mini_.Place(hwnd_,(UINT)dpi_);
            else SetWindowPos(hwnd_, nullptr, prc->left, prc->top,
                (std::max)(minimum.cx,prc->right-prc->left),(std::max)(minimum.cy,prc->bottom-prc->top),
                SWP_NOZORDER | SWP_NOACTIVATE);
            if (fitMode_) ResetViewFit();
            SetWindowIcons();
            UpdateThumbDecodeSize();
            SetupThumbnailsForFolder(); // re-decode thumbnails at the new screen density
            if (VideoActive()) video_->SetDpi(dpi_);
            updatePanel_.Layout(dpi_);
            InvalidateRect(hwnd_, nullptr, FALSE);
            return 0;
        }

        case WM_APP_FULLRES_READY:
            OnFullResReady();
            return 0;

        case WM_APP_VIDEO_NAV:
            if(wp==2){
                if(VideoActive()&&video_->AudioEnded(lp))Navigate(1,true);
            }else if(wp==3){
                if(VideoActive()&&video_->IsAudio()&&size_t(lp)<folderFiles_.size()){
                    currentIndex_=size_t(lp);LoadCurrentIndex();
                }
            }else Navigate(wp ? 1 : -1);
            return 0;


        case WM_APP_SETUP_DONE:
            OnSetupDone(wp != 0);
            return 0;

        case WM_APP_SETUP_LAUNCHED:
            OnSetupLaunched(wp != 0);
            return 0;

        case WM_APP_THUMB_READY:
            thumbsPending_=true;
            if (VideoActive()) { video_->RefreshStrip(); return 0; }
            // Batch new bitmaps into the next animation frame. A paint per
            // decoded file can starve the lower-priority WM_TIMER messages.
            if (!photoStrip_.Moving()) InvalidateRect(hwnd_,nullptr,FALSE);
            return 0;

        case WM_APP_FOLDER_READY:
            OnFolderScanReady();
            return 0;

        case WM_TIMER: {
            if(wp==TIMER_AUDIO_FADE){
                const double t=double(ViewerBar::Milliseconds()-fadeStart_)/100.;
                if(!playerFade_||t>=1.)FinishPlayerFade();
                else SetLayeredWindowAttributes(hwnd_,0,BYTE(255*t*t*(3-2*t)),LWA_ALPHA);
                return 0;
            }
            if (wp==TIMER_PHOTO_SEARCH) { PollPhotoSearch(); return 0; }
            if (wp==TIMER_WELCOME) {
                KillTimer(hwnd_,TIMER_WELCOME);
                if (AnimateWelcome()) InvalidateRect(hwnd_,nullptr,FALSE);
                return 0;
            }
            if (wp==Updates::DailyTimer) { updatePanel_.Automatic(hwnd_); return 0; }
            if (wp==Updates::BackgroundTimer) {
                updatePanel_.PollBackground(hwnd_,!cropMode_ && setup_!=Setup::Working && !GetCapture() &&
                                            IsWindowEnabled(hwnd_) && !IsIconic(hwnd_));
                return 0;
            }
            if (wp == TIMER_ANIM_GIF && image_.isAnimated && !image_.frames.empty()) {
                currentFrame_ = (currentFrame_ + 1) % image_.frames.size();
                SetTimer(hwnd_, TIMER_ANIM_GIF, image_.frames[currentFrame_].delayMs, nullptr);
                InvalidateRect(hwnd_, nullptr, FALSE);
            } else if (wp == TIMER_HUD_FADE) {
                bool needRepaint = false;
                ULONGLONG now = GetTickCount64();
                // Modal loops can temporarily take over dispatch. Settle
                // any overdue motion there and keep WM_TIMER as the fallback.
                if (!VideoActive()) {
                    const auto tick=ViewerBar::Milliseconds();
                    const auto& clock=PhotoClock();
                    if (frameClock_ && (!clock.Moving() || tick-clock.start>clock.duration+24)) StopFrameClock();
                    if (!frameClock_ && AdvancePhotoFrame(tick)) needRepaint=true;
                }

                // Main HUD: visible if (crop/empty) OR (saved ShowHud is active AND cursor is inside window)
                const bool keepHud = buttonPress_.Active() && hudAlpha_ > 0.25f;
                float targetHud = (cropMode_ || image_.frames.empty() || keepHud || (settings_.showHud && mouseInsideWindow_)) ? 1.0f : 0.0f;

                // Top-right Min/Max/Close buttons: visible whenever HUD is visible OR cursor approaches top-right zone
                D2D1_SIZE_F sz = GetClientDips();
                float targetWinBtns = (targetHud > 0.5f || IsNearWindowButtons(sz) || buttonPress_.Active()) ? 1.0f : 0.0f;

                if (std::fabs(hudAlpha_ - targetHud) > 0.01f) {
                    float step = (targetHud > hudAlpha_) ? 0.25f : -0.25f;
                    hudAlpha_ = std::clamp(hudAlpha_ + step, 0.0f, 1.0f);
                    needRepaint = true;
                }

                if (std::fabs(winBtnsAlpha_ - targetWinBtns) > 0.01f) {
                    float step = (targetWinBtns > winBtnsAlpha_) ? 0.25f : -0.25f;
                    winBtnsAlpha_ = std::clamp(winBtnsAlpha_ + step, 0.0f, 1.0f);
                    needRepaint = true;
                }

                if (zoomAnimActive_) {
                    float nz = zoom_ + (zoomTarget_ - zoom_) * 0.35f;
                    if (std::fabs(nz - zoomTarget_) <= zoomTarget_ * 0.003f) {
                        nz = zoomTarget_;
                        zoomAnimActive_ = false; // final frame renders with high-quality filtering
                    }
                    ApplyZoomAt(nz, zoomAnchorX_, zoomAnchorY_);
                    needRepaint = true;
                }

                if (toastAlpha_ > 0.0f && (now - toastTicks_ > 2000)) {
                    toastAlpha_ = (std::max)(0.0f, toastAlpha_ - 0.08f);
                    needRepaint = true;
                }
                if (needRepaint) InvalidateRect(hwnd_, nullptr, FALSE);

                // Stop the timer as soon as everything has settled -> zero wakeups while idle
                bool settled = std::fabs(hudAlpha_ - targetHud) <= 0.01f &&
                               std::fabs(winBtnsAlpha_ - targetWinBtns) <= 0.01f &&
                               toastAlpha_ <= 0.0f && !zoomAnimActive_ && !percentZoom_.Moving() && !photoStrip_.Moving();
                if (settled) {
                    KillTimer(hwnd_, TIMER_HUD_FADE);
                    animTimerOn_ = false;
                }
            }
            return 0;
        }

        case WM_NCMOUSEMOVE: {
            POINT pt{ GET_X_LPARAM(lp), GET_Y_LPARAM(lp) };
            ScreenToClient(hwnd_, &pt);
            mouseX_ = pt.x * 96.0f / dpi_;
            mouseY_ = pt.y * 96.0f / dpi_;
            bool wasOutside = !mouseInsideWindow_;
            mouseInsideWindow_ = true;
            ArmMouseLeaveTracking(true);
            bool nearWin = IsNearWindowButtons(GetClientDips());
            if (wasOutside || nearWin != nearWinPrev_) KickAnim();
            nearWinPrev_ = nearWin;
            int hk = ComputeHoverKey();
            if (hk != hoverKey_ || wasOutside) {
                hoverKey_ = hk;
                InvalidateRect(hwnd_, nullptr, FALSE);
            }
            // Windows 11 opens the Snap Layouts menu from its own hover tracking of the maximize button
            if (wp == HTMAXBUTTON) return DefWindowProcW(hwnd_, msg, wp, lp);
            return 0;
        }

        case WM_NCMOUSELEAVE:
        case WM_MOUSELEAVE: {
            if (msg == WM_MOUSELEAVE) trackingClient_ = false; else trackingNc_ = false;
            CheckMouseReallyLeft();
            return 0;
        }

        case WM_MOUSEMOVE: {
            if (VideoActive()) video_->PointerActivity({GET_X_LPARAM(lp), GET_Y_LPARAM(lp)});
            mouseX_ = GET_X_LPARAM(lp) * 96.0f / dpi_;
            mouseY_ = GET_Y_LPARAM(lp) * 96.0f / dpi_;
            bool wasOutside = !mouseInsideWindow_;
            mouseInsideWindow_ = true;
            ArmMouseLeaveTracking(false);

            if (cropMode_ && cropDragging_ != CropHandle::None) {
                ApplyCropDrag(mouseX_, mouseY_);
                UpdateCropCursor(mouseX_, mouseY_);
                InvalidateRect(hwnd_, nullptr, FALSE);
                return 0;
            }
            if (panning_) {
                if (std::hypot(mouseX_ - dragStartX_, mouseY_ - dragStartY_) > 4.0f) {
                    panDragged_ = true;
                }
                panX_ = panStartX_ + (mouseX_ - dragStartX_);
                panY_ = panStartY_ + (mouseY_ - dragStartY_);
                ClampPan();
                InvalidateRect(hwnd_, nullptr, FALSE);
                return 0;
            }
            if (cropMode_) {
                UpdateCropCursor(mouseX_, mouseY_);
            }
            // Repaint ONLY when the element under the cursor changes (was: full redraw on every mouse move)
            bool nearWin = IsNearWindowButtons(GetClientDips());
            if (wasOutside || nearWin != nearWinPrev_) KickAnim();
            nearWinPrev_ = nearWin;
            int hk = ComputeHoverKey();
            if (hk != hoverKey_ || wasOutside) {
                hoverKey_ = hk;
                if (VideoActive()) video_->RefreshStrip();
                else InvalidateRect(hwnd_, nullptr, FALSE);
            }
            return 0;
        }

        case WM_CONTEXTMENU: {
            if (VideoActive() || !HasPhotoMenu()) break;
            POINT pt{GET_X_LPARAM(lp),GET_Y_LPARAM(lp)};
            RECT area{};
            GetClientRect(hwnd_,&area);
            if (pt.x==-1 && pt.y==-1) {
                pt={area.right/2,area.bottom/2};
                ClientToScreen(hwnd_,&pt);
            } else {
                POINT client=pt;
                ScreenToClient(hwnd_,&client);
                if (!PtInRect(&area,client)) break;
            }
            ShowPhotoMenu(pt);
            return 0;
        }
        case WM_LBUTTONDBLCLK:
        case WM_LBUTTONDOWN: {
            if (photoMenuDismissed_ && (LONG)((DWORD)GetMessageTime()-photoMenuDismissed_)<=0) return 0;
            mouseX_ = GET_X_LPARAM(lp) * 96.0f / dpi_;
            mouseY_ = GET_Y_LPARAM(lp) * 96.0f / dpi_;
            mouseInsideWindow_ = true;

            const auto button = ButtonAt({ GET_X_LPARAM(lp), GET_Y_LPARAM(lp) });
            if (button.action != ToolAction::None) {
                buttonPress_.Begin(hwnd_, button);
                return 0;
            }

            // Ignore clicks in the panel and between buttons, including disabled controls.
            if (OverInfoPanel(mouseX_, mouseY_) ||
                ((hudAlpha_ > 0.25f || cropMode_) && InButton(toolbarRect_, mouseX_, mouseY_)) ||
                (StripOn() && !cropMode_ && folderFiles_.size() > 1 && mouseY_ >= GetClientDips().height - STRIP_HEIGHT)) return 0;

            if (msg == WM_LBUTTONDBLCLK) {
                if (!cropMode_ && !image_.frames.empty() && mouseY_ >= TOPBAR_HEIGHT && mouseY_ < GetViewportRect().bottom) {
                    // Restore persistent ShowHud preference from before the first click of this double-click
                    settings_.showHud = hudBeforeClick_;
                    settings_.Save();
                    KickAnim();
                    ToggleFullscreen();
                }
                return 0;
            }

            // A crop or a pan starts immediately and follows the pointer.
            if (cropMode_) {
                cropDragging_ = HitTestCrop(mouseX_, mouseY_);
                dragStartX_ = mouseX_;
                dragStartY_ = mouseY_;
                cropStartRect_ = cropRect_;
                SetCapture(hwnd_);
                UpdateCropCursor(mouseX_, mouseY_);
                return 0;
            }

            // Image panning / single-click persistent HUD toggle
            if (!image_.frames.empty()) {
                CancelPercentZoom();
                hudBeforeClick_ = settings_.showHud;
                panning_ = true;
                panDragged_ = false;
                dragStartX_ = mouseX_;
                dragStartY_ = mouseY_;
                panStartX_ = panX_;
                panStartY_ = panY_;
                SetCapture(hwnd_);
            }
            return 0;
        }

        case WM_NCLBUTTONUP:
        case WM_LBUTTONUP: {
            if (buttonPress_.Active()) {
                POINT pt{ GET_X_LPARAM(lp), GET_Y_LPARAM(lp) };
                if (msg == WM_NCLBUTTONUP) ScreenToClient(hwnd_, &pt);
                const auto button = ButtonAt(pt);
                const bool click = buttonPress_.Finish(hwnd_, button);
                KickAnim();
                InvalidateRect(hwnd_, nullptr, FALSE);
                if (click) ExecuteAction(button.action, button.thumbnail);
                return 0;
            }
            if (msg == WM_NCLBUTTONUP) {
                if (wp == HTMAXBUTTON) return 0;
                break;
            }
            if (panning_) {
                panning_ = false;
                ReleaseCapture();
                // Clean single click toggles ShowHud and persists it across restarts
                if (!panDragged_ && !cropMode_ && !image_.frames.empty()) {
                    settings_.showHud = !settings_.showHud;
                    settings_.Save();
                    KickAnim();
                    InvalidateRect(hwnd_, nullptr, FALSE);
                } else if (panDragged_) {
                    InvalidateRect(hwnd_, nullptr, FALSE); // re-render with high-quality filtering after drag
                }
            }
            if (cropDragging_ != CropHandle::None) {
                cropDragging_ = CropHandle::None;
                ReleaseCapture();
            }
            return 0;
        }

        case WM_MOUSEWHEEL: {
            int delta = GET_WHEEL_DELTA_WPARAM(wp);
            POINT pt{ GET_X_LPARAM(lp), GET_Y_LPARAM(lp) };
            POINT screenPt = pt;
            ScreenToClient(hwnd_, &pt);
            float mx = pt.x * 96.0f / dpi_;
            float my = pt.y * 96.0f / dpi_;
            // Scroll details info panel when cursor is over it
            if (OverInfoPanel(mx,my)) {
                if (infoMaxScrollY_ > 0.0f) {
                    infoScrollY_ = std::clamp(infoScrollY_ - (delta / 120.0f) * 44.0f, 0.0f, infoMaxScrollY_);
                    if (VideoActive()) video_->DrawInfo();
                    else InvalidateRect(hwnd_, nullptr, FALSE);
                }
                return 0;
            }
            if (VideoActive() && !(VideoStripVisible() && my >= GetClientDips().height - STRIP_HEIGHT)) {
                video_->OnWheel(delta, screenPt); // zoom over the video, volume over its controls
                return 0;
            }

            D2D1_SIZE_F sz = GetClientDips();
            if (StripOn() && !cropMode_ && folderFiles_.size() > 1 && my >= sz.height - STRIP_HEIGHT) {
                float totalW = folderFiles_.size() * THUMB_STEP + 24.0f;
                if (totalW > sz.width) {
                    thumbScrollX_ = std::clamp(thumbScrollX_ - (delta / 120.0f) * THUMB_STEP * 2.2f, 0.0f, totalW - sz.width);
                    RequestVisibleThumbnails();
                    if (VideoActive()) video_->RefreshStrip();
                    else InvalidateRect(hwnd_, nullptr, FALSE);
                }
                return 0;
            }

            if (!cropMode_) {
                float factor = (delta > 0) ? 1.18f : (1.0f / 1.18f);
                ZoomBy(factor, mx, my);
            }
            return 0;
        }

        case WM_DROPFILES: {
            HDROP hDrop = reinterpret_cast<HDROP>(wp);
            UINT len = DragQueryFileW(hDrop, 0, nullptr, 0);
            if (len > 0) {
                std::wstring filePath(len + 1, L'\0');
                DragQueryFileW(hDrop, 0, filePath.data(), len + 1);
                filePath.resize(len);
                OpenFromUser(filePath);
            }
            DragFinish(hDrop);
            return 0;
        }

        case WM_KEYDOWN: {
            if(wp==VK_DELETE && ((lp&(1L<<30)) || GetCapture() || confirmingDelete_))return 0;
            // Holding Esc after cancelling a press must not also close the viewer.
            if (wp == VK_ESCAPE && (CancelButtonPress() || (lp & (1L << 30)))) return 0;
            if (wp==VK_ESCAPE && mini_.active) { ToggleCompact(); return 0; }
            if (wp==VK_ESCAPE && photoSearch_ && !cropMode_) { FolderCommand(MediaMenu::StopSearch); return 0; }
            bool ctrl = (GetKeyState(VK_CONTROL) & 0x8000) != 0;
            bool shift = (GetKeyState(VK_SHIFT) & 0x8000) != 0;
            if ((lp & (1L<<30)) && (wp=='L' || wp=='R' || wp=='H' || wp=='B' || (ctrl && wp=='Z'))) return 0;
            if (ctrl && wp=='Z' && !VideoActive() && !cropMode_) { UndoPhoto(); return 0; }

            if (VideoActive()) {
                if (video_->HandleKey(wp, ctrl, shift)) return 0;
                switch (wp) {
                    case VK_BACK: Navigate(-1); break;
                    case VK_HOME: if (!folderFiles_.empty()) { currentIndex_ = 0; LoadCurrentIndex(); } break;
                    case VK_END: if (!folderFiles_.empty()) { currentIndex_ = folderFiles_.size() - 1; LoadCurrentIndex(); } break;
                    case 'F': case VK_F11: case VK_RETURN: ToggleFullscreen(); break;
                    case 'B': ToggleThumbnails(); break;
                    case 'O': if (ctrl) OpenFileDialog(); break;
                    case 'E': if (ctrl) RevealInExplorer(); break;
                    case VK_DELETE: DeleteCurrentToRecycleBin(); break;
                    case VK_ESCAPE:
                        if(video_->IsAudio()&&video_->ListVisible())video_->ToggleList();
                        else if (fullscreen_) ToggleFullscreen();
                        else PostMessageW(hwnd_, WM_CLOSE, 0, 0);
                        break;
                }
                return 0;
            }

            if (cropMode_) {
                if (wp == VK_ESCAPE) { ExitCropMode(); return 0; }
                if (wp == VK_RETURN) { ApplyCrop(false); return 0; }
                return 0;
            }

            if (ctrl && !shift && wp=='P') {
                if (!(lp & (1L<<30))) PhotoCommand(MediaMenu::PrintPhoto);
                return 0;
            }
            if (const UINT cmd=MediaMenu::Shortcut(wp,ctrl)) {
                if (!image_.frames.empty()) PhotoCommand(cmd);
                return 0;
            }
            switch (wp) {
                case VK_LEFT:
                    if (ctrl) AutoPhoto(-1,false); else Navigate(-1);
                    break;
                case VK_RIGHT:
                    if (ctrl) AutoPhoto(1,false); else Navigate(1);
                    break;
                case VK_SPACE:
                case VK_NEXT:
                    Navigate(1);
                    break;
                case VK_BACK:
                case VK_PRIOR:
                    Navigate(-1);
                    break;
                case VK_HOME:
                    if (!folderFiles_.empty()) { currentIndex_ = 0; LoadCurrentIndex(); }
                    break;
                case VK_END:
                    if (!folderFiles_.empty()) { currentIndex_ = folderFiles_.size() - 1; LoadCurrentIndex(); }
                    break;
                case VK_OEM_PLUS:
                case VK_ADD: {
                    D2D1_RECT_F vp = GetViewportRect();
                    ZoomBy(1.25f, (vp.left + vp.right) * 0.5f, (vp.top + vp.bottom) * 0.5f);
                    break;
                }
                case VK_OEM_MINUS:
                case VK_SUBTRACT: {
                    D2D1_RECT_F vp = GetViewportRect();
                    ZoomBy(1.0f / 1.25f, (vp.left + vp.right) * 0.5f, (vp.top + vp.bottom) * 0.5f);
                    break;
                }
                case '0': case VK_NUMPAD0:
                    ResetViewFit(); InvalidateRect(hwnd_, nullptr, FALSE);
                    break;
                case '1': case VK_NUMPAD1:
                    SetZoom100();
                    break;
                case 'C': EnterCropMode(); break;
                case 'B': ToggleThumbnails(); break;
                case 'T': ToggleCheckerboard(); break;
                case 'F': case VK_F11: ToggleFullscreen(); break;
                case 'O': if (ctrl) OpenFileDialog(); break;
                case 'E': if (ctrl) RevealInExplorer(); break;
                case 'S':
                    if (ctrl) SaveCurrentTransform(!shift);
                    break;
                case VK_DELETE: DeleteCurrentToRecycleBin(); break;
                case VK_RETURN: // welcome screen: the bright button
                    if (image_.frames.empty() && !loadFailed_ && !buttons_.empty() && buttons_[0].enabled) ExecuteAction(buttons_[0].action);
                    break;
                case VK_ESCAPE:
                    if (fullscreen_) ToggleFullscreen();
                    else PostMessageW(hwnd_, WM_CLOSE, 0, 0);
                    break;
            }
            return 0;
        }

        case WM_CLOSE: {
            if (setup_==Setup::Working && setupThread_.joinable()) return 0;
            RememberWindow();
            CloseVideo(); // mpv's window lives inside ours: shut it down before destroying the parent
            DestroyWindow(hwnd_);
            return 0;
        }

        case WM_DESTROY:
            MediaOpen::Advertise(hwnd_,MediaOpen::Kind::None);
            StopPhotoSearch();
            KillTimer(hwnd_,TIMER_WELCOME);
            KillTimer(hwnd_,Updates::DailyTimer);
            KillTimer(hwnd_,Updates::BackgroundTimer);
            updatePanel_.Close();
            KillTimer(hwnd_, TIMER_ANIM_GIF);
            KillTimer(hwnd_, TIMER_HUD_FADE);
            PostQuitMessage(0);
            return 0;
        }
        return DefWindowProcW(hwnd_, msg, wp, lp);
    }

    HINSTANCE hInst_ = nullptr;
    HWND hwnd_ = nullptr;
    float dpi_ = 96.0f;

    AppSettings settings_;
    Edit::FileUndo photoUndo_;
    Appearance::Style accent_;
    Updates::Panel updatePanel_;
    ComPtr<ID2D1Factory> d2dFactory_;
    ComPtr<IDWriteFactory> dwriteFactory_;
    ComPtr<IWICImagingFactory> wicFactory_;
    ComPtr<ID2D1HwndRenderTarget> rt_;
    ComPtr<ID2D1SolidColorBrush> brush_;
    ComPtr<ID2D1BitmapBrush> checkerBrush_;
    ComPtr<IDWriteTextFormat> tfUi_;
    ComPtr<IDWriteTextFormat> tfUiBold_;
    ComPtr<IDWriteTextFormat> tfTopTitle_;
    ComPtr<IDWriteTextFormat> tfSmallLeft_;
    ComPtr<IDWriteTextFormat> tfSectionHdr_;
    ComPtr<IDWriteTextFormat> tfTitle_;

    // Performance helpers
    std::thread folderScanThread_;
    std::shared_ptr<PhotoFolders::Search> photoSearch_;
    bool advanceWhenReady_=false;
    bool devicePending_=false;
    std::wstring pendingPhotoRoot_,photoRoot_;
    ImagePrefetcher prefetcher_;
    FullResLoader fullRes_;
    std::unique_ptr<zenith_video::VideoMode> video_; // created the first time a video is opened
    AudioMini::Window mini_;
    bool playerFade_=false;
    ULONGLONG fadeStart_=0;
    AudioView::Queue audioQueue_;
    std::wstring incomingMedia_;
    std::optional<LPARAM> deferredAudioEnd_;
    bool confirmingDelete_=false;
    ViewerBar::StripMotion photoStrip_;
    HANDLE frameClock_=nullptr;
    bool thumbsPending_=false;
    bool fullResRequested_ = false;
    UINT previewMaxW_ = 3840;
    UINT previewMaxH_ = 2160;
    bool comInitialized_ = false;
    bool minimized_ = false;
    ButtonPress<ButtonTarget> buttonPress_;
    DWORD photoMenuDismissed_ = 0;
    bool photoMenuOpen_ = false;
    bool loadFailed_ = false;
    std::wstring loadErrorText_;
    Setup setup_ = Setup::None;     // welcome screen
    // Direct file opens skip PrepareWelcome. Keep the menu and home action in sync.
#ifdef ZENITH_IPHONE_PACKAGE
    bool welcomeBackup_ = true;
#else
    bool welcomeBackup_ = false;
#endif
    std::wstring setupNote_;
    std::wstring setupError_;       // written by setupThread_ before it posts WM_APP_SETUP_DONE
    bool offerDefaults_ = false;
    std::thread setupThread_;
    int navDir_ = 0;
    ComPtr<ID2D1DeviceContext> dc_;
    ComPtr<ID2D1LinearGradientBrush> scrimBrush_;
    ComPtr<ID2D1PathGeometry> rotLeftGeo_;
    ComPtr<ID2D1PathGeometry> rotRightGeo_;
    bool animTimerOn_ = false;
    BOOL welcomeMotion_ = TRUE;
    bool zoomAnimActive_ = false;
    ViewerBar::Motion percentZoom_;
    bool zoomToFit_=false;
    float zoomFrom_=1.f, panFromX_=0, panFromY_=0;
    float zoomTarget_ = 1.0f;
    float zoomAnchorX_ = 0.0f;
    float zoomAnchorY_ = 0.0f;
    int hoverKey_ = -1;
    bool nearWinPrev_ = false;
    bool trackingClient_ = false;
    bool trackingNc_ = false;
    std::vector<InfoSecLayout> infoLayouts_;
    float infoContentH_ = 0.0f;
    float infoLayoutWidth_ = 0.0f;

    // Folder scan async state
    std::atomic<uint64_t> folderScanGen_{ 0 };
    std::mutex folderScanMtx_;
    std::vector<std::wstring> pendingFolderFiles_;
    std::wstring pendingFolderTarget_;
    uint64_t pendingFolderGen_ = 0;

    std::vector<std::wstring> folderFiles_;
    size_t currentIndex_ = 0;
    LoadedImage image_;
    std::vector<ComPtr<ID2D1Bitmap>> frameBitmaps_;
    size_t currentFrame_ = 0;

    int rotationSteps_ = 0;
    bool flipH_ = false;
    bool fitMode_ = true;
    float zoom_ = 1.0f;
    float panX_ = 0.0f;
    float panY_ = 0.0f;
    bool panning_ = false;
    bool panDragged_ = false;
    float dragStartX_ = 0.0f;
    float dragStartY_ = 0.0f;
    float panStartX_ = 0.0f;
    float panStartY_ = 0.0f;

    bool fullscreen_ = false;
    DWORD savedStyle_ = 0;
    WINDOWPLACEMENT savedPlacement_{ sizeof(WINDOWPLACEMENT) };

    // Crop state
    bool cropMode_ = false;
    float cropAspect_ = 0.0f;
    D2D1_RECT_F cropRect_{};
    D2D1_RECT_F cropStartRect_{};
    CropHandle cropDragging_ = CropHandle::None;

    // UI & HUD
    float mouseX_ = -1000.0f;
    float mouseY_ = -1000.0f;
    bool mouseInsideWindow_ = false;
    bool hudBeforeClick_ = true;
    float hudAlpha_ = 0.0f;
    float winBtnsAlpha_ = 0.0f;
    D2D1_RECT_F toolbarRect_{};
    std::vector<UiButton> buttons_;
    std::vector<UiButton> winButtons_;

    // Toast
    std::wstring toastText_;
    float toastAlpha_ = 0.0f;
    ULONGLONG toastTicks_ = 0;

    // Details info panel
    std::vector<PropSection> infoSections_;
    D2D1_RECT_F infoPanelRect_{};
    D2D1_RECT_F infoCopyBtnRect_{};
    D2D1_RECT_F infoCloseBtnRect_{};
    float infoScrollY_ = 0.0f;
    float infoMaxScrollY_ = 0.0f;

    // Thumbnails
    ThumbnailWorker thumbWorker_;
    float thumbScrollX_ = 0.0f;
    std::unordered_map<size_t, ComPtr<ID2D1Bitmap>> thumbBitmaps_;
    std::unordered_map<size_t, ThumbnailBitmapData> thumbPixels_;
    ID2D1RenderTarget* thumbCanvas_=nullptr; // cache key, never dereferenced
    std::unordered_set<size_t> thumbLoadedSet_;
    std::list<size_t> thumbLru_;
};

Dialogs::Result Dialogs::Show(HWND owner,Prompt prompt) {
    if (owner) {
        auto app=reinterpret_cast<ZenithViewApp*>(GetWindowLongPtrW(owner,GWLP_USERDATA));
        if (!app || app->hwnd_!=owner || app->updatePanel_.Active() || !app->EnsureTextFormats()) return Cancel;
        const bool compact=app->mini_.active;
        if (compact) app->ToggleCompact();
        app->CancelButtonPress();
        const auto result=app->updatePanel_.Ask(owner,app->d2dFactory_.Get(),app->dwriteFactory_.Get(),
                                               app->dpi_,app->accent_,prompt);
        if (IsWindow(owner)) {
            if (compact && !app->mini_.active && app->VideoActive() && app->video_->IsAudio()) app->ToggleCompact();
            auto ended=std::exchange(app->deferredAudioEnd_,std::nullopt);
            if (!app->incomingMedia_.empty()) PostMessageW(owner,MediaOpen::Play,0,0);
            else if (ended) PostMessageW(owner,WM_APP_VIDEO_NAV,2,*ended);
        }
        return result;
    }

    // Uninstall and command-line setup have no existing viewer to host a card.
    ComPtr<ID2D1Factory> drawing;
    ComPtr<IDWriteFactory> write;
    if (FAILED(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED,drawing.GetAddressOf())) ||
        FAILED(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED,__uuidof(IDWriteFactory),
                                    reinterpret_cast<IUnknown**>(write.GetAddressOf())))) return Cancel;
    WNDCLASSW cls{};
    cls.hInstance=GetModuleHandleW(nullptr);
    cls.hCursor=LoadCursorW(nullptr,IDC_ARROW);
    cls.hIcon=LoadIconW(cls.hInstance,MAKEINTRESOURCEW(101));
    cls.lpszClassName=ZENITH_APP_ID L"SetupPrompt";
    cls.hbrBackground=(HBRUSH)GetStockObject(BLACK_BRUSH);
    cls.lpfnWndProc=DefWindowProcW;
    if (!RegisterClassW(&cls) && GetLastError()!=ERROR_CLASS_ALREADY_EXISTS) return Cancel;
    RECT work{};
    SystemParametersInfoW(SPI_GETWORKAREA,0,&work,0);
    const float dpi=(float)GetDpiForSystem();
    const int w=(int)std::lround(392*dpi/96),h=(int)std::lround(286*dpi/96);
    HWND host=CreateWindowExW(WS_EX_APPWINDOW,cls.lpszClassName,ZENITH_TITLE,WS_POPUP|WS_SYSMENU,
        (work.left+work.right-w)/2,(work.top+work.bottom-h)/2,w,h,nullptr,nullptr,cls.hInstance,nullptr);
    if (!host) return Cancel;
    AppSettings settings;
    settings.Load();
    Updates::Panel panel;
    const auto result=panel.Ask(host,drawing.Get(),write.Get(),dpi,Appearance::Style(settings.accentRgb),prompt,true);
    if (IsWindow(host)) DestroyWindow(host);
    return result;
}

int WINAPI wWinMain(HINSTANCE hInst, HINSTANCE, PWSTR, int) {
    // Sample before any file checks, locks or player initialization. Explorer
    // sends the same command line with either Shift key pressed.
    bool separateVideo = (GetAsyncKeyState(VK_SHIFT) & 0x8000) != 0;
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);

    std::wstring initialFile;
    Updates::Resume resume;
    bool justInstalled = false; // only right after installing: this command line must not bring the message back later
    int argc = 0;
    LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    if (argv && argc > 1) {
        // Explorer always passes a full path, so opening a photo never goes past the first comparison
        if (argv[1][0] == L'-' && argv[1][1] == L'-') {
            int exitCode = 0;
            if (zenith_setup::RunCommand(argc, argv, exitCode)) {
                LocalFree(argv);
                return exitCode;
            }
            if (_wcsicmp(argv[1],L"--reanudar")==0) {
                separateVideo=true; // the update restart owns its playback position
                resume=Updates::TakeResume();
                initialFile=resume.path;
            } else if (_wcsicmp(argv[1], L"--recien-instalado") == 0)
                justInstalled = argc > 2 && GetTickCount64() - _wcstoui64(argv[2], nullptr, 10) < 120000;
            else initialFile = argv[1];
        } else initialFile = argv[1];
    }
    if (argv) LocalFree(argv);

    ZenithViewApp app;
    {
        MediaOpen::Launch launch;
        if (launch.Forward(initialFile,nullptr,separateVideo)) return 0;
        if (!app.Init(hInst, initialFile, justInstalled,resume.seconds,resume.paused)) return 1;
    }
#if defined(ZENITH_IPHONE_PACKAGE) && !defined(ZENITH_TEST_BUILD)
    IPhoneBackup::AfterUpdate();
#endif
    return app.Run();
}
