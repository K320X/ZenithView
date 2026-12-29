#pragma once

// Use the viewer's real window procedures and a hidden parent. Only these test
// children can be minimized or maximized. No physical input or media is needed.
struct CaptionTests {
    static void Run() {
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
                    check(!GetCapture() && !app.captionPress_.Active() && !player.captionPress_.Active(),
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
        app.video_.reset();
        DestroyWindow(root);
    }
};
