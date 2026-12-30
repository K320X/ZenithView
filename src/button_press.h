#pragma once

#include <windows.h>
#include <d2d1.h>

// Adjacent buttons must not share a pixel. Capture also delivers
// coordinates outside the client area, including negative values.
inline bool InButton(const D2D1_RECT_F& r, float x, float y) {
    return x >= r.left && x < r.right && y >= r.top && y < r.bottom;
}

// The photo window and video overlay use different command enums.
template<class Command>
class ButtonPress {
public:
    bool Active() const { return owner_ != nullptr; }
    bool Owns(HWND window) const { return Active() && owner_ == window; }
    bool Pressed(Command button) const { return Active() && button == pressed_; }
    bool CanHighlight(Command button) const { return !Active() || button == pressed_; }

    void Begin(HWND window, Command button) {
        SetCapture(window);
        owner_ = GetCapture() == window ? window : nullptr;
        pressed_ = button;
    }

    bool Finish(HWND window, Command released) {
        const bool click = Owns(window) && GetCapture() == window && pressed_ == released;
        Cancel();
        return click;
    }

    void Cancel() {
        // ReleaseCapture can synchronously send WM_CAPTURECHANGED.
        HWND owner = owner_;
        owner_ = nullptr;
        if (owner && GetCapture() == owner) ReleaseCapture();
    }

    void CaptureChanged(HWND window) {
        if (owner_ == window) owner_ = nullptr;
    }

private:
    HWND owner_ = nullptr;
    Command pressed_{};
};
