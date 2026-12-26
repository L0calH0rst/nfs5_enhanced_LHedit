// weather.cpp – LFSP: weather in the race ([Weather] in lfsp.ini, doc/re/13-VIDEO.md §8, FORMATE.md §4.12).
// 1. Menu item "weather" (original/rain/snow) in the track choice: own accessor Track1.Weather in the
//    data area FEdaTrack, own text IDs, the entry is put into location.lay/QuickRace.lay when they load.
// 2. Rain and snow strength: Sky_InterpLerp18/20 (weather track of Sky/<track>.bin) replaced; the menu choice
//    and the cover (bridge, tunnel: surface of the collision tree above the camera) go into it.
// 3. Windscreen drops: after R_WindshieldDropsTick the drops move over the glass with the airflow.
// 4. Storm and thunderstorm (menu): full rain, sky and world darker and cooler, more fog, stronger airflow; in a
//    thunderstorm lightning (brightness in dx11z through LfspWeatherFx) and thunder from the game (Snd_QueueThunder).
// 5. Snow white: in snow dx11z blends the track surfaces towards white (values also through LfspWeatherFx).
// 6. Grip in wet and snow (Grip…, off by default): the game has none, a factor after Sim_UpdateWheelGrip on the
//    grip limit of all four wheels; AI target speed (AI_PlanRaceSpeed) × √factor, traffic through the unused
//    weather switches of the game (WEATHER ×0.9 in AI_GetMaxCornerSpeed, "aiwther" in AI_SetCruiseSpeed).
// 7. Snow and wetness on the car (CarSnow…, CarDrops…): amount over time, to dx11z through LfspWeatherCar.
// 8. Wetness and snow cover of the track ([Wet], PLAN.md 16.1): in the game tick (64 Hz), to dx11z through LfspWeatherState.

#include <windows.h>
#include <mmsystem.h>

#include <cctype>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <type_traits>

#include "lfsp_addr.h"
#include "lfsp_api.h"
#include "lfsp_hook.h"
#include "lfsp_ini.h"

namespace lfsp_weather
{
    using LogFn = void (*)(const char *, ...);
    void Install(const char * ini, LogFn log);
    bool NightGradeActive(float * rgb);
    bool NightGradeEx(float * out9);
    bool NightSynthetic();
    bool WeatherFx(float * out16);
    bool WeatherCar(float * out8);
    bool WeatherState(float * out8);
    bool RoofAbove(const float * pos);
    bool GroundBelow(const float * pos, float * height);
    void NoteFrontend();
    void Reload();
    int RoofHint();
}

namespace
{
    using namespace lfsp_addr;
    lfsp_weather::LogFn Log = nullptr;
    std::string g_ini;

    // ---- Addresses (Porsche.exe v3.5) ----
    // Sky_ColourTrack__GetWeight, thiscall(track, section) → weight
    constexpr std::uintptr_t kSkyKeyInterp  = 0x45A560;
    constexpr std::uintptr_t kSkyLerpRain   = 0x45A8E0; // Sky_ColourTrack__Lerp18, thiscall(track, weight)
    constexpr std::uintptr_t kSkyLerpSnow   = 0x45A940; // Sky_ColourTrack__Lerp20
    constexpr std::uintptr_t kDropsTickCall = 0x459112; // call R_WindshieldDropsTick in R_WeatherUpdateDraw
    constexpr std::uintptr_t kDropsTick     = 0x4582C0; // thiscall(drops, ticks, rain, snow)
    constexpr std::uintptr_t kDropsBuild    = 0x457FD0; // fastcall(drops): corners of all drops again
    constexpr std::uintptr_t kShieldCall    = 0x43A545; // call R_WeatherDrawWindshield in R3DCar__Draw (bytes checked 2026-12-16)
    constexpr std::uintptr_t kShieldDraw    = 0x459200; // R_WeatherDrawWindshield, thiscall(weather, corners[16], new)
    constexpr std::uintptr_t kRenderContext = 0x628130; // +0x10 view, there +0x10C/+0x110/+0x114 position
    constexpr std::uintptr_t kWorld         = 0x628960; // Trk_gWorld, +0x24 → collision tree, *tree = root
    constexpr std::uintptr_t kFindLeaf      = 0x484500; // WTree__FindLeaf, thiscall(node, point)
    constexpr std::uintptr_t kVtQuad        = 0x5B4880; // WTreeElem_Quad (corners +0xC…+0x18)
    constexpr std::uintptr_t kVtTri         = 0x5B48B0; // WTreeElem_Tri (corners +0xC…+0x14)
    constexpr std::uintptr_t kTrackVtable   = 0x5B7DFC; // FEdaTrack: Slot 0 Initialize, Slot 2 Cleanup
    constexpr std::uintptr_t kTrackInit     = 0x4F9790;
    constexpr std::uintptr_t kTrackCleanup  = 0x4F9F10;
    constexpr std::uintptr_t kAccCtorCount  = 0x4BB680; // FEPositionableAccessor_CtorCount (FELocalizedTextAccessor)
    constexpr std::uintptr_t kMemAllocIn    = 0x59EFC0; // cdecl(size, pool)
    constexpr std::uintptr_t kFePool        = 0x5D9B48; // Mem_GetFePool reads this value
    constexpr std::uintptr_t kGetString     = 0x4E06D0; // FE text for an ID, cdecl(id) → char*
    constexpr std::uintptr_t kLanguage      = 0x690710; // 0 English, 2 German (columns of FEStrings.csv)
    constexpr std::uintptr_t kGameLoad      = 0x59D8E0; // File_GameLoadTagged, cdecl(path, pool) → block
    constexpr std::uintptr_t kMemAllocTag   = 0x531CA0; // Mem_AllocTagged, cdecl(name, size, pool)
    constexpr std::uintptr_t kMemFree       = 0x531F90; // Mem_Free, cdecl(block)
    constexpr std::uintptr_t kWheelGrip     = 0x4A1900; // Sim_UpdateWheelGrip, cdecl(car): grip limit +0xAC per wheel
    constexpr std::uintptr_t kPlanRaceSpeed = 0x40B650; // AI_PlanRaceSpeed, cdecl(car): target speed +0xEB8 of the opponents
    constexpr std::uintptr_t kWeatherVar    = 0x657A24; // WEATHER: > 0 → corner speed of the simple AI ×0.9 (Sim_RaceInit sets 0)
    constexpr std::uintptr_t kAiWeather     = 0x5CC358; // "aiwther": factor on the cruise speed of the police (AI_LoadTuning sets 1)
    constexpr std::uintptr_t kQueueThunder  = 0x4A8340; // Snd_QueueThunder, cdecl(deduction, pan): sample 0x3DF + random 0…8
                                                        // (thunder_991…999, track.viv), wait 0x87 − deduction ticks (64 per s)

    // Own text IDs (the .loc tables only know 16 bits, the game uses up to about 23000)
    constexpr unsigned kStrLabel    = 64000;
    constexpr unsigned kStrOriginal = 64001;
    constexpr unsigned kStrRain     = 64002;
    constexpr unsigned kStrSnow     = 64003;
    constexpr unsigned kStrHelp     = 64004;
    constexpr unsigned kStrRandom   = 64005;
    constexpr unsigned kStrTimeLabel = 64006;
    constexpr unsigned kStrDay      = 64007;
    constexpr unsigned kStrNight    = 64008;
    constexpr unsigned kStrTimeHelp = 64009;
    constexpr unsigned kStrStorm    = 64010;
    constexpr unsigned kStrThunder  = 64011;
    constexpr std::uintptr_t kSelectSpec = 0x475D70; // Trk_SelectTrackSpec, cdecl(weather, time), from R_InitRace
    constexpr std::uintptr_t kTimeVar    = 0x657A30; // TIME (night flag), copied into the spec in Trk_DefaultTrackSpec
    struct Text
    {
        const char * en;
        const char * de;
    };
    const Text kTexts[] = {
        { "weather", "Wetter" },
        { "original", "Original" },
        { "rain", "Regen" },
        { "snow", "Schnee" },
        { "Choose the weather: as on the track, rain, snow, storm, thunderstorm or random.",
          "Wetter w\xE4hlen: wie auf der Strecke, Regen, Schnee, Sturm, Gewitter oder Zufall." }, // FE texts in Windows-1252 (the second column is the German game text)
        { "random", "Zufall" },
        { "time of day", "Tageszeit" },
        { "day", "Tag" },
        { "dusk/dawn", "D\xE4mmerung" },
        { "Choose the time of day: as on the track, day, dusk/dawn or random.",
          "Tageszeit w\xE4hlen: wie auf der Strecke, Tag, D\xE4mmerung oder Zufall." },
        { "storm", "Sturm" },
        { "thunderstorm", "Gewitter" },
    };

    // ---- Settings ----
    int g_mode = 0;              // menu choice: 0 original, 1 rain, 2 snow, 3 random, 4 storm, 5 thunderstorm
    int g_effMode = 0;           // applies in the race: 0, 1, 2, 4, 5 (with random rolled at every race start)
    // Storm and thunderstorm ([Weather] Storm…, Lightning…, Thunder…)
    bool g_stormOn = true;         // storm and thunderstorm in the menu
    bool g_randomStorm = true;     // random also rolls storm and thunderstorm
    float g_stormRain = 1.0f;
    float g_stormWorld[3] = { 0.61f, 0.64f, 0.71f };
    float g_stormSky[3] = { 0.49f, 0.53f, 0.61f };
    float g_thunderWorld[3] = { 0.48f, 0.51f, 0.58f }; // thunderstorm (mode 5): darker than storm (wish 👤 2026-12-15)
    float g_thunderSky[3] = { 0.36f, 0.40f, 0.47f };
    float g_stormFog = 2.0f;       // exponent on the visibility through the fog (1 = as in the game)
    float g_stormDropWind = 1.8f;  // factor on DropWind
    float g_lightMin = 6.0f;       // seconds between flashes
    float g_lightMax = 20.0f;
    float g_lightWorld = 1.6f;     // world bright × (1 + value · flash)
    float g_lightSky = 2.5f;
    bool g_thunderOn = true;
    float g_thunderMin = 0.4f;     // seconds from the flash to the thunder
    float g_thunderMax = 2.8f;
    // Snow white ([Weather] SnowWhite…)
    float g_snowWhite = 0.25f;     // 0 = off
    float g_snowDesat = 0.3f;
    float g_snowSlope = 0.0f;      // 0 = even, 1 = only surfaces that point up
    float g_snowColour[3] = { 0.94f, 0.96f, 1.0f };
    int g_snowDebug = 0;
    float g_rawSnow = 0.0f;        // snow of the track (weather track), without menu and cover
    float g_rawRain = 0.0f;        // rain of the track (weather track), without menu and cover
    // Grip ([Weather] Grip…)
    bool g_gripOn = false;
    float g_gripRain = 0.85f;
    float g_gripSnow = 0.7f;
    float g_gripStorm = 0.8f;
    bool g_gripAi = true;
    float g_gripNow = 1.0f;        // applies in the current race
    // Snow and wetness on the car ([Weather] CarSnow…, CarDrops…)
    float g_carSnowMax = 0.5f;     // 0 = off
    float g_carSnowTime = 180.0f;  // seconds to the top value
    float g_carSnowMelt = 240.0f;  // seconds from the top value to 0 (twice as fast in rain)
    float g_carDrops = 0.7f;       // density 0…1, 0 = off
    float g_carWetTime = 15.0f;    // seconds until fully wet
    float g_carDryTime = 90.0f;    // seconds until dry
    float g_carDryRoof = 45.0f;    // seconds until dry when standing under a cover (tunnel, bridge)
    float g_carBlowTime = 6.0f;    // time constant of the airflow at 80 km/h in s, 0 = off (was 1.1 until 2026-12-24)
    float g_carGlassDry = 2.0f;    // glass dries this many times slower than paint (drying and airflow)
    float g_carBlowFrom = 20.0f;   // airflow from km/h
    float g_carSnow = 0.0f;
    float g_carWet = 0.0f;
    float g_carWetGlass = 0.0f;    // wetness of the glass, dries slower (CarDropGlassDry)
    DWORD g_carTick = 0;
    float g_carDropClock = 0.0f;   // B2c: clock of the drop life cycle in dx11z (out[2]), stands still without rain
    bool g_carRainPrev = false;    // B2c: for the log line when rain/cover changes
    bool g_carDryLogged = true;
    // Wetness and snow cover of the track ([Wet], PLAN.md 16.1): applies to the whole track, not only under the camera
    bool g_wetOn = false;
    bool g_gripWet = true;         // [Wet] Grip: the grip follows wetness and snow cover instead of the fixed weather mode
    constexpr float kGripFull = 0.5f; // from this wetness/snow cover GripRain/GripSnow applies fully
    float g_wetSpeed = 0.1f;       // per second
    float g_drySpeed = 0.02f;      // per second without rain
    float g_startWet = 0.8f;       // at the race start, if it rains
    float g_snowSpeed = 0.01f;     // per second
    float g_meltSpeed = 0.005f;    // per second without snow (twice in rain)
    float g_startSnow = 0.6f;      // at the race start, if it snows
    bool g_wetLog = false;         // [Weather] Log: one line per second
    float g_wetness = 0.0f;
    float g_snowCover = 0.0f;
    float g_preRain = 0.0f;        // rain after menu/storm, before the cover
    float g_preSnow = 0.0f;
    int g_wetStep = -1;            // Sim_gStepCount of the last step, -1 = race start still to come
    int g_wetStartStep = 0;
    DWORD g_wetLogTick = 0;
    int g_nightForce = -1;         // -1 nothing, 0 day, 1 night (choice of this race)
    float g_skyDarken = 0.6f;      // 0…1: share of the world factor that works on the sky
    float g_lightBoost = 1.6f;     // factor on light sprites (additive draws) with forced night
    bool g_nightGrade = true;      // darken the world when "night" is chosen on a day track
    bool g_nightActive = false;    // darkening applies to the current race
    bool g_nightSynthetic = false; // "night" on a track without its own night: there the game has no night layers
    bool g_flagLogPending = false;
    int g_timeMode = 0;          // menu choice: 0 original, 1 day, 2 night, 3 random
    int g_menu = 1;
    std::string g_posLocation = "377,71"; // below "records…"
    std::string g_posQuick;      // empty = no entry in the quick race
    std::string g_posTimeLocation = "428,95"; // below "weather"
    std::string g_posTimeQuick;
    float g_rainAmount = 0.8f;
    float g_snowAmount = 0.8f;
    int g_coverOn = 1;
    float g_coverFade = 0.4f;    // seconds for fully on/off
    float g_coverMin = 0.3f;     // surface at least this high above the camera (m)
    float g_coverMax = 60.0f;    // … and at most this high
    float g_coverAhead = 0.7f;   // seconds ahead (entry)
    int g_dropsOn = 1;
    int g_dropCockpit = 1;       // package B2: original windscreen drops in the cockpit off, dx11z draws beads ([Weather] CarDropCockpit)
    float g_dropWind = 0.5f;     // window heights per second at full airflow
    float g_dropSlide = 0.04f;   // window heights per second, big drops when standing (only rain)
    float g_dropSpread = 0.25f;  // share outwards with the airflow (0 = straight up)
    float g_windStart = 30.0f;   // km/h
    float g_windFull = 150.0f;   // km/h
    int g_logOn = 0;

    template <typename T>
    T & At(void * base, std::size_t offset)
    {
        return *reinterpret_cast<T *>(static_cast<unsigned char *>(base) + offset);
    }

    // ---- Patch helpers (lfsp_hook.h, shared with lfsp.cpp: only if the original bytes match) ----
    bool Write(std::uintptr_t target, const void * data, std::size_t size)
    {
        return lfsp_hook::Write(target, data, size);
    }

    bool PatchJump(const char * name, std::uintptr_t target, const unsigned char * expected, std::size_t size,
                   void * dest)
    {
        return lfsp_hook::PatchJump(Log, "Weather: ", name, target, expected, size, dest);
    }

    bool PatchCall(const char * name, std::uintptr_t site, std::uintptr_t oldDest, void * dest)
    {
        const auto * p = reinterpret_cast<const unsigned char *>(site);
        if (p[0] != 0xE8 || site + 5 + *reinterpret_cast<const std::int32_t *>(p + 1) != oldDest)
        {
            Log("Weather: call %s @%08X: bytes do not match, skipped", name, static_cast<unsigned>(site));
            return false;
        }
        const auto rel = static_cast<std::int32_t>(reinterpret_cast<std::uintptr_t>(dest) - (site + 5));
        Write(site + 1, &rel, 4);
        Log("Weather: call %s @%08X redirected", name, static_cast<unsigned>(site));
        return true;
    }

    bool InstallHook(const char * name, std::uintptr_t target, const unsigned char * expected, std::size_t size,
                     void * detour, void ** original)
    {
        return lfsp_hook::InstallHook(Log, "Weather: ", name, target, expected, size, detour, original);
    }

    bool PatchSlot(const char * name, std::uintptr_t slot, std::uintptr_t expected, void * dest)
    {
        if (*reinterpret_cast<std::uintptr_t *>(slot) != expected)
        {
            Log("Weather: vtable %s @%08X: entry does not match, skipped", name, static_cast<unsigned>(slot));
            return false;
        }
        const auto value = reinterpret_cast<std::uintptr_t>(dest);
        Write(slot, &value, 4);
        Log("Weather: vtable %s @%08X redirected", name, static_cast<unsigned>(slot));
        return true;
    }

    // ---- Cover: surface of the collision tree above the camera ----
    // The collision tree (Trk_BuildCollisionTree) holds road, bridge decks and other surfaces of the LOD 0
    // geometry on top of each other. TrkPos::FindSurface picks the nearest to the height from them; here every surface
    // that holds the point in X/Z and lies above it counts.
    struct CoverProbe
    {
        bool valid = false;
        bool covered = false;
        int surfaces = 0;      // surfaces at the point (X/Z)
        float above = 0.0f;    // nearest surface above the camera (m), 0 = none
        bool haveGround = false;
        float ground = 0.0f;   // height of the road or ground at the point
        float pos[3] = {};
    };

    bool ReadCamera(float * pos)
    {
        const auto * ctx = *reinterpret_cast<unsigned char * const *>(kRenderContext);
        const auto * view = ctx ? *reinterpret_cast<unsigned char * const *>(ctx + 0x10) : nullptr;
        if (!view)
        {
            return false;
        }
        std::memcpy(pos, view + 0x10C, 12);
        // R_WeatherUpdateDraw sets the view to the origin for a short time to draw the precipitation
        return pos[0] != 0.0f || pos[1] != 0.0f || pos[2] != 0.0f;
    }

    // Search a surface above probe.pos. With 'from' (look ahead: the probe at the camera) the height of probe.pos is only
    // the expected one: the point is put as high over the ground there as the camera is over its own ground. Else the
    // road ahead counts as a roof when it climbs more than the camera height within the look ahead.
    void ProbeCover(CoverProbe & probe, const CoverProbe * from = nullptr)
    {
        constexpr int kMaxHeights = 32;
        constexpr float kGroundStep = 6.0f; // look ahead: ground further from the expected height is a bridge or an overhang
        float heights[kMaxHeights];
        int count = 0;
        __try
        {
            auto * world = *reinterpret_cast<unsigned char **>(kWorld);
            auto ** tree = world ? *reinterpret_cast<void ***>(world + 0x24) : nullptr;
            if (!tree || !*tree)
            {
                return;
            }
            using FindLeafFn = unsigned char * (__thiscall *)(void * node, const float * point);
            auto * leaf = reinterpret_cast<FindLeafFn>(kFindLeaf)(*tree, probe.pos);
            auto ** list = leaf ? *reinterpret_cast<unsigned char ***>(leaf + 0x14) : nullptr;
            probe.valid = true;
            if (!list || !list[0])
            {
                return;
            }
            const float * p = probe.pos;
            const bool follow = from && from->haveGround;
            const float expected = follow ? p[1] - (from->pos[1] - from->ground) : p[1];
            for (unsigned char * e = list[0]; e != list[1]; e += 8)
            {
                auto * elem = *reinterpret_cast<unsigned char **>(e + 4);
                const auto vt = elem ? *reinterpret_cast<std::uintptr_t *>(elem) : 0;
                if (vt != kVtQuad && vt != kVtTri)
                {
                    continue;
                }
                using ContainsFn = bool (__thiscall *)(void * elem, const float * point);
                const auto contains = reinterpret_cast<ContainsFn>(reinterpret_cast<std::uintptr_t *>(vt)[3]);
                if (!contains(elem, p))
                {
                    continue;
                }
                ++probe.surfaces;
                const float * v0 = *reinterpret_cast<float **>(elem + 0xC);
                const float * v1 = *reinterpret_cast<float **>(elem + 0x10);
                const float * v2 = *reinterpret_cast<float **>(elem + 0x14);
                const float a[3] = { v1[0] - v0[0], v1[1] - v0[1], v1[2] - v0[2] };
                const float b[3] = { v2[0] - v0[0], v2[1] - v0[1], v2[2] - v0[2] };
                const float n[3] = { a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0] };
                if (std::fabs(n[1]) < 1e-4f)
                {
                    continue; // vertical surface
                }
                const float h = v0[1] - (n[0] * (p[0] - v0[0]) + n[2] * (p[2] - v0[2])) / n[1];
                if (count < kMaxHeights)
                {
                    heights[count++] = h;
                }
                // Ground: road or terrain (material +0xA, bits 0-3); below the camera, or nearest to the expected height
                if ((At<unsigned short>(elem, 0xA) & 0xF) != 0 && (from ? std::fabs(h - expected) < kGroundStep : h < p[1]) &&
                    (!probe.haveGround || std::fabs(h - expected) < std::fabs(probe.ground - expected)))
                {
                    probe.haveGround = true;
                    probe.ground = h;
                }
            }
            if (follow && probe.haveGround)
            {
                probe.pos[1] = probe.ground + (from->pos[1] - from->ground);
            }
            for (int i = 0; i < count; ++i)
            {
                const float up = heights[i] - probe.pos[1];
                if (up > g_coverMin && up < g_coverMax)
                {
                    probe.covered = true;
                    if (probe.above == 0.0f || up < probe.above)
                    {
                        probe.above = up;
                    }
                }
            }
        }
        __except (EXCEPTION_EXECUTE_HANDLER)
        {
            probe.valid = false;
            probe.covered = false;
        }
    }

    float g_cover = 0.0f;        // 0 = open, 1 = fully covered (smoothed)
    DWORD g_coverTick = 0;
    float g_coverPrev[3] = {};
    float g_coverVel[3] = {};    // m/s, smoothed
    bool g_coverHave = false;
    DWORD g_logTick = 0;
    float g_lastRain = 0.0f, g_lastSnow = 0.0f;

    void UpdateCover()
    {
        const DWORD now = timeGetTime();
        if (g_coverTick && now - g_coverTick < 30)
        {
            return;
        }
        const float dt = g_coverTick ? std::fmin((now - g_coverTick) / 1000.0f, 0.25f) : 1.0f;
        g_coverTick = now;
        CoverProbe probe;
        CoverProbe ahead;
        if (g_coverOn && ReadCamera(probe.pos))
        {
            // camera speed for the look ahead (skip camera changes > 120 m/s)
            if (g_coverHave && dt > 0.0f)
            {
                for (int i = 0; i < 3; ++i)
                {
                    const float v = (probe.pos[i] - g_coverPrev[i]) / dt;
                    g_coverVel[i] = std::fabs(v) > 120.0f ? g_coverVel[i] : g_coverVel[i] + (v - g_coverVel[i]) * std::fmin(1.0f, dt * 4.0f);
                }
            }
            std::memcpy(g_coverPrev, probe.pos, 12);
            g_coverHave = true;
            ProbeCover(probe);
            // Entry: cover already when the camera will be below it in CoverAhead seconds. Exit: only the camera.
            if (probe.valid && !probe.covered && g_coverAhead > 0.0f)
            {
                for (int i = 0; i < 3; ++i)
                {
                    ahead.pos[i] = probe.pos[i] + g_coverVel[i] * g_coverAhead;
                }
                ProbeCover(ahead, &probe);
                probe.covered = ahead.valid && ahead.covered;
                probe.above = ahead.above;
            }
        }
        if (probe.valid || !g_coverOn)
        {
            const float target = probe.covered ? 1.0f : 0.0f;
            const float step = g_coverFade > 0.0f ? dt / g_coverFade : 1.0f;
            g_cover += std::fmax(-step, std::fmin(target - g_cover, step));
        }
        if (g_logOn && now - g_logTick >= 1000)
        {
            g_logTick = now;
            Log("Weather: mode %d, rain %.2f, snow %.2f, cover %.2f (%s%s, %d surfaces, above %.1f m), "
                "camera %.1f %.1f %.1f, %.0f km/h",
                g_effMode, g_lastRain, g_lastSnow, g_cover, probe.valid ? (probe.covered ? "covered" : "open") : "-",
                ahead.covered ? " ahead" : "", probe.surfaces, probe.above, probe.pos[0], probe.pos[1], probe.pos[2],
                std::sqrt(g_coverVel[0] * g_coverVel[0] + g_coverVel[2] * g_coverVel[2]) * 3.6f);
        }
    }

    // ---- Rain and snow per frame ----
    float SkyValue(void * sky, std::uintptr_t lerp)
    {
        using InterpFn = float (__thiscall *)(void * track, int section);
        using LerpFn = float (__thiscall *)(void * track, float weight);
        void * track = At<void *>(sky, 0x48);
        const float w = reinterpret_cast<InterpFn>(kSkyKeyInterp)(track, At<int>(sky, 0x50));
        return reinterpret_cast<LerpFn>(lerp)(track, w);
    }

    bool StormMode(int mode)
    {
        return mode == 4 || mode == 5;
    }

    void UpdateGrip(); // grip, below
    void UpdateWet();  // wetness, below

    bool g_skySampled = false; // rain/snow already queried once in this race (RoofHint)

    float __fastcall SkyRainHook(void * sky)
    {
        g_skySampled = true;
        float v = SkyValue(sky, kSkyLerpRain);
        g_rawRain = v;
        UpdateCover();
        UpdateGrip();
        if (g_flagLogPending)
        {
            g_flagLogPending = false;
            Log("Weather: night flag in the race %u, night chosen %d, synthetic %d, darken %d",
                static_cast<unsigned>(*reinterpret_cast<const unsigned short *>(0x628A28)), g_nightForce, g_nightSynthetic ? 1 : 0,
                g_nightActive ? 1 : 0);
        }
        if (g_effMode == 1)
        {
            v = g_rainAmount;
        }
        else if (StormMode(g_effMode))
        {
            v = g_stormRain;
        }
        else if (g_effMode == 2)
        {
            v = 0.0f;
        }
        g_preRain = v;
        g_lastRain = v * (1.0f - g_cover);
        UpdateWet();
        return g_lastRain;
    }

    float __fastcall SkySnowHook(void * sky)
    {
        float v = SkyValue(sky, kSkyLerpSnow);
        g_rawSnow = v;
        UpdateCover();
        if (g_effMode == 1 || StormMode(g_effMode))
        {
            v = 0.0f;
        }
        else if (g_effMode == 2)
        {
            v = g_snowAmount;
        }
        g_preSnow = v;
        g_lastSnow = v * (1.0f - g_cover);
        return g_lastSnow;
    }

    // ---- Wetness and snow cover ([Wet], PLAN.md 16.1) ----
    // Per frame from SkyRainHook (the game asks for snow first, then rain). Computed in steps of Sim_gStepCount
    // (64 Hz): stands still in the pause menu like the precipitation. The target is the strength before the cover,
    // so the track does not dry in a tunnel.

    void UpdateWet()
    {
        if (!g_wetOn)
        {
            return;
        }
        const int step = *reinterpret_cast<const int *>(kSimStepCount);
        if (g_wetStep < 0)
        {
            g_wetness = g_preRain >= 0.2f ? std::fmin(g_startWet, 1.0f) : 0.0f;
            g_snowCover = g_preSnow >= 0.2f ? std::fmin(g_startSnow, 1.0f) : 0.0f;
            g_wetStep = step;
            g_wetStartStep = step;
            Log("Wetness: race start, rain %.2f, snow %.2f -> wetness %.2f, snow cover %.2f", g_preRain, g_preSnow, g_wetness,
                g_snowCover);
        }
        const int ticks = step - g_wetStep;
        g_wetStep = step;
        if (ticks > 0 && ticks <= 640) // backwards or a jump over 10 s (replay, restart): only count along
        {
            const float dt = ticks / 64.0f;
            const float rain = std::fmax(0.0f, std::fmin(g_preRain, 1.0f));
            const float snow = std::fmax(0.0f, std::fmin(g_preSnow, 1.0f));
            if (g_wetness < rain)
            {
                g_wetness = std::fmin(g_wetness + g_wetSpeed * dt, rain);
            }
            else
            {
                g_wetness = std::fmax(g_wetness - g_drySpeed * dt, rain);
            }
            if (g_snowCover < snow)
            {
                g_snowCover = std::fmin(g_snowCover + g_snowSpeed * dt, snow);
            }
            else
            {
                g_snowCover = std::fmax(g_snowCover - g_meltSpeed * dt * (rain > 0.1f ? 2.0f : 1.0f), snow);
            }
        }
        const DWORD now = timeGetTime();
        if (g_wetLog && now - g_wetLogTick >= 1000)
        {
            g_wetLogTick = now;
            Log("Wetness: rain %.2f, snow %.2f, wetness %.3f, snow cover %.3f, cover %.2f, grip %.3f, time %.1f s",
                g_preRain, g_preSnow, g_wetness, g_snowCover, g_cover, g_gripNow, (step - g_wetStartStep) / 64.0f);
        }
    }

    // ---- Windscreen drops (drop object, doc/re/13-VIDEO.md §8) ----
    // Per drop i: active +0x4200+i, position +0xC+i·0x30 (tip of the triangle), direction +0x445C+i·0xC (follows the
    // target +0x4DC8+i·0xC by 1/60 per frame). Glass: height +0x676C, "up" along the glass +0x6770,
    // bottom centre +0x6794 (target of the direction in the fast state: away from there), marker +0x66F9 (top/bottom swapped).
    // If a drop leaves the field +0x67A0…+0x67AC, the game places it again in the next tick.
    float g_camPrev[3] = {};
    bool g_camHave = false;
    float g_speed = 0.0f; // m/s, smoothed

    void Normalize(float * v, const float * fallback)
    {
        const float len = std::sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
        if (len < 1e-6f)
        {
            std::memcpy(v, fallback, 12);
            return;
        }
        v[0] /= len;
        v[1] /= len;
        v[2] /= len;
    }

    void MoveDrops(unsigned char * d, unsigned ticks)
    {
        const int count = At<int>(d, 4);
        if (count <= 0 || ticks == 0)
        {
            return;
        }
        const float dt = ticks / 64.0f; // 64 ticks per second (table 0x5CEDEC = 64/n)
        float cam[3] = {};
        if (ReadCamera(cam))
        {
            if (g_camHave)
            {
                const float dx = cam[0] - g_camPrev[0], dz = cam[2] - g_camPrev[2];
                float v = std::sqrt(dx * dx + dz * dz) / dt;
                if (v > 120.0f)
                {
                    v = g_speed; // camera change
                }
                g_speed += (v - g_speed) * std::fmin(1.0f, dt * 3.0f);
            }
            std::memcpy(g_camPrev, cam, 12);
            g_camHave = true;
        }
        const float kmh = g_speed * 3.6f;
        const float air = g_windFull > g_windStart
                              ? std::fmax(0.0f, std::fmin((kmh - g_windStart) / (g_windFull - g_windStart), 1.0f))
                              : (kmh >= g_windStart ? 1.0f : 0.0f);
        const bool snow = At<unsigned char>(d, 0x66FA) != 0;
        const float height = At<float>(d, 0x676C);
        float up[3] = { At<float>(d, 0x6770), At<float>(d, 0x6774), At<float>(d, 0x6778) };
        static const float kY[3] = { 0.0f, 1.0f, 0.0f };
        Normalize(up, kY);
        const float g = At<unsigned char>(d, 0x66F9) ? 1.0f : -1.0f;
        const float * focus = &At<float>(d, 0x6794);
        for (int i = 0; i < count && i < 0xC9; ++i)
        {
            if (At<unsigned char>(d, 0x4200 + i) != 1)
            {
                continue;
            }
            float * p = &At<float>(d, 0xC + i * 0x30);
            // Airflow: up along the glass, a bit outwards to the side of the centre (DropSpread)
            float side[3] = { p[0] - focus[0], p[1] - focus[1], p[2] - focus[2] };
            Normalize(side, up);
            const float along = side[0] * up[0] + side[1] * up[1] + side[2] * up[2];
            float wind[3] = { up[0] + (side[0] - along * up[0]) * g_dropSpread,
                              up[1] + (side[1] - along * up[1]) * g_dropSpread,
                              up[2] + (side[2] - along * up[2]) * g_dropSpread };
            Normalize(wind, up);
            // each drop a bit different in speed (0.6…1.4), so that they do not move in step
            const float k = 0.6f + 0.8f * ((static_cast<unsigned>(i) * 2654435761u >> 16) & 0xFFFF) / 65535.0f;
            // Sliding (only big rain drops, only without airflow) and airflow apart, each with its own speed
            const float slide = (!snow && k > 1.1f) ? g_dropSlide * (1.0f - air) : 0.0f;
            const float blow = g_dropWind * air * (StormMode(g_effMode) ? g_stormDropWind : 1.0f);
            float move[3] = {};
            for (int a = 0; a < 3; ++a)
            {
                move[a] = (g * up[a] * slide + wind[a] * blow) * height * k;
                p[a] += move[a] * dt;
            }
            // The direction follows the movement (else the game only switches to "from the airflow" above 80 km/h)
            float dir[3] = { move[0], move[1], move[2] };
            const float gravity[3] = { g * up[0], g * up[1], g * up[2] };
            Normalize(dir, gravity);
            float * target = &At<float>(d, 0x4DC8 + i * 0xC);
            target[0] = dir[0];
            target[1] = dir[1];
            target[2] = dir[2];
        }
        using BuildFn = void (__fastcall *)(void * drops);
        reinterpret_cast<BuildFn>(kDropsBuild)(d);
    }

    void __fastcall DropsTickHook(unsigned char * d, void *, unsigned ticks, float rain, float snow)
    {
        using TickFn = void (__thiscall *)(void * drops, unsigned ticks, float rain, float snow);
        reinterpret_cast<TickFn>(kDropsTick)(d, ticks, rain, snow);
        __try
        {
            MoveDrops(d, ticks);
        }
        __except (EXCEPTION_EXECUTE_HANDLER)
        {
        }
    }

    // Package B2 (REFLEXION-WETTER.md 15.3s): in the inside view R3DCar::Draw draws the game's drops before the car parts
    // (texture SPLT, sprites on the quad of the windscreen +0x280). With CarDropCockpit dx11z draws the beads
    // on the glass parts of the cockpit, the original drops are left out. They stay in snow (flakes on the glass) and
    // without wetness on the car (CarDrops = 0). The game logic of the drops (Tick, MoveDrops) keeps running.
    void __fastcall ShieldDrawHook(void * weather, void *, float * corners, char fresh)
    {
        if (g_carDrops <= 0.0f || g_lastSnow > g_lastRain)
        {
            using DrawFn = void (__thiscall *)(void * weather, float * corners, char fresh);
            reinterpret_cast<DrawFn>(kShieldDraw)(weather, corners, fresh);
        }
    }

    // ---- Grip in wet and snow ----
    // With [Wet] Enabled and [Wet] Grip: from wetness and snow cover of the track, which rise and fall with the weather.
    // From kGripFull GripRain (storm/thunderstorm GripStorm) or GripSnow applies fully, below it in part; both together
    // multiplied (rain on snow). Else fixed from the weather choice; "original" by the weather track of the track
    // (rain/snow ≥ 0.2).
    float GripFactor()
    {
        if (!g_gripOn)
        {
            return 1.0f;
        }
        if (g_wetOn && g_gripWet && g_wetStep >= 0)
        {
            const float wet = std::fmin(1.0f, g_wetness / kGripFull);
            const float snow = std::fmin(1.0f, g_snowCover / kGripFull);
            const float rainGrip = StormMode(g_effMode) ? g_gripStorm : g_gripRain;
            const float grip = (1.0f - (1.0f - rainGrip) * wet) * (1.0f - (1.0f - g_gripSnow) * snow);
            return std::fmax(0.3f, std::fmin(grip, 1.0f));
        }
        if (StormMode(g_effMode))
        {
            return g_gripStorm;
        }
        if (g_effMode == 1)
        {
            return g_gripRain;
        }
        if (g_effMode == 2)
        {
            return g_gripSnow;
        }
        if (g_rawSnow >= 0.2f)
        {
            return g_gripSnow;
        }
        if (g_rawRain >= 0.2f)
        {
            return g_gripRain;
        }
        return 1.0f;
    }

    using CarFn = void (__cdecl *)(void * car);
    CarFn g_origWheelGrip = nullptr;
    CarFn g_origPlanSpeed = nullptr;

    void __cdecl WheelGripHook(void * car)
    {
        g_origWheelGrip(car);
        if (g_gripNow < 1.0f)
        {
            static const std::size_t kLimit[4] = { 0x864, 0x928, 0x9EC, 0xAB0 }; // wheel blocks +0x7B8 + i·0xC4, grip limit +0xAC
            for (std::size_t offset : kLimit)
            {
                At<float>(car, offset) *= g_gripNow;
            }
        }
    }

    void __cdecl PlanSpeedHook(void * car)
    {
        g_origPlanSpeed(car);
        if (g_gripNow < 1.0f && g_gripAi)
        {
            // corner speed ∝ √grip; on straights the target speed is above the top speed anyway
            At<float>(car, 0xEB8) *= std::sqrt(g_gripNow);
        }
    }

    // Every frame in the race (SkyRainHook): factor and the weather switches of the simple AI
    void UpdateGrip()
    {
        g_gripNow = GripFactor();
        if (g_gripOn && g_gripAi)
        {
            const bool wet = g_gripNow < 0.98f; // drying slowly: the switches of the simple AI only below this
            *reinterpret_cast<int *>(kWeatherVar) = wet ? 1 : 0;
            *reinterpret_cast<float *>(kAiWeather) = wet ? std::sqrt(g_gripNow) : 1.0f;
        }
    }

    // ---- Menu: accessors Track1.Weather and Track1.TimeOfDay ----
    // Like Track1.Traffic in FEdaTrack__Initialize: FELocalizedTextAccessor with a zero terminated list of text IDs,
    // current entry +0x18, callback +0x10 (cdecl(accessor)) at every choice (FEPositionableAccessor__SetCurrent).
    // List of the menu (text IDs) and per entry the value for [Weather] Mode; "random" stays the last entry,
    // the value 3 stays random as before storm and thunderstorm. Without [Weather] Storm both entries are missing.
    int g_weatherStrings[8] = { static_cast<int>(kStrOriginal), static_cast<int>(kStrRain), static_cast<int>(kStrSnow),
                                static_cast<int>(kStrStorm), static_cast<int>(kStrThunder), static_cast<int>(kStrRandom), 0 };
    int g_weatherModes[8] = { 0, 1, 2, 4, 5, 3 };
    int g_weatherCount = 6;

    void BuildWeatherList()
    {
        if (g_stormOn)
        {
            return;
        }
        const int strings[] = { static_cast<int>(kStrOriginal), static_cast<int>(kStrRain), static_cast<int>(kStrSnow),
                                static_cast<int>(kStrRandom), 0 };
        const int modes[] = { 0, 1, 2, 3 };
        std::memcpy(g_weatherStrings, strings, sizeof(strings));
        std::memcpy(g_weatherModes, modes, sizeof(modes));
        g_weatherCount = 4;
    }

    int WeatherIndex(int mode)
    {
        for (int i = 0; i < g_weatherCount; ++i)
        {
            if (g_weatherModes[i] == mode)
            {
                return i;
            }
        }
        return 0;
    }
    int g_timeStrings[] = { static_cast<int>(kStrOriginal), static_cast<int>(kStrDay),
                            static_cast<int>(kStrNight), static_cast<int>(kStrRandom), 0 };
    void * g_acc = nullptr;
    void * g_accTime = nullptr;
    bool g_menuReady = false;

    // Lightning in a thunderstorm (LfspWeatherFx, once per frame from dx11z): up to 3 light pulses per flash, fading.
    DWORD g_flashNext = 0;   // timeGetTime of the next flash, 0 = not planned yet
    DWORD g_flashStart = 0;
    struct Pulse
    {
        float at;   // seconds after the start
        float amp;
    };
    Pulse g_pulses[3] = {};
    int g_pulseCount = 0;

    // Choice 3 = random: roll again at every race start from the menu (SelectSpecHook). Restart and replay of the same
    // race run without the menu in between and keep weather and time of day. Else the choice itself applies.
    bool g_rollFresh = true;   // the menu was open since the last roll (lfsp_weather::NoteFrontend)
    int g_rolledMode = -1;     // rolled weather mode of the current race
    int g_rolledNight = -1;    // rolled time of day (0 day, 1 night)
    unsigned g_rng = 0;
    unsigned Roll(unsigned n)
    {
        if (!g_rng)
        {
            g_rng = timeGetTime() | 1u;
        }
        g_rng = g_rng * 1664525u + 1013904223u;
        return (g_rng >> 16) % n;
    }

    void __cdecl OnWeatherChanged(void * acc)
    {
        const int index = At<int>(acc, 0x18);
        if (index < 0 || index >= g_weatherCount || g_weatherModes[index] == g_mode)
        {
            return;
        }
        const int mode = g_weatherModes[index];
        g_mode = mode;
        g_effMode = mode == 3 ? 0 : mode;
        char text[8] = {};
        std::snprintf(text, sizeof(text), "%d", mode);
        WritePrivateProfileStringA("Weather", "Mode", text, g_ini.c_str());
        Log("Weather: menu mode %d", mode);
    }

    void __cdecl OnTimeChanged(void * acc)
    {
        const int mode = At<int>(acc, 0x18);
        if (mode == g_timeMode || mode < 0 || mode > 3)
        {
            return;
        }
        g_timeMode = mode;
        char text[8] = {};
        std::snprintf(text, sizeof(text), "%d", mode);
        WritePrivateProfileStringA("Weather", "TimeMode", text, g_ini.c_str());
        Log("Weather: menu time of day %d", mode);
    }

    // Trk_SelectTrackSpec(weather, time) runs once per race start (R_InitRace) before Sky_Load/R_WeatherCreate.
    // The track spec file is missing in the game, Trk_DefaultTrackSpec takes TIME from 0x657A30 (night flag).
    using SelectSpecFn = void (__cdecl *)(int weather, int time);
    SelectSpecFn g_origSelectSpec = nullptr;

    // Trk_BWorldInit clears the night flag (Trk_ClearNightFlag 0x4B68E7: mov byte [0x628A28],0), after that
    // track layers 0x8002/0x8003/0x8011 set it again. With "night" it stays on after clearing.
    float g_nightMul[3] = { 0.22f, 0.27f, 0.44f };
    std::string g_nightTracks = "monaco3"; // tracks that the game shows at night itself (no darkening)
    constexpr std::uintptr_t kTrackName = 0x657444; // Game_gTrackName

    bool NativeNight()
    {
        const char * name = reinterpret_cast<const char *>(kTrackName);
        std::string lower;
        for (int i = 0; i < 32 && name[i]; ++i)
        {
            lower += static_cast<char>(std::tolower(static_cast<unsigned char>(name[i])));
        }
        std::string list = "," + g_nightTracks + ",";
        for (char & c : list)
        {
            c = c == ' ' ? ',' : static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        }
        return !lower.empty() && list.find("," + lower + ",") != std::string::npos;
    }
    void __cdecl ClearNightHook()
    {
        *reinterpret_cast<unsigned char *>(0x628A28) = g_nightForce == 1 ? 1 : 0;
    }

    void __cdecl SelectSpecHook(int weather, int time)
    {
        g_nightForce = -1;
        g_nightActive = false;
        g_nightSynthetic = false;
        const bool fresh = g_rollFresh;
        g_rollFresh = false;
        if (fresh)
        {
            g_rolledMode = -1;
            g_rolledNight = -1;
        }
        if (g_mode == 3)
        {
            static const int kAll[] = { 0, 1, 2, 4, 5 };
            if (g_rolledMode < 0)
            {
                g_rolledMode = kAll[Roll(g_stormOn && g_randomStorm ? 5u : 3u)];
                Log("Weather: random -> mode %d", g_rolledMode);
            }
            else
            {
                Log("Weather: restart/replay without the menu, random stays mode %d", g_rolledMode);
            }
            g_effMode = g_rolledMode;
        }
        g_skySampled = false;
        g_flashNext = 0; // the first flash only some seconds after the start
        g_carSnow = 0.0f; // every race with a clean, dry car
        g_carWet = 0.0f;
        g_carWetGlass = 0.0f;
        g_carTick = 0;
        g_wetStep = -1; // wetness again at the first frame of the race (StartWetness)
        g_wetness = 0.0f;
        g_snowCover = 0.0f;
        g_gripNow = 1.0f;
        if (g_gripOn)
        {
            *reinterpret_cast<int *>(kWeatherVar) = 0; // do not carry it into the next race (rain sound, track record)
        }
        if (g_timeMode != 0)
        {
            if (g_timeMode == 3 && g_rolledNight < 0)
            {
                g_rolledNight = static_cast<int>(Roll(2));
            }
            const int night = g_timeMode == 3 ? g_rolledNight : g_timeMode - 1;
            Log("Weather: time of day %s (choice %d, game %d)", night ? "night" : "day", g_timeMode, time);
            g_nightForce = night;
            g_nightSynthetic = night == 1 && !NativeNight();
            g_nightActive = g_nightGrade && g_nightSynthetic;
            g_flagLogPending = true;
            Log("Weather: darken %s (track '%.16s')", g_nightActive ? "on" : "off (dx11z)", reinterpret_cast<const char *>(kTrackName));
            time = night;
            *reinterpret_cast<int *>(kTimeVar) = night;
        }
        g_origSelectSpec(weather, time);
    }

    void * MakeAccessor(const char * name, int * strings, void (__cdecl * changed)(void *), int value)
    {
        using AllocFn = void * (__cdecl *)(unsigned size, unsigned pool);
        using CtorFn = void * (__thiscall *)(void * mem, const char * name, unsigned key, int * table,
                                            const char * group, void (__cdecl * changed)(void *), int extra);
        void * mem = reinterpret_cast<AllocFn>(kMemAllocIn)(0x2C, *reinterpret_cast<unsigned *>(kFePool));
        if (!mem)
        {
            return nullptr;
        }
        void * acc = reinterpret_cast<CtorFn>(kAccCtorCount)(mem, name, 0, strings, nullptr, changed, 0);
        if (acc)
        {
            At<int>(acc, 0x18) = value;
        }
        return acc;
    }

    void __fastcall TrackInitHook(void * self)
    {
        using InitFn = void (__thiscall *)(void * self);
        reinterpret_cast<InitFn>(kTrackInit)(self);
        if (g_acc)
        {
            return;
        }
        g_acc = MakeAccessor("Track1.Weather", g_weatherStrings, &OnWeatherChanged, WeatherIndex(g_mode));
        g_accTime = MakeAccessor("Track1.TimeOfDay", g_timeStrings, &OnTimeChanged, g_timeMode);
    }

    void DestroyAccessor(void *& acc)
    {
        if (acc)
        {
            using DtorFn = void (__thiscall *)(void * self, int flags);
            reinterpret_cast<DtorFn>((*reinterpret_cast<std::uintptr_t **>(acc))[0])(acc, 1);
            acc = nullptr;
        }
    }

    void __fastcall TrackCleanupHook(void * self)
    {
        DestroyAccessor(g_acc);
        DestroyAccessor(g_accTime);
        using CleanupFn = void (__thiscall *)(void * self);
        reinterpret_cast<CleanupFn>(kTrackCleanup)(self);
    }

    // ---- Texts for the own IDs ----
    using GetStringFn = const char * (__cdecl *)(unsigned id);
    GetStringFn g_origGetString = nullptr;

    const char * __cdecl GetStringHook(unsigned id)
    {
        if (id >= kStrLabel && id < kStrLabel + sizeof(kTexts) / sizeof(kTexts[0]))
        {
            const Text & t = kTexts[id - kStrLabel];
            return *reinterpret_cast<int *>(kLanguage) == 2 ? t.de : t.en;
        }
        return g_origGetString(id);
    }

    // ---- Put the entry into the layouts ----
    // After loading, every .lay is fully in memory (FE_InitLayoutFileMap → File_GameLoadTagged, block with
    // the size at −0xC) and is parsed from there. LFSP appends a section, copied from the menu item above.
    using GameLoadFn = void * (__cdecl *)(const char * path, unsigned pool);
    GameLoadFn g_origGameLoad = nullptr;

    bool EndsWith(const char * path, const char * name)
    {
        const std::size_t n = std::strlen(path), m = std::strlen(name);
        return n > m && _stricmp(path + n - m, name) == 0 && (path[n - m - 1] == '\\' || path[n - m - 1] == '/');
    }

    std::string LineValue(const std::string & line, const char * key)
    {
        const std::size_t k = std::strlen(key);
        return line.size() > k && _strnicmp(line.c_str(), key, k) == 0 && line[k] == '=' ? line.substr(k + 1) : "";
    }

    bool BuildLayout(std::string & text, const char * templ, const std::string & pos, const char * accessor,
                     unsigned labelId, unsigned helpId)
    {
        if (text.find(std::string("accessor=") + accessor) != std::string::npos)
        {
            return false;
        }
        const std::string key = std::string("accessor=") + templ + "\r";
        const std::size_t at = text.find(key);
        const std::size_t begin = at == std::string::npos ? at : text.rfind("[section.", at);
        if (begin == std::string::npos)
        {
            return false;
        }
        std::size_t end = text.find("\n[", at);
        end = end == std::string::npos ? text.size() : end + 1;
        int last = -1;
        for (std::size_t s = text.find("[section."); s != std::string::npos; s = text.find("[section.", s + 1))
        {
            const int n = std::atoi(text.c_str() + s + 9);
            last = n > last ? n : last;
        }
        // Take over the lines of the template, put in own values. If the entry is on the other half of the screen than
        // the template, the fly-in direction (transon) and the connecting line (stemleft/stemright) are mirrored.
        const bool right = std::atoi(pos.c_str()) >= 320;
        const std::size_t trans = text.find("transon=", begin);
        const bool templRight = trans < end && _strnicmp(text.c_str() + trans + 8, "RIGHT", 5) == 0;
        const bool mirror = right != templRight;
        std::string section = "[section." + std::to_string(last + 1) + "]\r\n";
        std::size_t line = text.find('\n', begin) + 1;
        while (line < end)
        {
            std::size_t next = text.find('\n', line);
            next = next == std::string::npos || next >= end ? end : next + 1;
            std::string l = text.substr(line, next - line);
            while (!l.empty() && (l.back() == '\r' || l.back() == '\n'))
            {
                l.pop_back();
            }
            line = next;
            if (l.empty())
            {
                continue;
            }
            if (!LineValue(l, "pos").empty())
            {
                l = "pos=" + pos;
            }
            else if (!LineValue(l, "accessor").empty())
            {
                l = std::string("accessor=") + accessor;
            }
            else if (!LineValue(l, "stringID").empty())
            {
                l = "stringID=" + std::to_string(labelId);
            }
            else if (!LineValue(l, "helptext").empty())
            {
                l = "helptext=" + std::to_string(helpId);
            }
            else if (!LineValue(l, "name").empty())
            {
                l = "name=ID_COMBOBOX";
            }
            else if (mirror && _strnicmp(l.c_str(), "stemleftheight=", 15) == 0)
            {
                l = "stemrightheight=" + l.substr(15);
            }
            else if (mirror && _strnicmp(l.c_str(), "stemrightheight=", 16) == 0)
            {
                l = "stemleftheight=" + l.substr(16);
            }
            else if (mirror && _strnicmp(l.c_str(), "transon=", 8) == 0)
            {
                l = right ? "transon=RIGHT" : "transon=LEFT";
            }
            section += l + "\r\n";
        }
        if (!text.empty() && text.back() != '\n')
        {
            text += "\r\n";
        }
        text += "\r\n" + section;
        return true;
    }

    void * __cdecl GameLoadHook(const char * path, unsigned pool)
    {
        void * block = g_origGameLoad(path, pool);
        if (!block || !path || !g_menuReady)
        {
            return block;
        }
        const char * templ = nullptr;
        const char * templTime = nullptr;
        const std::string * pos = nullptr;
        const std::string * posTime = nullptr;
        if (EndsWith(path, "location.lay"))
        {
            // Stairs: each line lower is 24 further out (left x -51, y +24: Track 152,47 · Direction 101,71 · Traffic 50,95 ·
            // Laps 9,119). Right records 326,47 · weather 377,71 · time of day 428,95; the connecting line (stemleftheight) has
            // the length of the left entry in that line: Direction 17, Traffic 13.
            templ = "Track1.Direction(SHORT)"; // same line on the left side
            templTime = "Track1.Traffic";
            pos = &g_posLocation;
            posTime = &g_posTimeLocation;
        }
        else if (EndsWith(path, "QuickRace.lay"))
        {
            templ = "Game.NumOpponents";
            templTime = templ;
            pos = &g_posQuick;
            posTime = &g_posTimeQuick;
        }
        if (!templ || (pos->empty() && posTime->empty()))
        {
            return block;
        }
        const int size = At<int>(block, static_cast<std::size_t>(-0xC));
        std::string text(static_cast<const char *>(block), static_cast<std::size_t>(size > 0 ? size : 0));
        bool changed = false;
        if (!pos->empty())
        {
            changed = BuildLayout(text, templ, *pos, "Track1.Weather", kStrLabel, kStrHelp) || changed;
        }
        if (!posTime->empty())
        {
            changed = BuildLayout(text, templTime, *posTime, "Track1.TimeOfDay", kStrTimeLabel, kStrTimeHelp) || changed;
        }
        if (!changed)
        {
            Log("Weather: %s: template %s not found or the entries are already there", path, templ);
            return block;
        }
        using AllocFn = void * (__cdecl *)(const char * name, int size, unsigned pool);
        using FreeFn = void (__cdecl *)(void * block);
        void * fresh = reinterpret_cast<AllocFn>(kMemAllocTag)(path, static_cast<int>(text.size()), pool);
        if (!fresh)
        {
            return block;
        }
        std::memcpy(fresh, text.data(), text.size());
        reinterpret_cast<FreeFn>(kMemFree)(block);
        Log("Weather: menu item put into %s (%d -> %u bytes)", path, size, static_cast<unsigned>(text.size()));
        return fresh;
    }

    float ReadFloat(const char * ini, const char * key, const char * fallback, float lo, float hi)
    {
        char text[32] = {};
        IniString("Weather", key, fallback, text, sizeof(text), ini);
        return std::fmax(lo, std::fmin(static_cast<float>(std::atof(text)), hi));
    }

    void ReadColour(const char * ini, const char * key, const char * fallback, float * rgb)
    {
        char text[32] = {};
        IniString("Weather", key, fallback, text, sizeof(text), ini);
        const unsigned long colour = std::strtoul(text, nullptr, 16);
        rgb[0] = ((colour >> 16) & 0xFF) / 255.0f;
        rgb[1] = ((colour >> 8) & 0xFF) / 255.0f;
        rgb[2] = (colour & 0xFF) / 255.0f;
    }

    std::string ReadString(const char * ini, const char * key, const char * fallback)
    {
        char text[64] = {};
        IniString("Weather", key, fallback, text, sizeof(text), ini);
        return text;
    }
}

namespace
{
    bool g_installed = false;

    // All values from [Weather] and [Wet]. The same on a reload (lfsp_weather::Reload).
    void ReadConfig(const char * ini)
    {
        g_stormOn = IniInt("Weather", "Storm", 1, ini) != 0;
        g_mode = IniInt("Weather", "Mode", 0, ini);
        g_mode = g_mode < 0 || g_mode > (g_stormOn ? 5 : 3) ? 0 : g_mode;
        g_randomStorm = IniInt("Weather", "RandomStorm", 1, ini) != 0;
        g_stormRain = ReadFloat(ini, "StormRain", "1.0", 0.0f, 1.0f);
        ReadColour(ini, "StormLight", "9CA4B4", g_stormWorld);
        ReadColour(ini, "StormSky", "7D879C", g_stormSky);
        ReadColour(ini, "ThunderLight", "7A8294", g_thunderWorld);
        ReadColour(ini, "ThunderSky", "5C6678", g_thunderSky);
        g_stormFog = ReadFloat(ini, "StormFog", "2.0", 1.0f, 8.0f);
        g_stormDropWind = ReadFloat(ini, "StormDropWind", "1.8", 0.0f, 5.0f);
        g_lightMin = ReadFloat(ini, "LightningMin", "6", 1.0f, 300.0f);
        g_lightMax = std::fmax(g_lightMin, ReadFloat(ini, "LightningMax", "20", 1.0f, 600.0f));
        g_lightWorld = ReadFloat(ini, "LightningWorld", "1.6", 0.0f, 10.0f);
        g_lightSky = ReadFloat(ini, "LightningSky", "2.5", 0.0f, 10.0f);
        g_thunderOn = IniInt("Weather", "Thunder", 1, ini) != 0;
        g_thunderMin = ReadFloat(ini, "ThunderDelayMin", "0.4", 0.0f, 10.0f);
        g_thunderMax = std::fmax(g_thunderMin, ReadFloat(ini, "ThunderDelayMax", "2.8", 0.0f, 10.0f));
        g_snowWhite = ReadFloat(ini, "SnowWhite", "0.25", 0.0f, 1.0f);
        g_snowDesat = ReadFloat(ini, "SnowDesaturate", "0.3", 0.0f, 1.0f);
        g_snowSlope = ReadFloat(ini, "SnowSlope", "0", 0.0f, 1.0f);
        ReadColour(ini, "SnowColour", "F0F5FF", g_snowColour);
        g_snowDebug = IniInt("Weather", "SnowDebug", 0, ini);
        g_gripOn = IniInt("Weather", "Grip", 1, ini) != 0;
        g_gripRain = ReadFloat(ini, "GripRain", "0.85", 0.3f, 1.0f);
        g_gripSnow = ReadFloat(ini, "GripSnow", "0.7", 0.3f, 1.0f);
        g_gripStorm = ReadFloat(ini, "GripStorm", "0.8", 0.3f, 1.0f);
        g_gripAi = IniInt("Weather", "GripAi", 1, ini) != 0;
        g_carSnowMax = ReadFloat(ini, "CarSnow", "0.5", 0.0f, 1.0f);
        g_carSnowTime = ReadFloat(ini, "CarSnowTime", "180", 1.0f, 3600.0f);
        g_carSnowMelt = ReadFloat(ini, "CarSnowMelt", "240", 1.0f, 3600.0f);
        g_carDrops = ReadFloat(ini, "CarDrops", "0.7", 0.0f, 1.0f);
        g_carWetTime = ReadFloat(ini, "CarWetTime", "15", 0.5f, 600.0f);
        g_carDryTime = ReadFloat(ini, "CarDryTime", "90", 0.5f, 3600.0f);
        g_carDryRoof = ReadFloat(ini, "CarDryRoofTime", "45", 0.5f, 3600.0f);
        g_carBlowTime = ReadFloat(ini, "CarDropBlowTime", "6", 0.0f, 60.0f);
        g_carGlassDry = ReadFloat(ini, "CarDropGlassDry", "2", 1.0f, 10.0f);
        g_carBlowFrom = ReadFloat(ini, "CarDropBlowFrom", "20", 0.0f, 70.0f);
        g_effMode = g_mode == 3 ? 0 : g_mode;
        g_nightGrade = IniInt("Weather", "NightGrade", 1, ini) != 0;
        {
            const unsigned long colour = std::strtoul(ReadString(ini, "NightLight", "38466F").c_str(), nullptr, 16);
            g_nightMul[0] = ((colour >> 16) & 0xFF) / 255.0f;
            g_nightMul[1] = ((colour >> 8) & 0xFF) / 255.0f;
            g_nightMul[2] = (colour & 0xFF) / 255.0f;
            g_nightTracks = ReadString(ini, "NightTracks", "monaco3");
            g_skyDarken = ReadFloat(ini, "SkyDarken", "0.6", 0.0f, 1.0f);
            g_lightBoost = ReadFloat(ini, "NightLightBoost", "1.6", 0.5f, 8.0f);
        }
        g_timeMode = IniInt("Weather", "TimeMode", 0, ini);
        g_timeMode = g_timeMode < 0 || g_timeMode > 3 ? 0 : g_timeMode;
        g_menu = IniInt("Weather", "Menu", 1, ini);
        g_posLocation = ReadString(ini, "MenuPosLocation", "377,71");
        g_posQuick = ReadString(ini, "MenuPosQuickRace", "");
        g_posTimeLocation = ReadString(ini, "MenuPosTimeLocation", "428,95");
        g_posTimeQuick = ReadString(ini, "MenuPosTimeQuickRace", "");
        g_rainAmount = ReadFloat(ini, "RainAmount", "0.8", 0.0f, 1.0f);
        g_snowAmount = ReadFloat(ini, "SnowAmount", "0.8", 0.0f, 1.0f);
        g_coverOn = IniInt("Weather", "Cover", 1, ini);
        g_coverFade = ReadFloat(ini, "CoverFade", "0.4", 0.0f, 10.0f);
        g_coverMin = ReadFloat(ini, "CoverMin", "0.3", 0.0f, 20.0f);
        g_coverMax = ReadFloat(ini, "CoverMax", "60", 1.0f, 500.0f);
        g_coverAhead = ReadFloat(ini, "CoverAhead", "0.7", 0.0f, 5.0f);
        g_dropsOn = IniInt("Weather", "Drops", 1, ini);
        g_dropCockpit = IniInt("Weather", "CarDropCockpit", 1, ini);
        g_dropWind = ReadFloat(ini, "DropWind", "0.5", -5.0f, 5.0f);
        g_dropSlide = ReadFloat(ini, "DropSlide", "0.04", 0.0f, 2.0f);
        g_dropSpread = ReadFloat(ini, "DropSpread", "0.25", 0.0f, 2.0f);
        g_windStart = ReadFloat(ini, "DropWindStart", "30", 0.0f, 400.0f);
        g_windFull = ReadFloat(ini, "DropWindFull", "150", 0.0f, 400.0f);
        g_logOn = IniInt("Weather", "Log", 0, ini);
        {
            auto wet = [ini](const char * key, const char * fallback, float lo, float hi)
            {
                char text[32] = {};
                IniString("Wet", key, fallback, text, sizeof(text), ini);
                return std::fmax(lo, std::fmin(static_cast<float>(std::atof(text)), hi));
            };
            g_wetOn = IniInt("Wet", "Enabled", 1, ini) != 0;
            g_gripWet = IniInt("Wet", "Grip", 1, ini) != 0;
            g_wetSpeed = wet("WetSpeed", "0.1", 0.001f, 10.0f);
            g_drySpeed = wet("DrySpeed", "0.02", 0.0001f, 10.0f);
            g_startWet = wet("StartWetness", "0.8", 0.0f, 1.0f);
            g_snowSpeed = wet("SnowSpeed", "0.01", 0.0001f, 10.0f);
            g_meltSpeed = wet("MeltSpeed", "0.005", 0.0001f, 10.0f);
            g_startSnow = wet("StartSnowCover", "0.6", 0.0f, 1.0f);
            g_wetLog = g_logOn != 0;
            Log("Weather: grip from wetness %d (fully from %.1f, else fixed by mode)", g_wetOn && g_gripWet ? 1 : 0, kGripFull);
            Log("Weather: wetness %d (wet %.3f/s, dry %.3f/s, start %.2f), snow cover (%.4f/s, melt %.4f/s, start %.2f), log %d",
                g_wetOn ? 1 : 0, g_wetSpeed, g_drySpeed, g_startWet, g_snowSpeed, g_meltSpeed, g_startSnow, g_wetLog ? 1 : 0);
        }
        Log("Weather: mode %d, time of day %d, menu %d, rain %.2f, snow %.2f, cover %d (%.1f s), drops %d (wind %.2f, %.0f-%.0f km/h, "
            "slide %.2f)",
            g_mode, g_timeMode, g_menu, g_rainAmount, g_snowAmount, g_coverOn, g_coverFade, g_dropsOn, g_dropWind, g_windStart,
            g_windFull, g_dropSlide);
        Log("Weather: thunderstorm light %.2f %.2f %.2f, sky %.2f %.2f %.2f", g_thunderWorld[0], g_thunderWorld[1], g_thunderWorld[2],
            g_thunderSky[0], g_thunderSky[1], g_thunderSky[2]);
        Log("Weather: storm %d (rain %.2f, light %.2f %.2f %.2f, sky %.2f %.2f %.2f, fog %.2f, airflow x%.2f), lightning %.0f-%.0f s "
            "(world %.2f, sky %.2f), thunder %d (%.1f-%.1f s), snow white %.2f (desaturate %.2f, slope %.2f, test %d)",
            g_stormOn ? 1 : 0, g_stormRain, g_stormWorld[0], g_stormWorld[1], g_stormWorld[2], g_stormSky[0], g_stormSky[1], g_stormSky[2],
            g_stormFog, g_stormDropWind, g_lightMin, g_lightMax, g_lightWorld, g_lightSky, g_thunderOn ? 1 : 0, g_thunderMin, g_thunderMax,
            g_snowWhite, g_snowDesat, g_snowSlope, g_snowDebug);
        Log("Weather: grip %d (rain %.2f, snow %.2f, storm %.2f, AI %d), car: snow %.2f (%.0f s, melt %.0f s), drops %.2f "
            "(wet %.0f s, dry %.0f s, under a roof %.0f s, airflow %.2f s at 80 km/h from %.0f km/h, glass %.1f times slower)",
            g_gripOn ? 1 : 0, g_gripRain, g_gripSnow, g_gripStorm, g_gripAi ? 1 : 0, g_carSnowMax, g_carSnowTime, g_carSnowMelt,
            g_carDrops, g_carWetTime, g_carDryTime, g_carDryRoof, g_carBlowTime, g_carBlowFrom, g_carGlassDry);
    }
}

void lfsp_weather::Install(const char * ini, LogFn log)
{
    Log = log;
    g_ini = ini;
    if (!IniInt("Weather", "Enabled", 1, ini))
    {
        Log("Weather: off");
        return;
    }
    g_installed = true;
    ReadConfig(ini);
    BuildWeatherList();

    static const unsigned char kSkyBytes[] = { 0x51, 0x56, 0x8B, 0xF1, 0x8B, 0x46, 0x50 };
    PatchJump("rain (Sky_InterpLerp18)", kSkyRain, kSkyBytes, sizeof(kSkyBytes), reinterpret_cast<void *>(&SkyRainHook));
    PatchJump("snow (Sky_InterpLerp20)", kSkySnow, kSkyBytes, sizeof(kSkyBytes), reinterpret_cast<void *>(&SkySnowHook));
    if (g_dropsOn)
    {
        PatchCall("windscreen drops", kDropsTickCall, kDropsTick, reinterpret_cast<void *>(&DropsTickHook));
    }
    if (g_dropCockpit)
    {
        PatchCall("windscreen drops in the cockpit (CarDropCockpit, B2)", kShieldCall, kShieldDraw, reinterpret_cast<void *>(&ShieldDrawHook));
    }
    if (g_gripOn)
    {
        static const unsigned char kGripBytes[] = { 0x83, 0xEC, 0x08, 0x53, 0x55 };
        static const unsigned char kPlanBytes[] = { 0x55, 0x8B, 0xEC, 0x83, 0xEC, 0x3C };
        InstallHook("grip (Sim_UpdateWheelGrip)", kWheelGrip, kGripBytes, sizeof(kGripBytes),
                    reinterpret_cast<void *>(&WheelGripHook), reinterpret_cast<void **>(&g_origWheelGrip));
        if (g_gripAi)
        {
            InstallHook("AI speed (AI_PlanRaceSpeed)", kPlanRaceSpeed, kPlanBytes, sizeof(kPlanBytes),
                        reinterpret_cast<void *>(&PlanSpeedHook), reinterpret_cast<void **>(&g_origPlanSpeed));
        }
    }
    if (true) // always: the choice can change in the menu
    {
        static const unsigned char kSelectBytes[] = { 0x83, 0xEC, 0x10, 0x8B, 0x44, 0x24, 0x14 };
        InstallHook("race start spec (random, time of day)", kSelectSpec, kSelectBytes, sizeof(kSelectBytes),
                    reinterpret_cast<void *>(&SelectSpecHook), reinterpret_cast<void **>(&g_origSelectSpec));
    }
    {
        static const unsigned char kClearBytes[] = { 0xC6, 0x05, 0x28, 0x8A, 0x62, 0x00, 0x00 };
        static void * dummy = nullptr;
        InstallHook("clear the night flag", 0x4B68E7, kClearBytes, sizeof(kClearBytes),
                    reinterpret_cast<void *>(&ClearNightHook), &dummy);
    }
    if (g_menu)
    {
        static const unsigned char kGetStringBytes[] = { 0x53, 0x8B, 0x5C, 0x24, 0x08, 0x56, 0x57 };
        static const unsigned char kGameLoadBytes[] = { 0xA0, 0x70, 0xF3, 0x6A, 0x00 };
        const bool init = PatchSlot("FEdaTrack Initialize", kTrackVtable, kTrackInit,
                                    reinterpret_cast<void *>(&TrackInitHook));
        const bool cleanup = init && PatchSlot("FEdaTrack Cleanup", kTrackVtable + 8, kTrackCleanup,
                                               reinterpret_cast<void *>(&TrackCleanupHook));
        const bool texts = cleanup && InstallHook("FE texts", kGetString, kGetStringBytes, sizeof(kGetStringBytes),
                                                  reinterpret_cast<void *>(&GetStringHook),
                                                  reinterpret_cast<void **>(&g_origGetString));
        g_menuReady = texts && InstallHook("layout load", kGameLoad, kGameLoadBytes, sizeof(kGameLoadBytes),
                                           reinterpret_cast<void *>(&GameLoadHook),
                                           reinterpret_cast<void **>(&g_origGameLoad));
        if (cleanup && !g_menuReady)
        {
            Log("Weather: menu item missing (hook failed), the accessor is made anyway");
        }
    }
}

// Night darkening for dx11z (doc/PLAN.md 15.1): factor per colour channel for the world. 1 = active (race, "night" on
// a track that the game shows by day), 0 = do nothing.
extern "C" __declspec(dllexport) int LfspNightGrade(float * rgb)
{
    if (!lfsp_weather::NightGradeActive(rgb))
    {
        return 0;
    }
    return 1;
}

void lfsp_weather::NoteFrontend()
{
    g_rollFresh = true;
}

// [General] ReloadKey: read the numbers again. Menu choice (Mode, TimeMode), menu items and switches that need hooks
// (Storm, Drops, Grip, GripAi) stay until the restart.
void lfsp_weather::Reload()
{
    if (!g_installed)
    {
        return;
    }
    const bool stormOn = g_stormOn, gripOn = g_gripOn, gripAi = g_gripAi;
    const int mode = g_mode, timeMode = g_timeMode, effMode = g_effMode, menu = g_menu, drops = g_dropsOn;
    const std::string posL = g_posLocation, posQ = g_posQuick, posTL = g_posTimeLocation, posTQ = g_posTimeQuick;
    ReadConfig(g_ini.c_str());
    g_stormOn = stormOn;
    g_gripOn = gripOn;
    g_gripAi = gripAi;
    g_mode = mode;
    g_timeMode = timeMode;
    g_effMode = effMode;
    g_menu = menu;
    g_dropsOn = drops;
    g_posLocation = posL;
    g_posQuick = posQ;
    g_posTimeLocation = posTL;
    g_posTimeQuick = posTQ;
    Log("Weather: values read again (mode, time of day, menu and switches stay)");
}

// For the roofs of the opponents (lfsp.cpp, OpponentRoofs 1): 1 = wet, snow or night, 0 = dry by day,
// -1 = weather of this race not queried yet. Without [Weather] only by the night flag of the track.
int lfsp_weather::RoofHint()
{
    const bool night = g_nightForce == 1 || *reinterpret_cast<const unsigned char *>(0x628A28) != 0;
    if (!g_installed)
    {
        return night ? 1 : 0;
    }
    if (!g_skySampled)
    {
        return -1;
    }
    const bool wet = g_effMode == 1 || g_effMode == 2 || StormMode(g_effMode) || g_preRain >= 0.2f || g_preSnow >= 0.2f;
    return wet || night ? 1 : 0;
}

bool lfsp_weather::NightGradeActive(float * rgb)
{
    if (!g_nightActive || *reinterpret_cast<const int *>(kFeGlobal) != 0)
    {
        return false;
    }
    std::memcpy(rgb, g_nightMul, sizeof(g_nightMul));
    return true;
}

// dx11z: 1 if "night" applies in the race on a track that the game itself shows by day. The night flag is set there,
// but the track layers for the headlight light (LayerVertexLight) are missing; dx11z then takes the day path.
extern "C" __declspec(dllexport) int LfspNightSynthetic()
{
    return lfsp_weather::NightSynthetic() ? 1 : 0;
}

bool lfsp_weather::NightSynthetic()
{
    return g_nightSynthetic && *reinterpret_cast<const int *>(kFeGlobal) == 0;
}

// dx11z (build 9e): 3 values each for world, sky, light sprites. 1 = darkening active.
extern "C" __declspec(dllexport) int LfspNightGradeEx(float * out)
{
    return lfsp_weather::NightGradeEx(out) ? 1 : 0;
}

bool lfsp_weather::NightGradeEx(float * out)
{
    float world[3] = {};
    if (!NightGradeActive(world))
    {
        return false;
    }
    for (int i = 0; i < 3; ++i)
    {
        out[i] = world[i];
        out[3 + i] = 1.0f + (world[i] - 1.0f) * g_skyDarken; // sky: only a part of the world factor, stays bluish
        out[6 + i] = g_lightBoost;
    }
    return true;
}

// dx11z (weather w1): once per frame. out[0…2] factor world, [3…5] factor sky (storm, flash), [6] fog exponent,
// [7] snow white (0 = off), [8] desaturate, [9] slope (0 even … 1 only surfaces facing up), [10] test picture,
// [11…13] snow colour, [14] flash 0…1, [15] mode. 1 = something of it is active.
extern "C" __declspec(dllexport) int LfspWeatherFx(float * out)
{
    return lfsp_weather::WeatherFx(out) ? 1 : 0;
}

bool lfsp_weather::WeatherFx(float * out)
{
    for (int i = 0; i < 16; ++i)
    {
        out[i] = i < 6 ? 1.0f : 0.0f;
    }
    out[6] = 1.0f;
    out[15] = static_cast<float>(g_effMode);
    if (Log == nullptr || *reinterpret_cast<const int *>(kFeGlobal) != 0)
    {
        g_flashNext = 0;
        return false;
    }
    bool active = false;
    if (StormMode(g_effMode))
    {
        active = true;
        const bool thunder = g_effMode == 5;
        for (int i = 0; i < 3; ++i)
        {
            out[i] = thunder ? g_thunderWorld[i] : g_stormWorld[i];
            out[3 + i] = thunder ? g_thunderSky[i] : g_stormSky[i];
        }
        out[6] = g_stormFog;
    }
    if (g_effMode == 5 && (g_lightWorld > 0.0f || g_lightSky > 0.0f))
    {
        const DWORD now = timeGetTime();
        if (g_flashNext == 0)
        {
            g_flashNext = now + static_cast<DWORD>(1000.0f * (g_lightMin + (g_lightMax - g_lightMin) * Roll(1000) / 999.0f));
        }
        else if (static_cast<int>(now - g_flashNext) >= 0)
        {
            // New flash: 1 to 3 pulses, the first is the brightest
            g_flashStart = now;
            g_pulseCount = 1 + static_cast<int>(Roll(3));
            float at = 0.0f;
            for (int i = 0; i < g_pulseCount; ++i)
            {
                g_pulses[i].at = at;
                g_pulses[i].amp = i == 0 ? 1.0f : 0.45f + 0.45f * Roll(100) / 99.0f;
                at += 0.07f + 0.12f * Roll(100) / 99.0f;
            }
            g_flashNext = now + static_cast<DWORD>(1000.0f * (g_lightMin + (g_lightMax - g_lightMin) * Roll(1000) / 999.0f));
            if (g_thunderOn)
            {
                // Ticks until the thunder (64 per second): Snd_QueueThunder waits 0x87 − deduction ticks, Snd_PlayQueued
                // (Snd_RaceTick) preloads the sample during the wait and then plays it.
                const float delay = g_thunderMin + (g_thunderMax - g_thunderMin) * Roll(1000) / 999.0f;
                const int ticks = static_cast<int>(delay * 64.0f) + 2;
                using ThunderFn = void (__cdecl *)(int reduction, int pan);
                reinterpret_cast<ThunderFn>(kQueueThunder)(0x87 - ticks, static_cast<int>(Roll(65536)));
            }
            if (g_logOn)
            {
                Log("Weather: flash (%d pulses), next in %.1f s", g_pulseCount, (g_flashNext - now) / 1000.0f);
            }
        }
        const float t = (now - g_flashStart) / 1000.0f;
        float flash = 0.0f;
        for (int i = 0; i < g_pulseCount; ++i)
        {
            const float d = t - g_pulses[i].at;
            if (d >= 0.0f && d < 0.6f)
            {
                flash = std::fmax(flash, g_pulses[i].amp * std::exp(-d / 0.07f));
            }
        }
        if (flash > 0.002f)
        {
            out[14] = flash;
            for (int i = 0; i < 3; ++i)
            {
                out[i] *= 1.0f + g_lightWorld * flash;
                out[3 + i] *= 1.0f + g_lightSky * flash;
            }
        }
    }
    // Snow white with snow from the menu or on a snow track (weather track), not in rain or storm
    const float snow = g_effMode == 2 ? 1.0f : g_effMode == 0 ? std::fmin(g_rawSnow * 2.0f, 1.0f) : 0.0f;
    if (g_snowWhite > 0.0f && snow > 0.0f)
    {
        active = true;
        out[7] = g_snowWhite * snow;
        out[8] = g_snowDesat * snow;
        out[9] = g_snowSlope;
        out[10] = static_cast<float>(g_snowDebug);
        out[11] = g_snowColour[0];
        out[12] = g_snowColour[1];
        out[13] = g_snowColour[2];
    }
    return active;
}

// dx11z (weather w2): once per frame, for the reflection pass of the cars. out[0] snow on the car 0…1, [1] drops
// (density × wetness) 0…1, [2] time in seconds (drops appear and fade), [3] SnowDebug, [4…7] free. 1 = something active.
extern "C" __declspec(dllexport) int LfspWeatherCar(float * out)
{
    return lfsp_weather::WeatherCar(out) ? 1 : 0;
}

bool lfsp_weather::WeatherCar(float * out)
{
    for (int i = 0; i < 8; ++i)
    {
        out[i] = 0.0f;
    }
    if (Log == nullptr || *reinterpret_cast<const int *>(kFeGlobal) != 0)
    {
        g_carTick = 0;
        return false;
    }
    const DWORD now = timeGetTime();
    const float dt = g_carTick ? std::fmin((now - g_carTick) / 1000.0f, 0.5f) : 0.0f;
    g_carTick = now;
    // Snow falls (menu or snow track): rises up to CarSnow; else it melts, twice as fast in rain
    const bool snowing = g_lastSnow > 0.05f;
    const bool raining = g_lastRain > 0.05f;
    if (g_carSnowMax > 0.0f)
    {
        if (snowing)
        {
            g_carSnow = std::fmin(g_carSnow + dt * g_carSnowMax / g_carSnowTime * std::fmin(g_lastSnow / 0.5f, 1.5f), g_carSnowMax);
        }
        else
        {
            g_carSnow = std::fmax(g_carSnow - dt * g_carSnowMax / g_carSnowMelt * (raining ? 2.0f : 1.0f), 0.0f);
        }
    }
    // B2c (REFLEXION-WETTER.md 15.3s): without rain, also under cover (tunnel, bridge: g_lastRain holds g_cover),
    // no new drops come: the drop clock stands (no new life cycle of the beads), the density sinks.
    // The airflow blows them away from CarDropBlowFrom, strength like the dynamic pressure, square in the speed: rate
    // 1/CarDropBlowTime at 80 km/h, at most three times. Plus drying in CarDryTime, under cover (g_cover) in
    // CarDryRoofTime. Glass dries CarDropGlassDry times slower (both parts). Defaults 20 km/h, 6 s, glass x2 (2026-12-24,
    // before 1.1 s: at 80 km/h 10 % after 2.3 s, which looked like switching off): under a roof the paint has 10 % left
    // after about 10 s at 80 km/h and 4 s at 120 km/h, the glass after 19 s and 8.5 s, standing 40 s and 80 s. In dx11z
    // every bead fades and shrinks on its own threshold.
    // Speed = camera (cover probe), else that of the game's windscreen drops.
    const float vx = g_coverHave ? g_coverVel[0] : 0.0f;
    const float vz = g_coverHave ? g_coverVel[2] : 0.0f;
    const float kmh = (g_coverHave ? std::sqrt(vx * vx + vz * vz) : g_speed) * 3.6f;
    if (g_carDrops > 0.0f)
    {
        if (raining)
        {
            g_carWet = std::fmin(g_carWet + dt / g_carWetTime, 1.0f);
            g_carWetGlass = std::fmin(g_carWetGlass + dt / g_carWetTime, 1.0f);
        }
        else
        {
            float blow = 0.0f;
            if (g_carBlowTime > 0.0f)
            {
                const float x = std::fmax(kmh - g_carBlowFrom, 0.0f) / (80.0f - g_carBlowFrom);
                blow = std::fmin(x * x, 3.0f) / g_carBlowTime;
            }
            const float dry = (1.0f - g_cover) / g_carDryTime + g_cover / g_carDryRoof;
            g_carWet = std::fmax(g_carWet - dt * dry, 0.0f) * std::exp(-dt * blow);
            g_carWetGlass = std::fmax(g_carWetGlass - dt * dry / g_carGlassDry, 0.0f) * std::exp(-dt * blow / g_carGlassDry);
        }
        if (raining != g_carRainPrev && dt > 0.0f)
        {
            Log("Car drops (B2c): %s, wetness %.2f (glass %.2f), %.0f km/h, rain %.2f, cover %.2f", raining ? "rain again" : "no rain",
                g_carWet, g_carWetGlass, kmh, g_lastRain, g_cover);
            g_carDryLogged = raining;
        }
        if (!raining && !g_carDryLogged && g_carWetGlass < 0.1f)
        {
            Log("Car drops (B2c): glass below 10 %% wetness (paint %.2f), %.0f km/h", g_carWet, kmh);
            g_carDryLogged = true;
        }
        g_carRainPrev = raining;
    }
    if (raining)
    {
        g_carDropClock = std::fmod(g_carDropClock + dt, 3600.0f);
    }
    out[0] = g_carSnow;
    out[1] = g_carDrops * g_carWet;
    out[2] = g_carDropClock;
    out[3] = static_cast<float>(g_snowDebug); // 3 = test picture "up" on the car (dx11z)
    out[4] = g_carDrops * g_carWetGlass;      // drops on glass (dries slower)
    out[5] = 1.0f;                            // marks out[4] for dx11z
    return out[0] > 0.0f || out[1] > 0.0f || out[4] > 0.0f || g_snowDebug == 3;
}

// dx11z (16.1): once per frame. out[0] rain, [1] snow (after menu/storm, before the cover), [2] wetness of the track 0…1,
// [3] snow cover 0…1, [4] cover above the camera (0 open, 1 roof), [5] wind strength (0, storm: StormDropWind),
// [6] free, [7] time since the race start in s (game tick). 1 = [Wet] Enabled and in the race.
extern "C" __declspec(dllexport) int LfspWeatherState(float * out)
{
    return lfsp_weather::WeatherState(out) ? 1 : 0;
}

bool lfsp_weather::WeatherState(float * out)
{
    for (int i = 0; i < 8; ++i)
    {
        out[i] = 0.0f;
    }
    if (Log == nullptr || !g_wetOn || g_wetStep < 0 || *reinterpret_cast<const int *>(kFeGlobal) != 0)
    {
        return false;
    }
    out[0] = g_preRain;
    out[1] = g_preSnow;
    out[2] = g_wetness;
    out[3] = g_snowCover;
    out[4] = g_cover;
    out[5] = StormMode(g_effMode) ? g_stormDropWind : 0.0f;
    out[7] = (g_wetStep - g_wetStartStep) / 64.0f;
    return true;
}

// A tunnel, a bridge or another surface of the track above this place: its road stays dry in the rain (tiresmoke.cpp).
bool lfsp_weather::RoofAbove(const float * pos)
{
    CoverProbe probe;
    std::memcpy(probe.pos, pos, sizeof(probe.pos));
    ProbeCover(probe);
    return probe.valid && probe.covered;
}

// Height of the nearest road or ground below this place (skidmarks.cpp).
bool lfsp_weather::GroundBelow(const float * pos, float * height)
{
    CoverProbe probe;
    std::memcpy(probe.pos, pos, sizeof(probe.pos));
    ProbeCover(probe);
    if (!probe.valid || !probe.haveGround)
    {
        return false;
    }
    *height = probe.ground;
    return true;
}

// The exports must match the types in lfsp_api.h that dx11z uses.
static_assert(std::is_same_v<decltype(&LfspNightGrade), LfspNightGradeFn>);
static_assert(std::is_same_v<decltype(&LfspNightSynthetic), LfspNightSyntheticFn>);
static_assert(std::is_same_v<decltype(&LfspNightGradeEx), LfspNightGradeExFn>);
static_assert(std::is_same_v<decltype(&LfspWeatherFx), LfspWeatherFxFn>);
static_assert(std::is_same_v<decltype(&LfspWeatherCar), LfspWeatherCarFn>);
static_assert(std::is_same_v<decltype(&LfspWeatherState), LfspWeatherStateFn>);
