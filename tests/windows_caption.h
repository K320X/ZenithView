#pragma once

// Use the viewer's real window procedures and a hidden parent. Only these test
// children can be minimized or maximized. No physical input or media is needed.
struct CaptionTests {
    static void Run(const fs::path& clip) {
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
                for (int button : { 22, 66, 110 }) {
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
                std::cout << "OK: " << (h == photo ? "photo" : "video") << " caption at " << dpi << " dpi\n";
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
        player.tracks_ = {{1, "audio"}, {2, "audio"}};
        for (int dpi : {96, 120, 144, 192}) {
            app.dpi_ = player.dpi_ = (float)dpi;
            const int w = player.Px(900), h = player.Px(540), bar = player.Px(player.kBotH);
            MoveWindow(photo, 10, 10, w, h, FALSE);
            MoveWindow(player.bottomWnd_, 0, h - bar, w, bar, FALSE);
            Photo(app);
            Video(player);
            std::cout << "OK: photo, crop, thumbnails and video controls at " << dpi << " dpi\n";
        }
        Playback(player, clip);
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
        app.flipH_ = true; // include the Save button
        toolbar();
        app.flipH_ = false;
        Gesture(app.hwnd_, xy(app.ChevronRect(true)), xy(app.buttons_[0].rect), ButtonTarget{ToolAction::SidePrev}, actions);
        Gesture(app.hwnd_, xy(app.ChevronRect(false)), xy(app.buttons_[1].rect), ButtonTarget{ToolAction::SideNext}, actions);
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
                        Player::ItemAudio, Player::ItemSpeed, Player::ItemFullscreen, Player::ItemThumbs}) {
            const auto other = id == Player::ItemPlay ? Player::ItemVolume : Player::ItemPlay;
            Gesture(p.bottomWnd_, Control(p, id), Control(p, other), id, actions);
        }
        p.testCommands_ = nullptr;
    }

    static void Playback(Player& p, const fs::path& clip) {
        auto& api = video::Api();
        p.mpv_ = api.create();
        check(p.mpv_ != nullptr, "create player for control checks");
        for (auto key : {"config", "audio"}) api.set_option_string(p.mpv_, key, "no");
        api.set_option_string(p.mpv_, "vo", "null");
        api.set_option_string(p.mpv_, "pause", "yes");
        check(api.initialize(p.mpv_) >= 0, "init player for control checks");
        const auto path = video::ToUtf8(clip.wstring());
        p.Command({"loadfile", path.c_str()});
        const auto until = GetTickCount64() + 5000;
        while (GetTickCount64() < until) {
            if (api.wait_event(p.mpv_, 0.1)->event_id == MPV_EVENT_FILE_LOADED) { p.loaded_ = true; break; }
        }
        check(p.loaded_, "open test clip paused");
        p.duration_ = 1.0;
        auto get = reinterpret_cast<decltype(&mpv_get_property)>(GetProcAddress(api.dll, "mpv_get_property"));
        auto paused = [&]() {
            int value = 0;
            check(get && get(p.mpv_, "pause", MPV_FORMAT_FLAG, &value) >= 0, "read pause");
            return value != 0;
        };
        auto down = [&](Player::Item id) { SendMessageW(p.bottomWnd_, WM_LBUTTONDOWN, MK_LBUTTON, Control(p, id)); };
        auto up = [&](Player::Item id) { SendMessageW(p.bottomWnd_, WM_LBUTTONUP, 0, Control(p, id)); };
        down(Player::ItemPlay);
        check(paused(), "stay paused on down");
        up(Player::ItemVolume);
        check(paused() && !p.muted_, "cancel play over mute");
        down(Player::ItemVolume);
        check(!p.muted_, "mute waits");
        up(Player::ItemVolume);
        check(p.muted_, "mute on up");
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
        down(Player::ItemPlay);
        up(Player::ItemPlay);
        check(!paused(), "play on up");
        std::cout << "OK: playback, mute, seek, volume and dragging using the test MP4\n";
    }
};
