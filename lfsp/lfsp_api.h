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

// LfspSmokeInfo: tire smoke values of the player's car for the dx11z info panel ([Debug] SmokeInfoKey).
struct LfspSmokeWheel
{
    float heat;       // surface temperature, C
    float core;       // core temperature, C
    float power;      // friction power, W/kg
    float target;     // smoke amount from heat and power, 0-1
    float amount;     // smoke amount after the onset ramp, 0-1
    float slideQ;     // sliding speed sideways, m/s
    float slideL;     // sliding speed lengthways, m/s
    float coolTau;    // cooling time constant, s
    float throwSpeed; // throw back of a spinning wheel, m/s
    int particles;
    int maxParticles;
};

struct LfspSmokeInfoData
{
    int version; // 1
    float dry;   // 0 wet ... 1 dry
    float smokeTemp;
    float fullTemp;
    float fullPower;
    float rampTime;
    LfspSmokeWheel wheel[4]; // front left, front right, rear left, rear right
};

static_assert(sizeof(LfspSmokeWheel) == 44 && sizeof(LfspSmokeInfoData) == 200,
              "LfspSmokeInfoData is shared between lfsp.asi and dx11z, its layout must not change");

// Returns 1 and fills out while the panel is switched on and the player's car is driving, else 0.
using LfspSmokeInfoFn = int(__cdecl *)(LfspSmokeInfoData * out);

// LfspCabin (B49, BUGS.md §41): the view from the driver's seat for dx11z's rain and snow. Asked at each precipitation
// draw, so the rear view mirror pass (R_DrawMirrorView sets bit 0x10 of [0x627F43] around its R_DrawScene) is told apart.
// Axes and half extents are those of the camera's target car (Car_tObj + 0x364/0x370/0x37C, + 0x3A8/0x3AC/0x3B0);
// eye = camera (CAMERA_BLOCKS[0] + 0x24) in the space of the car. A new field means a new version at the end.
struct LfspCabinData
{
    int version;      // 1
    int cameraType;   // CAMERA_BLOCKS[0] + 0xBC: 0 BumperCam, 1 BumperCam2 (both at drivercampos, KAMERA.md)
    int cockpit;      // 1 = this draw is the driver's view (type 0/1, not the mirror, Freecam or Cinematic)
    int roofSource;   // where roof comes from: 0 nothing known (closed), 1 roof animation, 2 noroof, 3 race part 41, 4 Targa panel
    float roof;       // 0 closed ... 1 open
    float right[3];   // axes of the car in the world
    float up[3];
    float forward[3];
    float eye[3];     // camera in the space of the car: x right, y up, z forward (m)
    float half[3];    // half extents of the car's box: width, height, length (m)
    float speed;      // forward speed of the car (m/s)
    unsigned reasons; // not the driver's view because: 1 menu, 2 camera type, 4 mirror, 8 Freecam, 16 Cinematic, 32 no car
};

static_assert(sizeof(LfspCabinData) == 88 && offsetof(LfspCabinData, right) == 20 && offsetof(LfspCabinData, speed) == 80,
              "LfspCabinData is shared between lfsp.asi and dx11z, its layout must not change");

// Fills out (always, version 1) and returns out->cockpit.
using LfspCabinFn = int(__cdecl *)(LfspCabinData * out);

// LfspPartShares: parts of a car that LFSP fades out (the roof panel of a Targa, [General] RoofPanelTime). 'layer' is the
// R3DCarLOD that is drawn. Fills at most 'max' entries and returns their number; a part that is not named is drawn as always.
// Asking also tells LFSP that the driver can leave out parts; without that LFSP builds the car again without them.
struct LfspPartShare
{
    int part;    // number of the part (.crp 'Base' + 0x44)
    float share; // 0 gone ... 1 fully there
};

static_assert(sizeof(LfspPartShare) == 8, "LfspPartShare is shared between lfsp.asi and dx11z, its layout must not change");

using LfspPartSharesFn = int(__cdecl *)(const void * layer, LfspPartShare * out, int max);
