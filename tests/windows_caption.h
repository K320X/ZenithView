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
        ZenithViewApp app;
        const auto inst = GetModuleHandleW(nullptr);
        HWND root = CreateWindowExW(WS_EX_NOACTIVATE, L"STATIC", L"", WS_POPUP,
                                    123, 87, 1000, 660, nullptr, nullptr, inst, nullptr);
        check(root != nullptr, "hidden test parent");
        PinWindowChecks(root);
        WNDCLASSW cls{};
        cls.hInstance = inst;
        cls.lpfnWndProc = ZenithViewApp::StaticWndProc;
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
            MINMAXINFO limits{};
            SendMessageW(photo,WM_GETMINMAXINFO,0,reinterpret_cast<LPARAM>(&limits));
            const auto min=limits.ptMinTrackSize;
            const ViewerBar::Layout compact(player.Dip(min.x),player.Dip(min.y));
            check(min.x==MulDiv(528,dpi,96) && min.y==MulDiv(297,dpi,96) && !compact.stacked &&
                  compact.Common(27).top==compact.Middle(130).top && compact.Common(569).right<player.Dip(min.x),
                  "minimum fits one complete 16:9 toolbar at the monitor DPI");
            RECT area{};
            GetClientRect(photo,&area);
            const int grip=MulDiv(8,dpi,96);
            auto corner=[&](int x,int y,int expected) {
                POINT sp{x,y};
                ClientToScreen(photo,&sp);
                const auto point=MAKELPARAM(sp.x,sp.y);
                check(SendMessageW(photo,WM_NCHITTEST,0,point)==expected,"photo resize corner");
                check(SendMessageW(player.topWnd_,WM_NCHITTEST,0,point)==HTTRANSPARENT &&
                      player.host_.frameHitTest({x,y})==expected,"video overlay leaves corner to resize");
            };
            corner(grip,grip,HTTOPLEFT);
            corner(area.right-grip,grip,HTTOPRIGHT);
            corner(grip,area.bottom-grip,HTBOTTOMLEFT);
            corner(area.right-grip,area.bottom-grip,HTBOTTOMRIGHT);
            check(player.HitItem(Player::Part::Top,player.Dip(area.right-grip),player.Dip(grip))==Player::ItemNone,
                  "the corner cannot start a Close press");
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
                    if (button==22) {
                        down(button);
                        SendMessageW(h,WM_LBUTTONUP,0,point(8,8));
                        idle();
                    }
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
        AudioPlayback(app,player,photoPath,clip);
        PhotoTree(app,photoPath,clip);
        app.video_.reset();
        DestroyWindow(root);
    }

    static void PlayerWindows(const fs::path& photo,const fs::path& movie,const fs::path& mobile) {
        // Replicate Explorer opening a second copy, but only with the test
        // binary. Other builds must never receive fixture paths.
        MSG msg{};
        while (PeekMessageW(&msg,nullptr,WM_QUIT,WM_QUIT,PM_REMOVE)) {}
        const auto inst=GetModuleHandleW(nullptr);
        WNDCLASSW cls{};
        cls.hInstance=inst;
        cls.lpfnWndProc=ZenithViewApp::StaticWndProc;
        cls.lpszClassName=ZENITH_WINDOW;
        check(RegisterClassW(&cls),"player window class");
        ZenithViewApp app;
        app.settings_.videoMuted=true;
        check(SUCCEEDED(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED,app.d2dFactory_.GetAddressOf())),
              "music window resources");
        const HWND h=CreateWindowExW(0,ZENITH_WINDOW,L"Test",WS_OVERLAPPEDWINDOW|WS_CLIPCHILDREN,
                                      30,30,840,560,nullptr,nullptr,inst,&app);
        check(h && !IsWindowVisible(h),"hidden music window");
        const auto folder=movie.parent_path()/L"audio";
        const auto first=folder/L"Sonido de prueba.MP3";
        const auto second=folder/L"Sonido de prueba.wav";
        const auto other=movie.parent_path()/L"otra carpeta"/L"03 canción & prueba.AIFF";
        fs::create_directories(other.parent_path());
        fs::copy_file(folder/L"Sonido de prueba.AIFF",other);
        fs::copy_file(second,other.parent_path()/L"02 canción.wav");
        auto waitMusic=[&](const fs::path& expected,bool paused=false) {
            const auto deadline=GetTickCount64()+5000;
            while (GetTickCount64()<deadline) {
                while (PeekMessageW(&msg,h,MediaOpen::Play,MediaOpen::Play,PM_REMOVE)) DispatchMessageW(&msg);
                while (PeekMessageW(&msg,h,WM_APP_FOLDER_READY,WM_APP_FOLDER_READY,PM_REMOVE)) DispatchMessageW(&msg);
                auto& p=*app.video_;
                p.ProcessEvents();
                if (p.loaded_ && p.IsAudio() && p.Path()==expected.wstring() && p.Paused()==paused &&
                    (paused || p.Position()>.04) && app.folderFiles_.size()>1) return;
                Sleep(5);
            }
            check(false,"expected new song playing with the new list");
        };
        auto secondProcess=[&](const fs::path& path,bool forwarded,bool shift=false) {
            auto exe=zenith_setup::SelfExe();
            auto command=L"\""+exe+(shift ? L"\" --shift-open \"" : L"\" --open \"")+path.wstring()+L"\"";
            STARTUPINFOW si{sizeof(si)};
            PROCESS_INFORMATION pi{};
            check(CreateProcessW(exe.c_str(),command.data(),nullptr,nullptr,FALSE,CREATE_NO_WINDOW,
                                 nullptr,nullptr,&si,&pi)!=FALSE,"launch second file request");
            CloseHandle(pi.hThread);
            const auto end=GetTickCount64()+6000;
            while (WaitForSingleObject(pi.hProcess,5)==WAIT_TIMEOUT && GetTickCount64()<end) {
                // Dispatch synchronous WM_COPYDATA while the sender is waiting.
                PeekMessageW(&msg,nullptr,WM_NULL,WM_NULL,PM_NOREMOVE);
            }
            DWORD result=0;
            GetExitCodeProcess(pi.hProcess,&result);
            CloseHandle(pi.hProcess);
            check(result==(forwarded ? 0u : 2u),"route to the expected player in the same build");
        };
        secondProcess(first,false);
        app.OpenFromUser(first.wstring());
        waitMusic(first);
        auto& p=*app.video_;
        auto engine=p.mpv_;
        check(GetPropW(h,MediaOpen::AudioProperty) && !GetPropW(h,MediaOpen::VideoProperty) &&
              app.folderFiles_.size()==4,"music advertised");
        secondProcess(photo,false);
        secondProcess(movie,false);
        secondProcess(folder/L"missing.mp3",false);
        std::wstring bad=movie.wstring();
        COPYDATASTRUCT data{MediaOpen::AudioRequest,(DWORD)((bad.size()+1)*sizeof(wchar_t)),bad.data()};
        check(!SendMessageW(h,WM_COPYDATA,(WPARAM)h,(LPARAM)&data),"reject video in audio message");
        data.cbData=3;
        check(!SendMessageW(h,WM_COPYDATA,(WPARAM)h,(LPARAM)&data),"reject malformed payload");
        p.ToggleList();
        const bool list=p.ListVisible();
        secondProcess(second,true,true); // Shift never starts a second music player
        waitMusic(second);
        check(p.mpv_==engine && app.hwnd_==h && p.ListVisible()==list && p.muted_ &&
              app.folderFiles_.at(app.currentIndex_)==second.wstring(),"reuse engine, list, mute and window");
        app.LoadCurrentIndex(false,0,true);
        waitMusic(second,true);
        app.ToggleCompact();
        const int position=app.mini_.position;
        secondProcess(first,true);
        secondProcess(other,true);
        waitMusic(other);
        check(app.hwnd_==h && app.mini_.active && app.mini_.position==position && p.mpv_==engine &&
              app.folderFiles_.size()==2 && app.currentIndex_==1 && app.audioQueue_.current==1,
              "last request wins, resumes paused audio in place and switches folder");
        while (PeekMessageW(&msg,h,WM_APP_VIDEO_NAV,WM_APP_VIDEO_NAV,PM_REMOVE)) {}
        Updates::Panel::testPrompt=[&](Updates::Panel& panel){
            SendMessageW(h,WM_APP_VIDEO_NAV,2,123);
            check(app.deferredAudioEnd_==123 && p.Path()==other.wstring(),"defer song end during prompt");
            panel.Key(VK_ESCAPE,0);
        };
        SendMessageW(h,WM_KEYDOWN,VK_DELETE,0);
        check(app.mini_.active && fs::exists(other) && p.Path()==other.wstring(),"compact cancel restores song");
        check(!app.deferredAudioEnd_ && PeekMessageW(&msg,h,WM_APP_VIDEO_NAV,WM_APP_VIDEO_NAV,PM_REMOVE) &&
              msg.wParam==2 && msg.lParam==123,"resume deferred playlist navigation after cancel");
        Updates::Panel::testPrompt=[&](Updates::Panel& panel){
            SendMessageW(h,WM_APP_VIDEO_NAV,2,124);
            secondProcess(first,true);
            check(panel.Active(),"new song waits for the dialog event loop");
            check(PeekMessageW(&msg,h,MediaOpen::Play,MediaOpen::Play,PM_REMOVE)!=FALSE,"posted song request");
            DispatchMessageW(&msg);
            check(!panel.Active(),"song request dismisses the old dialog");
        };
        check(!app.ConfirmDelete(other.wstring()),"a new song cancels the previous question");
        check(!app.deferredAudioEnd_ && !PeekMessageW(&msg,h,WM_APP_VIDEO_NAV,WM_APP_VIDEO_NAV,PM_REMOVE),
              "song selection takes priority over deferred navigation");
        waitMusic(first);
        check(app.mini_.active && fs::exists(other) && p.Path()==first.wstring(),"new song after delete prompt");
        Updates::Panel::testPrompt={};
        app.ToggleCompact();
        std::cout<<"OK: independent processes, one playing song even with Shift, normal and compact, paused, last request and other folder\n";

        auto waitVideo=[&](ZenithViewApp& viewer,const fs::path& expected,bool paused=false) {
            const auto deadline=GetTickCount64()+5000;
            auto window=viewer.hwnd_;
            while (GetTickCount64()<deadline) {
                while (PeekMessageW(&msg,window,MediaOpen::Play,MediaOpen::Play,PM_REMOVE)) DispatchMessageW(&msg);
                while (PeekMessageW(&msg,window,WM_APP_FOLDER_READY,WM_APP_FOLDER_READY,PM_REMOVE)) DispatchMessageW(&msg);
                auto& player=*viewer.video_;
                player.ProcessEvents();
                if (player.loaded_ && !player.IsAudio() && player.Path()==expected.wstring() &&
                    player.Paused()==paused && (paused || player.Position()>.04) &&
                    viewer.folderFiles_.size()>1 && player.Property("path")==expected.wstring()) return;
                Sleep(5);
            }
            check(false,"expected video playing in the selected window");
        };
        app.OpenPathFast(movie.wstring(),false,0,true);
        waitVideo(app,movie,true);
        check(!GetPropW(h,MediaOpen::AudioProperty) && GetPropW(h,MediaOpen::VideoProperty),"only video advertised");
        secondProcess(first,false);
        secondProcess(photo,false);
        secondProcess(movie.parent_path()/L"missing.mp4",false);
        bad=first.wstring();
        data={MediaOpen::VideoRequest,(DWORD)((bad.size()+1)*sizeof(wchar_t)),bad.data()};
        check(!SendMessageW(h,WM_COPYDATA,(WPARAM)h,(LPARAM)&data),"reject music in video message");
        secondProcess(mobile,true);
        waitVideo(app,mobile);
        check(p.mpv_==engine && app.hwnd_==h && p.muted_ && app.folderFiles_.at(app.currentIndex_)==mobile.wstring(),
              "paused video replaced in the same window and gallery with mute preserved");
        const auto elsewhere=other.parent_path()/L"04 vídeo & prueba.MP4";
        fs::copy_file(movie,elsewhere);
        fs::copy_file(photo,other.parent_path()/L"05 prueba.jpg");
        secondProcess(movie,true);
        secondProcess(elsewhere,true);
        waitVideo(app,elsewhere);
        check(app.folderFiles_.size()==2 && app.currentIndex_==0 && p.mpv_==engine,
              "last request wins and changes the mixed gallery");
        Updates::Panel::testPrompt=[&](Updates::Panel& panel) {
            secondProcess(movie,false);
            check(panel.Active() && app.incomingMedia_.empty(),"external video never cancels an export");
            panel.Key(VK_ESCAPE,0);
        };
        Dialogs::Show(h,{Dialogs::Kind::Progress,L"Prueba",L"Vídeo",L"Cancelar"});
        Updates::Panel::testPrompt={};
        check(!MediaOpen::Launch{}.Forward(movie.wstring(),h),"explicit in-app video stays in its target");
        secondProcess(movie,false,true);
        check(app.incomingMedia_.empty() && p.Path()==elsewhere.wstring(),"Shift leaves the original alone");

        // The non-forwarded launch gets its own window. Make the test window
        // hidden so no other desktop or player receives the simulated clicks.
        ZenithViewApp extra;
        extra.settings_.videoMuted=true;
        extra.d2dFactory_=app.d2dFactory_;
        const HWND h2=CreateWindowExW(0,ZENITH_WINDOW,L"Test 2",WS_OVERLAPPEDWINDOW|WS_CLIPCHILDREN,
                                     50,50,840,560,nullptr,nullptr,inst,&extra);
        check(h2 && !IsWindowVisible(h2),"second video window");
        extra.OpenPathFast(movie.wstring(),false,0,true);
        waitVideo(extra,movie,true);
        secondProcess(mobile,true);
        waitVideo(extra,mobile);
        check(p.Path()==elsewhere.wstring() && app.incomingMedia_.empty(),"most recent video receives the next launch");
        SendMessageW(h,WM_ACTIVATE,WA_ACTIVE,0);
        secondProcess(movie,true);
        waitVideo(app,movie);
        check(extra.video_->Path()==mobile.wstring() && extra.incomingMedia_.empty(),"reactivated window wins");
        app.OpenPathFast(photo.wstring());
        check(!GetPropW(h,MediaOpen::AudioProperty) && !GetPropW(h,MediaOpen::VideoProperty) &&
              !app.VideoActive(),"stop routing on photo");
        secondProcess(movie,true);
        waitVideo(extra,movie);
        check(app.image_.path==photo.wstring() && app.incomingMedia_.empty(),"a photo never gets replaced");
        extra.CloseVideo();
        DestroyWindow(h2);
        secondProcess(movie,false);
        secondProcess(first,false);
        app.CloseVideo();
        DestroyWindow(h);
        UnregisterClassW(ZENITH_WINDOW,inst);
        std::cout<<"OK: video reuse, Shift bypass, two windows, last activation, gallery, export, music and photo isolation\n";
    }

    static void PinWindowChecks(HWND root) {
        // Use a real hidden top-level window. A child cannot become topmost.
        ZenithViewApp sample;
        sample.hwnd_=root;
        video::VideoMode video(sample.MakeVideoHost());
        video.parent_=root;
        auto marked=[](HMENU menu) {
            const auto state=GetMenuState(menu,MediaMenu::PinWindow,MF_BYCOMMAND);
            DestroyMenu(menu);
            check(state!=UINT(-1),"pin command present");
            return (state&MF_CHECKED)!=0;
        };
        RECT before{},after{};
        GetWindowRect(root,&before);
        check(!marked(sample.BuildPhotoMenu()),"welcome starts unpinned");
        sample.image_.frames.emplace_back();
        sample.PhotoCommand(MediaMenu::PinWindow);
        check(MediaMenu::Pinned(root) && marked(sample.BuildPhotoMenu()) && marked(video.BuildContextMenu()),
              "Windows topmost shared from photo to video");
        video.MediaCommand(MediaMenu::PinWindow);
        GetWindowRect(root,&after);
        check(!MediaMenu::Pinned(root) && !marked(sample.BuildPhotoMenu()) &&
              EqualRect(&before,&after) && !IsWindowVisible(root),"unpin in video without moving or showing");
        AudioMini::Window mini;
        const auto bounds=AudioMini::Window::Bounds({-1920,40,0,1080},144,5000);
        check(bounds.left==-1213 && bounds.right==-706 && bounds.top==40 && bounds.bottom==88,
              "compact centre on monitor with a negative horizontal origin and top taskbar");
        check(mini.Enter(root,96,5000) && MediaMenu::Pinned(root),"compact pins the existing window");
        const auto expected=AudioMini::Window::Bounds(mini.work,96,5000);
        GetWindowRect(root,&after);
        check(EqualRect(&after,&expected),"first compact opening centred at top");
        HRGN outline=CreateRectRgn(0,0,1,1);
        check(outline && GetWindowRgn(root,outline)==COMPLEXREGION &&
              !PtInRegion(outline,0,0) && PtInRegion(outline,169,31),"compact draws its own rounded outline");
        RECT outer{};
        GetRgnBox(outline,&outer);
        check(outer.left==0&&outer.top==0&&outer.right==338&&outer.bottom==32,"compact outline stays inside 338x32");
        BOOL nativeFrame=FALSE;
        if(SUCCEEDED(DwmGetWindowAttribute(root,DWMWA_NCRENDERING_ENABLED,&nativeFrame,sizeof(nativeFrame))))
            check(!nativeFrame,"no full Windows frame in compact mode");
        mini.Slide(root,mini.work.left-100);
        GetWindowRect(root,&after);
        check(after.left==mini.work.left && after.top==mini.work.top && mini.position==0,"compact left edge");
        mini.Slide(root,mini.work.right+100);
        GetWindowRect(root,&after);
        check(after.right==mini.work.right && after.top==mini.work.top && mini.position==10000,"compact right edge");
        mini.Leave(root);
        check(GetWindowRgn(root,outline)==ERROR,"normal window has no compact clipping");
        DeleteObject(outline);
        GetWindowRect(root,&after);
        check(EqualRect(&before,&after) && !MediaMenu::Pinned(root) && !IsWindowVisible(root),
              "compact exit restores placement and pin state");
        check(std::wstring(ZenithViewApp::DeleteQuestion(L"one.jpg"))==L"¿Deseas eliminar esta foto?" &&
              std::wstring(ZenithViewApp::DeleteQuestion(L"two.mp4"))==L"¿Deseas eliminar este vídeo?" &&
              std::wstring(ZenithViewApp::DeleteQuestion(L"three.wav"))==L"¿Deseas eliminar esta canción?",
              "media-specific delete confirmation");
        video.parent_=sample.hwnd_=nullptr;
        std::cout << "OK: pin and unpin the same window from photo and video menus\n";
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

    static void Photo(ZenithViewApp& app) {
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
        app.setup_ = ZenithViewApp::Setup::Offer;
        check(!app.AnimateWelcome(),"hidden welcome does not run an animation timer");
        check(Welcome::Twinkle(0,0,.5f)<.01f && Welcome::Twinkle(725,0,.5f)>.99f &&
              Welcome::Twinkle(0,0,4.5f)>.31f && Welcome::Twinkle(725,0,4.5f)<.69f,
              "welcome twinkle retains the small star pulse and softens large stars");
        toolbar();
        const auto backupItem=[](HMENU menu){
            wchar_t name[64]{};
            const auto n=GetMenuStringW(menu,MediaMenu::OpenIPhone,name,64,MF_BYCOMMAND);
            DestroyMenu(menu);
            return n>0 && !wcscmp(name,L"Abrir Backup de iPhone");
        };
        app.welcomeBackup_=false;
        check(!backupItem(app.BuildPhotoMenu()) && !app.MakeVideoHost().openIPhone,"no unbundled backup");
        app.welcomeBackup_=true;
        check(backupItem(app.BuildPhotoMenu()),"backup from welcome menu");
        app.image_.frames.emplace_back();
        check(backupItem(app.BuildPhotoMenu()),"backup from photo menu");
        app.PhotoCommand(MediaMenu::OpenIPhone);
        app.image_.frames.clear();
        {
            video::VideoMode media(app.MakeVideoHost());
            media.parent_=app.hwnd_;
            for(int mode=0;mode<3;++mode){
                media.audioOnly_=mode!=0;
                app.mini_.active=mode==2;
                check(backupItem(media.BuildContextMenu()),"backup from video, music and compact");
                media.MediaCommand(MediaMenu::OpenIPhone);
            }
            app.mini_.active=false;
        }
        check(actions.size()==4,"one backup dispatch per menu choice");
        for(const auto& action:actions)check(action==ButtonTarget{ToolAction::IPhoneBackup},"shared backup action");
        actions.clear();
        toolbar();
        const auto& column=app.buttons_;
        check(column.size()==3 && column[0].action==ToolAction::OpenFile && column[0].primary &&
            column[1].action==ToolAction::IPhoneBackup && !column[1].primary &&
            column[2].action==ToolAction::SetupInstall && !column[2].primary,
            "portable welcome offers open, iPhone, install in order");
        for(auto sz:{D2D1::SizeF(528,297),D2D1::SizeF(800,450),D2D1::SizeF(1280,720)}){
            auto c=app.WelcomeActions(sz);
            check(c.active && c.heading>=32 && c.sub+30<c.top && c.Button(0).bottom<c.Button(1).top &&
                c.Button(1).bottom<c.Button(2).top && c.Button(2).bottom<c.note && c.note+44<=sz.height &&
                std::abs(c.x*2+c.width-sz.width)<=1,"iPhone welcome fits visible viewport");
        }
        app.setup_ = ZenithViewApp::Setup::Working;
        app.BuildButtons();
        const auto disabled = xy(app.buttons_.front().rect);
        SendMessageW(app.hwnd_, WM_LBUTTONDOWN, MK_LBUTTON, disabled);
        SendMessageW(app.hwnd_, WM_LBUTTONUP, 0, disabled);
        check(!GetCapture() && actions.empty(), "disabled button");
        app.welcomeBackup_=false;
        app.setup_ = ZenithViewApp::Setup::None;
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
                        Player::ItemAudio, Player::ItemSpeed, Player::ItemFullscreen, Player::ItemThumbs, Player::ItemOptions}) {
            const auto other = id == Player::ItemPlay ? Player::ItemVolume : Player::ItemPlay;
            Gesture(p.bottomWnd_, Control(p, id), Control(p, other), id, actions);
        }
        p.speedMenu_ = true;
        for (auto id : {Player::ItemRate0,Player::ItemRate1,Player::ItemRate2,Player::ItemRate3,Player::ItemRate4})
            Gesture(p.bottomWnd_,Control(p,id),Control(p,Player::ItemPlay),id,actions);
        p.speedMenu_ = false;
        p.testCommands_ = nullptr;
    }

    static void PercentZoomChecks(ZenithViewApp& app, Player& p) {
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

    static void Alignment(ZenithViewApp& app, Player& p) {
        for (auto [act,id] : {std::pair{ToolAction::Prev, Player::ItemPrev}, {ToolAction::Next, Player::ItemNext},
                {ToolAction::InfoToggle, Player::ItemSpeed}, {ToolAction::ThumbsToggle, Player::ItemThumbs},
                {ToolAction::Fullscreen, Player::ItemFullscreen}, {ToolAction::MoreOptions, Player::ItemOptions}}) {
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

    static void ColorChecks(ZenithViewApp& app, Player& p) {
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
        std::cout << "OK: shared accents and contrast on 4096 colors\n";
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

    static void CanvasChecks(ZenithViewApp& app,Player& p) {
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

    static void SliderPixels(Player& p) {
        const auto dpi=p.dpi_;
        const auto volume=p.volume_;
        const bool muted=p.muted_;
        p.volume_=60;
        p.muted_=false;
        for (int scale : {96,120,144,192}) {
            p.dpi_=(float)scale;
            p.Layout();
            const auto bar=p.Bar();
            const auto slider=bar.Middle(210,74);
            const auto ink=0xff000000u|p.AccentStyle().accent;
            // Count fully covered rows away from the rounded ends and thumbs.
            auto rows=[&](const auto& layer,float x,int center) {
                const int col=p.Px(x);
                check(layer.bits && col>=0 && col<layer.w,"slider surface available");
                const auto pixels=static_cast<const unsigned*>(layer.bits);
                int n=0;
                for(int y=center-p.Px(4);y<=center+p.Px(4);++y)
                    if(y>=0 && y<layer.h && pixels[y*layer.w+col]==ink) ++n;
                return n;
            };
            const int seekRows=rows(p.timeline_,bar.Seek().left+24,p.timeline_.h/2);
            const int volRows=rows(p.bottom_,slider.left+14,p.Px((slider.top+slider.bottom)/2));
            std::cout << "Slider rows at " << scale << " dpi: seek=" << seekRows << ", volume=" << volRows << std::endl;
            check(volRows==seekRows && seekRows==p.Px(3),"same full accent thickness on volume and timeline");
            const auto pixels=static_cast<const unsigned*>(p.bottom_.bits);
            const int top=p.Px((slider.top+slider.bottom-p.SliderThickness())*.5f);
            const int x=p.Px(slider.left+14);
            const auto above=pixels[(top-1)*p.bottom_.w+x]&0xffffff;
            const auto below=pixels[(top+volRows)*p.bottom_.w+x]&0xffffff;
            check(above<Appearance::Style::Card && below>Appearance::Style::Card && below<=ViewerBar::FrameEdge,
                  "dark upper and light lower edge on the active volume rail");
            if(scale==96||scale==192){
                const auto edge=pixels[p.Px(bar.box.top)*p.bottom_.w+p.Px(bar.Seek().left+24)]&0xffffff;
                check(below==edge,"volume lower edge matches the frame directly below the timeline");
            }
        }
        p.volume_=volume;
        p.muted_=muted;
        p.dpi_=dpi;
    }

    static void Overlay(ZenithViewApp& app, Player& p) {
        p.DestroyWindows();
        check(p.CreateDeviceIndependent(),"create Direct2D resources");
        check(p.CreateWindows(),"create native overlays");
        CanvasChecks(app,p);
        app.settings_.showThumbnails=true;
        p.loaded_=p.paused_=true;
        p.duration_=13; p.timePos_=4;
        p.hudMotion_.Reset(1); p.hudAlpha_=1;
        SliderPixels(p);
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
        check(GetMenuState(menu,MediaMenu::PhotoFolders,MF_BYCOMMAND)==MF_ENABLED,"subfolders on photo and video menus");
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

    static void PromptChecks(ZenithViewApp& app) {
        using Kind=Dialogs::Kind;
        using Panel=Updates::Panel;
        auto h=app.hwnd_;
        const auto initial=app.accent_;
        app.accent_=Appearance::Style(0x40b8ae);
        auto inside=[&](Panel& p) {
            check(p.Active() && IsChild(h,p.card_.hwnd) && IsChild(h,p.shade_) && !GetWindow(h,GW_OWNER) &&
                  p.style_.accent==app.accent_.accent,"integrated dialog and current accent");
            for (float dpi : {96.f,120.f,144.f,192.f}) {
                p.Layout(dpi);
                RECT pos{}, area{};
                GetClientRect(h,&area); GetWindowRect(p.card_.hwnd,&pos);
                MapWindowPoints(nullptr,h,(POINT*)&pos,2);
                check(std::abs(pos.left+pos.right-area.right)<=1 && std::abs(pos.top+pos.bottom-area.bottom)<=1 &&
                      pos.left>=0 && pos.top>=0 && p.card_.presentedAlpha==255,"centered dialog at all DPI");
            }
            p.Layout(app.dpi_);
            p.Draw(p.entered_+1100);
        };
        auto click=[&](Panel& p,int id,bool hit) {
            auto b=p.Button(id);
            const auto xy=MAKELPARAM((int)((p.Pad+(b.left+b.right)/2)*p.scale_),
                                     (int)((p.Pad+(b.top+b.bottom)/2)*p.scale_));
            const auto card=p.card_.hwnd;
            SendMessageW(card,WM_LBUTTONDOWN,MK_LBUTTON,xy);
            check(GetCapture()==card && p.Active(),"dialog actions wait for release");
            SendMessageW(card,WM_LBUTTONUP,0,hit ? xy : MAKELPARAM(-1,-1));
        };
        for (auto file:{L"uno.jpg",L"720p.MOV",L"mi canción.wav"}) {
            Panel::testPrompt=[&](Panel& p) {
                inside(p);
                check(p.Is(Kind::Delete) && p.title_==ZenithViewApp::DeleteQuestion(file) && p.detail_==file &&
                      p.focus_==2 && p.action_==L"Eliminar" && p.ButtonCount()==2,"safe delete defaults and filename");
                click(p,1,false);
                check(p.Active(),"releasing outside never deletes");
                p.Key(VK_RETURN,0);
            };
            check(!app.ConfirmDelete(file),"default Enter cancels delete");
        }
        Panel::testPrompt=[&](Panel& p){click(p,1,true);};
        check(app.ConfirmDelete(L"test.mp3"),"only a confirmed action returns true without deleting any fixture");
        Panel::testPrompt=[&](Panel& p){p.Key(VK_ESCAPE,0);};
        check(!app.ConfirmDelete(std::wstring(220,L'a')+L".jpg"),"escape and long name");
        Panel::testPrompt=[&](Panel& p){
            check(p.Is(Kind::Overwrite) && p.ButtonCount()==3 && p.focus_==2 && p.extraHeight_>0,
                  "all quality warnings and three overwrite choices");
            click(p,3,true);
        };
        check(app.ConfirmOverwrite(L"Uno\nDos\nTres\nCuatro")==ZenithViewApp::OverwriteChoice::Overwrite,"overwrite explicit");
        Panel::testPrompt=[&](Panel& p){click(p,1,true);};
        check(app.ConfirmOverwrite(L"JPEG")==ZenithViewApp::OverwriteChoice::Copy,"save copy");
        Panel::testPrompt=[&](Panel& p){
            check(p.edit_ && IsChild(h,p.edit_) && p.validHex_,"editable color integrated in viewer");
            SetWindowTextW(p.edit_,L"bad input");
            p.Choose(1);
            check(!p.validHex_ && p.Active(),"invalid hex disables apply");
            SetWindowTextW(p.edit_,L"#ff4017");
            check(p.validHex_ && p.style_.accent==Appearance::ZenithOrange,"live hex preview");
            click(p,1,true);
        };
        check(Appearance::Picker{Appearance::Sky}.Show(h)==Appearance::ZenithOrange &&
              app.accent_.accent==0x40b8ae,"only return the chosen color, no edits during preview");
        for (auto k:{Kind::Confirm,Kind::Error,Kind::Info,Kind::Success}) {
            Panel::testPrompt=[&](Panel& p){inside(p); p.Key(VK_ESCAPE,0);};
            check(Dialogs::Show(h,{k,L"Prueba",L"Texto"})==Dialogs::Cancel,"discard dialog");
        }
        Dialogs::Prompt progress{Kind::Progress,L"Guardando una copia",L"Verificación",L"Cancelar"};
        int ticks=0;
        progress.poll=[&](auto& job){job.percent=50*++ticks;return ticks<2;};
        Panel::testPrompt=[&](Panel& p){inside(p); p.Tick();check(p.Active() && p.prompt_->percent==50,"first progress");p.Tick();};
        Dialogs::Show(h,progress);
        check(ticks==2 && !app.updatePanel_.Active(),"completion closes progress panel");
        Panel::testPrompt={};
        app.accent_=initial;
        std::cout<<"OK: integrated delete, overwrite, progress, alerts and color editor at four DPI scales\n";
    }

    static void UpdatePanelChecks(ZenithViewApp& app) {
        PromptChecks(app);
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
        panel.Progress(zenith_setup::InstallStep::Shortcut);
        SendMessageW(h,WM_KEYDOWN,VK_ESCAPE,0);
        SendMessageW(h,WM_KEYDOWN,VK_RETURN,0);
        check(panel.Active() && !panel.Hit(buttonPoint(1)) && panel.action_.empty() &&
              panel.step_.find(L"Inicio")!=panel.step_.npos,"installation has no hidden state");
        panel.EndInstall(L"Error de prueba");
        SendMessageW(h,Updates::ShowPanel,(WPARAM)S::InstallError,0);
        check(panel.detail_==L"Error de prueba" && panel.Choice(),"visible setup failure with retry");
        click(2,true);
        check(!panel.Active(),"continue using the portable after a failure");
        auto& notice=app.VideoActive() ? app.video_->toastText_ : app.toastText_;
        notice.clear();
        MSG msg{};
        {
            Edit::Handle out(INVALID_HANDLE_VALUE),in(INVALID_HANDLE_VALUE);
            check(CreatePipe(&panel.background_.status,&out.h,nullptr,0) &&
                  CreatePipe(&in.h,&panel.background_.answer,nullptr,0),"current background pipes");
            panel.backgroundAuto_=true;
            panel.backgroundState_=S::Checking;
            char current[20]="U";
            check(WriteFile(out.h,current,20,&bytes,nullptr) && bytes==20,"background up to date");
            SendMessageW(h,WM_TIMER,Updates::BackgroundTimer,0);
            check(!panel.Active() && notice.empty() && !panel.pending_.answer &&
                  !PeekMessageW(&msg,h,Updates::ShowPanel,Updates::ShowPanel,PM_REMOVE),
                  "up to date stays silent");
        }
        Edit::Handle autoOut(INVALID_HANDLE_VALUE),autoIn(INVALID_HANDLE_VALUE);
        check(CreatePipe(&panel.background_.status,&autoOut.h,nullptr,0) &&
              CreatePipe(&autoIn.h,&panel.background_.answer,nullptr,0),"background pipes");
        panel.backgroundAuto_=true;
        panel.backgroundState_=S::Checking;
        char ready[20]="R1.4.0";
        check(WriteFile(autoOut.h,ready,20,&bytes,nullptr) && bytes==20,"background ready");
        panel.PollBackground(h,false);
        check(!panel.Active() && panel.pending_.answer && !panel.noticePending_,
              "automatic download stays pending silently during an edit");
        SendMessageW(h,WM_TIMER,Updates::BackgroundTimer,0);
        check(!panel.Active() && notice.empty() &&
              !PeekMessageW(&msg,h,Updates::ShowPanel,Updates::ShowPanel,PM_REMOVE),
              "no automatic popup or toast even after the edit ends");
        SendMessageW(h,Updates::ShowPanel,(WPARAM)S::Checking,0);
        check(panel.Active() && panel.state_==S::Ready && panel.pendingVersion_==L"1.4.0",
              "manual check can still restart after a silent download");
        click(2,true);
        panel.pending_.Close();
        Edit::Handle hiddenOut(INVALID_HANDLE_VALUE),hiddenIn(INVALID_HANDLE_VALUE);
        check(CreatePipe(&panel.background_.status,&hiddenOut.h,nullptr,0) &&
              CreatePipe(&hiddenIn.h,&panel.background_.answer,nullptr,0),"hidden manual pipes");
        panel.backgroundAuto_=false;
        panel.backgroundState_=S::Verifying;
        check(WriteFile(hiddenOut.h,ready,20,&bytes,nullptr) && bytes==20,"hidden download ready");
        panel.PollBackground(h,false);
        check(panel.noticePending_&&!panel.Active(),"hidden manual download waits for the edit");
        SendMessageW(h,WM_TIMER,Updates::BackgroundTimer,0);
        check(PeekMessageW(&msg,h,Updates::ShowPanel,Updates::ShowPanel,PM_REMOVE)&&msg.wParam==(WPARAM)S::Ready,
              "manual download still offers restart or install on close");
        DispatchMessageW(&msg);
        check(panel.Active()&&panel.state_==S::Ready,"manual result opens in the viewer");
        click(2,true);
        panel.pending_.Close();
        std::cout << "OK: integrated " << (app.VideoActive() ? "video" : "photo")
                  << " update panel, DPI, motion, consent, progress and keyboard\n";
    }

    static void PhotoTree(ZenithViewApp& app,const fs::path& jpg,const fs::path& mp4) {
        const auto root=jpg.parent_path()/L"Móvil con fechas";
        const auto blank=root/L"Vacía";
        fs::create_directories(blank);
        // No photos at the root. Each subfolder reuses the same ten names.
        for (int i=1;i<=100;++i) {
            auto dir=root/(L"Mes "+std::to_wstring(i));
            if (i==2) dir/=L"Día 31";
            fs::create_directories(dir);
            for (int k=1;k<=10;++k) {
                const auto dst=dir/(L"Foto "+std::to_wstring(k)+L".JPG");
                std::error_code ec;
                fs::create_hard_link(jpg,dst,ec);
                if (ec) fs::copy_file(jpg,dst);
            }
        }
        fs::copy_file(mp4,root/L"Mes 1"/L"video.mp4");
        fs::copy_file(jpg,root/L"._residuo.jpg");
        fs::copy_file(jpg,root/L"oculta.jpg");
        check(SetFileAttributesW((root/L"oculta.jpg").c_str(),FILE_ATTRIBUTE_HIDDEN),"hidden test photo");
        auto shell=[](const fs::path& path) {
            ComPtr<IShellItem> item;
            check(SUCCEEDED(SHCreateItemFromParsingName(path.c_str(),nullptr,IID_PPV_ARGS(&item))),"synthetic Shell item");
            return item;
        };
        auto pump=[&] {
            auto until=GetTickCount64()+8000;
            while (app.photoSearch_ && GetTickCount64()<until) {
                SendMessageW(app.hwnd_,WM_TIMER,TIMER_PHOTO_SEARCH,0);
                Sleep(4);
            }
            check(!app.photoSearch_,"complete asynchronous folder scan");
        };
        auto select=[&](const fs::path& path) {
            auto folder=shell(path);
            PhotoFolders::testSelection=folder.Get();
            app.PhotoCommand(MediaMenu::PhotoFolders);
            PhotoFolders::testSelection=nullptr;
            check(!!app.photoSearch_,"picker started folder search");
        };
        ComPtr<IFileOpenDialog> picker;
        FILEOPENDIALOGOPTIONS flags{};
        check(SUCCEEDED(PhotoFolders::CreatePicker(picker)) && SUCCEEDED(picker->GetOptions(&flags)) &&
              (flags&FOS_PICKFOLDERS) && !(flags&FOS_FORCEFILESYSTEM),"folder picker accepts storage without drive letters");
        wchar_t windows[MAX_PATH]{};
        check(GetSystemWindowsDirectoryW(windows,MAX_PATH)>0,"resolve Windows volume");
        const auto drive=fs::path(windows).root_path();
        const auto cache=PhotoFolders::KnownPath(FOLDERID_InternetCache);
        check(!cache.empty() && PhotoFolders::InInternetCache(cache/L"IE"/L"test") &&
              !PhotoFolders::InInternetCache(cache.wstring()+L"-gallery"),"exclude only the Internet cache tree");
        auto fallback=[&](const std::wstring& current) {
            ComPtr<IShellItem> dir;
            check(SUCCEEDED(picker->SetFolder(shell(root).Get())) &&
                  SUCCEEDED(PhotoFolders::SetStartFolder(picker.Get(),current)) &&
                  SUCCEEDED(picker->GetFolder(&dir)) && dir &&
                  fs::path(PhotoFolders::Name(dir.Get(),SIGDN_FILESYSPATH))==drive,
                  "system drive overrides a previous location for unavailable media or cache");
        };
        fallback((cache/L"IE"/L"test"/L"test.jpg").wstring());
        fallback((root/L"not present"/L"unused.png").wstring());
        fallback(std::wstring(DevicePhotos::Prefix)+L"missing");
        app.folderFiles_.clear();
        app.LoadCurrentIndex();
        auto menu=app.BuildPhotoMenu();
        check(GetMenuState(menu,MediaMenu::PhotoFolders,MF_BYCOMMAND)==MF_ENABLED,"subfolders on welcome screen");
        DestroyMenu(menu);
        select(root);
        check(fs::path(PhotoFolders::testStartFolder)==drive,"welcome starts at the Windows drive root");
        pump();
        auto& list=app.folderFiles_;
        const auto one=root/L"Mes 1"/L"Foto 1.JPG";
        const auto two=root/L"Mes 2"/L"Día 31"/L"Foto 1.JPG";
        check(app.photoRoot_==root.wstring() && list.size()==1000 && app.image_.path==one.wstring() &&
              !app.image_.frames.empty() && list[9]==(root/L"Mes 1"/L"Foto 10.JPG").wstring() &&
              list[10]==two.wstring() && list.back()==(root/L"Mes 100"/L"Foto 10.JPG").wstring(),
              "1000 photos, natural order, nested paths and repeated names, excluding videos");
        for (int i=0;i<10;++i) SendMessageW(app.hwnd_,WM_KEYDOWN,VK_NEXT,0);
        check(app.image_.path==two.wstring() && app.BuildTopHeaderText().find(L"Día 31")!=std::wstring::npos,
              "Page Down crosses folders with source label");
        app.PhotoCommand(MediaMenu::PhotoFolders);
        check(PhotoFolders::testStartFolder==two.parent_path().wstring() && app.image_.path==two.wstring(),
              "picker follows the nested photo instead of the gallery root");
        SendMessageW(app.hwnd_,WM_KEYDOWN,VK_PRIOR,0);
        check(app.currentIndex_==9 && app.image_.path==list[9],"Page Up returns across boundary");
        auto stayed=app.image_.path;
        app.PhotoCommand(MediaMenu::PhotoFolders);
        check(!app.photoSearch_ && list.size()==1000 && app.image_.path==stayed,"dismiss picker without losing position");
        select(blank);
        pump();
        check(list.size()==1000 && app.image_.path==stayed && app.toastText_.find(L"No se encontraron")!=std::wstring::npos,
              "empty tree retains the current view");
        select(root);
        SendMessageW(app.hwnd_,WM_KEYDOWN,VK_ESCAPE,0);
        check(!app.photoSearch_ && app.image_.path==stayed,"cancel in-flight scan");
        app.PhotoCommand(MediaMenu::ExitFolders);
        check(app.photoRoot_.empty() && app.image_.path==stayed && app.folderScanThread_.joinable(),"leave gallery in current folder");
        app.folderScanThread_.join();
        app.OnFolderScanReady();
        check(list.size()==11 && list[app.currentIndex_]==stayed,"ordinary folder includes video again");
        app.PhotoCommand(MediaMenu::PhotoFolders);
        check(PhotoFolders::testStartFolder==one.parent_path().wstring(),"ordinary photo opens its own folder");
        select(root);
        app.OpenPathFast(two.parent_path().wstring());
        SendMessageW(app.hwnd_,WM_TIMER,TIMER_PHOTO_SEARCH,0);
        check(list.size()==10 && !app.photoSearch_ && app.photoRoot_.empty(),"ordinary open cancels search and ignores late replies");
        app.OpenPathFast(root.wstring());
        check(list.size()==10 && app.photoRoot_.empty(),"ordinary opening of an empty parent never descends");

        // Simulate a slow share. The next batch is available to the worker
        // but the UI has not yet consumed it when Next is pressed.
        fs::copy_file(jpg,blank/L"principal.jpg");
        fs::create_directory(blank/L"nested");
        fs::copy_file(jpg,blank/L"nested"/L"otra.jpg");
        select(blank);
        pump();
        check(list.size()==2 && list.front()==(blank/L"principal.jpg").wstring() &&
              list.back()==(blank/L"nested"/L"otra.jpg").wstring(),"include photos in the root and its children");
        app.Navigate(1);
        const auto previous=app.image_.path;
        app.photoSearch_=PhotoFolders::Search::Start({(root/L"Mes 1").wstring(),{}});
        check(!!app.photoSearch_,"start delayed batch");
        app.Navigate(1);
        check(app.image_.path==previous && app.advanceWhenReady_,"no wrap while discovery is running");
        pump();
        check(list.size()==12 && app.currentIndex_==2 && app.image_.path==one.wstring(),
              "apply pending Next exactly once when more photos arrive");

        // Exercise the same cross-apartment PIDL + stream route with a local
        // Shell item. A real portable device remains a separate hardware test.
        auto id=DevicePhotos::Identify(shell(one).Get());
        check(!!id,"Shell identity");
        auto key=DevicePhotos::Register(L"Teléfono\\202601\\Foto 1.JPG",id);
        app.fullRes_.Start(app.hwnd_,WM_APP_FULLRES_READY);
        app.photoRoot_=L"Teléfono";
        list={key};
        app.currentIndex_=0;
        app.LoadCurrentIndex();
        const auto until=GetTickCount64()+4000;
        while (app.devicePending_ && GetTickCount64()<until) { app.OnFullResReady(); Sleep(5); }
        check(!app.devicePending_ && !app.image_.frames.empty() &&
              app.BuildTopHeaderText().find(L"202601")!=std::wstring::npos,"read an ID-backed photo without importing it");
        app.PhotoCommand(MediaMenu::PhotoFolders);
        check(PhotoFolders::testStartFolder==one.parent_path().wstring() && app.image_.path==key,
              "device picker uses the parent Shell item instead of a display label");
        menu=app.BuildPhotoMenu();
        check(GetMenuState(menu,MediaMenu::Mirror,MF_BYCOMMAND)&MF_GRAYED,"device originals are read-only");
        DestroyMenu(menu);
        app.PhotoCommand(MediaMenu::ExitFolders);
        check(list.empty() && app.image_.path.empty() && !DevicePhotos::Lookup(key),"forget device IDs on exit");
        std::cout << "OK: system root, cache fallback, current photo and Shell parent, 100 folders x 10 photos, order and cancel\n";
    }

    static void CompactAudio(ZenithViewApp& app,Player& p) {
        // Use the real audio layers on the hidden child without changing its parent.
        // PinWindowChecks exercises the native frame on a top-level test window.
        RECT normal{};
        GetClientRect(app.hwnd_,&normal);
        const auto dpi=p.dpi_;
        AppSettings stale;
        stale.Load();
        app.mini_.active=true;
        app.mini_.position=7345;
        p.host_.rememberMini();
        check(stale.Save(),"save unrelated settings from a stale window");
        AppSettings fresh;
        fresh.Load();
        check(fresh.miniPosition==7345,"compact position survives restart and unrelated saves");
        auto menu=p.BuildContextMenu();
        for (auto id : {9,10,11,12,13,14,15,16,20,24})
            check(GetMenuState(menu,id,MF_BYCOMMAND)!=UINT(-1),"compact restore, centre, list, close, rates");
        check(GetMenuState(menu,MediaMenu::PhotoFolders,MF_BYCOMMAND)==UINT(-1),"compact audio hides photo folders");
        DestroyMenu(menu);
        for (int scale : {96,120,144,192}) {
            app.dpi_=p.dpi_=(float)scale;
            SetWindowPos(app.hwnd_,nullptr,0,0,p.Px(AudioMini::Width),p.Px(AudioMini::Height),
                         SWP_NOZORDER|SWP_NOMOVE|SWP_NOACTIVATE);
            p.Layout();
            const auto bar=p.Bar();
            const auto controls=p.BottomItems();
            check(bar.compact && controls.size()==7 && !p.controlsInset_ && !p.stripPx_,
                  "compact has only basic controls and no strip");
            for (const auto& it:controls) {
                if (it.id==Player::ItemSeek) continue;
                check(std::abs((it.r.top-bar.box.top)-(bar.box.bottom-it.r.bottom))<.01f &&
                      it.r.top>=bar.Seek().bottom-.01f,"buttons centred between rail and lower border");
            }
            auto options=Control(p,Player::ItemOptions);
            SendMessageW(p.bottomWnd_,WM_MOUSEMOVE,0,options);
            p.DrawBottom();
            const auto pixels=static_cast<const unsigned*>(p.bottom_.bits);
            const int column=GET_X_LPARAM(options)-p.Px(6);
            int first=p.bottom_.h, last=-1;
            for(int y=0;y<p.bottom_.h;++y) {
                if(pixels[y*p.bottom_.w+column]!=0xff42454a) continue;
                first=(std::min)(y,first); last=y;
            }
            const int upper=first-p.Px(bar.box.top), lower=p.Px(bar.box.bottom)-last-1;
            check(last>first && upper>0 && std::abs(upper-lower)<=1,"rendered hover margins balanced");
            bool opened=false;
            MediaMenu::testSelection=[&](HMENU,POINT pt,bool anchored)->UINT {
                RECT window{};
                GetWindowRect(app.hwnd_,&window);
                opened=anchored && pt.y>window.bottom && pt.x<window.right && pt.x>window.right-p.Px(12);
                return 0;
            };
            SendMessageW(p.bottomWnd_,WM_LBUTTONDOWN,MK_LBUTTON,options);
            check(!opened && p.miniGrab_,"compact button can still start a drag");
            SendMessageW(p.bottomWnd_,WM_LBUTTONUP,0,options);
            MediaMenu::testSelection=nullptr;
            p.menuDismissTick_=0;
            check(opened,"compact More opens below the player on release");
            // Return to the original button before releasing. This is still a drag.
            RECT here{};
            GetWindowRect(app.hwnd_,&here);
            app.mini_.work={here.left,here.top,here.right,here.bottom};
            const auto play=Control(p,Player::ItemPlay);
            const auto moved=MAKELPARAM(GET_X_LPARAM(play)+p.Px(38),GET_Y_LPARAM(play));
            const bool beforeMove=p.paused_;
            SendMessageW(p.bottomWnd_,WM_LBUTTONDOWN,MK_LBUTTON,play);
            SendMessageW(p.bottomWnd_,WM_MOUSEMOVE,MK_LBUTTON,moved);
            check(p.miniMoved_,"compact motion crosses drag threshold");
            SendMessageW(p.bottomWnd_,WM_LBUTTONUP,0,play);
            check(!p.miniGrab_&&p.Compact()&&beforeMove==p.paused_,"releasing a compact drag never restores or pauses");
            auto thin=[&] {
                const auto& rail=p.timeline_;
                const auto ink=static_cast<const unsigned*>(rail.bits);
                int rows=0;
                for(int y=0;y<rail.h;++y) {
                    bool solid=false;
                    for(int x=0;x<rail.w;++x) if((ink[y*rail.w+x]>>24)>4) {solid=true;break;}
                    if(solid) ++rows;
                }
                check(rows==p.Px(2),"compact seek stays thin without a thumb or glow during drag");
            };
            thin();
            const auto start=Control(p,Player::ItemSeek);
            const auto end=MAKELPARAM(p.Px(250),p.Px(2));
            // Freeze the playback clock so any pixel change comes from the pointer.
            const bool paused=p.paused_;
            p.paused_=true;
            p.DrawBottom();
            const auto& rail=p.timeline_;
            const auto* data=static_cast<const unsigned*>(rail.bits);
            const std::vector<unsigned> idle(data,data+rail.w*rail.h);
            SendMessageW(p.bottomWnd_,WM_MOUSEMOVE,0,start);
            check(p.hoverItem_==Player::ItemSeek &&
                  std::equal(idle.begin(),idle.end(),static_cast<const unsigned*>(rail.bits)),
                  "hover leaves all compact timeline pixels unchanged");
            p.paused_=paused;
            SendMessageW(p.bottomWnd_,WM_LBUTTONDOWN,MK_LBUTTON,start);
            thin();
            SendMessageW(p.bottomWnd_,WM_MOUSEMOVE,MK_LBUTTON,end);
            check(p.draggingSeek_ && !p.miniGrab_ && p.timePos_>p.duration_*.7,"compact seek tracks pointer");
            thin();
            SendMessageW(p.bottomWnd_,WM_LBUTTONUP,0,end);
            std::cout << "OK: compact hover gaps " << upper << "/" << lower << " px at " << scale << " dpi\n";
        }
        app.mini_.active=false;
        app.dpi_=p.dpi_=dpi;
        SetWindowPos(app.hwnd_,nullptr,0,0,normal.right,normal.bottom,SWP_NOZORDER|SWP_NOMOVE|SWP_NOACTIVATE);
        p.Layout();
        check(stale.Save(false,true),"restore test compact preference");
    }

    static void QueueChecks() {
        using namespace AudioView;
        ListMotion motion;
        motion.Aim(true,100);
        for(int i=101;i<=500;++i){
            double before=motion.value;
            motion.Tick(i);
            check(motion.value>before && motion.value<=1,"monotone list easing");
        }
        check(motion.value==1 && ListMotion::Curve(.95)>.999,"slow logarithmic landing in 400ms");
        motion.Aim(false,510);motion.Tick(567);
        double before=motion.value;
        motion.Aim(true,567);
        check(motion.value==before && before>0 && before<1,"reverse the closing list in place");
        motion.Tick(605);motion.Aim(false,605);
        check(motion.value>before && motion.to==0,"reverse again in mid-flight");
        motion.Tick(1005);
        check(!motion.Moving()&&!motion.value,"list settles exactly");
        Scene scene;
        for(const auto dims:{SIZE{528,297},SIZE{640,360},SIZE{880,535},SIZE{1920,1080}}){
            scene.motion={};
            scene.motion.Aim(true,100);
            scene.motion.Tick(500);
            scene.Measure(float(dims.cx),float(dims.cy));
            check(scene.capacity>=3*Scene::Row && std::fmod(scene.capacity,Scene::Row)==0 &&
                  scene.bottom<=scene.Limit() && scene.first+scene.capacity==scene.bottom,
                  "only complete rows at rest, controls unobscured");
            check(scene.closeY-15>=Scene::Head && scene.closeY+15<scene.top &&
                  scene.Hit(dims.cx-32,scene.closeY,10)==Scene::Close,"list close clear of window controls");
            const auto fits=size_t(scene.capacity/Scene::Row);
            check(scene.Bar(fits).travel==0 && scene.Hit(dims.cx-9,scene.first+9,fits)==0,
                  "no scrollbar or dead zone when all songs fit");
            const auto longList=scene.Bar(10000);
            check(longList.height==16 && longList.travel>0,"minimum grip height on a long playlist");
            scene.press=Scene::ScrollThumb;
            scene.BeginScroll(longList.y+3,10000);
            scene.DragScroll(longList.y+3+longList.travel*.5f,10000);
            check(std::abs(scene.scroll-longList.range*.5f)<.1f,"off-centre grab keeps the same point under the pointer");
            scene.DragScroll(scene.first,10000);
            scene.press=-1;
            check(!scene.scroll,"clamp at the top of a long playlist");
            scene.motion.Aim(false,500);
            auto prev=scene.top;
            for(int ms=1;ms<=400;++ms){
                scene.motion.Tick(500+ms);
                scene.Measure(float(dims.cx),float(dims.cy));
                check(scene.top>=prev && scene.bottom<=scene.Limit() &&
                      scene.Hit(dims.cx-32,scene.Limit()+1,10)==-1,"sheet descends without touching the player");
                prev=scene.top;
            }
            check(!scene.SheetVisible() && scene.top-scene.hero>=scene.Limit() && scene.closeY-15>scene.Limit(),
                  "entire heading, close button and sheet park below clip");
        }
        std::cout << "OK: full rows and clear toolbar throughout 400 closing samples at four window sizes\n";
        Queue q;
        q.Reset(1,0);
        check(!q.Advance(1,true),"single song stops by default");
        q.Cycle();
        check(q.Advance(1,true)&&q.current==0,"repeat all in a single-track folder");
        q.Reset(4,3);
        check(q.Advance(1,true)&&q.current==0,"wrap on repeat all");
        q.Cycle();
        check(q.Advance(1,true)&&q.current==0&&q.Advance(1,false)&&q.current==1,"manual skip overrides repeat one");
        q.Cycle();q.Reset(10,4);q.Mix();
        for(int round=0;round<100;++round){
            bool seen[10]={};
            seen[q.current]=true;
            for(int i=1;i<10;++i){
                auto prev=q.current;
                check(q.Advance(1,true)&&!seen[q.current],"no duplicates in shuffle round");
                auto chosen=q.current;
                seen[chosen]=true;
                check(q.Advance(-1,false)&&q.current==prev&&q.Advance(1,false)&&q.current==chosen,
                      "previous and next retrace shuffled history");
            }
            auto prev=q.current;
            check(!q.Advance(1,true)&&q.Advance(1,false)&&q.current!=prev,"stop or continue into another shuffled round");
        }
        check(q.history.size()<=20,"bounded shuffle history");
        std::cout << "OK: reversible 400 ms list, repeat off/all/one, single song, 100 shuffle rounds and history\n";
    }

    static void PlaylistScroll(ZenithViewApp& app,Player& p) {
        using AudioView::Scene;
        auto& s=p.scene_;
        const auto tracks=app.folderFiles_;
        const auto dpi=p.dpi_;
        RECT normal{};
        GetClientRect(app.hwnd_,&normal);
        auto layout=[&](int w,int h){
            SetWindowPos(app.hwnd_,nullptr,0,0,w,h,SWP_NOZORDER|SWP_NOMOVE|SWP_NOACTIVATE);
            p.Layout();
            HDC dc=GetDC(p.inputWnd_);
            check(dc&&p.PaintAudio(dc),"paint audio list after resize");
            ReleaseDC(p.inputWnd_,dc);
        };
        for(int scale:{96,120,144,192}){
            app.dpi_=p.dpi_=(float)scale;
            layout(p.Px(528),p.Px(297));
            const auto bar=s.Bar(tracks.size());
            std::cout << "Playlist at " << scale << " dpi: " << s.width << "x" << s.height
                      << " DIP; capacity " << s.capacity << ", offset " << s.scroll << "/" << bar.range << std::endl;
            check(s.capacity==3*Scene::Row && bar.range==Scene::Row && !s.scroll,"four tracks in three rows");
            const int w=p.Px(s.width),y=p.Px(bar.y+6);
            const POINT grip{w-p.Px(9),y},border{w-p.Px(2),y};
            check(p.AudioHit(grip)==Scene::ScrollThumb && p.AudioHit({w-p.Px(16),y})==Scene::ScrollThumb &&
                  p.AudioHit({w-p.Px(22),y})==0,"thumb, larger catch area and separate reorder handle");
            check(!p.OnResizeBorder(grip) && p.OnResizeBorder(border) && p.AudioHit(border)==-1,
                  "right-edge resize stays available beside scrollbar");
            const auto down=MAKELPARAM(grip.x,grip.y),end=MAKELPARAM(border.x,p.Px(s.bottom+10));
            SendMessageW(p.inputWnd_,WM_LBUTTONDOWN,MK_LBUTTON,down);
            check(s.Scrolling()&&!s.scroll&&GetCapture()==p.inputWnd_,"grab thumb without jumping");
            SendMessageW(p.inputWnd_,WM_MOUSEMOVE,MK_LBUTTON,end);
            check(s.scroll==bar.range&&s.drop==-1,"captured drag over resize border reaches last row");
            SendMessageW(p.inputWnd_,WM_LBUTTONUP,0,end);
            check(!s.Scrolling()&&GetCapture()!=p.inputWnd_&&s.scroll==bar.range,"release thumb keeps position");
            POINT wheel=grip;
            ClientToScreen(p.inputWnd_,&wheel);
            p.OnWheel(WHEEL_DELTA,wheel);
            check(!s.scroll,"wheel still scrolls after drag");
            const auto page=MAKELPARAM(grip.x,p.Px(s.bottom-3));
            SendMessageW(p.inputWnd_,WM_LBUTTONDOWN,MK_LBUTTON,page);
            check(s.press==Scene::ScrollTrack&&s.scroll==bar.range,"page by clicking below thumb");
            SendMessageW(p.inputWnd_,WM_CANCELMODE,0,0);
            check(!s.scroll&&!s.Scrolling()&&app.currentIndex_==0&&app.folderFiles_==tracks&&!p.Paused(),
                  "cancel restores the list without pausing, selecting or reordering");
        }
        app.dpi_=p.dpi_=dpi;
        layout(normal.right,normal.bottom);
        std::cout << "OK: playlist thumb, resize, drag, wheel and page cancellation at four DPI scales\n";
    }

    static void AudioPlayback(ZenithViewApp& app,Player& p,const fs::path& photo,const fs::path& clip) {
        QueueChecks();
        const auto dir=clip.parent_path()/L"audio";
        const auto cover=dir/L"cover.jpg";
        fs::copy_file(photo,cover);
        const auto movie=dir/L"movie.mp4";
        fs::copy_file(clip,movie);
        auto tracks=ListImagesInDirectory((dir/L"Sonido de prueba.MP3").wstring());
        const auto gallery=ListImagesInDirectory(cover.wstring());
        check(tracks.size()==4 && gallery.size()==2 && gallery.front()==cover.wstring() &&
              gallery.back()==movie.wstring() && ListImagesInDirectory(movie.wstring())==gallery &&
              std::all_of(tracks.begin(),tracks.end(),IsAudioFile),
              "opening a track does not mix songs into the photo gallery");
        app.folderFiles_=tracks;
        app.currentIndex_=0;
        app.settings_.videoMuted=true;
        app.settings_.showThumbnails=true;
        app.SetupThumbnailsForFolder();
        auto waitFor=[&](auto ready,const char* why) {
            const auto deadline=GetTickCount64()+5000;
            while (!ready() && p.errorText_.empty() && GetTickCount64()<deadline) {
                p.ProcessEvents(); Sleep(5);
            }
            check(ready() && p.errorText_.empty(),why);
        };
        Microsoft::WRL::ComPtr<ID2D1Bitmap> reflection;
        for (size_t i=0;i<tracks.size();++i) {
            app.currentIndex_=i;
            app.LoadCurrentIndex();
            check(app.VideoActive() && p.IsAudio() && p.Path()==tracks[i],"route audio to the player");
            waitFor([&]{return p.loaded_ && p.duration_>2.9 && p.Position()>.08 &&
                               p.Integer("audio-params/samplerate")==44100;},"decode real stereo audio and advance playback");
            check(!p.CanZoom() && p.HudWanted(p.lastActivity_+4000) && InputAlpha(p)==255,
                  "audio uses an opaque backdrop and persistent controls");
            auto m=p.BuildContextMenu();
            check(GetMenuState(m,MediaMenu::Mirror,MF_BYCOMMAND)==UINT(-1) &&
                  GetMenuState(m,MediaMenu::PhotoFolders,MF_BYCOMMAND)==UINT(-1) &&
                  GetMenuState(m,MediaMenu::PinWindow,MF_BYCOMMAND)!=UINT(-1) &&
                  GetMenuState(m,MediaMenu::Info,MF_BYCOMMAND)!=UINT(-1),"audio menu excludes photo folders and video edits");
            DestroyMenu(m);
            check(!p.Details().empty() && !p.audioTitle_.empty(),"audio details");
            HDC dc=GetDC(p.inputWnd_);
            const bool painted=dc && p.PaintAudio(dc);
            if (dc) ReleaseDC(p.inputWnd_,dc);
            check(painted,"draw audio backdrop");
            check(p.scene_.vinyl.light&&p.scene_.vinyl.cut&&p.scene_.vinyl.halo&&
                  p.scene_.vinyl.grooves&&p.scene_.vinyl.sleeve,"native vinyl highlights, grooves and default cover");
            if(!i)reflection=p.scene_.vinyl.light;
            else check(reflection.Get()==p.scene_.vinyl.light.Get(),"reuse the vinyl across tracks");
            const auto point=Control(p,Player::ItemSeek);
            SendMessageW(p.bottomWnd_,WM_MOUSEMOVE,0,point);
            check(!p.hoverArmed_ && p.hoverItem_==Player::ItemSeek,"no video preview decoder for audio");
            SendMessageW(p.bottomWnd_,WM_LBUTTONDOWN,MK_LBUTTON,point);
            check(p.paused_ && std::abs(p.timePos_-p.duration_*.5)<.02,"audio seeks on press");
            SendMessageW(p.bottomWnd_,WM_LBUTTONUP,0,point);
            waitFor([&]{return !p.paused_ && p.Position()>p.duration_*.5+.03;},"resume audio after the click");
            SendMessageW(p.bottomWnd_,WM_MOUSELEAVE,0,0);
            if (!i) {
                CompactAudio(app,p);
                auto click=[&](Player::Item id){
                    const auto pt=Control(p,id);
                    SendMessageW(p.bottomWnd_,WM_LBUTTONDOWN,MK_LBUTTON,pt);
                    SendMessageW(p.bottomWnd_,WM_LBUTTONUP,0,pt);
                };
                click(Player::ItemShuffle);check(app.audioQueue_.shuffle,"activate shuffle via audio button");
                click(Player::ItemShuffle);
                click(Player::ItemRepeat);click(Player::ItemRepeat);
                check(!app.audioQueue_.shuffle&&app.audioQueue_.repeat==AudioView::Repeat::One,"repeat one via audio button");
                click(Player::ItemThumbs);
                check(p.ListVisible() && app.settings_.showThumbnails,"playlist independent from the photo strip");
                p.scene_.motion.Tick(ViewerBar::Milliseconds()+401);
                PlaylistScroll(app,p);
                auto coord=[&](float x,float y){return MAKELPARAM(p.Px(x),p.Px(y));};
                auto row=[&](int i){return coord(110,p.scene_.first+18+36*i);};
                auto drag=[&](LPARAM a,LPARAM b){
                    SendMessageW(p.inputWnd_,WM_LBUTTONDOWN,MK_LBUTTON,a);
                    SendMessageW(p.inputWnd_,WM_MOUSEMOVE,MK_LBUTTON,b);
                    SendMessageW(p.inputWnd_,WM_LBUTTONUP,0,b);
                };
                drag(row(0),row(1));
                check(app.currentIndex_==1&&app.folderFiles_[1]==tracks[0]&&p.Path()==tracks[0],"drag a row without changing song");
                drag(row(1),row(0));
                check(app.currentIndex_==0&&app.folderFiles_==tracks,"restore row order");
                auto& s=p.scene_;
                const auto edge=coord(s.cx+s.radius*.7f,s.cy);
                check(p.AudioCursor({p.Px(s.cx),p.Px(s.cy)})==IDC_ARROW,"normal arrow over the vinyl");
                SendMessageW(p.inputWnd_,WM_LBUTTONDOWN,MK_LBUTTON,edge);
                const auto initial=p.Position();
                check(s.grabbing&&p.Paused(),"grab disc pauses playback");
                check(p.AudioCursor({p.Px(110),p.Px(s.first+18)})==IDC_ARROW,"normal arrow while turning the vinyl over a row");
                const auto quarter=coord(s.cx,s.cy-s.radius*.7f);
                SendMessageW(p.inputWnd_,WM_MOUSEMOVE,MK_LBUTTON,quarter);
                check(std::abs(p.Position()-(initial-AudioView::Scene::Period*.25))<.08,"quarter turn backwards follows pointer");
                SendMessageW(p.inputWnd_,WM_LBUTTONUP,0,quarter);
                waitFor([&]{return !s.grabbing&&!p.Paused()&&p.Position()>.1;},"release the disc resumes playback");
                SendMessageW(app.hwnd_,WM_KEYDOWN,'B',0);
                check(!p.ListVisible() && app.settings_.showThumbnails,"B closes playlist without changing the photo strip");
            }
        }
        auto finish=[&]{
            MSG msg{};
            while(PeekMessageW(&msg,app.hwnd_,WM_APP_VIDEO_NAV,WM_APP_VIDEO_NAV,PM_REMOVE)){}
            p.seekSent_=-1;p.SeekAbsolute(p.duration_-.24);
            waitFor([&]{return p.eof_;},"reach the natural end through mpv");
            check(PeekMessageW(&msg,app.hwnd_,WM_APP_VIDEO_NAV,WM_APP_VIDEO_NAV,PM_REMOVE)&&
                  msg.wParam==2&&p.AudioEnded(msg.lParam),"end posts a single matching navigation event");
            DispatchMessageW(&msg);
            check(!PeekMessageW(&msg,app.hwnd_,WM_APP_VIDEO_NAV,WM_APP_VIDEO_NAV,PM_REMOVE),"no duplicate navigation");
        };
        finish();
        waitFor([&]{return !p.eof_&&!p.Paused()&&p.Position()>.04&&p.Position()<1&&p.Path()==tracks.back();},"repeat current song");
        p.ClickItem(Player::ItemRepeat);
        finish();
        check(p.eof_&&p.Path()==tracks.back(),"off stops on the last song");
        SendMessageW(app.hwnd_,WM_KEYDOWN,VK_NEXT,0);
        MSG msg{};
        check(PeekMessageW(&msg,app.hwnd_,WM_APP_VIDEO_NAV,WM_APP_VIDEO_NAV,PM_REMOVE)&&msg.wParam==1,"Av Pag on audio");
        DispatchMessageW(&msg);
        waitFor([&]{return p.loaded_ && p.Path()==tracks.front() && p.Position()>.05;},"manual navigation wraps to first audio");
        finish();
        waitFor([&]{return p.loaded_ && p.Path()==tracks[1] && p.Position()>.05;},"advance automatically to the next song");
        std::cout << "OK: compact drag without click, list reorder, vinyl seek, mpv repeat, stop, Av Pag and automatic next\n";
        app.folderFiles_=gallery;
        app.currentIndex_=1;
        app.LoadCurrentIndex(false,0,true);
        waitFor([&]{return p.loaded_ && !p.IsAudio() && InputAlpha(p)==1;},"switch back from audio to video");
        check(!p.scene_.vinyl.light&&!p.audioTarget_,"release audio drawing resources for video");
        app.Navigate(1);
        check(!app.VideoActive() && !app.image_.frames.empty() && app.image_.path==cover.wstring(),"video wraps to photo past audio");
        app.Navigate(1);
        waitFor([&]{return p.loaded_ && !p.IsAudio() && p.Path()==movie.wstring();},"photo advances only to video");
        PhotoFolders::testStartFolder.clear();
        p.MediaCommand(MediaMenu::PhotoFolders);
        check(PhotoFolders::testStartFolder==movie.parent_path().wstring() && !app.photoSearch_ && p.Path()==movie.wstring(),
              "video picker starts in the movie folder and cancel keeps the video");
        app.Navigate(-1);
        check(!app.VideoActive() && app.image_.path==cover.wstring(),"previous also skips all music");
        std::cout << "OK: MP3 WAV AIFF FLAC, details, playback, seek, audio gallery isolation, back to video and photo\n";
    }

    static void TimelineHover(Player& p) {
        auto& api=video::Api();
        check(api.set_property_string(p.mpv_,"pause","yes")>=0,"pause for hover test");
        p.ProcessEvents();
        p.ShowFileControls();
        // The hidden window has no animation pump. Settle the open strip
        // before aiming at the timeline it displaces.
        p.ContinueStrip(1.f);
        p.Layout();
        auto point=[&](float f) {
            const auto bar=p.Bar();
            const auto t=bar.Seek();
            return MAKELPARAM(p.Px(t.left+(t.right-t.left)*f),p.Px(bar.box.top-1.5f));
        };
        auto hover=[&](float f) { SendMessageW(p.bottomWnd_,WM_MOUSEMOVE,0,point(f)); };
        auto leave=[&] { SendMessageW(p.bottomWnd_,WM_MOUSELEAVE,0,0); };
        auto timeVisible=[&] {
            const auto& bar=p.bottom_;
            const auto pixels=static_cast<const unsigned*>(bar.bits);
            const int cx=p.Px(p.mouseDipX_), cy=p.Px(p.Bar().box.top-42.f);
            int bright=0;
            for (int y=cy-p.Px(9); y<=cy+p.Px(9); ++y)
                for (int x=cx-p.Px(23); x<=cx+p.Px(23); ++x)
                    if (x>=0 && x<bar.w && y>=0 && y<bar.h &&
                        (pixels[y*bar.w+x]&255)>160) ++bright;
            return bar.presentedAlpha==255 && bright>10;
        };
        auto above=[](HWND front,HWND back) {
            for (auto h=GetWindow(front,GW_HWNDNEXT);h;h=GetWindow(h,GW_HWNDNEXT))
                if (h==back) return true;
            return false;
        };
        auto position=[&] {
            double sec=-1;
            check(api.get_property(p.mpv_,"time-pos",MPV_FORMAT_DOUBLE,&sec)>=0,"time before and after hover");
            return sec;
        };
        auto waitFrame=[&] {
            auto ready=[&] {
                return p.previewShown_ && !p.previewFade_ && p.previewFrame_ &&
                       std::abs(p.previewFrame_->seconds-p.TrackTime(p.mouseDipX_))<.002;
            };
            const auto timeout=GetTickCount64()+5000;
            while (!ready() && !p.previewFailed_ && GetTickCount64()<timeout) {
                MSG m{};
                while (PeekMessageW(&m,p.bottomWnd_,WM_TIMER,WM_TIMER,PM_REMOVE)) DispatchMessageW(&m);
                check(timeVisible(),"timestamp stays visible during decoding and fade");
                Sleep(4);
            }
            check(ready() && p.preview_.presentedAlpha==255,"render frame at latest pointer position");
            // Drawing pixels into a hidden or occluded window is not enough.
            const auto image=p.preview_.hwnd;
            check((GetWindowLongPtrW(image,GWL_STYLE)&WS_VISIBLE) && above(p.bottomWnd_,image) &&
                  above(image,p.inputWnd_) && above(image,p.hostWnd_),"real window order: time, image, input, video");
            check(timeVisible(),"time stays above the decoded frame");
        };
        const auto start=position();
        const auto& line=p.timeline_;
        const int row=p.ControlsHeight()-p.Px(p.kBotH)+p.Px(p.Bar().box.top)-p.lastRailY_-p.Px(1.5f);
        auto pixel=[&](int x,int y) {
            check(x>=0 && x<line.w && y>=0 && y<line.h,"timeline sample inside surface");
            return static_cast<const unsigned*>(line.bits)[y*line.w+x];
        };
        auto checkLight=[&](float f) {
            const int cx=GET_X_LPARAM(point(f));
            auto light=[&](int dx) {
                const auto rgb=pixel(cx+p.Px(float(dx)),row);
                return (rgb&255)+((rgb>>8)&255)+((rgb>>16)&255);
            };
            for (int side : {-1,1})
                check(light(0)>light(side*16) && light(side*16)>light(side*40),
                      "hover light fades along both sides of the rail");
            check((pixel(cx,row-p.Px(3))>>24)<50 && (pixel(cx,row+p.Px(3))>>24)<50,
                  "no vertical marker at the pointer");
        };
        // Sample a uniform stretch of track away from the real playhead.
        const float probe=start<p.duration_*.5 ? .68f : .32f;
        const int cx=GET_X_LPARAM(point(probe));
        const auto original=pixel(cx,row);
        hover(probe);
        check(p.hoverItem_==Player::ItemSeek && p.CanPreview(),"hover reaches visible timeline");
        check(p.hoverArmed_ && p.previewTarget_<0 && !p.previewShown_,"brief pass does not decode");
        check(timeVisible(),"show time before even starting the decoder");
        checkLight(probe);
        leave();
        check(!timeVisible(),"remove time on leave");
        check(pixel(cx,row)==original,"leaving the rail restores its original pixels");
        SendMessageW(p.bottomWnd_,WM_TIMER,Player::kTimerHover,0);
        check(!p.hoverArmed_ && !p.previewFrame_,"ignore stale timer on leave");
        hover(probe);
        check(p.hoverArmed_ && timeVisible(),"re-enter at the same coordinate");
        // Simulate an unavailable frame without relying on codec-specific EOF behaviour.
        KillTimer(p.bottomWnd_,Player::kTimerHover);
        p.previewTarget_=p.PreviewSeconds();
        p.previewFailed_=true;
        p.DrawBottom();
        check(timeVisible(),"time remains usable when no frame can be decoded");
        hover(.12f);
        check(p.hoverArmed_ && !p.previewFailed_,"recover on a new position without leaving the line");
        waitFrame();
        const bool pausedBefore=p.paused_;
        p.paused_=false;
        check(p.HudWanted(p.lastActivity_+4000),"keep timeline open when reading a stationary preview");
        p.paused_=pausedBefore;
        if (probe<.5f) checkLight(.12f);
        const auto before=p.previewFrame_;
        check(before->width>before->height && (GetWindowLongPtrW(p.preview_.hwnd,GWL_EXSTYLE)&WS_EX_TRANSPARENT),
              "landscape preview passes clicks through");
        for (auto f : {.69f,.22f,.81f,.15f,.91f}) {
            hover(f);
            RECT box{};
            GetWindowRect(p.preview_.hwnd,&box);
            MapWindowPoints(nullptr,p.parent_,reinterpret_cast<POINT*>(&box),2);
            check(p.previewShown_ && !p.previewFade_ && p.previewFrame_ && timeVisible() &&
                  (GetWindowLongPtrW(p.preview_.hwnd,GWL_STYLE)&WS_VISIBLE) &&
                  std::abs((box.left+box.right)/2-GET_X_LPARAM(point(f)))<=1,
                  "preview follows rapid reversals immediately without hiding or fading");
        }
        waitFrame();
        if (probe>.5f) checkLight(.91f);
        int paused=0;
        check(api.get_property(p.mpv_,"pause",MPV_FORMAT_FLAG,&paused)>=0 && paused &&
              std::abs(position()-start)<.001 && before->pixels!=p.previewFrame_->pixels,
              "different preview frames without a seek on the player");
        hover(.42f);
        SendMessageW(p.bottomWnd_,WM_LBUTTONDOWN,MK_LBUTTON,point(.42f));
        SendMessageW(p.bottomWnd_,WM_TIMER,Player::kTimerHover,0);
        check(p.buttonPress_.Pressed(Player::ItemSeek) && !p.hoverArmed_ && !p.previewShown_ &&
              !p.previewFrame_ && !(GetWindowLongPtrW(p.preview_.hwnd,GWL_STYLE)&WS_VISIBLE),
              "scrub takes priority over pending hover");
        auto checkThumb=[&](float f,bool pressed) {
            const int center=GET_X_LPARAM(point(f));
            check(std::abs(p.lastFillPx_-center)<1,"thumb at pointer on press and drag");
            const auto ink=0xff000000u|p.AccentStyle().accent;
            int height=0;
            for(int y=0;y<line.h;++y) if(pixel(center,y)==ink) ++height;
            const auto diameter=p.Px(pressed?11.f:9.f);
            check(height>=diameter-2 && height<=diameter,"same active and resting thumb diameters as volume");
            check((pixel(center+p.Px(12),row)&255)>(pixel(center+p.Px(40),row)&255),
                  "glow remains next to the thumb without the thumbnail");
        };
        checkThumb(.42f,true);
        SendMessageW(p.bottomWnd_,WM_MOUSEMOVE,MK_LBUTTON,point(.65f));
        checkThumb(.65f,true);
        SendMessageW(p.bottomWnd_,WM_LBUTTONUP,0,point(.65f));
        checkThumb(.65f,false);
        leave();
        const int right=GET_X_LPARAM(point(.65f));
        check(pixel(right+p.Px(12),row)==pixel(right+p.Px(40),row),"glow disappears on leave");
        hover(.42f);
        SendMessageW(p.bottomWnd_,WM_LBUTTONDOWN,MK_LBUTTON,point(.42f));
        p.CancelButtonPress();
        leave();
        std::cout << "OK: timeline hover, Windows stacking, persistent timestamp, rapid movement, leave and scrub\n";
    }

    static void SharedStrip(ZenithViewApp& app, Player& p,const fs::path& photo,const fs::path& clip) {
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
        check(!app.rt_,"no photo canvas allocated for direct video");
        app.Render();
        check(!app.rt_,"video paints on its own surfaces");
        TimelineHover(p);
        UpdatePanelChecks(app);
        SendMessageW(app.hwnd_,WM_KEYDOWN,'B',0);
        SendMessageW(app.hwnd_,WM_KEYDOWN,'B',1L<<30);
        check(!app.StripOn() && !p.host_.thumbnailsOn() && !p.host_.bottomInset(),"B in video hides once");
        check(stale.Save(),"save unrelated settings in older window");
        AppSettings fresh;
        fresh.Load();
        check(!fresh.showThumbnails,"stale window cannot undo video preference");
        app.Navigate(-1);
        check(!app.VideoActive() && !app.StripOn() && !app.image_.frames.empty() &&
              app.rt_ && !app.frameBitmaps_.empty(),"photo after video creates and fills the photo canvas");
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

    static void PrintChecks(ZenithViewApp& app) {
        using namespace PhotoPrint;
        using Panel=Updates::Panel;
        auto& current=app.image_;
        std::atomic<bool> stop=false;
        constexpr const char* expected[]={"123456","321654","654321","456123",
                                         "142536","415263","635241","362514"};
        for (UINT orientation=1;orientation<=8;++orientation) {
            DecodedFrame f;
            f.width=3; f.height=2;
            check(f.pixels.allocate(24),"allocate print fixture");
            for (int i=0;i<6;++i) {
                for (int c=0;c<3;++c) f.pixels[i*4+c]=BYTE(i+1);
                f.pixels[i*4+3]=255;
            }
            Sheet sheet;
            check(sheet.Prepare(app.wicFactory_.Get(),std::move(f),orientation,stop),"compose printed photo");
            check(sheet.image.width==(orientation<5 ? 3 : 2) && sheet.image.height==(orientation<5 ? 2 : 3),
                  "print orientation dimensions");
            for (int i=0;i<6;++i)
                check(sheet.image.pixels[4*i]==expected[orientation-1][i]-'0',"print orientation and mirror pixels");
        }
        // A USB item is usable after the reader and its original key disappear.
        LoadedImage phone;
        phone.path=L"zenith-device:\\0\\prueba.png";
        auto& f=phone.frames.emplace_back();
        f.width=2; f.height=1;
        BYTE pixels[]={0,0,0,0,0,0,128,128};
        check(f.pixels.assignFrom(pixels,sizeof(pixels)),"phone print pixels");
        Source fromPhone;
        check(fromPhone.Capture(phone,0,0,false),"capture phone frame");
        phone={};
        Sheet sheet;
        check(fromPhone.Load(sheet,stop) && sheet.image.pixels[0]==255 && sheet.image.pixels[3]==255 &&
              sheet.image.pixels[4]==127 && sheet.image.pixels[6]==255,"white paper and premultiplied alpha");
        const Paper unequal{2000,3000,70,260,1840,2600,254,508};
        auto r=unequal.Place(300,200,1);
        check(r.right-r.left==1500 && r.bottom-r.top==2000 && r.left==250 && r.top==500,
              "real photo size with non-square printer pixels");
        r=unequal.Place(200,300,0);
        check(r.left>=70 && r.right<=1910 && r.top>=260 && r.bottom<=2860,"stay within printable area");
        // Run the production drawing function on a memory DC. The smoke
        // binary contains no StartDoc call and cannot submit a printer job.
        BITMAPINFO bi{};
        bi.bmiHeader={sizeof(BITMAPINFOHEADER),200,-100,1,32,BI_RGB};
        HDC dc=CreateCompatibleDC(nullptr);
        void* data=nullptr;
        HBITMAP dib=CreateDIBSection(dc,&bi,DIB_RGB_COLORS,&data,nullptr,0);
        check(dc && dib && data,"memory printer canvas");
        auto old=SelectObject(dc,dib);
        check(sheet.Draw(dc,Paper{200,100,0,0,200,100,96,96},0) &&
              GetPixel(dc,5,50)==RGB(255,255,255) && GetRValue(GetPixel(dc,195,50))==255 &&
              GetBValue(GetPixel(dc,195,50))==127,"GDI paper placement and color");
        check(!sheet.Draw(dc,Paper{},0),"invalid sheet is never printable");
        SelectObject(dc,old);
        DeleteObject(dib);
        DeleteDC(dc);
        DEVMODEW mode{};
        mode.dmFields=DM_DUPLEX|DM_COPIES;
        mode.dmDuplex=DMDUP_HORIZONTAL; mode.dmCopies=9;
        Profile::SingleSided(mode);
        check(mode.dmCopies==1 && mode.dmDuplex==DMDUP_SIMPLEX,"separate sheets, no driver multiplication");
        Profile measured;
        measured.settings.resize(sizeof(DEVMODEW));
        const Paper portrait{2100,2970,40,40,2020,2890,254,254};
        const Paper landscape{2970,2100,40,40,2890,2020,254,254};
        for (bool wantWide:{false,true}) for (bool inverted:{false,true}) {
            int calls=0;
            auto probe=[&](bool flag,DEVMODEW* out) {
                ++calls;
                out->dmOrientation=flag ? DMORIENT_LANDSCAPE : DMORIENT_PORTRAIT;
                return flag!=inverted ? landscape : portrait;
            };
            check(measured.Measure(wantWide,true,true,probe) && measured.page.Landscape()==wantWide &&
                  (measured.Mode()->dmOrientation==DMORIENT_LANDSCAPE)==(wantWide!=inverted) &&
                  calls==(inverted ? 2 : 1),"choose physical axes and matching driver settings on rotated paper");
        }
        int fixedCalls=0;
        auto fixed=[&](bool,DEVMODEW*){ ++fixedCalls; return portrait; };
        check(measured.Measure(true,false,false,fixed) && measured.page==portrait && fixedCalls==1,
              "advanced properties and fixed paper are not overridden");
        check(!measured.Measure(true,true,true,fixed) && fixedCalls==3 && measured.page==portrait,
              "unsupported manual choice stops after one retry and keeps last good sheet");
        check(measured.Measure(true,true,false,[&](bool flag,DEVMODEW*){return flag ? portrait : Paper{};}) &&
              measured.page==portrait,"keep the usable default when alternative is invalid");
        int squareCalls=0;
        check(measured.Measure(true,true,false,[&](bool,DEVMODEW*) {
                  ++squareCalls;
                  return Paper{1200,2400,0,0,1200,2400,300,600};
              }) && measured.page.Square() && squareCalls==1,"square stock has no preferred axis");
        struct FakeQueue {
            Outcome start=Outcome::Sent;
            int draws=0,failAt=0,aborts=0,ends=0;
            bool failEnd=false;
            std::atomic<bool>* stopOnFinish=nullptr;
            Outcome Begin() {return start;}
            bool Start() {return true;}
            bool Draw() {return ++draws!=failAt;}
            bool Finish() {if(stopOnFinish) *stopOnFinish=true; return true;}
            void Abort() {++aborts;}
            bool End() {++ends;return !failEnd;}
        };
        FakeQueue q;
        check(Pages(q,3,stop)==Outcome::Sent && q.draws==3 && q.ends==1 && !q.aborts,"requested copies exactly once");
        for (auto state:{Outcome::Cancelled,Outcome::NotSent}) {
            q={};q.start=state;
            check(Pages(q,2,stop)==state && !q.draws && !q.ends && !q.aborts,"cancel or failure before first page");
        }
        q={}; q.failAt=2;
        check(Pages(q,3,stop)==Outcome::Partial && q.draws==2 && !q.ends && q.aborts==1,"abort failed second page");
        q={}; q.failEnd=true;
        check(Pages(q,1,stop)==Outcome::Partial && q.ends==1,"failed EndDoc is not a success");
        q={}; q.stopOnFinish=&stop;
        check(Pages(q,3,stop)==Outcome::Cancelled && q.draws==1 && q.aborts==1 && !q.ends,"cancel at page boundary");
        stop=false;
        auto slow=std::make_shared<Job>();
        auto gate=std::make_shared<std::atomic<int>>(0);
        slow->testRead=[gate] {
            *gate=1;
            const auto deadline=GetTickCount64()+6000;
            while (*gate==1 && GetTickCount64()<deadline) Sleep(2);
            *gate=3;
        };
        check(slow->Start(current,0,0,false),"simulate delayed printer enumeration");
        const auto until=GetTickCount64()+4000;
        while (!*gate && GetTickCount64()<until) Sleep(3);
        check(*gate==1,"driver waiting for release");
        slow->Cancel();
        check(!slow->Poll() && !slow->sent,"cancel returns before driver response");
        slow.reset();
        check(*gate==1,"closing the panel never joins a blocked driver read");
        *gate=2;
        while (*gate!=3 && GetTickCount64()<until) Sleep(3);
        check(*gate==3,"cancelled driver read exited");
        const Paper borderless{100,100,-3,-5,106,110,300,300};
        r=borderless.Place(2000,2000,0);
        check(r.left==0 && r.top==0 && r.right==100 && r.bottom==100,"borderless overscan clipped to the sheet");
        const Paper banner{3600,2400,20,80,3500,2100,300,600};
        r=banner.Place(50000,20,0);
        check(r.left>=20 && r.right<=3520 && r.bottom>r.top,"very wide panorama is visible");
        DecodedFrame tiny;
        Sheet reduced;
        Source source;
        check(source.Capture(current,0,0,false) && source.Load(reduced,stop) &&
              reduced.Raster(Paper{80,60,0,0,80,60,96,96},0,tiny) && tiny.width==80 && tiny.height==45,
              "scale to the available printer pixels once, never change the preview");

        auto wait=[](Panel& p) {
            const auto deadline=GetTickCount64()+6000;
            while (p.Active() && p.prompt_->print->Busy() && GetTickCount64()<deadline) { Sleep(4); p.Tick(); }
            check(!p.Active() || !p.prompt_->print->Busy(),"print worker deadline");
            if (p.Active()) p.Draw(p.entered_+1100);
        };
        auto click=[](Panel& p,int id,bool inside=true) {
            auto r=p.Button(id);
            const auto xy=MAKELPARAM((int)((p.Pad+(r.left+r.right)/2)*p.scale_),
                                     (int)((p.Pad+(r.top+r.bottom)/2)*p.scale_));
            const auto h=p.card_.hwnd;
            check(p.Hit(xy)==id,"print hit target");
            SendMessageW(h,WM_LBUTTONDOWN,MK_LBUTTON,xy);
            check(GetCapture()==h && p.Active() && !p.prompt_->print->Sending(),"print waits for release");
            SendMessageW(h,WM_LBUTTONUP,0,inside ? xy : MAKELPARAM(-1,-1));
        };
        int opened=0;
        std::atomic<int> sent=0;
        Job::testSend=[&](const Job& j){
            ++sent;
            return !j.printer.page.Landscape() && j.copies==2 && j.limit==1 &&
                   j.sheet.image.width==320 && j.sheet.image.height==180;
        };
        Panel::testPrompt=[&](Panel& p) {
            ++opened;
            check(p.Is(Dialogs::Kind::Print) && p.focus_==2 && IsChild(app.hwnd_,p.card_.hwnd),"integrated print panel");
            wait(p);
            auto& j=*p.prompt_->print;
            check(j.Ready() && j.printer.page.Landscape() && j.sheet.image.width==320,"auto landscape print");
            j.testRead=[] { throw std::runtime_error("printer rejected the requested orientation"); };
            click(p,9); wait(p);
            check(j.error && j.Ready() && j.printer.page.Landscape(),"rejected direction preserves actual paper");
            j.testRead=nullptr;
            click(p,3); p.Key(VK_END,0); p.Key(VK_RETURN,0); wait(p);
            check(j.selected==1 && !j.printer.page.Landscape(),"rejected direction retained on compatible printer");
            click(p,10); wait(p);
            click(p,3); p.Key(VK_HOME,0); p.Key(VK_RETURN,0); wait(p);
            check(j.selected==0 && j.printer.page.Landscape(),"restore landscape on original printer");
            for (float dpi:{96.f,120.f,144.f,192.f}) {
                p.Layout(dpi);
                RECT pos{}, area{};
                GetClientRect(app.hwnd_,&area); GetWindowRect(p.card_.hwnd,&pos);
                MapWindowPoints(nullptr,app.hwnd_,(POINT*)&pos,2);
                check(pos.left>=0 && pos.top>=0 && pos.right<=area.right && pos.bottom<=area.bottom,
                      "integrated print panel fits at all DPI");
                click(p,1,false);
                check(p.Active() && !sent && !j.Busy(),"release outside cancels print");
            }
            RECT area{};
            GetClientRect(app.hwnd_,&area);
            const auto resize=[&](int w,int h) {
                SetWindowPos(app.hwnd_,nullptr,0,0,w,h,SWP_NOMOVE|SWP_NOZORDER|SWP_NOACTIVATE);
                p.Layout(96);
            };
            resize(528,297);
            check(p.printInset_>0 && p.card_.h<=297 && p.card_.w<=528 && p.scale_>=.75f,"compact print panel");
            click(p,9); wait(p);
            resize(area.right,area.bottom);
            p.Layout(app.dpi_);
            check(!j.printer.page.Landscape() && j.sheet.image.width==320,"manual portrait keeps photograph upright");
            click(p,3); p.Key(VK_END,0); p.Key(VK_RETURN,0); wait(p);
            check(j.selected==1 && !j.printer.page.Landscape(),"manual orientation survives printer choice");
            click(p,4); p.Wheel(MAKEWPARAM(0,-WHEEL_DELTA)); p.Key(VK_END,0); p.Key(VK_RETURN,0); wait(p);
            check(j.printer.selected==83,"84 paper choices scroll to last choice");
            click(p,4); p.Key(VK_HOME,0); p.Key(VK_DOWN,0); p.Key(VK_RETURN,0); wait(p);
            check(j.printer.selected==1 && !j.printer.page.Landscape(),"paper choice preserves orientation");
            click(p,10); wait(p); check(j.printer.page.Landscape(),"manual landscape");
            click(p,9); wait(p);
            click(p,5); p.Key(VK_DOWN,0); p.Key(VK_RETURN,0);
            click(p,7); click(p,7); click(p,6);
            check(j.limit==1 && j.copies==2,"photo size and copies");
            click(p,8);
            check(!sent && j.Ready(),"advanced properties cancel never queues a photo");
            click(p,1); wait(p);
            check(!p.Active() && j.sent && sent==1,"one explicit simulated print submission");
        };
        MediaMenu::testSelection=[](HMENU menu,POINT,bool) -> UINT {
            wchar_t name[80]{};
            check(GetMenuStringW(menu,MediaMenu::PrintPhoto,name,80,MF_BYCOMMAND)>0 && !wcscmp(name,L"Imprimir…\tCtrl+P"),
                  "photo print menu label and shortcut");
            return MediaMenu::PrintPhoto;
        };
        SendMessageW(app.hwnd_,WM_CONTEXTMENU,(WPARAM)app.hwnd_,-1);
        MediaMenu::testSelection=nullptr;
        check(opened==1 && sent==1,"context command invokes integrated printing");
        Panel::testPrompt=[&](Panel& p) {
            ++opened;
            wait(p);
            auto& j=*p.prompt_->print;
            check(j.Ready() && !j.printer.page.Landscape() && j.sheet.image.height==320 && j.copies==1,
                  "next photo starts with its own automatic orientation");
            p.Key(VK_RETURN,0);
            check(!p.Active() && !j.sent,"default Enter cancels");
        };
        app.rotationSteps_=1;
        // Local to the test's own input queue, with no keyboard injection.
        BYTE keys[256]{},prior[256]{};
        check(GetKeyboardState(prior),"read private key state");
        keys[VK_CONTROL]=0x80;
        check(SetKeyboardState(keys),"set private Ctrl state");
        SendMessageW(app.hwnd_,WM_KEYDOWN,'P',1L<<30);
        check(opened==1,"held Ctrl+P does not start another print");
        SendMessageW(app.hwnd_,WM_KEYDOWN,'P',0);
        check(SetKeyboardState(prior) && opened==2,"Ctrl+P opens printing once");
        app.rotationSteps_=0;
        Panel::testPrompt=[&](Panel& p) {
            ++opened;
            p.Key(VK_ESCAPE,0); wait(p);
            check(!p.Active(),"cancel during print preparation");
        };
        app.PhotoCommand(MediaMenu::PrintPhoto);
        Panel::testPrompt=nullptr;
        Job::testSend=nullptr;
        check(opened==3 && sent==1 && !current.frames.empty(),"no extra print jobs");
        std::cout << "OK: integrated printing, automatic and manual orientation, margins and simulated queue\n";
    }

    static void PhotoMenu(ZenithViewApp& app, const fs::path& path) {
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
        check(SUCCEEDED(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED,app.d2dFactory_.GetAddressOf())),
              "print panel drawing factory");
        PrintChecks(app);
        app.d2dFactory_.Reset();
        check(bytes(copy)==jpegBefore,"printing leaves source bytes untouched");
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
            PhotoPrint::Source source;
            PhotoPrint::Sheet sheet;
            std::atomic<bool> stop=false;
            check(source.Capture(original,0,0,false) && source.Load(sheet,stop) &&
                  sheet.image.width==before.width && sheet.image.height==before.height &&
                  !memcmp(sheet.image.pixels.data(),before.pixels.data(),before.pixels.size()),
                  "print applies source EXIF exactly once");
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

    static void VideoMenu(ZenithViewApp& app, Player& p, const fs::path& clip, bool portrait) {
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
        auto movieMenu=p.BuildContextMenu();
        check(GetMenuState(movieMenu,MediaMenu::PrintPhoto,MF_BYCOMMAND)==UINT(-1),"no print command on video");
        CommonMenu(movieMenu,false,false);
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

    static void Playback(ZenithViewApp& app, Player& p, const fs::path& clip, const fs::path& mobile) {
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
        check(std::abs(p.timePos_-.5)<.01 && std::abs(p.seekSent_-.5)<.01 && paused(),
              "timeline jumps immediately on down");
        const auto firstSeek=p.lastSeekTick_;
        double selected=-1;
        const auto seekLimit=GetTickCount64()+2000;
        do {
            Sleep(5);
            if (get(p.mpv_,"time-pos",MPV_FORMAT_DOUBLE,&selected)>=0 && std::abs(selected-.5)<.09) break;
        } while (GetTickCount64()<seekLimit);
        check(std::abs(selected-.5)<.09,"decoder reaches the clicked position before mouse up");
        up(Player::ItemSeek);
        check(std::abs(p.timePos_-.5)<.01 && p.lastSeekTick_==firstSeek,
              "release does not seek a second time");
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
        const auto origin=p.timePos_;
        down(Player::ItemSeek);
        check(paused(),"second press also freezes playback");
        move(.15);
        SendMessageW(p.bottomWnd_,WM_CANCELMODE,0,0);
        check(!paused() && !GetCapture() && std::abs(p.timePos_-origin)<.005,"cancel restores playback");
        SendMessageW(p.bottomWnd_,WM_LBUTTONDOWN,MK_LBUTTON,track(.8));
        check(std::abs(p.timePos_-.8)<.005 && paused(),"new click selects a distant point immediately");
        SendMessageW(app.hwnd_,WM_KEYDOWN,VK_ESCAPE,0);
        check(!paused() && !GetCapture() && std::abs(p.timePos_-origin)<.005,"cancel even before the first move");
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
        std::cout << "OK: timeline jumps and pauses on press, exact drag, no duplicate seek, pause and cancel\n";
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
        // A missing index alone is ambiguous. The top-level media box of
        // this fixture actually extends past the end of the shortened file.
        const auto shortFile=clip.parent_path()/L"incomplete.mov";
        fs::copy_file(clip,shortFile);
        fs::resize_file(shortFile,fs::file_size(clip)/2);
        std::wstring error;
        check(!Edit::Movie::Open(clip.wstring()).truncated &&
              p.Open(p.parent_,shortFile.wstring(),p.dpi_,0,true,error,0,true),"read shortened MOV");
        const auto errorDeadline=GetTickCount64()+4000;
        while (p.errorText_.empty() && GetTickCount64()<errorDeadline) { p.ProcessEvents(); Sleep(5); }
        check(!p.loaded_ && !p.movie_.Valid() && p.movie_.truncated &&
              p.errorText_==L"Vídeo incompleto. Falta parte del archivo.","explain truncated media on playback failure");
        p.ResetFileState();
        check(!p.movie_.truncated && p.errorText_.empty(),"clear failure before opening another video");
        std::cout << "OK: truncated MOV reported on playback failure\n";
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
              video::Api().observe_property(p.mpv_,2,"duration",MPV_FORMAT_DOUBLE)>=0 &&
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
