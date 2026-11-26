// lfsp_api.h – exports of lfsp.asi and their types, one header for lfsp.asi and dx11z. lfsp.asi declares its
// exports with these types (a change shows up at compile time on both sides); dx11z casts GetProcAddress to them.
#pragma once

#include <cstddef>
#include <cstdint>

// LfspModelLamps: one known lamp of a car model, position on the model and colour 0xAARRGGBB.
struct LfspLamp
{
    int number;
    float pos[3];
    std::uint32_t colour;
};

static_assert(sizeof(LfspLamp) == 20 && offsetof(LfspLamp, pos) == 4 && offsetof(LfspLamp, colour) == 16,
              "LfspLamp is shared between lfsp.asi and dx11z, its layout must not change");

using LfspCarListFn = int(__cdecl *)(void *** list);
using LfspConfigGenerationFn = int(__cdecl *)();
using LfspQueueListFn = int(__cdecl *)();
using LfspPlayerCarYearFn = int(__cdecl *)();
using LfspHeadlightTintFn = int(__cdecl *)(float * rgb);
using LfspHeadlightTintForCarFn = int(__cdecl *)(const void * car, float * rgb);
using LfspHighBeamFn = float(__cdecl *)();
using LfspModelLampsFn = int(__cdecl *)(const void * model, LfspLamp * out, int max);
using LfspNightGradeFn = int(__cdecl *)(float * rgb);
using LfspNightSyntheticFn = int(__cdecl *)();
using LfspNightGradeExFn = int(__cdecl *)(float * out);
using LfspWeatherFxFn = int(__cdecl *)(float * out);
using LfspWeatherCarFn = int(__cdecl *)(float * out);
using LfspWeatherStateFn = int(__cdecl *)(float * out);
