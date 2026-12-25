// lfsp.asi – LFSP (Love for Speed Porsche, until v6a nfsp_carparts.asi): extensions for Need for Speed Porsche.
// Target: Porsche.exe v3.5 (TimeDateStamp 0x393C2E8F). Background: doc/FENSTER-VERDECK.md (local docs).
// Own inline hooks without other libraries; every hook site is checked against its bytes before writing.
// This file: start-up (Init installs all hooks), shared helpers (log, byte patches, car list) and the exports
// for dx11z and nfs5_enhanced (lfsp_api.h).

#include "lfsp_internal.h"

#include "../drivers/dx11/src/log_writer.h"

namespace lfsp
{
    // Old game address -> current address (moved or unchanged). For all fixed addresses in LFSP that lie in a
    // moved area (list of all cars 0x5E8B34, descriptions from 0x65808C).
    std::uintptr_t CarAddr(std::uintptr_t addr)
    {
        for (std::uint32_t r = 0; r < kCarLimitRegionCount; ++r)
        {
            if (g_carLimitNew[r] && addr >= kCarLimitRegionStart[r] && addr < kCarLimitRegionEnd[r])
            {
                return reinterpret_cast<std::uintptr_t>(g_carLimitNew[r]) + (addr - kCarLimitRegionStart[r]);
            }
        }
        return addr;
    }

    // Car number i from the list of all cars (0x5E8B34, counter 0x5E8B58), nullptr outside
    unsigned char * CarAt(std::uint32_t i)
    {
        if (i >= static_cast<std::uint32_t>(g_maxCars))
        {
            return nullptr;
        }
        return reinterpret_cast<unsigned char **>(CarAddr(kCarList))[i];
    }

    // The log also comes from SimTrace, StateLog and Coverage (own threads). A thread of the writer waits for the disk, not the
    // game: one line in the race once took 15 ms.
    dx11z::LogWriter g_logWriter;
    bool g_logOpen = false;

    // A line is put together completely first, so that lines of different threads do not mix.
    void Log(const char * fmt, ...)
    {
        if (!g_logOpen)
        {
            return;
        }
        char stack[1024];
        int head = std::snprintf(stack, sizeof(stack), "[%10lu] ", GetTickCount());
        head = head < 0 ? 0 : head;
        va_list args;
        va_start(args, fmt);
        va_list copy;
        va_copy(copy, args);
        const int body = std::vsnprintf(stack + head, sizeof(stack) - static_cast<std::size_t>(head), fmt, args);
        va_end(args);
        std::vector< char > big;
        const char * text = stack;
        if (body > 0 && static_cast<std::size_t>(head + body) + 2 > sizeof(stack))
        {
            big.resize(static_cast<std::size_t>(head + body) + 2);
            std::memcpy(big.data(), stack, static_cast<std::size_t>(head));
            std::vsnprintf(big.data() + head, big.size() - static_cast<std::size_t>(head), fmt, copy);
            text = big.data();
        }
        va_end(copy);
        g_logWriter.Write(text);
    }

    bool InFrontend()
    {
        return *reinterpret_cast<int *>(kFeGlobal) != 0;
    }

    // Clock of the LFSP animations (roof, windows, high beam) in ms. GetTickCount (and kGameTime, which only calls
    // GetTickCount) jumps in steps of 15.6 ms, at 240 fps that is only about every 4th frame. This clock uses
    // QueryPerformanceCounter and stands still in the race as soon as Sim_gStepCount (64 Hz) stops counting
    // (pause menu; replays keep counting, weather.cpp). In the menu it always runs.
    double AnimNowMs()
    {
        static LARGE_INTEGER freq = {};
        static LARGE_INTEGER last = {};
        static double clock = 0.0;
        static double real = 0.0;
        static double stepAt = 0.0; // real time when Sim_gStepCount last counted on
        static int step = 0;
        LARGE_INTEGER now;
        QueryPerformanceCounter(&now);
        if (freq.QuadPart == 0)
        {
            QueryPerformanceFrequency(&freq);
            last = now;
        }
        const double dt = static_cast<double>(now.QuadPart - last.QuadPart) * 1000.0 / static_cast<double>(freq.QuadPart);
        last = now;
        real += dt;
        if (InFrontend())
        {
            clock += dt;
            return clock;
        }
        const int cur = *reinterpret_cast<const int *>(kSimStepCount);
        if (cur != step)
        {
            step = cur;
            stepAt = real;
        }
        if (real - stepAt < 50.0) // room for three game ticks
        {
            clock += std::fmin(dt, 100.0);
        }
        return clock;
    }

    // ---- Byte patch: only if the original bytes match (lfsp_hook.h) ----
    bool PatchBytes(const char * name, std::uintptr_t target, const unsigned char * expected,
                    const unsigned char * replacement, std::size_t size)
    {
        return lfsp_hook::PatchBytes(&Log, "", name, target, expected, replacement, size);
    }
    // ---- Jump into own code and inline hook: only if the original bytes match (lfsp_hook.h) ----
    bool PatchJump(const char * name, std::uintptr_t target, const unsigned char * expected, std::size_t size, void * dest)
    {
        return lfsp_hook::PatchJump(&Log, "", name, target, expected, size, dest);
    }

    bool InstallHook(const char * name, std::uintptr_t target, const unsigned char * expected, std::size_t size,
                     void * detour, void ** original)
    {
        return lfsp_hook::InstallHook(&Log, "", name, target, expected, size, detour, original);
    }

    void Init(HMODULE self)
    {
        char path[MAX_PATH] = {};
        GetModuleFileNameA(self, path, MAX_PATH);
        std::string base = path;
        base.erase(base.find_last_of('.'));
        g_logOpen = g_logWriter.Open(base + ".log");
        Log("LFSP v9z started");

        auto * exe = reinterpret_cast<unsigned char *>(GetModuleHandleA(nullptr));
        const auto * dos = reinterpret_cast<IMAGE_DOS_HEADER *>(exe);
        const auto * nt = reinterpret_cast<IMAGE_NT_HEADERS32 *>(exe + dos->e_lfanew);
        if (nt->FileHeader.TimeDateStamp != kExpectedTimestamp)
        {
            Log("Wrong Porsche.exe (TimeDateStamp 0x%08X), no hooks", nt->FileHeader.TimeDateStamp);
            return;
        }
        // LFSP takes all addresses as they are in the file (nfs5_enhanced relocates them)
        if (reinterpret_cast<std::uintptr_t>(exe) != 0x400000)
        {
            Log("Porsche.exe is at %08X instead of 00400000 (forced ASLR), no hooks",
                static_cast<unsigned>(reinterpret_cast<std::uintptr_t>(exe)));
            return;
        }

        g_iniPath = base + ".ini";
        lfsp_ini::Begin(g_iniPath.c_str(), &Log);
        Log("INI: %s", g_iniPath.c_str());
        LoadConfig(g_iniPath);
        // 12.4: before all other changes and before the game uses the tables
        InstallCarLimit();
        InstallReplayGuard();
        StartSimTrace(base);
        InstallForceCops();
        lfsp_weather::Install((base + ".ini").c_str(), &Log);
        StartStateLog();
        g_soundDir = base.substr(0, base.find_last_of("\\/") + 1);
        lfsp_coverage::Install((base + ".ini").c_str(), g_soundDir.c_str(), &Log);

        static const unsigned char kLoadBytes[]    = { 0x81, 0xEC, 0xB4, 0x00, 0x00, 0x00 };
        static const unsigned char kUpdateBytes[]  = { 0x55, 0x8B, 0xEC, 0x81, 0xEC, 0x8C, 0x00, 0x00, 0x00 };
        InstallHook("model load", kModelLoad, kLoadBytes, sizeof(kLoadBytes),
                    reinterpret_cast<void *>(&HookLoad), reinterpret_cast<void **>(&g_origLoad));
        InstallHook("model update", kModelUpdate, kUpdateBytes, sizeof(kUpdateBytes),
                    reinterpret_cast<void *>(&HookUpdate), reinterpret_cast<void **>(&g_origUpdate));
        InstallExhaustSmoke();
        InstallSkidMarks();
        static const unsigned char kBuildGeoBytes[] = { 0x83, 0xEC, 0x1C, 0x53, 0x8B, 0xD9 };
        InstallHook("geometry build", kBuildGeo, kBuildGeoBytes, sizeof(kBuildGeoBytes),
                    reinterpret_cast<void *>(&HookBuildGeo), reinterpret_cast<void **>(&g_origBuildGeo));

        // phase 12: measure the traffic
        if (g_trafficMeasure || g_forceCops)
        {
            InstallTrafficMeasure();
        }
        // 12.2: traffic cars per menu level
        if (g_trafficCount[1] != 2 || g_trafficCount[2] != 5 || g_trafficCount[3] != 7)
        {
            InstallTrafficCount();
        }
        // 12.4g: waiting time when cars are put in, and the number of traffic cars driving at the same time
        if (g_maxCars > kGameCars || g_trafficActive != 5)
        {
            InstallTrafficSpawn();
        }
        // 12.7: traffic does not overtake over the oncoming lane
        if (!g_trafficOvertake)
        {
            InstallTrafficOvertake();
        }
        // 12.7b: traffic keeps a gap to the car in front
        if (g_trafficFollowGap > 0)
        {
            InstallTrafficFollowGap();
        }
        // 12.8: paints of the traffic
        if (!g_trafficColours.empty())
        {
            InstallTrafficColours();
        }
        // 12.3: random traffic models
        if (g_trafficMeasure || g_trafficRandom || g_trafficPorsches > 0)
        {
            InstallTrafficModels();
        }

        // Engine sound with the TV camera (type 12): Snd_UpdateCarEngine only uses the far reaching damping of the
        // replay in mode [0x5E99F4] >= 2; in the race (Cinematic) the engine otherwise falls off with
        // 2048 / (distance + 2), the tires (Snd_PlayCollision) with 8192 / (distance + 1). Type 12 only exists in the
        // race through Cinematic, so the mode test (jl) is removed completely.
        if (g_engineRoofBoost > 0.0f || g_engineWindowBoost > 0.0f)
        {
            static const unsigned char kVoiceBytes[] = { 0x55, 0x8B, 0xEC, 0x83, 0xEC, 0x1C };
            InstallHook("engine sound", 0x4AC780, kVoiceBytes, sizeof(kVoiceBytes),
                        reinterpret_cast<void *>(&HookEngineVoice), reinterpret_cast<void **>(&g_origEngineVoice));
        }
        if (g_cineEngine)
        {
            static const unsigned char kOld[] = { 0x7C, 0x1A };
            static const unsigned char kNew[] = { 0x90, 0x90 };
            PatchBytes("Cinematic engine sound", 0x4AA083, kOld, kNew, sizeof(kOld));
        }
        if (g_tvSoundDist > 0.0f)
        {
            static const unsigned char kListener[] = { 0x81, 0xEC, 0x84, 0x00, 0x00, 0x00 };
            InstallHook("TV camera listener", 0x4654A0, kListener, sizeof(kListener),
                        reinterpret_cast<void *>(&HookCamListener), reinterpret_cast<void **>(&g_origCamListener));
            // Turn off the special curves for type 12: the jne after "cmp word [0x627F3C], 0xC" becomes jmp.
            struct TvJump { const char * name; std::uintptr_t at; unsigned char rel; };
            static const TvJump kJumps[] = {
                { "TV sound engine", 0x4AA07A, 0x23 },     // Snd_UpdateCarEngine: Motorkurve
                { "TV sound rolling", 0x4AA3BC, 0x26 },    // Snd_UpdateCarEngine: rolling sound
                { "TV sound crash", 0x4A93D8, 0x1C },  // Snd_PlayCollision
                { "TV sound horn", 0x4AAC18, 0x1C },      // Snd_PlayHorn
                { "sound opponents type 11", 0x4AA97E, 0x10 }, // Snd_UpdateNearCarEngine: 4096 / (d + 1) only for type 11
            };
            for (const TvJump & j : kJumps)
            {
                const unsigned char oldJ[] = { 0x75, j.rel };
                const unsigned char newJ[] = { 0xEB, j.rel };
                PatchBytes(j.name, j.at, oldJ, newJ, sizeof(oldJ));
            }
            // Snd_UpdateCarEngine divides the engine level by the Doppler factor for type 12 (about ±1.5 dB at 60 m/s,
            // flips when passing). The pitch keeps the Doppler, only this level branch is dropped.
            // Code: "jnz divide" (argument [ebp+20], type 12), else "cmp word [0x627F3C], 0Bh; jnz on" (camera type
            // 11). The jump to 0x4AA415 skips the division in both cases, so also for camera type 11.
            static const unsigned char kDopOld[] = { 0x75, 0x0A };
            static const unsigned char kDopNew[] = { 0xEB, 0x15 };
            PatchBytes("sound Doppler level", 0x4AA3FE, kDopOld, kDopNew, sizeof(kDopOld));
        }

        if (g_sprayColour >= 0)
        {
            static const unsigned char kLoad[] = { 0x81, 0xEC, 0x34, 0x02, 0x00, 0x00 };
            InstallHook("spray colour", kLoadParticles, kLoad, sizeof(kLoad), reinterpret_cast<void *>(&HookLoadParticles),
                        reinterpret_cast<void **>(&g_origLoadParticles));
        }

        // 11.1/11.2: camera (tick for Cinematic and keys, view build for Action, camera key for the change)
        if (g_cineInCycle || g_cineKey || g_action || g_cockpitFov > 0.0f || g_replayMinFov > 0.0f)
        {
            static const unsigned char kCamTickBytes[]  = { 0xA0, 0x40, 0x7F, 0x62, 0x00 };
            static const unsigned char kCamViewBytes[]  = { 0x81, 0xEC, 0xA0, 0x00, 0x00, 0x00 };
            static const unsigned char kCamCycleBytes[] = { 0x53, 0x56, 0x57, 0x8B, 0x7C, 0x24, 0x10 };
            InstallHook("camera tick", kCamTick, kCamTickBytes, sizeof(kCamTickBytes),
                        reinterpret_cast<void *>(&HookCamTick), reinterpret_cast<void **>(&g_origCamTick));
            InstallHook("camera view", kCamView, kCamViewBytes, sizeof(kCamViewBytes),
                        reinterpret_cast<void *>(&HookCamView), reinterpret_cast<void **>(&g_origCamView));
            InstallHook("camera key", kCamCycle, kCamCycleBytes, sizeof(kCamCycleBytes),
                        reinterpret_cast<void *>(&HookCamCycle), reinterpret_cast<void **>(&g_origCamCycle));
            static const unsigned char kCamPauseBytes[] = { 0x83, 0xEC, 0x30, 0xA1, 0x10, 0xF7, 0x5C, 0x00 };
            InstallHook("camera with an open dialog", kCamPause, kCamPauseBytes, sizeof(kCamPauseBytes),
                        reinterpret_cast<void *>(&HookCamPause), reinterpret_cast<void **>(&g_origCamPause));
        }

        // Menu camera: drawing of the menu (FE_DrawDebugInfo, fastcall FRONT_END)
        if (g_menuCam)
        {
            static const unsigned char kFeDrawBytes[] = { 0x83, 0xEC, 0x0C, 0x53, 0x56 };
            InstallHook("menu draw (menu camera)", kFeDraw, kFeDrawBytes, sizeof(kFeDrawBytes),
                        reinterpret_cast<void *>(&HookFeDraw), reinterpret_cast<void **>(&g_origFeDraw));
            // Turntable: car (FECar3DControl), light/shadow of the rooms, stage of the dealer
            for (std::uintptr_t site : { 0x4C086Cu, 0x4EA0AEu, 0x4E8CF5u })
            {
                unsigned char expected[5] = { 0xE8 };
                unsigned char replacement[5] = { 0xE8 };
                const auto rel = static_cast<std::int32_t>(0x53C2E0 - (site + 5));
                const auto relHook =
                    static_cast<std::int32_t>(reinterpret_cast<std::uintptr_t>(&MenuSpinTimeDetour) - (site + 5));
                std::memcpy(expected + 1, &rel, 4);
                std::memcpy(replacement + 1, &relHook, 4);
                PatchBytes("menu turntable (menu camera)", site, expected, replacement, sizeof(expected));
            }
        }

        // 11.3: HUD gauges by the light switch (build at both call sites, teardown at both destructors)
        if (g_gaugesFollowLights)
        {
            static const unsigned char kGaugeDtorBytes[] = { 0x56, 0x8B, 0xF1, 0x8B, 0x8E, 0xC4, 0x00, 0x00, 0x00 };
            const bool dtors =
                InstallHook("gauge teardown", kGaugeDtorDelete, kGaugeDtorBytes, sizeof(kGaugeDtorBytes),
                            reinterpret_cast<void *>(&HookGaugeDtorDelete), reinterpret_cast<void **>(&g_origGaugeDtorDelete)) &&
                InstallHook("gauge teardown 2", kGaugeDtor, kGaugeDtorBytes, sizeof(kGaugeDtorBytes),
                            reinterpret_cast<void *>(&HookGaugeDtor), reinterpret_cast<void **>(&g_origGaugeDtor));
            for (std::uintptr_t site : { kGaugeCallSpeedo, kGaugeCallTach })
            {
                if (!dtors)
                {
                    break; // no own pictures without the teardown hook (else pointers to freed memory)
                }
                unsigned char expected[5] = { 0xE8 };
                unsigned char replacement[5] = { 0xE8 };
                const auto rel = static_cast<std::int32_t>(kGaugeCreate - (site + 5));
                const auto relHook = static_cast<std::int32_t>(reinterpret_cast<std::uintptr_t>(&HookGaugeCreate) - (site + 5));
                std::memcpy(expected + 1, &rel, 4);
                std::memcpy(replacement + 1, &relHook, 4);
                PatchBytes("gauge build", site, expected, replacement, sizeof(expected));
            }
        }

        // 11.5d: position and colour of every lamp for the glow of dx11z (indicators front and rear, lamp colour)
        for (const auto & site : { std::make_pair(kLampCall, reinterpret_cast<void *>(&LampTestDetour)),
                                   std::make_pair(kLampCallMirr, reinterpret_cast<void *>(&LampTestMirroredDetour)) })
        {
            unsigned char expected[5] = { 0xE8 };
            unsigned char replacement[5] = { 0xE8 };
            const auto rel = static_cast<std::int32_t>(kLampTest - (site.first + 5));
            const auto relHook = static_cast<std::int32_t>(reinterpret_cast<std::uintptr_t>(site.second) - (site.first + 5));
            std::memcpy(expected + 1, &rel, 4);
            std::memcpy(replacement + 1, &relHook, 4);
            PatchBytes("lamp test", site.first, expected, replacement, sizeof(expected));
        }

        // 9.10f: lamp glow brighter with the high beam. 9 bytes each → CALL + 4 × NOP.
        {
            struct GlowSite { const char * name; std::uintptr_t at; unsigned char orig[9]; void * hook; bool on; };
            const GlowSite sites[] = {
                { "lamp glow high beam", 0x43D195, { 0xD9, 0x55, 0x10, 0xD8, 0x1D, 0x04, 0x26, 0x5B, 0x00 },
                  reinterpret_cast<void *>(&LampGlowBoostDetour), g_highGlow > 1.0f },
                { "lamp glow alpha", 0x43D3BA, { 0xD9, 0x45, 0x10, 0xD8, 0x0D, 0x10, 0x37, 0x5B, 0x00 },
                  reinterpret_cast<void *>(&LampGlowAlphaDetour), g_highGlow > 1.0f },
            };
            for (const auto & s : sites)
            {
                if (!s.on)
                {
                    continue;
                }
                unsigned char replacement[9] = { 0xE8, 0, 0, 0, 0, 0x90, 0x90, 0x90, 0x90 };
                const auto rel = static_cast<std::int32_t>(reinterpret_cast<std::uintptr_t>(s.hook) - (s.at + 5));
                std::memcpy(replacement + 1, &rel, 4);
                PatchBytes(s.name, s.at, s.orig, replacement, sizeof(replacement));
            }
        }

        // 9.11e: minimum size of the headlight glow. 6 bytes each → CALL + NOP.
        if (g_glowMinSize > 0.0f)
        {
            struct SizeSite { const char * name; std::uintptr_t at; unsigned char orig[6]; void * hook; };
            const SizeSite sites[] = {
                { "lamp glow size", 0x43D26D, { 0xD9, 0x45, 0x10, 0xD8, 0x4D, 0x08 },
                  reinterpret_cast<void *>(&LampGlowSizeDetour) },
                { "lamp glow size height", 0x43D284, { 0xD8, 0x45, 0x08, 0xD8, 0x4D, 0x10 },
                  reinterpret_cast<void *>(&LampGlowSizeHeightDetour) },
            };
            for (const auto & s : sites)
            {
                unsigned char replacement[6] = { 0xE8, 0, 0, 0, 0, 0x90 };
                const auto rel = static_cast<std::int32_t>(reinterpret_cast<std::uintptr_t>(s.hook) - (s.at + 5));
                std::memcpy(replacement + 1, &rel, 4);
                PatchBytes(s.name, s.at, s.orig, replacement, sizeof(replacement));
            }
        }

        // 11.5f: the lamp logic (0x439360) sets the front indicators (4/5) to the beat P, the rear ones (6/7) to "not P"
        // (MOV EAX,EDI; NOT EAX; AND EAX,1). Without the NOT all lamps of one side flash at the same time.
        if (g_signalsInSync)
        {
            static const unsigned char kNotBytes[] = { 0x8B, 0xC7, 0xF7, 0xD0, 0x83, 0xE0, 0x01 };
            static const unsigned char kNotPatch[] = { 0x8B, 0xC7, 0x90, 0x90, 0x83, 0xE0, 0x01 };
            PatchBytes("rear left indicator in step", 0x439438, kNotBytes, kNotPatch, sizeof(kNotBytes));
            PatchBytes("rear right indicator in step", 0x439470, kNotBytes, kNotPatch, sizeof(kNotBytes));
        }

        // B19: per track section the game takes the first detail level whose range covers the distance; the coarser
        // levels do not join tightly (the sky shows through). The loop before it stays (beyond the last range nothing
        // is drawn), only the pointer always points to level 0:
        // LEA EAX,[ESI+ESI*2]; LEA EDX,[EDI+EAX*4+0x64]  ->  LEA EDX,[EDI+0x64]; NOP x4
        if (g_trackDetail >= 1 || g_trackDiag >= 1)
        {
            static const unsigned char kLodBytes[] = { 0x8D, 0x04, 0x76, 0x8D, 0x54, 0x87, 0x64 };
            static const unsigned char kLodPatch[] = { 0x8D, 0x57, 0x64, 0x90, 0x90, 0x90, 0x90 };
            // With the diagnosis (B21) or TrackDetail = 3 (coarsest level, test) TrackLevelSelect chooses the level,
            // else the byte patch to level 0 is enough.
            const bool lod = (g_trackDiag >= 1 || g_trackDetail == 3)
                                 ? PatchJump("track detail level (diagnosis)", kTrackLod, kLodBytes, sizeof(kLodBytes),
                                             reinterpret_cast<void *>(&TrackLevelDetour))
                                 : PatchBytes("track finest detail level", kTrackLod, kLodBytes, kLodPatch, sizeof(kLodBytes));

            // TrackDetail = 2: if the section lies beyond the last range, the game does not draw it
            // (POP EDI; POP ESI -> return). Jump to the drawing instead; this only works together with the patch
            // above, because ESI then points behind the table. Which sections come into question is still decided
            // by the chunk choice (0x47F550) or DrawDistanceScale.
            if (g_trackDetail == 2 && lod)
            {
                static const unsigned char kCutBytes[] = { 0x5F, 0x5E, 0x5B };
                static const unsigned char kCutPatch[] = { 0xEB, 0x07, 0x5B }; // JMP 0x450E86
                PatchBytes("track without range limit", kTrackCutoff, kCutBytes, kCutPatch, sizeof(kCutBytes));
            }

            // TrackDetail = 1 with TrackRange > 1: the limit per section stays, but lies further out by the factor.
            // Catches sections that drop out just before their neighbours (missing triangle), without drawing
            // everything chosen unfiltered like TrackDetail = 2.
            // 3C.4 F2: with TrackRangeFollowsView = 1 the factor is max(TrackRange, D / 600) and is computed per call
            // from the view distance of the view; the detour then also runs with TrackRange = 1.
            if (g_trackDetail == 1 && lod && (g_trackRange > 1.0f || g_trackFollowView))
            {
                static const unsigned char kDistBytes[] = { 0xDF, 0x6D, 0xF0, 0x8D, 0x04, 0x76, 0xD9, 0x5D, 0xF4 };
                PatchJump(g_trackFollowView ? "track range x max(TrackRange, D/600)" : "track range x TrackRange",
                          kTrackDist, kDistBytes, sizeof(kDistBytes), reinterpret_cast<void *>(&TrackDistDetour));
            }
        }

        // 3C.4 F2 with TrackDetail = 0: only move the limit behind the last level with max(1, D / 600), the choice
        // of the level stays as in the game. Same place as TrackDetail = 2, which excludes 0.
        if (g_trackDetail == 0 && g_trackFollowView)
        {
            static const unsigned char kCutBytes0[] = { 0x5F, 0x5E, 0x5B, 0x8B, 0xE5 };
            PatchJump("track last level up to D/600 (TrackDetail 0)", kTrackCutoff, kCutBytes0, sizeof(kCutBytes0),
                      reinterpret_cast<void *>(&TrackCutoffDetour));
        }

        // B21 diagnosis: check the triangle clipper of EAGL.
        if (g_clipDiag >= 1)
        {
            static const unsigned char kClipA[] = { 0x55, 0x8B, 0xEC, 0x83, 0xEC, 0x14 };
            static const unsigned char kClipB[] = { 0x55, 0x8B, 0xEC, 0x83, 0xEC, 0x18 };
            InstallHook("EAGL-Clipper A (B21)", 0x54C030, kClipA, sizeof(kClipA), reinterpret_cast<void *>(&ClipHook<0>),
                        &g_clipOrig[0]);
            InstallHook("EAGL-Clipper B (B21)", 0x5498B0, kClipB, sizeof(kClipB), reinterpret_cast<void *>(&ClipHook<1>),
                        &g_clipOrig[1]);
        }

        // B21 diagnosis: log dropped track objects (1) or also draw them (2).
        if (g_trackDiag >= 1)
        {
            static const unsigned char kFlagBytes[] = { 0xA9, 0x00, 0x00, 0x04, 0x00, 0x74, 0x18, 0xA0, 0xE6, 0x97,
                                                        0x61, 0x00, 0x84, 0xC0, 0x74, 0x0F };
            PatchJump("track object diagnosis (B21)", kTrackFlags, kFlagBytes, sizeof(kFlagBytes),
                      reinterpret_cast<void *>(&TrackFlagDetour));
        }

        // B15: mark the lists of the render queue for dx11z (only a mark, the game draws unchanged).
        {
            static const unsigned char kStateCall[] = { 0xFF, 0x15, 0x7C, 0xD9, 0x6B, 0x00 };
            static const unsigned char kList4[] = { 0x8B, 0x4E, 0x10, 0x8B, 0x11 };
            static const unsigned char kDrain[] = { 0xE9, 0xC8, 0xF3, 0xFF, 0xFF };
            PatchJump("queue list 1 (B15)", 0x46666D, kStateCall, sizeof(kStateCall), reinterpret_cast<void *>(&QueueList1Detour));
            PatchJump("queue list 2 (B15)", 0x4666B6, kStateCall, sizeof(kStateCall), reinterpret_cast<void *>(&QueueList2Detour));
            PatchJump("queue list 3 (B15)", 0x466703, kStateCall, sizeof(kStateCall), reinterpret_cast<void *>(&QueueList3Detour));
            PatchJump("queue list 4 (B15)", 0x466744, kList4, sizeof(kList4), reinterpret_cast<void *>(&QueueList4Detour));
            PatchJump("queue end (B15)", 0x467293, kDrain, sizeof(kDrain), reinterpret_cast<void *>(&QueueDrainDetour));
        }

        // B15: with the guard band (dx11z, [World] GuardBand) EAGL_CullMesh drops meshes and triangles only behind
        // the guard limits (clip code byte 0, 0x3C) instead of already behind the screen edge (byte 1, 0x3C00). Parts
        // just outside the picture so reach dx11z and appear in the water reflection. near/far (0x03) stay.
        if (g_guardBand)
        {
            static const unsigned char kMeshBytes[] = { 0xF7, 0xC3, 0x00, 0x00, 0x03, 0x3C };
            static const unsigned char kMeshPatch[] = { 0xF7, 0xC3, 0x00, 0x00, 0x3F, 0x00 };
            static const unsigned char kTriBytes[] = { 0x81, 0xE3, 0x03, 0x3C, 0x00, 0x00 };
            static const unsigned char kTriPatch[] = { 0x81, 0xE3, 0x3F, 0x00, 0x00, 0x00 };
            PatchBytes("mesh drop at the guard band (B15)", 0x5409E4, kMeshBytes, kMeshPatch, sizeof(kMeshBytes));
            for (std::uintptr_t site : { 0x540A79u, 0x540AD1u, 0x540B34u, 0x540B84u })
                PatchBytes("triangle drop at the guard band (B15)", site, kTriBytes, kTriPatch, sizeof(kTriBytes));
        }

        if (g_guardBand && g_clipMargin > 0.0f)
        {
            static const unsigned char kClipRect[] = { 0x8B, 0x01, 0x57, 0xBA, 0x01, 0x00, 0x00, 0x00 };
            InstallHook("clip rectangle with margin (B15)", 0x540820, kClipRect, sizeof(kClipRect), reinterpret_cast<void *>(&ClipRectHook),
                        &g_clipRectOrig);
            Log("B15: clip rectangle + %.2f per side", g_clipMargin);
        }

        if (g_cullRadiusScale > 1.0f)
        {
            static const unsigned char kSphere[] = { 0x83, 0xEC, 0x0C, 0x8D, 0x44, 0x24, 0x00, 0x56 };
            InstallHook("object sphere test with margin (B15)", 0x539480, kSphere, sizeof(kSphere), reinterpret_cast<void *>(&SphereHook),
                        &g_sphereOrig);
            Log("B15: sphere test radius x %.2f", g_cullRadiusScale);
        }

        // State of the switches that the hooks above were set by (ReloadConfig reports changes to them)
        g_hookSettings = HookSettings();
    }
}

using namespace lfsp;


// 12.4: list of all cars (game: 0x5E8B34, counter 0x5E8B58) and its capacity (9 or [Cars] MaxCars), for
// dx11z and nfs5_enhanced (interpolation), which read the list themselves. *list then points to the current list.
extern "C" __declspec(dllexport) int LfspCarList(void *** list)
{
    if (list)
    {
        *list = reinterpret_cast<void **>(CarAddr(kCarList));
    }
    return g_maxCars;
}

// Counter of the reloads of lfsp.ini ([General] ReloadKey). On a change dx11z reads its values again.
extern "C" __declspec(dllexport) int LfspConfigGeneration()
{
    return g_configGeneration;
}

// B15: list of the render queue that is being drawn now (0 = none), for dx11z.
extern "C" __declspec(dllexport) int LfspQueueList()
{
    return g_queueList;
}

// Model year of the player car in the current race (0 = unknown / menu), for dx11z (light colour by year, 9.9).
extern "C" __declspec(dllexport) int LfspPlayerCarYear()
{
    return InFrontend() ? 0 : g_playerYear;
}

// Tint of the headlight by the model year of the player car (9.9): rgb[3] = factors for the light colour of the
// driver. Returns the model year, 0 = no tint (off, menu, year unknown); rgb then stays unchanged.
extern "C" __declspec(dllexport) int LfspHeadlightTint(float * rgb)
{
    float tint[3] = {};
    if (!rgb || !g_colourByYear || InFrontend() || !YearTint(g_playerYear, tint))
    {
        return 0;
    }
    rgb[0] = tint[0];
    rgb[1] = tint[1];
    rgb[2] = tint[2];
    return g_playerYear;
}

// Tint for any race car (opponent headlights, 9.11): car = car object from 0x5E8B34.
// Returns the model year, 0 = no tint (off, menu, car unknown); rgb then stays unchanged.
extern "C" __declspec(dllexport) int LfspHeadlightTintForCar(const void * car, float * rgb)
{
    if (!car || !rgb || !g_colourByYear || InFrontend())
    {
        return 0;
    }
    // model year from the last updated model of this car object (UpdateYear)
    const auto it = g_yearByCar.find(car);
    float tint[3] = {};
    if (it == g_yearByCar.end() || !YearTint(it->second, tint))
    {
        return 0;
    }
    rgb[0] = tint[0];
    rgb[1] = tint[1];
    rgb[2] = tint[2];
    return it->second;
}

// High beam of the player car (9.10): 0 = low beam, 1 = high beam, in between while fading.
// dx11z asks for it every frame; the key is read on every call.
extern "C" __declspec(dllexport) float LfspHighBeam()
{
    return UpdateHighBeam();
}

// Lamps of a model (11.5d), model = [car + 0x74C]: per known lamp the number (byte in [model + 0x2D4]),
// position on the model and colour 0xAARRGGBB. A lamp is known as soon as the game has drawn it once.
// Returns the number of entries in out (at most max). LfspLamp is in lfsp_api.h (shared with dx11z).
extern "C" __declspec(dllexport) int LfspModelLamps(const void * model, LfspLamp * out, int max)
{
    const auto it = g_modelLamps.find(model);
    if (!out || max <= 0 || it == g_modelLamps.end())
    {
        return 0;
    }
    int count = 0;
    for (int n = 0; n < kLampSlots && count < max; ++n)
    {
        const LampInfo & slot = it->second.slots[n];
        if (!slot.lamp)
        {
            continue;
        }
        out[count].number = n;
        out[count].pos[0] = slot.pos[0];
        out[count].pos[1] = slot.pos[1];
        out[count].pos[2] = slot.pos[2];
        out[count].colour = slot.colour;
        ++count;
    }
    return count;
}

namespace
{
    // B49: roof of the model for the precipitation in the cockpit, 0 closed … 1 open. Order: roof panel of a Targa
    // (only while it is open), roof animation of LFSP
    // (slot 1, value / max as for the engine sound), noroof of the .tpg (model + 0x2BC, R3DCar::IsOpenTop, 550 Spyder),
    // rigid roof part 41 of the race variant (open = not the closed variant, like ApplyMenuParts), else closed.
    float CabinRoof(void * model, int & source)
    {
        source = 0;
        const auto panel = g_models.find(model);
        if (panel != g_models.end() && panel->second.panelOpen > 0.0f)
        {
            source = 4;
            return panel->second.panelOpen;
        }
        const float max = SlotMax(model, kAnimSlotRoof);
        if (max > 0.0f)
        {
            source = 1;
            return std::fmin(std::fmax(SlotValue(model, kAnimSlotRoof) / max, 0.0f), 1.0f);
        }
        if (At<unsigned char>(model, 0x2BC) != 0)
        {
            source = 2;
            return 1.0f;
        }
        auto * car = At<unsigned char *>(model, kModelCar);
        const auto it = g_models.find(model);
        if (car && it != g_models.end())
        {
            const int race41 = reinterpret_cast<const int *>(car + kCarPartTable)[kPartStaticRoof];
            if (race41 != 0)
            {
                const int style = *reinterpret_cast<const int *>(car + kCarStyle) + 1;
                const int closed41 = TpgStyleValue(it->second.name, style, kPartStaticRoof);
                source = 3;
                return race41 != (closed41 > 0 ? closed41 : 1) ? 1.0f : 0.0f;
            }
        }
        return 0.0f;
    }
}

// B49 (BUGS.md §41): view from the driver's seat for the precipitation of dx11z, asked at every precipitation draw.
// Driver's seat = camera type 0/1 (both at drivercampos, Game_CamInitRace → 0x5CF620, KAMERA.md §1), not in the
// rear view mirror pass (bit 0x10 in [0x627F43], R_DrawMirrorView), not free camera or Cinematic. Also in the
// replay (camera list 0, 2, 5). Position and axes from the target car of the camera (CAMERA_BLOCKS[0] + 0).
extern "C" __declspec(dllexport) int LfspCabin(LfspCabinData * out)
{
    if (!out)
    {
        return 0;
    }
    *out = LfspCabinData{};
    out->version = 1;
    unsigned char * state = CamState(0);
    out->cameraType = CamType(0);
    unsigned reasons = 0;
    if (InFrontend())
    {
        out->reasons = 1;
        return 0;
    }
    if (out->cameraType < 0 || out->cameraType > 1)
    {
        reasons |= 2;
    }
    if ((At<unsigned char>(state, 0xC3) & 0x10) != 0)
    {
        reasons |= 4;
    }
    if (g_free.on)
    {
        reasons |= 8;
    }
    if (g_cineActive)
    {
        reasons |= 16;
    }
    unsigned char * car = At<unsigned char *>(state, 0);
    void * model = car ? At<void *>(car, 0x74C) : nullptr;
    if (!car || !model)
    {
        out->reasons = reasons | 32;
        return 0;
    }
    const float * pos = reinterpret_cast<const float *>(car + kCarPos);
    const float * vel = reinterpret_cast<const float *>(car + kCarVel);
    const float * axes[3] = { reinterpret_cast<const float *>(car + kCarRight), reinterpret_cast<const float *>(car + kCarUp),
                              reinterpret_cast<const float *>(car + kCarFwd) };
    float * outAxes[3] = { out->right, out->up, out->forward };
    const float * cam = reinterpret_cast<const float *>(state + 0x24);
    const float d[3] = { cam[0] - pos[0], cam[1] - pos[1], cam[2] - pos[2] };
    for (int a = 0; a < 3; ++a)
    {
        for (int j = 0; j < 3; ++j)
        {
            outAxes[a][j] = axes[a][j];
        }
        out->eye[a] = d[0] * axes[a][0] + d[1] * axes[a][1] + d[2] * axes[a][2];
        out->half[a] = At<float>(car, 0x3A8 + 4 * a);
    }
    out->speed = vel[0] * axes[2][0] + vel[1] * axes[2][1] + vel[2] * axes[2][2];
    out->roof = CabinRoof(model, out->roofSource);
    out->reasons = reasons;
    out->cockpit = reasons == 0 ? 1 : 0;
    return out->cockpit;
}

// Parts of a car that are fading or gone (roof panel of a Targa), asked by dx11z at every draw of a car layer.
extern "C" __declspec(dllexport) int LfspPartShares(const void * layer, LfspPartShare * out, int max)
{
    return PartShares(layer, out, max);
}

// The exports must match the types in lfsp_api.h that dx11z uses.
static_assert(std::is_same_v<decltype(&LfspPartShares), LfspPartSharesFn>);
static_assert(std::is_same_v<decltype(&LfspCabin), LfspCabinFn>);
static_assert(std::is_same_v<decltype(&LfspCarList), LfspCarListFn>);
static_assert(std::is_same_v<decltype(&LfspConfigGeneration), LfspConfigGenerationFn>);
static_assert(std::is_same_v<decltype(&LfspQueueList), LfspQueueListFn>);
static_assert(std::is_same_v<decltype(&LfspPlayerCarYear), LfspPlayerCarYearFn>);
static_assert(std::is_same_v<decltype(&LfspHeadlightTint), LfspHeadlightTintFn>);
static_assert(std::is_same_v<decltype(&LfspHeadlightTintForCar), LfspHeadlightTintForCarFn>);
static_assert(std::is_same_v<decltype(&LfspHighBeam), LfspHighBeamFn>);
static_assert(std::is_same_v<decltype(&LfspModelLamps), LfspModelLampsFn>);

BOOL APIENTRY DllMain(HMODULE module, DWORD reason, LPVOID reserved)
{
    if (reason == DLL_PROCESS_ATTACH)
    {
        DisableThreadLibraryCalls(module);
        Init(module);
        g_logWriter.Start();
    }
    else if (reason == DLL_PROCESS_DETACH && reserved != nullptr)
    {
        g_logWriter.Drain();
    }
    return TRUE;
}
