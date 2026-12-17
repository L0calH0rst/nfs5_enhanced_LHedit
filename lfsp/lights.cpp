// Lights of the cars: light colour by year, high beam, pop-up headlights, flasher, lamps on the model, glow of
// the lamps and the HUD gauges that follow the light switch.

#include "lfsp_internal.h"

namespace lfsp
{
    // Farbton für ein Baujahr: Stützpunkte linear überblendet, außerhalb der erste/letzte. Auf Luminanz 1 normiert
    // (gleiche Helligkeit wie das graue Licht des Spiels) und mit der Helligkeit des Stützpunkts multipliziert.
    bool YearTint(int year, float (&tint)[3])
    {
        if (g_yearColours.empty() || year <= 0)
        {
            return false;
        }
        const YearColour * a = &g_yearColours.front();
        const YearColour * b = a;
        float t = 0.0f;
        if (year >= g_yearColours.back().year)
        {
            a = b = &g_yearColours.back();
        }
        else if (year > a->year)
        {
            for (std::size_t i = 1; i < g_yearColours.size(); ++i)
            {
                if (year < g_yearColours[i].year)
                {
                    a = &g_yearColours[i - 1];
                    b = &g_yearColours[i];
                    t = static_cast<float>(year - a->year) / static_cast<float>(b->year - a->year);
                    break;
                }
            }
        }
        float rgb[3] = {};
        for (int c = 0; c < 3; ++c)
        {
            rgb[c] = a->rgb[c] + (b->rgb[c] - a->rgb[c]) * t;
        }
        const float strength = a->strength + (b->strength - a->strength) * t;
        const float luma = 0.299f * rgb[0] + 0.587f * rgb[1] + 0.114f * rgb[2];
        if (luma <= 0.0f)
        {
            return false;
        }
        for (int c = 0; c < 3; ++c)
        {
            tint[c] = rgb[c] / luma * strength;
        }
        return true;
    }

    // Lichthupe öffnet Klappscheinwerfer (9.10e, doc/LICHT.md §9.4): Die Leuchten-Logik des Spiels (0x439360) startet
    // bei einem Wechsel des Lichtschalters die Klappen-Animation im Kanal [model + 0x64] + 0x110 (Startzeit, Dauer,
    // Von, Ziel; Ziel = Öffnungswinkel model + 0x70 bzw. 0, 1000 ms, Zeit kGameTime). LFSP fährt bei ausgeschaltetem
    // Licht nur diese Animation selbst, der Lichtschalter (und damit die Heckleuchten) bleibt unberührt. Das Spiel
    // greift nicht ein, solange Schalter und model + 0x567 gleich bleiben.
    float PopUpValue(const unsigned char * tween, DWORD now)
    {
        const DWORD start = *reinterpret_cast<const DWORD *>(tween);
        const DWORD duration = *reinterpret_cast<const DWORD *>(tween + 4);
        const float from = *reinterpret_cast<const float *>(tween + 8);
        const float to = *reinterpret_cast<const float *>(tween + 0xC);
        if (duration == 0 || now - start >= duration)
        {
            return to;
        }
        return from + (to - from) * static_cast<float>(now - start) / static_cast<float>(duration);
    }

    void StartPopUp(unsigned char * tween, float target, float open, DWORD now)
    {
        const float current = PopUpValue(tween, now);
        const float way = open != 0.0f ? std::fabs(target - current) / std::fabs(open) : 1.0f;
        *reinterpret_cast<float *>(tween + 8) = current;
        *reinterpret_cast<float *>(tween + 0xC) = target;
        *reinterpret_cast<DWORD *>(tween) = now;
        *reinterpret_cast<DWORD *>(tween + 4) = static_cast<DWORD>(kPopUpTimeMs * std::fmin(1.0f, way)) + 1;
    }

    void UpdateFlasher(void * model, ModelState & st)
    {
        auto * car = At<unsigned char *>(model, kModelCar);
        if (!g_flashPopUps || !car || st.name == "garage" || InFrontend() ||
            (*reinterpret_cast<unsigned *>(car + kCarFlags) & kCarFlagPlayer) == 0)
        {
            return;
        }
        auto * tweens = At<unsigned char *>(model, kModelTweens);
        const float open = At<float>(model, kModelPopUpOpen);
        if (!tweens || open == 0.0f)
        {
            return; // kein Auto mit Klappscheinwerfern
        }
        UpdateHighBeam();
        unsigned char * tween = tweens + kPopUpTween;
        const DWORD now = reinterpret_cast<DWORD(__cdecl *)()>(kGameTime)();
        const bool switchOn = (car[kCarLampBits] & 1) != 0;
        if (switchOn || At<unsigned char>(model, kModelPopUpState) != 0)
        {
            // Licht mit L an (oder das Spiel ist noch im Wechsel): die Klappen gehören dem Spiel.
            if (g_flashCar == car)
            {
                g_flashCar = nullptr;
                Log("Licht: Lichthupe endet, Lichtschalter an (Klappen wie im Spiel)");
            }
            return;
        }
        if (g_highDown && g_flashCar != car)
        {
            g_flashCar = car;
            StartPopUp(tween, open, open, now);
            Log("Licht: Lichthupe oeffnet die Klappscheinwerfer (Modell %p '%s', Winkel %.3f)", model, st.name.c_str(), open);
        }
        else if (!g_highDown && g_flashCar == car)
        {
            g_flashCar = nullptr;
            StartPopUp(tween, 0.0f, open, now);
            Log("Licht: Lichthupe schliesst die Klappscheinwerfer");
        }
    }

    void UpdateYear(void * model, ModelState & st)
    {
        auto * car = At<unsigned char *>(model, kModelCar);
        if (!car || st.name == "garage" || InFrontend())
        {
            return;
        }
        const bool player = (*reinterpret_cast<unsigned *>(car + kCarFlags) & kCarFlagPlayer) != 0;
        if (st.yearCar != car)
        {
            char name[32] = {};
            st.yearCar = car;
            st.year = ReadSpecsName(car, name) ? ParseYear(name) : 0;
            Log("Baujahr: Modell %p '%s' %s: carSpecs '%s' -> %d", model, st.name.c_str(), player ? "Spieler" : "Gegner",
                name, st.year);
            float tint[3] = {};
            if (player && g_colourByYear && YearTint(st.year, tint))
            {
                Log("Licht: Spielerauto %d -> Farbton %.2f %.2f %.2f", st.year, tint[0], tint[1], tint[2]);
            }
        }
        g_yearByCar[car] = st.year;
        if (player)
        {
            g_playerYear = st.year;
        }
    }

    // Schaden der Scheinwerfer wie in der Leuchten-Logik des Spiels (0x4398C6, doc/LICHT.md §9.3): Ist der Wert
    // [[car + 0x74C] + 0xF4] + 0x4E4 (links) bzw. + 0x4EC (rechts) größer als [0x5B2408], setzt das Spiel Byte 0 bzw. 1
    // auf 0. Das Licht des Spiels brennt, solange eines der beiden Bytes an ist; das Fernlicht ebenso (11.5i).
    bool PlayerHeadlightsBroken()
    {
        const auto player = *reinterpret_cast<const std::uint32_t *>(0x65741C);
        const auto car = CarAt(player);
        auto * model = car ? At<unsigned char *>(car, 0x74C) : nullptr;
        auto * state = model ? At<unsigned char *>(model, kModelCar) : nullptr;
        if (!state)
        {
            return false;
        }
        const float limit = *reinterpret_cast<const float *>(0x5B2408);
        return At<float>(state, 0x4E4) > limit && At<float>(state, 0x4EC) > limit;
    }

    // Fernlicht: solange die Taste gehalten wird (nur Rennen, Spielfenster aktiv), weich über g_highFadeMs.
    // Sind beide Scheinwerfer kaputt, bleibt es aus wie das Licht des Spiels; die Lichthupe öffnet die Klappen trotzdem.
    float UpdateHighBeam()
    {
        HWND fg = GetForegroundWindow();
        DWORD pid = 0;
        GetWindowThreadProcessId(fg, &pid);
        const bool down = !InFrontend() && pid == GetCurrentProcessId() && g_highKey != 0 &&
                          (GetAsyncKeyState(g_highKey) & 0x8000) != 0;
        const double now = AnimNowMs();
        const float step = g_highTick >= 0.0 && g_highFadeMs > 0
            ? static_cast<float>(now - g_highTick) / static_cast<float>(g_highFadeMs) : 1.0f;
        g_highTick = now;
        g_highDown = down;
        const bool broken = !InFrontend() && PlayerHeadlightsBroken();
        if (broken != g_highBroken)
        {
            g_highBroken = broken;
            Log("Licht: Scheinwerfer des Spielerautos %s", broken ? "kaputt, kein Fernlicht" : "wieder heil");
        }
        g_highBeam = broken ? 0.0f : down ? std::fmin(1.0f, g_highBeam + step) : std::fmax(0.0f, g_highBeam - step);
        if (down && !g_highLogged)
        {
            g_highLogged = true;
            Log("Licht: Fernlicht zum ersten Mal eingeschaltet");
        }
        return g_highBeam;
    }

    // ---- Leuchten am Modell (11.5d, doc/LICHT.md §9.6) ----

    std::map< const void *, ModelLamps > g_modelLamps;
    int g_lampLogLines = 0;

    void __cdecl RecordLamp(int mirrored, const void * model, unsigned number, const unsigned char * lamp)
    {
        if (number >= static_cast<unsigned>(kLampSlots) || !model || !lamp)
        {
            return;
        }
        LampInfo & slot = g_modelLamps[model].slots[number];
        if (slot.lamp == lamp)
        {
            return;
        }
        const auto * f = reinterpret_cast<const float *>(lamp);
        slot.lamp = lamp;
        slot.pos[0] = mirrored ? -f[0] : f[0];
        slot.pos[1] = f[1];
        slot.pos[2] = f[2];
        slot.colour = *reinterpret_cast<const std::uint32_t *>(lamp + 0x40);
        if (g_measure && g_lampLogLines < 400)
        {
            ++g_lampLogLines;
            Log("Leuchten: Modell %p Nr %2u%s bei %6.2f %6.2f %6.2f, Farbe %08X / %08X, Typ %u, Flags %02X", model, number,
                mirrored ? " (gespiegelt)" : "", slot.pos[0], slot.pos[1], slot.pos[2], slot.colour,
                *reinterpret_cast<const std::uint32_t *>(lamp + 0x44), lamp[0x4C], lamp[0x48]);
        }
    }

    // 11.5i: Bei eingeschaltetem Licht setzt das Spiel die Bremsleuchten 2/3 und 10/11 auch ohne Bremsen auf 1, nur mit
    // gedimmter Stärke [0x5B35A8] = 0,6 in [model + 0x2D8] (0x4396FC, doc/LICHT.md §9.3), damit sie als Rücklicht
    // leuchten. Das mittige 3. Bremslicht (|x| < kThirdBrakeX) hat keine Rücklicht-Aufgabe: LFSP meldet es dann als aus.
    // Beim Bremsen (und bei 10/11 als Blinker) ist die Stärke 1. Im Menü (Garage) bleibt es wie im Spiel.
    constexpr float kThirdBrakeX = 0.25f;
    std::set< const unsigned char * > g_thirdBrakeLogged;

    // Vorderste Lage (kleinstes z) der Leuchten 0/1 je Modell. Seitenmarkierungen hängen ebenfalls an 0/1, liegen aber
    // weiter hinten an der Flanke: Nur Leuchten bis kHeadlightDepth hinter der vordersten gelten als Scheinwerfer.
    constexpr float kHeadlightDepth = 0.25f;
    std::map< const void *, float > g_headlightZ;

    void ForgetModelLamps(const void * model)
    {
        g_modelLamps.erase(model);
        g_headlightZ.erase(model);
    }

    std::uint32_t __cdecl LampTest(int mirrored, void * model, unsigned number, const unsigned char * lamp)
    {
        RecordLamp(mirrored, model, number, lamp);
        bool headlight = false;
        if ((number == 0 || number == 1) && lamp)
        {
            const float z = reinterpret_cast<const float *>(lamp)[2];
            const auto ins = g_headlightZ.emplace(model, z);
            if (!ins.second && z < ins.first->second)
            {
                ins.first->second = z;
            }
            headlight = z <= ins.first->second + kHeadlightDepth;
        }
        const std::uint32_t on = reinterpret_cast<std::uint32_t (__thiscall *)(void *, unsigned)>(kLampTest)(model, number);
        // 9.10f: Der Glow dieser Leuchte folgt gleich (0x43DA77 → 0x43CDD0); Scheinwerfer des Spielerautos bei Fernlicht heller
        g_lampBoost = 1.0f;
        // 9.11e: Mindestgröße nur für die Scheinwerfer (vorderste Leuchten 0/1) aller Autos, nicht im Menü
        g_lampHeadGlow = headlight && g_glowMinSize > 0.0f && !InFrontend();
        if (headlight && g_highBeam > 0.0f && g_highGlow > 1.0f && !InFrontend())
        {
            auto * car = CarAt(*reinterpret_cast<const std::uint32_t *>(0x65741C));
            if (car && At<void *>(car, 0x74C) == model)
            {
                g_lampBoost = 1.0f + (g_highGlow - 1.0f) * g_highBeam;
            }
        }
        // Fernlicht ohne Lichtschalter (Lichthupe): Das Spiel setzt die Scheinwerfer-Leuchten 0/1 nur bei Licht an,
        // LFSP meldet sie am Spielerauto an, solange das Fernlicht brennt und die Seite heil ist (wie 0x4398C6).
        if ((number == 0 || number == 1) && (on & 0xFF) == 0 && g_highBeam > 0.0f && !InFrontend())
        {
            auto * car = CarAt(*reinterpret_cast<const std::uint32_t *>(0x65741C));
            auto * state = At<unsigned char *>(model, kModelCar);
            if (car && At<void *>(car, 0x74C) == model && state &&
                At<float>(state, number == 0 ? 0x4E4 : 0x4EC) <= *reinterpret_cast<const float *>(0x5B2408))
            {
                auto * strength = At<float *>(model, 0x2D8);
                if (strength && strength[number] < 1.0f)
                {
                    strength[number] = 1.0f;
                }
                return (on & ~0xFFu) | 1u;
            }
        }
        if (!g_thirdBrakeOnly || (on & 0xFF) == 0 || !lamp ||
            (number != 2 && number != 3 && number != 10 && number != 11) ||
            std::fabs(*reinterpret_cast<const float *>(lamp)) >= kThirdBrakeX || InFrontend())
        {
            return on;
        }
        const auto * strength = At<const float *>(model, 0x2D8);
        if (!strength || strength[number] > 0.99f)
        {
            return on;
        }
        if (g_thirdBrakeLogged.size() < 32 && g_thirdBrakeLogged.insert(lamp).second)
        {
            Log("Leuchten: 3. Bremslicht Modell %p Nr %u bei x %.2f, Staerke %.2f -> nur beim Bremsen", model, number,
                *reinterpret_cast<const float *>(lamp), strength[number]);
        }
        return on & ~0xFFu;
    }

    // Ersetzt CALL R3DCar__GetLamp (thiscall, 1 Argument) an beiden Stellen: ECX = Modell, [ESP + 4] = Lampennummer,
    // EBP = Leuchte. LampTest prüft die Leuchte über das Original, Rückgabe in AL.
    __declspec(naked) void LampTestDetour()
    {
        __asm
        {
            push ebp
            push dword ptr [esp + 8]
            push ecx
            push 0
            call LampTest
            add esp, 16
            ret 4
        }
    }

    __declspec(naked) void LampTestMirroredDetour()
    {
        __asm
        {
            push ebp
            push dword ptr [esp + 8]
            push ecx
            push 1
            call LampTest
            add esp, 16
            ret 4
        }
    }

    // ---- Glow der Leuchten Car_DrawLampGlow (9.10f, doc/LICHT.md §9.7) ----
    // Helligkeit b = Winkelfaktor × Stärke [ebp + 0x10]: Größe ∝ b, Alpha = (int)(b × 255) & 0xFF (0x43D3BA),
    // Tiefenversatz = round(−20000 × b × [[0x628130] + 0xC] / Abstand²) (0x43D44C, Sprite +0x10 → State 0x18).
    // Ab ~92 m rundet der Versatz auf 0 (B23); das behebt nfs5_enhanced selbst ([Detail], Hook LampGlowDepth).
    const float kLampAlphaMax = 255.0f;

    // 0x43D195: FST [EBP+0x10]; FCOMP [0x5B2604] → Helligkeit × g_lampBoost
    __declspec(naked) void LampGlowBoostDetour()
    {
        __asm
        {
            fmul dword ptr [g_lampBoost]
            fst dword ptr [ebp + 0x10]
            fcomp dword ptr ds:[0x5B2604]
            ret
        }
    }

    // 0x43D3BA: FLD [EBP+0x10]; FMUL [0x5B3710] → Alpha höchstens 255 (sonst läuft das Byte bei b > 1 über)
    __declspec(naked) void LampGlowAlphaDetour()
    {
        __asm
        {
            fld dword ptr [ebp + 0x10]
            fmul dword ptr ds:[0x5B3710]
            fcom dword ptr [kLampAlphaMax]
            fnstsw ax
            test ah, 0x41
            jnz done
            fstp st(0)
            fld dword ptr [kLampAlphaMax]
        done:
            ret
        }
    }

    // ---- Mindestgröße des Scheinwerfer-Glows (9.11e, doc/LICHT.md §8.4c) ----
    // Car_DrawLampGlow skaliert ein Viereck mit den Ecken ±1 (Startwert −1.0 bei 0x43CDDE) mit b × L (0x43D26D, L =
    // Länge von lamp + 0x10, 0x43CF77–0x43CFB7, in [EBP + 8]); b = [EBP + 0x10]. Ein Abstandsglied gibt es nicht, der Glow
    // ist weltfest und schrumpft auf dem Bild mit 1/d. [EBP − 0x10/−0xC/−8] ist der Weg Kamera → Leuchte (sein Quadrat
    // nimmt das Spiel bei 0x43D39F für den Tiefenversatz). Unterschreitet der Durchmesser 2 × b × L × fx / d (Renderer
    // [0x69E0D4] + 0x2C = fx, + 0x3C = cy, auf 1440 Zeilen umgerechnet) die Mindestgröße, wird nur die Größe angehoben;
    // Helligkeit, Alpha und Tiefenversatz bleiben beim Wert des Spiels.
    float __cdecl GlowSizeFactor(const unsigned char * ebp)
    {
        if (!g_lampHeadGlow || g_glowMinSize <= 0.0f)
        {
            return 1.0f;
        }
        __try
        {
            const float b = *reinterpret_cast<const float *>(ebp + 0x10);
            const float size = *reinterpret_cast<const float *>(ebp + 8);
            const auto * to = reinterpret_cast<const float *>(ebp - 0x10);
            const float d = std::sqrt(to[0] * to[0] + to[1] * to[1] + to[2] * to[2]);
            const auto renderer = *reinterpret_cast<const std::uintptr_t *>(0x69E0D4);
            if (renderer == 0 || !(b > 0.0f) || !(size > 0.0f) || !(d > 1.0f))
            {
                return 1.0f;
            }
            const float fx = std::fabs(*reinterpret_cast<const float *>(renderer + 0x2C));
            const float cy = *reinterpret_cast<const float *>(renderer + 0x3C);
            if (!(fx > 1.0f) || !(cy > 1.0f))
            {
                return 1.0f;
            }
            const float pixels = 2.0f * b * size * fx / d * (1440.0f / (2.0f * cy));
            if (pixels >= g_glowMinSize)
            {
                return 1.0f;
            }
            const float factor = std::fmin(64.0f, g_glowMinSize / std::fmax(pixels, 1e-3f));
            if (g_glowMinLogged < 3)
            {
                ++g_glowMinLogged;
                Log("Licht: Scheinwerfer-Glow bei %.0f m: b %.2f, Groesse %.2f m, %.2f px (1440) -> x %.2f (fx %.0f, cy %.0f)", d, b,
                    size, pixels, factor, fx, cy);
            }
            return factor;
        }
        __except (EXCEPTION_EXECUTE_HANDLER)
        {
            return 1.0f;
        }
    }

    // 0x43D26D: FLD [EBP+0x10]; FMUL [EBP+8] → b × L × Größenfaktor (Breite des Vierecks)
    __declspec(naked) void LampGlowSizeDetour()
    {
        __asm
        {
            pushad
            push ebp
            call GlowSizeFactor
            add esp, 4
            fstp dword ptr [g_glowSize]
            popad
            fld dword ptr [ebp + 0x10]
            fmul dword ptr [ebp + 8]
            fmul dword ptr [g_glowSize]
            ret
        }
    }

    // 0x43D284: FADD [EBP+8]; FMUL [EBP+0x10] → Höhe des Vierecks, derselbe Größenfaktor
    __declspec(naked) void LampGlowSizeHeightDetour()
    {
        __asm
        {
            fadd dword ptr [ebp + 8]
            fmul dword ptr [ebp + 0x10]
            fmul dword ptr [g_glowSize]
            ret
        }
    }

    // ---- HUD-Instrumente nach Lichtschalter (11.3, doc/LICHT.md §10) ----
    constexpr std::uintptr_t kHudImage        = 0x422DF0; // Bild-Objekt anlegen und Grafik laden (thiscall, 10 Args)
    constexpr std::size_t kGaugeSlots[3]      = { 0xC4, 0xCC, 0xD0 };
    // Bildnummer: kHudImage vergibt image + 0x100 = [0x60C9A0]++; Hud_QueueRectList schreibt die Quads jedes Bildes in
    // einen Puffer mit fünf Plätzen je Nummer (0x60AB18 …), angelegt für die Bilder des HUD. Zusätzliche Bilder dürfen
    // keine neuen Nummern verbrauchen (v6k: Absturz 0x53879E, weil spätere HUD-Bilder hinter den Puffer kamen).
    constexpr std::uintptr_t kHudImageIndex   = 0x60C9A0;
    constexpr std::size_t kImageIndex         = 0x100;
    // Ein Bild darf im Rennen nicht freigegeben werden: sein Destruktor (HGraphicVisual__Destroy) leert den ganzen
    // Grafik-Cache 0x60C99C aller HUD-Bilder. Die eigenen Bilder entstehen deshalb beim Aufbau und gehen erst mit dem
    // Instrument. Namenstabellen [Tag, Nacht]: tach, needle, speedK, speedM, needle2
    constexpr std::uintptr_t kGaugeNames[5]   = { 0x5CCFCC, 0x5CCFD4, 0x5CCEFC, 0x5CCF04, 0x5CCF0C };

    using GaugeCreateFn = void * (__thiscall *)(void * gauge, std::uint32_t, std::uint32_t, std::uint32_t, std::uint32_t, std::uint32_t, std::uint32_t, std::uint32_t, std::uint32_t, std::uint32_t, std::uint32_t, std::uint32_t, std::uint32_t, std::uint32_t, std::uint32_t, std::uint32_t, std::uint32_t, std::uint32_t, std::uint32_t, std::uint32_t, std::uint32_t, std::uint32_t, std::uint32_t, std::uint32_t, std::uint32_t);
    using HudAllocFn    = void * (__cdecl *)(std::size_t size);
    using HudImageFn    = void * (__thiscall *)(void * image, const char * name, std::uint32_t, std::uint32_t, std::uint32_t,
                                                std::uint32_t, std::uint32_t, std::uint32_t, std::uint32_t, std::uint32_t,
                                                std::uint32_t);

    struct GaugeVariants
    {
        unsigned char * gauge = nullptr;
        int created = 0;                 // Fassung, die das Spiel angelegt hat (0 Tag, 1 Nacht)
        int shown = 0;
        void * images[2][3] = {};
        bool complete = true; // false: andere Fassung unvollständig, nicht umschalten (Bilder bleiben bis zum Abbau)
    };
    std::vector< GaugeVariants > g_gauges;
    DeleteFn g_origGaugeDtorDelete = nullptr;
    GaugeDtorFn g_origGaugeDtor = nullptr;

    // Anderer Name zum Tabellenzeiger name: 0 Tag / 1 Nacht als variant, nullptr wenn unbekannt.
    const char * OtherGaugeName(std::uint32_t name, int & variant)
    {
        for (std::uintptr_t table : kGaugeNames)
        {
            const auto * pair = reinterpret_cast<const std::uint32_t *>(table);
            for (int v = 0; v < 2; ++v)
            {
                if (pair[v] == name)
                {
                    variant = v;
                    return reinterpret_cast<const char *>(pair[1 - v]);
                }
            }
        }
        return nullptr;
    }

    void * NewHudImage(const char * name, std::uint32_t p2, std::uint32_t p3, std::uint32_t p4, std::uint32_t p5,
                       std::uint32_t p6, std::uint32_t p10)
    {
        void * memory = reinterpret_cast<HudAllocFn>(kGameNew)(0x10C);
        if (!memory)
        {
            return nullptr;
        }
        return reinterpret_cast<HudImageFn>(kHudImage)(memory, name, p2, p3, p4, p5, p6, 0, 1, 0, p10);
    }

    void * __fastcall HookGaugeCreate(void * gauge, void *, std::uint32_t a1, std::uint32_t a2, std::uint32_t a3, std::uint32_t a4, std::uint32_t a5, std::uint32_t a6, std::uint32_t a7, std::uint32_t a8, std::uint32_t a9, std::uint32_t a10, std::uint32_t a11, std::uint32_t a12, std::uint32_t a13, std::uint32_t a14, std::uint32_t a15, std::uint32_t a16, std::uint32_t a17, std::uint32_t a18, std::uint32_t a19, std::uint32_t a20, std::uint32_t a21, std::uint32_t a22, std::uint32_t a23, std::uint32_t a24)
    {
        void * result = reinterpret_cast<GaugeCreateFn>(kGaugeCreate)(gauge, a1, a2, a3, a4, a5, a6, a7, a8, a9, a10, a11, a12, a13, a14, a15, a16, a17, a18, a19, a20, a21, a22, a23, a24);
        // Argumente wie kGaugeCreate: a3 Zifferblatt (Feld 0x31), a5 Zeiger (0x34), a7 Zeiger (0x33)
        int vDial = -1;
        int vNeedle = -1;
        int vNeedle2 = -1;
        const char * dial = OtherGaugeName(a3, vDial);
        const char * needle = OtherGaugeName(a5, vNeedle);
        const char * needle2 = OtherGaugeName(a7, vNeedle2);
        if (!g_gaugesFollowLights)
        {
            Log("Instrumente: Instrument %p wie im Spiel (InstrumentsFollowLights 0)", gauge);
            return result;
        }
        if (!dial || !needle || !needle2 || vDial != vNeedle || vDial != vNeedle2)
        {
            Log("Instrumente: Instrument %p ohne Tag-/Nacht-Paar (%s), nicht umschaltbar", gauge,
                a3 ? reinterpret_cast<const char *>(a3) : "-");
            return result;
        }
        GaugeVariants g;
        g.gauge = static_cast<unsigned char *>(gauge);
        g.created = vDial;
        g.shown = vDial;
        for (int k = 0; k < 3; ++k)
        {
            g.images[vDial][k] = At<void *>(gauge, kGaugeSlots[k]);
        }
        const int other = 1 - vDial;
        auto & nextIndex = *reinterpret_cast<int *>(kHudImageIndex);
        const int savedIndex = nextIndex;
        g.images[other][0] = NewHudImage(dial, a4, a9, a10, a22, a23, 1);
        g.images[other][1] = NewHudImage(needle2, a8, a9, a10, a15, a16, 0);
        g.images[other][2] = NewHudImage(needle, a6, a9, a10, 0x14, 0x14, 0);
        // Gleiche Nummer wie das Bild, das ersetzt wird (es zeichnet immer nur eines davon), Zähler wie im Original.
        nextIndex = savedIndex;
        for (int k = 0; k < 3; ++k)
        {
            if (g.images[other][k] && g.images[vDial][k])
            {
                At<int>(g.images[other][k], kImageIndex) = At<int>(g.images[vDial][k], kImageIndex);
            }
        }
        if (!g.images[other][0] || !g.images[other][1] || !g.images[other][2])
        {
            // Nicht gleich freigeben: der Destruktor eines Bildes leert den Grafik-Cache aller HUD-Bilder (siehe oben),
            // und das Rennen wird gerade aufgebaut. Die angelegten Bilder gehen erst mit dem Instrument (ReleaseGauge).
            g.complete = false;
            g_gauges.push_back(g);
            Log("Instrumente: Instrument %p: andere Fassung nicht vollstaendig angelegt, nicht umschaltbar", gauge);
            return result;
        }
        g_gauges.push_back(g);
        Log("Instrumente: Instrument %p '%s' (%s): auch '%s' geladen, Bildnummern %d/%d/%d, naechste %d", gauge,
            reinterpret_cast<const char *>(a3), vDial ? "Nacht" : "Tag", dial, At<int>(g.images[other][0], kImageIndex),
            At<int>(g.images[other][1], kImageIndex), At<int>(g.images[other][2], kImageIndex), savedIndex);
        return result;
    }

    // Vor dem Abbau: Bilder des Spiels zurück, eigene freigeben, Eintrag entfernen.
    void ReleaseGauge(void * gauge)
    {
        for (auto it = g_gauges.begin(); it != g_gauges.end(); ++it)
        {
            if (it->gauge != gauge)
            {
                continue;
            }
            for (int k = 0; k < 3; ++k)
            {
                At<void *>(gauge, kGaugeSlots[k]) = it->images[it->created][k];
            }
            for (void * image : it->images[1 - it->created])
            {
                if (image)
                {
                    reinterpret_cast<DeleteFn>(**reinterpret_cast<void ***>(image))(image, 1);
                }
            }
            g_gauges.erase(it);
            Log("Instrumente: Instrument %p abgebaut, eigene Bilder freigegeben", gauge);
            return;
        }
    }

    void __fastcall HookGaugeDtorDelete(void * gauge, void *, int flags)
    {
        ReleaseGauge(gauge);
        g_origGaugeDtorDelete(gauge, flags);
    }

    void __fastcall HookGaugeDtor(void * gauge)
    {
        ReleaseGauge(gauge);
        g_origGaugeDtor(gauge);
    }

    // Je Modell-Update des Spielerautos: Fassung nach dem Lichtschalter (Bit 0 von car + 0xD87).
    void UpdateGauges(void * model, ModelState & st)
    {
        auto * car = At<unsigned char *>(model, kModelCar);
        if (g_gauges.empty() || !car || st.name == "garage" || InFrontend() ||
            (*reinterpret_cast<unsigned *>(car + kCarFlags) & kCarFlagPlayer) == 0)
        {
            return;
        }
        const int lights = (car[kCarLampBits] & 1) != 0 ? 1 : 0;
        for (auto & g : g_gauges)
        {
            // InstrumentsFollowLights per ReloadKey ausgeschaltet: wieder die Fassung, die das Spiel angelegt hat
            const int want = g_gaugesFollowLights && g.complete ? lights : g.created;
            if (g.shown == want)
            {
                continue;
            }
            for (int k = 0; k < 3; ++k)
            {
                At<void *>(g.gauge, kGaugeSlots[k]) = g.images[want][k];
            }
            g.shown = want;
            Log("Instrumente: Instrument %p auf %s-Fassung (%s)", g.gauge, want ? "Nacht" : "Tag",
                !g_gaugesFollowLights ? "InstrumentsFollowLights 0, wie im Spiel" : lights ? "Lichtschalter an"
                                                                                           : "Lichtschalter aus");
        }
    }
}
