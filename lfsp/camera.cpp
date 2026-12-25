// Cameras: cinematic and action camera, the menu camera (mouse) and the sound position for the TV cameras.

#include "lfsp_internal.h"

namespace lfsp
{
    // ---- Camera: Cinematic (11.1) and Action (11.2), doc/KAMERA.md ----
    constexpr std::uintptr_t kCamSet      = 0x465790; // cdecl(player, type)
    constexpr std::uintptr_t kCamDirector = 0x413B80; // cdecl(char apply)
    constexpr std::uintptr_t kCamApplyElem = 0x413960; // cdecl(short camera element)
    constexpr std::uintptr_t kCamFirstElem = 0x46D890; // first matching camera element
    constexpr std::uintptr_t kCamElems    = 0x628168; // -> vector of the camera elements
    constexpr std::uintptr_t kCamTriggers = 0x628174; // -> vector of the triggers
    constexpr std::uintptr_t kCars        = 0x5E8C00; // cars in the race
    constexpr std::uintptr_t kCarCount    = 0x5E8BFC;
    constexpr std::uintptr_t kPlayerIndex = 0x65741C;
    constexpr std::uintptr_t kFollowIndex = 0x606858; // car that the director follows
    constexpr std::uintptr_t kFrameViews  = 0x628140; // -> +4 main view (view + 0x130 = half FOV)
    constexpr std::uintptr_t kCamList     = 0x658294; // car[0].camera: four camera types of the camera key

    constexpr std::size_t kCarCamElem = 0x10E4;
    constexpr std::uintptr_t kCamElemVtable = 0x5B4228; // CCameraElem: +8 position, +0x78 type, +0x7C sets the camera

    using CamSetFn   = void (__cdecl *)(int player, int type);
    using DirectorFn = void (__cdecl *)(int apply);
    using ApplyElemFn = void (__cdecl *)(int elem);
    using FirstElemFn = unsigned (__cdecl *)();
    using TransposeFn = void (__cdecl *)(const float * src, float * dst);
    using VecMatFn    = void (__cdecl *)(int count, const float * vec, const float * mat, float * out);
    using SetRotFn    = void (__thiscall *)(float * matrix, const float * rot);
    using SetPosFn    = void (__thiscall *)(float * matrix, const float * pos);

    CamTickFn  g_origCamTick = nullptr;
    CamViewFn  g_origCamView = nullptr;
    CamCycleFn g_origCamCycle = nullptr;
    CamPauseFn g_origCamPause = nullptr;

    bool g_cineActive = false;
    int g_cineLastElem = -1;
    bool g_actionOn = true;
    DWORD g_camLogTick = 0;

    struct ActionState
    {
        bool valid = false;
        LARGE_INTEGER last = {};
        float carPos[3] = {};
        float fwd[3] = {};
        float vel[3] = {};
        float sampleAge = 0.0f;   // seconds since the last change of the car data
        float accFwd = 0.0f;      // long acceleration m/s² (smoothed)
        float accUp = 0.0f;
        float accUpSlow = 0.0f;
        float bump = 0.0f;        // bumps (high pass of the vertical acceleration)
        float lat = 0.0f;         // lateral acceleration m/s², + = right turn
        float side = 0.0f, look = 0.0f, pull = 0.0f, fov = 0.0f, roll = 0.0f;
        float sideV = 0.0f, lookV = 0.0f, rollV = 0.0f; // speeds of the corner springs
        float latSlow = 0.0f;     // slow lateral acceleration, the difference = push when turning in
        float latBuild = 0.0f;    // lateral acceleration built up slowly (ActionBuildUp)
        float impact = 0.0f;      // crash shake, fades out
        float springY = 0.0f, springV = 0.0f; // height of the camera swinging behind
        float shakeAmpS = 0.0f;   // smoothed size of the shake on rough ground
        float shakeT = 0.0f;
        float wallCorr[3] = {};   // offset from the wall check (smoothed when it lets go)
        bool wallHit = false;
    };
    ActionState g_act;

    float Dot(const float * a, const float * b)
    {
        return a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
    }

    unsigned char * CamState(int player)
    {
        return reinterpret_cast<unsigned char *>(kCamState + static_cast<std::size_t>(player) * 0x10C);
    }

    short CamType(int player)
    {
        return At<short>(CamState(player), 0xBC);
    }

    bool InRace()
    {
        return !InFrontend() && *reinterpret_cast<int *>(kGameMode) < 2;
    }

    int VectorCount(std::uintptr_t global)
    {
        const auto * v = *reinterpret_cast<int **>(global);
        return v ? (v[1] - v[0]) / 4 : 0;
    }

    unsigned char * PlayerCar()
    {
        const int index = *reinterpret_cast<int *>(kPlayerIndex);
        if (index < 0 || index >= *reinterpret_cast<int *>(kCarCount))
        {
            return nullptr;
        }
        return reinterpret_cast<unsigned char **>(kCars)[index];
    }

    // Director of the replay in the race: follows the player car; apply = 0 only tracks the zones.
    void RunDirector(bool apply)
    {
        int & follow = *reinterpret_cast<int *>(kFollowIndex);
        const int saved = follow;
        follow = *reinterpret_cast<int *>(kPlayerIndex);
        reinterpret_cast<DirectorFn>(kCamDirector)(apply ? 1 : 0);
        follow = saved;
    }

    void EnterCinematic()
    {
        unsigned char * car = PlayerCar();
        const int elems = VectorCount(kCamElems);
        if (!car || elems <= 0 || VectorCount(kCamTriggers) <= 0)
        {
            Log("Camera: Cinematic not possible (car %p, %d cameras, %d triggers)", car, elems,
                VectorCount(kCamTriggers));
            return;
        }
        RunDirector(false);
        // Zone camera if it sets a track camera and is near; else the nearest track camera (v6l stayed on the chase
        // camera until the first zone, car + 0x10E4 is 0 at the start of the race)
        const float * carPos = &At<float>(car, kCarPos);
        // [0x628168] -> vector { begin, end, capacity } (like Trk_ScnGetCamera); v6n read the vector itself as a list
        auto * const * list = *reinterpret_cast<unsigned char * const * const *>(*reinterpret_cast<std::uintptr_t *>(kCamElems));
        auto distance2 = [&](int i) {
            unsigned char * e = list[i];
            if (!e || At<std::uintptr_t>(e, 0) != kCamElemVtable || At<int>(e, 0x7C) == 0)
            {
                return -1.0f; // no CCameraElem or it sets no camera
            }
            const float d[3] = { At<float>(e, 8) - carPos[0], At<float>(e, 0xC) - carPos[1], At<float>(e, 0x10) - carPos[2] };
            return Dot(d, d);
        };
        int elem = At<int>(car, kCarCamElem);
        if (elem < 0 || elem >= elems || distance2(elem) < 0.0f || distance2(elem) > 250.0f * 250.0f)
        {
            int best = -1;
            float bestD = 0.0f;
            for (int i = 0; i < elems; ++i)
            {
                const float d = distance2(i);
                if (d >= 0.0f && (best < 0 || d < bestD))
                {
                    best = i;
                    bestD = d;
                }
            }
            elem = best >= 0 ? best : static_cast<int>(reinterpret_cast<FirstElemFn>(kCamFirstElem)());
            At<int>(car, kCarCamElem) = elem;
        }
        g_cineActive = true;
        g_cineLastElem = elem;
        reinterpret_cast<ApplyElemFn>(kCamApplyElem)(elem);
        Log("Camera: Cinematic on, track camera %d of %d (type %d), %d triggers", elem, elems, CamType(0),
            VectorCount(kCamTriggers));
    }

    void LeaveCinematic(bool restore)
    {
        g_cineActive = false;
        if (restore)
        {
            // back to the view of the current place of the camera key (list per camera from 0x658294, step 0x580)
            const int slot = At<short>(CamState(0), 0xBE) & 3;
            reinterpret_cast<CamSetFn>(kCamSet)(0, *reinterpret_cast<short *>(CarAddr(kCamList) + slot * 4));
        }
        Log("Camera: Cinematic off, type %d", CamType(0));
    }

    void __cdecl HookCamCycle(int player)
    {
        if (player == 0 && InRace())
        {
            if (g_cineActive)
            {
                LeaveCinematic(false); // the game switches to the next place at once (3 -> 0)
            }
            else if (g_cineInCycle && (At<short>(CamState(0), 0xBE) & 3) == 3 &&
                     (At<unsigned char>(CamState(0), 0xC0) & 0x80) == 0)
            {
                EnterCinematic();
                if (g_cineActive)
                {
                    return; // the place stays 3, the next press goes to place 0
                }
            }
        }
        g_origCamCycle(player);
        g_act.valid = false;
    }

    void __cdecl HookCamTick()
    {
        g_origCamTick();
        if (!InRace())
        {
            g_cineActive = false;
            return;
        }
        if (g_cineKey && KeyPressed(g_cineKey, g_cineKeyDown))
        {
            if (g_cineActive)
            {
                LeaveCinematic(true);
            }
            else
            {
                EnterCinematic();
            }
        }
        if (g_actionKey && KeyPressed(g_actionKey, g_actionKeyDown))
        {
            g_actionOn = !g_actionOn;
            g_act.valid = false;
            Log("Camera: Action %s", g_actionOn ? "on" : "off");
        }
        if (g_cineActive)
        {
            RunDirector(true); // changes the track camera as soon as the car drives into a new zone
            unsigned char * car = PlayerCar();
            if (car && At<int>(car, kCarCamElem) != g_cineLastElem)
            {
                g_cineLastElem = At<int>(car, kCarCamElem);
                Log("Camera: Cinematic changes to track camera %d (type %d)", g_cineLastElem, CamType(0));
            }
        }
        else if (g_cineInCycle || g_cineKey)
        {
            RunDirector(false); // keep the zones up to date, so that Cinematic has the right camera at once
        }
    }

    // While a dialog is open in the race (pause menu, results), Game_CamTick does not compute the camera by type. It
    // calls Game_CamApplyRotation instead, once per frame: position = car + offset (camera + 0x08), turned by F2..F4.
    // Track cameras have no such offset, their entry in the table 0x5CF610 is 0 / 0 / 0. The camera went into the centre
    // of the car, the view direction (car - camera) was a zero vector and the view matrix became NaN: only the clear
    // colour was left on the screen, and nothing was culled any more, so the frame rate dropped. The place of the track
    // camera was also lost for the time after the menu. The original never gets here with a track camera, only Cinematic
    // does. So these types stay where they are.
    void __cdecl HookCamPause(int player)
    {
        const short type = CamType(player);
        if (type < 10 || type > 12) // CircleCam, SplineCam, TVCam
        {
            g_origCamPause(player);
            return;
        }
        static DWORD lastTick = 0;
        const DWORD tick = GetTickCount();
        if (lastTick == 0 || tick - lastTick > 1000)
        {
            const float * pos = &At<float>(CamState(player), 0x24);
            Log("Camera: dialog open, track camera (type %d) stays at %.1f %.1f %.1f", type, pos[0], pos[1], pos[2]);
        }
        lastTick = tick;
    }

    // Smoothing that does not depend on the frame rate: moves value towards target in tau seconds.
    void Smooth(float & value, float target, float tau, float dt)
    {
        value += (target - value) * (1.0f - std::exp(-dt / std::fmax(tau, 1e-3f)));
    }

    // Damped spring (w in rad/s, zeta < 1 overshoots), semi-implicit.
    void Spring(float & value, float & speed, float target, float w, float zeta, float dt)
    {
        speed += (w * w * (target - value) - 2.0f * zeta * w * speed) * dt;
        value += speed * dt;
    }

    // Turns v around the vertical world axis; sin/cos of the angle.
    void Yaw(float * v, float s, float c)
    {
        const float x = v[0];
        const float z = v[2];
        v[0] = x * c + z * s;
        v[2] = -x * s + z * c;
    }

    // Build the rest of the view again as at the end of Game_CamView (after position/rotation in out changed)
    void RebuildView(float * out)
    {
        reinterpret_cast<TransposeFn>(0x532A00)(out + 3, out + 0xF);
        std::memcpy(out + 0x18, out + 0xF, 9 * sizeof(float));
        reinterpret_cast<SetRotFn>(0x466280)(out + 0x21, out + 3);
        reinterpret_cast<SetPosFn>(0x466220)(out + 0x21, out);
        const float negPos[3] = { -out[0], -out[1], -out[2] };
        reinterpret_cast<VecMatFn>(0x532A40)(1, negPos, out + 0xF, out + 0xC);
    }

    EngineVoiceFn g_origEngineVoice = nullptr;
    DWORD g_engineLogTick = 0;

    void __cdecl HookEngineVoice(int slot, int volume, int pitch, int a4, int a5, int a6, int a7, int a8)
    {
        if (slot == 0 && volume > 0 && InRace() && !g_cineActive && CamType(0) <= 1)
        {
            unsigned char * car = *reinterpret_cast<unsigned char **>(kCamState);
            void * model = car ? At<void *>(car, 0x74C) : nullptr;
            const auto it = model ? g_models.find(model) : g_models.end();
            if (it != g_models.end())
            {
                const ModelState & st = it->second;
                const float max = SlotMax(model, kAnimSlotRoof);
                const float roof =
                    max > 0.0f ? std::fmin(std::fmax(SlotValue(model, kAnimSlotRoof) / max, 0.0f), 1.0f) : st.panelOpen;
                float win = st.windowsOpen ? 1.0f : 0.0f;
                if (st.shiftApplied > 0.0f && g_windowDepth > 0.0f)
                {
                    win = std::fmin(st.shiftApplied / g_windowDepth, 1.0f);
                }
                const float gain = 1.0f + roof * g_engineRoofBoost + win * g_engineWindowBoost;
                const int boosted = std::min(127, static_cast<int>(volume * gain + 0.5f));
                const DWORD tick = GetTickCount();
                if (g_measure && tick - g_engineLogTick >= 1000)
                {
                    g_engineLogTick = tick;
                    Log("Engine: roof %.2f, windows %.2f -> volume %d -> %d", roof, win, volume, boosted);
                }
                volume = boosted;
            }
        }
        g_origEngineVoice(slot, volume, pitch, a4, a5, a6, a7, a8);
    }

    CamListenerFn g_origCamListener = nullptr;
    DWORD g_tvSoundLogTick = 0;

    // Cinematic: all cameras of the director. Replay: only the pure track types, the chase cameras stay normal.
    bool UsesTrackCamSound(short type)
    {
        if (type == 12)
        {
            return true;
        }
        if (g_cineActive)
        {
            return type >= 2;
        }
        return *reinterpret_cast<int *>(kGameMode) >= 2 && type >= 8 && type <= 11;
    }

    void __cdecl HookCamListener(int player, float * out, int * motion)
    {
        g_origCamListener(player, out, motion);
        unsigned char * cam = CamState(player);
        unsigned char * car = At<unsigned char *>(cam, 0);
        const short type = At<short>(cam, 0xBC);
        if (g_tvSoundDist <= 0.0f || !car || !UsesTrackCamSound(type))
        {
            return;
        }
        const float * carPos = &At<float>(car, kCarPos);
        const float d[3] = { out[0] - carPos[0], out[1] - carPos[1], out[2] - carPos[2] };
        const float dist = std::sqrt(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
        if (dist < 0.01f)
        {
            return; // no direction to the car
        }
        const float k = g_tvSoundDist / dist;
        for (int i = 0; i < 3; ++i)
        {
            out[i] = carPos[i] + d[i] * k;
        }
        const DWORD tick = GetTickCount();
        if (g_measure && tick - g_tvSoundLogTick >= 1000)
        {
            g_tvSoundLogTick = tick;
            Log("Sound: camera type %d, %.1f m from the car, listener at %.1f m", type, dist, g_tvSoundDist);
        }
    }

    // Windows whose procedure LFSP has replaced, with the procedure before. If the game (or a wrapper) makes the window
    // again, kGameWindow holds another HWND; that one is then switched too (until v9u only the first).
    struct SubclassedWindow
    {
        HWND window;
        WNDPROC orig;
    };
    SubclassedWindow g_wndProcs[4] = {};

    WNDPROC OrigWndProc(HWND window)
    {
        for (const auto & w : g_wndProcs)
        {
            if (w.window == window)
            {
                return w.orig;
            }
        }
        return nullptr;
    }
    // ---- Menu camera (doc/KAMERA.md §6) ----
    constexpr std::size_t kFeRoom = 0xE8;  // active 3D room (FE3DRoom), 0 = none
    constexpr std::size_t kFeView = 0xFC;  // view of the 3D room
    constexpr std::size_t kViewCam = 0xB8; // camera block: +0 rotation transposed, +0x24 offset, +0x30 rotation
                                           // (rows right, up, forward), +0x54 position

    struct MenuCamState
    {
        bool dragging = false; // right mouse button held
        bool active = false;   // own camera in the camera block
        bool reset = false;    // middle mouse button
        POINT anchor = {};     // mouse pointer when pressed (screen), stays there while dragging
        void * view = nullptr;
        void * room = nullptr;
        void * screen = nullptr; // current menu (FeScreen)
        float saved[24] = {};  // camera block of the game
        float pos[3] = {};
        float yaw = 0.0f;      // degrees, around the world up axis
        float pitch = 0.0f;    // degrees
        float sideSign = 1.0f; // row 0 of the game · computed right
        float vel[3] = {};     // smoothed movement, m/s
        LARGE_INTEGER last = {};
    };
    MenuCamState g_menu;
    volatile LONG g_menuWheel = 0;

    unsigned char * FeApp()
    {
        return *reinterpret_cast<unsigned char **>(kFeGlobal);
    }

    // Start/end dragging: mouse pointer hidden, kept in the window and at the end put back where it was pressed
    void MenuCamDrag(bool on)
    {
        if (on == g_menu.dragging)
        {
            return;
        }
        g_menu.dragging = on; // before ReleaseCapture: WM_CAPTURECHANGED comes back at once
        const HWND window = *reinterpret_cast<HWND *>(kGameWindow);
        if (on)
        {
            GetCursorPos(&g_menu.anchor);
            InterlockedExchange(&g_menuWheel, 0);
            if (window)
            {
                SetCapture(window);
                RECT rc = {};
                GetClientRect(window, &rc);
                MapWindowPoints(window, nullptr, reinterpret_cast<POINT *>(&rc), 2);
                ClipCursor(&rc);
            }
            ShowCursor(FALSE);
        }
        else
        {
            ClipCursor(nullptr);
            if (window && GetCapture() == window)
            {
                ReleaseCapture();
            }
            SetCursorPos(g_menu.anchor.x, g_menu.anchor.y);
            ShowCursor(TRUE);
        }
    }

    // Messages in a menu with a 3D room; true = drop (the menu never sees the right and middle mouse button,
    // and while dragging no mouse movement, no wheel and no key presses)
    bool MenuCamMessage(UINT message, WPARAM wparam)
    {
        unsigned char * app = FeApp();
        if (!app || !At<void *>(app, kFeRoom))
        {
            MenuCamDrag(false);
            return false;
        }
        switch (message)
        {
        case WM_RBUTTONDOWN:
        case WM_RBUTTONDBLCLK:
            MenuCamDrag(true);
            return true;
        case WM_RBUTTONUP:
            MenuCamDrag(false);
            return true;
        case WM_MBUTTONDOWN:
        case WM_MBUTTONDBLCLK:
            g_menu.reset = true;
            return true;
        case WM_MBUTTONUP:
            return true;
        case WM_CAPTURECHANGED:
        case WM_KILLFOCUS:
            MenuCamDrag(false);
            return false;
        case WM_ACTIVATEAPP:
            if (!wparam)
            {
                MenuCamDrag(false);
            }
            return false;
        default:
            break;
        }
        if (!g_menu.dragging)
        {
            return false;
        }
        if (message == WM_MOUSEWHEEL)
        {
            InterlockedExchangeAdd(&g_menuWheel, static_cast<short>(HIWORD(wparam)));
            return true;
        }
        // key releases go through, else a key pressed before dragging would stay stuck in the menu
        return (message >= WM_MOUSEFIRST && message <= WM_MOUSELAST) || message == WM_KEYDOWN || message == WM_CHAR;
    }

    // Window procedure of the game: in the free camera the mouse does not reach the game (moving the HUD, right click =
    // pause menu); the mouse wheel changes the speed. In the menu the messages of the menu camera.
    LRESULT CALLBACK GameWndProc(HWND window, UINT message, WPARAM wparam, LPARAM lparam)
    {
        const WNDPROC orig = OrigWndProc(window);
        // Free camera and menu camera only apply to the current game window; an older window that still lives gets
        // its messages unchanged.
        if (window == *reinterpret_cast<HWND *>(kGameWindow))
        {
            if (g_menuCam && !g_free.on && MenuCamMessage(message, wparam))
            {
                return 0;
            }
            if (g_free.on && message >= WM_MOUSEFIRST && message <= WM_MOUSELAST)
            {
                if (message == WM_MOUSEWHEEL)
                {
                    InterlockedExchangeAdd(&g_freeWheel, static_cast<short>(HIWORD(wparam)));
                }
                return 0;
            }
            if (g_free.on && message == WM_SETCURSOR && LOWORD(lparam) == HTCLIENT)
            {
                SetCursor(nullptr);
                return TRUE;
            }
        }
        return orig ? CallWindowProcA(orig, window, message, wparam, lparam)
                    : DefWindowProcA(window, message, wparam, lparam);
    }

    void InstallGameWndProc()
    {
        static HWND failed = nullptr; // do not try again (and log) every frame once it failed
        const HWND window = *reinterpret_cast<HWND *>(kGameWindow);
        if (!window || window == failed)
        {
            return;
        }
        // Switch every window at most once, even if another procedure is there by now: if another module (dx11z, SDL,
        // DDrawCompat) hooked in after us, its procedure calls GameWndProc; switching a second time would make a loop
        // GameWndProc -> other procedure -> GameWndProc.
        if (OrigWndProc(window))
        {
            return;
        }
        // reuse the place of a window that does not exist any more
        SubclassedWindow * slot = nullptr;
        for (auto & w : g_wndProcs)
        {
            if (!w.window || !IsWindow(w.window))
            {
                slot = &w;
                break;
            }
        }
        if (!slot)
        {
            return; // four windows switched and all still there: nothing more
        }
        // Store first, then switch: already the first message to GameWndProc finds the old procedure.
        // GetWindowLongPtrA returns it in the same form in which SetWindowLongPtrA gives it back later.
        slot->window = window;
        slot->orig = reinterpret_cast<WNDPROC>(GetWindowLongPtrA(window, GWLP_WNDPROC));
        const auto previous = reinterpret_cast<WNDPROC>(
            SetWindowLongPtrA(window, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(&GameWndProc)));
        if (!previous)
        {
            slot->window = nullptr;
            slot->orig = nullptr;
            failed = window;
        }
        else
        {
            slot->orig = previous;
        }
        Log("Camera: window procedure (free camera/menu camera) for window %p %s", static_cast<void *>(window),
            previous ? "active" : "failed");
    }

    // Turntable in the menu: FECar3DControl::Update turns the car by the time (Sys_TimerGetTicks at 0x4C086C), the
    // rooms turn light/shadow (FESpinning3DRoom 0x4EA0AE) or the stage of the dealer (0x4E8CF5) with it. These three
    // calls get the time here: while the menu camera is active it stands still, after that it goes on without a
    // jump.
    constexpr std::uintptr_t kTimerNow = 0x6B7C7C; // time of the game (Sys_TimerGetTicks only reads this value)
    bool g_spinStopped = false;
    int g_spinFrozen = 0; // turning time when stopped
    int g_spinOffset = 0; // total stopped time

    int __cdecl MenuSpinTime()
    {
        const int now = *reinterpret_cast<int *>(kTimerNow);
        const bool stop = g_menu.active && g_menuCamStopSpin;
        if (stop && !g_spinStopped)
        {
            g_spinStopped = true;
            g_spinFrozen = now - g_spinOffset;
        }
        else if (!stop && g_spinStopped)
        {
            g_spinStopped = false;
            g_spinOffset = now - g_spinFrozen;
        }
        return stop ? g_spinFrozen : now - g_spinOffset;
    }

    // Replacement for CALL Sys_TimerGetTicks: the original only changes EAX
    __declspec(naked) void MenuSpinTimeDetour()
    {
        __asm
        {
            push ecx
            push edx
            call MenuSpinTime
            pop edx
            pop ecx
            ret
        }
    }

    // Current menu of the lowest layer (FRONT_END + 0xD8: vector of the layers, layer +0 = current menu);
    // dialogs are in their own layers above it
    void * FeScreen(unsigned char * app)
    {
        const auto * layers = At<std::uintptr_t *>(app, 0xD8); // {begin, end, capacity}
        if (!layers || layers[0] == layers[1])
        {
            return nullptr;
        }
        const auto * layer = *reinterpret_cast<std::uintptr_t **>(layers[0]);
        return layer ? reinterpret_cast<void *>(layer[0]) : nullptr;
    }

    // Every frame before the menu is drawn: set the camera block of the menu view
    void MenuCamFrame(unsigned char * app)
    {
        MenuCamState & m = g_menu;
        unsigned char * view = At<unsigned char *>(app, kFeView);
        void * room = At<void *>(app, kFeRoom);
        // the same room stays over several menus (👤: the camera stood still when the menu changed)
        void * screen = g_menuCamKeep ? nullptr : FeScreen(app);
        float * cam = view ? reinterpret_cast<float *>(view + kViewCam) : nullptr;
        // Numpad 0: back to the camera of the game (as with the free camera)
        static bool resetDown = false;
        if (KeyPressed(VK_NUMPAD0, resetDown) && m.active)
        {
            m.reset = true;
        }
        if (view != m.view || room != m.room || screen != m.screen || m.reset)
        {
            if (m.active && view == m.view && cam)
            {
                std::memcpy(cam, m.saved, sizeof(m.saved));
                Log("Menu camera: back to the camera of the game (%s)",
                    m.reset ? "numpad 0 / middle mouse button" : room != m.room ? "new 3D room" : "other menu");
            }
            m.active = false;
            m.reset = false;
            m.view = view;
            m.room = room;
            m.screen = screen;
        }
        if (!cam || !room)
        {
            MenuCamDrag(false);
            return;
        }
        InstallGameWndProc();

        LARGE_INTEGER now = {};
        LARGE_INTEGER freq = {};
        QueryPerformanceCounter(&now);
        QueryPerformanceFrequency(&freq);
        const float dt = m.last.QuadPart ? std::fmin(0.1f, static_cast<float>(now.QuadPart - m.last.QuadPart) /
                                                                static_cast<float>(freq.QuadPart))
                                         : 0.0f;
        m.last = now;

        if (m.dragging)
        {
            // release missed (the message went elsewhere) or Alt+Tab
            HWND fg = GetForegroundWindow();
            DWORD pid = 0;
            GetWindowThreadProcessId(fg, &pid);
            if (pid != GetCurrentProcessId() || !KeyHeld(VK_RBUTTON))
            {
                MenuCamDrag(false);
            }
        }
        if (m.dragging && !m.active)
        {
            // start at the camera of the game (in the menu else fixed: position 0, looking +z)
            std::memcpy(m.saved, cam, sizeof(m.saved));
            std::memcpy(m.pos, cam + 0x15, sizeof(m.pos));
            const float * right = cam + 0xC;
            const float * fwd = cam + 0x12;
            m.yaw = std::atan2(fwd[0], fwd[2]) * 57.2958f;
            m.pitch = std::asin(std::fmax(-1.0f, std::fmin(fwd[1], 1.0f))) * 57.2958f;
            const float a = m.yaw * 0.0174533f;
            const float r[3] = { std::cos(a), 0.0f, -std::sin(a) };
            m.sideSign = Dot(right, r) < 0.0f ? -1.0f : 1.0f;
            std::memset(m.vel, 0, sizeof(m.vel));
            m.active = true;
            Log("Menu camera on at %.2f %.2f %.2f, look %.1f / %.1f degrees, side %.0f", m.pos[0], m.pos[1], m.pos[2],
                m.yaw, m.pitch, m.sideSign);
        }
        if (!m.active)
        {
            return;
        }

        float mf = 0.0f; // forward
        float ms = 0.0f; // right
        float mu = 0.0f; // up
        float step = 0.0f; // mouse wheel: jump forward, m
        float speed = g_menuCamSpeed;
        if (m.dragging)
        {
            POINT cursor = {};
            GetCursorPos(&cursor);
            // Look: mouse, plus numpad / * left/right and 7/1 up/down at 90 degrees/s as with the free camera
            const float turn = 90.0f * dt;
            const float keyYaw = (KeyHeld(VK_MULTIPLY) ? turn : 0.0f) - (KeyHeld(VK_DIVIDE) ? turn : 0.0f);
            const float keyPitch = (KeyHeld(VK_NUMPAD7) ? turn : 0.0f) - (KeyHeld(VK_NUMPAD1) ? turn : 0.0f);
            m.yaw += ((cursor.x - m.anchor.x) * g_menuCamMouse + keyYaw) * m.sideSign;
            m.pitch = std::fmax(-89.0f, std::fmin(m.pitch - (cursor.y - m.anchor.y) * std::fabs(g_menuCamMouse) +
                                                      keyPitch, 89.0f));
            if (cursor.x != m.anchor.x || cursor.y != m.anchor.y)
            {
                SetCursorPos(m.anchor.x, m.anchor.y);
            }
            if (KeyHeld(VK_SHIFT))
            {
                speed *= 4.0f;
            }
            if (KeyHeld(VK_CONTROL))
            {
                speed *= 0.2f;
            }
            // movement as with the free camera
            mf = (KeyHeld(VK_NUMPAD8) ? 1.0f : 0.0f) - (KeyHeld(VK_NUMPAD5) || KeyHeld(VK_NUMPAD2) ? 1.0f : 0.0f);
            ms = (KeyHeld(VK_NUMPAD6) ? 1.0f : 0.0f) - (KeyHeld(VK_NUMPAD4) ? 1.0f : 0.0f);
            mu = (KeyHeld(VK_NUMPAD9) ? 1.0f : 0.0f) - (KeyHeld(VK_NUMPAD3) ? 1.0f : 0.0f);
            step = InterlockedExchange(&g_menuWheel, 0) / 120.0f * speed * 0.15f;
        }

        const float a = m.yaw * 0.0174533f;
        const float p = m.pitch * 0.0174533f;
        const float fwd[3] = { std::sin(a) * std::cos(p), std::sin(p), std::cos(a) * std::cos(p) };
        const float right[3] = { std::cos(a), 0.0f, -std::sin(a) };
        const float up[3] = { fwd[1] * right[2] - fwd[2] * right[1], fwd[2] * right[0] - fwd[0] * right[2],
                              fwd[0] * right[1] - fwd[1] * right[0] };
        // start and stop softly (0.12 s), after letting go the camera glides out
        for (int i = 0; i < 3; ++i)
        {
            const float target = (fwd[i] * mf + right[i] * ms + (i == 1 ? mu : 0.0f)) * speed;
            Smooth(m.vel[i], target, 0.12f, dt);
            m.pos[i] += m.vel[i] * dt + fwd[i] * step;
        }

        float rot[9] = {};
        for (int i = 0; i < 3; ++i)
        {
            rot[i] = right[i] * m.sideSign;
            rot[3 + i] = up[i];
            rot[6 + i] = fwd[i];
        }
        reinterpret_cast<SetRotFn>(0x466280)(cam, rot);
        reinterpret_cast<SetPosFn>(0x466220)(cam, m.pos);
        const DWORD tick = GetTickCount();
        if (g_measure && m.dragging && tick - g_camLogTick >= 1000)
        {
            g_camLogTick = tick;
            Log("Menu camera %.2f %.2f %.2f, look %.1f / %.1f degrees", m.pos[0], m.pos[1], m.pos[2], m.yaw, m.pitch);
        }
    }

    FeDrawFn g_origFeDraw = nullptr;

    void __fastcall HookFeDraw(void * app)
    {
        if (app)
        {
            MenuCamFrame(static_cast<unsigned char *>(app));
        }
        g_origFeDraw(app);
    }

    // The right stick of the gamepad turns the camera in nfs5_enhanced.asi ([StickCamera] in nfs5_enhanced.ini), after
    // HookCamView (doc/KAMERA.md §7). Tells it for this frame whether the stick may turn the view (not Cinematic, free
    // camera) and how much higher LFSP puts the camera. Returns how far the stick has the view, 0..1.
    float StickCamera(bool allowed, float raised)
    {
        using StickCameraFn = float (__cdecl *)(int allowed, float raised);
        static bool lookedUp = false; // in the race every plugin is loaded
        static StickCameraFn call = nullptr;
        if (!lookedUp)
        {
            lookedUp = true;
            if (const HMODULE module = GetModuleHandleA("nfs5_enhanced.asi"))
            {
                call = reinterpret_cast<StickCameraFn>(reinterpret_cast<void *>(GetProcAddress(module, "NFS5E_StickCamera")));
            }
            Log("Camera: stick camera of nfs5_enhanced.asi %s", call ? "found" : "not there (too old or missing)");
        }
        return call ? call(allowed ? 1 : 0, raised) : 0.0f;
    }

    void __cdecl HookCamView(int player, float * out, int mirror)
    {
        g_origCamView(player, out, mirror);
        if (player != 0 || mirror == 1)
        {
            return; // rear view mirror and second player stay as in the game
        }
        if (g_freeKey && !InFrontend() && KeyPressed(g_freeKey, g_freeKeyDown))
        {
            g_free.on = !g_free.on;
            g_free.valid = false;
            g_act.valid = false;
            if (g_free.on)
            {
                InstallGameWndProc();
                g_free.speedScale = 1.0f;
            }
            else
            {
                FreeCamCapture(false);
                Log("Camera: free camera off");
            }
        }
        if (g_free.on && InFrontend())
        {
            g_free.on = false;
            g_free.valid = false;
            FreeCamCapture(false);
        }
        if (g_free.on)
        {
            StickCamera(false, 0.0f);
            unsigned char * view = nullptr;
            if (const auto frame = *reinterpret_cast<unsigned char **>(kFrameViews))
            {
                view = At<unsigned char *>(frame, 4);
            }
            FreeCamView(out, view);
            return;
        }
        unsigned char * car = *reinterpret_cast<unsigned char **>(kCamState);
        unsigned char * view = nullptr;
        if (const auto frame = *reinterpret_cast<unsigned char **>(kFrameViews))
        {
            view = At<unsigned char *>(frame, 4);
        }
        // Cockpit FOV (inside views BumperCam/BumperCam2): view + 0x130 = half angle, the game uses 37.5
        // fixed value, no increase with speed (👤: that only belongs to the Action camera)
        if (g_cockpitFov > 0.0f && view && car && !g_cineActive && InRace() && CamType(0) <= 1)
        {
            At<float>(view, 0x130) = g_cockpitFov * 0.5f;
        }
        // Minimum FOV for outside views: the zoom of the track cameras (Game_CamTrackZoom) narrows the FOV
        // with the distance without a lower limit; also applies in the replay (so not InRace()).
        // (Moving closer to the car instead of a wider FOV was tested and dropped, 👤.)
        if (g_replayMinFov > 0.0f && view && car && !InFrontend() && CamType(0) > 1)
        {
            const float half = At<float>(view, 0x130);
            const float minHalf = g_replayMinFov * 0.5f;
            if (half > 0.1f && half < minHalf)
            {
                const DWORD tick = GetTickCount();
                if (g_measure && tick - g_fovLogTick >= 1000)
                {
                    g_fovLogTick = tick;
                    Log("MinFov: type %d, FOV/2 %.2f -> %.2f, Near %.2f", CamType(0), half, minHalf,
                        At<float>(view, 0x18));
                }
                At<float>(view, 0x130) = minHalf;
                // Near plane: the zoom moves it far forward with (37.5 - FOV/2) / (FOV/2) (Game_CamTrackZoom,
                // view + 0x18); at up to ~12 m it cut off the nearby car and the road (👤 screenshot).
                // Here use the same value as the game for the minimum FOV, then Game_ViewApplyNear like the
                // original.
                const float nearPlane = minHalf < 37.5f ? std::fmax((37.5f - minHalf) / minHalf, 0.2f) : 0.5f;
                if (At<float>(view, 0x18) > nearPlane)
                {
                    At<float>(view, 0x18) = nearPlane;
                    reinterpret_cast<void (__fastcall *)(void *)>(0x4670F0)(view);
                }
            }
        }
        // Right stick: the Action effects fade out while the view is turned, so that they do not work against the stick
        const float turned = StickCamera(!g_cineActive, 0.0f);
        if (ActionCamera(out, view, car, 1.0f - turned))
        {
            StickCamera(!g_cineActive, g_actHeight);
        }
    }

    // Action effects on the finished view (11.2). effect = share of side offset, look, roll, moving closer, swinging and
    // shake (1 = all); height and FOV always stay. Returns whether the view was changed.
    bool ActionCamera(float * out, unsigned char * view, unsigned char * car, float effect)
    {
        if (!g_action || !g_actionOn || g_cineActive || !InRace() || !car ||
            (g_actionCams & (1u << (CamType(0) & 31))) == 0)
        {
            g_act.valid = false;
            return false;
        }
        ActionState & s = g_act;
        LARGE_INTEGER now = {};
        LARGE_INTEGER freq = {};
        QueryPerformanceCounter(&now);
        QueryPerformanceFrequency(&freq);
        const float * pos = &At<float>(car, kCarPos);
        const float * vel = &At<float>(car, kCarVel);
        const float * right = &At<float>(car, kCarRight);
        const float * fwd = &At<float>(car, kCarFwd);
        if (!s.valid)
        {
            s = ActionState();
            s.valid = true;
            s.last = now;
            std::memcpy(s.carPos, pos, sizeof(s.carPos));
            std::memcpy(s.fwd, fwd, sizeof(s.fwd));
            std::memcpy(s.vel, vel, sizeof(s.vel));
            s.springY = pos[1];
            s.springV = vel[1];
            return false;
        }
        const float dt = std::fmin(0.1f, static_cast<float>(now.QuadPart - s.last.QuadPart) / static_cast<float>(freq.QuadPart));
        s.last = now;
        if (dt <= 0.0f)
        {
            return false;
        }

        // Car data only change with the simulation tick; build derivatives only from new values.
        s.sampleAge += dt;
        if (std::memcmp(s.carPos, pos, sizeof(s.carPos)) != 0)
        {
            const float h = std::fmax(s.sampleAge, 1e-3f);
            float dv[3] = { (vel[0] - s.vel[0]) / h, (vel[1] - s.vel[1]) / h, (vel[2] - s.vel[2]) / h };
            float df[3] = { fwd[0] - s.fwd[0], fwd[1] - s.fwd[1], fwd[2] - s.fwd[2] };
            const float yawRate = Dot(df, right) / h; // + = right turn
            const float vFwd = Dot(vel, fwd);
            Smooth(s.accFwd, Dot(dv, fwd), 0.12f, h);
            Smooth(s.accUp, dv[1], 0.04f, h);
            Smooth(s.accUpSlow, dv[1], 0.4f, h);
            Smooth(s.lat, vFwd * yawRate, 0.15f, h);
            Smooth(s.bump, std::fabs(s.accUp - s.accUpSlow), 0.25f, h);
            // Shock (crash, landing): speed jump between two simulation values. v6o divided by the
            // time since the last new value; that made noise when standing and braking a shock (👤 "always when
            // braking, even slowly"). Full braking ≈ 0.2 m/s per step, crash/landing several m/s.
            const float jump2 = (pos[0] - s.carPos[0]) * (pos[0] - s.carPos[0]) + (pos[2] - s.carPos[2]) * (pos[2] - s.carPos[2]);
            if (jump2 > 20.0f * 20.0f)
            {
                s.valid = false; // car moved (restart after a crash): do not count as a shock, reset the springs
                return false;
            }
            const float dvel[3] = { vel[0] - s.vel[0], vel[1] - s.vel[1], vel[2] - s.vel[2] };
            const float hitDv = std::sqrt(Dot(dvel, dvel));
            if (hitDv > 3.0f)
            {
                if (s.impact < 0.05f)
                {
                    Log("Camera: shock %.1f m/s at %.1f m/s", hitDv, std::sqrt(Dot(vel, vel)));
                }
                s.impact = std::fmax(s.impact, std::fmin((hitDv - 3.0f) / 9.0f, 1.0f));
            }
            std::memcpy(s.carPos, pos, sizeof(s.carPos));
            std::memcpy(s.fwd, fwd, sizeof(s.fwd));
            std::memcpy(s.vel, vel, sizeof(s.vel));
            s.sampleAge = 0.0f;
        }
        const float speed = std::sqrt(Dot(vel, vel));

        // 1 Corner: camera to the outside, the car stays in the picture towards the inside of the corner, look slightly into
        // the corner, slight roll to the inside. Underdamped springs: when turning in the camera takes the swing along (push
        // from the change of the lateral acceleration), overshoots a bit and then follows the corner calmly.
        const float latN = std::fmax(-1.0f, std::fmin(s.lat / 9.81f, 1.0f)); // 1 g = full
        Smooth(s.latSlow, latN, 0.5f, dt);
        // v6p felt rubbery (👤): push 0.6 also when straightening (aimed beyond the centre) and
        // damping 0.5. Since v6q: push 0.3 only when turning in (lateral acceleration grows), damping 0.7;
        // back to the centre without overshoot (critically damped; 2.2 rad/s, since v7y 2.7 rad/s, 👤: a bit faster).
        // v6r: with the keyboard the lateral acceleration jumps to its value almost at once (👤: turning in too harsh).
        // So the effect builds up over ActionBuildUp, it gets stronger with longer steering; release 0.5 s (until v7x 0.6 s).
        const bool turningIn = latN * (latN - s.latSlow) > 0.0f;
        const bool building = std::fabs(latN) > std::fabs(s.latBuild) && latN * s.latBuild >= 0.0f;
        Smooth(s.latBuild, latN, building ? g_actBuildUp : 0.5f, dt);
        const float kick = turningIn ? 0.3f * g_actOvershoot : 0.0f;
        const float latT = std::fmax(-1.3f, std::fmin(s.latBuild + (latN - s.latSlow) * kick, 1.3f));
        const float zetaIn = std::fmax(0.35f, std::fmin(1.0f - 0.3f * g_actOvershoot, 1.0f));
        auto turnSpring = [&](float & value, float & speed, float target) {
            const bool back = std::fabs(target) < std::fabs(value);
            Spring(value, speed, target, back ? 2.7f : 4.0f, back ? 1.0f : zetaIn, dt);
        };
        // v6s: a bit stronger with speed (from 10 m/s, full at 60 m/s)
        const float speedN = std::fmax(0.0f, std::fmin((speed - 10.0f) / 50.0f, 1.0f));
        const float boost = 1.0f + g_actSpeedBoost * speedN;
        turnSpring(s.side, s.sideV, -latT * g_actSide * boost);
        turnSpring(s.look, s.lookV, latT * g_actLook * boost);
        turnSpring(s.roll, s.rollV, latT * g_actRoll * boost);
        // 2 Braking/crash: move closer (fast in, slowly back)
        const float brakeN = std::fmax(0.0f, std::fmin((-s.accFwd - 2.0f) / 10.0f, 1.0f));
        const float pullTarget = brakeN * g_actBrake;
        Smooth(s.pull, pullTarget, pullTarget > s.pull ? 0.15f : 0.6f, dt);
        // 3 Jumps/crests: camera height as a damped spring behind the car. The spring also follows the
        // climb speed of the car, so even slopes give no offset (v6l hung up to 0.8 m lower
        // uphill); it only swings on changes (crest, take-off, landing). Only a little downwards,
        // so that the view forward stays free.
        // v6y: the car height only changes with the simulation tick. Computed against the stepped height the
        // offset jumped per step by climb speed × step time (👤: shaking from ≈ 200 km/h, at high FPS like
        // blur). So between the steps carry it on with the climb speed.
        const float yNow = pos[1] + vel[1] * std::fmin(s.sampleAge, 0.05f);
        const float w = 7.0f;
        const float zeta = std::fmax(0.25f, std::fmin(0.85f - 0.3f * g_actOvershoot, 1.0f));
        s.springV += (w * w * (yNow - s.springY) + 2.0f * zeta * w * (vel[1] - s.springV)) * dt;
        s.springY += s.springV * dt;
        const float bounce = std::fmax(-0.25f, std::fmin((s.springY - yNow) * g_actBounce, 0.8f)) + g_actHeight;
        // 4 FOV: wider with speed, from 8 m/s, full at 60 m/s (v6l–v6r linear up to 70 m/s, 👤 too little)
        Smooth(s.fov, std::fmax(0.0f, std::fmin((speed - 8.0f) / 52.0f, 1.0f)) * g_actFov, 0.8f, dt);
        // 5 Shake on rough ground (offroad, kerbs)
        s.shakeT += dt;
        // v6y: only above a threshold (the noise of the driving data grows with speed), size smoothed, 4–7 Hz
        // instead of 7–13 Hz (👤: shaking offroad, at high FPS like blur)
        Smooth(s.shakeAmpS, std::fmax(0.0f, std::fmin((s.bump - 4.0f) / 36.0f, 1.0f)) * 0.04f * g_actShake, 0.3f, dt);
        const float shakeAmp = s.shakeAmpS;
        // 6 Shock on crash and landing: stronger, slower and fading fast
        s.impact *= std::exp(-dt / 0.35f);
        const float hit = s.impact * g_actImpact;
        const float shakeX = shakeAmp * (std::sin(s.shakeT * 41.0f) * 0.6f + std::sin(s.shakeT * 26.0f + 1.3f) * 0.4f) +
                             hit * 0.12f * (std::sin(s.shakeT * 47.0f + 0.4f) * 0.7f + std::sin(s.shakeT * 29.0f) * 0.3f);
        const float shakeY = shakeAmp * (std::sin(s.shakeT * 45.0f + 0.7f) * 0.6f + std::sin(s.shakeT * 29.0f) * 0.4f) +
                             hit * 0.12f * (std::sin(s.shakeT * 53.0f + 2.1f) * 0.7f + std::sin(s.shakeT * 31.0f + 1.0f) * 0.3f);
        const float rollDeg = (s.roll + hit * 0.8f * std::sin(s.shakeT * 41.0f + 0.9f)) * effect;
        const float lookDeg = s.look * effect;
        const float sideNow = (s.side + shakeX) * effect;

        float toCar[3] = { pos[0] - out[0], pos[1] - out[1], pos[2] - out[2] };
        const float dist = std::sqrt(Dot(toCar, toCar));
        if (dist > 0.5f)
        {
            const float pull = std::fmin(s.pull * effect, dist - 1.5f > 0.0f ? dist - 1.5f : 0.0f) / dist;
            for (int i = 0; i < 3; ++i)
            {
                out[i] += toCar[i] * pull;
            }
        }
        out[0] += right[0] * sideNow;
        out[1] += right[1] * sideNow + g_actHeight + (bounce - g_actHeight + shakeY) * effect;
        out[2] += right[2] * sideNow;

        // Look into the corner: turn all rows of the rotation around the up axis; direction so that "forward" moves to
        // the inside of the corner (no matter which handedness the engine has).
        if (std::fabs(lookDeg) > 0.01f)
        {
            float probe[3] = { fwd[0], fwd[1], fwd[2] };
            const float a = lookDeg * 0.0174533f;
            Yaw(probe, std::sin(a), std::cos(a));
            const float sign = (Dot(probe, right) - Dot(fwd, right)) * lookDeg > 0.0f ? 1.0f : -1.0f;
            const float sa = std::sin(a * sign);
            const float ca = std::cos(a * sign);
            for (int row = 0; row < 3; ++row)
            {
                Yaw(out + 3 + row * 3, sa, ca);
            }
        }

        // Roll: turn row 0 (right) and row 1 (up) around the view axis; direction so that "up" tilts to the
        // inside of the corner (row 0 can be reversed by the mirror setting of the game).
        if (std::fabs(rollDeg) > 0.01f)
        {
            float * r0 = out + 3;
            float * r1 = out + 6;
            // "up" moves to the right by sin(a) · (row 0 · right); wanted: to the right when rollDeg > 0
            const float a = std::fabs(rollDeg) * 0.0174533f * (Dot(r0, right) * rollDeg >= 0.0f ? 1.0f : -1.0f);
            const float sa = std::sin(a);
            const float ca = std::cos(a);
            for (int i = 0; i < 3; ++i)
            {
                const float x = r0[i];
                const float y = r1[i];
                r0[i] = x * ca - y * sa;
                r1[i] = y * ca + x * sa;
            }
        }

        // Walls (doc/KAMERA.md §4): Game_CamView only checks the position of the game; side offset, moving closer and
        // shake then went through track walls (👤). The same checks as in the original once more with the new
        // position: with camera flag 0x10 Game_CamCollideEdges (edge lines) and Game_CamCollideWorld (walls; mirrors the
        // height, so the Action height goes back after it; Game_CamGroundHeight never reports a hit and is left out), with
        // type > 1 except 12 Game_CamAvoidObjects (only lifts). The wall pushes the camera out at once; when it lets the
        // camera go, the offset fades in 0.15 s so that it does not flicker at the wall.
        if (g_actWallCheck && (At<unsigned char>(CamState(0), 0xC0) & 0x10) != 0)
        {
            const float wanted[3] = { out[0], out[1], out[2] };
            reinterpret_cast<void (__cdecl *)(int, float *)>(0x4649E0)(0, out);
            reinterpret_cast<char (__cdecl *)(int, float *)>(0x464500)(0, out);
            out[1] = wanted[1];
            const short type = CamType(0);
            if (type > 1 && type != 12)
            {
                reinterpret_cast<void (__cdecl *)(int, float *)>(0x464330)(0, out);
            }
            float corr[3] = { out[0] - wanted[0], out[1] - wanted[1], out[2] - wanted[2] };
            const bool wallNow = Dot(corr, corr) > 1e-6f;
            if (Dot(corr, corr) >= Dot(s.wallCorr, s.wallCorr))
            {
                std::memcpy(s.wallCorr, corr, sizeof(corr));
            }
            else
            {
                for (int i = 0; i < 3; ++i)
                {
                    Smooth(s.wallCorr[i], corr[i], 0.15f, dt);
                }
            }
            for (int i = 0; i < 3; ++i)
            {
                out[i] = wanted[i] + s.wallCorr[i];
            }
            if (wallNow != s.wallHit)
            {
                s.wallHit = wallNow;
                if (g_measure)
                {
                    Log("Camera: wall %s (offset %.2f %.2f %.2f)", wallNow ? "touched" : "free", corr[0], corr[1],
                        corr[2]);
                }
            }
        }

        RebuildView(out);
        if (view)
        {
            At<float>(view, 0x130) *= 1.0f + s.fov;
        }

        const DWORD tick = GetTickCount();
        if (g_measure && tick - g_camLogTick >= 1000)
        {
            g_camLogTick = tick;
            Log("Camera: type %d v %.1f m/s, lateral %.1f, long %.1f, bumps %.1f -> side %.2f, look %.1f, "
                "roll %.1f, closer %.2f, height %.2f, FOV +%.0f%%, shake %.3f, shock %.2f",
                CamType(0), speed, s.lat, s.accFwd, s.bump, s.side, s.look, s.roll, s.pull, bounce, s.fov * 100.0f,
                shakeAmp, s.impact);
        }
        return true;
    }

    // Scrolling menu lists (10.1, doc/MENU.md): since v7s in nfs5_enhanced (LHedit, [Menu] in nfs5_enhanced.ini).
}
