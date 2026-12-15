#pragma once
#include <windows.h>

namespace input {

// Keyboard state from window messages, mouse deltas from Raw Input.
class Input {
public:
    bool Init(HWND hwnd) {
        hwnd_ = hwnd;
        RAWINPUTDEVICE rid{};
        rid.usUsagePage = 0x01;  // generic desktop
        rid.usUsage = 0x02;      // mouse
        rid.dwFlags = 0;
        rid.hwndTarget = hwnd;
        return RegisterRawInputDevices(&rid, 1, sizeof(rid)) == TRUE;
    }

    void OnKey(WPARAM vk, bool down) {
        if (vk >= 256) return;
        if (down && !keys_[vk]) pressed_[vk] = true;
        keys_[vk] = down;
    }

    void OnRawInput(LPARAM lparam) {
        alignas(8) BYTE buf[256];
        UINT size = sizeof(buf);
        const UINT got = GetRawInputData(reinterpret_cast<HRAWINPUT>(lparam), RID_INPUT, buf, &size,
                                         sizeof(RAWINPUTHEADER));
        if (got == static_cast<UINT>(-1)) return;
        const RAWINPUT* ri = reinterpret_cast<const RAWINPUT*>(buf);
        if (ri->header.dwType != RIM_TYPEMOUSE) return;
        if (ri->data.mouse.usFlags & MOUSE_MOVE_ABSOLUTE) return;  // touch / remote desktop
        if (!captured_) return;
        dx_ += static_cast<float>(ri->data.mouse.lLastX);
        dy_ += static_cast<float>(ri->data.mouse.lLastY);
    }

    bool Down(int vk) const { return vk >= 0 && vk < 256 && keys_[vk]; }

    // True once per key press (edge); reading clears the flag.
    bool Pressed(int vk) {
        if (vk < 0 || vk >= 256) return false;
        const bool p = pressed_[vk];
        pressed_[vk] = false;
        return p;
    }

    void ConsumeMouse(float& dx, float& dy) {
        dx = dx_;
        dy = dy_;
        dx_ = dy_ = 0.0f;
    }

    void ClearKeys() {
        for (int i = 0; i < 256; ++i) keys_[i] = pressed_[i] = false;
    }

    bool Captured() const { return captured_; }

    void SetCaptured(bool c) {
        if (c == captured_) return;
        captured_ = c;
        dx_ = dy_ = 0.0f;
        if (c) {
            ApplyClip();
            while (ShowCursor(FALSE) >= 0) {}
        } else {
            ClipCursor(nullptr);
            while (ShowCursor(TRUE) < 0) {}
        }
    }

    // Re-clip the cursor to the client area (call after move / resize).
    void ApplyClip() {
        if (!captured_) return;
        RECT r;
        GetClientRect(hwnd_, &r);
        POINT tl{r.left, r.top};
        POINT br{r.right, r.bottom};
        ClientToScreen(hwnd_, &tl);
        ClientToScreen(hwnd_, &br);
        RECT clip{tl.x, tl.y, br.x, br.y};
        ClipCursor(&clip);
    }

private:
    HWND hwnd_ = nullptr;
    bool keys_[256] = {};
    bool pressed_[256] = {};
    float dx_ = 0.0f;
    float dy_ = 0.0f;
    bool captured_ = false;
};

}  // namespace input
