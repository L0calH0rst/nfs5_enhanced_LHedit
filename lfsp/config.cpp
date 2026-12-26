// Settings from lfsp.ini: the variables, LoadConfig/CheckConfig at start-up and ReloadConfig on the reload key.

#include "lfsp_internal.h"

namespace lfsp
{
    // ---- Settings ----

    int g_measure     = 0;
    int g_windowKey   = 'F';
    int g_roofKey     = 'V';
    int g_roofTimeMs  = 2200;
    int g_panelTimeMs = 250; // roof panel of a Targa: fading out and in
    int g_applyTo     = 0; // 0 = in the race only the player car, 1 = all cars
    // Sounds through MCI (WAV and MP3, several at the same time); files relative to the plugin folder
    std::string g_soundDir;
    std::string g_roofOpenSound  = "lfsp_roof_open.wav";  // fesfx.bnk no. 14
    std::string g_roofCloseSound = "lfsp_roof_close.wav"; // fesfx.bnk no. 15
    std::string g_windowSound    = "lfsp_window.wav";
    int g_roofVolume   = 40; // percent
    int g_windowVolume = 50;
    int g_roofInMenu  = 0; // 1 = roof key also in the menu (at the end the menu sets its own state)
    bool g_soundFollowGame = true; // sounds follow the game's effects slider (0x5D1744) and get quieter with distance
    float g_soundDistance = 4.0f;  // full volume up to this listener–car distance (m), beyond it ∝ 1/distance
    int g_oppRoofs = 1;            // roofs of the opponents: 0 game, 1 by weather and time of day, 2 random
    int g_oppRoofsOpen = 80;       // OpponentRoofs 1: share of open roofs when dry by day (%)
    int g_reloadKey = VK_END;      // reload lfsp.ini, 0 = no key (F5 hides the HUD in the game)
    bool g_reloadKeyDown = false;
    int g_smokeInfoKey = 0;        // [Debug] SmokeInfoKey: tire smoke panel in dx11z, 0 = no key
    bool g_smokeInfoKeyDown = false;
    int g_configGeneration = 0;    // counter of the reloads (export LfspConfigGeneration for dx11z)
    std::string g_iniPath;
    // Window animation (8.3e): when opening lower the glass, then the variant "open"; when closing the other way
    int g_windowAnimate   = 1;     // 0 = switch the windows without movement
    int g_windowAxis      = 1;     // axis "up" of the model data (y, log v4a)
    int g_windowDownSign  = -1;    // direction "down" on this axis
    float g_windowDepth   = 1.05f; // way in window heights (a bit more than 1: the top edge surely goes into the door)
    int g_windowTimeMs    = 1200;  // time for the whole way
    int g_windowSideAxis  = 0;     // side axis (x): the glass follows its tilt while going down
    float g_windowTilt    = 1.0f;  // share of the measured tilt (0 = straight down)
    float g_windowSink    = 0.33f; // how far (window heights) the lower edge may sink below the belt line
    float g_windowForward = 0.15f; // offset forward (window heights) at the end of the way of the top edge
    int g_windowForwardSign = -1;  // direction "forward" on the long axis (z; rear spoiler Boxster at z +1.9)
    std::map< std::string, WindowValues > g_openValues; // key "964.1" = car.[styleN]

    int g_colourByYear = 1;
    // [World] TrackDetail (B19, doc/BUGS.md §16): 1 = track always in the finest detail level,
    // 2 = also without the range limit per section
    int g_trackDetail = 1;
    // [World] TrackRange: factor on the range per section (only TrackDetail = 1); as 1/factor² on the distance²
    float g_trackRange = 1.6f;
    float g_trackDistScale = 1.0f;
    // [World] TrackRangeFollowsView (3C.4 F2, doc/BUGS.md §2.1): move the range per section with the view distance D
    // of the view being drawn, factor f = max(base, D / 600); base = TrackRange (TrackDetail = 1)
    // or 1 (TrackDetail = 0). The ranges in the data are made for D <= 600 m (original).
    int g_trackFollowView = 1;
    // [World] TrackDiag (B21, doc/BUGS.md §18): 1 = log the track objects that the game drops (on a key),
    // 2 = also draw them (like covering objects)
    int g_trackDiag = 0;
    int g_trackDiagKey = 'G';
    // [World] ClipDiag (B21): check the triangle clipper of EAGL (0x54C030/0x5498B0); dropped visible triangles go to the log
    int g_clipDiag = 0;
    bool g_guardBand = true; // [World] GuardBand (B15): drop only at the guard band
    float g_cullRadiusScale = 2.0f; // [World] CullRadiusScale (B15): sphere test of the object choice with a larger radius

    std::vector< YearColour > g_yearColours;
    // [Lights] traffic cars without an own .sim (LICHT.md §8.3): model year of their light, spread per car, colour of the lamps
    int g_trafficLightYear = 1987;
    int g_trafficLightSpread = 5;
    std::uint32_t g_trafficLampColour = 0xFFF2A8;

    // [Lights] high beam (9.10, doc/LICHT.md §8.4): hold the key; in the game L is the light switch.
    int g_highKey = 'K';
    int g_highFadeMs = 90;
    float g_highBeam = 0.0f;   // 0 = low beam, 1 = high beam, faded softly
    double g_highTick = -1.0;  // AnimNowMs at the last frame, < 0 = none yet
    bool g_highLogged = false;
    bool g_highDown = false;   // key held right now (without fading)
    // The headlight flasher opens pop-up headlights (9.10e) without changing the light switch
    int g_flashPopUps = 1;
    int g_signalsInSync = 1; // 11.5f: rear indicators (6/7) in step with the front ones instead of opposite
    int g_thirdBrakeOnly = 1; // 11.5i: centre 3rd brake light only when braking, not as a tail light with the lights on
    float g_highGlow = 1.6f;      // 9.10f: glow of the headlights of the player car with high beam × this factor
    float g_lampBoost = 1.0f;     // factor for the lamp being tested now (LampTest → glow 0x43CDD0)
    // 9.11e: smallest size of the headlight glow on the screen (pixels at 1440 lines, 0 = as in the game)
    float g_glowMinSize = 2.0f;
    bool g_lampHeadGlow = false;  // the lamp being tested now is a headlight (LampTest → glow 0x43CDD0)
    float g_glowSize = 1.0f;      // size factor of the current glow (0x43D26D, also applies to 0x43D284)
    int g_glowMinLogged = 0;
    bool g_highBroken = false; // 11.5i: both headlights of the player car broken, no high beam
    int g_gaugesFollowLights = 1; // HUD gauges follow the light switch (11.3)
    unsigned char * g_flashCar = nullptr; // car whose pop-ups LFSP has just opened for the headlight flasher
    // [Camera] Cinematic (11.1) and Action (11.2), doc/KAMERA.md
    int g_cineInCycle = 1;     // Cinematic as fifth view of the game's camera key (C)
    int g_cineKey = 0;         // own key to switch, 0 = none
    int g_cineEngine = 1;      // engine in Cinematic as loud as in the replay
    float g_tvSoundDist = 3.0f; // track cameras: listener exactly this far from the car (m), same level; 0 = original
    int g_sprayColour = -1;    // B29: RGB of the water spray (WTSP), -1 = original
    int g_action = 1;          // chase cameras react to the driving
    int g_actionKey = 0;       // key: Action on/off, 0 = none
    unsigned g_actionCams = (1u << 2) | (1u << 3) | (1u << 4); // camera types with Action behaviour (TailCam0..2)
    float g_actSide = 1.0f;    // side offset in corners, metres at full lateral acceleration
    float g_actLook = 7.0f;    // look into the corner, degrees at full lateral acceleration
    float g_actHeight = 0.25f; // camera higher than in the game, metres
    float g_actBrake = 0.8f;   // move closer when braking, metres at full deceleration
    float g_actBounce = 1.5f;  // swing along on jumps, share (0 = off)
    float g_actFov = 0.25f;    // FOV increase at high speed (share)
    float g_actShake = 1.0f;   // shake on rough ground, share (0 = off)
    float g_actRoll = 2.5f;    // roll to the inside of the corner, degrees at full lateral acceleration
    float g_actOvershoot = 0.5f; // swing when turning in and swinging back (0 = none, 2 = strong)
    float g_actBuildUp = 1.2f; // seconds until the corner effect is built up when steering
    float g_actSpeedBoost = 0.35f; // corner effects stronger at high speed (share)
    float g_cockpitFov = 88.0f; // inside views: FOV in degrees (game: 75), 0 = unchanged
    float g_replayMinFov = 30.0f; // outside views/replay: minimum FOV in degrees, 0 = off
    DWORD g_fovLogTick = 0;
    float g_engineRoofBoost = 0.6f;    // inside view: engine louder with an open roof (share)
    float g_engineWindowBoost = 0.25f; // inside view: engine louder with open windows (share)
    float g_actImpact = 1.0f;  // shake on crash and landing, share (0 = off)
    int g_actWallCheck = 1;    // check the Action offset again against the track walls (like Game_CamView)
    bool g_cineKeyDown = false;
    bool g_actionKeyDown = false;
    // Free camera for tests: move the camera freely (numpad), look with the mouse
    int g_freeKey = VK_F9;     // key: free camera on/off, 0 = none
    float g_freeSpeed = 15.0f; // m/s, with Shift × g_freeFast, with Ctrl × 0.2
    float g_freeFast = 10.0f;  // factor with Shift
    float g_freeFov = 75.0f;   // FOV in degrees
    float g_freeMouse = 0.15f; // degrees per mouse pixel
    bool g_freeKeyDown = false;
    // Menu camera: hold the right mouse button = move the camera freely in the 3D room of the menu
    int g_menuCam = 1;            // 1 = on
    float g_menuCamSpeed = 2.0f;  // m/s with the numpad like the free camera, with Shift × 4, with Ctrl × 0.2
    float g_menuCamMouse = 0.2f;  // degrees per mouse pixel (negative = look left/right reversed)
    int g_menuCamStopSpin = 1;    // 1 = turntable (car, light, dealer stage) stops while the camera is free
    int g_menuCamKeep = 0;        // 1 = camera stays where it is in the same 3D room when the menu changes
    unsigned g_windowToggles = 0;
    unsigned g_roofToggles = 0;
    bool g_windowKeyDown = false;
    bool g_roofKeyDown = false;

    // Traffic (phase 12): measuring count and model choice
    int g_trafficMeasure = 1; // 1 = race setup, model lookup and simulation cars to the log
    int g_trafficRandom = 1;  // 1 = random traffic models from the pool instead of fixed from the track (i % 7)
    std::vector<std::string> g_trafficPoolNames; // empty = all traffic models of the game
    std::vector<std::string> g_trafficTrackOnly;  // only on tracks that list the model themselves (snow plough EAS4)
    int g_trafficCount[4] = { 0, 2, 5, 12 };      // traffic cars per menu level none/light/medium/heavy (game: 0/2/5/7)
    int g_trafficPorsches = 2;                    // share of Porsches in the traffic in percent (0 = only traffic models)
    int g_trafficOvertake = 0;                    // 1 = traffic overtakes over the oncoming lane (game), 0 = never
    int g_trafficFollowGap = 6;                   // minimum gap to the car in front in m, bumper to bumper (0 = game)
    int g_trafficFollowTime = 10;                 // extra time gap in 1/10 s (10 = 1 s × own speed)
    // Paints of the traffic (12.8): colour 0xRRGGBB with weight; empty = random colour of the game
    std::vector<std::pair<std::uint32_t, int>> g_trafficColours;
    int g_trafficColourRandom = 10;               // share in percent that keeps the random colour of the game
    int g_trafficActive = 6;                      // most traffic cars driving at the same time (game: 5)

    int g_maxCars = kGameCars;                              // [Cars] MaxCars; 9 = game unchanged
    std::uint8_t * g_carLimitNew[kCarLimitRegionCount] = {}; // new place per area (nullptr = not moved)

    // "964.tpg", ".\\gamedata\\carmodel\\964" -> "964"
    std::string CarKey(const char * name)
    {
        std::string s = name ? name : "";
        const auto slash = s.find_last_of("\\/");
        if (slash != std::string::npos)
        {
            s.erase(0, slash + 1);
        }
        const auto dot = s.find('.');
        if (dot != std::string::npos)
        {
            s.erase(dot);
        }
        for (auto & c : s)
        {
            c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        }
        return s;
    }

    // Key names as in lfsp_keys.h (also for dx11z DistanceKey): F, 7, F5, 0x46, INSERT, PAGEUP, NUMPAD4 ...
    int ParseKey(const char * text)
    {
        return LfspParseKey(text);
    }

    // Key from the INI. Key missing: the default. Empty: no key (0, the function has no key). Unknown
    // name: the default, with a message.
    int ReadKey(const char * ini, const char * name, const char * fallback, const char * section = "General")
    {
        fallback = LfspDefaultText(section, name, fallback);
        if (!lfsp_ini::Has(section, name, ini))
        {
            lfsp_ini::Missing(section, name, fallback);
            return ParseKey(fallback);
        }
        char text[64] = {};
        GetPrivateProfileStringA(section, name, "", text, sizeof(text), ini);
        bool empty = true;
        for (const char * c = text; *c; ++c)
        {
            empty = empty && std::isspace(static_cast<unsigned char>(*c));
        }
        if (empty)
        {
            return 0;
        }
        const int vk = ParseKey(text);
        if (vk == 0)
        {
            Log("INI: [%s] %s '%s' unknown, using '%s'", section, name, text, fallback);
            return ParseKey(fallback);
        }
        return vk;
    }

    // Comma separated list of names from the INI (spaces at the ends are removed)
    std::vector<std::string> ReadNameList(const char * ini, const char * section, const char * key, const char * fallback)
    {
        char list[512] = {};
        IniString(section, key, fallback, list, sizeof(list), ini);
        std::vector<std::string> names;
        std::string cur;
        for (const char * c = list;; ++c)
        {
            if (*c == ',' || *c == 0)
            {
                while (!cur.empty() && std::isspace(static_cast<unsigned char>(cur.back())))
                {
                    cur.pop_back();
                }
                if (!cur.empty())
                {
                    names.push_back(cur);
                }
                cur.clear();
                if (*c == 0)
                {
                    break;
                }
            }
            else if (!cur.empty() || !std::isspace(static_cast<unsigned char>(*c)))
            {
                cur += *c;
            }
        }
        return names;
    }

    // Exhaust smoke on engine damage ([Damage], InstallExhaustSmoke)
    int g_exhaustSmoke = 1;
    // [SimTrace]: accesses to carSpecs fields by hardware breakpoint (StartSimTrace)
    int g_simTrace = 0;
    int g_simTraceFields[4] = {};
    int g_simTraceFieldCount = 0;
    int g_simTraceCar = 0;       // 0 = player car, n = place n in the list of race cars
    int g_simTraceDumpSec = 10;
    // [Debug] ForceCops: police in every race (test of the .cop files, InstallForceCops)
    int g_forceCops = 0;
    // [Debug] StateLog: menu and mode variables to the log on every change (StartStateLog)
    int g_stateLog = 0;
    float g_exhaustStart = 15.0f, g_exhaustFull = 100.0f, g_exhaustMin = 0.7f, g_exhaustMax = 2.0f;
    float g_exhaustBack = 0.9f, g_exhaustSide = 0.62f, g_exhaustHeight = -0.05f;
    // Exhaust vapour without damage: standing (idle), in rain and in snow (cold air)
    float g_exhaustIdle = 0.12f, g_exhaustRain = 0.1f, g_exhaustSnow = 0.25f;
    // Look of the exhaust smoke: pipes, jet backwards, rising, lifetime, size
    int g_exhaustPipes = 2;
    float g_exhaustSpeed = 1.0f, g_exhaustRise = 0.3f, g_exhaustLifetime = 1.5f;
    float g_exhaustStartSize = 0.08f, g_exhaustEndSize = 0.3f;

    void CheckConfig(const char * ini);

    // reload = true: [General] ReloadKey. MaxCars and SimTrace then stay (memory and thread from the start).
    void LoadConfig(const std::string & iniPath, bool reload)
    {
        const char * ini = iniPath.c_str();
        const int keepMaxCars = g_maxCars;
        // Diagnosis switches are in [Debug]; files before v9u still have them in [General]/[World]/[Traffic]
        g_measure = lfsp_ini::IntMoved("Debug", "Measure", "General", "Measure", 0, ini);
        g_applyTo = IniInt("General", "ApplyTo", 0, ini);
        g_roofTimeMs = IniInt("General", "RoofTime", 2200, ini);
        g_panelTimeMs = std::clamp(static_cast<int>(IniInt("General", "RoofPanelTime", 250, ini)), 0, 5000);
        char file[MAX_PATH] = {};
        IniString("General", "RoofSoundOpen", g_roofOpenSound.c_str(), file, sizeof(file), ini);
        g_roofOpenSound = file;
        IniString("General", "RoofSoundClose", g_roofCloseSound.c_str(), file, sizeof(file), ini);
        g_roofCloseSound = file;
        IniString("General", "WindowSound", g_windowSound.c_str(), file, sizeof(file), ini);
        g_windowSound = file;
        g_roofVolume = std::clamp(static_cast<int>(IniInt("General", "RoofVolume", 40, ini)), 0, 100);
        g_windowVolume = std::clamp(static_cast<int>(IniInt("General", "WindowVolume", 50, ini)), 0, 100);
        g_soundFollowGame = IniInt("General", "SoundFollowGame", 1, ini) != 0;
        g_soundDistance = IniFloat("General", "SoundDistance", "4", 0.0f, 100.0f, ini);
        g_oppRoofs = std::clamp(static_cast<int>(IniInt("General", "OpponentRoofs", 1, ini)), 0, 2);
        g_oppRoofsOpen = std::clamp(static_cast<int>(IniInt("General", "OpponentRoofsOpen", 80, ini)), 0, 100);
        g_reloadKey = ReadKey(ini, "ReloadKey", "END");
        g_roofInMenu = IniInt("General", "RoofKeyInMenu", 0, ini);
        if (g_roofTimeMs < 1)
        {
            g_roofTimeMs = 1;
        }
        g_windowKey = ReadKey(ini, "WindowKey", "F");
        g_roofKey = ReadKey(ini, "RoofKey", "V");
        g_windowAnimate = IniInt("General", "WindowAnimate", 1, ini);
        g_windowAxis = IniInt("General", "WindowAxis", 1, ini);
        // GetPrivateProfileIntA returns UINT: -1 comes as 0xFFFFFFFF (so v4b moved up)
        g_windowDownSign = static_cast<int>(IniInt("General", "WindowDownSign", -1, ini)) < 0 ? -1 : 1;
        g_windowTimeMs = IniInt("General", "WindowTime", 1200, ini);
        g_windowSideAxis = IniInt("General", "WindowSideAxis", 0, ini);
        g_windowTilt = IniFloat("General", "WindowTilt", "1.0", ini);
        g_windowSink = IniFloat("General", "WindowSink", "0.33", ini);
        if (g_windowSink < 0.0f)
        {
            g_windowSink = 0.0f;
        }
        g_windowForward = IniFloat("General", "WindowForward", "0.15", ini);
        // UINT return: -1 comes as 0xFFFFFFFF
        g_windowForwardSign =
            static_cast<int>(IniInt("General", "WindowForwardSign", -1, ini)) < 0 ? -1 : 1;
        if (g_windowSideAxis < 0 || g_windowSideAxis > 2)
        {
            g_windowSideAxis = 0;
        }
        g_windowDepth = IniFloat("General", "WindowDepth", "1.05", ini);
        if (g_windowAxis < 0 || g_windowAxis > 2)
        {
            g_windowAxis = 1;
        }
        if (g_windowTimeMs < 1)
        {
            g_windowTimeMs = 1;
        }

        g_trackDetail = IniInt("World", "TrackDetail", 1, ini);
        g_trackRange = IniFloat("World", "TrackRange", "1.6", 1.0f, 8.0f, ini);
        g_trackDistScale = 1.0f / (g_trackRange * g_trackRange);
        g_trackFollowView = IniInt("World", "TrackRangeFollowsView", 1, ini) != 0 ? 1 : 0;
        g_skidMarks = std::clamp(static_cast<int>(IniInt("World", "SkidMarks", 120, ini)), 20, 127);
        g_skidRange = IniFloat("World", "SkidMarkRange", "200", 100.0f, 400.0f, ini);
        g_skidSoil = IniInt("World", "SkidMarkSoil", 1, ini) != 0;
        g_trackDiag =lfsp_ini::IntMoved("Debug", "TrackDiag", "World", "TrackDiag", 0, ini);
        {
            const char * sec = lfsp_ini::Has("Debug", "TrackDiagKey", ini) || !lfsp_ini::Has("World", "TrackDiagKey", ini)
                                   ? "Debug" : "World";
            g_trackDiagKey = ReadKey(ini, "TrackDiagKey", "G", sec);
        }
        g_smokeInfoKey = ReadKey(ini, "SmokeInfoKey", "", "Debug");
        g_clipDiag = lfsp_ini::IntMoved("Debug", "ClipDiag", "World", "ClipDiag", 0, ini);
        g_guardBand = IniInt("World", "GuardBand", 0, ini) != 0;
        {
            char scale[32] = {};
            IniString("World", "CullRadiusScale", "2.0", scale, sizeof(scale), ini);
            g_cullRadiusScale = std::min(std::max(static_cast<float>(std::atof(scale)), 1.0f), 8.0f);
            // The larger radius is only there for the water reflection (parts next to the picture); without it it only costs
            if (g_cullRadiusScale > 1.0f && GetPrivateProfileIntA("Water", "Reflections", LfspDefaultInt("Water", "Reflections", 1), ini) == 0)
            {
                Log("Track: CullRadiusScale %.2f has no effect ([Water] Reflections = 0), stays 1", g_cullRadiusScale);
                g_cullRadiusScale = 1.0f;
            }
        }
        {
            char margin[32] = {};
            IniString("World", "ClipMargin", "1", margin, sizeof(margin), ini);
            g_clipMargin = std::min(std::max(static_cast<float>(std::atof(margin)), 0.0f), 2.0f);
        }
        Log("Track: TrackDetail %d, TrackRange %.2f, TrackRangeFollowsView %d, TrackDiag %d (key 0x%02X), ClipDiag %d",
            g_trackDetail, g_trackRange, g_trackFollowView, g_trackDiag, g_trackDiagKey, g_clipDiag);

        auto readFloat = [ini](const char * name, const char * fallback, float lo, float hi) {
            char text[32] = {};
            IniString("Camera", name, fallback, text, sizeof(text), ini);
            return std::fmax(lo, std::fmin(static_cast<float>(std::atof(text)), hi));
        };
        g_cineInCycle = IniInt("Camera", "CinematicInCycle", 1, ini);
        g_cineKey = ReadKey(ini, "CinematicKey", "", "Camera");
        g_cineEngine = IniInt("Camera", "CinematicEngineSound", 1, ini);
        g_tvSoundDist = readFloat("TvSoundDistance", "3", 0.0f, 100.0f);
        {
            char text[32] = {};
            IniString("Weather", "SprayColour", "B4BCC4", text, sizeof(text), ini);
            char * end = nullptr;
            const unsigned long rgb = std::strtoul(text, &end, 16);
            g_sprayColour = text[0] && end && *end == 0 ? static_cast<int>(rgb & 0xFFFFFF) : -1;
        }
        g_action = IniInt("Camera", "Action", 1, ini);
        g_actionKey = ReadKey(ini, "ActionKey", "J", "Camera");
        char cams[128] = {};
        IniString("Camera", "ActionCams", "2, 3, 4", cams, sizeof(cams), ini);
        g_actionCams = 0;
        for (const char * p = cams; *p;)
        {
            char * end = nullptr;
            const long type = std::strtol(p, &end, 10);
            if (end == p)
            {
                ++p;
                continue;
            }
            if (type >= 0 && type < 32)
            {
                g_actionCams |= 1u << type;
            }
            p = end;
        }
        g_actSide = readFloat("ActionSide", "1.0", 0.0f, 3.0f);
        g_actLook = readFloat("ActionLook", "7.0", 0.0f, 15.0f);
        g_actHeight = readFloat("ActionHeight", "0.25", -0.5f, 1.5f);
        g_actBrake = readFloat("ActionBrake", "0.8", 0.0f, 3.0f);
        g_actBounce = readFloat("ActionBounce", "1.5", 0.0f, 3.0f);
        g_actFov = readFloat("ActionFov", "0.25", 0.0f, 0.5f);
        g_actShake = readFloat("ActionShake", "1.0", 0.0f, 3.0f);
        g_actRoll = readFloat("ActionRoll", "2.5", -10.0f, 10.0f);
        g_actOvershoot = readFloat("ActionOvershoot", "0.5", 0.0f, 2.0f);
        g_actBuildUp = readFloat("ActionBuildUp", "1.2", 0.05f, 5.0f);
        g_actSpeedBoost = readFloat("ActionSpeedBoost", "0.35", 0.0f, 2.0f);
        g_cockpitFov = readFloat("CockpitFov", "88", 0.0f, 150.0f);
        if (g_cockpitFov > 0.0f && g_cockpitFov < 40.0f)
        {
            g_cockpitFov = 40.0f;
        }
        g_replayMinFov = readFloat("ReplayMinFov", "30", 0.0f, 90.0f);
        g_engineRoofBoost = readFloat("EngineRoofBoost", "0.6", 0.0f, 2.0f);
        g_engineWindowBoost = readFloat("EngineWindowBoost", "0.25", 0.0f, 2.0f);
        Log("Camera: EngineRoofBoost %.2f, EngineWindowBoost %.2f", g_engineRoofBoost, g_engineWindowBoost);
        Log("Camera: SpeedBoost %.2f, CockpitFov %.0f, ReplayMinFov %.0f", g_actSpeedBoost, g_cockpitFov, g_replayMinFov);
        g_actImpact = readFloat("ActionImpact", "1.0", 0.0f, 3.0f);
        g_actWallCheck = IniInt("Camera", "ActionWallCheck", 1, ini);
        Log("Camera: Roll %.1f, Overshoot %.2f, BuildUp %.2f, Impact %.2f, WallCheck %d", g_actRoll, g_actOvershoot,
            g_actBuildUp, g_actImpact, g_actWallCheck);
        Log("Camera: CinematicInCycle %d, CinematicKey 0x%02X, Action %d, ActionKey 0x%02X, ActionCams 0x%X, "
            "Side %.2f Look %.1f Height %.2f Brake %.2f Bounce %.2f Fov %.2f Shake %.2f",
            g_cineInCycle, g_cineKey, g_action, g_actionKey, g_actionCams, g_actSide, g_actLook, g_actHeight, g_actBrake,
            g_actBounce, g_actFov, g_actShake);

        g_freeKey = ReadKey(ini, "FreeCamKey", "F9", "Camera");
        g_freeSpeed = readFloat("FreeCamSpeed", "15", 0.5f, 500.0f);
        g_freeFast = readFloat("FreeCamFast", "10", 1.0f, 100.0f);
        g_freeFov = readFloat("FreeCamFov", "75", 10.0f, 150.0f);
        g_freeMouse = readFloat("FreeCamMouse", "0.15", 0.01f, 2.0f);
        Log("Camera: FreeCamKey 0x%02X, Speed %.1f, Fov %.0f, Mouse %.2f", g_freeKey, g_freeSpeed, g_freeFov,
            g_freeMouse);
        g_menuCam = IniInt("Camera", "MenuCam", 1, ini);
        g_menuCamSpeed = readFloat("MenuCamSpeed", "2", 0.1f, 100.0f);
        g_menuCamMouse = readFloat("MenuCamMouse", "0.2", -2.0f, 2.0f);
        g_menuCamStopSpin = IniInt("Camera", "MenuCamStopSpin", 1, ini);
        g_menuCamKeep = IniInt("Camera", "MenuCamKeep", 0, ini);
        Log("Camera: MenuCam %d, Speed %.1f, Mouse %.2f, StopSpin %d, Keep %d", g_menuCam, g_menuCamSpeed,
            g_menuCamMouse, g_menuCamStopSpin, g_menuCamKeep);

        g_highKey = ReadKey(ini, "HeadlightsHighKey", "K", "Lights");
        g_highFadeMs = IniInt("Lights", "HeadlightsHighFade", 90, ini);
        g_flashPopUps = IniInt("Lights", "HeadlightsFlashPopUps", 1, ini);
        g_signalsInSync = IniInt("Lights", "SignalsInSync", 1, ini);
        g_thirdBrakeOnly = IniInt("Lights", "ThirdBrakeLightBrakingOnly", 1, ini);
        {
            char glow[32] = {};
            IniString("Lights", "HeadlightsHighGlow", "1.6", glow, sizeof(glow), ini);
            g_highGlow = std::fmin(4.0f, std::fmax(1.0f, static_cast<float>(std::atof(glow))));
        }
        {
            char size[32] = {};
            IniString("Lights", "LampGlowMinSize", "2", size, sizeof(size), ini);
            g_glowMinSize = std::fmin(8.0f, std::fmax(0.0f, static_cast<float>(std::atof(size))));
            Log("Lights: headlight glow at least %.1f px (at 1440 lines)%s", g_glowMinSize,
                g_glowMinSize > 0.0f ? "" : ", off (as in the game)");
        }
        g_gaugesFollowLights = IniInt("Lights", "InstrumentsFollowLights", 1, ini);
        Log("Lights: high beam key 0x%02X, fade %d ms", g_highKey, g_highFadeMs);
        g_colourByYear = IniInt("Lights", "HeadlightsColourByYear", 1, ini);
        g_yearColours.clear();
        for (int i = 1; i <= 16; ++i)
        {
            char key[16] = {};
            char value[64] = {};
            std::snprintf(key, sizeof(key), "Year%d", i);
            // Year1..Year4 with a built-in value (lfsp_defaults.h), more points only if they are in the file
            if (i <= 4)
            {
                IniString("Lights", key, "", value, sizeof(value), ini);
            }
            else
            {
                GetPrivateProfileStringA("Lights", key, "", value, sizeof(value), ini);
            }
            YearColour stop = {};
            unsigned rgb = 0;
            if (std::sscanf(value, " %d , %x , %f", &stop.year, &rgb, &stop.strength) != 3)
            {
                continue;
            }
            stop.rgb[0] = static_cast<float>((rgb >> 16) & 0xFF) / 255.0f;
            stop.rgb[1] = static_cast<float>((rgb >> 8) & 0xFF) / 255.0f;
            stop.rgb[2] = static_cast<float>(rgb & 0xFF) / 255.0f;
            stop.strength = std::fmax(0.0f, std::fmin(stop.strength, 4.0f));
            auto at = g_yearColours.begin();
            while (at != g_yearColours.end() && at->year < stop.year)
            {
                ++at;
            }
            g_yearColours.insert(at, stop);
            Log("Lights: point %d = %06X, brightness %.2f", stop.year, rgb, stop.strength);
        }
        Log("Lights: HeadlightsColourByYear=%d, %u points", g_colourByYear,
            static_cast<unsigned>(g_yearColours.size()));
        g_trafficLightYear = IniInt("Lights", "TrafficLightYear", 1987, ini);
        g_trafficLightSpread = IniInt("Lights", "TrafficLightYearSpread", 5, ini);
        {
            char colour[32] = {};
            IniString("Lights", "TrafficLampColour", "FFF2A8", colour, sizeof(colour), ini);
            g_trafficLampColour = static_cast<std::uint32_t>(std::strtoul(colour, nullptr, 16)) & 0xFFFFFFu;
        }
        Log("Lights: traffic cars without an own model year: light as of %d +/- %d%s, lamps %06X", g_trafficLightYear,
            g_trafficLightSpread, g_trafficLightYear > 0 ? "" : " (off, year of default.sim)", g_trafficLampColour);

        // Window table built in (windows_table.h); [Windows] in the INI replaces or adds entries
        g_openValues.clear();
        for (const auto & e : kWindowTable)
        {
            g_openValues[e.key] = WindowValues{ e.outer, e.inner };
        }
        static char section[32768];
        const DWORD len = GetPrivateProfileSectionA("Windows", section, sizeof(section), ini);
        for (const char * p = section; p < section + len && *p; p += std::strlen(p) + 1)
        {
            const char * eq = std::strchr(p, '=');
            if (!eq || *p == ';')
            {
                continue;
            }
            WindowValues v;
            if (std::sscanf(eq + 1, " %d , %d", &v.outer, &v.inner) != 2)
            {
                continue;
            }
            std::string k(p, eq);
            while (!k.empty() && std::isspace(static_cast<unsigned char>(k.back())))
            {
                k.pop_back();
            }
            for (auto & c : k)
            {
                c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
            }
            g_openValues[k] = v;
        }
        g_trafficMeasure = lfsp_ini::IntMoved("Debug", "TrafficMeasure", "Traffic", "Measure", 0, ini);
        g_trafficRandom = IniInt("Traffic", "RandomModels", 1, ini);
        g_trafficPoolNames = ReadNameList(ini, "Traffic", "Models", "");
        g_trafficTrackOnly = ReadNameList(ini, "Traffic", "TrackOnly", "EAS4");
        g_maxCars = static_cast<int>(IniInt("Cars", "MaxCars", 15, ini));
        g_maxCars = std::clamp(g_maxCars, kGameCars, kMaxCarsLimit);
        if (reload)
        {
            g_maxCars = keepMaxCars; // the tables were moved at the start
        }
        Log("Cars: MaxCars %d%s", g_maxCars, reload ? " (unchanged until the restart)" : "");
        g_trafficCount[1] = IniInt("Traffic", "Light", 2, ini);
        g_trafficCount[2] = IniInt("Traffic", "Medium", 5, ini);
        g_trafficCount[3] = IniInt("Traffic", "Heavy", 12, ini);
        for (int i = 1; i < 4; ++i)
        {
            // Upper limit MaxCars - 1 (player); the game cuts to MaxCars cars in total anyway (VERKEHR.md §2)
            const int most = g_maxCars - 1;
            g_trafficCount[i] = g_trafficCount[i] < 0 ? 0 : (g_trafficCount[i] > most ? most : g_trafficCount[i]);
        }
        Log("Traffic: levels light %d, medium %d, heavy %d", g_trafficCount[1], g_trafficCount[2], g_trafficCount[3]);
        g_trafficPorsches = IniInt("Traffic", "Porsches", 2, ini);
        g_trafficPorsches = g_trafficPorsches < 0 ? 0 : (g_trafficPorsches > 100 ? 100 : g_trafficPorsches);
        Log("Traffic: Porsches %d %%", g_trafficPorsches);
        g_trafficOvertake = IniInt("Traffic", "Overtake", 0, ini) != 0;
        Log("Traffic: Overtake %d", g_trafficOvertake);
        g_trafficFollowGap = IniInt("Traffic", "FollowGap", 6, ini);
        g_trafficFollowGap = g_trafficFollowGap <= 0 ? 0 : (g_trafficFollowGap < 2 ? 2 : (g_trafficFollowGap > 50 ? 50 : g_trafficFollowGap));
        g_trafficFollowTime = IniInt("Traffic", "FollowTime", 10, ini);
        g_trafficFollowTime = g_trafficFollowTime < 0 ? 0 : (g_trafficFollowTime > 40 ? 40 : g_trafficFollowTime);
        Log("Traffic: FollowGap %d m gap + FollowTime %d/10 s (0 = game)", g_trafficFollowGap, g_trafficFollowTime);
        // Colours = RRGGBB:weight, ... (default: paints that were common on the road around 2000)
        g_trafficColours.clear();
        for (const auto & entry : ReadNameList(ini, "Traffic", "Colours", LfspDefaultText("Traffic", "Colours", "")))
        {
            unsigned colour = 0;
            int weight = 1;
            if (std::sscanf(entry.c_str(), "%x:%d", &colour, &weight) >= 1 && weight > 0)
            {
                // Upper limit per weight: so the sum (TrafficColourTotal) surely stays in the int range
                g_trafficColours.emplace_back(colour & 0xFFFFFF, std::min(weight, 1000000));
            }
        }
        g_trafficColourRandom = IniInt("Traffic", "ColourRandom", 10, ini);
        g_trafficColourRandom = g_trafficColourRandom < 0 ? 0 : (g_trafficColourRandom > 100 ? 100 : g_trafficColourRandom);
        Log("Traffic: %u paints (empty = random colour of the game), %d %% random colour",
            static_cast<unsigned>(g_trafficColours.size()), g_trafficColourRandom);
        g_trafficActive = IniInt("Traffic", "Active", 6, ini);
        g_trafficActive = g_trafficActive < 1 ? 1 : (g_trafficActive > g_maxCars - 1 ? g_maxCars - 1 : g_trafficActive);
        Log("Traffic: at most %d at the same time", g_trafficActive);
        Log("Traffic: Measure %d, RandomModels %d, Models %u names (empty = all), TrackOnly %u names", g_trafficMeasure,
            g_trafficRandom, static_cast<unsigned>(g_trafficPoolNames.size()),
            static_cast<unsigned>(g_trafficTrackOnly.size()));
        g_simTrace = reload ? g_simTrace : static_cast<int>(IniInt("SimTrace", "Enabled", 0, ini));
        if (g_simTrace && !reload)
        {
            char list[128] = {};
            IniString("SimTrace", "Fields", "0x134,0x138,0x13C,0x144", list, sizeof(list), ini);
            for (const char * p = list; *p;)
            {
                char * end = nullptr;
                const long off = std::strtol(p, &end, 0);
                if (end == p)
                {
                    ++p;
                    continue;
                }
                p = end;
                if (off < 0 || off >= 0x1C4 || (off & 3) != 0)
                {
                    Log("SimTrace: field 0x%lX not valid (0..0x1C0, divisible by 4), skipped", off);
                }
                else if (g_simTraceFieldCount == 4)
                {
                    Log("SimTrace: more than 4 fields, 0x%lX skipped", off);
                }
                else
                {
                    g_simTraceFields[g_simTraceFieldCount++] = static_cast<int>(off);
                }
            }
            g_simTraceCar = IniInt("SimTrace", "Car", 0, ini);
            g_simTraceDumpSec = IniInt("SimTrace", "DumpSeconds", 10, ini);
            g_simTraceDumpSec = g_simTraceDumpSec < 1 ? 1 : g_simTraceDumpSec;
            Log("SimTrace: on, %d fields, Car %d, DumpSeconds %d", g_simTraceFieldCount, g_simTraceCar,
                g_simTraceDumpSec);
            if (g_simTraceFieldCount == 0)
            {
                g_simTrace = 0;
            }
        }
        g_forceCops = IniInt("Debug", "ForceCops", 0, ini);
        g_stateLog = IniInt("Debug", "StateLog", 0, ini);
        g_exhaustSmoke = IniInt("Damage", "ExhaustSmoke", 1, ini);
        {
            auto readDamage = [ini](const char * name, const char * fallback, float lo, float hi) {
                char text[32] = {};
                IniString("Damage", name, fallback, text, sizeof(text), ini);
                return std::fmax(lo, std::fmin(static_cast<float>(std::atof(text)), hi));
            };
            g_exhaustStart = readDamage("ExhaustSmokeStart", "15", 0.0f, 300.0f);
            g_exhaustFull = readDamage("ExhaustSmokeFull", "100", 0.0f, 300.0f);
            g_exhaustMin = readDamage("ExhaustSmokeMin", "0.7", 0.0f, 4.0f);
            g_exhaustMax = readDamage("ExhaustSmokeMax", "2.0", 0.0f, 4.0f);
            g_exhaustBack = readDamage("ExhaustBack", "0.9", -3.0f, 3.0f);
            g_exhaustSide = readDamage("ExhaustSide", "0.62", -1.5f, 1.5f);
            g_exhaustHeight = readDamage("ExhaustHeight", "-0.05", -1.0f, 1.0f);
            g_exhaustIdle = readDamage("ExhaustIdle", "0.12", 0.0f, 4.0f);
            g_exhaustRain = readDamage("ExhaustRain", "0.1", 0.0f, 4.0f);
            g_exhaustSnow = readDamage("ExhaustSnow", "0.25", 0.0f, 4.0f);
            g_exhaustPipes = static_cast<int>(readDamage("ExhaustPipes", "2", 1.0f, 2.0f) + 0.5f);
            g_exhaustSpeed = readDamage("ExhaustSpeed", "1.0", 0.0f, 10.0f);
            g_exhaustRise = readDamage("ExhaustRise", "0.3", 0.0f, 3.0f);
            g_exhaustLifetime = readDamage("ExhaustLifetime", "1.5", 0.2f, 8.0f);
            g_exhaustStartSize = readDamage("ExhaustStartSize", "0.08", 0.02f, 3.0f);
            g_exhaustEndSize = readDamage("ExhaustEndSize", "0.3", 0.02f, 5.0f);
        }
        Log("Damage: exhaust smoke %d from %.0f, full from %.0f, strength %.2f..%.2f, position %.2f/%.2f/%.2f, vapour idle %.2f "
            "rain %.2f snow %.2f, %d pipe(s), %.1f m/s, rise %.2f m/s, %.1f s, size %.2f..%.2f", g_exhaustSmoke, g_exhaustStart, g_exhaustFull, g_exhaustMin, g_exhaustMax,
            g_exhaustBack, g_exhaustSide, g_exhaustHeight, g_exhaustIdle, g_exhaustRain, g_exhaustSnow, g_exhaustPipes,
            g_exhaustSpeed, g_exhaustRise, g_exhaustLifetime, g_exhaustStartSize, g_exhaustEndSize);
        lfsp_smoke::Configure(ini, &Log, reload);
        Log("Config: Measure=%d WindowKey=0x%02X RoofKey=0x%02X RoofTime=%d RoofPanelTime=%d ApplyTo=%d, %u window entries",
            g_measure, g_windowKey, g_roofKey, g_roofTimeMs, g_panelTimeMs, g_applyTo,
            static_cast<unsigned>(g_openValues.size()));
        Log("Config: ReloadKey 0x%02X, OpponentRoofs %d (open %d %%), SoundFollowGame %d, SoundDistance %.1f m",
            g_reloadKey, g_oppRoofs, g_oppRoofsOpen, g_soundFollowGame ? 1 : 0, g_soundDistance);
        CheckConfig(ini);
    }

    // Report when loading: keys used twice, keys of the game and switches that need another one.
    // Only reads, changes nothing.
    void CheckConfig(const char * ini)
    {
        // read without a report, built-in values from lfsp_defaults.h
        auto f = [ini](const char * sec, const char * key) {
            char text[64] = {};
            GetPrivateProfileStringA(sec, key, LfspDefaultText(sec, key, "0"), text, sizeof(text), ini);
            return static_cast<float>(std::atof(text));
        };
        auto n = [ini](const char * sec, const char * key) {
            return static_cast<int>(GetPrivateProfileIntA(sec, key, LfspDefaultInt(sec, key, 0), ini));
        };
        int warnings = 0;
        auto warn = [&warnings](const char * text) {
            ++warnings;
            Log("INI note: %s", text);
        };

        // keys
        struct KeyUse
        {
            const char * name;
            int vk;
        };
        int distanceKey = 0;
        {
            char text[64] = {};
            GetPrivateProfileStringA("World", "DistanceKey", LfspDefaultText("World", "DistanceKey", ""), text, sizeof(text), ini);
            distanceKey = ParseKey(text);
        }
        const KeyUse keys[] = {
            { "[General] WindowKey", g_windowKey },        { "[General] RoofKey", g_roofKey },
            { "[General] ReloadKey", g_reloadKey },        { "[Lights] HeadlightsHighKey", g_highKey },
            { "[Camera] CinematicKey", g_cineKey },        { "[Camera] ActionKey", g_actionKey },
            { "[Camera] FreeCamKey", g_freeKey },          { "[World] DistanceKey (dx11z)", distanceKey },
            { "[Debug] TrackDiagKey", g_trackDiag ? g_trackDiagKey : 0 },
            { "[Debug] SmokeInfoKey", g_smokeInfoKey },
        };
        // default keys of the game (SaveData/*.sav, doc/LICHT.md §9.10)
        const KeyUse game[] = {
            { "lights", 'L' }, { "hazard lights", 'T' }, { "indicator left", 'W' }, { "indicator right", 'E' }, { "horn", 'H' },
            { "look back", 'B' }, { "camera", 'C' }, { "reset", 'R' }, { "pause", 'P' }, { "shift up", 'A' },
            { "shift down", 'Z' }, { "look left/right/forward", 'Y' }, { "look", 'U' }, { "look", 'I' },
            { "handbrake", VK_SPACE },
            // race and pause (doc/re/10-EINGABE.md §3.5, key help in the pause menu)
            { "HUD and pause menu off", VK_F1 }, { "pause camera right", VK_F2 }, { "pause camera stop", VK_F3 },
            { "pause camera left", VK_F4 }, { "HUD on/off", VK_F5 }, { "rear view mirror", VK_F6 }, { "map", VK_F7 },
            { "HUD see-through", VK_F8 }, { "music on/off", VK_F9 }, { "sound effects on/off", VK_F10 },
            { "view distance", VK_F11 }, { "sky", VK_F12 }, { "HUD mode", VK_TAB },
        };
        char line[256];
        for (std::size_t i = 0; i < sizeof(keys) / sizeof(keys[0]); ++i)
        {
            if (keys[i].vk == 0)
            {
                continue;
            }
            for (std::size_t j = i + 1; j < sizeof(keys) / sizeof(keys[0]); ++j)
            {
                if (keys[j].vk == keys[i].vk)
                {
                    std::snprintf(line, sizeof(line), "key 0x%02X is used twice: %s and %s", keys[i].vk, keys[i].name,
                                  keys[j].name);
                    warn(line);
                }
            }
            for (const KeyUse & g : game)
            {
                if (g.vk == keys[i].vk)
                {
                    std::snprintf(line, sizeof(line), "%s = 0x%02X is the game's key (default keys) for %s",
                                  keys[i].name, keys[i].vk, g.name);
                    warn(line);
                }
            }
            if (g_freeKey && keys[i].vk >= VK_NUMPAD0 && keys[i].vk <= VK_DIVIDE)
            {
                std::snprintf(line, sizeof(line), "%s is on the number pad, which the free camera and the menu camera use",
                              keys[i].name);
                warn(line);
            }
        }

        // dependencies
        const int headlights = n("Lights", "Headlights");
        const int headlightsDay = n("Lights", "HeadlightsDay");
        const int carRefl = n("CarReflections", "Reflections");
        if (f("Weather", "SnowWhite") > 0.0f && headlights == 0)
        {
            warn("[Weather] SnowWhite only works with [Lights] Headlights 1 or 2");
        }
        if (f("Weather", "SnowSlope") > 0.0f && headlightsDay == 0)
        {
            warn("[Weather] SnowSlope only works with [Lights] HeadlightsDay 1 or 2");
        }
        if ((f("Weather", "CarSnow") > 0.0f || f("Weather", "CarDrops") > 0.0f) && carRefl == 0)
        {
            warn("[Weather] CarSnow/CarDrops only work with [CarReflections] Reflections 1");
        }
        if (!g_guardBand && std::fabs(g_clipMargin - LfspDefaultFloat("World", "ClipMargin", 1.0f)) > 1e-3f)
        {
            warn("[World] ClipMargin only works with [World] GuardBand 1");
        }
        if (n("CarReflections", "Sky") && !n("CarReflections", "SkyByDirection") && !n("Water", "ReflectionSky"))
        {
            warn("[CarReflections] Sky needs [Water] ReflectionSky 1 or [CarReflections] SkyByDirection 1");
        }
        if (n("CarReflections", "SeamFix") && !n("CarReflections", "ObjectNormals"))
        {
            warn("[CarReflections] SeamFix only works with [CarReflections] ObjectNormals 1");
        }
        if (f("Water", "ShoreWaterLight") > 0.0f && n("Water", "WaterEvenColour") == 0)
        {
            warn("[Water] ShoreWaterLight only works with [Water] WaterEvenColour 1 or 2");
        }
        if (n("Wet", "Grip") && !n("Wet", "Enabled") && n("Weather", "Grip"))
        {
            warn("[Wet] Grip needs [Wet] Enabled 1, otherwise the grip follows the weather mode only");
        }
        if (n("Weather", "Grip") && !n("Weather", "Enabled"))
        {
            warn("[Weather] Grip only works with [Weather] Enabled 1");
        }
        if (g_oppRoofs == 1 && !n("Weather", "Enabled"))
        {
            warn("[General] OpponentRoofs 1 only knows the time of day without [Weather] Enabled, not rain and snow");
        }
        Log("INI: %d notes, %d missing keys (built-in values, see above)", warnings, lfsp_ini::g_missing);
    }

    std::vector< HookSetting > HookSettings()
    {
        auto b = [](bool v) { return std::string(v ? "1" : "0"); };
        return {
            { "[Debug] TrafficMeasure/ForceCops", b(g_trafficMeasure || g_forceCops) },
            { "[Debug] ForceCops", b(g_forceCops != 0) },
            { "[Debug] StateLog", b(g_stateLog != 0) },
            { "[Damage] ExhaustSmoke", b(g_exhaustSmoke || lfsp_smoke::Wanted()) },
            { "[Traffic] Light/Medium/Heavy",
              b(g_trafficCount[1] != 2 || g_trafficCount[2] != 5 || g_trafficCount[3] != 7) },
            { "[Traffic] Active", std::to_string(g_trafficActive) },
            { "[Traffic] Overtake", b(!g_trafficOvertake) },
            { "[Traffic] FollowGap", b(g_trafficFollowGap > 0) },
            { "[Traffic] Colours", b(!g_trafficColours.empty()) },
            { "[Traffic] RandomModels/Porsches", b(g_trafficMeasure || g_trafficRandom || g_trafficPorsches > 0) },
            { "[Camera] EngineRoofBoost/EngineWindowBoost", b(g_engineRoofBoost > 0.0f || g_engineWindowBoost > 0.0f) },
            { "[Camera] CinematicEngineSound", b(g_cineEngine != 0) },
            { "[Camera] TvSoundDistance", b(g_tvSoundDist > 0.0f) },
            { "[Weather] SprayColour", std::to_string(g_sprayColour) },
            { "[Camera] CinematicInCycle/CinematicKey/Action/CockpitFov/ReplayMinFov",
              b(g_cineInCycle || g_cineKey || g_action || g_cockpitFov > 0.0f || g_replayMinFov > 0.0f) },
            { "[Camera] MenuCam", b(g_menuCam != 0) },
            { "[Lights] InstrumentsFollowLights", b(g_gaugesFollowLights != 0) },
            { "[Lights] HeadlightsHighGlow", b(g_highGlow > 1.0f) },
            { "[Lights] LampGlowMinSize", b(g_glowMinSize > 0.0f) },
            { "[Lights] SignalsInSync", b(g_signalsInSync != 0) },
            { "[World] TrackDetail/TrackRange",
              b(g_trackDetail >= 1 || g_trackDiag >= 1) + b(g_trackDiag >= 1 || g_trackDetail == 3) +
                  b(g_trackDetail == 2) + b(g_trackDetail == 1 && g_trackRange > 1.0f) },
            { "[Debug] TrackDiag", b(g_trackDiag >= 1) },
            { "[Debug] ClipDiag", b(g_clipDiag >= 1) },
            { "[World] GuardBand", b(g_guardBand) },
            { "[World] ClipMargin", b(g_guardBand && g_clipMargin > 0.0f) },
            { "[World] CullRadiusScale", b(g_cullRadiusScale > 1.0f) },
        };
    }

    std::vector< HookSetting > g_hookSettings; // state at Init (empty: Init has set no hooks)

    // [General] ReloadKey: read lfsp.ini again. dx11z sees the counter (LfspConfigGeneration) and reads its values again.
    void ReloadConfig()
    {
        Log("INI: reloading (%s)", g_iniPath.c_str());
        LoadConfig(g_iniPath, true);
        if (!g_hookSettings.empty())
        {
            const std::vector< HookSetting > now = HookSettings();
            std::string changed;
            for (std::size_t i = 0; i < now.size() && i < g_hookSettings.size(); ++i)
            {
                if (now[i].second != g_hookSettings[i].second)
                {
                    changed += changed.empty() ? "" : ", ";
                    changed += now[i].first;
                }
            }
            if (!changed.empty())
            {
                Log("INI: changed, only works fully after a restart (hooks at the start): %s", changed.c_str());
            }
        }
        lfsp_weather::Reload();
        for (const char * alias : { "roofopen", "roofclose", "window" })
        {
            QueueSound(std::string("close ") + alias);
        }
        g_soundsOpen = false; // open with the new files at the next frame
        g_tpgStyles.clear();  // read changed .tpg files again
        ++g_configGeneration;
        Log("INI: reloaded (no. %d). Switches that need hooks or memory only apply after a restart",
            g_configGeneration);
    }
}
