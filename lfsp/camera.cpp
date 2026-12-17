// Cameras: cinematic and action camera, the menu camera (mouse) and the sound position for the TV cameras.

#include "lfsp_internal.h"

namespace lfsp
{
    // ---- Kamera: Cinematic (11.1) und Action (11.2), doc/KAMERA.md ----
    constexpr std::uintptr_t kCamSet      = 0x465790; // cdecl(Spieler, Typ)
    constexpr std::uintptr_t kCamDirector = 0x413B80; // cdecl(char anwenden)
    constexpr std::uintptr_t kCamApplyElem = 0x413960; // cdecl(short Kamera-Element)
    constexpr std::uintptr_t kCamFirstElem = 0x46D890; // erstes passendes Kamera-Element
    constexpr std::uintptr_t kCamElems    = 0x628168; // -> vector der Kamera-Elemente
    constexpr std::uintptr_t kCamTriggers = 0x628174; // -> vector der Trigger
    constexpr std::uintptr_t kCars        = 0x5E8C00; // Autos im Rennen
    constexpr std::uintptr_t kCarCount    = 0x5E8BFC;
    constexpr std::uintptr_t kPlayerIndex = 0x65741C;
    constexpr std::uintptr_t kFollowIndex = 0x606858; // Auto, dem der Regisseur folgt
    constexpr std::uintptr_t kFrameViews  = 0x628140; // -> +4 Haupt-View (View + 0x130 = halbes FOV)
    constexpr std::uintptr_t kCamList     = 0x658294; // car[0].camera: vier Kameratypen der Kamerataste

    constexpr std::size_t kCarCamElem = 0x10E4;
    constexpr std::uintptr_t kCamElemVtable = 0x5B4228; // CCameraElem: +8 Position, +0x78 Typ, +0x7C setzt Kamera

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
        float sampleAge = 0.0f;   // Sekunden seit der letzten Änderung der Fahrzeugdaten
        float accFwd = 0.0f;      // Längsbeschleunigung m/s² (geglättet)
        float accUp = 0.0f;
        float accUpSlow = 0.0f;
        float bump = 0.0f;        // Unebenheit (Hochpass der Vertikalbeschleunigung)
        float lat = 0.0f;         // Querbeschleunigung m/s², + = Rechtskurve
        float side = 0.0f, look = 0.0f, pull = 0.0f, fov = 0.0f, roll = 0.0f;
        float sideV = 0.0f, lookV = 0.0f, rollV = 0.0f; // Geschwindigkeiten der Kurven-Federn
        float latSlow = 0.0f;     // träge Querbeschleunigung, Differenz = Anstoß beim Einlenken
        float latBuild = 0.0f;    // allmählich aufgebaute Querbeschleunigung (ActionBuildUp)
        float impact = 0.0f;      // Stoß-Wackeln, klingt ab
        float springY = 0.0f, springV = 0.0f; // nachschwingende Höhe der Kamera
        float shakeAmpS = 0.0f;   // geglätteter Ausschlag des Wackelns auf unebenem Grund
        float shakeT = 0.0f;
        float wallCorr[3] = {};   // Verschiebung durch die Wandprüfung (geglättet beim Lösen)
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

    // Regisseur der Wiederholung im Rennen: folgt dem Spielerauto; apply = 0 merkt nur die Zonen.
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
            Log("Kamera: Cinematic nicht moeglich (Auto %p, %d Kameras, %d Trigger)", car, elems,
                VectorCount(kCamTriggers));
            return;
        }
        RunDirector(false);
        // Zonen-Kamera, wenn sie eine Streckenkamera setzt und nah ist; sonst die nächste Streckenkamera (v6l blieb
        // bis zur ersten Zone auf der Verfolgerkamera, car + 0x10E4 ist zu Rennbeginn 0)
        const float * carPos = &At<float>(car, kCarPos);
        // [0x628168] -> vector { Anfang, Ende, Kapazität } (wie Trk_ScnGetCamera); v6n las den Vektor selbst als Liste
        auto * const * list = *reinterpret_cast<unsigned char * const * const *>(*reinterpret_cast<std::uintptr_t *>(kCamElems));
        auto distance2 = [&](int i) {
            unsigned char * e = list[i];
            if (!e || At<std::uintptr_t>(e, 0) != kCamElemVtable || At<int>(e, 0x7C) == 0)
            {
                return -1.0f; // kein CCameraElem oder setzt keine Kamera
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
        Log("Kamera: Cinematic an, Streckenkamera %d von %d (Typ %d), %d Trigger", elem, elems, CamType(0),
            VectorCount(kCamTriggers));
    }

    void LeaveCinematic(bool restore)
    {
        g_cineActive = false;
        if (restore)
        {
            // zurück auf die Ansicht des aktuellen Platzes der Kamerataste (Liste je Kamera ab 0x658294, Abstand 0x580)
            const int slot = At<short>(CamState(0), 0xBE) & 3;
            reinterpret_cast<CamSetFn>(kCamSet)(0, *reinterpret_cast<short *>(CarAddr(kCamList) + slot * 4));
        }
        Log("Kamera: Cinematic aus, Typ %d", CamType(0));
    }

    void __cdecl HookCamCycle(int player)
    {
        if (player == 0 && InRace())
        {
            if (g_cineActive)
            {
                LeaveCinematic(false); // das Spiel schaltet gleich auf den nächsten Platz (3 -> 0)
            }
            else if (g_cineInCycle && (At<short>(CamState(0), 0xBE) & 3) == 3 &&
                     (At<unsigned char>(CamState(0), 0xC0) & 0x80) == 0)
            {
                EnterCinematic();
                if (g_cineActive)
                {
                    return; // Platz bleibt 3, der nächste Druck geht auf Platz 0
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
            Log("Kamera: Action %s", g_actionOn ? "an" : "aus");
        }
        if (g_cineActive)
        {
            RunDirector(true); // wechselt die Streckenkamera, sobald das Auto in eine neue Zone fährt
            unsigned char * car = PlayerCar();
            if (car && At<int>(car, kCarCamElem) != g_cineLastElem)
            {
                g_cineLastElem = At<int>(car, kCarCamElem);
                Log("Kamera: Cinematic wechselt auf Streckenkamera %d (Typ %d)", g_cineLastElem, CamType(0));
            }
        }
        else if (g_cineInCycle || g_cineKey)
        {
            RunDirector(false); // Zonen mitführen, damit Cinematic sofort die passende Kamera hat
        }
    }

    // Glättung unabhängig von der Bildrate: nähert value in tau Sekunden an target an.
    void Smooth(float & value, float target, float tau, float dt)
    {
        value += (target - value) * (1.0f - std::exp(-dt / std::fmax(tau, 1e-3f)));
    }

    // Gedämpfte Feder (w in rad/s, zeta < 1 schwingt über), halbimplizit.
    void Spring(float & value, float & speed, float target, float w, float zeta, float dt)
    {
        speed += (w * w * (target - value) - 2.0f * zeta * w * speed) * dt;
        value += speed * dt;
    }

    // Dreht v um die senkrechte Weltachse; sin/cos des Winkels.
    void Yaw(float * v, float s, float c)
    {
        const float x = v[0];
        const float z = v[2];
        v[0] = x * c + z * s;
        v[2] = -x * s + z * c;
    }

    // Rest der View wie am Ende von Game_CamView neu aufbauen (nach Änderung von Position/Drehung in out)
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
                    max > 0.0f ? std::fmin(std::fmax(SlotValue(model, kAnimSlotRoof) / max, 0.0f), 1.0f) : 0.0f;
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
                    Log("Motor: Verdeck %.2f, Fenster %.2f -> Lautstaerke %d -> %d", roof, win, volume, boosted);
                }
                volume = boosted;
            }
        }
        g_origEngineVoice(slot, volume, pitch, a4, a5, a6, a7, a8);
    }

    CamListenerFn g_origCamListener = nullptr;
    DWORD g_tvSoundLogTick = 0;

    // Cinematic: alle Kameras des Regisseurs. Wiederholung: nur die reinen Streckentypen, die Verfolger bleiben normal.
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
            return; // keine Richtung zum Auto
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
            Log("Ton: Kamera Typ %d, %.1f m vom Auto, Hoerer auf %.1f m", type, dist, g_tvSoundDist);
        }
    }

    // Fenster, deren Prozedur LFSP ersetzt hat, mit der Prozedur davor. Legt das Spiel (oder ein Wrapper) das Fenster
    // neu an, steht an kGameWindow ein anderes HWND; das wird dann ebenfalls umgestellt (bis v9u nur das erste).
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
    // ---- Menükamera (doc/KAMERA.md §6) ----
    constexpr std::size_t kFeRoom = 0xE8;  // aktiver 3D-Raum (FE3DRoom), 0 = keiner
    constexpr std::size_t kFeView = 0xFC;  // View des 3D-Raums
    constexpr std::size_t kViewCam = 0xB8; // Kamerablock: +0 Drehung transponiert, +0x24 Verschiebung, +0x30 Drehung
                                           // (Zeilen rechts, oben, vorn), +0x54 Lage

    struct MenuCamState
    {
        bool dragging = false; // rechte Maustaste gehalten
        bool active = false;   // eigene Kamera im Kamerablock
        bool reset = false;    // mittlere Maustaste
        POINT anchor = {};     // Mauszeiger beim Drücken (Bildschirm), bleibt während des Ziehens dort
        void * view = nullptr;
        void * room = nullptr;
        void * screen = nullptr; // aktuelles Menü (FeScreen)
        float saved[24] = {};  // Kamerablock des Spiels
        float pos[3] = {};
        float yaw = 0.0f;      // Grad, um die Welt-Hochachse
        float pitch = 0.0f;    // Grad
        float sideSign = 1.0f; // Zeile 0 des Spiels · berechnetes Rechts
        float vel[3] = {};     // geglättete Bewegung, m/s
        LARGE_INTEGER last = {};
    };
    MenuCamState g_menu;
    volatile LONG g_menuWheel = 0;

    unsigned char * FeApp()
    {
        return *reinterpret_cast<unsigned char **>(kFeGlobal);
    }

    // Ziehen beginnen/beenden: Mauszeiger unsichtbar, im Fenster gehalten und am Ende an die Stelle des Drückens
    void MenuCamDrag(bool on)
    {
        if (on == g_menu.dragging)
        {
            return;
        }
        g_menu.dragging = on; // vor ReleaseCapture: WM_CAPTURECHANGED kommt sofort zurück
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

    // Nachrichten im Menü mit 3D-Raum; true = verwerfen (das Menü sieht rechte und mittlere Maustaste nie,
    // während des Ziehens auch keine Mausbewegung, kein Rad und keine Tastendrücke)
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
        // Tastenloslassen geht durch, sonst bliebe eine vor dem Ziehen gedrückte Taste im Menü hängen
        return (message >= WM_MOUSEFIRST && message <= WM_MOUSELAST) || message == WM_KEYDOWN || message == WM_CHAR;
    }

    // Fensterprozedur des Spiels: in der Freecam erreicht die Maus das Spiel nicht (HUD verschieben, Rechtsklick =
    // Pausenmenü); das Mausrad ändert das Tempo. Im Menü die Nachrichten der Menükamera.
    LRESULT CALLBACK GameWndProc(HWND window, UINT message, WPARAM wparam, LPARAM lparam)
    {
        const WNDPROC orig = OrigWndProc(window);
        // Freecam und Menükamera gelten nur für das aktuelle Spielfenster; ein älteres, noch lebendes Fenster bekommt
        // seine Nachrichten unverändert.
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
        static HWND failed = nullptr; // nicht jedes Bild neu versuchen (und loggen), wenn es einmal scheiterte
        const HWND window = *reinterpret_cast<HWND *>(kGameWindow);
        if (!window || window == failed)
        {
            return;
        }
        // Jedes Fenster höchstens einmal umstellen, auch wenn dort inzwischen eine andere Prozedur steht: hat sich ein
        // anderes Modul (dx11z, SDL, DDrawCompat) danach eingehängt, ruft dessen Prozedur GameWndProc auf; ein zweites
        // Umstellen ergäbe eine Schleife GameWndProc -> fremde Prozedur -> GameWndProc.
        if (OrigWndProc(window))
        {
            return;
        }
        // Platz eines Fensters, das es nicht mehr gibt, wiederverwenden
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
            return; // vier Fenster umgestellt und alle noch da: nichts weiter
        }
        // Erst eintragen, dann umstellen: schon die erste Nachricht an GameWndProc findet die alte Prozedur.
        // GetWindowLongPtrA liefert sie in derselben Form, in der SetWindowLongPtrA sie danach zurückgibt.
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
        Log("Kamera: Fensterprozedur (Freecam/Menuekamera) fuer Fenster %p %s", static_cast<void *>(window),
            previous ? "aktiv" : "fehlgeschlagen");
    }

    // Drehscheibe im Menü: FECar3DControl::Update dreht das Auto nach der Zeit (Sys_TimerGetTicks an 0x4C086C), die
    // Räume drehen Licht/Schatten (FESpinning3DRoom 0x4EA0AE) bzw. die Bühne des Händlers (0x4E8CF5) mit. Diese drei
    // Aufrufe holen die Zeit hier: solange die Menükamera aktiv ist, steht sie still, danach läuft sie ohne Sprung
    // weiter.
    constexpr std::uintptr_t kTimerNow = 0x6B7C7C; // Zeit des Spiels (Sys_TimerGetTicks liest nur diesen Wert)
    bool g_spinStopped = false;
    int g_spinFrozen = 0; // Drehzeit beim Anhalten
    int g_spinOffset = 0; // insgesamt angehaltene Zeit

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

    // Ersatz für CALL Sys_TimerGetTicks: das Original ändert nur EAX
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

    // Aktuelles Menü der untersten Ebene (FRONT_END + 0xD8: vector der Ebenen, Ebene +0 = aktuelles Menü);
    // Dialoge liegen in eigenen Ebenen darüber
    void * FeScreen(unsigned char * app)
    {
        const auto * layers = At<std::uintptr_t *>(app, 0xD8); // {Anfang, Ende, Kapazität}
        if (!layers || layers[0] == layers[1])
        {
            return nullptr;
        }
        const auto * layer = *reinterpret_cast<std::uintptr_t **>(layers[0]);
        return layer ? reinterpret_cast<void *>(layer[0]) : nullptr;
    }

    // Je Bild vor dem Zeichnen des Menüs: Kamerablock der Menü-View setzen
    void MenuCamFrame(unsigned char * app)
    {
        MenuCamState & m = g_menu;
        unsigned char * view = At<unsigned char *>(app, kFeView);
        void * room = At<void *>(app, kFeRoom);
        // derselbe Raum bleibt über mehrere Menüs bestehen (👤: Kamera blieb beim Menüwechsel stehen)
        void * screen = g_menuCamKeep ? nullptr : FeScreen(app);
        float * cam = view ? reinterpret_cast<float *>(view + kViewCam) : nullptr;
        // Numpad 0: zurück zur Kamera des Spiels (wie bei der Freecam)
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
                Log("Menuekamera: zurueck zur Kamera des Spiels (%s)",
                    m.reset ? "Numpad 0 / mittlere Maustaste" : room != m.room ? "neuer 3D-Raum" : "anderes Menue");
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
            // Loslassen verpasst (Nachricht ging woanders hin) oder Alt+Tab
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
            // Start an der Kamera des Spiels (im Menü sonst fest: Lage 0, Blick +z)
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
            Log("Menuekamera an bei %.2f %.2f %.2f, Blick %.1f / %.1f Grad, Seite %.0f", m.pos[0], m.pos[1], m.pos[2],
                m.yaw, m.pitch, m.sideSign);
        }
        if (!m.active)
        {
            return;
        }

        float mf = 0.0f; // vor
        float ms = 0.0f; // rechts
        float mu = 0.0f; // hoch
        float step = 0.0f; // Mausrad: Sprung nach vorn, m
        float speed = g_menuCamSpeed;
        if (m.dragging)
        {
            POINT cursor = {};
            GetCursorPos(&cursor);
            // Blick: Maus, dazu Numpad / * links/rechts und 7/1 hoch/runter mit 90 Grad/s wie bei der Freecam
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
            // Bewegung wie bei der Freecam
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
        // weich anfahren und abbremsen (0,12 s), nach dem Loslassen gleitet die Kamera aus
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
            Log("Menuekamera %.2f %.2f %.2f, Blick %.1f / %.1f Grad", m.pos[0], m.pos[1], m.pos[2], m.yaw, m.pitch);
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

    void __cdecl HookCamView(int player, float * out, int mirror)
    {
        g_origCamView(player, out, mirror);
        if (player != 0 || mirror == 1)
        {
            return; // Rückspiegel und zweiter Spieler bleiben wie im Spiel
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
                Log("Kamera: Freecam aus");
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
        // Cockpit-FOV (Innenansichten BumperCam/BumperCam2): view + 0x130 = halber Winkel, das Spiel nimmt 37,5
        // fester Wert, kein Zuwachs mit dem Tempo (👤: der gehört nur zur Action-Kamera)
        if (g_cockpitFov > 0.0f && view && car && !g_cineActive && InRace() && CamType(0) <= 1)
        {
            At<float>(view, 0x130) = g_cockpitFov * 0.5f;
        }
        // Mindest-FOV für Außenansichten: der Zoom der Streckenkameras (Game_CamTrackZoom) verengt das FOV
        // mit dem Abstand ohne Untergrenze; gilt auch in der Wiederholung (daher nicht InRace()).
        // (Heranfahren an das Auto statt weiterem FOV wurde getestet und verworfen, 👤.)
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
                    Log("MinFov: Typ %d, FOV/2 %.2f -> %.2f, Near %.2f", CamType(0), half, minHalf,
                        At<float>(view, 0x18));
                }
                At<float>(view, 0x130) = minHalf;
                // Near-Plane: der Zoom schiebt sie mit (37,5 - FOV/2) / (FOV/2) weit nach vorn (Game_CamTrackZoom,
                // view + 0x18); bei bis zu ~12 m schnitt sie das herangefahrene Auto und die Straße ab (👤 Screenshot).
                // Hier denselben Wert wie das Spiel für das Mindest-FOV nehmen, dann Game_ViewApplyNear wie das
                // Original.
                const float nearPlane = minHalf < 37.5f ? std::fmax((37.5f - minHalf) / minHalf, 0.2f) : 0.5f;
                if (At<float>(view, 0x18) > nearPlane)
                {
                    At<float>(view, 0x18) = nearPlane;
                    reinterpret_cast<void (__fastcall *)(void *)>(0x4670F0)(view);
                }
            }
        }
        if (!g_action || !g_actionOn || g_cineActive || !InRace() || !car ||
            (g_actionCams & (1u << (CamType(0) & 31))) == 0)
        {
            g_act.valid = false;
            return;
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
            return;
        }
        const float dt = std::fmin(0.1f, static_cast<float>(now.QuadPart - s.last.QuadPart) / static_cast<float>(freq.QuadPart));
        s.last = now;
        if (dt <= 0.0f)
        {
            return;
        }

        // Fahrzeugdaten ändern sich nur mit dem Simulationstakt; Ableitungen nur bei neuen Werten bilden.
        s.sampleAge += dt;
        if (std::memcmp(s.carPos, pos, sizeof(s.carPos)) != 0)
        {
            const float h = std::fmax(s.sampleAge, 1e-3f);
            float dv[3] = { (vel[0] - s.vel[0]) / h, (vel[1] - s.vel[1]) / h, (vel[2] - s.vel[2]) / h };
            float df[3] = { fwd[0] - s.fwd[0], fwd[1] - s.fwd[1], fwd[2] - s.fwd[2] };
            const float yawRate = Dot(df, right) / h; // + = Rechtskurve
            const float vFwd = Dot(vel, fwd);
            Smooth(s.accFwd, Dot(dv, fwd), 0.12f, h);
            Smooth(s.accUp, dv[1], 0.04f, h);
            Smooth(s.accUpSlow, dv[1], 0.4f, h);
            Smooth(s.lat, vFwd * yawRate, 0.15f, h);
            Smooth(s.bump, std::fabs(s.accUp - s.accUpSlow), 0.25f, h);
            // Stoß (Aufprall, Landung): Geschwindigkeitssprung zwischen zwei Simulationswerten. v6o teilte durch die
            // Zeit seit dem letzten neuen Wert; das machte Rauschen im Stand und beim Bremsen zum Stoß (👤 "immer beim
            // Bremsen, auch langsam"). Vollbremsung ≈ 0,2 m/s je Schritt, Aufprall/Landung mehrere m/s.
            const float jump2 = (pos[0] - s.carPos[0]) * (pos[0] - s.carPos[0]) + (pos[2] - s.carPos[2]) * (pos[2] - s.carPos[2]);
            if (jump2 > 20.0f * 20.0f)
            {
                s.valid = false; // Auto versetzt (Neustart nach Unfall): nicht als Stoß werten, Federn neu
                return;
            }
            const float dvel[3] = { vel[0] - s.vel[0], vel[1] - s.vel[1], vel[2] - s.vel[2] };
            const float hitDv = std::sqrt(Dot(dvel, dvel));
            if (hitDv > 3.0f)
            {
                if (s.impact < 0.05f)
                {
                    Log("Kamera: Stoss %.1f m/s bei %.1f m/s", hitDv, std::sqrt(Dot(vel, vel)));
                }
                s.impact = std::fmax(s.impact, std::fmin((hitDv - 3.0f) / 9.0f, 1.0f));
            }
            std::memcpy(s.carPos, pos, sizeof(s.carPos));
            std::memcpy(s.fwd, fwd, sizeof(s.fwd));
            std::memcpy(s.vel, vel, sizeof(s.vel));
            s.sampleAge = 0.0f;
        }
        const float speed = std::sqrt(Dot(vel, vel));

        // 1 Kurve: Kamera nach außen, Auto bleibt zur Kurveninnenseite im Bild, Blick leicht in die Kurve, leichtes
        // Rollen zur Innenseite. Unterdämpfte Federn: beim Einlenken nimmt die Kamera den Schwung mit (Anstoß aus der
        // Änderung der Querbeschleunigung), schwingt etwas über und folgt dann ruhig der Kurve.
        const float latN = std::fmax(-1.0f, std::fmin(s.lat / 9.81f, 1.0f)); // 1 g = voll
        Smooth(s.latSlow, latN, 0.5f, dt);
        // v6p fühlte sich gummiartig an (👤): Anstoß 0,6 auch beim Aufrichten (zielte über die Mitte hinaus) und
        // Dämpfung 0,5. Seit v6q: Anstoß 0,3 nur beim Einlenken (Querbeschleunigung nimmt zu), Dämpfung 0,7;
        // zurück zur Mitte ohne Überschwingen (kritisch gedämpft; 2,2 rad/s, seit v7y 2,7 rad/s, 👤: etwas schneller).
        // v6r: Mit der Tastatur springt die Querbeschleunigung fast sofort auf ihren Wert (👤: Einlenken zu heftig).
        // Der Effekt baut sich deshalb über ActionBuildUp auf, wird also mit längerem Lenken stärker; Abbau 0,5 s (bis v7x 0,6 s).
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
        // v6s: mit dem Tempo etwas stärker (ab 10 m/s, voll bei 60 m/s)
        const float speedN = std::fmax(0.0f, std::fmin((speed - 10.0f) / 50.0f, 1.0f));
        const float boost = 1.0f + g_actSpeedBoost * speedN;
        turnSpring(s.side, s.sideV, -latT * g_actSide * boost);
        turnSpring(s.look, s.lookV, latT * g_actLook * boost);
        turnSpring(s.roll, s.rollV, latT * g_actRoll * boost);
        // 2 Bremsen/Aufprall: heranrücken (schnell hin, langsam zurück)
        const float brakeN = std::fmax(0.0f, std::fmin((-s.accFwd - 2.0f) / 10.0f, 1.0f));
        const float pullTarget = brakeN * g_actBrake;
        Smooth(s.pull, pullTarget, pullTarget > s.pull ? 0.15f : 0.6f, dt);
        // 3 Sprünge/Kuppen: Kamerahöhe als gedämpfte Feder hinter dem Auto her. Die Feder folgt auch der
        // Steiggeschwindigkeit des Autos, gleichmäßige Steigungen ergeben also keinen Versatz (v6l hing bergauf
        // bis 0,8 m tiefer); sie schwingt nur bei Änderungen (Kuppe, Absprung, Landung). Nach unten nur wenig,
        // damit der Blick nach vorn frei bleibt.
        // v6y: Die Fahrzeughöhe ändert sich nur im Simulationstakt. Gegen die gestufte Höhe gerechnet sprang der
        // Versatz je Schritt um Steiggeschwindigkeit × Schrittzeit (👤: Zittern ab ≈ 200 km/h, bei hohen FPS wie
        // Unschärfe). Deshalb zwischen den Schritten mit der Steiggeschwindigkeit fortschreiben.
        const float yNow = pos[1] + vel[1] * std::fmin(s.sampleAge, 0.05f);
        const float w = 7.0f;
        const float zeta = std::fmax(0.25f, std::fmin(0.85f - 0.3f * g_actOvershoot, 1.0f));
        s.springV += (w * w * (yNow - s.springY) + 2.0f * zeta * w * (vel[1] - s.springV)) * dt;
        s.springY += s.springV * dt;
        const float bounce = std::fmax(-0.25f, std::fmin((s.springY - yNow) * g_actBounce, 0.8f)) + g_actHeight;
        // 4 FOV: weiter mit der Geschwindigkeit, ab 8 m/s, voll bei 60 m/s (v6l–v6r linear bis 70 m/s, 👤 zu wenig)
        Smooth(s.fov, std::fmax(0.0f, std::fmin((speed - 8.0f) / 52.0f, 1.0f)) * g_actFov, 0.8f, dt);
        // 5 Wackeln auf unebenem Grund (Offroad, Randsteine)
        s.shakeT += dt;
        // v6y: erst über einer Schwelle (Rauschen der Fahrdaten wächst mit dem Tempo), Ausschlag geglättet, 4–7 Hz
        // statt 7–13 Hz (👤: Zittern offroad, bei hohen FPS wie Unschärfe)
        Smooth(s.shakeAmpS, std::fmax(0.0f, std::fmin((s.bump - 4.0f) / 36.0f, 1.0f)) * 0.04f * g_actShake, 0.3f, dt);
        const float shakeAmp = s.shakeAmpS;
        // 6 Stoß bei Aufprall und Landung: kräftiger, langsamer und schnell abklingend
        s.impact *= std::exp(-dt / 0.35f);
        const float hit = s.impact * g_actImpact;
        const float shakeX = shakeAmp * (std::sin(s.shakeT * 41.0f) * 0.6f + std::sin(s.shakeT * 26.0f + 1.3f) * 0.4f) +
                             hit * 0.12f * (std::sin(s.shakeT * 47.0f + 0.4f) * 0.7f + std::sin(s.shakeT * 29.0f) * 0.3f);
        const float shakeY = shakeAmp * (std::sin(s.shakeT * 45.0f + 0.7f) * 0.6f + std::sin(s.shakeT * 29.0f) * 0.4f) +
                             hit * 0.12f * (std::sin(s.shakeT * 53.0f + 2.1f) * 0.7f + std::sin(s.shakeT * 31.0f + 1.0f) * 0.3f);
        const float rollDeg = s.roll + hit * 0.8f * std::sin(s.shakeT * 41.0f + 0.9f);

        float toCar[3] = { pos[0] - out[0], pos[1] - out[1], pos[2] - out[2] };
        const float dist = std::sqrt(Dot(toCar, toCar));
        if (dist > 0.5f)
        {
            const float pull = std::fmin(s.pull, dist - 1.5f > 0.0f ? dist - 1.5f : 0.0f) / dist;
            for (int i = 0; i < 3; ++i)
            {
                out[i] += toCar[i] * pull;
            }
        }
        out[0] += right[0] * (s.side + shakeX);
        out[1] += right[1] * (s.side + shakeX) + bounce + shakeY;
        out[2] += right[2] * (s.side + shakeX);

        // Blick in die Kurve: alle Zeilen der Drehung um die Hochachse drehen; Richtung so, dass "vorn" zur
        // Kurveninnenseite wandert (unabhängig von der Händigkeit der Engine).
        if (std::fabs(s.look) > 0.01f)
        {
            float probe[3] = { fwd[0], fwd[1], fwd[2] };
            const float a = s.look * 0.0174533f;
            Yaw(probe, std::sin(a), std::cos(a));
            const float sign = (Dot(probe, right) - Dot(fwd, right)) * s.look > 0.0f ? 1.0f : -1.0f;
            const float sa = std::sin(a * sign);
            const float ca = std::cos(a * sign);
            for (int row = 0; row < 3; ++row)
            {
                Yaw(out + 3 + row * 3, sa, ca);
            }
        }

        // Rollen: Zeile 0 (rechts) und Zeile 1 (oben) um die Blickachse drehen; Richtung so, dass "oben" zur
        // Kurveninnenseite kippt (Zeile 0 kann durch die Spiegel-Einstellung des Spiels umgedreht sein).
        if (std::fabs(rollDeg) > 0.01f)
        {
            float * r0 = out + 3;
            float * r1 = out + 6;
            // "oben" wandert um sin(a) · (Zeile 0 · rechts) nach rechts; gewünscht: nach rechts, wenn rollDeg > 0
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

        // Wände (doc/KAMERA.md §4): Game_CamView prüft nur die Position des Spiels; Seitversatz, Heranrücken und
        // Wackeln gingen danach durch Streckenwände (👤). Dieselben Prüfungen wie im Original noch einmal mit der neuen
        // Position: bei Kameraflag 0x10 Game_CamCollideEdges (Randlinien) und Game_CamCollideWorld (Wände; spiegelt die
        // Höhe, daher die Action-Höhe danach zurück; Game_CamGroundHeight meldet nie einen Treffer und entfällt), bei
        // Typ > 1 außer 12 Game_CamAvoidObjects (hebt nur an). Die Wand schiebt die Kamera sofort heraus; gibt sie die
        // Kamera frei, klingt die Verschiebung in 0,15 s ab, damit es an der Wand nicht flackert.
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
                    Log("Kamera: Wand %s (Verschiebung %.2f %.2f %.2f)", wallNow ? "beruehrt" : "frei", corr[0], corr[1],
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
            Log("Kamera: Typ %d v %.1f m/s, quer %.1f, laengs %.1f, Unebenheit %.1f -> seitlich %.2f, Blick %.1f, "
                "Rollen %.1f, heran %.2f, Hoehe %.2f, FOV +%.0f%%, Wackeln %.3f, Stoss %.2f",
                CamType(0), speed, s.lat, s.accFwd, s.bump, s.side, s.look, s.roll, s.pull, bounce, s.fov * 100.0f,
                shakeAmp, s.impact);
        }
    }

    // Menü-Listen scrollen (10.1, doc/MENU.md): seit v7s in nfs5_enhanced (LHedit, [Menu] in nfs5_enhanced.ini).
}
