// lfsp_addr.h – addresses in Porsche.exe v3.5 that several files of lfsp.asi need (lfsp.cpp, weather.cpp,
// tyresmoke.cpp, coverage.cpp). Names in brackets as in the Ghidra database. Until v9w every file had its own.
#pragma once

#include <cstdint>

namespace lfsp_addr
{
    // ---- Sky and weather ----
    constexpr std::uintptr_t kSkyCurrent = 0x45DD80; // (Sky_GetCurrent) cdecl → current sky
    constexpr std::uintptr_t kSkyRain    = 0x45D000; // (Sky_InterpLerp18) thiscall(sky) → float rain
    constexpr std::uintptr_t kSkySnow    = 0x45CFD0; // (Sky_InterpLerp20) thiscall(sky) → float snow

    // ---- Memory ----
    constexpr std::uintptr_t kGameNew = 0x59EF90; // (kHudAlloc) cdecl(size) → memory of the game

    // ---- Game state ----
    constexpr std::uintptr_t kFeGlobal     = 0x65B928; // (FRONT_END) != 0 in the front end
    constexpr std::uintptr_t kGameMode     = 0x5E99F4; // (Game_gReplayState) < 2 race, >= 2 replay
    constexpr std::uintptr_t kSimStepCount = 0x606AC4; // (Sim_gStepCount) counter of the simulation steps
    constexpr std::uintptr_t kCops         = 0x657414; // (Game_gCops) police in the race

    // ---- Cars ----
    // (CAR_LIST_RACERS) all cars except the traffic, [0] = player, 9 places. Moved with [Cars] MaxCars > 9:
    // in lfsp.cpp read it through CarAddr; the old place then holds the first 9 (HookCarAdd).
    constexpr std::uintptr_t kCarList      = 0x5E8B34;
    constexpr std::uintptr_t kCarListCount = 0x5E8B58; // (CAR_LIST_RACERS_COUNT) is not moved
}
