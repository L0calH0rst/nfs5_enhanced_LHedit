// lfsp.asi – LFSP (Love for Speed Porsche, until v6a nfsp_carparts.asi): extensions for Need for Speed Porsche.
// Target: Porsche.exe v3.5 (TimeDateStamp 0x393C2E8F). Background: doc/FENSTER-VERDECK.md (local docs).
// Own inline hooks without other libraries; every hook site is checked against its bytes before writing.
// This file: start-up (Init installs all hooks), shared helpers (log, byte patches, car list) and the exports
// for dx11z and nfs5_enhanced (lfsp_api.h).

#include "lfsp_internal.h"

namespace lfsp
{
    // Alte Spieladresse -> aktuelle Adresse (verlegt oder unverändert). Für alle festen Adressen in LFSP,
    // die in einem verlegten Bereich liegen (Liste aller Autos 0x5E8B34, Beschreibungen ab 0x65808C).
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

    // Auto Nr. i aus der Liste aller Autos (0x5E8B34, Zähler 0x5E8B58), nullptr außerhalb
    unsigned char * CarAt(std::uint32_t i)
    {
        if (i >= static_cast<std::uint32_t>(g_maxCars))
        {
            return nullptr;
        }
        return reinterpret_cast<unsigned char **>(CarAddr(kCarList))[i];
    }

    FILE * g_log = nullptr;
    SRWLOCK g_logLock = SRWLOCK_INIT; // Log kommt auch aus SimTrace, StateLog und Coverage (eigene Threads)

    // Eine Zeile wird erst ganz zusammengesetzt und dann unter der Sperre mit einem Aufruf geschrieben, damit sich
    // Zeilen verschiedener Threads nicht mischen.
    void Log(const char * fmt, ...)
    {
        if (!g_log)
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
        std::size_t length = static_cast<std::size_t>(head);
        if (body > 0 && static_cast<std::size_t>(head + body) + 2 > sizeof(stack))
        {
            big.resize(static_cast<std::size_t>(head + body) + 2);
            std::memcpy(big.data(), stack, static_cast<std::size_t>(head));
            std::vsnprintf(big.data() + head, big.size() - static_cast<std::size_t>(head), fmt, copy);
            text = big.data();
            length += static_cast<std::size_t>(body);
            big[length] = '\n';
        }
        else
        {
            length += body > 0 ? static_cast<std::size_t>(body) : 0;
            stack[length] = '\n';
        }
        va_end(copy);
        AcquireSRWLockExclusive(&g_logLock);
        std::fwrite(text, 1, length + 1, g_log);
        std::fflush(g_log);
        ReleaseSRWLockExclusive(&g_logLock);
    }

    bool InFrontend()
    {
        return *reinterpret_cast<int *>(kFeGlobal) != 0;
    }

    // Uhr der LFSP-Animationen (Verdeck, Scheiben, Fernlicht) in ms. GetTickCount (und kGameTime, das nur
    // GetTickCount aufruft) springt in 15,6-ms-Stufen, bei 240 fps also nur etwa jedes 4. Bild. Diese Uhr nimmt
    // QueryPerformanceCounter und steht im Rennen still, sobald Sim_gStepCount (64 Hz) nicht weiterzählt
    // (Pausenmenü; Wiederholungen zählen weiter, weather.cpp). Im Menü läuft sie immer.
    double AnimNowMs()
    {
        static LARGE_INTEGER freq = {};
        static LARGE_INTEGER last = {};
        static double clock = 0.0;
        static double real = 0.0;
        static double stepAt = 0.0; // real, als Sim_gStepCount zuletzt weiterzählte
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
        if (real - stepAt < 50.0) // drei Spieltakte Spielraum
        {
            clock += std::fmin(dt, 100.0);
        }
        return clock;
    }

    // ---- Byte-Patch: nur wenn die Originalbytes passen (lfsp_hook.h) ----
    bool PatchBytes(const char * name, std::uintptr_t target, const unsigned char * expected,
                    const unsigned char * replacement, std::size_t size)
    {
        return lfsp_hook::PatchBytes(&Log, "", name, target, expected, replacement, size);
    }
    // ---- Sprung in eigenen Code und Inline-Hook: nur wenn die Originalbytes passen (lfsp_hook.h) ----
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
        g_log = std::fopen((base + ".log").c_str(), "w");
        Log("LFSP v9z gestartet");

        auto * exe = reinterpret_cast<unsigned char *>(GetModuleHandleA(nullptr));
        const auto * dos = reinterpret_cast<IMAGE_DOS_HEADER *>(exe);
        const auto * nt = reinterpret_cast<IMAGE_NT_HEADERS32 *>(exe + dos->e_lfanew);
        if (nt->FileHeader.TimeDateStamp != kExpectedTimestamp)
        {
            Log("Falsche Porsche.exe (TimeDateStamp 0x%08X), keine Hooks", nt->FileHeader.TimeDateStamp);
            return;
        }
        // LFSP nimmt alle Adressen so, wie sie in der Datei stehen (nfs5_enhanced rechnet sie um)
        if (reinterpret_cast<std::uintptr_t>(exe) != 0x400000)
        {
            Log("Porsche.exe liegt an %08X statt 00400000 (erzwungenes ASLR), keine Hooks",
                static_cast<unsigned>(reinterpret_cast<std::uintptr_t>(exe)));
            return;
        }

        g_iniPath = base + ".ini";
        lfsp_ini::Begin(g_iniPath.c_str(), &Log);
        Log("INI: %s", g_iniPath.c_str());
        LoadConfig(g_iniPath);
        // 12.4: vor allen anderen Eingriffen und bevor das Spiel die Tabellen benutzt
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
        InstallHook("Modell-Laden", kModelLoad, kLoadBytes, sizeof(kLoadBytes),
                    reinterpret_cast<void *>(&HookLoad), reinterpret_cast<void **>(&g_origLoad));
        InstallHook("Modell-Update", kModelUpdate, kUpdateBytes, sizeof(kUpdateBytes),
                    reinterpret_cast<void *>(&HookUpdate), reinterpret_cast<void **>(&g_origUpdate));
        InstallExhaustSmoke();
        static const unsigned char kBuildGeoBytes[] = { 0x83, 0xEC, 0x1C, 0x53, 0x8B, 0xD9 };
        InstallHook("Geometrie-Aufbau", kBuildGeo, kBuildGeoBytes, sizeof(kBuildGeoBytes),
                    reinterpret_cast<void *>(&HookBuildGeo), reinterpret_cast<void **>(&g_origBuildGeo));

        // Phase 12: Verkehr messen
        if (g_trafficMeasure || g_forceCops)
        {
            InstallTrafficMeasure();
        }
        // 12.2: Verkehrsautos je Menüstufe
        if (g_trafficCount[1] != 2 || g_trafficCount[2] != 5 || g_trafficCount[3] != 7)
        {
            InstallTrafficCount();
        }
        // 12.4g: Wartezeit beim Einsetzen und Zahl gleichzeitig fahrender Verkehrsautos
        if (g_maxCars > kGameCars || g_trafficActive != 5)
        {
            InstallTrafficSpawn();
        }
        // 12.7: Verkehr überholt nicht über die Gegenfahrbahn
        if (!g_trafficOvertake)
        {
            InstallTrafficOvertake();
        }
        // 12.7b: Verkehr hält Abstand zum Vordermann
        if (g_trafficFollowGap > 0)
        {
            InstallTrafficFollowGap();
        }
        // 12.8: Lacke des Verkehrs
        if (!g_trafficColours.empty())
        {
            InstallTrafficColours();
        }
        // 12.3: Verkehrsmodelle zufällig
        if (g_trafficMeasure || g_trafficRandom || g_trafficPorsches > 0)
        {
            InstallTrafficModels();
        }

        // Motorgeräusch bei TV-Kamera (Typ 12): Snd_UpdateCarEngine nimmt die weit reichende Abschwächung der
        // Wiederholung nur bei Modus [0x5E99F4] >= 2; im Rennen (Cinematic) fällt der Motor sonst mit
        // 2048 / (Abstand + 2) ab, die Reifen (Snd_PlayCollision) mit 8192 / (Abstand + 1). Typ 12 gibt es im
        // Rennen nur durch Cinematic, daher fällt die Moduspruefung (jl) ganz weg.
        if (g_engineRoofBoost > 0.0f || g_engineWindowBoost > 0.0f)
        {
            static const unsigned char kVoiceBytes[] = { 0x55, 0x8B, 0xEC, 0x83, 0xEC, 0x1C };
            InstallHook("Motorgeraeusch", 0x4AC780, kVoiceBytes, sizeof(kVoiceBytes),
                        reinterpret_cast<void *>(&HookEngineVoice), reinterpret_cast<void **>(&g_origEngineVoice));
        }
        if (g_cineEngine)
        {
            static const unsigned char kOld[] = { 0x7C, 0x1A };
            static const unsigned char kNew[] = { 0x90, 0x90 };
            PatchBytes("Cinematic Motorgeraeusch", 0x4AA083, kOld, kNew, sizeof(kOld));
        }
        if (g_tvSoundDist > 0.0f)
        {
            static const unsigned char kListener[] = { 0x81, 0xEC, 0x84, 0x00, 0x00, 0x00 };
            InstallHook("TV-Kamera Hoerer", 0x4654A0, kListener, sizeof(kListener),
                        reinterpret_cast<void *>(&HookCamListener), reinterpret_cast<void **>(&g_origCamListener));
            // Sonderkurven für Typ 12 abschalten: jne nach "cmp word [0x627F3C], 0xC" wird jmp.
            struct TvJump { const char * name; std::uintptr_t at; unsigned char rel; };
            static const TvJump kJumps[] = {
                { "TV-Ton Motor", 0x4AA07A, 0x23 },     // Snd_UpdateCarEngine: Motorkurve
                { "TV-Ton Rollen", 0x4AA3BC, 0x26 },    // Snd_UpdateCarEngine: Rollgeräusch
                { "TV-Ton Aufprall", 0x4A93D8, 0x1C },  // Snd_PlayCollision
                { "TV-Ton Hupe", 0x4AAC18, 0x1C },      // Snd_PlayHorn
                { "Ton Gegner Typ 11", 0x4AA97E, 0x10 }, // Snd_UpdateNearCarEngine: 4096 / (d + 1) nur bei Typ 11
            };
            for (const TvJump & j : kJumps)
            {
                const unsigned char oldJ[] = { 0x75, j.rel };
                const unsigned char newJ[] = { 0xEB, j.rel };
                PatchBytes(j.name, j.at, oldJ, newJ, sizeof(oldJ));
            }
            // Snd_UpdateCarEngine teilt den Motorpegel bei Typ 12 durch den Doppler-Faktor (bei 60 m/s rund ±1,5 dB,
            // kippt beim Vorbeifahren). Die Tonhöhe behält den Doppler, nur dieser Pegelzweig entfällt.
            // Code: "jnz Teilung" (Argument [ebp+20], Typ 12), sonst "cmp word [0x627F3C], 0Bh; jnz weiter" (Kameratyp
            // 11). Der Sprung nach 0x4AA415 überspringt die Teilung in beiden Fällen, also auch bei Kameratyp 11.
            static const unsigned char kDopOld[] = { 0x75, 0x0A };
            static const unsigned char kDopNew[] = { 0xEB, 0x15 };
            PatchBytes("Ton Doppler-Pegel", 0x4AA3FE, kDopOld, kDopNew, sizeof(kDopOld));
        }

        if (g_sprayColour >= 0)
        {
            static const unsigned char kLoad[] = { 0x81, 0xEC, 0x34, 0x02, 0x00, 0x00 };
            InstallHook("Gischt-Farbe", kLoadParticles, kLoad, sizeof(kLoad), reinterpret_cast<void *>(&HookLoadParticles),
                        reinterpret_cast<void **>(&g_origLoadParticles));
        }

        // 11.1/11.2: Kamera (Takt für Cinematic und Tasten, View-Aufbau für Action, Kamerataste für den Wechsel)
        if (g_cineInCycle || g_cineKey || g_action || g_cockpitFov > 0.0f || g_replayMinFov > 0.0f)
        {
            static const unsigned char kCamTickBytes[]  = { 0xA0, 0x40, 0x7F, 0x62, 0x00 };
            static const unsigned char kCamViewBytes[]  = { 0x81, 0xEC, 0xA0, 0x00, 0x00, 0x00 };
            static const unsigned char kCamCycleBytes[] = { 0x53, 0x56, 0x57, 0x8B, 0x7C, 0x24, 0x10 };
            InstallHook("Kamera-Takt", kCamTick, kCamTickBytes, sizeof(kCamTickBytes),
                        reinterpret_cast<void *>(&HookCamTick), reinterpret_cast<void **>(&g_origCamTick));
            InstallHook("Kamera-View", kCamView, kCamViewBytes, sizeof(kCamViewBytes),
                        reinterpret_cast<void *>(&HookCamView), reinterpret_cast<void **>(&g_origCamView));
            InstallHook("Kamerataste", kCamCycle, kCamCycleBytes, sizeof(kCamCycleBytes),
                        reinterpret_cast<void *>(&HookCamCycle), reinterpret_cast<void **>(&g_origCamCycle));
        }

        // Menükamera: Zeichnen des Menüs (FE_DrawDebugInfo, fastcall FRONT_END)
        if (g_menuCam)
        {
            static const unsigned char kFeDrawBytes[] = { 0x83, 0xEC, 0x0C, 0x53, 0x56 };
            InstallHook("Menue zeichnen (Menuekamera)", kFeDraw, kFeDrawBytes, sizeof(kFeDrawBytes),
                        reinterpret_cast<void *>(&HookFeDraw), reinterpret_cast<void **>(&g_origFeDraw));
            // Drehscheibe: Auto (FECar3DControl), Licht/Schatten der Räume, Bühne des Händlers
            for (std::uintptr_t site : { 0x4C086Cu, 0x4EA0AEu, 0x4E8CF5u })
            {
                unsigned char expected[5] = { 0xE8 };
                unsigned char replacement[5] = { 0xE8 };
                const auto rel = static_cast<std::int32_t>(0x53C2E0 - (site + 5));
                const auto relHook =
                    static_cast<std::int32_t>(reinterpret_cast<std::uintptr_t>(&MenuSpinTimeDetour) - (site + 5));
                std::memcpy(expected + 1, &rel, 4);
                std::memcpy(replacement + 1, &relHook, 4);
                PatchBytes("Menue-Drehscheibe (Menuekamera)", site, expected, replacement, sizeof(expected));
            }
        }

        // 11.3: HUD-Instrumente nach Lichtschalter (Aufbau an beiden Aufrufstellen, Abbau an beiden Destruktoren)
        if (g_gaugesFollowLights)
        {
            static const unsigned char kGaugeDtorBytes[] = { 0x56, 0x8B, 0xF1, 0x8B, 0x8E, 0xC4, 0x00, 0x00, 0x00 };
            const bool dtors =
                InstallHook("Instrument-Abbau", kGaugeDtorDelete, kGaugeDtorBytes, sizeof(kGaugeDtorBytes),
                            reinterpret_cast<void *>(&HookGaugeDtorDelete), reinterpret_cast<void **>(&g_origGaugeDtorDelete)) &&
                InstallHook("Instrument-Abbau 2", kGaugeDtor, kGaugeDtorBytes, sizeof(kGaugeDtorBytes),
                            reinterpret_cast<void *>(&HookGaugeDtor), reinterpret_cast<void **>(&g_origGaugeDtor));
            for (std::uintptr_t site : { kGaugeCallSpeedo, kGaugeCallTach })
            {
                if (!dtors)
                {
                    break; // ohne Abbau-Hook keine eigenen Bilder (sonst Zeiger auf freigegebenen Speicher)
                }
                unsigned char expected[5] = { 0xE8 };
                unsigned char replacement[5] = { 0xE8 };
                const auto rel = static_cast<std::int32_t>(kGaugeCreate - (site + 5));
                const auto relHook = static_cast<std::int32_t>(reinterpret_cast<std::uintptr_t>(&HookGaugeCreate) - (site + 5));
                std::memcpy(expected + 1, &rel, 4);
                std::memcpy(replacement + 1, &relHook, 4);
                PatchBytes("Instrument-Aufbau", site, expected, replacement, sizeof(expected));
            }
        }

        // 11.5d: Lage und Farbe jeder Leuchte für den Glow von dx11z (Blinker vorn und hinten, Farbe der Leuchte)
        for (const auto & site : { std::make_pair(kLampCall, reinterpret_cast<void *>(&LampTestDetour)),
                                   std::make_pair(kLampCallMirr, reinterpret_cast<void *>(&LampTestMirroredDetour)) })
        {
            unsigned char expected[5] = { 0xE8 };
            unsigned char replacement[5] = { 0xE8 };
            const auto rel = static_cast<std::int32_t>(kLampTest - (site.first + 5));
            const auto relHook = static_cast<std::int32_t>(reinterpret_cast<std::uintptr_t>(site.second) - (site.first + 5));
            std::memcpy(expected + 1, &rel, 4);
            std::memcpy(replacement + 1, &relHook, 4);
            PatchBytes("Leuchten-Abfrage", site.first, expected, replacement, sizeof(expected));
        }

        // 9.10f: Glow der Leuchten bei Fernlicht heller. Je 9 Bytes → CALL + 4 × NOP.
        {
            struct GlowSite { const char * name; std::uintptr_t at; unsigned char orig[9]; void * hook; bool on; };
            const GlowSite sites[] = {
                { "Leuchten-Glow Fernlicht", 0x43D195, { 0xD9, 0x55, 0x10, 0xD8, 0x1D, 0x04, 0x26, 0x5B, 0x00 },
                  reinterpret_cast<void *>(&LampGlowBoostDetour), g_highGlow > 1.0f },
                { "Leuchten-Glow Alpha", 0x43D3BA, { 0xD9, 0x45, 0x10, 0xD8, 0x0D, 0x10, 0x37, 0x5B, 0x00 },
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

        // 9.11e: Mindestgröße des Scheinwerfer-Glows. Je 6 Bytes → CALL + NOP.
        if (g_glowMinSize > 0.0f)
        {
            struct SizeSite { const char * name; std::uintptr_t at; unsigned char orig[6]; void * hook; };
            const SizeSite sites[] = {
                { "Leuchten-Glow Groesse", 0x43D26D, { 0xD9, 0x45, 0x10, 0xD8, 0x4D, 0x08 },
                  reinterpret_cast<void *>(&LampGlowSizeDetour) },
                { "Leuchten-Glow Groesse Hoehe", 0x43D284, { 0xD8, 0x45, 0x08, 0xD8, 0x4D, 0x10 },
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

        // 11.5f: Die Leuchten-Logik (0x439360) setzt die Blinker vorn (4/5) auf den Takt P, hinten (6/7) auf "nicht P"
        // (MOV EAX,EDI; NOT EAX; AND EAX,1). Ohne das NOT blinken alle Leuchten einer Seite gleichzeitig.
        if (g_signalsInSync)
        {
            static const unsigned char kNotBytes[] = { 0x8B, 0xC7, 0xF7, 0xD0, 0x83, 0xE0, 0x01 };
            static const unsigned char kNotPatch[] = { 0x8B, 0xC7, 0x90, 0x90, 0x83, 0xE0, 0x01 };
            PatchBytes("Blinker hinten links im Takt", 0x439438, kNotBytes, kNotPatch, sizeof(kNotBytes));
            PatchBytes("Blinker hinten rechts im Takt", 0x439470, kNotBytes, kNotPatch, sizeof(kNotBytes));
        }

        // B19: Das Spiel nimmt je Strecken-Abschnitt die erste Detailstufe, deren Reichweite die Entfernung
        // abdeckt; die gröberen Stufen schließen nicht dicht an (Himmel scheint durch). Die Schleife davor
        // bleibt (jenseits der letzten Reichweite wird nichts gezeichnet), nur der Zeiger zeigt immer auf Stufe 0:
        // LEA EAX,[ESI+ESI*2]; LEA EDX,[EDI+EAX*4+0x64]  ->  LEA EDX,[EDI+0x64]; NOP x4
        if (g_trackDetail >= 1 || g_trackDiag >= 1)
        {
            static const unsigned char kLodBytes[] = { 0x8D, 0x04, 0x76, 0x8D, 0x54, 0x87, 0x64 };
            static const unsigned char kLodPatch[] = { 0x8D, 0x57, 0x64, 0x90, 0x90, 0x90, 0x90 };
            // Mit Diagnose (B21) oder TrackDetail = 3 (gröbste Stufe, Test) wählt TrackLevelSelect die Stufe,
            // sonst reicht der Byte-Patch auf Stufe 0.
            const bool lod = (g_trackDiag >= 1 || g_trackDetail == 3)
                                 ? PatchJump("Strecke Detailstufe (Diagnose)", kTrackLod, kLodBytes, sizeof(kLodBytes),
                                             reinterpret_cast<void *>(&TrackLevelDetour))
                                 : PatchBytes("Strecke feinste Detailstufe", kTrackLod, kLodBytes, kLodPatch, sizeof(kLodBytes));

            // TrackDetail = 2: Liegt der Abschnitt jenseits der letzten Reichweite, zeichnet das Spiel ihn nicht
            // (POP EDI; POP ESI -> return). Stattdessen zum Zeichnen springen; das geht nur zusammen mit dem
            // Patch oben, denn ESI zeigt dann hinter die Tabelle. Welche Abschnitte in Frage kommen, entscheidet
            // weiter die Chunk-Auswahl (0x47F550) bzw. DrawDistanceScale.
            if (g_trackDetail == 2 && lod)
            {
                static const unsigned char kCutBytes[] = { 0x5F, 0x5E, 0x5B };
                static const unsigned char kCutPatch[] = { 0xEB, 0x07, 0x5B }; // JMP 0x450E86
                PatchBytes("Strecke ohne Reichweiten-Grenze", kTrackCutoff, kCutBytes, kCutPatch, sizeof(kCutBytes));
            }

            // TrackDetail = 1 mit TrackRange > 1: Die Grenze je Abschnitt bleibt, liegt aber um den Faktor weiter.
            // Fängt Abschnitte, die knapp vor ihren Nachbarn wegfallen (fehlendes Dreieck), ohne alles Ausgewählte
            // ungefiltert zu zeichnen wie TrackDetail = 2.
            // 3C.4 F2: Mit TrackRangeFollowsView = 1 ist der Faktor max(TrackRange, D / 600) und wird je Aufruf aus der
            // Sichtweite der Ansicht berechnet; der Detour läuft dann auch bei TrackRange = 1.
            if (g_trackDetail == 1 && lod && (g_trackRange > 1.0f || g_trackFollowView))
            {
                static const unsigned char kDistBytes[] = { 0xDF, 0x6D, 0xF0, 0x8D, 0x04, 0x76, 0xD9, 0x5D, 0xF4 };
                PatchJump(g_trackFollowView ? "Strecke Reichweite x max(TrackRange, D/600)" : "Strecke Reichweite x TrackRange",
                          kTrackDist, kDistBytes, sizeof(kDistBytes), reinterpret_cast<void *>(&TrackDistDetour));
            }
        }

        // 3C.4 F2 bei TrackDetail = 0: nur die Grenze hinter der letzten Stufe mit max(1, D / 600) mitziehen, die
        // Stufenwahl bleibt wie im Spiel. Gleiche Stelle wie TrackDetail = 2, das sich mit 0 ausschließt.
        if (g_trackDetail == 0 && g_trackFollowView)
        {
            static const unsigned char kCutBytes0[] = { 0x5F, 0x5E, 0x5B, 0x8B, 0xE5 };
            PatchJump("Strecke letzte Stufe bis D/600 (TrackDetail 0)", kTrackCutoff, kCutBytes0, sizeof(kCutBytes0),
                      reinterpret_cast<void *>(&TrackCutoffDetour));
        }

        // B21-Diagnose: Dreieck-Clipper von EAGL gegenprüfen.
        if (g_clipDiag >= 1)
        {
            static const unsigned char kClipA[] = { 0x55, 0x8B, 0xEC, 0x83, 0xEC, 0x14 };
            static const unsigned char kClipB[] = { 0x55, 0x8B, 0xEC, 0x83, 0xEC, 0x18 };
            InstallHook("EAGL-Clipper A (B21)", 0x54C030, kClipA, sizeof(kClipA), reinterpret_cast<void *>(&ClipHook<0>),
                        &g_clipOrig[0]);
            InstallHook("EAGL-Clipper B (B21)", 0x5498B0, kClipB, sizeof(kClipB), reinterpret_cast<void *>(&ClipHook<1>),
                        &g_clipOrig[1]);
        }

        // B21-Diagnose: verworfene Strecken-Objekte protokollieren (1) bzw. zusätzlich zeichnen (2).
        if (g_trackDiag >= 1)
        {
            static const unsigned char kFlagBytes[] = { 0xA9, 0x00, 0x00, 0x04, 0x00, 0x74, 0x18, 0xA0, 0xE6, 0x97,
                                                        0x61, 0x00, 0x84, 0xC0, 0x74, 0x0F };
            PatchJump("Strecke Objekt-Diagnose (B21)", kTrackFlags, kFlagBytes, sizeof(kFlagBytes),
                      reinterpret_cast<void *>(&TrackFlagDetour));
        }

        // B15: Listen der Render-Warteschlange für dx11z markieren (nur Markierung, das Spiel zeichnet unverändert).
        {
            static const unsigned char kStateCall[] = { 0xFF, 0x15, 0x7C, 0xD9, 0x6B, 0x00 };
            static const unsigned char kList4[] = { 0x8B, 0x4E, 0x10, 0x8B, 0x11 };
            static const unsigned char kDrain[] = { 0xE9, 0xC8, 0xF3, 0xFF, 0xFF };
            PatchJump("Warteschlange Liste 1 (B15)", 0x46666D, kStateCall, sizeof(kStateCall), reinterpret_cast<void *>(&QueueList1Detour));
            PatchJump("Warteschlange Liste 2 (B15)", 0x4666B6, kStateCall, sizeof(kStateCall), reinterpret_cast<void *>(&QueueList2Detour));
            PatchJump("Warteschlange Liste 3 (B15)", 0x466703, kStateCall, sizeof(kStateCall), reinterpret_cast<void *>(&QueueList3Detour));
            PatchJump("Warteschlange Liste 4 (B15)", 0x466744, kList4, sizeof(kList4), reinterpret_cast<void *>(&QueueList4Detour));
            PatchJump("Warteschlange Ende (B15)", 0x467293, kDrain, sizeof(kDrain), reinterpret_cast<void *>(&QueueDrainDetour));
        }

        // B15: Mit Guard-Band (dx11z, [World] GuardBand) verwirft EAGL_CullMesh Meshes und Dreiecke erst hinter den
        // Guard-Grenzen (Clip-Code Byte 0, 0x3C) statt schon hinter dem Bildrand (Byte 1, 0x3C00). Teile knapp außerhalb
        // des Bildes kommen so bei dx11z an und erscheinen in der Wasserspiegelung. near/far (0x03) bleiben.
        if (g_guardBand)
        {
            static const unsigned char kMeshBytes[] = { 0xF7, 0xC3, 0x00, 0x00, 0x03, 0x3C };
            static const unsigned char kMeshPatch[] = { 0xF7, 0xC3, 0x00, 0x00, 0x3F, 0x00 };
            static const unsigned char kTriBytes[] = { 0x81, 0xE3, 0x03, 0x3C, 0x00, 0x00 };
            static const unsigned char kTriPatch[] = { 0x81, 0xE3, 0x3F, 0x00, 0x00, 0x00 };
            PatchBytes("Mesh-Verwerfen am Guard-Band (B15)", 0x5409E4, kMeshBytes, kMeshPatch, sizeof(kMeshBytes));
            for (std::uintptr_t site : { 0x540A79u, 0x540AD1u, 0x540B34u, 0x540B84u })
                PatchBytes("Dreieck-Verwerfen am Guard-Band (B15)", site, kTriBytes, kTriPatch, sizeof(kTriBytes));
        }

        if (g_guardBand && g_clipMargin > 0.0f)
        {
            static const unsigned char kClipRect[] = { 0x8B, 0x01, 0x57, 0xBA, 0x01, 0x00, 0x00, 0x00 };
            InstallHook("Clip-Rechteck mit Rand (B15)", 0x540820, kClipRect, sizeof(kClipRect), reinterpret_cast<void *>(&ClipRectHook),
                        &g_clipRectOrig);
            Log("B15: Clip-Rechteck + %.2f je Seite", g_clipMargin);
        }

        if (g_cullRadiusScale > 1.0f)
        {
            static const unsigned char kSphere[] = { 0x83, 0xEC, 0x0C, 0x8D, 0x44, 0x24, 0x00, 0x56 };
            InstallHook("Objekt-Kugeltest mit Rand (B15)", 0x539480, kSphere, sizeof(kSphere), reinterpret_cast<void *>(&SphereHook),
                        &g_sphereOrig);
            Log("B15: Kugeltest-Radius x %.2f", g_cullRadiusScale);
        }

        // Stand der Schalter, nach denen oben Hooks gesetzt wurden (ReloadConfig meldet Änderungen daran)
        g_hookSettings = HookSettings();
    }
}

using namespace lfsp;


// 12.4: Liste aller Autos (Spiel: 0x5E8B34, Zähler 0x5E8B58) und ihre Kapazität (9 oder [Cars] MaxCars), für
// dx11z und nfs5_enhanced (Interpolation), die die Liste selbst lesen. *list zeigt danach auf die aktuelle Liste.
extern "C" __declspec(dllexport) int LfspCarList(void *** list)
{
    if (list)
    {
        *list = reinterpret_cast<void **>(CarAddr(kCarList));
    }
    return g_maxCars;
}

// Zähler der Neuladungen von lfsp.ini ([General] ReloadKey). dx11z liest bei einer Änderung seine Werte nach.
extern "C" __declspec(dllexport) int LfspConfigGeneration()
{
    return g_configGeneration;
}

// B15: Liste der Render-Warteschlange, die gerade gezeichnet wird (0 = keine), für dx11z.
extern "C" __declspec(dllexport) int LfspQueueList()
{
    return g_queueList;
}

// Baujahr des Spielerautos im laufenden Rennen (0 = unbekannt / Menü), für dx11z (Lichtfarbe nach Baujahr, 9.9).
extern "C" __declspec(dllexport) int LfspPlayerCarYear()
{
    return InFrontend() ? 0 : g_playerYear;
}

// Farbton des Scheinwerferlichts nach Baujahr des Spielerautos (9.9): rgb[3] = Faktoren für die Lichtfarbe
// des Treibers. Rückgabe: Baujahr, 0 = kein Farbton (aus, Menü, Jahr unbekannt); rgb bleibt dann unverändert.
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

// Farbton für ein beliebiges Rennauto (Gegner-Scheinwerfer, 9.11): car = Fahrzeug-Objekt aus 0x5E8B34.
// Rückgabe: Baujahr, 0 = kein Farbton (aus, Menü, Auto unbekannt); rgb bleibt dann unverändert.
extern "C" __declspec(dllexport) int LfspHeadlightTintForCar(const void * car, float * rgb)
{
    if (!car || !rgb || !g_colourByYear || InFrontend())
    {
        return 0;
    }
    // Baujahr aus dem zuletzt aktualisierten Modell dieses Fahrzeug-Objekts (UpdateYear)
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

// Fernlicht des Spielerautos (9.10): 0 = Abblendlicht, 1 = Fernlicht, dazwischen beim Überblenden.
// dx11z fragt das je Bild ab; die Taste wird bei jedem Aufruf gelesen.
extern "C" __declspec(dllexport) float LfspHighBeam()
{
    return UpdateHighBeam();
}

// Leuchten eines Modells (11.5d), model = [car + 0x74C]: je bekannte Leuchte Nummer (Byte in [model + 0x2D4]),
// Lage am Modell und Farbe 0xAARRGGBB. Bekannt ist eine Leuchte, sobald das Spiel sie einmal gezeichnet hat.
// Rückgabe: Anzahl der Einträge in out (höchstens max). LfspLamp steht in lfsp_api.h (gemeinsam mit dx11z).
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
    // B49: Verdeck des Modells für den Niederschlag im Cockpit, 0 zu … 1 offen. Reihenfolge: Verdeck-Animation von LFSP
    // (Slot 1, Wert / max wie beim Motorgeräusch), noroof der .tpg (Modell + 0x2BC, R3DCar::IsOpenTop, 550 Spyder),
    // starres Verdeck Teil 41 der Rennvariante (offen = nicht die geschlossene Variante, wie ApplyMenuParts), sonst zu.
    float CabinRoof(void * model, int & source)
    {
        source = 0;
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

// B49 (BUGS.md §41): Blick vom Fahrersitz für den Niederschlag von dx11z, bei jedem Niederschlags-Draw gefragt.
// Fahrersitz = Kameratyp 0/1 (beide an drivercampos, Game_CamInitRace → 0x5CF620, KAMERA.md §1), nicht im
// Rückspiegel-Durchgang (Bit 0x10 in [0x627F43], R_DrawMirrorView), nicht Freecam oder Cinematic. Auch in der
// Wiederholung (Kamera-Liste 0, 2, 5). Lage und Achsen vom Zielauto der Kamera (CAMERA_BLOCKS[0] + 0).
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

// Die Exporte müssen zu den Typen in lfsp_api.h passen, die dx11z benutzt.
static_assert(std::is_same_v<decltype(&LfspCabin), LfspCabinFn>);
static_assert(std::is_same_v<decltype(&LfspCarList), LfspCarListFn>);
static_assert(std::is_same_v<decltype(&LfspConfigGeneration), LfspConfigGenerationFn>);
static_assert(std::is_same_v<decltype(&LfspQueueList), LfspQueueListFn>);
static_assert(std::is_same_v<decltype(&LfspPlayerCarYear), LfspPlayerCarYearFn>);
static_assert(std::is_same_v<decltype(&LfspHeadlightTint), LfspHeadlightTintFn>);
static_assert(std::is_same_v<decltype(&LfspHeadlightTintForCar), LfspHeadlightTintForCarFn>);
static_assert(std::is_same_v<decltype(&LfspHighBeam), LfspHighBeamFn>);
static_assert(std::is_same_v<decltype(&LfspModelLamps), LfspModelLampsFn>);

BOOL APIENTRY DllMain(HMODULE module, DWORD reason, LPVOID)
{
    if (reason == DLL_PROCESS_ATTACH)
    {
        DisableThreadLibraryCalls(module);
        Init(module);
    }
    return TRUE;
}
