// lfsp_addr.h – Adressen in Porsche.exe v3.5, die mehrere Dateien von lfsp.asi brauchen (lfsp.cpp, weather.cpp,
// tyresmoke.cpp, coverage.cpp). Namen in Klammern wie in der Ghidra-Datenbank. Bis v9w hatte jede Datei ihre eigenen.
#pragma once

#include <cstdint>

namespace lfsp_addr
{
    // ---- Himmel und Wetter ----
    constexpr std::uintptr_t kSkyCurrent = 0x45DD80; // (Sky_GetCurrent) cdecl → aktueller Himmel
    constexpr std::uintptr_t kSkyRain    = 0x45D000; // (Sky_InterpLerp18) thiscall(Himmel) → float Regen
    constexpr std::uintptr_t kSkySnow    = 0x45CFD0; // (Sky_InterpLerp20) thiscall(Himmel) → float Schnee

    // ---- Speicher ----
    constexpr std::uintptr_t kGameNew = 0x59EF90; // (kHudAlloc) cdecl(Größe) → Speicher des Spiels

    // ---- Spielzustand ----
    constexpr std::uintptr_t kFeGlobal     = 0x65B928; // (FRONT_END) != 0 im Frontend
    constexpr std::uintptr_t kGameMode     = 0x5E99F4; // (Game_gReplayState) < 2 Rennen, >= 2 Wiederholung
    constexpr std::uintptr_t kSimStepCount = 0x606AC4; // (Sim_gStepCount) Zähler der Simulationsschritte
    constexpr std::uintptr_t kCops         = 0x657414; // (Game_gCops) Polizei im Rennen

    // ---- Autos ----
    // (CAR_LIST_RACERS) alle Autos außer dem Verkehr, [0] = Spieler, 9 Plätze. Mit [Cars] MaxCars > 9 verlegt:
    // in lfsp.cpp über CarAddr lesen; an der alten Stelle stehen dann die ersten 9 (HookCarAdd).
    constexpr std::uintptr_t kCarList      = 0x5E8B34;
    constexpr std::uintptr_t kCarListCount = 0x5E8B58; // (CAR_LIST_RACERS_COUNT) wird nicht verlegt
}
