// lfsp_internal.h – shared declarations of the LFSP plugin (lfsp.asi): game addresses, types, settings
// and functions that more than one source file uses. The definitions are in the .cpp files named above each
// group.

#pragma once

#include <windows.h>
#include <mmsystem.h>
#include <tlhelp32.h>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <initializer_list>
#include <intrin.h>
#include <map>
#include <set>
#include <string>
#include <type_traits>
#include <utility>
#include <vector>

#include "lfsp_addr.h"
#include "lfsp_api.h"
#include "lfsp_hook.h"
#include "lfsp_ini.h"
#include "lfsp_keys.h"
#include "windows_table.h"
#include "carlimit_table.h"

namespace lfsp_weather
{
    void Install(const char * ini, void (*log)(const char *, ...)); // weather.cpp
    void Reload();
    void NoteFrontend();
    int RoofHint();
    bool WeatherState(float * out8);
    bool GroundBelow(const float * pos, float * height);
}

namespace lfsp_coverage
{
    void Install(const char * ini, const char * dir, void (*log)(const char *, ...)); // coverage.cpp
}

namespace lfsp_smoke // tiresmoke.cpp, [TireSmoke]
{
    void Configure(const char * ini, void (*log)(const char *, ...), bool reload);
    bool Wanted();
    bool InCockpit();
    void AfterSetUpdate(void * set, int enable);
    void AfterTick();
    void Forget(void * set);
    void ToggleInfo();
}

namespace lfsp
{
    // ======== Game addresses, constants and types ========

    // model.cpp
    using namespace lfsp_addr;
    constexpr std::uint32_t kExpectedTimestamp = 0x393C2E8F;
    constexpr std::uintptr_t kModelLoad   = 0x441A10; // model vtable slot 1: load(name)
    constexpr std::uintptr_t kModelUpdate = 0x438440; // model vtable slot 9: update each frame
    constexpr std::uintptr_t kSetAnimSlot = 0x4380D0; // mesh animation: set frame (model, slot, value)
    constexpr std::uintptr_t kBuildGeo    = 0x43C1B0; // render layer: geometry parts from the .crp by the variant table

    // track section: chosen detail level -> pointer (RDrawArticleBundle__QueueChunk)
    constexpr std::uintptr_t kTrackLod    = 0x450E86;
    constexpr std::uintptr_t kTrackCutoff = 0x450E7D; // track section: beyond the last range -> return
    constexpr std::uintptr_t kTrackDist   = 0x450E48; // track section: distance² for the range compare
    constexpr std::uintptr_t kTrackFlags  = 0x450F81; // track object: test 0x40000 + detail switch (else dropped)
    constexpr std::uintptr_t kCrpBase     = 0x59F870; // .crp: start of the entry table
    constexpr std::uintptr_t kCrpChild    = 0x59F7C0; // .crp entry: sub-entry with a tag
    constexpr std::uintptr_t kKeyBase     = 0x5E5084; // tag template (upper 16 bits) for sub-entries
    constexpr std::size_t kLayerEntrySize = 0x54;     // list entry: +0 part entry, +0x44 -> head (byte 9 = animation)
    constexpr std::uintptr_t kAlloc       = 0x59EFF0; // allocate engine memory (cdecl, size), like 0x43C1B0

    // free engine memory (cdecl); R3DCarLOD__Clear frees entry + 0x40 this way
    constexpr std::uintptr_t kFree        = 0x59F050;

    // offsets in the model object
    constexpr std::size_t kModelCar       = 0xF4;  // -> car object
    constexpr std::size_t kModelListOn    = 0x47C; // part list active
    constexpr std::size_t kModelAnimSlots = 0x568; // 8 mesh animations of 0x14 each: frame, next frame, share, max
    constexpr std::size_t kModelDamage    = 0x6A8; // 10 floats: damage by zone that the shape shows (compared at each update)
    constexpr std::size_t kAnimSlotSize   = 0x14;
    constexpr int kAnimSlotCount = 8;
    constexpr int kAnimSlotRoof  = 1;              // menu: FE_SetCarAnimSlot(…, 1, 0..255)
    constexpr float kRoofEndMargin = 0.001f;       // distance to the last frame of the roof animation

    // offsets in the car object
    constexpr std::size_t kCarConfig      = 0x558;
    constexpr std::size_t kCarStyle       = 0x568; // 0-based, .tpg [styleN] = style + 1
    constexpr std::size_t kCarPartTable   = 0x56C; // 120 int: variant per part
    constexpr std::size_t kCarHasRoof     = 0x594;
    constexpr std::size_t kCarFlags       = 0x52C; // race: player 0x105, opponent 0xB (test run 8.3)
    constexpr std::size_t kCfgRoof        = 0x510;
    constexpr std::size_t kCarLampBits    = 0xD87; // bit 0 light switch, bit 3/4 indicator left/right (lamp logic 0x439360)
    constexpr std::size_t kModelTweens    = 0x64;  // -> timed channels (R3DCar__Update)
    constexpr std::size_t kModelPopUpOpen = 0x70;  // opening angle of the pop-up headlights, 0 = none
    constexpr std::size_t kModelPopUpState = 0x567; // last light switch that the pop-up logic has seen
    constexpr std::size_t kPopUpTween     = 0x110; // pop-up channel: start time, duration, from, to
    constexpr std::uintptr_t kGameTime    = 0x53BFD0; // game time in ms (as in 0x439531)
    constexpr DWORD kPopUpTimeMs          = 1000;  // time for the whole way, as in the game (0x3E8)
    constexpr std::size_t kCarSpecs       = 0x760; // -> carSpecs: copy of the .sim (0x1C4), starts with the name "1956 356 A coupe 1.6L"
    constexpr unsigned kCarFlagPlayer     = 0x100; // assumption from 8.3, see ApplyTo
    constexpr unsigned kCarFlagTraffic    = 0x10;  // AIHigh_Traffic (doc/VERKEHR.md §1)
    constexpr std::size_t kCarSlot        = 0x520; // number of the car in the race
    // [car + kCarConfig] + 0x268: name of the .sim file (specname in fe_out.txt); Sim_LoadCarSpecs 0x49C6C0 takes default.sim
    // when there is no such file (0x49C79F-0x49C7F1)
    constexpr std::size_t kConfigSpecName = 0x268;
    constexpr int kPartWindowOuter = 35;
    constexpr int kPartWindowInner = 47;
    constexpr int kPartStaticRoof  = 41; // rigid roof (race), off in the menu
    constexpr int kGeometryParts   = 0x3C; // table: 0..0x3B geometry, from 0x3C textures

    // Roof panel of the Targas (901, 964, 993; doc/FENSTER-VERDECK.md §7): "SunRoof", on the 993 also the glass seen from
    // inside. The bar, the rear window and the frame are part 7. Layers after kPanelLastLayer have no interior below the panel
    // (964, 993: the road would show through the car), there it stays.
    constexpr int kPartPanel         = 8;
    constexpr int kPartPanelInside   = 57;
    constexpr unsigned kPanelLastLayer = 5;
    constexpr int kNoVariant         = -1; // variant table: no part has it (the game uses it for part 41 of coupes)
    using LoadFn        = int (__thiscall *)(void * model, const char * name);
    using UpdateFn      = void (__thiscall *)(void * model);
    using SetAnimSlotFn = void (__thiscall *)(void * model, int slot, float value);
    using BuildGeoFn    = void (__thiscall *)(void * layer, void * crp);
    using CrpBaseFn     = unsigned char * (__thiscall *)(void * crp);
    using CrpChildFn    = unsigned char * (__thiscall *)(void * entry, std::uint32_t tag);
    using AllocFn       = void * (__cdecl *)(std::size_t size);
    using FreeFn        = void (__cdecl *)(void * p);

    // config.cpp
    struct WindowValues
    {
        int outer = 0;
        int inner = 0;
    };

    // model.cpp
    struct AnimSlotSnapshot
    {
        int frame = -1;
        float frac = 0.0f;
        float max = 0.0f;
    };

    // A geometry part from the .crp (head at part + 0x44)
    struct PartInfo
    {
        int part = 0;
        int variant = 0;
        int slot = 0;   // mesh animation (0 = none)
        int flags = 0;
    };

    struct Layer
    {
        void * layer = nullptr;
        void * crp = nullptr;
        std::uint32_t vtable = 0; // when built; a deleted object has a different one afterwards
    };

    // A window in a render layer: list entry, position buffer (entry + 0x40), height on the axis
    struct ShiftEntry
    {
        unsigned char * entry = nullptr;
        float * buf = nullptr;
        std::uint32_t n = 0;
        float height = 0.0f;
        float slope = 0.0f; // change on the side axis per unit on the up axis (fitted line through the vertices)
        float beltA = 0.0f; // belt line (lower edge of the closed window): up = beltA + beltB · along
        float beltB = 0.0f;
        std::vector< float > orig; // positions when collected (with any damage deformation)
        bool own = false; // made by the plugin (else by the game for the damage model)
    };

    struct ModelState
    {
        std::string name;
        std::vector< Layer > layers;
        std::vector< std::pair< int, int > > roofSaved; // part, original variant
        float roofStartValue = -1.0f;                    // position after switching on (open/closed)
        bool roofStartChecked = false;                   // race: rigid start roof already replaced?
        int jiggle = 0;                                  // 2: move the animations after a rebuild, 1: move them back
        float jiggleFrom[8] = {};
        float jiggleTo[8] = {};
        float slotValues[8] = {};
        bool windowsOpen = false;
        bool windowShiftOnly = false; // no open variant ([Windows] missing): windows stay down in the door
        bool reapplyShift = false;    // after a rebuild, lower the lowered windows again
        WindowValues closed;
        unsigned windowToggleSeen = 0;
        unsigned roofToggleSeen = 0;
        std::vector< ShiftEntry > shifts; // moved windows (measure build 8.3e)
        float shiftApplied = 0.0f;        // way applied now, in window heights
        float shiftFrom = 0.0f;
        float shiftTo = 0.0f;
        double shiftStart = 0.0; // AnimNowMs
        bool shiftAnimating = false;
        bool roofAnimating = false;
        double roofStart = 0.0;  // AnimNowMs
        float roofFrom = 0.0f;
        float roofTo = 0.0f;
        float panelOpen = 0.0f;    // roof panel of a Targa: 0 there ... 1 gone
        float panelFrom = 0.0f;
        float panelTo = 0.0f;
        double panelStart = 0.0;   // AnimNowMs
        bool panelAnimating = false;
        std::vector< std::pair< int, int > > panelSaved; // part, variant: panel taken out of the geometry (other driver)
        AnimSlotSnapshot slots[kAnimSlotCount];
        DWORD slotLogged[kAnimSlotCount] = {};
        int roof = 0x7FFFFFFF;
        int style = -1;
        int t35 = -1;
        int t47 = -1;
        bool seen = false;
        bool oppRoofDone = false;          // opponent: roof set by OpponentRoofs (or nothing to do)
        int oppRoofWait = 0;               // frames waited until the weather is known
        int feStyle = -1;                  // menu: [styleN] that feTable belongs to
        std::vector< int > * feTable = nullptr; // entry in g_feTables (pointers into std::map stay valid)
        int year = -1;            // model year from carSpecs (0 = not readable), -1 = not read yet (9.8)
        void * yearCar = nullptr; // car object that year belongs to
        bool yearTraffic = false; // traffic car without an own .sim: year is the one of default.sim, TrafficLightYear applies
        int yearShift = 0;        // place of this car in TrafficLightYearSpread, -1000 ... 1000
        std::vector< float > pipes; // exhaust ends in model space, x, y, z per pipe (part 17, doc/AUSPUFF.md)
        bool pipesRead = false;     // layer 1 read (empty = model without part 17, then the [Damage] values)
    };

    // config.cpp
    // [Lights] light colour by model year (9.9, doc/LICHT.md §8.3): points year -> colour, brightness
    struct YearColour
    {
        int year;
        float rgb[3];
        float strength;
    };

    // More than 9 cars (12.4, VERKEHR.md §6.6): the tables per car are then in own memory.
    constexpr int kGameCars = 9;
    constexpr int kMaxCarsLimit = 16;                       // upper limit for [Cars] MaxCars

    // debug_render.cpp
    // EAGL_DrawWorldMesh sends every triangle that crosses an edge to the clipper (cdecl, 14 arguments):
    // indices a, b, c into the vertex list v (8 floats per vertex: x, y, z in camera space with the view |x|, |y| <= z,
    // then 1/z), OR of the clip codes, guard factor, attribute switch, near, far; output: pointer to the polygon and count.
    // LFSP clips the triangle itself against near/far and |x|, |y| <= z and compares the visible area (x/z, y/z).
    using ClipFn = void(__cdecl *)(int, int, int, unsigned, float, float *, int, int, int, int, float, float, float **, int *);

    // lights.cpp
    // The lamp layer of the car model (from 0x43D800) tests every lamp with R3DCar__GetLamp(model, number) against
    // its byte in [model + 0x2D4] (0x43D8C4; the mirrored half with its own number at +0x4E at 0x43DAC9, x negated).
    // EBP then points to the lamp: position +0 (x, y, z on the model), colour +0x40 (0xAARRGGBB, the game takes RGB).
    // LFSP remembers number, position and colour per model; dx11z asks for them through LfspModelLamps.
    constexpr std::uintptr_t kLampTest     = 0x443660;
    constexpr std::uintptr_t kLampCall     = 0x43D8C4;
    constexpr std::uintptr_t kLampCallMirr = 0x43DAC9;
    constexpr int kLampSlots = 16;

    struct LampInfo
    {
        const unsigned char * lamp = nullptr;
        float pos[3] = {};
        std::uint32_t colour = 0;
    };

    struct ModelLamps
    {
        LampInfo slots[kLampSlots];
    };

    // Speedometer (HSpeedometer__HSpeedometer) and rev counter (HTach__HTach) choose dial and needle by the night flag
    // 0x628A28 from name tables [day, night] when the HUD is built, and create four picture objects through kGaugeCreate
    // (instrument + 0xC4/0xC8/0xCC/0xD0 = fields 0x31..0x34; 0x31 dial, 0x33/0x34 needles, 0x32 frame the same).
    // LFSP also creates the pictures of the other version and swaps them in the race by the light switch (car +
    // 0xD87 bit 0, only L; the headlight flasher does not change the switch). Before the HUD is destroyed, LFSP puts
    // the game's pictures back and frees its own through their destructor (vtable slot 0, argument 1), as kGaugeDtor
    // does with its own.
    constexpr std::uintptr_t kGaugeCreate     = 0x4212A0;
    constexpr std::uintptr_t kGaugeCallSpeedo = 0x42E7FB;
    constexpr std::uintptr_t kGaugeCallTach   = 0x42F464;
    constexpr std::uintptr_t kGaugeDtorDelete = 0x421580; // vtable 0x5B2AAC slot 0 (thiscall, flags)
    constexpr std::uintptr_t kGaugeDtor       = 0x4215F0; // from the destructors of the speedometer/rev counter classes
    using DeleteFn      = void (__thiscall *)(void * object, int flags);
    using GaugeDtorFn   = void (__fastcall *)(void * gauge);

    // camera.cpp
    // Camera state per player from 0x627E80 (step 0x10C): +0 target car, +0x24 position, +0x38 FOV target, +0x58 FOV
    // (half angle in degrees), +0x7C rotation 3x3, +0xBC type (word, names as in fe.txt: 2..4 TailCam, 12 TVCam …),
    // +0xBE place in the list of the camera key, +0xC0 flags (bit 7 = replay). Game_CamTick computes the camera by
    // type each tick, Game_CamView builds the view matrix from it each frame, Game_CamCycle is the camera key.
    // Cinematic uses the director of the replay: Game_CamDirector tests the triggers from *_cameras.scn against every
    // car (car + 0x10E4 = camera of the last zone) and sets the track camera with Game_CamApplyTrackCamera.
    constexpr std::uintptr_t kCamTick     = 0x463C30;
    constexpr std::uintptr_t kCamView     = 0x464F80; // cdecl(player, out, mirror)
    constexpr std::uintptr_t kCamCycle    = 0x465A60; // cdecl(player)
    constexpr std::uintptr_t kCamPause    = 0x4617C0; // cdecl(player), Game_CamApplyRotation, only from Game_CamTick
    constexpr std::uintptr_t kCamState    = 0x627E80;
    constexpr std::size_t kCarPos = 0x330, kCarVel = 0x33C, kCarRight = 0x364, kCarUp = 0x370, kCarFwd = 0x37C;

    // config.cpp
    // Switches that decide which hooks and patches Init sets (the same conditions as there), or values that Init
    // builds in. If ReloadKey changes one of them, the change only works after a restart or only in part.
    // LoadConfig reports MaxCars and SimTrace itself, [Weather] and [TireSmoke] their own read sites.
    using HookSetting = std::pair< const char *, std::string >;

    // camera.cpp
    using CamTickFn  = void (__cdecl *)();
    using CamViewFn  = void (__cdecl *)(int player, float * out, int mirror);
    using CamCycleFn = void (__cdecl *)(int player);
    using CamPauseFn = void (__cdecl *)(int player);

    // Engine sound (doc/FENSTER-VERDECK.md §5a): Snd_EngineVoiceOut(slot, volume, pitch, ...) plays the engine sound;
    // in the inside view of the own car LFSP raises the volume with an open roof or open windows.
    using EngineVoiceFn = void (__cdecl *)(int, int, int, int, int, int, int, int);

    // TV camera sound (doc/KAMERA.md §4): Game_CamListener 0x4654A0 (cdecl player, listener, motion) copies the camera
    // position from Snd_RaceTick as the sound listener to 0x655E50. The TV camera (type 12) is often 20–100 m away;
    // for it, engine, rolling sound, crash and horn of the listener car use own far reaching curves (engine
    // 40000 / (distance + 15) instead of 2048 / (distance + 2), crash 8192 / (distance + 1) instead of 512 / (distance + 2)).
    // At 30 m that is 3–4× as loud as the chase camera. LFSP turns these curves off and puts the listener of all track
    // cameras on the line camera → car at exactly g_tvSoundDist from the target car, so that the level does not depend
    // on the camera distance when the camera changes (moving cameras of type 11 were up to over 25 m away and much quieter).
    // Direction (panorama) and pitch Doppler stay those of the camera. Only the output is moved, the collision tests in
    // Game_CamListener still use the real camera position.
    using CamListenerFn = void (__cdecl *)(int player, float * out, int * motion);

    // debug_freecam.cpp
    // Numpad 8/5/4/6 forward/back/left/right, numpad 9/3 up/down, numpad 7/1 look up/down,
    // numpad / and * look left/right, mouse = look (captured, the game gets no mouse messages),
    // mouse wheel = speed, numpad + / - = FOV, numpad 0 = back to the game's camera; Shift fast, Ctrl slow.
    // The car keeps driving with the game's input; the rear view mirror stays with the car.
    struct FreeCamState
    {
        bool on = false;
        bool valid = false;
        LARGE_INTEGER last = {};
        float pos[3] = {};
        float rot[9] = {};     // rows as in out + 3: right (mirrored if needed), up, forward
        float sideSign = 1.0f; // row 0 · real right
        float vel[3] = {};     // smoothed motion, m/s
        float speedScale = 1.0f; // mouse wheel
        float fov = 75.0f;
        bool captured = false;
    };

    // camera.cpp
    constexpr std::uintptr_t kGameWindow = 0x6B7BF8; // HWND of the game

    // The front end draws its 3D room (garage = main menu, dealer, track choice …) in FE_DrawDebugInfo with the
    // view FRONT_END + 0xFC. The game does not set its camera block (+0xB8, layout as for Game_ViewSetRotation/-Position)
    // in the menu each frame; LFSP writes its own camera there. Hold the right mouse button: mouse = look, keys as for
    // the free camera (numpad 8/5/4/6 forward/back/side, 9/3 up/down, 7/1 and / * look), mouse wheel forward/back;
    // Shift fast, Ctrl slow. When released the camera stays where it is. Numpad 0, middle mouse button or a new 3D
    // room: back to the game's camera.
    constexpr std::uintptr_t kFeDraw = 0x4D2F30;
    using FeDrawFn = void (__fastcall *)(void *);

    // traffic.cpp
    // B29: the water spray of the cars (system WTSP in GameData/Render/carpart.dat) is light blue in the original
    // (color.0 = 0x38599BD0, color.1 = 0x1C5A9ABC, ARGB). R_LoadParticleFiles 0x455570 (fastcall, ecx = holder of the
    // map tag -> definition) reads particle.dat and carpart.dat into a map: map = *holder = {head, count},
    // head = *map, root = head + 4 (see the clearing at the start: R_ParticleTreeA_EraseSubtree(*(*map + 4)), map[1] = 0),
    // node +8 left, +0xC right (empty = 0), +0x10 tag, from +0x14 the 124 bytes of the definition (colours +0x6C/+0x70).
    // After loading, LFSP replaces the RGB there, alpha stays; only while the original values are still there.
    constexpr std::uintptr_t kLoadParticles = 0x455570;
    using LoadParticlesFn = void (__fastcall *)(void *);

    // ======== Settings, state and functions, by the file that defines them ========

    // lfsp.cpp
    std::uintptr_t CarAddr(std::uintptr_t addr);
    unsigned char * CarAt(std::uint32_t i);
    void Log(const char * fmt, ...);
    bool InFrontend();
    double AnimNowMs();
    bool PatchBytes(const char * name, std::uintptr_t target, const unsigned char * expected, const unsigned char * replacement, std::size_t size);
    bool PatchJump(const char * name, std::uintptr_t target, const unsigned char * expected, std::size_t size, void * dest);
    bool InstallHook(const char * name, std::uintptr_t target, const unsigned char * expected, std::size_t size, void * detour, void ** original);

    // config.cpp
    extern int g_measure;
    extern int g_windowKey;
    extern int g_roofKey;
    extern int g_roofTimeMs;
    extern int g_panelTimeMs;
    extern int g_applyTo;
    extern std::string g_soundDir;
    extern std::string g_roofOpenSound;
    extern std::string g_roofCloseSound;
    extern std::string g_windowSound;
    extern int g_roofVolume;
    extern int g_windowVolume;
    extern int g_roofInMenu;
    extern bool g_soundFollowGame;
    extern float g_soundDistance;
    extern int g_oppRoofs;
    extern int g_oppRoofsOpen;
    extern int g_reloadKey;
    extern bool g_reloadKeyDown;
    extern int g_smokeInfoKey;
    extern bool g_smokeInfoKeyDown;
    extern int g_configGeneration;
    extern std::string g_iniPath;
    extern int g_windowAnimate;
    extern int g_windowAxis;
    extern int g_windowDownSign;
    extern float g_windowDepth;
    extern int g_windowTimeMs;
    extern int g_windowSideAxis;
    extern float g_windowTilt;
    extern float g_windowSink;
    extern float g_windowForward;
    extern int g_windowForwardSign;
    extern std::map< std::string, WindowValues > g_openValues;
    extern int g_colourByYear;
    extern int g_trackDetail;
    extern float g_trackRange;
    extern int g_trackFollowView;
    extern int g_trackDiag;
    extern int g_trackDiagKey;
    extern int g_clipDiag;
    extern bool g_guardBand;
    extern float g_cullRadiusScale;
    extern std::vector< YearColour > g_yearColours;
    extern int g_trafficLightYear;
    extern int g_trafficLightSpread;
    extern std::uint32_t g_trafficLampColour;
    extern int g_highKey;
    extern int g_highFadeMs;
    extern float g_highBeam;
    extern double g_highTick;
    extern bool g_highLogged;
    extern bool g_highDown;
    extern int g_flashPopUps;
    extern int g_signalsInSync;
    extern int g_thirdBrakeOnly;
    extern float g_highGlow;
    extern float g_lampBoost;
    extern float g_glowMinSize;
    extern bool g_lampHeadGlow;
    extern float g_glowSize;
    extern int g_glowMinLogged;
    extern bool g_highBroken;
    extern int g_gaugesFollowLights;
    extern unsigned char * g_flashCar;
    extern int g_cineInCycle;
    extern int g_cineKey;
    extern int g_cineEngine;
    extern float g_tvSoundDist;
    extern int g_sprayColour;
    extern int g_action;
    extern int g_actionKey;
    extern unsigned g_actionCams;
    extern float g_actSide;
    extern float g_actLook;
    extern float g_actHeight;
    extern float g_actBrake;
    extern float g_actBounce;
    extern float g_actFov;
    extern float g_actShake;
    extern float g_actRoll;
    extern float g_actOvershoot;
    extern float g_actBuildUp;
    extern float g_actSpeedBoost;
    extern float g_cockpitFov;
    extern float g_replayMinFov;
    extern DWORD g_fovLogTick;
    extern float g_engineRoofBoost;
    extern float g_engineWindowBoost;
    extern float g_actImpact;
    extern int g_actWallCheck;
    extern bool g_cineKeyDown;
    extern bool g_actionKeyDown;
    extern int g_freeKey;
    extern float g_freeSpeed;
    extern float g_freeFast;
    extern float g_freeFov;
    extern float g_freeMouse;
    extern bool g_freeKeyDown;
    extern int g_menuCam;
    extern float g_menuCamSpeed;
    extern float g_menuCamMouse;
    extern int g_menuCamStopSpin;
    extern int g_menuCamKeep;
    extern unsigned g_windowToggles;
    extern unsigned g_roofToggles;
    extern bool g_windowKeyDown;
    extern bool g_roofKeyDown;
    extern int g_trafficMeasure;
    extern int g_trafficRandom;
    extern std::vector<std::string> g_trafficPoolNames;
    extern std::vector<std::string> g_trafficTrackOnly;
    extern int g_trafficCount[4];
    extern int g_trafficPorsches;
    extern int g_trafficOvertake;
    extern int g_trafficFollowGap;
    extern int g_trafficFollowTime;
    extern std::vector<std::pair<std::uint32_t, int>> g_trafficColours;
    extern int g_trafficColourRandom;
    extern int g_trafficActive;
    extern int g_maxCars;
    extern std::uint8_t * g_carLimitNew[kCarLimitRegionCount];
    std::string CarKey(const char * name);
    extern int g_exhaustSmoke;
    extern int g_simTrace;
    extern int g_simTraceFields[4];
    extern int g_simTraceFieldCount;
    extern int g_simTraceCar;
    extern int g_simTraceDumpSec;
    extern int g_forceCops;
    extern int g_stateLog;
    extern float g_exhaustStart;
    extern float g_exhaustFull;
    extern float g_exhaustMin;
    extern float g_exhaustMax;
    extern float g_exhaustBack;
    extern float g_exhaustSide;
    extern float g_exhaustHeight;
    extern float g_exhaustIdle;
    extern float g_exhaustRain;
    extern float g_exhaustSnow;
    extern int g_exhaustPipes;
    extern float g_exhaustSpeed;
    extern float g_exhaustRise;
    extern float g_exhaustLifetime;
    extern float g_exhaustStartSize;
    extern float g_exhaustEndSize;
    void LoadConfig(const std::string & iniPath, bool reload = false);
    std::vector< HookSetting > HookSettings();
    extern std::vector< HookSetting > g_hookSettings;
    void ReloadConfig();

    // model.cpp
    extern LoadFn g_origLoad;
    extern UpdateFn g_origUpdate;
    extern BuildGeoFn g_origBuildGeo;
    extern std::map< void *, ModelState > g_models;
    extern std::map< const void *, int > g_yearByCar;
    extern std::map< std::string, std::vector< PartInfo > > g_catalog;
    extern std::map< std::string, std::vector< PartInfo > > g_animParts;
    extern std::map< std::string, std::vector< int > > g_feTables;
    extern int g_playerYear;
    bool IsTarget(void * model, const ModelState & st);
    bool ReadLayerHead(void * layer, std::uint32_t & vtable, void *& model);
    bool LayerValid(void * model, const Layer & l);
    bool ReadSpecsName(unsigned char * car, char (&name)[32]);
    int ParseYear(const char * name);
    std::uint32_t AnimVertexCount(unsigned char * atri, unsigned layerId);
    void RebuildGeometry(void * model, ModelState & st);
    bool ReadPartBase(unsigned char * entry, int & part, int & variant);
    void __fastcall HookBuildGeo(void * layer, void *, void * crp);
    int __fastcall HookLoad(void * model, void *, const char * name);
    extern bool g_soundsOpen;
    extern std::uint32_t g_oppRoofSeed;
    void __fastcall HookUpdate(void * model, void *);

    // roof_windows.cpp
    float SlotValue(void * model, int slot);
    float SlotMax(void * model, int slot);
    extern std::map< std::string, std::map< int, int > > g_tpgStyles;
    int TpgStyleValue(const std::string & name, int style, int part);
    void ReplaceStartRoof(void * model, ModelState & st);
    void ToggleRoof(void * model, ModelState & st);
    void AnimateRoof(void * model, ModelState & st);
    void AnimatePanel(void * model, ModelState & st);
    int PartShares(const void * layer, LfspPartShare * out, int max);
    void RecordMenuTable(void * model, ModelState & st);
    const float * VertexData(unsigned char * atri, unsigned layerId, std::uint32_t & count);
    void CollectWindows(void * model, ModelState & st);
    void ApplyShift(void * model, ModelState & st, float fraction);
    void AnimateShift(void * model, ModelState & st);
    void ToggleWindows(void * model, ModelState & st);
    void ApplyOpponentRoof(void * model, ModelState & st);

    // lights.cpp
    bool YearTint(int year, float (&tint)[3]);
    void UpdateFlasher(void * model, ModelState & st);
    void UpdateYear(void * model, ModelState & st);
    float UpdateHighBeam();
    extern std::map< const void *, ModelLamps > g_modelLamps;
    void ForgetModelLamps(const void * model);
    void LampTestDetour();
    void LampTestMirroredDetour();
    void LampGlowBoostDetour();
    void LampGlowAlphaDetour();
    void LampGlowSizeDetour();
    void LampGlowSizeHeightDetour();
    extern DeleteFn g_origGaugeDtorDelete;
    extern GaugeDtorFn g_origGaugeDtor;
    void * __fastcall HookGaugeCreate(void * gauge, void *, std::uint32_t a1, std::uint32_t a2, std::uint32_t a3, std::uint32_t a4, std::uint32_t a5, std::uint32_t a6, std::uint32_t a7, std::uint32_t a8, std::uint32_t a9, std::uint32_t a10, std::uint32_t a11, std::uint32_t a12, std::uint32_t a13, std::uint32_t a14, std::uint32_t a15, std::uint32_t a16, std::uint32_t a17, std::uint32_t a18, std::uint32_t a19, std::uint32_t a20, std::uint32_t a21, std::uint32_t a22, std::uint32_t a23, std::uint32_t a24);
    void __fastcall HookGaugeDtorDelete(void * gauge, void *, int flags);
    void __fastcall HookGaugeDtor(void * gauge);
    void UpdateGauges(void * model, ModelState & st);

    // sound.cpp
    void QueueSound(std::string text, std::string what = std::string());
    void OpenSound(const char * alias, const std::string & file, int volume);
    void PlayCarSound(const char * alias, void * model);
    void UpdateSoundPause();

    // input.cpp
    bool GameKeyDown(int vk);
    bool KeyPressed(int vk, bool & wasDown);
    void PollKeys();

    // camera.cpp
    extern CamTickFn g_origCamTick;
    extern CamViewFn g_origCamView;
    extern CamCycleFn g_origCamCycle;
    extern CamPauseFn g_origCamPause;
    extern bool g_cineActive;
    extern DWORD g_camLogTick;
    float Dot(const float * a, const float * b);
    unsigned char * CamState(int player);
    short CamType(int player);
    bool InRace();
    unsigned char * PlayerCar();
    void __cdecl HookCamCycle(int player);
    void __cdecl HookCamTick();
    void __cdecl HookCamPause(int player);
    void Smooth(float & value, float target, float tau, float dt);
    void Yaw(float * v, float s, float c);
    void RebuildView(float * out);
    extern EngineVoiceFn g_origEngineVoice;
    void __cdecl HookEngineVoice(int slot, int volume, int pitch, int a4, int a5, int a6, int a7, int a8);
    extern CamListenerFn g_origCamListener;
    void __cdecl HookCamListener(int player, float * out, int * motion);
    void MenuSpinTimeDetour();
    extern FeDrawFn g_origFeDraw;
    void __fastcall HookFeDraw(void * app);
    void __cdecl HookCamView(int player, float * out, int mirror);
    bool ActionCamera(float * out, unsigned char * view, unsigned char * car, float effect);

    // world.cpp
    extern void * g_sphereOrig;
    unsigned __fastcall SphereHook(void * self, void *, const float * centre, float radius);
    extern float g_clipMargin;
    extern void * g_clipRectOrig;
    void __fastcall ClipRectHook(unsigned char * self, void *);
    void TrackLevelDetour();
    void TrackFlagDetour();
    void TrackDistDetour();
    void TrackCutoffDetour();
    extern volatile int g_queueList;
    void QueueList1Detour();
    void QueueList2Detour();
    void QueueList3Detour();
    void QueueList4Detour();
    void QueueDrainDetour();

    // traffic.cpp
    void InstallTrafficCount();
    void InstallTrafficSpawn();
    void InstallTrafficOvertake();
    extern LoadParticlesFn g_origLoadParticles;
    void __fastcall HookLoadParticles(void * holder);
    void InstallTrafficFollowGap();
    void InstallTrafficColours();
    void InstallTrafficModels();
    void InstallTrafficMeasure();

    // carlimit.cpp
    void InstallReplayGuard();
    void InstallCarLimit();

    // exhaust.cpp
    void InstallExhaustSmoke();

    // skidmarks.cpp
    extern int g_skidMarks;    // pieces per square of the track
    extern float g_skidRange;  // metres
    extern bool g_skidSoil;    // torn earth in grass and dirt, soft ends
    void InstallSkidMarks();

    // debug_model.cpp
    void LogPoses(void * model, ModelState & st, const char * why);
    void MeasureModel(void * model, ModelState & st);
    void LogLayerParts(void * model, void * layer, const char * why);
    void LogTable(void * model, const ModelState & st);
    void LogCatalog(const std::string & name, const std::vector< PartInfo > & parts);

    // debug_render.cpp
    extern void * g_clipOrig[2];
    void __cdecl ClipCheck(int which, int ia, int ib, int ic, unsigned codes, float guard, const float * v, float nearz, float farz, float * const * outV, const int * outN);

    // debug_freecam.cpp
    extern FreeCamState g_free;
    extern volatile LONG g_freeWheel;
    void FreeCamCapture(bool on);
    bool KeyHeld(int vk);
    void FreeCamView(float * out, unsigned char * view);

    // debug_sim.cpp
    void StartStateLog();
    void InstallForceCops();
    void StartSimTrace(const std::string & base);

    // ======== Templates ========

    template <typename T>
    T & At(void * base, std::size_t offset)
    {
        return *reinterpret_cast<T *>(static_cast<unsigned char *>(base) + offset);
    }

    template <typename F>
    void ForAnimatedEntries(void * layer, F f)
    {
        auto * list = At<unsigned char *>(layer, 0xC);
        const int count = At<int>(layer, 0x10);
        for (int i = 0; list && i < count; ++i)
        {
            auto * e = list + i * kLayerEntrySize;
            auto * hdr = At<unsigned char *>(e, 0x44);
            if (hdr && hdr[9] && At<unsigned char *>(e, 0) && At<float *>(e, 0x40))
            {
                f(e, hdr[9]);
            }
        }
    }

    template < int Which >
    void __cdecl ClipHook(int ia, int ib, int ic, unsigned codes, float guard, float * v, int p7, int p8, int p9, int p10,
                          float nearz, float farz, float ** outV, int * outN)
    {
        reinterpret_cast<ClipFn>(g_clipOrig[Which])(ia, ib, ic, codes, guard, v, p7, p8, p9, p10, nearz, farz, outV, outN);
        ClipCheck(Which, ia, ib, ic, codes, guard, v, nearz, farz, outV, outN);
    }
}
