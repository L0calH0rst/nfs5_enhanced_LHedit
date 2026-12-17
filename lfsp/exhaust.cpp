// Exhaust smoke on engine damage: own emitters in the particle set of each car.

#include "lfsp_internal.h"

namespace lfsp
{
    // ---- Auspuffrauch bei Motorschaden (doc/knowledge.md) ----
    // Jedes Auto hat einen Partikel-Satz (R3DCarParticle__Ctor, car + 0x704) mit 11 fest verdrahteten Emittern
    // (Reifenrauch, Funken, Wasser, Staub). Er wird je Bild in R3DCarParticle__Update gefüllt und in eine Menge
    // eingetragen; Car_ParticlesDrawAll zeichnet (vtable +4), Car_ParticlesTickAll rechnet weiter (vtable +8) und leert
    // die Menge. LFSP legt je Satz einen zwölften Emitter mit dem System "VehicleExhaust" aus
    // GameData/Render/particle.dat (Tag VEXH) an und hängt ihn an dieselben drei Stellen. Motorschaden =
    // kEngineDamage(car), 0..300 (Leistung x (1 - Schaden / 300)). Dazu Abgasdampf ohne Schaden (Wunsch 2026-12-07):
    // leicht im Stand (Leerlauf, ausgeblendet bis kIdleFade m/s), dauerhaft bei Regen, mehr bei Schnee (kalte Luft, das
    // Wasser im Abgas kondensiert). Regen/Schnee 0..1 aus
    // [Wet] (vor der Abdeckung), sonst aus dem Himmel des Spiels. Das System ist hellgrau (particle.ini color.0..2
    // 0x30AAAAAA/0x648C8C8C/0x696969), passt also auch als Dampf. Die Stärken addieren sich zum Schadensrauch.
    constexpr std::uintptr_t kPartSetUpdate = 0x43EF80; // thiscall(set, char an), ret 4
    constexpr std::uintptr_t kPartSetDtor   = 0x43EF20; // thiscall(set, flags), ret 4
    constexpr std::uintptr_t kPartDrawAll   = 0x43F6E0;
    constexpr std::uintptr_t kPartTickAll   = 0x43F660;
    constexpr std::uintptr_t kEmitterCtor   = 0x454250; // thiscall(emitter, 0, record, prime), ret 0xC
    constexpr std::uintptr_t kEngineDamage  = 0x4938A0; // cdecl(car) -> float
    constexpr std::uint32_t kExhaustTag     = 0x48584556; // VEXH
    constexpr float kIdleFade = 2.0f;                   // m/s, ab hier kein Standdampf mehr (geschätzt)

    // Dampf ohne Schaden aus Wetter und Stand (Stärke wie ExhaustSmokeMin/Max)
    // cold = Kälte 0..1 für das Aussehen (Regen zählt halb, Schnee ganz).
    float ExhaustSteam(const unsigned char * car, float * cold)
    {
        float rain = 0.0f;
        float snow = 0.0f;
        float state[8] = {};
        if (lfsp_weather::WeatherState(state))
        {
            rain = state[0];
            snow = state[1];
        }
        else if (void * sky = reinterpret_cast<void *(__cdecl *)()>(kSkyCurrent)())
        {
            rain = reinterpret_cast<float (__fastcall *)(void *)>(kSkyRain)(sky);
            snow = reinterpret_cast<float (__fastcall *)(void *)>(kSkySnow)(sky);
        }
        rain = std::fmin(1.0f, std::fmax(0.0f, rain));
        snow = std::fmin(1.0f, std::fmax(0.0f, snow));
        const float * vel = reinterpret_cast<const float *>(car + kCarVel);
        const float speed = std::sqrt(vel[0] * vel[0] + vel[2] * vel[2]);
        const float stand = std::fmax(0.0f, 1.0f - speed / kIdleFade);
        *cold = std::fmax(0.5f * rain, snow);
        return g_exhaustIdle * stand + std::fmax(g_exhaustRain * rain, g_exhaustSnow * snow);
    }

    // Eigene Steuerung des Systems VehicleExhaust (Befund 2026-12-07, RGenericParticleSystem__Update 0x454C30,
    // RParticle__Init 0x454860, Ctor 0x454250): Das System stößt laut Definition 10 Schritte aus und pausiert 10
    // (Def +0x48/+0x4C), die Rate (Emitter +0x40 = Anzahl / Lebensdauer) gab bei Stärke 0,1 nur alle ~13 Schritte ein
    // Teilchen, und es stieg mit 0,035 m je Schritt (32 je s) auf. Darum setzt LFSP die Definition (nur von diesem
    // Rauch benutzt) und die Rate je Bild selbst. Teilchen: Lage ± Def +8/+0x10, Tempo = Achse y (Datensatz +0x1C)
    // × (Def +0xC ± +0x18) + Achse x (+0x10) × ±Def +0x14 + Emitter +0x30 × ±Def +0x1C, je Schritt vy −= weight·0,005,
    // vx/vz × airFriction (Def +0x20), Lebensdauer Def +0x44 Schritte, Größe Def +0x3C → +0x40.
    constexpr float kExhaustDt = 1.0f / 32.0f;
    // Menge: feste Teilchenrate, die Stärke wirkt auf die Deckkraft (Farben Def +0x6C…+0x78 liest
    // RGenericParticleSystem__Draw 0x454430 beim Zeichnen, LFSP setzt sie vor jedem Rohr). Bis 11.11c wirkte die Stärke
    // auf die Rate bei voller Deckkraft des Spiels: beim Rennstart (9 Autos, Dampf 0,22) eine dichte Wand.
    constexpr float kExhaustRate = 0.35f;  // Teilchen je Schritt und Rohr (11 je s)
    constexpr int kExhaustMaxParticles = 100; // je Rohr, mal Partikel-Detail / 256
    constexpr float kExhaustDragTime = 0.4f;  // s, Abbremsen des Abgasstrahls (geschätzt)

    struct ExhaustPipe
    {
        unsigned char * emitter = nullptr;
        float strength = 0.0f; // Deckkraft-Faktor auf die Farben des Spiels (1 = wie particle.ini)
        float look = 0.0f;     // 0 trocken/warm … 1 Schnee oder Motorschaden (ExhaustDefine)
        float record[12] = {}; // +0 Lage, +0xC Boden-y, +0x10 Achse x, +0x1C Achse y, +0x28 Tag
    };

    struct ExhaustEmitter
    {
        ExhaustPipe pipe[4];
        bool live = false; // in diesem Bild vom Spiel gefüllt
    };

    std::map<void *, ExhaustEmitter> g_exhaust;
    bool g_exhaustBroken = false;
    std::uint32_t g_exhaustColours[4] = {}; // Original-Farben der Definition VehicleExhaust (ARGB)
    bool g_exhaustColoursSaved = false;
    float g_exhaustLogged = -100.0f;
    float g_exhaustSteamLogged = -1.0f;

    using PartSetFn = void *(__fastcall *)(void *, void *, int);
    using VoidFn = void (*)();
    PartSetFn g_origPartSetUpdate = nullptr;
    PartSetFn g_origPartSetDtor = nullptr;
    VoidFn g_origPartDrawAll = nullptr;
    VoidFn g_origPartTickAll = nullptr;

    void DestroyExhaust(ExhaustEmitter & e)
    {
        for (ExhaustPipe & p : e.pipe)
        {
            if (p.emitter)
            {
                using DtorFn = void *(__fastcall *)(void *, void *, int);
                reinterpret_cast<DtorFn>(**reinterpret_cast<void ***>(p.emitter))(p.emitter, nullptr, 1);
                p.emitter = nullptr;
            }
        }
    }

    // Auspuff hinter der Mitte der Hinterachse: Räder car + 0x7F8 + i * 0xC4, vorwärts car + 0x37C (x, y, z),
    // y = oben. Hinterräder = die zwei mit der kleinsten Lage entlang vorwärts. out = Mitte, side = rechts waagrecht.
    void ExhaustPosition(const unsigned char * car, float * out, float * side)
    {
        const float * pos = reinterpret_cast<const float *>(car + 0x330);
        const float * fwd = reinterpret_cast<const float *>(car + 0x37C);
        const float * wheel[4];
        float along[4];
        for (int i = 0; i < 4; ++i)
        {
            wheel[i] = reinterpret_cast<const float *>(car + 0x7F8 + i * 0xC4);
            along[i] = (wheel[i][0] - pos[0]) * fwd[0] + (wheel[i][1] - pos[1]) * fwd[1] + (wheel[i][2] - pos[2]) * fwd[2];
        }
        int a = 0;
        int b = 1;
        if (along[b] < along[a])
        {
            std::swap(a, b);
        }
        for (int i = 2; i < 4; ++i)
        {
            if (along[i] < along[a])
            {
                b = a;
                a = i;
            }
            else if (along[i] < along[b])
            {
                b = i;
            }
        }
        // Seite aus dem Rechts-Vektor des Autos (car + 0x364), waagrecht: + = rechts. Bis v9v kam sie aus der Differenz
        // der beiden Hinterräder; welches davon minimal weiter hinten liegt, wechselt beim Lenken und Einfedern, und
        // der Rauch sprang dann um 2 x ExhaustSide auf die andere Seite.
        const float * right = reinterpret_cast<const float *>(car + kCarRight);
        side[0] = right[0];
        side[1] = 0.0f;
        side[2] = right[2];
        const float len = std::sqrt(side[0] * side[0] + side[2] * side[2]);
        if (len > 0.01f)
        {
            side[0] /= len;
            side[2] /= len;
        }
        else
        {
            side[0] = side[2] = 0.0f;
        }
        for (int c = 0; c < 3; ++c)
        {
            out[c] = (wheel[a][c] + wheel[b][c]) * 0.5f - fwd[c] * g_exhaustBack;
        }
        out[1] += g_exhaustHeight;
    }

    // Definition VehicleExhaust nach [Damage] setzen, je Rohr vor Takt und Zeichnen (die Definition teilen alle Rohre).
    // look 0..1: trocken und warm (0) verdunstet der Dampf schnell und bleibt klein, Lebensdauer und Endgröße
    // kDryShare von ExhaustLifetime/ExhaustEndSize; Kälte (Schnee) und Motorschaden (1) die vollen Werte.
    // Grund (👤-Bild 2026-12-07, Rechnung): bei 2,5 s lagen je Rohr ~28 Teilchen fast übereinander (Strahl nach 0,6 m
    // abgebremst); je 4 % Deckkraft ergaben zusammen rund 90 %.
    constexpr float kDryShare = 0.5f;
    void ExhaustDefine(unsigned char * def, float look)
    {
        const float share = kDryShare + (1.0f - kDryShare) * std::fmin(1.0f, std::fmax(0.0f, look));
        const int life = std::max(4, static_cast<int>(g_exhaustLifetime * share / kExhaustDt + 0.5f));
        *reinterpret_cast<float *>(def + 0x08) = 0.02f;  // Lage ± x
        *reinterpret_cast<float *>(def + 0x10) = 0.02f;  // Lage ± z
        *reinterpret_cast<float *>(def + 0x0C) = 1.0f;   // Tempo = Achse y (Strahl, im Datensatz)
        *reinterpret_cast<float *>(def + 0x18) = 0.25f;  // ± 25 %
        *reinterpret_cast<float *>(def + 0x14) = 0.08f * g_exhaustSpeed * kExhaustDt; // seitlich ± (👤 2026-12-10: Wolken schmaler, nah am Rohr)
        *reinterpret_cast<float *>(def + 0x1C) = 0.04f * g_exhaustSpeed * kExhaustDt; // senkrecht ±
        *reinterpret_cast<float *>(def + 0x20) = std::exp(-kExhaustDt / kExhaustDragTime);
        *reinterpret_cast<float *>(def + 0x3C) = g_exhaustStartSize;
        *reinterpret_cast<float *>(def + 0x40) = std::fmax(g_exhaustStartSize, g_exhaustEndSize * share);
        *reinterpret_cast<int *>(def + 0x44) = life;
        *reinterpret_cast<int *>(def + 0x4C) = 0; // keine Pause
        // Steigen: am Ende der Lebensdauer ExhaustRise m/s nach oben, gleichmäßig beschleunigt
        const float accel = g_exhaustRise * kExhaustDt / static_cast<float>(life); // m je Schritt²
        *reinterpret_cast<float *>(def + 0x54) = -accel / 0.005f;
        *reinterpret_cast<float *>(def + 0x58) = -0.3f * accel / 0.005f;
    }

    void * __fastcall HookPartSetUpdate(void * set, void *, int enable)
    {
        void * result = g_origPartSetUpdate(set, nullptr, enable);
        lfsp_smoke::AfterSetUpdate(set, enable);
        if (!g_exhaustSmoke || g_exhaustBroken || *reinterpret_cast<int *>(0x6197E0) == 0)
        {
            return result;
        }
        auto * car = *reinterpret_cast<unsigned char **>(static_cast<unsigned char *>(set) + 0x34);
        if (!car)
        {
            return result;
        }
        const float damage = reinterpret_cast<float (__cdecl *)(void *)>(kEngineDamage)(car);
        float cold = 0.0f;
        const float steam = ExhaustSteam(car, &cold);
        const bool smoke = (enable & 0xFF) != 0 && (damage > g_exhaustStart || steam > 0.005f);
        auto it = g_exhaust.find(set);
        if (!smoke && it == g_exhaust.end())
        {
            return result;
        }
        ExhaustEmitter & e = g_exhaust[set];

        float center[3] = {};
        float side[3] = {};
        ExhaustPosition(car, center, side);
        const float * fwd = reinterpret_cast<const float *>(car + kCarFwd);
        float back[3] = { -fwd[0], 0.0f, -fwd[2] };
        const float blen = std::sqrt(back[0] * back[0] + back[2] * back[2]);
        if (blen > 0.01f)
        {
            back[0] /= blen;
            back[2] /= blen;
        }
        // Rohre aus dem Modell (ReadPipes), sonst aus [Damage]. Modell → Welt (doc/AUSPUFF.md §4, R3DObject::Render
        // 0x4432B0): Welt = Lage − oben·[car+0x3AC] − x·rechts + y·oben − z·vor (Modell: x + = links, z + = hinten).
        float spot[4][3] = {};
        int pipes = 0;
        {
            void * model = At<void *>(car, 0x74C);
            const auto mit = model ? g_models.find(model) : g_models.end();
            if (mit != g_models.end() && !mit->second.pipes.empty())
            {
                const auto & mp = mit->second.pipes;
                const float * pos = reinterpret_cast<const float *>(car + 0x330);
                const float * up = reinterpret_cast<const float *>(car + 0x370);
                const float * right = reinterpret_cast<const float *>(car + kCarRight);
                const float half = At<float>(car, 0x3AC);
                for (std::size_t k = 0; k + 2 < mp.size() && pipes < 4; k += 3, ++pipes)
                {
                    for (int c = 0; c < 3; ++c)
                    {
                        spot[pipes][c] = pos[c] - up[c] * half - mp[k] * right[c] + mp[k + 1] * up[c] - mp[k + 2] * fwd[c];
                    }
                }
            }
            else
            {
                pipes = g_exhaustPipes;
                for (int k = 0; k < pipes; ++k)
                {
                    // ein Rohr: ExhaustSide rechts (- = links), zwei Rohre: rechts und links gespiegelt
                    const float s = k == 0 ? g_exhaustSide : -g_exhaustSide;
                    for (int c = 0; c < 3; ++c)
                    {
                        spot[k][c] = center[c] + side[c] * s;
                    }
                }
            }
        }
        const float t = std::fmin(1.0f, std::fmax(0.0f, (damage - g_exhaustStart) / std::fmax(1.0f, g_exhaustFull - g_exhaustStart)));
        const float hurt = damage > g_exhaustStart ? g_exhaustMin + (g_exhaustMax - g_exhaustMin) * t : 0.0f;
        const float strength = hurt + steam;
        const int detail = *reinterpret_cast<int *>(0x6197E0);
        const float vBack = g_exhaustSpeed * kExhaustDt;
        const float vUp = 0.05f * kExhaustDt; // kaum Auftrieb am Rohr, das Steigen kommt mit der Zeit

        for (int k = 0; k < 4; ++k)
        {
            ExhaustPipe & p = e.pipe[k];
            if (k >= pipes)
            {
                if (p.emitter)
                {
                    p.emitter[0x2C] = 0;
                }
                continue;
            }
            for (int c = 0; c < 3; ++c)
            {
                p.record[c] = spot[k][c];
            }
            p.record[3] = p.record[1] - 1.0f;
            p.record[4] = side[0]; // Achse x: rechts (Streuung seitlich)
            p.record[5] = 0.0f;
            p.record[6] = side[2];
            p.record[7] = back[0] * vBack; // Achse y: Tempo je Schritt (nach hinten, kaum nach oben)
            p.record[8] = vUp;
            p.record[9] = back[2] * vBack;
            if (!p.emitter)
            {
                reinterpret_cast<std::uint32_t *>(p.record)[10] = kExhaustTag;
                void * mem = reinterpret_cast<void *(__cdecl *)(unsigned)>(kGameNew)(0x58);
                if (!mem)
                {
                    continue;
                }
                using CtorFn = void *(__fastcall *)(void *, void *, unsigned, void *, int);
                reinterpret_cast<CtorFn>(kEmitterCtor)(mem, nullptr, 0, p.record, 1);
                p.emitter = static_cast<unsigned char *>(mem);
                // Fehlt das System, nimmt RParticleEmitter__Ctor irgendeins; der Schlüssel steht 4 Byte vor der
                // Definition.
                const auto * def = *reinterpret_cast<unsigned char **>(p.emitter + 0x24);
                if (*reinterpret_cast<const std::uint32_t *>(def - 4) != kExhaustTag)
                {
                    Log("Auspuffrauch: System VehicleExhaust nicht geladen, aus");
                    DestroyExhaust(e);
                    g_exhaust.erase(set);
                    g_exhaustBroken = true;
                    return result;
                }
                if (k == 0)
                {
                    Log("Auspuffrauch: Emitter fuer Auto %08X, Motorschaden %.0f, Dampf %.2f",
                        static_cast<unsigned>(reinterpret_cast<std::uintptr_t>(car)), damage, steam);
                }
            }
            auto * def = *reinterpret_cast<unsigned char **>(p.emitter + 0x24);
            if (!g_exhaustColoursSaved)
            {
                std::memcpy(g_exhaustColours, def + 0x6C, sizeof(g_exhaustColours));
                g_exhaustColoursSaved = true;
            }
            p.strength = strength;
            p.look = damage > g_exhaustStart ? 1.0f : cold;
            ExhaustDefine(def, p.look);
            const float dx = p.record[0] - *reinterpret_cast<float *>(0x627EA4);
            const float dy = p.record[1] - *reinterpret_cast<float *>(0x627EA8);
            const float dz = p.record[2] - *reinterpret_cast<float *>(0x627EAC);
            p.emitter[0x2C] = smoke ? 1 : 0;
            *reinterpret_cast<float *>(p.emitter + 0x30) = 0.0f; // senkrechte Streuung
            *reinterpret_cast<float *>(p.emitter + 0x34) = 1.0f;
            *reinterpret_cast<float *>(p.emitter + 0x38) = 0.0f;
            *reinterpret_cast<float *>(p.emitter + 0x40) = kExhaustRate;
            *reinterpret_cast<float *>(p.emitter + 0x44) = 1.0f;
            *reinterpret_cast<int *>(p.emitter + 0x54) = std::max(1, kExhaustMaxParticles * detail / 256);
            *reinterpret_cast<int *>(p.emitter + 0x08) = 100;
            *reinterpret_cast<float *>(p.emitter + 0x10) = dx * dx + dy * dy + dz * dz;
        }
        e.live = true;

        if (car == *reinterpret_cast<unsigned char **>(CarAddr(kCarList)) &&
            (std::fabs(damage - g_exhaustLogged) >= 10.0f || std::fabs(steam - g_exhaustSteamLogged) >= 0.05f))
        {
            g_exhaustLogged = damage;
            g_exhaustSteamLogged = steam;
            // Lage von Rohr 1 und der alten festen Stelle im Auto: rechts, oben, vor gegen car+0x330 (Prüfung 11.11e)
            const float * pos = reinterpret_cast<const float *>(car + 0x330);
            const float * up = reinterpret_cast<const float *>(car + 0x370);
            const float * right = reinterpret_cast<const float *>(car + kCarRight);
            auto local = [&](const float * w, int axis) {
                const float * a = axis == 0 ? right : (axis == 1 ? up : fwd);
                return (w[0] - pos[0]) * a[0] + (w[1] - pos[1]) * a[1] + (w[2] - pos[2]) * a[2];
            };
            Log("Auspuffrauch: Spieler Motorschaden %.0f, Dampf %.2f, Rauch %s %.2f, %d Rohr(e); Rohr 1 rechts %.2f oben %.2f vor %.2f, "
                "alte Stelle Mitte oben %.2f vor %.2f, halbe Hoehe %.2f", damage, steam, smoke ? "an" : "aus", strength, pipes,
                local(spot[0], 0), local(spot[0], 1), local(spot[0], 2), local(center, 1), local(center, 2), At<float>(car, 0x3AC));
        }
        return result;
    }

    void * __fastcall HookPartSetDtor(void * set, void *, int flags)
    {
        lfsp_smoke::Forget(set);
        const auto it = g_exhaust.find(set);
        if (it != g_exhaust.end())
        {
            DestroyExhaust(it->second);
            g_exhaust.erase(it);
        }
        return g_origPartSetDtor(set, nullptr, flags);
    }

    void CallEmitters(int slot)
    {
        for (auto & entry : g_exhaust)
        {
            if (!entry.second.live)
            {
                continue;
            }
            for (ExhaustPipe & p : entry.second.pipe)
            {
                if (p.emitter)
                {
                    ExhaustDefine(*reinterpret_cast<unsigned char **>(p.emitter + 0x24), p.look);
                    if (slot == 1 && g_exhaustColoursSaved)
                    {
                        // Deckkraft dieses Rohrs: Alpha der Spielfarben × Stärke
                        auto * def = *reinterpret_cast<unsigned char **>(p.emitter + 0x24);
                        for (int i = 0; i < 4; ++i)
                        {
                            const std::uint32_t c = g_exhaustColours[i];
                            const float a = static_cast<float>(c >> 24) * p.strength;
                            const std::uint32_t ai = static_cast<std::uint32_t>(std::fmin(255.0f, std::fmax(0.0f, a)) + 0.5f);
                            *reinterpret_cast<std::uint32_t *>(def + 0x6C + 4 * i) = (ai << 24) | (c & 0x00FFFFFFu);
                        }
                    }
                    auto ** vtbl = *reinterpret_cast<void ***>(p.emitter);
                    reinterpret_cast<void (__fastcall *)(void *)>(vtbl[slot])(p.emitter);
                }
            }
        }
    }

    void HookPartDrawAll()
    {
        g_origPartDrawAll();
        CallEmitters(1);
    }

    void HookPartTickAll()
    {
        g_origPartTickAll();
        CallEmitters(2);
        lfsp_smoke::AfterTick();
        for (auto & entry : g_exhaust)
        {
            entry.second.live = false;
        }
    }

    void InstallExhaustSmoke()
    {
        // Dieselben Hooks tragen den Reifenrauch (tyresmoke.cpp).
        if (!g_exhaustSmoke && !lfsp_smoke::Wanted())
        {
            return;
        }
        static const unsigned char kUpdate[] = { 0xA1, 0xE0, 0x97, 0x61, 0x00 };
        static const unsigned char kDtor[]   = { 0x53, 0x56, 0x57, 0x8B, 0xF9 };
        static const unsigned char kDraw[]   = { 0xA1, 0xC0, 0x15, 0x61, 0x00 };
        static const unsigned char kTick[]   = { 0x83, 0xEC, 0x08, 0xA1, 0xC0, 0x15, 0x61, 0x00 };
        // Erst Abbau, Zeichnen und Takt: ohne sie darf kein Emitter entstehen.
        if (InstallHook("Partikel-Satz Abbau", kPartSetDtor, kDtor, sizeof(kDtor), reinterpret_cast<void *>(&HookPartSetDtor),
                        reinterpret_cast<void **>(&g_origPartSetDtor)) &&
            InstallHook("Partikel zeichnen", kPartDrawAll, kDraw, sizeof(kDraw), reinterpret_cast<void *>(&HookPartDrawAll),
                        reinterpret_cast<void **>(&g_origPartDrawAll)) &&
            InstallHook("Partikel Takt", kPartTickAll, kTick, sizeof(kTick), reinterpret_cast<void *>(&HookPartTickAll),
                        reinterpret_cast<void **>(&g_origPartTickAll)))
        {
            InstallHook("Partikel-Satz Auto", kPartSetUpdate, kUpdate, sizeof(kUpdate), reinterpret_cast<void *>(&HookPartSetUpdate),
                        reinterpret_cast<void **>(&g_origPartSetUpdate));
        }
    }
}
