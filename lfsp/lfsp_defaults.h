// lfsp_defaults.h – built-in values of all keys of lfsp.ini, one table for lfsp.asi (lfsp_ini.h) and dx11z
// (Driver::ReadLfspConfig). If a key is missing in the file, this value applies; if a number lies outside
// min/max, the log reports it and lfsp_ini.h limits it (dx11z at its read site). It is compiled in, so it is
// part of the release.
// Upkeep: set the value the same here, in config/lfsp.ini ("Default" note and value), at the read site and at the
// start value of the variable. `python lfsp/check_lfsp_defaults.py` checks all of that; it runs at every build of
// lfsp.asi and dx11z (CMake target lfsp_check_defaults, stops on a difference) and in the release workflow.
#pragma once

#include <cstdlib>
#include <cstring>

enum LfspDefaultFlags : unsigned
{
    kLfspLegacy = 1,   // old key, only read if the new one is missing: never report it as missing
    kLfspDerived = 2,  // built-in value is derived from other keys (the value at the read site applies);
                       // doc names the value that the INI gives as default
    kLfspOptional = 4, // test section, not in the template: do not report it as missing
};

struct LfspDefault
{
    const char * section;
    const char * key;
    const char * value; // built-in value as written in the INI
    const char * min;   // range for numbers, "" = none
    const char * max;
    unsigned flags;
    const char * doc;   // only kLfspDerived: default note of the INI
};

inline constexpr LfspDefault kLfspDefaults[] = {
    // [General]
    { "General", "WindowKey", "F", "", "", 0, "" },
    { "General", "WindowTime", "1200", "", "", 0, "" },
    { "General", "RoofKey", "V", "", "", 0, "" },
    { "General", "RoofTime", "2200", "", "", 0, "" },
    { "General", "RoofPanelTime", "250", "0", "5000", 0, "" },
    { "General", "RoofKeyInMenu", "0", "", "", 0, "" },
    { "General", "RoofSoundOpen", "lfsp_roof_open.wav", "", "", 0, "" },
    { "General", "RoofSoundClose", "lfsp_roof_close.wav", "", "", 0, "" },
    { "General", "WindowSound", "lfsp_window.wav", "", "", 0, "" },
    { "General", "ApplyTo", "0", "", "", 0, "" },
    { "General", "OpponentRoofs", "1", "0", "2", 0, "" },
    { "General", "OpponentRoofsOpen", "80", "0", "100", 0, "" },
    { "General", "RoofVolume", "40", "0", "100", 0, "" },
    { "General", "WindowVolume", "50", "0", "100", 0, "" },
    { "General", "SoundFollowGame", "1", "", "", 0, "" },
    { "General", "SoundDistance", "4", "", "", 0, "" },
    { "General", "ReloadKey", "END", "", "", 0, "" },
    { "General", "WindowSideAxis", "0", "", "", 0, "" },
    { "General", "WindowTilt", "1.0", "", "", 0, "" },
    { "General", "WindowDepth", "1.05", "", "", 0, "" },
    { "General", "WindowSink", "0.33", "", "", 0, "" },
    { "General", "WindowForward", "0.15", "", "", 0, "" },
    { "General", "WindowForwardSign", "-1", "", "", 0, "" },
    { "General", "WindowAxis", "1", "", "", 0, "" },
    { "General", "WindowDownSign", "-1", "", "", 0, "" },
    { "General", "WindowAnimate", "1", "", "", 0, "" },

    // [Lights]
    { "Lights", "Headlights", "1", "0", "2", 0, "" },
    { "Lights", "HeadlightsObjects", "1", "0", "1", 0, "" },
    { "Lights", "HeadlightsMap", "drivers\\headlights_low.bmp", "", "", 0, "" },
    { "Lights", "HeadlightsDay", "1", "0", "2", 0, "" },
    { "Lights", "HeadlightsDayStrength", "1.0", "0.0", "4.0", 0, "" },
    { "Lights", "HeadlightsDayColour", "808080", "", "", 0, "" },
    { "Lights", "HeadlightsDayRange", "0.9", "0.25", "4.0", 0, "" },
    { "Lights", "HeadlightsHighKey", "K", "", "", 0, "" },
    { "Lights", "HeadlightsHighHeight", "1.5", "0.5", "10.0", 0, "" },
    { "Lights", "HeadlightsHighStrength", "1.5", "0.0", "4.0", 0, "" },
    { "Lights", "HeadlightsHighRange", "1.5", "1.0", "4.0", 0, "" },
    { "Lights", "HeadlightsHighWidth", "1.2", "0.25", "2.0", 0, "" },
    { "Lights", "HeadlightsHighFade", "90", "", "", 0, "" },
    { "Lights", "HeadlightsHighGlow", "1.6", "", "", 0, "" },
    { "Lights", "LampGlowMinSize", "2", "0.0", "8.0", 0, "" },
    { "Lights", "HeadlightsFlashPopUps", "1", "", "", 0, "" },
    { "Lights", "HeadlightsColourByYear", "1", "", "", 0, "" },
    { "Lights", "Year1", "1950, FFA54F, 0.5", "", "", 0, "" },
    { "Lights", "Year2", "1975, FFC184, 0.8", "", "", 0, "" },
    { "Lights", "Year3", "1995, FFCC99, 1.0", "", "", 0, "" },
    { "Lights", "Year4", "1997, FFF0E0, 1.3", "", "", 0, "" },
    { "Lights", "HeadlightsOpponents", "1", "0", "1", 0, "" },
    { "Lights", "HeadlightsOpponentsStrength", "0.8", "0.0", "4.0", 0, "" },
    { "Lights", "HeadlightsOpponentsRange", "1.0", "0.25", "4.0", 0, "" },
    { "Lights", "TrafficHeadlightGlow", "0.35", "0.0", "4.0", 0, "" },
    { "Lights", "TrafficHeadlightRange", "0.75", "0.1", "2.0", 0, "" },
    { "Lights", "TrafficLightYear", "1987", "0", "2100", 0, "" },
    { "Lights", "TrafficLightYearSpread", "5", "0", "30", 0, "" },
    { "Lights", "TrafficLampColour", "FFF2A8", "", "", 0, "" },
    { "Lights", "MaxCarLights", "16", "", "", 0, "" },
    { "Lights", "CarLightRadius", "300", "50.0", "1000.0", 0, "" },
    { "Lights", "CarLightFadeStart", "150", "0.0", "1000.0", 0, "" },
    { "Lights", "TailGlow", "1", "0", "1", 0, "" },
    { "Lights", "TailGlowColour", "FF1A0A", "", "", 0, "" },
    { "Lights", "TailGlowStrength", "0", "0.0", "4.0", 0, "" },
    { "Lights", "TailGlowLights", "0.2", "0.0", "4.0", 0, "" },
    { "Lights", "TailGlowBrake", "0.3", "0.0", "4.0", 0, "" },
    { "Lights", "TailGlowSignals", "0.3", "0.0", "4.0", 0, "" },
    { "Lights", "TailGlowReverse", "0.35", "0.0", "4.0", 0, "" },
    { "Lights", "TailGlowOffset", "2.3", "0.0", "10.0", 0, "" },
    { "Lights", "TailGlowReach", "1.5", "0.1", "20.0", 0, "" },
    { "Lights", "TailGlowWidth", "0.6", "0.0", "3.0", 0, "" },
    { "Lights", "TailGlowSpread", "0.5", "0.05", "5.0", 0, "" },
    { "Lights", "SignalsInSync", "1", "", "", 0, "" },
    { "Lights", "ThirdBrakeLightBrakingOnly", "1", "", "", 0, "" },
    { "Lights", "InstrumentsFollowLights", "1", "", "", 0, "" },
    { "Lights", "InstrumentGlow", "1.0", "0", "3", 0, "" },
    { "Lights", "InstrumentGlowColour", "FFEBC8", "", "", 0, "" },
    { "Lights", "NightGradeBlended", "1", "0", "1", 0, "" },
    { "Lights", "LightCulling", "1", "0", "1", 0, "" },
    { "Lights", "EarlyZ", "2", "0", "2", 0, "" },
    { "Lights", "AlphaCoverageMid", "0.12", "0.0", "1.0", 0, "" },

    // [World]
    { "World", "TrackDetail", "1", "", "", 0, "" },
    { "World", "TrackRange", "1.6", "", "", 0, "" },
    { "World", "TrackRangeFollowsView", "1", "0", "1", 0, "" },
    { "World", "GuardBand", "0", "", "", 0, "" },
    { "World", "CullRadiusScale", "2.0", "", "", 0, "" },
    { "World", "ClipMargin", "1", "", "", 0, "" },
    { "World", "SkidDepthBias", "0.003", "", "", 0, "" },
    { "World", "SkidMarks", "120", "20", "127", 0, "" },
    { "World", "SkidMarkRange", "200", "100", "400", 0, "" },
    { "World", "SkidMarkSoil", "1", "0", "1", 0, "" },
    { "World", "LampStreakLift", "0.4", "0.0", "2.0", 0, "" },
    { "World", "LightConeAdd", "1", "0", "1", 0, "" },
    { "World", "LightConeTilt", "1", "-1", "10", 0, "" },
    { "World", "TextureLodBias", "0", "", "", 0, "" },
    { "World", "ForceMips", "0", "", "", 0, "" },
    { "World", "DistanceKey", "INSERT", "", "", 0, "" },

    // [Water]
    { "Water", "Reflections", "1", "0", "1", 0, "" },
    { "Water", "ReflectionStrengthNight", "", "0.0", "1.0", kLfspDerived, "0.6" },
    { "Water", "ReflectionStrength", "0.6", "0.0", "1.0", 0, "" },
    { "Water", "ReflectionTint", "C8D2DC", "", "", 0, "" },
    { "Water", "ReflectionFresnel", "0.3", "0.0", "1.0", 0, "" },
    { "Water", "ReflectionGrazing", "1", "0.0", "1.0", 0, "" },
    { "Water", "ReflectionBlur", "3", "0.0", "20.0", 0, "" },
    { "Water", "ReflectionSky", "1", "0", "1", 0, "" },
    { "Water", "ReflectionTwoSided", "1", "0", "1", 0, "" },
    { "Water", "ReflectionAnyAngle", "1", "0", "1", 0, "" },
    { "Water", "ReflectionTrack", "1", "0", "1", 0, "" },
    { "Water", "ReflectionWaveShade", "0.35", "0.0", "1.0", 0, "" },
    { "Water", "WaterEvenColour", "2", "0", "2", 0, "" },
    { "Water", "RemoveBakedReflections", "1", "0", "1", 0, "" },
    { "Water", "BakedTextures", "41C66523,92CDBBAB", "", "", 0, "" },
    { "Water", "WaterTextures", "28A6F8AA", "", "", 0, "" },
    { "Water", "FarWaterTextures", "28884AC8", "", "", 0, "" },
    { "Water", "ReflectionSkip", "", "", "", 0, "" },
    { "Water", "ShoreTextures", "63B3CF44,A1C11FBF", "", "", 0, "" },
    { "Water", "ShoreFade", "0.27", "0.0", "0.9", 0, "" },
    { "Water", "ShoreWaterLight", "1", "0.0", "1.0", 0, "" },
    { "Water", "FarFade", "0.3", "0.0", "0.9", 0, "" },
    { "Water", "EdgeFade", "120", "0.0", "200.0", 0, "" },
    { "Water", "ReflectionWaves", "1", "0.0", "20.0", 0, "" },
    { "Water", "ReflectionWorldWaves", "1", "0", "1", 0, "" },
    { "Water", "SeaWaves", "1", "0", "1", 0, "" },
    { "Water", "SeaWaveLength", "22", "4.0", "100.0", 0, "" },
    { "Water", "SeaSwell", "0.045", "0.0", "0.3", 0, "" },
    { "Water", "SeaRipple", "0.18", "0.0", "0.3", 0, "" },
    { "Water", "SeaRippleSize", "1", "0.3", "4.0", 0, "" },
    { "Water", "SeaBlur", "1", "0.0", "4.0", 0, "" },
    { "Water", "SeaCalm", "0.3", "0.0", "1.0", 0, "" },
    { "Water", "SeaDark", "0.5", "0.0", "0.8", 0, "" },
    { "Water", "ReflectionWaveSize", "7.09", "0.25", "16.0", 0, "" },
    { "Water", "ReflectionWaveDirection", "108", "", "", 0, "" },
    { "Water", "ReflectionWaveSpread", "2.55", "0.0", "3.0", 0, "" },
    { "Water", "ReflectionWaveHeight", "0.72", "0.0", "6.0", 0, "" },
    { "Water", "ReflectionWaveSlope", "0.053", "0.0", "0.5", 0, "" },
    { "Water", "ReflectionSunGlint", "3", "0.0", "20.0", 0, "" },
    { "Water", "ReflectionLights", "1", "0", "1", 0, "" },
    { "Water", "ReflectionLightBoost", "3", "0.0", "16.0", 0, "" },
    { "Water", "ReflectionLightStreak", "6.5", "0.0", "40.0", 0, "" },
    { "Water", "ReflectionScale", "0.5", "0.25", "1.0", 0, "" },
    { "Water", "ReflectionSkyScale", "0.5", "", "", 0, "" },
    { "Water", "ReflectionSimpleShader", "1", "0", "1", 0, "" },
    { "Water", "ReflectionMinSize", "20", "0.0", "200.0", 0, "" },
    { "Water", "ReflectionMirrorView", "0", "0", "1", 0, "" },
    { "Water", "ReflectionDebug", "0", "0", "4", 0, "" },

    // [CarReflections]
    { "CarReflections", "Reflections", "1", "0", "1", 0, "" },
    { "CarReflections", "Strength", "0.35", "0.0", "1.0", 0, "" },
    { "CarReflections", "Reflectance", "0.06", "0.0", "1.0", 0, "" },
    { "CarReflections", "SkyStrength", "1.8", "0.0", "4.0", 0, "" },
    { "CarReflections", "Fresnel", "5", "1.0", "8.0", 0, "" },
    { "CarReflections", "Blur", "2.0", "0.0", "8.0", 0, "" },
    { "CarReflections", "Ground", "0.35", "0.0", "1.0", 0, "" },
    { "CarReflections", "HighlightBoost", "3.4", "0.0", "16.0", 0, "" },
    { "CarReflections", "TrackLamps", "1.0", "0.0", "3.0", 0, "" },
    { "CarReflections", "HighlightThreshold", "0.69", "0.0", "1.0", 0, "" },
    { "CarReflections", "ClearCoat", "1", "0", "1", 0, "" },
    { "CarReflections", "BaseCoat", "0.15", "0.0", "1.0", 0, "" },
    { "CarReflections", "BaseCoatBlur", "4.2", "0.0", "6.0", 0, "" },
    { "CarReflections", "BaseCoatTint", "0.64", "0.0", "1.0", 0, "" },
    { "CarReflections", "CreaseAngle", "55", "0.0", "180.0", 0, "" },
    { "CarReflections", "ObjectNormals", "1", "0", "1", 0, "" },
    { "CarReflections", "SeamFix", "1", "0", "1", 0, "" },
    { "CarReflections", "Sky", "1", "0", "1", 0, "" },
    { "CarReflections", "SkyHold", "-1", "-1.0", "3600.0", 0, "" },
    { "CarReflections", "SkyByDirection", "1", "0", "1", 0, "" },
    { "CarReflections", "UpdateInterval", "1", "1", "8", 0, "" },
    { "CarReflections", "SourceScale", "0.5", "", "", 0, "" },
    { "CarReflections", "BlurChain", "1", "0", "1", 0, "" },
    { "CarReflections", "MinSize", "0", "0.0", "400.0", 0, "" },
    { "CarReflections", "SkipTextures", "4A522215,984E4128", "", "", 0, "" },
    { "CarReflections", "SkipAlphaMid", "0.3", "0.0", "1.0", 0, "" },
    { "CarReflections", "MatteParts", "9,11,12,15,23,24,25,26,28,29,30,33,37,41,43,44,45,46,49,56,59", "", "", 0, "" },
    { "CarReflections", "MatteKeep", "1", "0", "1", 0, "" },
    { "CarReflections", "InteriorMatte", "1", "0", "1", 0, "" },
    { "CarReflections", "MatteGrey", "0", "0", "1", 0, "" },
    { "CarReflections", "MatteSolid", "41", "", "", 0, "" },
    { "CarReflections", "MatteDarkDistance", "0", "0", "64", 0, "" },
    { "CarReflections", "PaintMask", "1", "0", "1", 0, "" },
    { "CarReflections", "GlassParts", "35,47,48,50,54", "", "", 0, "" },
    { "CarReflections", "GlassStrength", "0.85", "0.0", "1.0", 0, "" },
    { "CarReflections", "GlassReflectance", "0.08", "0.0", "1.0", 0, "" },
    { "CarReflections", "GlassSkyBoost", "1", "1.0", "8.0", 0, "" },
    { "CarReflections", "GlassGameShine", "0", "0.0", "1.0", 0, "" },
    { "CarReflections", "SkipParts", "19,20,21,40", "", "", 0, "" },
    { "CarReflections", "Debug", "0", "0", "3", 0, "" },

    // [SunShadows]
    { "SunShadows", "Enable", "1", "0", "1", 0, "" },
    { "SunShadows", "Strength", "1.0", "0.0", "1.0", 0, "" },
    { "SunShadows", "Distance", "350", "50", "1000", 0, "" },
    { "SunShadows", "SunSize", "8", "0", "15", 0, "" },
    { "SunShadows", "TrackEdge", "1.2", "0", "5", 0, "" },
    { "SunShadows", "Softness", "1.6", "0.5", "6.0", 0, "" },
    { "SunShadows", "MapSize", "2048", "", "", 0, "" },
    { "SunShadows", "GameCarShadow", "0.5", "0.0", "1.0", 0, "" },
    { "SunShadows", "CarContact", "1.0", "0.0", "2.0", 0, "" },
    { "SunShadows", "CarSoftness", "1.2", "0.0", "3.0", 0, "" },
    { "SunShadows", "NewLight", "1", "0.0", "1.0", 0, "" },
    { "SunShadows", "LampColour", "1.25", "0.0", "3.0", 0, "" },
    { "SunShadows", "LampsDay", "1.2", "0.0", "4.0", 0, "" },
    { "SunShadows", "LampsNight", "1.5", "0.0", "4.0", 0, "" },
    { "SunShadows", "SunHeight", "0", "0", "90", 0, "" },
    { "SunShadows", "VisibleSun", "0", "0.0", "1.0", 0, "" },
    { "SunShadows", "VisibleSunSize", "1.2", "0.2", "5.0", 0, "" },
    { "SunShadows", "Debug", "0", "0", "1", 0, "" },

    // [BakedLight]
    { "BakedLight", "Enable", "1", "0", "1", 0, "" },
    { "BakedLight", "Indirect", "1", "0.0", "1.0", 0, "" },
    { "BakedLight", "Corners", "1", "0.0", "3.0", 0, "" },
    { "BakedLight", "CarLight", "1", "0.0", "1.0", 0, "" },
    { "BakedLight", "EyeAdaptation", "0.5", "0.0", "1.0", 0, "" },
    { "BakedLight", "Night", "1", "0.0", "1.0", 0, "" },
    { "BakedLight", "NightMoon", "0.5", "0.0", "1.0", 0, "" },
    { "BakedLight", "Detail", "0.7", "0.4", "4.0", 0, "" },
    { "BakedLight", "Threads", "4", "1", "16", 0, "" },
    { "BakedLight", "InMenu", "1", "0", "1", 0, "" },

    // [AmbientOcclusion]
    { "AmbientOcclusion", "Enable", "1", "0", "1", 0, "" },
    { "AmbientOcclusion", "Amount", "1.10", "0.0", "2.0", 0, "" },
    { "AmbientOcclusion", "SampleRadius", "0.959", "0.5", "10.0", 0, "" },
    { "AmbientOcclusion", "IncreaseRadiusWithDistance", "1", "0", "1", 0, "" },
    { "AmbientOcclusion", "FadeDistance", "", "", "", kLfspDerived, "247" },
    { "AmbientOcclusion", "FogFade", "1", "0", "1", 0, "" },
    { "AmbientOcclusion", "Method", "1", "0", "1", 0, "" },
    { "AmbientOcclusion", "Thickness", "0.57", "0.1", "4.0", 0, "" },
    { "AmbientOcclusion", "Fill", "0.35", "0.0", "1.0", 0, "" },
    { "AmbientOcclusion", "AngleBias", "10", "0.0", "30.0", 0, "" },
    { "AmbientOcclusion", "MultiBounce", "1", "0", "1", 0, "" },
    { "AmbientOcclusion", "Quality", "", "", "", kLfspDerived, "1" },
    { "AmbientOcclusion", "ShadingRate", "1", "0", "1", 0, "" },
    { "AmbientOcclusion", "HalfRes", "0", "0", "1", 0, "" },
    { "AmbientOcclusion", "DepthMips", "1", "0", "1", 0, "" },
    { "AmbientOcclusion", "FilterQuality", "1", "0", "2", 0, "" },
    { "AmbientOcclusion", "Temporal", "0", "0", "1", 0, "" },
    { "AmbientOcclusion", "TemporalBlend", "0.15", "0.0", "0.97", 0, "" },
    { "AmbientOcclusion", "Debug", "0", "0", "1", 0, "" },

    // [Weather]
    { "Weather", "Enabled", "1", "", "", 0, "" },
    { "Weather", "Mode", "0", "", "", 0, "" },
    { "Weather", "TimeMode", "0", "", "", 0, "" },
    { "Weather", "RainAmount", "0.8", "", "", 0, "" },
    { "Weather", "SnowAmount", "0.8", "", "", 0, "" },
    { "Weather", "SprayColour", "B4BCC4", "", "", 0, "" },
    { "Weather", "Menu", "1", "", "", 0, "" },
    { "Weather", "MenuPosLocation", "377,71", "", "", 0, "" },
    { "Weather", "MenuPosQuickRace", "", "", "", 0, "" },
    { "Weather", "MenuPosTimeLocation", "428,95", "", "", 0, "" },
    { "Weather", "MenuPosTimeQuickRace", "", "", "", 0, "" },
    { "Weather", "NightGrade", "1", "", "", 0, "" },
    { "Weather", "NightLight", "38466F", "", "", 0, "" },
    { "Weather", "SkyDarken", "0.6", "", "", 0, "" },
    { "Weather", "NightLightBoost", "1.6", "", "", 0, "" },
    { "Weather", "NightEdgeLight", "1", "", "", 0, "" },
    { "Weather", "NightTracks", "monaco3", "", "", 0, "" },
    { "Weather", "Cover", "1", "", "", 0, "" },
    { "Weather", "CoverFade", "0.4", "", "", 0, "" },
    { "Weather", "CoverMin", "0.3", "", "", 0, "" },
    { "Weather", "CoverMax", "60", "", "", 0, "" },
    { "Weather", "CoverAhead", "0.7", "", "", 0, "" },
    { "Weather", "Drops", "1", "", "", 0, "" },
    { "Weather", "DropWind", "0.5", "", "", 0, "" },
    { "Weather", "DropWindStart", "30", "", "", 0, "" },
    { "Weather", "DropWindFull", "150", "", "", 0, "" },
    { "Weather", "DropSpread", "0.25", "", "", 0, "" },
    { "Weather", "DropSlide", "0.04", "", "", 0, "" },
    { "Weather", "Storm", "1", "", "", 0, "" },
    { "Weather", "RandomStorm", "1", "", "", 0, "" },
    { "Weather", "StormRain", "1.0", "", "", 0, "" },
    { "Weather", "StormLight", "9CA4B4", "", "", 0, "" },
    { "Weather", "StormSky", "7D879C", "", "", 0, "" },
    { "Weather", "ThunderLight", "7A8294", "", "", 0, "" },
    { "Weather", "ThunderSky", "5C6678", "", "", 0, "" },
    { "Weather", "StormFog", "2.0", "", "", 0, "" },
    { "Weather", "StormGlowTextures", "lths,lthl,lamp,lite,lyte", "", "", 0, "" },
    { "Weather", "BeamSoftEdge", "1", "0", "1", 0, "" },
    { "Weather", "StormDropWind", "1.8", "", "", 0, "" },
    { "Weather", "LightningMin", "6", "", "", 0, "" },
    { "Weather", "LightningMax", "20", "", "", 0, "" },
    { "Weather", "LightningWorld", "1.6", "", "", 0, "" },
    { "Weather", "LightningSky", "2.5", "", "", 0, "" },
    { "Weather", "Thunder", "1", "", "", 0, "" },
    { "Weather", "ThunderDelayMin", "0.4", "", "", 0, "" },
    { "Weather", "ThunderDelayMax", "2.8", "", "", 0, "" },
    { "Weather", "SnowWhite", "0.25", "", "", 0, "" },
    { "Weather", "SnowDesaturate", "0.3", "", "", 0, "" },
    { "Weather", "SnowColour", "F0F5FF", "", "", 0, "" },
    { "Weather", "SnowSlope", "0", "", "", 0, "" },
    { "Weather", "Grip", "1", "", "", 0, "" },
    { "Weather", "GripRain", "0.85", "", "", 0, "" },
    { "Weather", "GripSnow", "0.7", "", "", 0, "" },
    { "Weather", "GripStorm", "0.8", "", "", 0, "" },
    { "Weather", "GripAi", "1", "", "", 0, "" },
    { "Weather", "CarSnow", "0.5", "", "", 0, "" },
    { "Weather", "CarSnowTime", "180", "", "", 0, "" },
    { "Weather", "CarSnowMelt", "240", "", "", 0, "" },
    { "Weather", "CarSnowSoft", "1.0", "", "", 0, "" },
    { "Weather", "CarSnowBright", "0.5", "", "", 0, "" },
    { "Weather", "CarSnowFront", "0.8", "", "", 0, "" },
    { "Weather", "CarDrops", "0.7", "", "", 0, "" },
    { "Weather", "CarWetTime", "15", "", "", 0, "" },
    { "Weather", "CarDryTime", "90", "", "", 0, "" },
    { "Weather", "CarDryRoofTime", "45", "", "", 0, "" },
    { "Weather", "CarDropBlowTime", "6", "", "", 0, "" },
    { "Weather", "CarDropBlowFrom", "20", "", "", 0, "" },
    { "Weather", "CarDropGlassDry", "2", "", "", 0, "" },
    { "Weather", "CarDropCells", "100", "", "", 0, "" },
    { "Weather", "CarDropFlow", "0.005", "", "", 0, "" },
    { "Weather", "CarDropShine", "1.6", "", "", 0, "" },
    { "Weather", "CarDropEdge", "1", "", "", 0, "" },
    { "Weather", "CarDropGlass", "1", "", "", 0, "" },
    { "Weather", "CarDropFilm", "0.5", "", "", 0, "" },
    { "Weather", "CarDropFar", "1", "", "", 0, "" },
    { "Weather", "CarDropGlints", "1", "", "", 0, "" },
    { "Weather", "CarDropPaintShine", "0.4", "", "", 0, "" },
    { "Weather", "CarDropContrast", "1", "", "", 0, "" },
    { "Weather", "CarDropSpecks", "1", "", "", 0, "" },
    { "Weather", "CarDropRandom", "1", "", "", 0, "" },
    { "Weather", "CarDropCockpit", "1", "", "", 0, "" },
    { "Weather", "Precip", "1", "", "", 0, "" },
    { "Weather", "PrecipRain", "7000", "", "", 0, "" },
    { "Weather", "PrecipSnow", "5000", "", "", 0, "" },
    { "Weather", "PrecipBright", "0.9", "", "", 0, "" },
    { "Weather", "PrecipOpacity", "0.35", "0", "1", 0, "" },
    { "Weather", "PrecipNearBlur", "4", "0", "20", 0, "" },
    { "Weather", "PrecipFocus", "1.5", "0.3", "10", 0, "" },
    { "Weather", "PrecipFarBlur", "1", "0", "10", 0, "" },
    { "Weather", "PrecipFarFade", "0.5", "0", "1", 0, "" },
    { "Weather", "PrecipRefract", "1", "0", "1", 0, "" },
    { "Weather", "PrecipRefractLift", "0.5", "0", "2", 0, "" },
    { "Weather", "PrecipRefractLight", "0.25", "0", "1", 0, "" },
    { "Weather", "PrecipHeadlights", "1", "0", "5", 0, "" },
    { "Weather", "PrecipHeadForward", "3", "0", "10", 0, "" },
    { "Weather", "PrecipTailLights", "0.5", "0", "3", 0, "" },
    { "Weather", "PrecipNightMin", "0.45", "0", "1", 0, "" },
    { "Weather", "PrecipCabin", "1", "0", "2", 0, "" },
    { "Weather", "Clouds", "1", "0", "2", 0, "" },
    { "Weather", "CloudCover", "0.15,0.8,0.75,0.95,0.97", "", "", 0, "" },
    { "Weather", "CloudShade", "1,0.62,0.85,0.45,0.38", "", "", 0, "" },
    { "Weather", "CloudColour", "D8DCE2", "", "", 0, "" },
    { "Weather", "CloudHeight", "600,1500,3000", "", "", 0, "" },
    { "Weather", "CloudSpeed", "1", "0", "10", 0, "" },
    { "Weather", "CloudHorizon", "2", "-5", "30", 0, "" },
    { "Weather", "CloudHorizonStorm", "-0.5", "-5", "30", 0, "" },
    { "Weather", "CloudHorizonFade", "5", "0.5", "30", 0, "" },
    { "Weather", "CloudDebug", "0", "0", "2", 0, "" },
    { "Weather", "CloudScud", "0,0.5,0.3,0.9,1", "", "", 0, "" },
    { "Weather", "CloudThickness", "0.35", "0", "1", 0, "" },
    { "Weather", "CloudSoftness", "1", "0", "3", 0, "" },
    { "Weather", "CloudVariety", "1", "0", "2", 0, "" },
    { "Weather", "SnowDebug", "0", "", "", 0, "" },
    { "Weather", "Log", "0", "", "", 0, "" },

    // [Wet]
    { "Wet", "Enabled", "1", "", "", 0, "" },
    { "Wet", "Grip", "1", "", "", 0, "" },
    { "Wet", "WetSpeed", "0.1", "", "", 0, "" },
    { "Wet", "DrySpeed", "0.02", "", "", 0, "" },
    { "Wet", "StartWetness", "0.8", "", "", 0, "" },
    { "Wet", "SnowSpeed", "0.01", "", "", 0, "" },
    { "Wet", "MeltSpeed", "0.005", "", "", 0, "" },
    { "Wet", "StartSnowCover", "0.6", "", "", 0, "" },
    { "Wet", "WetDarken", "0.65", "0.2", "1", 0, "" },
    { "Wet", "WetDarkenRough", "0.75", "0.2", "1", 0, "" },
    { "Wet", "WetDarkenNight", "0.92", "0.2", "1", 0, "" },
    { "Wet", "WetRoofDry", "1", "0", "1", 0, "" },
    { "Wet", "Reflectivity", "0.6", "0", "2", 0, "" },
    { "Wet", "Ssr", "1", "0", "1", 0, "" },
    { "Wet", "SsrSteps", "24", "8", "64", 0, "" },
    { "Wet", "ReflectBlur", "1", "0", "4", 0, "" },
    { "Wet", "ReflectSmooth", "6", "0", "15", 0, "" },
    { "Wet", "Puddles", "0.35", "0", "1", 0, "" },
    { "Wet", "PuddleSize", "4", "1", "20", 0, "" },
    { "Wet", "LightStreak", "1", "0", "3", 0, "" },
    { "Wet", "WetDebug", "0", "0", "5", 0, "" },

    // [Camera]
    { "Camera", "CinematicInCycle", "1", "", "", 0, "" },
    { "Camera", "CinematicKey", "", "", "", 0, "" },
    { "Camera", "CinematicEngineSound", "1", "", "", 0, "" },
    { "Camera", "TvSoundDistance", "3", "", "", 0, "" },
    { "Camera", "Action", "1", "", "", 0, "" },
    { "Camera", "ActionKey", "J", "", "", 0, "" },
    { "Camera", "ActionCams", "2, 3, 4", "", "", 0, "" },
    { "Camera", "ActionSide", "1.0", "", "", 0, "" },
    { "Camera", "ActionLook", "7.0", "", "", 0, "" },
    { "Camera", "ActionHeight", "0.25", "", "", 0, "" },
    { "Camera", "ActionBrake", "0.8", "", "", 0, "" },
    { "Camera", "ActionBounce", "1.5", "", "", 0, "" },
    { "Camera", "ActionFov", "0.25", "", "", 0, "" },
    { "Camera", "ActionShake", "1.0", "", "", 0, "" },
    { "Camera", "ActionRoll", "2.5", "", "", 0, "" },
    { "Camera", "ActionOvershoot", "0.5", "", "", 0, "" },
    { "Camera", "ActionImpact", "1.0", "", "", 0, "" },
    { "Camera", "ActionBuildUp", "1.2", "", "", 0, "" },
    { "Camera", "ActionSpeedBoost", "0.35", "", "", 0, "" },
    { "Camera", "ActionWallCheck", "1", "", "", 0, "" },
    { "Camera", "CockpitFov", "88", "", "", 0, "" },
    { "Camera", "ReplayMinFov", "30", "", "", 0, "" },
    { "Camera", "FreeCamKey", "F9", "", "", 0, "" },
    { "Camera", "FreeCamSpeed", "15", "", "", 0, "" },
    { "Camera", "FreeCamFast", "10", "", "", 0, "" },
    { "Camera", "FreeCamFov", "75", "", "", 0, "" },
    { "Camera", "FreeCamMouse", "0.15", "", "", 0, "" },
    { "Camera", "MenuCam", "1", "", "", 0, "" },
    { "Camera", "MenuCamSpeed", "2", "", "", 0, "" },
    { "Camera", "MenuCamMouse", "0.2", "", "", 0, "" },
    { "Camera", "MenuCamStopSpin", "1", "", "", 0, "" },
    { "Camera", "MenuCamKeep", "0", "", "", 0, "" },
    { "Camera", "EngineRoofBoost", "0.6", "", "", 0, "" },
    { "Camera", "EngineWindowBoost", "0.25", "", "", 0, "" },

    // [Cars]
    { "Cars", "MaxCars", "15", "", "", 0, "" },

    // [Traffic]
    { "Traffic", "RandomModels", "1", "", "", 0, "" },
    { "Traffic", "Models", "", "", "", 0, "" },
    { "Traffic", "TrackOnly", "EAS4", "", "", 0, "" },
    { "Traffic", "Porsches", "2", "", "", 0, "" },
    { "Traffic", "Colours", "F2F2F0:18, 151515:17, B8BCC0:17, 75787C:12, 45484C:6, 9E1B1B:9, 2B4A80:7, 162444:5, "
                            "1E4D2B:4, C9B58C:2, 5A3E2B:1, D8B620:1", "", "", 0, "" },
    { "Traffic", "ColourRandom", "10", "", "", 0, "" },
    { "Traffic", "Light", "2", "", "", 0, "" },
    { "Traffic", "Medium", "5", "", "", 0, "" },
    { "Traffic", "Heavy", "12", "", "", 0, "" },
    { "Traffic", "Active", "6", "", "", 0, "" },
    { "Traffic", "Overtake", "0", "", "", 0, "" },
    { "Traffic", "FollowGap", "6", "", "", 0, "" },
    { "Traffic", "FollowTime", "10", "", "", 0, "" },

    // [Particles]
    { "Particles", "SoftDistance", "0.2", "0", "5", 0, "" },
    { "Particles", "TrackLight", "1.0", "0.0", "1.0", 0, "" },
    { "Particles", "FineMix", "1", "0", "1", 0, "" },
    { "Particles", "HalfRes", "1", "0", "1", 0, "" },
    // [Leaves]
    { "Leaves", "Enable", "1", "0", "1", 0, "" },
    { "Leaves", "Density", "1.0", "0", "3", 0, "" },
    { "Leaves", "Size", "1.0", "0.3", "3", 0, "" },
    { "Leaves", "Distance", "90", "20", "200", 0, "" },
    { "Leaves", "Swirl", "1.0", "0", "3", 0, "" },
    // [Grass]
    { "Grass", "Enable", "1", "0", "1", 0, "" },
    { "Grass", "Amount", "1.0", "0", "3", 0, "" },
    { "Grass", "Size", "1.0", "0.3", "3", 0, "" },
    { "Grass", "Dust", "1.0", "0", "3", 0, "" },
    { "Grass", "Stay", "8", "1", "60", 0, "" },
    // [Crash]
    { "Crash", "Enable", "1", "0", "1", 0, "" },
    { "Crash", "Amount", "1.0", "0", "3", 0, "" },
    { "Crash", "Size", "1.0", "0.3", "3", 0, "" },
    { "Crash", "Stay", "15", "1", "120", 0, "" },
    // [Damage]
    { "Damage", "ExhaustSmoke", "1", "", "", 0, "" },
    { "Damage", "ExhaustSmokeStart", "15", "", "", 0, "" },
    { "Damage", "ExhaustSmokeFull", "100", "", "", 0, "" },
    { "Damage", "ExhaustSmokeMin", "0.7", "", "", 0, "" },
    { "Damage", "ExhaustSmokeMax", "2.0", "", "", 0, "" },
    { "Damage", "ExhaustBack", "0.9", "", "", 0, "" },
    { "Damage", "ExhaustSide", "0.62", "", "", 0, "" },
    { "Damage", "ExhaustHeight", "-0.05", "", "", 0, "" },
    { "Damage", "ExhaustIdle", "0.12", "", "", 0, "" },
    { "Damage", "ExhaustRain", "0.1", "", "", 0, "" },
    { "Damage", "ExhaustSnow", "0.25", "", "", 0, "" },
    { "Damage", "ExhaustPipes", "2", "", "", 0, "" },
    { "Damage", "ExhaustSpeed", "1.0", "", "", 0, "" },
    { "Damage", "ExhaustRise", "0.3", "", "", 0, "" },
    { "Damage", "ExhaustLifetime", "1.5", "", "", 0, "" },
    { "Damage", "ExhaustStartSize", "0.08", "", "", 0, "" },
    { "Damage", "ExhaustEndSize", "0.3", "", "", 0, "" },
    // [TireSmoke]
    { "TireSmoke", "Enabled", "1", "", "", 0, "" },
    { "TireSmoke", "Cockpit", "1", "", "", 0, "" },
    { "TireSmoke", "Rate", "20", "1", "120", 0, "" },
    { "TireSmoke", "MaxParticles", "250", "8", "600", 0, "" },
    { "TireSmoke", "Lifetime", "4", "0.5", "20", 0, "" },
    { "TireSmoke", "LifetimeDense", "8", "0.5", "20", 0, "" },
    { "TireSmoke", "FullPower", "30", "1", "500", 0, "" },
    { "TireSmoke", "HeatTime", "1.3", "0.1", "30", 0, "" },
    { "TireSmoke", "CoolTime", "6", "0.2", "60", 0, "" },
    { "TireSmoke", "SmokeTemp", "165", "30", "400", 0, "" },
    { "TireSmoke", "FullTemp", "240", "35", "450", 0, "" },
    { "TireSmoke", "StartSize", "0.3", "0.05", "10", 0, "" },
    { "TireSmoke", "EndSize", "3", "0.05", "20", 0, "" },
    { "TireSmoke", "Opacity", "0.15", "0", "1", 0, "" },
    { "TireSmoke", "Colour", "E0E0E0", "", "", 0, "" },
    { "TireSmoke", "NearDistance", "4", "0", "20", 0, "" },
    { "TireSmoke", "NearLife", "0.5", "0.05", "10", 0, "" },
    { "TireSmoke", "Height", "0.15", "-0.5", "1.5", 0, "" },
    { "TireSmoke", "TireWidth", "0.25", "0", "1", 0, "" },
    { "TireSmoke", "Wake", "0.2", "0", "1", 0, "" },
    { "TireSmoke", "DragTime", "0.35", "0.05", "10", 0, "" },
    { "TireSmoke", "Rise", "0.6", "-2", "5", 0, "" },
    { "TireSmoke", "RiseTime", "2", "0.1", "30", 0, "" },
    { "TireSmoke", "Turbulence", "0.4", "0", "5", 0, "" },
    { "TireSmoke", "RiseDelay", "0.8", "0", "10", 0, "" },
    { "TireSmoke", "RampTime", "2", "0", "10", 0, "" },
    { "TireSmoke", "Throw", "0.25", "0", "1", 0, "" },
    { "TireSmoke", "Wrap", "0.35", "0", "1", 0, "" },
    { "TireSmoke", "WindSpeed", "0", "0", "30", 0, "" },
    { "TireSmoke", "WindDirection", "35", "-360", "360", 0, "" },
    { "TireSmoke", "Log", "0", "", "", 0, "" },

    // [Hdr]
    { "Hdr", "Enabled", "0", "0", "1", 0, "" },
    { "Hdr", "PaperWhite", "200", "80", "500", 0, "" },
    { "Hdr", "Peak", "0", "0", "10000", 0, "" },
    { "Hdr", "Highlights", "1", "0", "4", 0, "" },

    // [Debug]
    { "Debug", "Measure", "0", "", "", 0, "" },
    { "Debug", "TrafficMeasure", "0", "", "", 0, "" },
    { "Debug", "StateLog", "0", "", "", 0, "" },
    { "Debug", "TrackDiag", "0", "", "", 0, "" },
    { "Debug", "TrackDiagKey", "G", "", "", 0, "" },
    { "Debug", "SmokeInfoKey", "", "", "", 0, "" },
    { "Debug", "FrameLogKey", "", "", "", 0, "" },
    { "Debug", "FrameLogSeconds", "0", "0", "3600", 0, "" },
    { "Debug", "FrameLogProfile", "0", "", "", 0, "" },
    { "Debug", "StateCache", "1", "0", "2", 0, "" },
    { "Debug", "KeepTextures", "1", "0", "1", 0, "" },
    { "Debug", "ShareVertices", "1", "0", "1", 0, "" },
    { "Debug", "ConstantRing", "1", "0", "1", 0, "" },
    { "Debug", "ClipDiag", "0", "", "", 0, "" },
    { "Debug", "LampStreakTest", "0", "", "", 0, "" },
    { "Debug", "ForceCops", "0", "", "", 0, "" },

    // [AmbientOcclusion]
    { "AmbientOcclusion", "FadeDepth", "", "", "", kLfspLegacy, "" },
    { "AmbientOcclusion", "FadeFarPlane", "1000", "10.0", "100000.0", kLfspLegacy, "" },
    { "AmbientOcclusion", "SampleQuality", "2", "0", "6", kLfspLegacy, "" },

    // [Coverage]
    { "Coverage", "Delay", "15", "", "", kLfspOptional, "" },
    { "Coverage", "Enabled", "0", "", "", kLfspOptional, "" },
    { "Coverage", "List", "lfsp_coverage.txt", "", "", kLfspOptional, "" },
    { "Coverage", "Output", "lfsp_coverage.log", "", "", kLfspOptional, "" },

    // [SimTrace]
    { "SimTrace", "Car", "0", "", "", kLfspOptional, "" },
    { "SimTrace", "DumpSeconds", "10", "", "", kLfspOptional, "" },
    { "SimTrace", "Enabled", "0", "", "", kLfspOptional, "" },
    { "SimTrace", "Fields", "0x134,0x138,0x13C,0x144", "", "", kLfspOptional, "" },
};

inline const LfspDefault * LfspFindDefault(const char * section, const char * key)
{
    if (!section || !key)
    {
        return nullptr;
    }
    for (const LfspDefault & d : kLfspDefaults)
    {
        if (_stricmp(d.section, section) == 0 && _stricmp(d.key, key) == 0)
        {
            return &d;
        }
    }
    return nullptr;
}

// Built-in value of a key; fallback only if it is not (yet) in the table.
// Derived values (kLfspDerived) keep the value of the read site.
inline const char * LfspDefaultText(const char * section, const char * key, const char * fallback)
{
    const LfspDefault * d = LfspFindDefault(section, key);
    return d && !(d->flags & kLfspDerived) ? d->value : fallback;
}

inline int LfspDefaultInt(const char * section, const char * key, int fallback)
{
    const LfspDefault * d = LfspFindDefault(section, key);
    return d && !(d->flags & kLfspDerived) ? std::atoi(d->value) : fallback;
}

inline float LfspDefaultFloat(const char * section, const char * key, float fallback)
{
    const LfspDefault * d = LfspFindDefault(section, key);
    return d && !(d->flags & kLfspDerived) ? static_cast<float>(std::atof(d->value)) : fallback;
}

// Is the text a number outside min/max? (Not numbers and keys without a range: no)
inline bool LfspOutOfRange(const LfspDefault * d, const char * text)
{
    if (!d || !text || !d->min[0] || !d->max[0])
    {
        return false;
    }
    char * end = nullptr;
    const double v = std::strtod(text, &end);
    if (end == text)
    {
        return false;
    }
    while (*end == ' ' || *end == '\t')
    {
        ++end;
    }
    return *end == 0 && (v < std::atof(d->min) - 1e-6 || v > std::atof(d->max) + 1e-6);
}
