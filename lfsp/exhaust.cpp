// Exhaust smoke on engine damage: own emitters in the particle set of each car.

#include "lfsp_internal.h"

namespace lfsp
{
    // ---- Exhaust smoke on engine damage (doc/knowledge.md) ----
    // Every car has a particle set (R3DCarParticle__Ctor, car + 0x704) with 11 hard-wired emitters
    // (tire smoke, sparks, water, dust). It is filled every frame in R3DCarParticle__Update and put into a set;
    // Car_ParticlesDrawAll draws (vtable +4), Car_ParticlesTickAll moves on (vtable +8) and empties
    // the set. LFSP makes a twelfth emitter per set with the system "VehicleExhaust" from
    // GameData/Render/particle.dat (tag VEXH) and hangs it on the same three places. Engine damage =
    // kEngineDamage(car), 0..300 (power x (1 - damage / 300)). Also exhaust vapour without damage (wish 2026-12-07):
    // light when standing (idle, faded out up to kIdleFade m/s), always in rain, more in snow (cold air, the
    // water in the exhaust condenses). Rain/snow 0..1 from
    // [Wet] (before the cover), else from the sky of the game. The system is light grey (particle.ini color.0..2
    // 0x30AAAAAA/0x648C8C8C/0x696969), so it also fits as vapour. The strengths add up with the damage smoke.
    constexpr std::uintptr_t kPartSetUpdate = 0x43EF80; // thiscall(set, char on), ret 4
    constexpr std::uintptr_t kPartSetDtor   = 0x43EF20; // thiscall(set, flags), ret 4
    constexpr std::uintptr_t kPartDrawAll   = 0x43F6E0;
    constexpr std::uintptr_t kPartTickAll   = 0x43F660;
    constexpr std::uintptr_t kEmitterCtor   = 0x454250; // thiscall(emitter, 0, record, prime), ret 0xC
    constexpr std::uintptr_t kEngineDamage  = 0x4938A0; // cdecl(car) -> float
    constexpr std::uint32_t kExhaustTag     = 0x48584556; // VEXH
    constexpr float kIdleFade = 2.0f;                   // m/s, from here on no idle vapour (estimated)

    // Vapour without damage from weather and standing (strength like ExhaustSmokeMin/Max)
    // cold = coldness 0..1 for the look (rain counts half, snow fully).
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

    // Own control of the system VehicleExhaust (finding 2026-12-07, RGenericParticleSystem__Update 0x454C30,
    // RParticle__Init 0x454860, ctor 0x454250): by its definition the system emits for 10 steps and pauses for 10
    // (def +0x48/+0x4C), the rate (emitter +0x40 = count / lifetime) gave only one particle every ~13 steps at
    // strength 0.1, and it rose by 0.035 m per step (32 per s). So LFSP sets the definition (only used by this
    // smoke) and the rate every frame itself. Particles: position ± def +8/+0x10, speed = axis y (record +0x1C)
    // × (def +0xC ± +0x18) + axis x (+0x10) × ±def +0x14 + emitter +0x30 × ±def +0x1C, per step vy −= weight·0.005,
    // vx/vz × airFriction (def +0x20), lifetime def +0x44 steps, size def +0x3C → +0x40.
    constexpr float kExhaustDt = 1.0f / 32.0f;
    // Amount: fixed particle rate, the strength works on the opacity (the colours def +0x6C…+0x78 are read by
    // RGenericParticleSystem__Draw 0x454430 when drawing, LFSP sets them before every pipe). Until 11.11c the strength
    // worked on the rate at the game's full opacity: at the race start (9 cars, vapour 0.22) a dense wall.
    constexpr float kExhaustRate = 0.35f;  // particles per step and pipe (11 per s)
    constexpr int kExhaustMaxParticles = 100; // per pipe, times particle detail / 256
    constexpr float kExhaustDragTime = 0.4f;  // s, slowing down of the exhaust jet (estimated)

    struct ExhaustPipe
    {
        unsigned char * emitter = nullptr;
        float strength = 0.0f; // opacity factor on the colours of the game (1 = as in particle.ini)
        float look = 0.0f;     // 0 dry/warm … 1 snow, 2 … 3 engine damage (ExhaustDefine)
        float record[12] = {}; // +0 position, +0xC ground y, +0x10 axis x, +0x1C axis y, +0x28 tag
    };

    struct ExhaustEmitter
    {
        ExhaustPipe pipe[4];
        bool live = false; // filled by the game in this frame
    };

    std::map<void *, ExhaustEmitter> g_exhaust;
    bool g_exhaustBroken = false;
    std::uint32_t g_exhaustColours[4] = {}; // original colours of the definition VehicleExhaust (ARGB)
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

    // Exhaust behind the centre of the rear axle: wheels car + 0x7F8 + i * 0xC4, forward car + 0x37C (x, y, z),
    // y = up. Rear wheels = the two with the smallest position along forward. out = centre, side = right, level.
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
        // Side from the right vector of the car (car + 0x364), level: + = right. Until v9v it came from the difference
        // of the two rear wheels; which of them lies minimally further back changes when steering and on the springs,
        // and the smoke then jumped by 2 x ExhaustSide to the other side.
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

    // Set the definition VehicleExhaust by [Damage], per pipe before tick and draw (all pipes share the definition).
    // look 0..1: dry and warm (0) the vapour evaporates fast and stays small, lifetime and end size
    // kDryShare of ExhaustLifetime/ExhaustEndSize; cold (snow) the full values (1), a damaged engine more: 2 … 3 with the
    // damage, thicker and longer clouds that are seen from behind the car while driving.
    // Reason (👤 picture 2026-12-07, calculation): at 2.5 s ~28 particles per pipe lay almost on top of each other (jet
    // slowed down after 0.6 m); at 4 % opacity each they gave about 90 % together.
    constexpr float kDryShare = 0.5f;
    void ExhaustDefine(unsigned char * def, float look)
    {
        const float share = kDryShare + (1.0f - kDryShare) * std::fmin(3.0f, std::fmax(0.0f, look));
        const int life = std::max(4, static_cast<int>(g_exhaustLifetime * share / kExhaustDt + 0.5f));
        *reinterpret_cast<float *>(def + 0x08) = 0.02f;  // position ± x
        *reinterpret_cast<float *>(def + 0x10) = 0.02f;  // position ± z
        *reinterpret_cast<float *>(def + 0x0C) = 1.0f;   // speed = axis y (jet, in the record)
        *reinterpret_cast<float *>(def + 0x18) = 0.25f;  // ± 25 %
        *reinterpret_cast<float *>(def + 0x14) = 0.08f * g_exhaustSpeed * kExhaustDt; // sideways ± (👤 2026-12-10: narrower clouds, close to the pipe)
        *reinterpret_cast<float *>(def + 0x1C) = 0.04f * g_exhaustSpeed * kExhaustDt; // vertical ±
        *reinterpret_cast<float *>(def + 0x20) = std::exp(-kExhaustDt / kExhaustDragTime);
        *reinterpret_cast<float *>(def + 0x3C) = g_exhaustStartSize;
        *reinterpret_cast<float *>(def + 0x40) = std::fmax(g_exhaustStartSize, g_exhaustEndSize * share);
        *reinterpret_cast<int *>(def + 0x44) = life;
        *reinterpret_cast<int *>(def + 0x4C) = 0; // no pause
        // Rising: at the end of the lifetime ExhaustRise m/s upwards, evenly accelerated
        const float accel = g_exhaustRise * kExhaustDt / static_cast<float>(life); // m per step²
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
        // Pipes from the model (ReadPipes), else from [Damage]. Model → world (doc/AUSPUFF.md §4, R3DObject::Render
        // 0x4432B0): world = position − up·[car+0x3AC] − x·right + y·up − z·forward (model: x + = left, z + = back).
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
                    // one pipe: ExhaustSide right (- = left), two pipes: right and left mirrored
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
        // Smoke of a damaged engine: up to three times as many puffs at speed, else they lie metres apart.
        const float * vel = reinterpret_cast<const float *>(car + kCarVel);
        const float rate = kExhaustRate * (hurt > 0.0f ? 1.0f + std::fmin(2.0f, std::sqrt(vel[0] * vel[0] + vel[2] * vel[2]) / 15.0f) : 1.0f);
        const float vBack = g_exhaustSpeed * kExhaustDt;
        const float vUp = 0.05f * kExhaustDt; // hardly any lift at the pipe, the rising comes with time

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
            p.record[4] = side[0]; // axis x: right (sideways spread)
            p.record[5] = 0.0f;
            p.record[6] = side[2];
            p.record[7] = back[0] * vBack; // axis y: speed per step (backwards, hardly upwards)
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
                // If the system is missing, RParticleEmitter__Ctor takes any one; the key is 4 bytes before the
                // definition.
                const auto * def = *reinterpret_cast<unsigned char **>(p.emitter + 0x24);
                if (*reinterpret_cast<const std::uint32_t *>(def - 4) != kExhaustTag)
                {
                    Log("Exhaust smoke: system VehicleExhaust not loaded, off");
                    DestroyExhaust(e);
                    g_exhaust.erase(set);
                    g_exhaustBroken = true;
                    return result;
                }
                if (k == 0)
                {
                    Log("Exhaust smoke: emitter for car %08X, engine damage %.0f, vapour %.2f",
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
            p.look = damage > g_exhaustStart ? 2.0f + t : cold;
            ExhaustDefine(def, p.look);
            const float dx = p.record[0] - *reinterpret_cast<float *>(0x627EA4);
            const float dy = p.record[1] - *reinterpret_cast<float *>(0x627EA8);
            const float dz = p.record[2] - *reinterpret_cast<float *>(0x627EAC);
            p.emitter[0x2C] = smoke ? 1 : 0;
            *reinterpret_cast<float *>(p.emitter + 0x30) = 0.0f; // vertical spread
            *reinterpret_cast<float *>(p.emitter + 0x34) = 1.0f;
            *reinterpret_cast<float *>(p.emitter + 0x38) = 0.0f;
            *reinterpret_cast<float *>(p.emitter + 0x40) = rate;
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
            // Position of pipe 1 and of the old fixed place in the car: right, up, forward against car+0x330 (check 11.11e)
            const float * pos = reinterpret_cast<const float *>(car + 0x330);
            const float * up = reinterpret_cast<const float *>(car + 0x370);
            const float * right = reinterpret_cast<const float *>(car + kCarRight);
            auto local = [&](const float * w, int axis) {
                const float * a = axis == 0 ? right : (axis == 1 ? up : fwd);
                return (w[0] - pos[0]) * a[0] + (w[1] - pos[1]) * a[1] + (w[2] - pos[2]) * a[2];
            };
            Log("Exhaust smoke: player engine damage %.0f, vapour %.2f, smoke %s %.2f, %d pipe(s); pipe 1 right %.2f up %.2f forward %.2f, "
                "old place centre up %.2f forward %.2f, half height %.2f", damage, steam, smoke ? "on" : "off", strength, pipes,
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
                        // opacity of this pipe: alpha of the game colours × strength; burning oil is darker than steam
                        const float tone = 1.0f - 0.45f * std::fmin(1.0f, std::fmax(0.0f, p.look - 2.0f) + (p.look > 1.5f ? 0.3f : 0.0f));
                        const auto dim = [tone](std::uint32_t colour, int shift) {
                            return static_cast<std::uint32_t>(static_cast<float>(colour >> shift & 0xFF) * tone + 0.5f) << shift;
                        };
                        auto * def = *reinterpret_cast<unsigned char **>(p.emitter + 0x24);
                        for (int i = 0; i < 4; ++i)
                        {
                            const std::uint32_t c = g_exhaustColours[i];
                            const float a = static_cast<float>(c >> 24) * p.strength;
                            const std::uint32_t ai = static_cast<std::uint32_t>(std::fmin(255.0f, std::fmax(0.0f, a)) + 0.5f);
                            *reinterpret_cast<std::uint32_t *>(def + 0x6C + 4 * i) = (ai << 24) | dim(c, 16) | dim(c, 8) | dim(c, 0);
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

    // R3DCar::Reset (0x4383C0) leaves out the particles of the car the camera sits in (camera type 0 and 1): no smoke in the
    // mirror or behind the car, a cloud in the air vanishes at the switch and comes back later as it was, the tires do not get
    // hot. With 0x100 the game reads "off" for all of its particles (it looks at the low byte) but moves and draws the
    // living ones on, and the tire smoke knows that it goes on (AfterSetUpdate).
    constexpr std::uintptr_t kCarViewCheck = 0x4383FD; // mov ax, [camera type]; esi = car model
    constexpr std::uintptr_t kCarParticlesOn = 0x43840E;
    constexpr std::uintptr_t kCarParticlesEnd = 0x43841B;

    int __cdecl CockpitSmokeOn()
    {
        return lfsp_smoke::InCockpit() ? 1 : 0;
    }

    __declspec(naked) void CarParticlesInside()
    {
        __asm
        {
            mov eax, 0x627F3C
            cmp word ptr [eax], 1
            jbe inside
            mov eax, kCarParticlesOn
            jmp eax
        inside:
            call CockpitSmokeOn
            test eax, eax
            jz done
            mov ecx, [esi + 0x704]
            push 0x100
            mov eax, kPartSetUpdate
            call eax
        done:
            mov eax, kCarParticlesEnd
            jmp eax
        }
    }

    void InstallExhaustSmoke()
    {
        // The same hooks carry the tire smoke (tiresmoke.cpp).
        if (!g_exhaustSmoke && !lfsp_smoke::Wanted())
        {
            return;
        }
        static const unsigned char kUpdate[] = { 0xA1, 0xE0, 0x97, 0x61, 0x00 };
        static const unsigned char kDtor[]   = { 0x53, 0x56, 0x57, 0x8B, 0xF9 };
        static const unsigned char kDraw[]   = { 0xA1, 0xC0, 0x15, 0x61, 0x00 };
        static const unsigned char kTick[]   = { 0x83, 0xEC, 0x08, 0xA1, 0xC0, 0x15, 0x61, 0x00 };
        // Teardown, draw and tick first: without them no emitter may be made.
        if (InstallHook("particle set teardown", kPartSetDtor, kDtor, sizeof(kDtor), reinterpret_cast<void *>(&HookPartSetDtor),
                        reinterpret_cast<void **>(&g_origPartSetDtor)) &&
            InstallHook("particles draw", kPartDrawAll, kDraw, sizeof(kDraw), reinterpret_cast<void *>(&HookPartDrawAll),
                        reinterpret_cast<void **>(&g_origPartDrawAll)) &&
            InstallHook("particles tick", kPartTickAll, kTick, sizeof(kTick), reinterpret_cast<void *>(&HookPartTickAll),
                        reinterpret_cast<void **>(&g_origPartTickAll)))
        {
            InstallHook("particle set car", kPartSetUpdate, kUpdate, sizeof(kUpdate), reinterpret_cast<void *>(&HookPartSetUpdate),
                        reinterpret_cast<void **>(&g_origPartSetUpdate));
            static const unsigned char kView[] = { 0x66, 0xA1, 0x3C, 0x7F, 0x62, 0x00 };
            if (lfsp_smoke::Wanted())
            {
                PatchJump("tire smoke in the cockpit view", kCarViewCheck, kView, sizeof(kView), reinterpret_cast<void *>(&CarParticlesInside));
            }
        }
    }
}
