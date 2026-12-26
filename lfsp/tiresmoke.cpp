// tiresmoke.cpp – tire smoke with tire heat, airflow, lift and wind ([TireSmoke] in lfsp.ini).
//
// The game (R3DCarParticle::Update 0x43EF80) switches the smoke per wheel hard on as soon as the slide strength of the
// wheel (wheel block +0xB8, 0…1) reaches 0.5, on a firm surface (0x5CD964[surface] = 1) and without rain. The particles
// start with a part of the car speed, are slowed level per step by airFriction, rise with a fixed acceleration
// without a limit and live 12 or 26 steps (0.4 or 0.8 s; systems SMFT/SMRT in carpart.dat).
//
// Here, after the game (hooks in lfsp.cpp on update and tick of the particle sets):
//  - Amount: every wheel has a surface temperature in °C (start 20). It rises with the friction power per kg (W/kg =
//    tire force in m/s² times sliding speed in m/s). Cooling with the time constant CoolTime for a standing car,
//    else faster by the factor 1 + 0.6·(u / 10 m/s)^0.8 + 0.4·(v / 10 m/s)^0.8: u = rim speed of the wheel
//    (contact with the cool road at every turn, 0 for a locked wheel), v = speed of the car (airflow, also for a
//    locked wheel). Exponent 0.8 as for forced turbulent convection (Nu ~ Re^0.8), shares 0.6/0.4 estimated
//    (contact with the road carries far more heat than air). Smoke between
//    SmokeTemp and FullTemp (rubber vaporises from about 200 °C), only while power is applied. While the amount is small,
//    fewer puffs come and each starts older (kThinStart): larger and thinner, so that a short slide leaves a haze and no
//    string of dense dots. Ramp: the amount follows this target in two stages with RampTime / 2 each
//    (rising) or 0.15 s each (falling), so it starts softly: with one stage a locked wheel (hot at once) smoked
//    with a quarter of the full amount after half a second. Without a ramp it jumped from 0 to 1 in under 1 s with warm tires (log 2026-12-06); in the
//    burnout model (GTA V) the smoke is thin after ~0.5 s, medium after ~1 s and full after ~2 s.
//    Locked wheel: it does not roll (no cooling by turning) and the heat stays in the contact patch instead of
//    spreading over the circumference: heating x kLockHeat (circumference ~1.9 m to contact length ~0.15 m would be
//    ~13, estimated 8). Core: the surface cools towards the core temperature of the tire, not the air. The core warms
//    slowly from the surface (60 s) and by flexing when rolling (+0.1 °C/s at 30 m/s) and cools to the air with 300 s
//    (20 °C); tires driven warm so sit at about 50 °C and smoke earlier. All three times estimated. Wetness and snow cover ([Wet]) damp it, without [Wet] the rain lock of the game applies.
//    The slide strength of the game (wheel block +0xB8) is no good for this: at the rear it is (3·B8 + (C − L')·12)/4
//    and when spinning without traction control at once 1 (Sim_WheelFrictionCircle 0x4A1DC0), so already full just
//    above the grip limit, no matter how fast the sliding is.
//    Sliding speed per wheel from the game (Sim_DriveStep 0x49F160, Sim_WheelForces 0x4A20D0, Sim_EngineStep
//    0x49E440): sideways −holding force(+0x9C)/16 (with the yaw part, at the front turned into wheel axes), lengthwise
//    for a locked wheel (+0xBC) the whole long speed, when spinning under throttle the speed that the engine rpm
//    (+0xDB4) gives in the gear (+0xD82) (rpm / ratios[gear], carSpecs +0x60, rpm per m/s), minus the long speed (+0xD60).
//    Force = tire force sideways/lengthwise (+0x90/+0x98, m/s²).
//  - Movement per particle (Ornstein-Uhlenbeck around a target speed): v → target + (v − target)·e^(−dt/DragTime)
//    + random with the spread Turbulence. Target = wind level, lift Rise·(1 − e^(−t/RiseDelay))·e^(−t/RiseTime)
//    vertical: first flat on the ground, then the warm smoke rises, mixes and cools. Start: Wake x
//    car speed (wake behind the car).
//  - New particles lie at random on the way of the wheel since the last step and spread over the tire width.
//    Without this they appear 32 times per second at the same point (lumps at speed).
//  - Spinning wheel (model: burnout video from GTA V, 2026-11-29): the tread runs backwards at the contact patch with the
//    slip and throws the smoke flat on the ground (Throw x slip, at most 6 m/s, slowed down after DragTime).
//    A share Wrap of the particles appears on the tread at the back and on top (up to ~115° from the
//    contact patch, radius kWheelRadius estimated): the turning tire carries the smoke into the wheel arch.
//    Drift under throttle: the game has no wheel speed, the engine rpm follows the long speed (re/05 §3.1), the log
//    shows long slip 0 there at the rear. A real rear wheel spins in a drift under throttle; as an estimate a slip as
//    large as the side sliding then applies (kDriftSpin), only for throw and tread, not for the heat.
//    Model drift video (BMW M5, 2026-12-06): at low speed and without wind a dense cloud right behind the wheel.
//  - Fast drift (race track video, 2026-12-06): the smoke appears as a narrow jet low at the contact patch at the
//    outer rear, not in the wheel arch, and stays as a continuous band on the driving line. So (1) the tread
//    (Wrap) only at low speed, linear down to 0 at kWrapFade m/s (the airflow tears the smoke off the tire before,
//    estimated), and (2) more particles at speed: at most kGap x StartSize gap on the way of the wheel, else at
//    20 m/s and 20/s a gap of 1 m at a start size of 0.3 m (string of beads instead of a band).
//  - Life: a thin haze is gone after Lifetime, a dense cloud lives up to LifetimeDense (it mixes with clean air only from
//    outside). The definition holds the longer one, with few particles around the wheel they age faster. Close to the
//    most particles they age faster as well: the game starts no new ones at the limit, that tore holes into the band.
//    The last tenth of the life is left out: hardly visible, but the largest sprites (a quarter of the area to fill).
//  - Look through the shared definition of the systems: lifetime, size, opacity; braking and rising of the
//    game off (airFriction 1, weight 0), the movement comes from here.
//
// Tick: Game_SimStep 0x414FF0 calls Car_UpdateAll and Car_ParticlesTickAll only in odd steps, so at 32 Hz
// with the 64 Hz game tick. [TireSmoke] Log = 1 also writes the measured ticks per second into the log.
#include <windows.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <type_traits>

#include "lfsp_addr.h"
#include "lfsp_api.h"
#include "lfsp_ini.h"

namespace lfsp_weather
{
    bool WeatherState(float * out8);
    bool RoofAbove(const float * pos);
}

namespace lfsp_smoke
{
    using LogFn = void (*)(const char *, ...);
    void Configure(const char * ini, LogFn log, bool reload);
    bool Wanted();
    bool InCockpit();
    void AfterSetUpdate(void * set, int enable);
    void AfterTick();
    void Forget(void * set);
    void ToggleInfo();
}

namespace
{
    using namespace lfsp_addr;
    // ---- Addresses (Porsche.exe v3.5) ----
    constexpr std::uintptr_t kDetail      = 0x6197E0; // int particle detail 0…256 (0 = no particles)
    constexpr std::uintptr_t kSmokeTable  = 0x5CD964; // int[16] per surface: 1 = firm (smoke when dry)
    constexpr std::uintptr_t kCameraPos   = 0x627EA4; // camera 0, position
    constexpr std::uint32_t kTagFront     = 0x54464D53; // SMFT
    constexpr std::uint32_t kTagRear      = 0x54524D53; // SMRT

    // Particle set (R3DCarParticle): +4 records (0x30 bytes each: position, ground y, axes, tag), +8…+0x14 the four
    // smoke emitters (wheel 0…3), +0x34 car. Car: +0x330 position, +0x33C speed (m/s), +0x364/+0x37C right/forward,
    // wheel block i at +0x7B8 + i·0xC4 with +0x40 wheel point, +0x8C surface, +0xB8 slide strength.
    // Emitter (RGenericParticleSystem): +0x08 100, +0x10 distance² to the camera, +0x20 first particle, +0x24 definition,
    // +0x2C on, +0x40 rate per step, +0x44 strength, +0x50 count, +0x54 most.
    // Definition (tag 4 bytes before it): +4 count, +8…+0x1C start spread/speed, +0x20 airFriction, +0x3C/+0x40 size
    // start/end, +0x44 lifetime (steps), +0x54/+0x58 weight/randweight, +0x6C…+0x78 colours ARGB.
    // Particle: +0 next, +4 position, +0x14 speed (per step), +0x20 age (steps).
    constexpr std::size_t kDefSize = 0x7C;
    constexpr float kDt = 1.0f / 32.0f;
    constexpr float kWheelRadius = 0.32f; // m, estimated (996: 255/40 R17 ≈ 0.32 m)
    constexpr float kWrapFade = 15.0f;    // m/s, from here on no smoke on the tread (estimated)
    constexpr float kGap = 1.5f;          // largest gap between two new particles, in StartSize
    constexpr float kThinStart = 0.33f;   // share of its life a particle skips when the wheel only begins to smoke
    constexpr float kLastShare = 0.9f;    // of its life, then a particle ends
    constexpr float kThinCount = 15.0f;   // particles of a wheel up to which they live for Lifetime
    constexpr float kDenseCount = 60.0f;  // from here on for LifetimeDense

    lfsp_smoke::LogFn Log = nullptr;

    struct Config
    {
        bool on = false;
        bool log = false;
        bool cockpit = true;        // own smoke also while the camera is inside the car
        float rate = 20.0f;         // particles per second and wheel at full smoke
        int maxParticles = 250;     // per wheel
        float lifetime = 4.0f;      // s, thin smoke
        float lifetimeDense = 8.0f; // s, a dense cloud
        float fullPower = 30.0f;    // W/kg friction power for the full amount of smoke
        float heatTime = 1.3f;      // s that 150 W/kg (burnout) need for +180 °C (without cooling)
        float coolTime = 6.0f;      // s time constant of the cooling for a standing wheel
        float smokeTemp = 165.0f;   // °C start of smoke
        float fullTemp = 240.0f;    // °C full smoke
        std::uint32_t colour = 0xE0E0E0u;
        float startSize = 0.3f;
        float endSize = 3.0f;
        float opacity = 0.15f;
        float nearDistance = 4.0f;  // m: closer to the camera particles fade faster
        float nearLife = 0.5f;      // s life left right at the camera
        float height = 0.15f;       // m above the wheel point
        float tireWidth = 0.25f;    // m
        float wake = 0.2f;          // share of the car speed at the start
        float dragTime = 0.35f;     // s
        float rise = 0.6f;          // m/s
        float riseTime = 2.0f;      // s
        float turbulence = 0.4f;    // m/s
        float riseDelay = 0.8f;     // s until the lift works (before that flat on the ground)
        float rampTime = 2.0f;      // s ramp of the smoke amount
        float throwShare = 0.25f;   // share of the slip with which a spinning wheel throws the smoke backwards
        float wrap = 0.35f;         // share of the particles on the tread (spinning wheel)
        float windSpeed = 0.0f;     // m/s
        float windDirection = 35.0f; // degrees, direction the wind blows to (0 = +z, 90 = +x)
    };
    Config g_cfg;
    bool g_wanted = false; // on at the start: hooks set
    LfspSmokeInfoData g_info = {}; // player car for the panel
    unsigned g_infoTick = 0;
    bool g_infoValid = false;
    bool g_infoShown = false;

    struct Wheel
    {
        float vel[3] = {};   // world, m/s (car)
        float heat = 20.0f; // °C surface
        float core = 20.0f; // °C core
        float coolTau = 6.0f; // s, last
        float lead = 0.0f;    // first stage of the ramp
        float produce = 0.0f; // amount after the ramp (0…1), the rate comes from it
        float target = 0.0f;  // amount from heat and power (0…1)
        float power = 0.0f;  // W/kg
        float slideQ = 0.0f; // m/s sideways
        float slideL = 0.0f; // m/s lengthwise
        float throwSpeed = 0.0f; // m/s backwards (spinning wheel), else 0
        float backDir = -1.0f;   // back = backDir · forward (reverse gear +1)
        float where[3] = {}; // output in this step
    };

    struct SetState
    {
        void * car = nullptr;
        unsigned lastTick = 0;
        bool stepped = false;
        bool live = false;
        float roof = 0.0f; // 0 open … 1 below a roof (tunnel, bridge), softened
        Wheel wheel[4];
    };

    std::map<void *, SetState> g_sets;
    std::map<unsigned char *, std::array<unsigned char, kDefSize>> g_defs; // original per definition (from the tag)
    unsigned g_tick = 0;
    unsigned g_rand = 0x2545F491u;
    DWORD g_logTime = 0;
    unsigned g_logTicks = 0;

    float Rand01()
    {
        g_rand = g_rand * 1664525u + 1013904223u;
        return static_cast<float>(g_rand >> 8) * (1.0f / 16777216.0f);
    }

    float RandSym() // uniform, variance 1
    {
        return (Rand01() * 2.0f - 1.0f) * 1.7320508f;
    }

    template <typename T>
    T & At(void * base, std::size_t offset)
    {
        return *reinterpret_cast<T *>(static_cast<unsigned char *>(base) + offset);
    }

    float ReadF(const char * ini, const char * key, const char * fallback, float lo, float hi)
    {
        char text[32] = {};
        lfsp_ini::String("TireSmoke", key, fallback, text, sizeof(text), ini);
        return std::fmax(lo, std::fmin(static_cast<float>(std::atof(text)), hi));
    }

    bool IsSmokeDef(const unsigned char * def)
    {
        const std::uint32_t tag = *reinterpret_cast<const std::uint32_t *>(def - 4);
        return tag == kTagFront || tag == kTagRear;
    }

    void ApplyDef(unsigned char * def)
    {
        if (g_defs.find(def) == g_defs.end())
        {
            std::memcpy(g_defs[def].data(), def - 4, kDefSize); // original for RestoreAll
        }
        At<int>(def, 0x04) = g_cfg.maxParticles;
        for (std::size_t off = 0x08; off <= 0x1C; off += 4)
        {
            At<float>(def, off) = 0.0f; // start spread and speed: come from here
        }
        At<float>(def, 0x20) = 1.0f; // no level braking by the game
        At<float>(def, 0x3C) = g_cfg.startSize;
        At<float>(def, 0x40) = g_cfg.endSize;
        At<int>(def, 0x44) = std::max(2, static_cast<int>(g_cfg.lifetimeDense / kDt + 0.5f));
        At<float>(def, 0x54) = 0.0f; // no rising by the game
        At<float>(def, 0x58) = 0.0f;
        // Four colour steps over the lifetime (byte +0x32, RGenericParticleSystem__Draw 0x454430 spreads them
        // evenly): dense at the tire, then fade out softly while the particle grows.
        At<unsigned char>(def, 0x32) = 4;
        // (the same smoke spread over a larger puff covers less).
        const float alpha[4] = { g_cfg.opacity, g_cfg.opacity * 0.42f, g_cfg.opacity * 0.16f, 0.0f };
        for (int s = 0; s < 4; ++s)
        {
            // Neutral colour from [TireSmoke] Colour (the game had blue grey 797C8A and steps with a violet tint).
            const std::uint32_t a = static_cast<std::uint32_t>(std::fmin(1.0f, std::fmax(0.0f, alpha[s])) * 255.0f + 0.5f);
            At<std::uint32_t>(def, 0x6C + 4 * s) = (a << 24) | (g_cfg.colour & 0x00FFFFFFu);
        }
    }

    void RestoreAll()
    {
        const int detail = *reinterpret_cast<const int *>(kDetail);
        for (auto & entry : g_defs)
        {
            std::memcpy(entry.first - 4, entry.second.data(), kDefSize);
        }
        for (auto & entry : g_sets)
        {
            for (int i = 0; i < 4; ++i)
            {
                auto * emitter = At<unsigned char *>(entry.first, 8 + 4 * i);
                if (!emitter)
                {
                    continue;
                }
                const auto * def = At<unsigned char *>(emitter, 0x24);
                const int num = At<int>(const_cast<unsigned char *>(def), 0x04);
                const int life = std::max(1, At<int>(const_cast<unsigned char *>(def), 0x44));
                At<float>(emitter, 0x40) = static_cast<float>(num) / static_cast<float>(life);
                At<unsigned>(emitter, 0x54) = static_cast<unsigned>(num * detail) >> 8;
            }
        }
        g_defs.clear();
        g_sets.clear();
    }

    float Smoothstep(float a, float b, float x)
    {
        const float t = std::fmin(1.0f, std::fmax(0.0f, (x - a) / (b - a)));
        return t * t * (3.0f - 2.0f * t);
    }

    // Dryness of the road 0…1: with [Wet] from wetness and snow cover, else the rain lock of the game.
    float Dryness()
    {
        float state[8] = {};
        if (lfsp_weather::WeatherState(state))
        {
            const float wet = std::fmin(1.0f, std::fmax(0.0f, state[2]));
            const float snow = std::fmin(1.0f, std::fmax(0.0f, state[3]));
            return (1.0f - wet) * (1.0f - wet) * (1.0f - snow);
        }
        void * sky = reinterpret_cast<void *(__cdecl *)()>(kSkyCurrent)();
        if (!sky)
        {
            return 1.0f;
        }
        const float rain = reinterpret_cast<float (__fastcall *)(void *)>(kSkyRain)(sky);
        return rain > 0.1f ? 0.0f : 1.0f;
    }
}

void lfsp_smoke::Configure(const char * ini, LogFn log, bool reload)
{
    Log = log;
    Config c;
    c.on = lfsp_ini::Int("TireSmoke", "Enabled", 1, ini) != 0;
    c.log = lfsp_ini::Int("TireSmoke", "Log", 0, ini) != 0;
    c.cockpit = lfsp_ini::Int("TireSmoke", "Cockpit", 1, ini) != 0;
    c.rate = ReadF(ini, "Rate", "20", 1.0f, 120.0f);
    c.maxParticles = std::clamp(static_cast<int>(lfsp_ini::Int("TireSmoke", "MaxParticles", 250, ini)), 8, 600);
    c.lifetime = ReadF(ini, "Lifetime", "4", 0.5f, 20.0f);
    c.lifetimeDense = std::fmax(c.lifetime, ReadF(ini, "LifetimeDense", "8", 0.5f, 20.0f));
    c.fullPower = ReadF(ini, "FullPower", "30", 1.0f, 500.0f);
    c.heatTime = ReadF(ini, "HeatTime", "1.3", 0.1f, 30.0f);
    c.coolTime = ReadF(ini, "CoolTime", "6", 0.2f, 60.0f);
    c.smokeTemp = ReadF(ini, "SmokeTemp", "165", 30.0f, 400.0f);
    c.fullTemp = std::fmax(c.smokeTemp + 5.0f, ReadF(ini, "FullTemp", "240", 35.0f, 450.0f));
    {
        char text[32] = {};
        lfsp_ini::String("TireSmoke", "Colour", "E0E0E0", text, sizeof(text), ini);
        c.colour = static_cast<std::uint32_t>(std::strtoul(text, nullptr, 16)) & 0x00FFFFFFu;
    }
    c.startSize = ReadF(ini, "StartSize", "0.3", 0.05f, 10.0f);
    c.endSize = ReadF(ini, "EndSize", "3", 0.05f, 20.0f);
    c.opacity = ReadF(ini, "Opacity", "0.15", 0.0f, 1.0f);
    c.nearDistance = ReadF(ini, "NearDistance", "4", 0.0f, 20.0f);
    c.nearLife = ReadF(ini, "NearLife", "0.5", 0.05f, 10.0f);
    c.height = ReadF(ini, "Height", "0.15", -0.5f, 1.5f);
    c.tireWidth = ReadF(ini, "TireWidth", "0.25", 0.0f, 1.0f);
    c.wake = ReadF(ini, "Wake", "0.2", 0.0f, 1.0f);
    c.dragTime = ReadF(ini, "DragTime", "0.35", 0.05f, 10.0f);
    c.rise = ReadF(ini, "Rise", "0.6", -2.0f, 5.0f);
    c.riseTime = ReadF(ini, "RiseTime", "2", 0.1f, 30.0f);
    c.turbulence = ReadF(ini, "Turbulence", "0.4", 0.0f, 5.0f);
    c.riseDelay = ReadF(ini, "RiseDelay", "0.8", 0.0f, 10.0f);
    c.rampTime = ReadF(ini, "RampTime", "2", 0.0f, 10.0f);
    c.throwShare = ReadF(ini, "Throw", "0.25", 0.0f, 1.0f);
    c.wrap = ReadF(ini, "Wrap", "0.35", 0.0f, 1.0f);
    c.windSpeed = ReadF(ini, "WindSpeed", "0", 0.0f, 30.0f);
    c.windDirection = ReadF(ini, "WindDirection", "35", -360.0f, 360.0f);
    if (!reload)
    {
        g_wanted = c.on;
    }
    else if (c.on && !g_wanted && Log)
    {
        Log("Tire smoke: Enabled = 1 only applies after a restart (hooks)");
    }
    const bool was = g_cfg.on;
    g_cfg = c;
    g_cfg.on = c.on && g_wanted;
    if (was && !g_cfg.on)
    {
        RestoreAll(); // game values back
    }
    else if (g_cfg.on)
    {
        for (auto & entry : g_defs)
        {
            ApplyDef(entry.first);
        }
    }
    if (Log)
    {
        Log("Tire smoke: %s, %.0f/s, max %d per wheel, %.1f s, full from %.0f W/kg, heat %.2f s, cool %.1f s, smoke %.0f-%.0f C, colour %06X, size "
            "%.2f-%.2f, opacity %.2f, wake %.2f, drag %.2f s, lift %.2f m/s (after %.1f s, %.1f s), turbulence %.2f m/s, wind "
            "%.1f m/s %.0f degrees, camera near %.1f m (%.2f s), throw %.2f, tread %.2f, ramp %.1f s",
            g_cfg.on ? "on" : "off", g_cfg.rate, g_cfg.maxParticles, g_cfg.lifetime, g_cfg.fullPower, g_cfg.heatTime,
            g_cfg.coolTime, g_cfg.smokeTemp, g_cfg.fullTemp, static_cast<unsigned>(g_cfg.colour), g_cfg.startSize, g_cfg.endSize, g_cfg.opacity, g_cfg.wake, g_cfg.dragTime, g_cfg.rise,
            g_cfg.riseDelay, g_cfg.riseTime, g_cfg.turbulence, g_cfg.windSpeed, g_cfg.windDirection, g_cfg.nearDistance,
            g_cfg.nearLife, g_cfg.throwShare, g_cfg.wrap, g_cfg.rampTime);
    }
}

// Smoke of the own car while the camera is inside it, see CarParticlesInside in exhaust.cpp.
bool lfsp_smoke::InCockpit()
{
    return g_cfg.on && g_cfg.cockpit;
}

bool lfsp_smoke::Wanted()
{
    return g_wanted;
}

void lfsp_smoke::ToggleInfo()
{
    g_infoShown = !g_infoShown;
    if (Log)
    {
        Log("Tire smoke: panel %s", g_infoShown ? "on" : "off");
    }
}

// Export for dx11z: values of the player car while the panel is on and the car is driving (value younger than 1 s).
extern "C" __declspec(dllexport) int LfspSmokeInfo(LfspSmokeInfoData * out)
{
    if (!out || !g_infoShown || !g_cfg.on || !g_infoValid || g_tick - g_infoTick > 32)
    {
        return 0;
    }
    *out = g_info;
    return 1;
}
static_assert(std::is_same_v<decltype(&LfspSmokeInfo), LfspSmokeInfoFn>);

void lfsp_smoke::Forget(void * set)
{
    g_sets.erase(set);
}

void lfsp_smoke::AfterSetUpdate(void * set, int enable)
{
    const int detail = *reinterpret_cast<const int *>(kDetail);
    if (!g_cfg.on || detail == 0 || !set)
    {
        return;
    }
    auto * car = At<unsigned char *>(set, 0x34);
    if (!car)
    {
        return;
    }
    SetState & s = g_sets[set];
    s.car = car;
    s.live = true;
    // Several calls in the same tick (the log showed the wheel speed as 0 and real in turns): heat only once per tick.
    const bool step = !s.stepped || s.lastTick != g_tick;
    s.stepped = true;
    s.lastTick = g_tick;

    // The wetness is one value for the whole track, but below a roof no rain falls: the road is dry there.
    constexpr float kRoofTime = 0.5f; // s from wet to dry at the entrance
    float dry = Dryness();
    if (step)
    {
        const float * at = reinterpret_cast<const float *>(car + 0x330);
        const float above[3] = { at[0], at[1] + 1.0f, at[2] };
        const float target = dry < 0.99f && lfsp_weather::RoofAbove(above) ? 1.0f : 0.0f;
        s.roof += std::fmax(-kDt / kRoofTime, std::fmin(target - s.roof, kDt / kRoofTime));
    }
    dry += (1.0f - dry) * s.roof;
    const float * cam = reinterpret_cast<const float *>(kCameraPos);
    const auto * smokeTable = reinterpret_cast<const int *>(kSmokeTable);
    const unsigned maxCount = std::max(1u, static_cast<unsigned>(g_cfg.maxParticles * detail) >> 8);
    const auto * specs = At<unsigned char *>(car, 0x760);
    const int gear = static_cast<signed char>(At<unsigned char>(car, 0xD82));
    const float rpm = At<float>(car, 0xDB4);
    const float along = At<float>(car, 0xD60); // long speed of the car, m/s
    float engineSpeed = 0.0f; // speed that engine and gear give the driven wheel
    if (specs && gear >= 2 && gear < 8)
    {
        const float ratio = At<float>(const_cast<unsigned char *>(specs), 0x60 + 4 * gear);
        if (ratio > 1.0f)
        {
            engineSpeed = rpm / ratio;
        }
    }
    const bool throttle = At<unsigned char>(car, 0xD7F) > 128;
    const float steerRatio = specs ? At<float>(const_cast<unsigned char *>(specs), 0xFC) : 17.0f;
    const float * carVel = reinterpret_cast<const float *>(car + 0x33C);
    for (int i = 0; i < 4; ++i)
    {
        auto * emitter = At<unsigned char *>(set, 8 + 4 * i);
        if (!emitter)
        {
            continue;
        }
        auto * def = At<unsigned char *>(emitter, 0x24);
        if (!def || !IsSmokeDef(def))
        {
            continue;
        }
        if (g_defs.find(def) == g_defs.end())
        {
            ApplyDef(def);
        }
        Wheel & w = s.wheel[i];
        unsigned char * block = car + 0x7B8 + i * 0xC4;
        const float * p = reinterpret_cast<const float *>(block + 0x40);
        const int surface = At<int>(block, 0x8C) & 0xF;
        if (step)
        {
            const float * hold = reinterpret_cast<const float *>(block + 0x9C);  // −16 · v local: sideways, up, lengthwise
            const float * force = reinterpret_cast<const float *>(block + 0x90); // tire force sideways, 0, lengthwise (m/s²)
            float vq = -hold[0] / 16.0f;
            const float vl = -hold[2] / 16.0f;
            if (At<int>(block, 0xC0) != 0)
            {
                // Front wheel: side slip in wheel axes. Steering angle ψ = steerRatio · δ / 17 in 1/256 turn. The
                // turning sense is not proven; the smaller of the two side values counts (so steering never becomes slip).
                const float psi = At<float>(block, 0xB4) * steerRatio / 17.0f * (6.2831853f / 256.0f);
                const float a = vq * std::cos(psi) - vl * std::sin(psi);
                const float b = vq * std::cos(psi) + vl * std::sin(psi);
                vq = std::fabs(a) < std::fabs(b) ? a : b;
            }
            float slideL = 0.0f;
            bool spinning = false;
            if (At<int>(block, 0xBC) != 0)
            {
                slideL = std::fabs(vl); // locked or handbrake: slides with the whole long speed
            }
            else if (throttle && engineSpeed > std::fabs(along) + 0.5f && std::fabs(force[2]) > 0.5f)
            {
                slideL = engineSpeed - std::fabs(along); // spins
                spinning = true;
            }
            // Drift under throttle on a rear wheel (estimate, see the head): slip like the side sliding
            constexpr float kDriftSpin = 1.0f;
            float spin = spinning ? std::fmin(slideL, 80.0f) : 0.0f;
            if (throttle && At<int>(block, 0xC0) == 0 && At<int>(block, 0xBC) == 0 && std::fabs(vq) > 1.5f)
            {
                spin = std::fmax(spin, kDriftSpin * std::fmin(std::fabs(vq), 80.0f));
            }
            w.throwSpeed = std::fmin(6.0f, spin * g_cfg.throwShare);
            w.backDir = gear == 0 ? 1.0f : -1.0f; // gear 0 = reverse gear
            w.slideQ = std::fabs(vq);
            w.slideL = std::fmin(slideL, 80.0f);
            w.power = std::fabs(force[0]) * std::fmin(w.slideQ, 80.0f) + std::fabs(force[2]) * w.slideL;
            // Temperature: heating P · k with k from HeatTime (150 W/kg: +180 °C in HeatTime s), cooling towards the core.
            // The contact patch of a locked wheel stands still and gets all of the heat. 8 went from cold to full smoke in
            // a few tenths of a second (log 2026-12-26: 163 to 317 °C within a second at 40 m/s).
            constexpr float kLockHeat = 5.0f;
            const bool locked = At<int>(block, 0xBC) != 0;
            const float rolling = locked ? 0.0f : std::fabs(vl) + w.slideL; // rim speed of the wheel
            const float air = std::sqrt(carVel[0] * carVel[0] + carVel[1] * carVel[1] + carVel[2] * carVel[2]);
            w.coolTau = g_cfg.coolTime /
                        (1.0f + 0.6f * std::pow(rolling / 10.0f, 0.8f) + 0.4f * std::pow(std::fmin(air, 90.0f) / 10.0f, 0.8f));
            const float k = 180.0f / (150.0f * g_cfg.heatTime) * (locked ? kLockHeat : 1.0f);
            w.heat += kDt * (w.power * k - (w.heat - w.core) / w.coolTau);
            w.heat = std::fmin(330.0f, std::fmax(20.0f, w.heat));
            w.core += kDt * ((w.heat - w.core) / 60.0f + 0.1f * std::fmin(rolling, 60.0f) / 30.0f - (w.core - 20.0f) / 300.0f);
            w.core = std::fmin(w.heat, std::fmax(20.0f, w.core));
            for (int c = 0; c < 3; ++c)
            {
                w.vel[c] = carVel[c];
            }
        }
        const bool hard = smokeTable[surface] == 1;
        w.target = enable != 0 && hard // 0x100: camera inside the car, only the smoke goes on
                       ? Smoothstep(g_cfg.smokeTemp, g_cfg.fullTemp, w.heat) * std::fmin(1.0f, w.power / g_cfg.fullPower) * dry
                       : 0.0f;
        if (step)
        {
            const auto follow = [](float value, float target) {
                const float tau = 0.5f * (target > value ? g_cfg.rampTime : 0.3f);
                return tau > 0.005f ? value + (target - value) * (1.0f - std::exp(-kDt / tau)) : target;
            };
            w.lead = follow(w.lead, w.target);
            w.produce = follow(w.produce, w.lead);
            if (w.produce < 0.0005f && w.target <= 0.0f)
            {
                w.lead = w.produce = 0.0f;
            }
        }

        w.where[0] = p[0];
        w.where[1] = p[1] + g_cfg.height;
        w.where[2] = p[2];
        float * record = At<float *>(set, 4) + i * 12;
        record[0] = w.where[0];
        record[1] = w.where[1];
        record[2] = w.where[2];
        record[3] = p[1];
        const float dx = w.where[0] - cam[0];
        const float dy = w.where[1] - cam[1];
        const float dz = w.where[2] - cam[2];
        At<unsigned char>(emitter, 0x2C) = w.produce > 0.001f ? 1 : 0;
        At<int>(emitter, 0x08) = 100;
        At<float>(emitter, 0x10) = dx * dx + dy * dy + dz * dz;
        At<float>(emitter, 0x40) = 1.0f;
        // Particles per step: rate, at speed at least one per kGap x StartSize of way (continuous band)
        const float ground = std::sqrt(w.vel[0] * w.vel[0] + w.vel[2] * w.vel[2]);
        const float perStep = std::fmax(g_cfg.rate * kDt, ground * kDt / (kGap * g_cfg.startSize));
        At<float>(emitter, 0x44) = perStep * w.produce;
        At<unsigned>(emitter, 0x54) = maxCount;
    }

    if (step && car == *reinterpret_cast<unsigned char **>(kCarList))
    {
        // Values for the panel in dx11z ([Debug] SmokeInfoKey, export LfspSmokeInfo)
        g_info.version = 1;
        g_info.dry = dry;
        g_info.smokeTemp = g_cfg.smokeTemp;
        g_info.fullTemp = g_cfg.fullTemp;
        g_info.fullPower = g_cfg.fullPower;
        g_info.rampTime = g_cfg.rampTime;
        for (int i = 0; i < 4; ++i)
        {
            const Wheel & w = s.wheel[i];
            LfspSmokeWheel & o = g_info.wheel[i];
            auto * emitter = At<unsigned char *>(set, 8 + 4 * i);
            o.heat = w.heat;
            o.core = w.core;
            o.power = w.power;
            o.target = w.target;
            o.amount = w.produce;
            o.slideQ = w.slideQ;
            o.slideL = w.slideL;
            o.coolTau = w.coolTau;
            o.throwSpeed = w.throwSpeed;
            o.particles = emitter ? At<int>(emitter, 0x50) : 0;
            o.maxParticles = static_cast<int>(maxCount);
        }
        g_infoTick = g_tick;
        g_infoValid = true;
    }

    if (step && g_cfg.log && Log && car == *reinterpret_cast<unsigned char **>(kCarList))
    {
        const DWORD now = GetTickCount();
        if (now - g_logTime >= 1000)
        {
            char line[1024] = {};
            int n = 0;
            for (int i = 0; i < 4 && n >= 0 && n < static_cast<int>(sizeof(line)); ++i)
            {
                const Wheel & w = s.wheel[i];
                auto * emitter = At<unsigned char *>(set, 8 + 4 * i);
                n += std::snprintf(line + n, sizeof(line) - n, " | wheel %d: side %.1f, long %.1f m/s, %.0f W/kg, %.0f C (core %.0f, cools %.1f s), "
                                   "smoke %.2f, particles %d", i, w.slideQ, w.slideL, w.power, w.heat, w.core, w.coolTau, w.produce,
                                   emitter ? At<int>(emitter, 0x50) : -1);
            }
            Log("Tire smoke: %u ticks in %.1f s, dry %.2f (roof %.2f), gear %d, %.0f rpm, engine wheel speed %.1f, long %.1f m/s, "
                "throttle %s%s", g_logTicks, (now - g_logTime) / 1000.0f, dry, s.roof, gear, rpm, engineSpeed, along,
                throttle ? "yes" : "no", line);
            g_logTime = now;
            g_logTicks = 0;
        }
    }
}

void lfsp_smoke::AfterTick()
{
    ++g_tick;
    ++g_logTicks;
    if (!g_cfg.on)
    {
        return;
    }
    const float keep = std::exp(-kDt / g_cfg.dragTime);
    const float kick = g_cfg.turbulence * std::sqrt(std::fmax(0.0f, 1.0f - keep * keep));
    const float rad = g_cfg.windDirection * 0.01745329f;
    const float windX = std::sin(rad) * g_cfg.windSpeed;
    const float windZ = std::cos(rad) * g_cfg.windSpeed;
    const float * cam = reinterpret_cast<const float *>(kCameraPos);
    const float near2 = g_cfg.nearDistance * g_cfg.nearDistance;
    const float detail = std::fmax(1.0f, static_cast<float>(*reinterpret_cast<const int *>(kDetail))) / 256.0f;
    for (auto & entry : g_sets)
    {
        SetState & s = entry.second;
        if (!s.live)
        {
            continue;
        }
        s.live = false;
        const auto * car = static_cast<const unsigned char *>(s.car);
        const float * carVel = reinterpret_cast<const float *>(car + 0x33C);
        const float * right = reinterpret_cast<const float *>(car + 0x364);
        const float * fwd = reinterpret_cast<const float *>(car + 0x37C);
        for (int i = 0; i < 4; ++i)
        {
            auto * emitter = At<unsigned char *>(entry.first, 8 + 4 * i);
            if (!emitter || !IsSmokeDef(At<unsigned char *>(emitter, 0x24)))
            {
                continue;
            }
            const Wheel & w = s.wheel[i];
            const float lifeTicks = static_cast<float>(At<int>(At<unsigned char *>(emitter, 0x24), 0x44));
            // How long the smoke of this wheel lives now, and how many steps a particle ages more per step for it.
            const float count = static_cast<float>(At<int>(emitter, 0x50));
            const float dense = Smoothstep(kThinCount * detail, kDenseCount * detail, count);
            const float life = g_cfg.lifetime + (g_cfg.lifetimeDense - g_cfg.lifetime) * dense;
            const float full = std::fmax(0.0f, count / std::fmax(1.0f, static_cast<float>(At<unsigned>(emitter, 0x54))) - 0.8f) * 5.0f;
            const float ageing = std::fmax(1.0f, lifeTicks * kDt / life) * (1.0f + full);
            for (auto * p = At<unsigned char *>(emitter, 0x20); p; p = At<unsigned char *>(p, 0))
            {
                float * pos = reinterpret_cast<float *>(p + 4);
                float * vel = reinterpret_cast<float *>(p + 0x14);
                const float age = At<float>(p, 0x20);
                if (age <= 1.5f)
                {
                    // new: at random on the way of the wheel since the last step, spread over the tire width
                    const float back = Rand01() * kDt;
                    const float across = (Rand01() - 0.5f) * g_cfg.tireWidth;
                    float along = (Rand01() - 0.5f) * 0.2f;
                    float up = 0.0f;
                    float throwV = w.throwSpeed * (0.5f + 0.5f * Rand01());
                    const float speed = std::sqrt(carVel[0] * carVel[0] + carVel[2] * carVel[2]);
                    const float wrapShare = g_cfg.wrap * std::fmax(0.0f, 1.0f - speed / kWrapFade);
                    if (w.throwSpeed > 0.0f && Rand01() < wrapShare)
                    {
                        // on the tread at the back/top, θ from the contact patch; position relative to the height Height
                        const float theta = Rand01() * 2.0f;
                        along = w.backDir * std::sin(theta) * kWheelRadius;
                        up = kWheelRadius * (1.0f - std::cos(theta)) - g_cfg.height * std::cos(theta);
                        throwV *= 0.3f;
                    }
                    const float spread = RandSym() * 0.3f * throwV;
                    for (int c = 0; c < 3; ++c)
                    {
                        pos[c] = w.where[c] - w.vel[c] * back + right[c] * across + fwd[c] * along;
                        vel[c] = (carVel[c] * g_cfg.wake + fwd[c] * w.backDir * throwV + right[c] * spread) * kDt;
                    }
                    pos[1] += up;
                    vel[0] += RandSym() * g_cfg.turbulence * kDt;
                    vel[1] = (0.05f + 0.1f * Rand01()) * kDt; // flat on the ground, the lift comes with RiseDelay
                    vel[2] += RandSym() * g_cfg.turbulence * kDt;
                    At<float>(p, 0x20) = std::fmax(age, kThinStart * (1.0f - w.produce) * lifeTicks);
                    continue;
                }
                const float t = age * kDt / ageing;
                At<float>(p, 0x20) = age + ageing - 1.0f;
                if (age > kLastShare * lifeTicks)
                {
                    At<float>(p, 0x20) = lifeTicks;
                }
                const float build = g_cfg.riseDelay > 0.01f ? 1.0f - std::exp(-t / g_cfg.riseDelay) : 1.0f;
                const float target[3] = { windX, g_cfg.rise * build * std::exp(-t / g_cfg.riseTime), windZ };
                for (int c = 0; c < 3; ++c)
                {
                    const float v = vel[c] / kDt; // m/s
                    const float next = target[c] + (v - target[c]) * keep + RandSym() * kick;
                    vel[c] = next * kDt;
                }
                vel[1] = std::fmax(vel[1], -0.05f * kDt); // does not sink into the road
                // Near the camera the particle ages faster (paler, ends after NearLife right at the camera):
                // else the cloud around a standing car lies like a wall in front of the picture.
                if (near2 > 0.0f)
                {
                    const float dx = pos[0] - cam[0];
                    const float dy = pos[1] - cam[1];
                    const float dz = pos[2] - cam[2];
                    const float d2 = dx * dx + dy * dy + dz * dz;
                    if (d2 < near2)
                    {
                        const float close = 1.0f - std::sqrt(d2) / g_cfg.nearDistance;
                        const float now = At<float>(p, 0x20);
                        const float rest = std::fmax(0.0f, lifeTicks - now);
                        At<float>(p, 0x20) = now + close * rest / (g_cfg.nearLife / kDt);
                    }
                }
            }
        }
    }
}
