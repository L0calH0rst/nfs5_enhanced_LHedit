// Lights of the cars: light colour by year, high beam, pop-up headlights, flasher, lamps on the model, glow of
// the lamps and the HUD gauges that follow the light switch.

#include "lfsp_internal.h"

namespace lfsp
{
    // Tint for a model year: points blended linearly, outside them the first/last. Normalised to luminance 1
    // (same brightness as the grey light of the game) and multiplied by the brightness of the point.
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

    // The headlight flasher opens pop-up headlights (9.10e, doc/LICHT.md §9.4): when the light switch changes, the lamp
    // logic of the game (0x439360) starts the pop-up animation in channel [model + 0x64] + 0x110 (start time, duration,
    // from, target; target = open angle model + 0x70 or 0, 1000 ms, time kGameTime). With the lights off LFSP only runs
    // this animation itself, the light switch (and so the rear lights) stays untouched. The game does not step in
    // as long as the switch and model + 0x567 stay the same.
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
            return; // no car with pop-up headlights
        }
        UpdateHighBeam();
        unsigned char * tween = tweens + kPopUpTween;
        const DWORD now = reinterpret_cast<DWORD(__cdecl *)()>(kGameTime)();
        const bool switchOn = (car[kCarLampBits] & 1) != 0;
        if (switchOn || At<unsigned char>(model, kModelPopUpState) != 0)
        {
            // lights on with L (or the game is still changing): the pop-ups belong to the game.
            if (g_flashCar == car)
            {
                g_flashCar = nullptr;
                Log("Lights: flasher ends, light switch on (pop-ups as in the game)");
            }
            return;
        }
        if (g_highDown && g_flashCar != car)
        {
            g_flashCar = car;
            StartPopUp(tween, open, open, now);
            Log("Lights: flasher opens the pop-up headlights (model %p '%s', angle %.3f)", model, st.name.c_str(), open);
        }
        else if (!g_highDown && g_flashCar == car)
        {
            g_flashCar = nullptr;
            StartPopUp(tween, 0.0f, open, now);
            Log("Lights: flasher closes the pop-up headlights");
        }
    }

    // Traffic cars of the game (EAS1-11, Eden1-5) have no .sim of their own: their specname is empty (nfs5.car +0xB1), so
    // the game loads default.sim = "1998 996 Carrera 3.4L" for them. Porsches in the traffic and the police have a name.
    bool IsTrafficWithoutSpecs(const unsigned char * car)
    {
        __try
        {
            if ((*reinterpret_cast<const unsigned *>(car + kCarFlags) & kCarFlagTraffic) == 0)
            {
                return false;
            }
            const auto * config = *reinterpret_cast<const char * const *>(car + kCarConfig);
            return config && config[kConfigSpecName] == 0;
        }
        __except (EXCEPTION_EXECUTE_HANDLER)
        {
            return false;
        }
    }

    // Place of a traffic car in the spread of the years, -1000 ... 1000, from model name and number in the race: worked out once
    // per car and the same for the whole race, so the light does not change while driving.
    int TrafficYearShift(const std::string & name, const unsigned char * car)
    {
        std::uint32_t hash = 2166136261u;
        for (const char c : name)
        {
            hash = (hash ^ static_cast<unsigned char>(c)) * 16777619u;
        }
        hash = (hash ^ *reinterpret_cast<const std::uint32_t *>(car + kCarSlot)) * 16777619u;
        hash ^= hash >> 15;
        hash *= 0x85EBCA6Bu;
        hash ^= hash >> 13;
        return static_cast<int>(hash % 2001u) - 1000;
    }

    // Model year for the light of a car: the own one, or TrafficLightYear for traffic without one (0 = off, as default.sim).
    int LightYear(const ModelState & st)
    {
        if (!st.yearTraffic || g_trafficLightYear <= 0)
        {
            return st.year;
        }
        return g_trafficLightYear + static_cast<int>(std::lround(static_cast<float>(st.yearShift * g_trafficLightSpread) / 1000.0f));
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
            const bool traffic = (*reinterpret_cast<unsigned *>(car + kCarFlags) & kCarFlagTraffic) != 0;
            st.yearTraffic = IsTrafficWithoutSpecs(car);
            st.yearShift = st.yearTraffic ? TrafficYearShift(st.name, car) : 0;
            Log("Model year: model %p '%s' %s: carSpecs '%s' -> %d%s", model, st.name.c_str(),
                player ? "player" : traffic ? "traffic" : "opponent", name, st.year, st.yearTraffic ? " (default.sim, no own year)" : "");
            float tint[3] = {};
            if (st.yearTraffic && g_colourByYear && YearTint(LightYear(st), tint))
            {
                Log("Lights: traffic car '%s' light as of %d -> tint %.2f %.2f %.2f", st.name.c_str(), LightYear(st), tint[0],
                    tint[1], tint[2]);
            }
            if (player && g_colourByYear && YearTint(st.year, tint))
            {
                Log("Lights: player car %d -> tint %.2f %.2f %.2f", st.year, tint[0], tint[1], tint[2]);
            }
        }
        g_yearByCar[car] = LightYear(st);
        if (player)
        {
            g_playerYear = st.year;
        }
    }

    // Damage of the headlights as in the lamp logic of the game (0x4398C6, doc/LICHT.md §9.3): if the value
    // [[car + 0x74C] + 0xF4] + 0x4E4 (left) or + 0x4EC (right) is greater than [0x5B2408], the game sets byte 0 or 1
    // to 0. The light of the game is on while one of the two bytes is on; so is the high beam (11.5i).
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

    // High beam: while the key is held (only in the race, game window active), faded softly over g_highFadeMs.
    // If both headlights are broken it stays off like the game's light; the flasher still opens the pop-ups.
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
            Log("Lights: headlights of the player car %s", broken ? "broken, no high beam" : "whole again");
        }
        g_highBeam = broken ? 0.0f : down ? std::fmin(1.0f, g_highBeam + step) : std::fmax(0.0f, g_highBeam - step);
        if (down && !g_highLogged)
        {
            g_highLogged = true;
            Log("Lights: high beam switched on for the first time");
        }
        return g_highBeam;
    }

    // ---- Lamps on the model (11.5d, doc/LICHT.md §9.6) ----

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
            Log("Lamps: model %p no %2u%s at %6.2f %6.2f %6.2f, colour %08X / %08X, type %u, flags %02X", model, number,
                mirrored ? " (mirrored)" : "", slot.pos[0], slot.pos[1], slot.pos[2], slot.colour,
                *reinterpret_cast<const std::uint32_t *>(lamp + 0x44), lamp[0x4C], lamp[0x48]);
        }
    }

    // 11.5i: with the lights on the game sets the brake lamps 2/3 and 10/11 to 1 even without braking, only with
    // dimmed strength [0x5B35A8] = 0.6 in [model + 0x2D8] (0x4396FC, doc/LICHT.md §9.3), so that they shine as tail
    // lights. The centre 3rd brake light (|x| < kThirdBrakeX) has no tail light job: LFSP then reports it as off.
    // When braking (and for 10/11 as indicators) the strength is 1. In the menu (garage) it stays as in the game.
    constexpr float kThirdBrakeX = 0.25f;
    std::set< const unsigned char * > g_thirdBrakeLogged;

    // Front-most position (smallest z) of the lamps 0/1 per model. Side markers also hang on 0/1 but lie
    // further back on the flank: only lamps up to kHeadlightDepth behind the front-most count as headlights.
    constexpr float kHeadlightDepth = 0.25f;
    std::map< const void *, float > g_headlightZ;

    void ForgetModelLamps(const void * model)
    {
        g_modelLamps.erase(model);
        g_headlightZ.erase(model);
    }

    // Colour of the headlights of traffic cars. The game takes glow, light cone in the air and reflection on the wet road from
    // lamp + 0x40 (0x43D3E0, 0x43D64D, 0x43D4AC), right after the lamp test. All Porsches have FFF2A8 there, 15 of the 16
    // traffic models pure white. Only white lamps and lamps coloured here before are changed (EAS1 has FFF2A8 already).
    std::map< const unsigned char *, std::uint32_t > g_trafficLampSet; // lamp -> colour written

    bool SwapLampColour(unsigned char * lamp, std::uint32_t from, std::uint32_t to)
    {
        __try
        {
            auto & colour = *reinterpret_cast<std::uint32_t *>(lamp + 0x40);
            if ((colour & 0xFFFFFFu) != from)
            {
                return false;
            }
            colour = (colour & 0xFF000000u) | to;
            return true;
        }
        __except (EXCEPTION_EXECUTE_HANDLER)
        {
            return false;
        }
    }

    void ColourTrafficLamp(void * model, const unsigned char * lamp)
    {
        const auto * car = At<unsigned char *>(model, kModelCar);
        if (!car || !IsTrafficWithoutSpecs(car))
        {
            return;
        }
        const auto it = g_trafficLampSet.find(lamp);
        if (it == g_trafficLampSet.end() && g_trafficLampColour == 0xFFFFFFu)
        {
            return; // white as in the game
        }
        const std::uint32_t before = it != g_trafficLampSet.end() ? it->second : 0xFFFFFFu;
        if (it != g_trafficLampSet.end() && before == g_trafficLampColour &&
            (*reinterpret_cast<const std::uint32_t *>(lamp + 0x40) & 0xFFFFFFu) == before)
        {
            return; // done
        }
        // A new race can load another lamp to the same place: then it is white again, not the colour written before.
        auto * at = const_cast<unsigned char *>(lamp);
        if (SwapLampColour(at, before, g_trafficLampColour) || SwapLampColour(at, 0xFFFFFFu, g_trafficLampColour))
        {
            g_trafficLampSet[lamp] = g_trafficLampColour;
            static int logged = 0;
            if (logged < 16)
            {
                ++logged;
                Log("Lamps: traffic model %p headlight at %.2f %.2f %.2f: colour %06X -> %06X", model,
                    reinterpret_cast<const float *>(lamp)[0], reinterpret_cast<const float *>(lamp)[1],
                    reinterpret_cast<const float *>(lamp)[2], before, g_trafficLampColour);
            }
        }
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
            if (headlight && z < -1.0f && !InFrontend())
            {
                ColourTrafficLamp(model, lamp);
            }
        }
        const std::uint32_t on = reinterpret_cast<std::uint32_t (__thiscall *)(void *, unsigned)>(kLampTest)(model, number);
        // 9.10f: the glow of this lamp follows next (0x43DA77 → 0x43CDD0); headlights of the player car brighter with high beam
        g_lampBoost = 1.0f;
        // 9.11e: minimum size only for the headlights (front-most lamps 0/1) of all cars, not in the menu
        g_lampHeadGlow = headlight && g_glowMinSize > 0.0f && !InFrontend();
        if (headlight && g_highBeam > 0.0f && g_highGlow > 1.0f && !InFrontend())
        {
            auto * car = CarAt(*reinterpret_cast<const std::uint32_t *>(0x65741C));
            if (car && At<void *>(car, 0x74C) == model)
            {
                g_lampBoost = 1.0f + (g_highGlow - 1.0f) * g_highBeam;
            }
        }
        // High beam without the light switch (flasher): the game only sets the headlight lamps 0/1 with the lights on,
        // LFSP reports them on at the player car while the high beam is on and that side is whole (like 0x4398C6).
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
            Log("Lamps: 3rd brake light model %p no %u at x %.2f, strength %.2f -> only when braking", model, number,
                *reinterpret_cast<const float *>(lamp), strength[number]);
        }
        return on & ~0xFFu;
    }

    // Replaces CALL R3DCar__GetLamp (thiscall, 1 argument) at both places: ECX = model, [ESP + 4] = lamp number,
    // EBP = lamp. LampTest tests the lamp through the original, the result is in AL.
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

    // ---- Glow of the lamps Car_DrawLampGlow (9.10f, doc/LICHT.md §9.7) ----
    // Brightness b = angle factor × strength [ebp + 0x10]: size ∝ b, alpha = (int)(b × 255) & 0xFF (0x43D3BA),
    // depth offset = round(−20000 × b × [[0x628130] + 0xC] / distance²) (0x43D44C, sprite +0x10 → state 0x18).
    // From ~92 m the offset rounds to 0 (B23); nfs5_enhanced fixes that itself ([Detail], hook LampGlowDepth).
    const float kLampAlphaMax = 255.0f;

    // 0x43D195: FST [EBP+0x10]; FCOMP [0x5B2604] → brightness × g_lampBoost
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

    // 0x43D3BA: FLD [EBP+0x10]; FMUL [0x5B3710] → alpha at most 255 (else the byte overflows at b > 1)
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

    // ---- Minimum size of the headlight glow (9.11e, doc/LICHT.md §8.4c) ----
    // Car_DrawLampGlow scales a quad with the corners ±1 (start value −1.0 at 0x43CDDE) by b × L (0x43D26D, L =
    // length of lamp + 0x10, 0x43CF77–0x43CFB7, in [EBP + 8]); b = [EBP + 0x10]. There is no distance term, the glow
    // is fixed in the world and shrinks on the screen with 1/d. [EBP − 0x10/−0xC/−8] is the way camera → lamp (the game
    // uses its square at 0x43D39F for the depth offset). If the diameter 2 × b × L × fx / d (renderer
    // [0x69E0D4] + 0x2C = fx, + 0x3C = cy, scaled to 1440 lines) is below the minimum size, only the size is raised;
    // brightness, alpha and depth offset keep the game's value.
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
                Log("Lights: headlight glow at %.0f m: b %.2f, size %.2f m, %.2f px (1440) -> x %.2f (fx %.0f, cy %.0f)", d, b,
                    size, pixels, factor, fx, cy);
            }
            return factor;
        }
        __except (EXCEPTION_EXECUTE_HANDLER)
        {
            return 1.0f;
        }
    }

    // 0x43D26D: FLD [EBP+0x10]; FMUL [EBP+8] → b × L × size factor (width of the quad)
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

    // 0x43D284: FADD [EBP+8]; FMUL [EBP+0x10] → height of the quad, the same size factor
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

    // ---- HUD gauges by the light switch (11.3, doc/LICHT.md §10) ----
    constexpr std::uintptr_t kHudImage        = 0x422DF0; // make an image object and load the graphic (thiscall, 10 args)
    constexpr std::size_t kGaugeSlots[3]      = { 0xC4, 0xCC, 0xD0 };
    // Image number: kHudImage gives image + 0x100 = [0x60C9A0]++; Hud_QueueRectList writes the quads of every image into
    // a buffer with five places per number (0x60AB18 …), made for the images of the HUD. Extra images must not
    // use new numbers (v6k: crash 0x53879E, because later HUD images came behind the buffer).
    constexpr std::uintptr_t kHudImageIndex   = 0x60C9A0;
    constexpr std::size_t kImageIndex         = 0x100;
    // An image must not be freed in the race: its destructor (HGraphicVisual__Destroy) clears the whole
    // graphics cache 0x60C99C of all HUD images. So the own images are made at the build and only go with the
    // gauge. Name tables [day, night]: tach, needle, speedK, speedM, needle2
    constexpr std::uintptr_t kGaugeNames[5]   = { 0x5CCFCC, 0x5CCFD4, 0x5CCEFC, 0x5CCF04, 0x5CCF0C };

    using GaugeCreateFn = void * (__thiscall *)(void * gauge, std::uint32_t, std::uint32_t, std::uint32_t, std::uint32_t, std::uint32_t, std::uint32_t, std::uint32_t, std::uint32_t, std::uint32_t, std::uint32_t, std::uint32_t, std::uint32_t, std::uint32_t, std::uint32_t, std::uint32_t, std::uint32_t, std::uint32_t, std::uint32_t, std::uint32_t, std::uint32_t, std::uint32_t, std::uint32_t, std::uint32_t, std::uint32_t);
    using HudAllocFn    = void * (__cdecl *)(std::size_t size);
    using HudImageFn    = void * (__thiscall *)(void * image, const char * name, std::uint32_t, std::uint32_t, std::uint32_t,
                                                std::uint32_t, std::uint32_t, std::uint32_t, std::uint32_t, std::uint32_t,
                                                std::uint32_t);

    struct GaugeVariants
    {
        unsigned char * gauge = nullptr;
        int created = 0;                 // version that the game made (0 day, 1 night)
        int shown = 0;
        void * images[2][3] = {};
        bool complete = true; // false: other version not complete, do not switch (images stay until the teardown)
    };
    std::vector< GaugeVariants > g_gauges;
    DeleteFn g_origGaugeDtorDelete = nullptr;
    GaugeDtorFn g_origGaugeDtor = nullptr;

    // Other name for the table pointer name: 0 day / 1 night as variant, nullptr if unknown.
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
        // arguments like kGaugeCreate: a3 dial (field 0x31), a5 needle (0x34), a7 needle (0x33)
        int vDial = -1;
        int vNeedle = -1;
        int vNeedle2 = -1;
        const char * dial = OtherGaugeName(a3, vDial);
        const char * needle = OtherGaugeName(a5, vNeedle);
        const char * needle2 = OtherGaugeName(a7, vNeedle2);
        if (!g_gaugesFollowLights)
        {
            Log("Gauges: gauge %p as in the game (InstrumentsFollowLights 0)", gauge);
            return result;
        }
        if (!dial || !needle || !needle2 || vDial != vNeedle || vDial != vNeedle2)
        {
            Log("Gauges: gauge %p without a day/night pair (%s), cannot be switched", gauge,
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
        // Same number as the image being replaced (only one of them is ever drawn), counter as in the original.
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
            // Do not free at once: the destructor of an image clears the graphics cache of all HUD images (see above),
            // and the race is being built right now. The images made only go with the gauge (ReleaseGauge).
            g.complete = false;
            g_gauges.push_back(g);
            Log("Gauges: gauge %p: other version not made completely, cannot be switched", gauge);
            return result;
        }
        g_gauges.push_back(g);
        Log("Gauges: gauge %p '%s' (%s): also loaded '%s', image numbers %d/%d/%d, next %d", gauge,
            reinterpret_cast<const char *>(a3), vDial ? "night" : "day", dial, At<int>(g.images[other][0], kImageIndex),
            At<int>(g.images[other][1], kImageIndex), At<int>(g.images[other][2], kImageIndex), savedIndex);
        return result;
    }

    // Before the teardown: give the game's images back, free the own ones, remove the entry.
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
            Log("Gauges: gauge %p torn down, own images freed", gauge);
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

    // At every model update of the player car: version by the light switch (bit 0 of car + 0xD87).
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
            // InstrumentsFollowLights switched off by ReloadKey: back to the version that the game made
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
            Log("Gauges: gauge %p to the %s version (%s)", g.gauge, want ? "night" : "day",
                !g_gaugesFollowLights ? "InstrumentsFollowLights 0, as in the game" : lights ? "light switch on"
                                                                                           : "light switch off");
        }
    }
}
