// Debug: free camera for tests ([Camera] FreeCamKey) – replaces position and rotation of the finished camera.

#include "lfsp_internal.h"

namespace lfsp
{
    // ---- Free camera (for tests): replaces position and rotation of the finished camera ----
    FreeCamState g_free;

    volatile LONG g_freeWheel = 0;

    // Capture the mouse (hidden, kept in the window) or let it go
    void FreeCamCapture(bool on)
    {
        if (on == g_free.captured)
        {
            return;
        }
        g_free.captured = on;
        const HWND window = *reinterpret_cast<HWND *>(kGameWindow);
        if (on && window)
        {
            RECT rc = {};
            GetClientRect(window, &rc);
            MapWindowPoints(window, nullptr, reinterpret_cast<POINT *>(&rc), 2);
            ClipCursor(&rc);
            SetCursorPos((rc.left + rc.right) / 2, (rc.top + rc.bottom) / 2);
            SetCursor(nullptr);
        }
        else
        {
            ClipCursor(nullptr);
        }
    }

    bool KeyHeld(int vk)
    {
        return (GetAsyncKeyState(vk) & 0x8000) != 0;
    }

    // Turns the rows a and b in their plane: a -> a·c + b·s
    void RotatePair(float * a, float * b, float s, float c)
    {
        for (int i = 0; i < 3; ++i)
        {
            const float x = a[i];
            const float y = b[i];
            a[i] = x * c + y * s;
            b[i] = y * c - x * s;
        }
    }

    void FreeCamView(float * out, unsigned char * view)
    {
        FreeCamState & f = g_free;
        LARGE_INTEGER now = {};
        LARGE_INTEGER freq = {};
        QueryPerformanceCounter(&now);
        QueryPerformanceFrequency(&freq);
        if (!f.valid)
        {
            f.valid = true;
            f.last = now;
            std::memcpy(f.pos, out, sizeof(f.pos));
            std::memcpy(f.rot, out + 3, sizeof(f.rot));
            unsigned char * car = *reinterpret_cast<unsigned char **>(kCamState);
            f.sideSign = car && Dot(f.rot, &At<float>(car, kCarRight)) < 0.0f ? -1.0f : 1.0f;
            std::memset(f.vel, 0, sizeof(f.vel));
            if (view)
            {
                f.fov = g_freeFov;
            }
            InterlockedExchange(&g_freeWheel, 0);
            Log("Camera: free camera on at %.1f %.1f %.1f", f.pos[0], f.pos[1], f.pos[2]);
        }
        const float dt =
            std::fmin(0.1f, static_cast<float>(now.QuadPart - f.last.QuadPart) / static_cast<float>(freq.QuadPart));
        f.last = now;

        HWND fg = GetForegroundWindow();
        DWORD pid = 0;
        GetWindowThreadProcessId(fg, &pid);
        const bool active = pid == GetCurrentProcessId();
        FreeCamCapture(active); // Alt+Tab lets the mouse go
        if (active && dt > 0.0f)
        {
            float * right = f.rot;
            float * up = f.rot + 3;
            float * fwd = f.rot + 6;
            // Numpad 0: back to the camera of the game
            static bool resetDown = false;
            if (KeyPressed(VK_NUMPAD0, resetDown))
            {
                f.valid = false;
                return;
            }
            // Look: yaw around the vertical world axis, pitch around the camera side axis
            float yaw = 0.0f;   // degrees, + = to the right
            float pitch = 0.0f; // degrees, + = up
            const float turn = 90.0f * dt;
            yaw += (KeyHeld(VK_MULTIPLY) ? turn : 0.0f) - (KeyHeld(VK_DIVIDE) ? turn : 0.0f);
            pitch += (KeyHeld(VK_NUMPAD7) ? turn : 0.0f) - (KeyHeld(VK_NUMPAD1) ? turn : 0.0f);
            // Mouse without a button: distance to the window centre, then back to the centre
            if (const HWND window = *reinterpret_cast<HWND *>(kGameWindow))
            {
                RECT rc = {};
                GetClientRect(window, &rc);
                POINT center = { (rc.left + rc.right) / 2, (rc.top + rc.bottom) / 2 };
                ClientToScreen(window, &center);
                POINT cursor = {};
                GetCursorPos(&cursor);
                yaw += (cursor.x - center.x) * g_freeMouse;
                pitch -= (cursor.y - center.y) * g_freeMouse;
                SetCursorPos(center.x, center.y);
            }
            // Mouse wheel: speed per notch × 1.25; numpad + / -: FOV
            const LONG wheel = InterlockedExchange(&g_freeWheel, 0);
            if (wheel != 0)
            {
                f.speedScale = std::fmax(0.02f, std::fmin(f.speedScale * std::pow(1.25f, wheel / 120.0f), 50.0f));
                Log("Camera: free camera speed %.1f m/s", g_freeSpeed * f.speedScale);
            }
            f.fov += ((KeyHeld(VK_SUBTRACT) ? 30.0f : 0.0f) - (KeyHeld(VK_ADD) ? 30.0f : 0.0f)) * dt;
            f.fov = std::fmax(10.0f, std::fmin(f.fov, 150.0f));
            if (yaw != 0.0f)
            {
                // direction so that "forward" moves to the real right (handedness of the engine unknown)
                float probe[3] = { fwd[0], fwd[1], fwd[2] };
                const float a = yaw * 0.0174533f;
                Yaw(probe, std::sin(a), std::cos(a));
                const float d[3] = { probe[0] - fwd[0], probe[1] - fwd[1], probe[2] - fwd[2] };
                const float sign = Dot(d, right) * f.sideSign * yaw > 0.0f ? 1.0f : -1.0f;
                const float sa = std::sin(a * sign);
                const float ca = std::cos(a * sign);
                for (int row = 0; row < 3; ++row)
                {
                    Yaw(f.rot + row * 3, sa, ca);
                }
            }
            if (pitch != 0.0f)
            {
                // do not pitch beyond the vertical
                const float cur = std::asin(std::fmax(-1.0f, std::fmin(fwd[1], 1.0f))) * 57.2958f;
                const float next = std::fmax(-89.0f, std::fmin(cur + pitch, 89.0f));
                const float a = (next - cur) * 0.0174533f;
                RotatePair(fwd, up, std::sin(a), std::cos(a));
            }
            float speed = g_freeSpeed * f.speedScale;
            if (KeyHeld(VK_SHIFT))
            {
                speed *= g_freeFast;
            }
            if (KeyHeld(VK_CONTROL))
            {
                speed *= 0.2f;
            }
            const float mf = (KeyHeld(VK_NUMPAD8) ? 1.0f : 0.0f) -
                             (KeyHeld(VK_NUMPAD5) || KeyHeld(VK_NUMPAD2) ? 1.0f : 0.0f);
            const float ms = ((KeyHeld(VK_NUMPAD6) ? 1.0f : 0.0f) - (KeyHeld(VK_NUMPAD4) ? 1.0f : 0.0f)) * f.sideSign;
            const float mu = (KeyHeld(VK_NUMPAD9) ? 1.0f : 0.0f) - (KeyHeld(VK_NUMPAD3) ? 1.0f : 0.0f);
            // start and stop softly (0.12 s)
            for (int i = 0; i < 3; ++i)
            {
                const float target = (fwd[i] * mf + right[i] * ms + (i == 1 ? mu : 0.0f)) * speed;
                Smooth(f.vel[i], target, 0.12f, dt);
                f.pos[i] += f.vel[i] * dt;
            }
        }

        std::memcpy(out, f.pos, sizeof(f.pos));
        std::memcpy(out + 3, f.rot, sizeof(f.rot));
        RebuildView(out);
        if (view)
        {
            At<float>(view, 0x130) = f.fov * 0.5f;
        }
        const DWORD tick = GetTickCount();
        if (g_measure && tick - g_camLogTick >= 1000)
        {
            g_camLogTick = tick;
            Log("Camera: free camera %.1f %.1f %.1f, forward %.2f %.2f %.2f", f.pos[0], f.pos[1], f.pos[2], f.rot[6],
                f.rot[7], f.rot[8]);
        }
    }
}
