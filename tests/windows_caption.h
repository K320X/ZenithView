#pragma once

// Use the viewer's real window procedures and a hidden parent. Only these test
// children can be minimized or maximized. No physical input or media is needed.
struct CaptionTests {
    static void Run(const fs::path& photoPath, const fs::path& clip, const fs::path& mobile) {
        for (auto file:{photoPath,clip}) {
            SetEnvironmentVariableW(L"ZENITH_REOPEN_FILE",file.c_str());
            SetEnvironmentVariableW(L"ZENITH_REOPEN_MS",L"417");
            SetEnvironmentVariableW(L"ZENITH_REOPEN_PAUSED",L"1");
            auto state=Updates::TakeResume();
            check(state.path==file.wstring() && state.paused && std::abs(state.seconds-.417)<.001 &&
                  Updates::TakeResume().path.empty(),"one-shot media restore after update");
        }
        PachiriApp app;
        const auto inst = GetModuleHandleW(nullptr);
        HWND root = CreateWindowExW(WS_EX_NOACTIVATE, L"STATIC", L"", WS_POPUP,
                                    123, 87, 1000, 660, nullptr, nullptr, inst, nullptr);
        check(root != nullptr, "hidden test parent");
        WNDCLASSW cls{};
        cls.hInstance = inst;
        cls.lpfnWndProc = PachiriApp::StaticWndProc;
        cls.lpszClassName = L"ZenithPhotoCheck";
        check(RegisterClassW(&cls), "photo class");
        HWND photo = CreateWindowExW(0, cls.lpszClassName, L"", WS_CHILD, 10, 10, 800, 500,
                                     root, nullptr, inst, &app);
        check(photo != nullptr, "photo window");
        app.winBtnsAlpha_ = 1.0f;
        app.image_.frames.emplace_back();
        app.video_ = std::make_unique<video::VideoMode>(app.MakeVideoHost());
        auto& player = *app.video_;
        player.parent_ = photo;
        cls.lpfnWndProc = video::VideoMode::OverlayProc;
        cls.lpszClassName = L"ZenithVideoCheck";
        check(RegisterClassW(&cls), "video class");
        player.topWnd_ = CreateWindowExW(0, cls.lpszClassName, L"", WS_CHILD, 0, 0, 800, 60,
                                         photo, nullptr, inst, &player);
        check(player.topWnd_ != nullptr, "video overlay");

        for (int dpi : {96, 120, 144, 192}) {
            app.dpi_ = player.dpi_ = (float)dpi;
            for (HWND h : { photo, player.topWnd_ }) {
                auto point = [&](int right, int y = 17) {
                    RECT rc{};
                    GetClientRect(photo, &rc);
                    return MAKELPARAM(rc.right - MulDiv(right, dpi, 96), MulDiv(y, dpi, 96));
                };
                auto screen = [&](LPARAM xy) {
                    POINT pt{ GET_X_LPARAM(xy), GET_Y_LPARAM(xy) };
                    ClientToScreen(h, &pt);
                    return MAKELPARAM(pt.x, pt.y);
                };
                auto closed = [&]() {
                    MSG msg{};
                    return PeekMessageW(&msg, photo, WM_CLOSE, WM_CLOSE, PM_REMOVE) != FALSE;
                };
                auto down = [&](int right, bool dbl = false) {
                    app.BuildWindowButtons(app.GetClientDips());
                    const auto xy = point(right);
                    if (h == photo && right == 66) {
                        check(SendMessageW(h, WM_NCHITTEST, 0, screen(xy)) == HTMAXBUTTON, "Snap hit test");
                        SendMessageW(h, dbl ? WM_NCLBUTTONDBLCLK : WM_NCLBUTTONDOWN, HTMAXBUTTON, screen(xy));
                    } else {
                        SendMessageW(h, dbl ? WM_LBUTTONDBLCLK : WM_LBUTTONDOWN, MK_LBUTTON, xy);
                    }
                    check(GetCapture() == h && !closed(), "capture on down without closing");
                };
                auto idle = [&]() {
                    check(!IsZoomed(photo) && !IsIconic(photo) && !closed(), "no unintended command");
                    check(!GetCapture() && !app.buttonPress_.Active() && !player.buttonPress_.Active(),
                          "clear press and release capture");
                };
                std::vector<std::wstring> menus;
                bool anchored=false;
                MediaMenu::testSelection=[&](HMENU menu,POINT pt,bool fromButton) -> UINT {
                    ScreenToClient(photo,&pt);
                    RECT area{};
                    GetClientRect(photo,&area);
                    if (fromButton) anchored=pt.x==area.right-MulDiv(132,dpi,96) && pt.y==MulDiv(38,dpi,96);
                    std::wstring snapshot;
                    for (int i=0;i<GetMenuItemCount(menu);++i) {
                        wchar_t label[128]{};
                        GetMenuStringW(menu,i,label,128,MF_BYPOSITION);
                        snapshot+=std::to_wstring(GetMenuItemID(menu,i))+L"/"+label+L"/"+
                                  std::to_wstring(GetMenuState(menu,i,MF_BYPOSITION))+L"\n";
                    }
                    menus.push_back(snapshot);
                    return 0;
                };
                for (int button : { 22, 66, 110, 154 }) {
                    for (auto off : { point(22, 100), point(-1), point(button, -1), point(button == 22 ? 66 : 22) }) {
                        down(button);
                        SendMessageW(h, WM_LBUTTONUP, 0, off);
                        idle();
                    }
                    down(button, true);
                    SendMessageW(h, WM_CANCELMODE, 0, 0);
                    SendMessageW(h, WM_LBUTTONUP, 0, point(button));
                    idle();
                    down(button);
                    SendMessageW(photo, WM_KEYDOWN, VK_ESCAPE, 0);
                    SendMessageW(photo, WM_KEYDOWN, VK_ESCAPE, 1L << 30);
                    SendMessageW(h, WM_LBUTTONUP, 0, point(button));
                    idle();
                    down(button);
                    SendMessageW(photo, WM_ACTIVATE, WA_INACTIVE, 0);
                    SendMessageW(h, WM_LBUTTONUP, 0, point(button));
                    idle();
                    down(button);
                    SetCapture(root);
                    check(GetCapture() == root, "preserve new capture owner");
                    ReleaseCapture();
                    idle();
                    SendMessageW(h, WM_LBUTTONUP, 0, point(button));
                    idle();
                }
                check(SendMessageW(photo,WM_NCHITTEST,0,screen(point(154)))==HTCLIENT,"More is not a drag handle");
                SendMessageW(h,WM_MOUSEMOVE,0,point(154));
                down(154);
                check(menus.empty(),"More does not open on hover, down or cancelled press");
                SendMessageW(h,WM_LBUTTONUP,0,point(154));
                check(menus.size()==1 && anchored,"More opens below its button on release");
                idle();
                app.photoMenuDismissed_=player.menuDismissTick_=0;
                SendMessageW(h,WM_RBUTTONDOWN,MK_RBUTTON,point(236,120));
                SendMessageW(h,WM_RBUTTONUP,0,point(236,120));
                check(menus.size()==2 && !menus[0].empty() && menus[0]==menus[1],"More and right click share all commands");
                MediaMenu::testSelection=nullptr;
                app.photoMenuDismissed_=player.menuDismissTick_=0;
                down(22);
                SendMessageW(h, WM_MOUSEMOVE, MK_LBUTTON, point(22, 110));
                SendMessageW(h, WM_MOUSEMOVE, MK_LBUTTON, point(22));
                SendMessageW(h, WM_LBUTTONUP, 0, point(22));
                check(closed(), "close once on release after re-entry");
                idle();
                down(66);
                check(!IsZoomed(photo), "wait before maximizing");
                SendMessageW(h, WM_LBUTTONUP, 0, point(66));
                check(IsZoomed(photo), "maximize on release");
                down(66);
                SendMessageW(h, WM_LBUTTONUP, 0, point(22));
                check(IsZoomed(photo) && !closed(), "cancel restore over close");
                down(66);
                check(IsZoomed(photo), "wait before restoring");
                if (h == photo) SendMessageW(h, WM_NCLBUTTONUP, HTMAXBUTTON, screen(point(66)));
                else SendMessageW(h, WM_LBUTTONUP, 0, point(66));
                idle();
                down(110);
                check(!IsIconic(photo), "wait before minimizing");
                SendMessageW(h, WM_LBUTTONUP, 0, point(110));
                check(IsIconic(photo), "minimize on release");
                ShowWindow(photo, SW_RESTORE);
                idle();
                check(!IsWindowVisible(photo), "test must stay hidden");
                std::cout << "OK: " << (h == photo ? "photo" : "video") << " caption and same More/context menu at " << dpi << " dpi\n";
            }
        }
        DestroyWindow(player.topWnd_);
        player.topWnd_ = nullptr;
        player.bottomWnd_ = CreateWindowExW(0, cls.lpszClassName, L"", WS_CHILD, 0, 0, 800, 122,
                                            photo, nullptr, inst, &player);
        check(player.bottomWnd_ != nullptr, "video controls");
        app.folderFiles_ = {L"alpha.jpg", L"beta.mp4", L"gamma.jpg"};
        app.settings_.showInfo = false;
        app.settings_.showThumbnails = true;
        app.hudAlpha_ = 1;
        player.hudAlpha_ = 1;
        player.hudMotion_.Reset(1);
        player.tracks_ = {{1, "audio"}, {2, "audio"}};
        for (int dpi : {96, 120, 144, 192}) {
            app.dpi_ = player.dpi_ = (float)dpi;
            const int w = player.Px(900), h = player.Px(540), bar = player.Px(player.kBotH);
            MoveWindow(photo, 10, 10, w, h, FALSE);
            MoveWindow(player.bottomWnd_, 0, h - bar, w, bar, FALSE);
            Photo(app);
            Video(player);
            Alignment(app,player);
            PercentZoomChecks(app,player);
            std::cout << "OK: percentage zoom (fit 23%, 12%, 50%, 100%), photo, crop, thumbnails and video controls at " << dpi << " dpi\n";
        }
        ColorChecks(app,player);
        MotionChecks();
        Overlay(app,player);
        PhotoMenu(app,photoPath);
        Playback(app,player,clip,mobile);
        SharedStrip(app,player,photoPath,clip);
        app.video_.reset();
        DestroyWindow(root);
    }

    template<class T>
    static void Gesture(HWND h, LPARAM xy, LPARAM wrong, T expected, std::vector<T>& actions) {
        auto press = [&](UINT msg = WM_LBUTTONDOWN) {
            SendMessageW(h, msg, MK_LBUTTON, xy);
            check(GetCapture() == h && actions.empty(), "button must wait for release");
        };
        auto cancelled = [&](LPARAM up) {
            SendMessageW(h, WM_LBUTTONUP, 0, up);
            check(!GetCapture() && actions.empty(), "release outside or cancelled click");
        };
        press();
        cancelled(MAKELPARAM(-20, -20));
        press();
        cancelled(wrong);
        press();
        SendMessageW(h, WM_CANCELMODE, 0, 0);
        cancelled(xy);
        press(WM_LBUTTONDBLCLK);
        SendMessageW(h, WM_MOUSEMOVE, MK_LBUTTON, wrong);
        SendMessageW(h, WM_MOUSEMOVE, MK_LBUTTON, xy);
        SendMessageW(h, WM_LBUTTONUP, 0, xy);
        SendMessageW(h, WM_LBUTTONUP, 0, xy);
        check(!GetCapture() && actions.size() == 1 && actions.front() == expected, "one matching action on release");
        actions.clear();
    }

    static LPARAM Center(D2D1_RECT_F r, float dpi) {
        return MAKELPARAM(std::lround((r.left + r.right) * dpi / 192), std::lround((r.top + r.bottom) * dpi / 192));
    }

    static void Photo(PachiriApp& app) {
        // Record commands at dispatch so tests never open dialogs or delete, install or overwrite files.
        std::vector<ButtonTarget> actions;
        app.testCommands_ = &actions;
        auto xy = [&](D2D1_RECT_F r) { return Center(r, app.dpi_); };
        auto toolbar = [&]() {
            app.BuildButtons();
            for (const auto& b : app.buttons_) {
                if (!b.enabled) continue;
                const auto& other = &b == &app.buttons_.front() ? app.buttons_.back() : app.buttons_.front();
                Gesture(app.hwnd_, xy(b.rect), xy(other.rect), ButtonTarget{b.action}, actions);
            }
        };
        app.flipH_ = true;
        toolbar();
        app.flipH_ = false;
        const auto viewport=app.GetViewportRect();
        for (float x : {32.f,app.GetClientDips().width-32.f}) {
            app.mouseX_=x;
            app.mouseY_=(viewport.top+viewport.bottom)*.5f;
            check(app.ButtonAt({app.video_->Px(x),app.video_->Px(app.mouseY_)}).action==ToolAction::None &&
                  app.ComputeHoverKey()==0,"no hidden navigation or hover targets at photo edges");
        }
        for (auto action : {ToolAction::Prev,ToolAction::Next})
            check(std::any_of(app.buttons_.begin(),app.buttons_.end(),[&](const auto& b){return b.action==action && b.enabled;}),
                  "bottom navigation remains available");
        const int cx = app.video_->Px(450), cy = app.video_->Px(540 - STRIP_HEIGHT / 2);
        Gesture(app.hwnd_, MAKELPARAM(cx, cy), MAKELPARAM(cx + app.video_->Px(THUMB_STEP), cy),
                ButtonTarget{ToolAction::Thumbnail, 1}, actions);
        check(app.ButtonAt({cx, app.video_->Px(539)}).action == ToolAction::None, "thumbnail bottom padding");
        app.settings_.showInfo = true;
        app.infoPanelRect_ = {200, 80, 600, 260};
        app.infoCloseBtnRect_ = {550, 90, 585, 120};
        app.infoCopyBtnRect_ = {500, 90, 540, 120};
        Gesture(app.hwnd_, xy(app.infoCloseBtnRect_), xy(app.infoCopyBtnRect_), ButtonTarget{ToolAction::InfoClose}, actions);
        Gesture(app.hwnd_, xy(app.infoCopyBtnRect_), xy(app.infoCloseBtnRect_), ButtonTarget{ToolAction::InfoCopy}, actions);
        app.settings_.showInfo = false;
        app.cropMode_ = true;
        toolbar();
        app.cropMode_ = false;
        app.image_.frames.clear();
        app.setup_ = PachiriApp::Setup::Offer;
        check(!app.AnimateWelcome(),"hidden welcome does not run an animation timer");
        check(Welcome::Twinkle(0,0,.5f)<.01f && Welcome::Twinkle(725,0,.5f)>.99f &&
              Welcome::Twinkle(0,0,4.5f)>.31f && Welcome::Twinkle(725,0,4.5f)<.69f,
              "welcome twinkle retains the small star pulse and softens large stars");
        toolbar();
        app.setup_ = PachiriApp::Setup::Working;
        app.BuildButtons();
        const auto disabled = xy(app.buttons_.front().rect);
        SendMessageW(app.hwnd_, WM_LBUTTONDOWN, MK_LBUTTON, disabled);
        SendMessageW(app.hwnd_, WM_LBUTTONUP, 0, disabled);
        check(!GetCapture() && actions.empty(), "disabled button");
        app.setup_ = PachiriApp::Setup::None;
        app.image_.frames.emplace_back();
        app.testCommands_ = nullptr;
        app.BuildButtons();
    }

    using Player = video::VideoMode;

    static LPARAM Control(Player& p, Player::Item id) {
        for (const auto& it : p.BottomItems()) if (it.id == id) return Center(it.r, p.dpi_);
        throw std::runtime_error("missing video button");
    }

    static void Video(Player& p) {
        std::vector<Player::Item> actions;
        p.testCommands_ = &actions;
        for (auto id : {Player::ItemPrev, Player::ItemPlay, Player::ItemNext, Player::ItemVolume, Player::ItemSubs,
                        Player::ItemAudio, Player::ItemSpeed, Player::ItemFullscreen, Player::ItemThumbs, Player::ItemDelete}) {
            const auto other = id == Player::ItemPlay ? Player::ItemVolume : Player::ItemPlay;
            Gesture(p.bottomWnd_, Control(p, id), Control(p, other), id, actions);
        }
        p.speedMenu_ = true;
        for (auto id : {Player::ItemRate0,Player::ItemRate1,Player::ItemRate2,Player::ItemRate3,Player::ItemRate4})
            Gesture(p.bottomWnd_,Control(p,id),Control(p,Player::ItemPlay),id,actions);
        p.speedMenu_ = false;
        p.testCommands_ = nullptr;
    }

    static void PercentZoomChecks(PachiriApp& app, Player& p) {
        const auto w=app.image_.width, h=app.image_.height;
        app.image_.width=UINT(std::lround(p.Px(900)/.23));
        app.image_.height=app.image_.width/2;
        app.hudAlpha_=1;
        app.ResetViewFit();
        const float fit=app.zoom_, actual=app.OneToOneZoom();
        check(std::lround(app.PhysZoom()*100)==23,"test image fits at 23 percent");
        auto press=[&](bool toFit) {
            app.BuildButtons();
            auto b=std::find_if(app.buttons_.begin(),app.buttons_.end(),
                [](const UiButton& b) { return b.action==ToolAction::ZoomReset; });
            check(b!=app.buttons_.end() && b->tooltip==std::wstring(toFit ? L"Ajustar a la ventana (0)" : L"Ver al 100 % (1)"),
                  "percentage hint matches destination");
            auto xy=Center(b->rect,app.dpi_);
            SendMessageW(app.hwnd_,WM_LBUTTONDOWN,MK_LBUTTON,xy);
            check(!app.percentZoom_.Moving(),"percentage waits for release");
            SendMessageW(app.hwnd_,WM_LBUTTONUP,0,xy);
        };
        auto transition=[&](bool toFit) {
            const float target=toFit ? fit : actual;
            float previous=app.zoom_, step=std::fabs(target-previous);
            press(toFit);
            const auto start=app.percentZoom_.start;
            check(app.percentZoom_.duration==180 && app.zoom_==previous,"no initial snap");
            for(int i=1;i<=12;++i) {
                check(app.AdvancePhotoFrame(start+i*15),"advance percent zoom");
                float delta=std::fabs(app.zoom_-previous);
                check(delta<=step+1e-6f && (target-app.zoom_)*(target-previous)>=0 &&
                      std::fabs(target-app.zoom_)<std::fabs(target-previous),"zoom eases to target");
                previous=app.zoom_;
                step=delta;
            }
            app.StopFrameClock();
            check(!app.percentZoom_.Moving() && app.zoom_==target && app.fitMode_==toFit &&
                  app.panX_==0 && app.panY_==0,"centred final scale");
        };
        transition(false);
        transition(true);
        for(float scale : {.12f,.5f,.231f}) {
            app.fitMode_=false;
            app.zoom_=scale*actual;
            if (scale==.5f) { app.panX_=45; app.panY_=-30; }
            transition(true);
        }
        app.fitMode_=false; // manually zoomed to exactly the fitted scale
        press(false);
        app.AdvancePhotoFrame(app.percentZoom_.start+55);
        app.ZoomBy(1.25f,130,140);
        check(!app.percentZoom_.Moving() && app.zoomAnimActive_ && !app.frameClock_,"wheel takes over");
        app.image_.width=app.image_.height=64;
        app.ResetViewFit();
        press(true);
        check(!app.percentZoom_.Moving() && app.fitMode_ && app.zoom_==actual,"small photo already at 100%");
        app.image_.width=w;
        app.image_.height=h;
        app.ResetViewFit();
        app.BuildButtons();
    }

    static void Alignment(PachiriApp& app, Player& p) {
        for (auto [act,id] : {std::pair{ToolAction::Prev, Player::ItemPrev}, {ToolAction::Next, Player::ItemNext},
                {ToolAction::InfoToggle, Player::ItemSpeed}, {ToolAction::ThumbsToggle, Player::ItemThumbs},
                {ToolAction::Fullscreen, Player::ItemFullscreen}, {ToolAction::Delete, Player::ItemDelete}}) {
            auto b = std::find_if(app.buttons_.begin(),app.buttons_.end(),[&](const UiButton& v){return v.action==act;});
            check(b!=app.buttons_.end(), "missing common photo control");
            if (act==ToolAction::Prev || act==ToolAction::Next) {
                const wchar_t* expected=act==ToolAction::Prev ? L"Archivo anterior (Re Pág)" : L"Archivo siguiente (Av Pág)";
                const auto items=p.BottomItems();
                auto v=std::find_if(items.begin(),items.end(),[&](const auto& item){return item.id==id;});
                check(b->tooltip==std::wstring(expected) && v!=items.end() && !wcscmp(v->tip,expected),
                      "same page key hint in both modes");
            }
            auto fromPhoto = Center(b->rect,p.dpi_), fromVideo = Control(p,id);
            check(GET_X_LPARAM(fromPhoto)==GET_X_LPARAM(fromVideo), "horizontal alignment");
            const int baseline = p.Px(540-STRIP_HEIGHT)-p.Px(p.kBotH);
            check(std::abs(GET_Y_LPARAM(fromPhoto)-baseline-GET_Y_LPARAM(fromVideo))<=1, "vertical alignment");
        }
        check(app.toolbarRect_.bottom-app.toolbarRect_.top==38, "compact toolbar");
        for (int w : {320,480,520,600,900}) {
            ViewerBar::Layout l((float)w,300);
            check(l.box.left>=0 && l.box.right<=w && l.Middle(431).right <= l.box.right, "narrow bar fits");
        }
    }

    static void ColorChecks(PachiriApp& app, Player& p) {
        using namespace Appearance;
        auto parse=[](const wchar_t* s) { return Parse(std::wstring_view(s)); };
        check(parse(L"  #abc ")==0xaabbcc && parse(L"Ff4017")==0xff4017 && parse(L"#000000")==0,
              "paste shorthand, mixed case or black");
        check(!parse(L"#") && !parse(L"0xff00ff") && !parse(L"#ff00ff80") && !parse(L"12345g"),"reject malformed hex");
        check(Ink(0xfff2d6)==0 && Ink(0x030403)==0xffffff && Ink(0xff4017)==0,"automatic foreground");
        for (unsigned r=0;r<256;r+=17) for (unsigned g=0;g<256;g+=17) for (unsigned b=0;b<256;b+=17) {
            Style s((r<<16)|(g<<8)|b);
            check(Contrast(s.accent,s.accentText)>=4.5 && Contrast(s.selected,s.selectedText)>=4.5,
                  "contrast on solid and selected buttons");
            check(s.selectedText==s.accent || s.selected==s.accent,"preserve the chosen RGB");
        }
        Picker model{Sky};
        HWND dlg=CreateDialogParamW(GetModuleHandleW(nullptr),MAKEINTRESOURCEW(IDD_ACCENT),
                                    app.hwnd_,Picker::Proc,(LPARAM)&model);
        check(dlg && !IsWindowVisible(dlg) && IsWindowEnabled(GetDlgItem(dlg,IDOK)),"native hex dialog");
        SetDlgItemTextW(dlg,IDC_HEX,L"bad input");
        check(!model.valid && !IsWindowEnabled(GetDlgItem(dlg,IDOK)),"disable invalid hex");
        SetDlgItemTextW(dlg,IDC_HEX,L"#ff4017");
        check(model.valid && model.rgb==0xff4017 && IsWindowEnabled(GetDlgItem(dlg,IDOK)),"live hex preview");
        DestroyWindow(dlg);
        check(app.settings_.accentRgb==ZenithOrange,"editing the preview has no side effects");
        app.PhotoCommand(MediaMenu::ColorBase+1);
        check(app.settings_.accentRgb==Sky && p.AccentStyle().accent==Sky,"sky blue remains available");
        app.PhotoCommand(MediaMenu::ColorBase+2);
        AppSettings stored;
        stored.Load();
        check(stored.accentRgb==Presets[2].rgb && p.AccentStyle().accent==stored.accentRgb,"shared persistent accent");
        Swatches dots;
        auto menu=app.BuildPhotoMenu(&dots);
        const auto sub=GetSubMenu(menu,7);
        check(sub && (GetMenuState(sub,MediaMenu::ColorBase+2,MF_BYCOMMAND)&MF_CHECKED) && dots.items[2],
              "checked preset with a color sample");
        DestroyMenu(menu);
        app.PhotoCommand(MediaMenu::ColorBase);
        stored.Load();
        check(stored.accentRgb==ZenithOrange && p.AccentStyle().accent==ZenithOrange,"restore default in both modes");
        std::cout << "OK: native hexadecimal dialog, shared accents and contrast on 4096 colors\n";
    }

    static void MotionChecks() {
        for (float end : {0.f,1.f}) {
            ViewerBar::StripMotion m;
            m.Reset(1-end);
            m.Aim(end,1000);
            float previousStep = 1.f;
            for (int i=1;i<=12;++i) {
                const float before = m.value;
                m.Tick(1000+i*15);
                const float step = std::abs(m.value-before);
                if (end==1 && i==1) check(step<.17f,"gentle first opening step");
                check(step>0 && step<previousStep && m.value>=0 && m.value<=1, "strip deceleration without overshoot");
                previousStep = step;
            }
            check(!m.Moving() && m.value==end, "strip settles in 180ms");
            m.Aim(1-end,1200);
            m.Tick(1260);
            float halfway = m.value;
            m.Aim(end,1260);
            check(m.value==halfway && halfway>0 && halfway<1, "reversal continuity");
            m.Tick(1440);
            check(m.value==end, "reversal completes");
        }
        std::cout << "OK: thumbnail ease-out in both directions, 180ms and reversal\n";
    }

    static BYTE InputAlpha(Player& p) {
        BYTE alpha=0;
        DWORD flags=0;
        check(GetLayeredWindowAttributes(p.inputWnd_,nullptr,&alpha,&flags) && (flags&LWA_ALPHA),
              "get opacity of the video input layer");
        return alpha;
    }

    static void CanvasChecks(PachiriApp& app,Player& p) {
        constexpr auto gray=RGB(20,20,20);
        auto color=Palette::CanvasBg();
        check(color.r==20.f/255 && color.g==color.r && color.b==color.r && color.a==1.f,"exact photo canvas");
        HDC dc=CreateCompatibleDC(nullptr);
        BITMAPINFO dib{};
        dib.bmiHeader.biSize=sizeof(BITMAPINFOHEADER);
        dib.bmiHeader.biWidth=32;
        dib.bmiHeader.biHeight=-32;
        dib.bmiHeader.biPlanes=1;
        dib.bmiHeader.biBitCount=32;
        void* bits=nullptr;
        HBITMAP bmp=CreateDIBSection(dc,&dib,DIB_RGB_COLORS,&bits,nullptr,0);
        check(dc && bmp,"test canvas");
        auto old=SelectObject(dc,bmp);
        for (auto window:{app.hwnd_,p.hostWnd_}) {
            PatBlt(dc,0,0,32,32,BLACKNESS);
            check(SendMessageW(window,WM_ERASEBKGND,(WPARAM)dc,0) &&
                  GetPixel(dc,0,15)==gray && GetPixel(dc,31,15)==gray,"neutral canvas before first paint");
        }
        SelectObject(dc,old);
        DeleteObject(bmp);
        DeleteDC(dc);
        LOGBRUSH brush{};
        auto classBrush=(HBRUSH)GetClassLongPtrW(p.inputWnd_,GCLP_HBRBACKGROUND);
        check(GetObjectW(classBrush,sizeof(brush),&brush) && brush.lbColor==gray && InputAlpha(p)==255,
              "solid neutral layer until playback starts");
        std::cout << "OK: exact #141414 in Direct2D, photo and video erase handlers and loading layer\n";
    }

    static void Overlay(PachiriApp& app, Player& p) {
        p.DestroyWindows();
        check(p.CreateDeviceIndependent(),"create Direct2D resources");
        check(p.CreateWindows(),"create native overlays");
        CanvasChecks(app,p);
        app.settings_.showThumbnails=true;
        p.loaded_=p.paused_=true;
        p.duration_=13; p.timePos_=4;
        p.hudMotion_.Reset(1); p.hudAlpha_=1;
        p.ContinueStrip(1);
        p.Layout();
        check(p.StripPixels()==p.Px(STRIP_HEIGHT), "strip shown");
        check(p.strip_.presentedAlpha==255 && p.strip_.h==p.Px(STRIP_HEIGHT),"full video strip surface");
        const auto count=(size_t)p.strip_.w*p.strip_.h;
        const auto original=static_cast<const unsigned*>(p.strip_.bits);
        std::vector<unsigned> snapshot(original,original+count);
        check(std::all_of(snapshot.begin(),snapshot.end(),[](auto n){return (n>>24)==255;}),
              "strip has no holes to old parent pixels");
        const auto openAt=ViewerBar::Milliseconds();
        p.ContinueStrip(0);
        p.UpdateStrip(true,openAt);
        int previous=0;
        for (int step=1;step<=12;step++) {
            p.OnAnimTimer(openAt+15*step);
            RECT area{},layer{};
            GetClientRect(app.hwnd_,&area);
            GetWindowRect(p.strip_.hwnd,&layer);
            MapWindowPoints(nullptr,app.hwnd_,(POINT*)&layer,2);
            check(layer.top==area.bottom-p.StripPixels() && p.StripPixels()>=previous &&
                  layer.bottom-layer.top==p.Px(STRIP_HEIGHT),"single strip moves as a unit");
            check(p.strip_.bits==original && std::equal(snapshot.begin(),snapshot.end(),original),
                  "no accumulated borders or repeated thumbnails");
            previous=p.StripPixels();
        }
        std::cout << "OK: opaque video thumbnail layer and identical content across 12 positions\n";
        check(p.timeline_.bits && p.bottom_.bits, "render controls and seek line");
        app.BuildWindowButtons(app.GetClientDips());
        app.mouseX_=app.mouseY_=-1000;
        auto& top=p.top_;
        check(top.Begin(p.factory_.Get(),top.w,top.h,p.dpi_,0),"prepare transparent caption");
        app.DrawWindowButtons(top.rt.Get(),top.brush.Get(),0,1);
        top.EndAndPresent();
        unsigned seen=0;
        for (int j=0;j<p.Px(36);++j) for (int i=top.w-p.Px(178);i<top.w;++i) {
            if (!static_cast<const unsigned*>(top.bits)[j*top.w+i]) continue;
            int button=(top.w-1-i)/p.Px(44);
            check(button<4 && std::abs(top.w-i-p.Px(22+44*button))<=p.Px(9) &&
                  std::abs(j-p.Px(17))<=p.Px(9),"no residual rectangle behind caption icons");
            seen|=1u<<button;
        }
        check(seen==15,"all four icons remain visible");
        p.MediaCommand(MediaMenu::ColorBase+4);
        const int row=p.VideoAreaHeight()-p.Px(p.kBotH)+p.Px(p.Bar().box.top)-p.lastRailY_-1;
        check(row>=0 && row<p.timeline_.h &&
              static_cast<const unsigned*>(p.timeline_.bits)[row*p.timeline_.w+p.timeline_.w/4]==
              (0xff000000u|Appearance::Presets[4].rgb),"accent updates while paused");
        p.MediaCommand(MediaMenu::ColorBase);
        const auto dots=p.TopItems().front();
        check(dots.id==Player::ItemWinMore && !wcscmp(dots.tip,L"Más"), "caption starts with More");
        auto tipPixels=[&]() {
            const auto pixels=static_cast<const unsigned*>(p.top_.bits);
            int bright=0;
            for (int j=p.Px(42); j<p.Px(66); ++j)
                for (int i=p.Px(dots.r.left); i<p.Px(dots.r.right); ++i)
                    if ((pixels[j*p.top_.w+i]&255)>160) ++bright;
            return bright;
        };
        SendMessageW(p.topWnd_,WM_MOUSEMOVE,0,Center(dots.r,p.dpi_));
        check(tipPixels()>0 && !p.menuOpen_,"hover alone displays More hint");
        SendMessageW(p.topWnd_,WM_MOUSELEAVE,0,0);
        check(tipPixels()==0,"More hint disappears on exit");
        for (float a : {.1f,.35f,.7f,1.f}) {
            p.hudAlpha_=a;
            p.DrawBottom();
            const auto bar=p.Bar();
            const int edge=p.VideoAreaHeight()-p.Px(p.kBotH)+p.Px(bar.box.top);
            const int endOfLine=edge-p.lastRailY_;
            const auto pixels=static_cast<const unsigned*>(p.timeline_.bits);
            const int x=p.timeline_.w/4;
            check(endOfLine>0 && endOfLine<=p.timeline_.h && pixels[(endOfLine-1)*p.timeline_.w+x]==0xffff4017,
                  "line attached to moving top edge");
            check(endOfLine==p.timeline_.h || pixels[endOfLine*p.timeline_.w+x]==0,
                  "line stays above the icons");
        }
        RECT before{},after{};
        GetClientRect(p.hostWnd_,&before);
        auto hidden = [&]() {
            const auto begin=ViewerBar::Milliseconds();
            p.lastActivity_=begin-3100;
            p.hoverPart_=Player::Part::Bottom;
            check(!p.HudWanted(begin),"stationary cursor does not prevent hiding");
            p.OnAnimTimer(begin);
            check(p.hudMotion_.duration==180, "preserve descent duration");
            p.OnAnimTimer(begin+180);
            check(!p.StripPixels() && p.hudAlpha_==0, "controls and thumbnails hidden");
            auto& line=p.timeline_;
            const auto pixels=static_cast<const unsigned*>(line.bits);
            check(p.lastRailY_+line.h==before.bottom && pixels[(line.h-1)*line.w+5]==0xffff4017,
                  "progress flush with bottom edge");
        };
        auto reveal = [&](int inset) {
            const auto begin=ViewerBar::Milliseconds();
            const int lower=p.lastRailY_;
            const int anchor=before.bottom-inset-p.Px(p.kBotH);
            const int upper=anchor+p.Px(ViewerBar::Layout(p.HudW(),p.kBotH).box.top)-p.Px(7)-p.Px(1.5f);
            int previous=255;
            // Sample the real layered window presents, not just the easing function.
            for (int ms : {0, 15, 25, 40, 50, 65, 80, 100, 115, 135, 150, 180}) {
                p.OnAnimTimer(begin+ms);
                const int alpha=p.timeline_.presentedAlpha;
                check(alpha>=0 && alpha<=255, "native seek layer presented");
                if (ms==0) check(p.hudMotion_.duration==150 && (!inset || p.stripMotion_.duration==180),
                                 "separate reveal timings");
                if (ms<=50) {
                    check(alpha<=previous && (ms!=50 || alpha==0), "bottom line fades out");
                    if (ms<50) check(p.lastRailY_==lower, "bottom line never rises during fade-out");
                }
                if (ms>50) {
                    check(alpha>=previous && (ms!=150 || alpha==255), "toolbar fades in");
                    check(p.bottom_.presentedAlpha==alpha, "line and buttons share the same opacity");
                    RECT box{};
                    GetWindowRect(p.bottomWnd_,&box);
                    MapWindowPoints(nullptr,p.parent_,reinterpret_cast<POINT*>(&box),2);
                    check(box.top==anchor && p.lastRailY_==upper, "line and controls fixed at final position");
                }
                if (ms==25 || ms==100) check(alpha==128, "half opacity in each phase");
                if (ms==100 && inset) check(p.StripPixels()>0 && p.StripPixels()<inset, "strip slides independently");
                previous=alpha;
            }
            check(p.StripPixels()==inset && p.hudAlpha_==1 && !p.pinControls_, "controls back");
        };
        p.paused_=false;
        p.lastMouse_={20,30};
        hidden();
        GetClientRect(p.hostWnd_,&after);
        check(EqualRect(&before,&after), "video size stable");
        check(!p.PointerActivity({20,30}) && !p.HudWanted(), "synthetic move ignored");
        check(p.PointerActivity({20,34}) && p.HudWanted(), "movement wakes controls");
        reveal(p.Px(STRIP_HEIGHT));
        // Interrupt a downward slide and skip the exact transparent tick.
        const auto start=ViewerBar::Milliseconds();
        p.lastActivity_=start-3100;
        p.OnAnimTimer(start);
        p.OnAnimTimer(start+45);
        const int interrupted=p.lastRailY_;
        check(p.PointerActivity({20,40}), "movement interrupts descent");
        p.lastActivity_=start+60;
        p.OnAnimTimer(start+60);
        p.OnAnimTimer(start+90);
        check(p.lastRailY_==interrupted && p.timeline_.presentedAlpha==p.bottom_.presentedAlpha,
              "interrupted slide fades where it was");
        p.OnAnimTimer(start+125);
        check(p.lastRailY_<interrupted && p.timeline_.presentedAlpha==p.bottom_.presentedAlpha,
              "skipped tick returns as a group");
        p.OnAnimTimer(start+240);
        p.Sample(4,1000);
        check(p.DisplayTime(1017)>4 && p.DisplayTime(1017)<p.DisplayTime(1033) && p.DisplayTime(1600)<4.23, "smooth and bounded clock");
        app.settings_.showThumbnails=false;
        hidden();
        p.paused_=true;
        check(p.HudWanted(), "pause keeps controls");
        reveal(0);
        p.hudMotion_.Reset(0);
        p.hudAlpha_=0;
        p.ShowFileControls();
        p.Layout();
        check(!p.hudMotion_.Moving() && p.hudAlpha_==1.f && p.bottom_.presentedAlpha==255 &&
              p.timeline_.presentedAlpha==255,"file changes start with the whole bar visible");
        p.ResetFileState();
        p.lastActivity_=ViewerBar::Milliseconds();
        std::cout << "OK: native Direct2D overlays, idle, 50/100ms synchronized fade with/without strip, reversal\n";
    }

    static void CommonMenu(HMENU menu, bool info, bool mirrored) {
        check(menu!=nullptr, "native context menu");
        const auto updates=GetSubMenu(menu,GetMenuItemCount(menu)-1);
        check(updates && GetMenuItemID(updates,1)==MediaMenu::CheckUpdates &&
              GetMenuItemID(updates,2)==MediaMenu::AutoUpdates,"same update controls");
        const wchar_t* labels[]={L"Copiar\tCtrl+C",L"Información\tI",L"Girar 90° a la izquierda\tL",
                                L"Girar 90° a la derecha\tR",L"Voltear horizontalmente\tH"};
        UINT id=MediaMenu::Copy;
        for (auto label : labels) {
            wchar_t name[96]{};
            check(GetMenuStringW(menu,id++,name,96,MF_BYCOMMAND)>0 && !wcscmp(label,name), "shared menu command and key");
        }
        check(!!(GetMenuState(menu,MediaMenu::Info,MF_BYCOMMAND)&MF_CHECKED)==info,"panel checkmark");
        check(!!(GetMenuState(menu,MediaMenu::Mirror,MF_BYCOMMAND)&MF_CHECKED)==mirrored,"mirror checkmark");
        const auto colors=GetSubMenu(menu,7);
        check(colors && GetMenuItemCount(colors)==(int)std::size(Appearance::Presets)+2 &&
              GetMenuItemID(colors,GetMenuItemCount(colors)-1)==MediaMenu::CustomColor &&
              (GetMenuState(colors,MediaMenu::ColorBase,MF_BYCOMMAND)&MF_CHECKED),"default and custom colors");
        DestroyMenu(menu);
    }

    static void RightClickCopy(HWND window) {
        MediaMenu::testSelection=[](HMENU,POINT,bool) -> UINT { return MediaMenu::Copy; };
        SendMessageW(window,WM_RBUTTONDOWN,MK_RBUTTON,MAKELPARAM(260,240));
        SendMessageW(window,WM_RBUTTONUP,0,MAKELPARAM(260,240));
        MediaMenu::testSelection=nullptr;
    }

    static void UpdatePanelChecks(PachiriApp& app) {
        using S=Updates::State;
        auto& panel=app.updatePanel_;
        auto h=app.hwnd_;
        const bool strip=app.StripOn();
        SendMessageW(h,Updates::ShowPanel,(WPARAM)S::Current,0);
        auto& card=panel.card_;
        check(panel.Active() && IsChild(h,card.hwnd) && IsChild(h,panel.shade_) &&
              GetWindow(h,GW_CHILD)==card.hwnd && !(GetWindowLongPtrW(card.hwnd,GWL_STYLE)&WS_POPUP),
              "panel and shade stay inside the viewer above the media");
        for (auto dpi:{96.f,120.f,144.f,192.f}) {
            panel.Layout(dpi);
            RECT area{},pos{};
            GetClientRect(h,&area); GetWindowRect(card.hwnd,&pos);
            MapWindowPoints(nullptr,h,(POINT*)&pos,2);
            check(std::abs(pos.left+pos.right-area.right)<=1 && std::abs(pos.top+pos.bottom-area.bottom)<=1 &&
                  pos.left>=0 && pos.top>=0 && card.presentedAlpha==255,"centered panel in client bounds");
        }
        SendMessageW(h,WM_KEYDOWN,'B',0);
        check(strip==app.StripOn(),"modal keys do not reach the media");
        panel.Layout(96);
        auto buttonPoint=[&](int id) {
            const auto r=panel.Button(id);
            return MAKELPARAM((int)((panel.Pad+(r.left+r.right)/2)*panel.scale_),
                              (int)((panel.Pad+(r.top+r.bottom)/2)*panel.scale_));
        };
        auto click=[&](int id,bool inside) {
            auto xy=buttonPoint(id);
            SendMessageW(card.hwnd,WM_LBUTTONDOWN,MK_LBUTTON,xy);
            check(panel.Active() && GetCapture()==card.hwnd,"update action waits for release");
            SendMessageW(card.hwnd,WM_LBUTTONUP,0,inside ? xy : MAKELPARAM(-1,-1));
        };
        click(1,false);
        check(panel.Active(),"release outside cancels the button");
        check(panel.Reveal(0)==0 && panel.Reveal(160)>0 && panel.Reveal(430)==1 &&
              panel.Shake(0)==0 && std::abs(panel.Shake(344))>3 && panel.Shake(560)==0,
              "short symbol entrance and one brief shake");
        panel.motion_=true;
        auto pixel=[&](int x,int y) {
            const int col=(int)((x+panel.Pad)*panel.scale_),row=(int)((y+panel.Pad)*panel.scale_);
            return ((unsigned*)card.bits)[row*card.w+col];
        };
        panel.Draw(panel.entered_);
        auto start=pixel(180,61);
        panel.Draw(panel.entered_+220);
        check(pixel(180,61)!=start && (pixel(177,68)&0xffffff)==app.accent_.accent,"disk precedes check");
        panel.Draw(panel.entered_+700);
        check((pixel(177,68)&0xffffff)==app.accent_.accentText,"check drawn in contrasting ink");
        for (auto s:{S::Checking,S::Current,S::Offer,S::Downloading,S::Verifying,S::Ready,S::Busy,
                    S::Failed,S::Trial,S::Preference,S::Recovery}) {
            panel.Set(s);
            panel.born_=panel.entered_;
            panel.Draw(panel.entered_+1450);
            const auto faint=pixel(33,50);
            panel.Draw(panel.entered_+2175);
            check(card.presentedAlpha==255 && pixel(33,50)!=faint,"stars change brightness on each screen");
        }
        panel.Set(S::Current);
        click(1,true);
        check(!panel.Active() && !panel.interval_ && !panel.shade_ && IsWindow(h),"accept closes panel only");

        SendMessageW(h,Updates::ShowPanel,(WPARAM)S::Trial,0);
        auto& pipe=panel.channel_;
        Edit::Handle report(INVALID_HANDLE_VALUE),answer(INVALID_HANDLE_VALUE);
        check(CreatePipe(&pipe.status,&report.h,nullptr,0) && CreatePipe(&answer.h,&pipe.answer,nullptr,0),
              "create test channels");
        auto send=[&](const char* msg) {
            char packet[20]{};
            memcpy(packet,msg,strlen(msg));
            DWORD wrote=0;
            check(WriteFile(report.h,packet,sizeof(packet),&wrote,nullptr) && wrote==20,"test status");
            panel.Tick();
        };
        panel.Set(S::Checking);
        send("O1.2.3");
        check(panel.state_==S::Offer && panel.version_==L"1.2.3","version from worker");
        click(1,false);
        DWORD bytes=0;
        check(PeekNamedPipe(answer.h,nullptr,0,nullptr,&bytes,nullptr) && !bytes,"no accidental approval");
        click(1,true);
        char reply{};
        check(PeekNamedPipe(answer.h,nullptr,0,nullptr,&bytes,nullptr) && bytes==1 &&
              ReadFile(answer.h,&reply,1,&bytes,nullptr) && reply=='Y' && panel.state_==S::Downloading,
              "only explicit download sends approval");
        send("D%43"); check(pipe.percent==43,"determinate progress");
        send("TK771"); check(pipe.percent==-1 && pipe.progress.find(L"771 KB")!=std::wstring::npos,
                             "honest progress without length");
        send("V"); check(panel.state_==S::Verifying,"show verification");
        send("R1.2.3");
        check(panel.state_==S::Ready && !pipe.status && !pipe.answer && panel.pending_.answer &&
              panel.pendingVersion_==L"1.2.3" && panel.focus_==2,"verified version defaults to waiting until close");
        SendMessageW(h,WM_KEYDOWN,VK_ESCAPE,0);
        check(!panel.Active() && IsWindow(h),"escape closes panel only");
        check(PeekNamedPipe(answer.h,nullptr,0,nullptr,&bytes,nullptr) && bytes==0,"escape never relaunches");
        SendMessageW(h,Updates::ShowPanel,(WPARAM)S::Checking,0);
        check(panel.state_==S::Ready,"pending download reused when checking again");
        click(2,true);
        check(!panel.Active() && IsWindow(h),"postpone keeps the viewer open");
        const std::wstring path=L"C:\\Fotos de prueba\\árbol y río.mp4";
        check(panel.pending_.Restart({path,.417,true}),"restart packet");
        BYTE packet[512]{};
        check(ReadFile(answer.h,packet,sizeof(packet),&bytes,nullptr) && bytes==12+path.size()*2 &&
              packet[0]=='R' && packet[1]==1 && packet[2]==161 && packet[3]==1 &&
              packet[10]==path.size() && !memcmp(packet+12,path.data(),path.size()*2),"resume file, time and pause");
        panel.pending_.Close();
        SendMessageW(h,Updates::ShowPanel,(WPARAM)S::Install,0);
        check(panel.Choice() && panel.focus_==2 && panel.action_==L"Instalar","portable is the safe default");
        SendMessageW(h,WM_KEYDOWN,VK_RETURN,0);
        check(!panel.Active() && IsWindow(h),"continue without installing");
        SendMessageW(h,Updates::ShowPanel,(WPARAM)S::Installing,0);
        panel.Progress(pachiri_setup::InstallStep::Shortcut);
        SendMessageW(h,WM_KEYDOWN,VK_ESCAPE,0);
        SendMessageW(h,WM_KEYDOWN,VK_RETURN,0);
        check(panel.Active() && !panel.Hit(buttonPoint(1)) && panel.action_.empty() &&
              panel.step_.find(L"Inicio")!=panel.step_.npos,"installation has no hidden state");
        panel.EndInstall(L"Error de prueba");
        SendMessageW(h,Updates::ShowPanel,(WPARAM)S::InstallError,0);
        check(panel.detail_==L"Error de prueba" && panel.Choice(),"visible setup failure with retry");
        click(2,true);
        check(!panel.Active(),"continue using the portable after a failure");
        Edit::Handle autoOut(INVALID_HANDLE_VALUE),autoIn(INVALID_HANDLE_VALUE);
        check(CreatePipe(&panel.background_.status,&autoOut.h,nullptr,0) &&
              CreatePipe(&autoIn.h,&panel.background_.answer,nullptr,0),"background pipes");
        panel.backgroundAuto_=true;
        panel.backgroundState_=S::Checking;
        char ready[20]="R1.4.0";
        check(WriteFile(autoOut.h,ready,20,&bytes,nullptr) && bytes==20,"background ready");
        panel.PollBackground(h,false);
        check(!panel.Active() && panel.pending_.answer,"defer automatic notice during an edit");
        panel.PollBackground(h,true);
        MSG msg{};
        check(PeekMessageW(&msg,h,Updates::ShowPanel,Updates::ShowPanel,PM_REMOVE),"automatic notification");
        DispatchMessageW(&msg);
        check(panel.Active() && panel.state_==S::Ready && panel.pendingVersion_==L"1.4.0","automatic ready screen");
        click(2,true);
        panel.pending_.Close();
        std::cout << "OK: integrated " << (app.VideoActive() ? "video" : "photo")
                  << " update panel, DPI, motion, consent, progress and keyboard\n";
    }

    static void SharedStrip(PachiriApp& app, Player& p,const fs::path& photo,const fs::path& clip) {
        check(SUCCEEDED(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED,app.d2dFactory_.GetAddressOf())),
              "photo resources after leaving video");
        app.CreateIconGeometries();
        app.folderFiles_={photo.wstring(),clip.wstring()};
        app.currentIndex_=1;
        app.settings_.showThumbnails=true;
        check(app.settings_.Save(true),"seed visible thumbnails");
        AppSettings stale=app.settings_;
        app.LoadCurrentIndex();
        check(app.VideoActive() && p.host_.thumbnailsOn() && p.host_.bottomInset()>0,"direct video respects visible preference");
        check(InputAlpha(p)==255,"cover when switching videos");
        const auto until=GetTickCount64()+4000;
        while (InputAlpha(p)!=1 && GetTickCount64()<until) { p.ProcessEvents(); Sleep(5); }
        check(InputAlpha(p)==1,"actual playback removes the cover");
        UpdatePanelChecks(app);
        SendMessageW(app.hwnd_,WM_KEYDOWN,'B',0);
        SendMessageW(app.hwnd_,WM_KEYDOWN,'B',1L<<30);
        check(!app.StripOn() && !p.host_.thumbnailsOn() && !p.host_.bottomInset(),"B in video hides once");
        check(stale.Save(),"save unrelated settings in older window");
        AppSettings fresh;
        fresh.Load();
        check(!fresh.showThumbnails,"stale window cannot undo video preference");
        app.Navigate(-1);
        check(!app.VideoActive() && !app.StripOn() && !app.image_.frames.empty(),"photo follows video");
        UpdatePanelChecks(app);
        SendMessageW(app.hwnd_,WM_KEYDOWN,'B',0);
        fresh.Load();
        check(fresh.showThumbnails && p.host_.thumbnailsOn() && p.host_.bottomInset()>0,"video follows photo after B and restart");
        fresh.showThumbnails=false;
        check(fresh.Save(true),"toggle from another window");
        SendMessageW(app.hwnd_,WM_ACTIVATE,WA_ACTIVE,0);
        check(!app.StripOn(),"reactivated window picks up last toggle");
        std::cout << "OK: shared thumbnails across direct video, photo, restart and stale windows\n";
    }

    static void PhotoMenu(PachiriApp& app, const fs::path& path) {
        app.EnsureWicFactory();
        const auto copy=path.parent_path()/L"edición automática.jpg";
        fs::copy_file(path,copy);
        auto bytes=[](const fs::path& file) {
            std::vector<uint8_t> v;
            check(ReadFileBytes(file.wstring(),v),"read edited photo");
            return v;
        };
        auto open=[&](const fs::path& f) {
            app.folderFiles_={f.wstring()};
            app.currentIndex_=0;
            check(LoadImageFile(app.wicFactory_.Get(),f.wstring(),app.image_),"open test photo for menu");
        };
        open(copy);
        const auto jpegBefore=bytes(copy);
        // Check the actual decoded pixels. A valid EXIF tag alone cannot catch
        // a WIC transform that reflects a portrait along the wrong axis.
        const auto rotated=path.parent_path()/L"oriented.jpg";
        auto compare=[](const auto& a,const auto& b) {
            check(a.width==b.width && a.height==b.height,"horizontal mirror dimensions");
            for (size_t y=0;y<a.height;++y) for (size_t x=0;x<a.width;++x)
                check(!memcmp(a.pixels.data()+4*(y*a.width+x),b.pixels.data()+4*(y*b.width+b.width-1-x),4),
                      "horizontal reflection in displayed coordinates");
        };
        for (UINT o=1;o<=8;++o) {
            auto sample=jpegBefore;
            check(WriteJpegOrientation(sample,ParseJpeg(sample),o) && WriteFileBytes(rotated.wstring(),sample),
                  "make JPEG orientation fixture");
            open(rotated);
            LoadedImage original;
            check(LoadImageFile(app.wicFactory_.Get(),rotated.wstring(),original),"load original orientation");
            const auto& before=original.frames.front();
            ThumbnailBitmapData small,mirrored;
            check(DecodeThumbnail(app.wicFactory_.Get(),rotated.wstring(),120,120,small),"original thumbnail");
            app.PhotoCommand(MediaMenu::Mirror);
            compare(before,app.image_.frames.front());
            open(rotated);
            compare(before,app.image_.frames.front());
            check(DecodeThumbnail(app.wicFactory_.Get(),rotated.wstring(),120,120,mirrored),"edited thumbnail");
            compare(small,mirrored);
        }
        std::cout << "OK: all 8 JPEG orientations mirrored pixel by pixel, reload and thumbnails\n";
        open(copy);
        for (bool big : {true,false}) {
            auto sample=jpegBefore;
            std::vector<uint8_t> header={0xff,0xe1,0,22,'E','x','i','f',0,0,'M','M',0,42,0,0,0,8,0,0,0,0,0,0};
            if (!big) {
                header[10]=header[11]='I';
                std::swap(header[12],header[13]); std::swap(header[14],header[17]);
            }
            sample.insert(sample.begin()+2,header.begin(),header.end());
            const auto info=ParseJpeg(sample);
            check(info.hasExif && !info.orientPatchable && WriteJpegOrientation(sample,info,7) &&
                  ParseJpeg(sample).orientation==7,"extend EXIF directory with no orientation tag");
        }
        CommonMenu(app.BuildPhotoMenu(),false,false);
        app.PhotoCommand(MediaMenu::Right);
        check(ParseJpeg(bytes(copy)).orientation==6,"JPEG right saved immediately");
        app.PhotoCommand(MediaMenu::Mirror);
        check(ParseJpeg(bytes(copy)).orientation==5,"JPEG horizontal after right");
        open(copy);
        app.PhotoCommand(MediaMenu::Info);
        check(!app.rotationSteps_ && !app.flipH_ && !app.infoSections_.empty(),"no pending photo edits");
        CommonMenu(app.BuildPhotoMenu(),true,false);
        bool bitmap=false;
        app.testClipboard_=[&](UINT format,HGLOBAL data) {
            if (format==CF_DIB) {
                auto* header=static_cast<BITMAPINFOHEADER*>(GlobalLock(data));
                bitmap=header && header->biWidth==180 && std::abs(header->biHeight)==320;
                if (header) GlobalUnlock(data);
            }
            return true;
        };
        RightClickCopy(app.hwnd_);
        check(bitmap,"right click copies full rotated bitmap");
        app.photoMenuDismissed_=0;
        app.testClipboard_={};
        for (auto key : {'I','H','L'}) SendMessageW(app.hwnd_,WM_KEYDOWN,key,0);
        check(!app.settings_.showInfo && !app.flipH_ && app.rotationSteps_==0,"photo shortcuts");
        check(ParseJpeg(bytes(copy)).orientation==1 && app.image_.width==320,"photo shortcuts persist");
        const auto before=bytes(copy);
        app.PhotoCommand(MediaMenu::Mirror);
        check(ParseJpeg(bytes(copy)).orientation==2 && app.photoUndo_.Restore(copy.wstring()) &&
              bytes(copy)==before,"undo restores exact JPEG");
        open(copy);
        SetFileAttributesW(copy.c_str(),FILE_ATTRIBUTE_READONLY);
        app.PhotoCommand(MediaMenu::Right);
        SetFileAttributesW(copy.c_str(),FILE_ATTRIBUTE_NORMAL);
        check(bytes(copy)==before,"read-only original intact");
        for (auto extension : {L".png",L".bmp",L".tiff",L" alpha.png",L" 16.png"}) {
            const auto file=path.parent_path()/(std::wstring(L"pixel test")+extension);
            open(file);
            const UINT depth=app.image_.srcBitsPerChannel;
            auto& src=app.image_.frames.front();
            const auto w=src.width,h=src.height;
            const auto data=std::move(src.pixels);
            app.PhotoCommand(MediaMenu::Mirror);
            open(file);
            auto& dst=app.image_.frames.front();
            check(w==dst.width && h==dst.height && app.image_.srcBitsPerChannel==depth,"restored dimensions and bit depth");
            for (size_t y=0;y<h;y++) for (size_t x=0;x<w;x++)
                check(!memcmp(data.data()+(y*w+x)*4,dst.pixels.data()+(y*w+w-1-x)*4,4),
                      "mirror all pixels on disk");
            app.PhotoCommand(MediaMenu::Left);
            open(file);
            check(app.image_.width==h && app.image_.height==w,"rotation after mirror");
        }
        app.photoUndo_.Clear();
        app.folderFiles_={path.wstring(),L"video.mp4"};
        app.image_=LoadedImage{};
        std::cout << "OK: JPEG, PNG, BMP and TIFF autosave, reload, undo and protected originals\n";
    }

    static void VideoMenu(PachiriApp& app, Player& p, const fs::path& clip, bool portrait) {
        p.path_=app.image_.path=clip.wstring();
        auto waitSize=[&](int w,int h) {
            const auto deadline=GetTickCount64()+3000;
            while (GetTickCount64()<deadline) {
                if (p.Integer("dwidth")==w && p.Integer("dheight")==h) return;
                video::Api().wait_event(p.mpv_,.02);
            }
            check(false,"mpv display dimensions after rotation");
        };
        if (portrait) waitSize(180,320); else waitSize(320,180);
        CommonMenu(p.BuildContextMenu(),false,false);
        p.MediaCommand(MediaMenu::Right);
        if (portrait) waitSize(320,180); else waitSize(180,320);
        check(p.Integer("video-rotate")==90, "right rotation on top of camera metadata");
        check(p.HandleKey('L',false,false),"L shortcut");
        if (portrait) waitSize(180,320); else waitSize(320,180);
        check(p.Integer("video-rotate")==0,"left undoes right");
        p.MediaCommand(MediaMenu::Mirror);
        auto mirror=[&](bool vertical) {
            check(p.Property("vf")== (vertical ? L"@zenith-mirror:vflip" : L"@zenith-mirror:hflip"),
                  "horizontal in displayed coordinates");
        };
        mirror(portrait);
        p.HandleKey('R',false,false);
        mirror(!portrait);
        p.HandleKey('L',false,false);
        mirror(portrait);
        p.HandleKey('I',false,false);
        CommonMenu(p.BuildContextMenu(),true,true);
        const auto text=SerializeDetailsToText(app.infoSections_);
        check(p.info_.hwnd && p.info_.presentedAlpha==255 && text.find(L"320 × 180")!=text.npos &&
              text.find(L"h264")!=text.npos && text.find(clip.filename().wstring())!=text.npos,"video side panel");
        if (portrait) check(text.find(L"Zenith Test Camera")!=text.npos,"phone camera tag");
        int copies=0, effects=0, details=0;
        app.testClipboard_=[&](UINT format,HGLOBAL data) {
            if (format==CF_HDROP) {
                wchar_t name[8192]{};
                const auto drop=reinterpret_cast<HDROP>(data);
                if (DragQueryFileW(drop,0xffffffff,nullptr,0)==1 && DragQueryFileW(drop,0,name,8192) &&
                    fs::path(name)==clip) ++copies;
            } else if (format==RegisterClipboardFormatW(CFSTR_PREFERREDDROPEFFECT)) {
                auto* flag=static_cast<DWORD*>(GlobalLock(data));
                if (flag && *flag==DROPEFFECT_COPY) ++effects;
                if (flag) GlobalUnlock(data);
            } else if (format==CF_UNICODETEXT) {
                auto* s=static_cast<const wchar_t*>(GlobalLock(data));
                if (s && text==s) ++details;
                if (s) GlobalUnlock(data);
            }
            return true;
        };
        RightClickCopy(p.inputWnd_);
        p.menuDismissTick_=0;
        check(p.HandleKey('C',true,false) && copies==2 && effects==2,"menu and Ctrl+C copy video as file");
        auto click=[&](D2D1_RECT_F rect) {
            auto xy=Center(rect,app.dpi_);
            SendMessageW(p.info_.hwnd,WM_LBUTTONDOWN,MK_LBUTTON,xy);
            check(GetCapture()==app.hwnd_,"panel captures on press");
            SendMessageW(app.hwnd_,WM_LBUTTONUP,0,xy);
        };
        click(app.infoCopyBtnRect_);
        check(details==1,"copy information separately from video");
        click(app.infoCloseBtnRect_);
        check(!app.settings_.showInfo && !p.info_.bits,"close video panel on release");
        app.testClipboard_={};
        p.HandleKey('H',false,false);
        check(!p.mirrored_ && p.Property("vf").empty(),"turn mirror off");
        int paused=0;
        check(video::Api().get_property(p.mpv_,"pause",MPV_FORMAT_FLAG,&paused)>=0 && paused,
              "menu actions leave playback paused");
        std::cout << "OK: video menu, rotated source=" << portrait << ", I/L/R/H, metadata and file drop\n";
    }

    static void CopyChecks(const fs::path& file,const Edit::Movie& movie) {
        ThumbnailBitmapData pixels{2,2,{1,0,0,255,2,0,0,255,3,0,0,255,4,0,0,255}};
        ReflectVideoThumbnail(movie,pixels);
        check(pixels.pixels[0]==(movie.orientation==2 ? 2 : 4) &&
              pixels.pixels[12]==(movie.orientation==2 ? 3 : 1),"correct thumbnail mirror axis");
        for (bool exact : {false,true}) {
            const auto name=file.parent_path()/((exact ? L"sin pérdida " : L"compatible ")+file.filename().wstring());
            {
                Edit::MovieCopy cancel(file.wstring(),movie,name.wstring(),exact,1);
                check(cancel.Begin(),"start cancellable video copy");
            }
            check(!fs::exists(name),"cancel never publishes a partial copy");
            Edit::MovieCopy copy(file.wstring(),movie,name.wstring(),exact,1);
            check(copy.Begin(),"start video copy");
            const auto end=GetTickCount64()+30000;
            while (GetTickCount64()<end && copy.Poll()) Sleep(20);
            const auto track=Edit::Movie::Open(name.wstring());
            check(copy.saved && (!exact || copy.Verifying()) && track.Valid() && track.orientation==1 &&
                  track.width==(movie.orientation>=5 ? movie.height : movie.width) &&
                  track.height==(movie.orientation>=5 ? movie.width : movie.height),"baked orientation, no double rotation");
            Edit::MovieCopy duplicate(file.wstring(),movie,name.wstring(),exact,1);
            check(!duplicate.Begin() && track.stamp.Matches(name.wstring()) && movie.stamp.Matches(file.wstring()),
                  "original and existing copies preserved");
        }
    }

    static void Playback(PachiriApp& app, Player& p, const fs::path& clip, const fs::path& mobile) {
        auto& api = video::Api();
        p.mpv_ = api.create();
        check(p.mpv_ != nullptr, "create player for control checks");
        for (auto key : {"config", "audio"}) api.set_option_string(p.mpv_, key, "no");
        api.set_option_string(p.mpv_, "vo", "null");
        api.set_option_string(p.mpv_, "pause", "yes");
        api.set_option_string(p.mpv_, "keep-open", "yes");
        check(api.initialize(p.mpv_) >= 0, "init player for control checks");
        auto load=[&](const fs::path& file) {
            const auto path=video::ToUtf8(file.wstring());
            p.Command({"loadfile",path.c_str()});
            const auto until=GetTickCount64()+5000;
            while (GetTickCount64()<until) {
                if (api.wait_event(p.mpv_,.1)->event_id==MPV_EVENT_FILE_LOADED) { p.loaded_=true; break; }
            }
            check(p.loaded_,"open test clip paused");
        };
        load(mobile);
        VideoMenu(app,p,mobile,true);
        p.HandleKey('R',false,false);
        p.HandleKey('H',false,false);
        p.ResetFileState();
        load(clip);
        check(p.Integer("video-rotate")==0 && p.Property("vf").empty(), "new file resets preview transforms");
        VideoMenu(app,p,clip,false);
        p.duration_ = 1.0;
        p.paused_=true;
        p.hudAlpha_=1;
        p.hudMotion_.Reset(1);
        auto get = api.get_property;
        auto paused = [&]() {
            int value = 0;
            check(get && get(p.mpv_, "pause", MPV_FORMAT_FLAG, &value) >= 0, "read pause");
            return value != 0;
        };
        auto down = [&](Player::Item id) { SendMessageW(p.bottomWnd_, WM_LBUTTONDOWN, MK_LBUTTON, Control(p, id)); };
        auto up = [&](Player::Item id) { SendMessageW(p.bottomWnd_, WM_LBUTTONUP, 0, Control(p, id)); };
        int index=0;
        for (double rate : {.5,1.,1.25,1.5,2.}) {
            down(Player::ItemSpeed); up(Player::ItemSpeed);
            check(p.speedMenu_,"open speed selector");
            auto id=Player::Item(Player::ItemRate0+index++);
            down(id); up(id);
            double actual=0;
            check(!p.speedMenu_ && get && get(p.mpv_,"speed",MPV_FORMAT_DOUBLE,&actual)>=0 && actual==rate,"apply playback speed");
        }
        p.StepSpeed(1);
        check(p.speed_==2, "speed upper bound");
        p.StepSpeed(-1);
        check(p.speed_==1.5,"keyboard shares presets");
        p.SetSpeed(1);
        std::cout << "OK: five playback rates and keyboard steps\n";
        down(Player::ItemPlay);
        check(paused(), "stay paused on down");
        up(Player::ItemVolume);
        check(paused() && !p.muted_, "cancel play over mute");
        p.SetVolume(60,false);
        down(Player::ItemVolume);
        check(!p.muted_, "mute waits");
        up(Player::ItemVolume);
        check(p.muted_, "mute on up");
        auto volumePixels=[&](bool muted) {
            const auto bar=p.Bar();
            auto slider=bar.Middle(210,74);
            const float start=slider.left+4, width=slider.right-4-start;
            const int y=p.Px((slider.top+slider.bottom)/2);
            const auto pixels=static_cast<const unsigned*>(p.bottom_.bits);
            auto color=[&](float at) { return pixels[y*p.bottom_.w+p.Px(start+at*width)]; };
            const auto fill=muted ? 0xff696d74u : 0xffff4017u;
            check(color(.25f)==fill && color(.6f)==fill, "volume fill and knob share color and position");
            check(color(.9f)==(muted ? 0xff474a50u : 0xff56595fu), "volume track color preserved");
            const auto icon=bar.Middle(154);
            bool red=false;
            for (int j=p.Px(icon.top); j<p.Px(icon.bottom); ++j)
                for (int i=p.Px(icon.left); i<p.Px(icon.right); ++i)
                    red |= pixels[j*p.bottom_.w+i]==0xffff5d62u;
            check(red==muted, "red speaker only when silent");
        };
        volumePixels(true);
        p.HandleKey('M',false,false);
        check(!p.muted_ && p.volume_==60,"unmute retains the original level");
        volumePixels(false);
        p.HandleKey('M',false,false);
        std::cout << "OK: red muted speaker, darker volume fill and knob, original volume on unmute\n";
        const auto oldVolume = p.volume_;
        down(Player::ItemVolSlider);
        check(p.volume_ == oldVolume, "volume waits");
        up(Player::ItemVolSlider);
        check(std::abs(p.volume_ - 50) < 1, "volume on up");
        down(Player::ItemSeek);
        check(p.timePos_ == 0, "seek waits");
        up(Player::ItemSeek);
        check(std::abs(p.timePos_ - .5) < .01, "seek on up");
        for (auto slider : {Player::ItemVolSlider, Player::ItemSeek}) {
            down(slider);
            auto xy = Control(p, slider);
            SendMessageW(p.bottomWnd_, WM_MOUSEMOVE, MK_LBUTTON, MAKELPARAM(GET_X_LPARAM(xy) + p.Px(23), GET_Y_LPARAM(xy)));
            check(slider == Player::ItemSeek ? p.timePos_ > .51 : p.volume_ > 70, "update during drag");
            up(slider);
            check(!GetCapture() && !p.draggingSeek_ && !p.draggingVolume_, "end slider drag");
        }
        check(paused(),"scrubbing a paused video leaves it paused");
        check(api.observe_property(p.mpv_,1,"time-pos",MPV_FORMAT_DOUBLE)>=0 &&
              api.observe_property(p.mpv_,3,"pause",MPV_FORMAT_FLAG)>=0,"observe live seek and pause");
        down(Player::ItemPlay);
        up(Player::ItemPlay);
        check(!paused(), "play on up");
        // Deliberately press before the play notification reaches the UI.
        // This is a real mpv instance and the same overlay that owns capture.
        auto track=[&](double fraction) {
            const auto bar=p.Bar().Seek();
            return MAKELPARAM(p.Px(float(bar.left+(bar.right-bar.left)*fraction)),
                              GET_Y_LPARAM(Control(p,Player::ItemSeek)));
        };
        auto move=[&](double f) { SendMessageW(p.bottomWnd_,WM_MOUSEMOVE,MK_LBUTTON,track(f)); };
        auto release=[&](double f) { SendMessageW(p.bottomWnd_,WM_LBUTTONUP,0,track(f)); };
        auto position=[&]() {
            double sec=-1;
            check(get(p.mpv_,"time-pos",MPV_FORMAT_DOUBLE,&sec)>=0,"read playback position");
            return sec;
        };
        down(Player::ItemSeek);
        check(paused(),"playing video pauses on timeline press, before the first move");
        move(.72);
        Sleep(70);
        move(.25);
        Sleep(100);
        const auto held=position();
        Sleep(120);
        p.ProcessEvents();
        check(paused() && std::abs(held-.25)<.09 && std::abs(position()-held)<.001,
              "drag preview stays on the selected frame while held");
        check(std::abs(p.DisplayTime(GetTickCount64())-.25)<.005,"old positions do not move the thumb");
        p.HandleKey(VK_SPACE,false,false);
        check(paused(),"space cannot restart during an active seek");
        move(.82);
        release(.42);
        check(!paused() && !GetCapture() && std::abs(p.timePos_-.42)<.005,
              "release overrides last preview and resumes playback");
        const auto deadline=GetTickCount64()+1500;
        while (GetTickCount64()<deadline) {
            p.ProcessEvents();
            if (position()>=.47 && !p.settlingUntil_) break;
            Sleep(5);
        }
        check(position()>=.47 && position()<.72 && !p.settlingUntil_,"decoder advances from release, not last preview");
        down(Player::ItemSeek);
        check(paused(),"second press also freezes playback");
        const auto origin=p.timePos_;
        move(.15);
        SendMessageW(p.bottomWnd_,WM_CANCELMODE,0,0);
        check(!paused() && !GetCapture() && std::abs(p.timePos_-origin)<.005,"cancel restores playback");
        down(Player::ItemSeek);
        move(.2);
        SendMessageW(app.hwnd_,WM_KEYDOWN,VK_ESCAPE,0);
        check(!paused() && !GetCapture() && !p.draggingSeek_,"Escape cancels the scrub and restores playback");
        down(Player::ItemSeek);
        SetCapture(app.hwnd_);
        check(!paused() && !p.buttonPress_.Active() && GetCapture()==app.hwnd_,"lost capture resumes without stealing it");
        ReleaseCapture();
        down(Player::ItemSeek);
        up(Player::ItemVolume);
        check(!paused() && !GetCapture(),"invalid release restores playback");
        down(Player::ItemPlay);
        up(Player::ItemPlay);
        check(paused(),"pause before scrubbing");
        down(Player::ItemSeek);
        move(.17);
        move(.66);
        SendMessageW(p.bottomWnd_,WM_TIMER,Player::kTimerPreview,0);
        release(.33);
        SendMessageW(p.bottomWnd_,WM_TIMER,Player::kTimerPreview,0);
        Sleep(100);
        p.ProcessEvents();
        check(paused() && std::abs(position()-.33)<.09 && std::abs(p.Position()-.33)<.09,
              "delayed preview cannot undo a paused release");
        down(Player::ItemPlay);
        up(Player::ItemPlay);
        std::cout << "OK: timeline pauses on press, holds preview, commits exact release, restores pause and handles cancellation\n";
        std::cout << "OK: playback, mute, seek, volume and dragging using the test MP4\n";
        // Simulate older files with a reflected display matrix.
        for (const auto& source : {clip,mobile}) {
            const auto file=clip.parent_path()/(source==clip ? L"mirror.mp4" : L"mobile.mov");
            fs::copy_file(source,file);
            auto bytes=[&]() {
                std::vector<uint8_t> v;
                check(ReadFileBytes(file.wstring(),v),"read movie fixture");
                return v;
            };
            const auto initial=bytes();
            p.ResetFileState();
            p.loaded_=false;
            load(file);
            p.path_=file.wstring();
            p.movie_=Edit::Movie::Open(p.path_);
            const auto before=p.movie_;
            check(before.Valid(),"track matrix found");
            p.ApplyMovieEdit(MediaMenu::Mirror);
            auto disk=Edit::Movie::Open(p.path_);
            check(disk.Reflected() && disk.orientation==ComposeOrientation(before.orientation,0,true),
                  "movie persisted reflection");
            const auto after=bytes();
            check(initial.size()==after.size() && std::equal(initial.begin(),initial.begin()+before.offset,after.begin()) &&
                  std::equal(initial.begin()+before.offset+36,initial.end(),after.begin()+before.offset+36),
                  "audio, encoded frames and other atoms identical");
            p.HandleKey('Z',true,false);
            check(bytes()==initial,"Ctrl+Z restores original video byte for byte");
            p.ApplyMovieEdit(MediaMenu::Mirror);
            p.ResetFileState();
            p.movie_=Edit::Movie::Open(p.path_);
            check(p.movie_.Reflected() && p.BeginReflectedTrack(),"reopen mirrored movie");
            load(file);
            HMENU menu=p.BuildContextMenu();
            auto copies=GetSubMenu(menu,8);
            check(copies && GetMenuItemID(copies,0)==MediaMenu::CopyH264 &&
                  GetMenuItemID(copies,1)==MediaMenu::CopyLossless,"both export modes available");
            DestroyMenu(menu);
            CopyChecks(file,p.movie_);
            p.ApplyMovieEdit(MediaMenu::Mirror);
            check(!p.mirrored_ && p.Property("video-rotate")==L"no" &&
                  Edit::Movie::Open(p.path_).orientation==before.orientation,"uncheck mirror without 180-degree rotation");
            if (source==clip) check(p.Property("vf").empty(),"identity after removing horizontal mirror");
            p.HandleKey('R',false,false);
            check(Edit::Movie::Open(p.path_).orientation==ComposeOrientation(before.orientation,1,false),
                  "rotation saved on disk, respecting camera orientation");
            AutomaticMirror(p,file);
            if (source==clip) LegacyMirror(p,clip);
            p.ResetFileState();
            p.loaded_=false;
        }
        std::cout << "OK: persistent movie matrix, no changes to audio or video samples, exact undo\n";
        std::cout << "OK: mirror, reopen, unmirror, H.264 and lossless HEVC copies, cancellation and collisions\n";
    }

    static void AutomaticMirror(Player& p,const fs::path& file) {
        const auto src=file.wstring();
        const auto initial=Edit::Stamp::Read(src);
        auto count=[&]() { return std::distance(fs::directory_iterator(file.parent_path()),fs::directory_iterator{}); };
        const auto files=count();
        auto reload=[&]() {
            const auto deadline=GetTickCount64()+4000;
            while (!p.loaded_ && GetTickCount64()<deadline) { p.ProcessEvents(); Sleep(10); }
            check(p.loaded_ && p.errorText_.empty() && p.path_==src && count()==files,
                  "same name, no extra files or backups after reload");
        };
        Edit::MovieCopy::testProgress=[](Edit::MovieCopy&) {};
        p.HandleKey('H',false,false);
        check(!p.mirrored_ && initial.Matches(src) && count()==files,"cancel H restores original view");
        Edit::MovieCopy::testProgress=[](Edit::MovieCopy& job) {
            const auto until=GetTickCount64()+30000;
            while (GetTickCount64()<until && job.Poll()) Sleep(20);
            check(job.Ready() && job.Verifying() && !job.saved,"verified pixels before replacement");
        };
        {
            Edit::Handle reader(CreateFileW(src.c_str(),GENERIC_READ,FILE_SHARE_READ,nullptr,OPEN_EXISTING,0,nullptr));
            check(!!reader,"simulate a file browser holding the source open");
            auto locked=Edit::Movie::Open(src);
            check(locked.Save(src,2,locked.Encode(2))==Edit::Movie::Result::Busy,"recognize a competing reader");
            p.HandleKey('H',false,false);
            reload();
            check(initial.Matches(src) && !p.canUnmirror_ && !p.mirrored_,"locked source stays exactly as it was");
        }
        p.HandleKey('H',false,false);
        reload();
        check(!initial.Matches(src) && p.movie_.Valid() && p.movie_.orientation==1 && p.canUnmirror_ &&
              !p.mirrored_,"H replaces the original with a baked mirror");
        const auto mirrored=Edit::Stamp::Read(src);
        p.HandleKey('Z',true,false);
        reload();
        check(!p.canUnmirror_ && !mirrored.Matches(src),"Ctrl+Z applies the inverse mirror to the same file");
        p.MediaCommand(MediaMenu::Mirror);
        reload();
        check(p.canUnmirror_ && p.movie_.orientation==1,"menu and H use the same verified replacement");
        Edit::MovieCopy::testProgress={};
        std::cout << "OK: lossless in-place mirror, cancel, read lock, reload, Ctrl+Z and no duplicate\n";
    }

    static void LegacyMirror(Player& p,const fs::path& clip) {
        // The headless player is created by Playback instead of InitMpv.
        // Subscribe to the same time and pause notifications as the real player.
        check(video::Api().observe_property(p.mpv_,1,"time-pos",MPV_FORMAT_DOUBLE)>=0 &&
              video::Api().observe_property(p.mpv_,3,"pause",MPV_FORMAT_FLAG)>=0,"observe restored playback");
        const auto src=(clip.parent_path()/L"legacy.mp4").wstring();
        fs::copy_file(clip,src);
        auto old=Edit::Movie::Open(src);
        check(old.Save(src,2,old.Encode(2))==Edit::Movie::Result::Saved,"prepare mirror tag from earlier version");
        std::wstring error;
        check(p.Open(p.parent_,src,p.dpi_,10,true,error,.417,true),"resume legacy video");
        auto wait=[&]() {
            const auto deadline=GetTickCount64()+4000;
            while (!p.loaded_ && GetTickCount64()<deadline) { p.ProcessEvents(); Sleep(10); }
            check(p.loaded_ && p.path_==src && p.paused_,"legacy video paused in place");
        };
        wait();
        const auto seekEnd=GetTickCount64()+4000;
        while (std::abs(p.Position()-.417)>.09 && GetTickCount64()<seekEnd) { p.ProcessEvents(); Sleep(10); }
        check(p.Paused() && std::abs(p.Position()-.417)<.09,"resume playback at previous frame while paused");
        const auto until=GetTickCount64()+4000;
        while (InputAlpha(p)!=1 && GetTickCount64()<until) { p.ProcessEvents(); Sleep(5); }
        check(InputAlpha(p)==1,"paused first frame also removes the cover");
        auto menu=p.BuildContextMenu();
        check(GetMenuState(menu,MediaMenu::FixMirror,MF_BYCOMMAND)!=UINT(-1),"offer to bake the existing reflection");
        DestroyMenu(menu);
        Edit::MovieCopy::testProgress=[](Edit::MovieCopy& job) {
            const auto until=GetTickCount64()+30000;
            while (GetTickCount64()<until && job.Poll()) Sleep(20);
            check(job.Ready(),"verified legacy mirror");
        };
        p.MediaCommand(MediaMenu::FixMirror);
        Edit::MovieCopy::testProgress={};
        wait();
        menu=p.BuildContextMenu();
        check(p.movie_.orientation==1 && !p.mirrored_ && GetMenuState(menu,MediaMenu::FixMirror,MF_BYCOMMAND)==UINT(-1),
              "baked mirror needs no further metadata correction");
        DestroyMenu(menu);
        std::cout << "OK: legacy mirror converted in place without another flip\n";
    }
};
