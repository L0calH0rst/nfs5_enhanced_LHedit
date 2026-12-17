// driver_config.cpp – Settings: [Dx11] of nfs5_enhanced.ini and the dx11z keys of lfsp.ini, reload while running.
// Part of the Driver class (driver.h); shared helpers are in driver_internal.h.

#include "driver_internal.h"

namespace dx11z
{
    void Driver::LoadConfig()
    {
        if (m_ConfigLoaded)
            return;

        m_ConfigLoaded = true;

        char path[MAX_PATH] = {};
        ::GetModuleFileNameA( nullptr, path, MAX_PATH );

        std::string ini = path;
        const std::size_t slash = ini.find_last_of( "\\/" );
        ini = (slash != std::string::npos ? ini.substr( 0, slash + 1 ) : std::string()) + "nfs5_enhanced.ini";

        m_ConfigScale = static_cast<int>(::GetPrivateProfileIntA( "Dx11", "ResolutionScale", 0, ini.c_str() ));
        m_ConfigSamples = static_cast<int>(::GetPrivateProfileIntA( "Dx11", "Antialiasing", 4, ini.c_str() ));
        m_ConfigAnisotropy = static_cast<int>(::GetPrivateProfileIntA( "Dx11", "Anisotropy", 0, ini.c_str() ));
        m_ConfigWindowMode = std::clamp( static_cast<int>(::GetPrivateProfileIntA( "Dx11", "WindowMode", 0, ini.c_str() )), 0, 2 );
        m_ConfigWindowWidth = static_cast<int>(::GetPrivateProfileIntA( "Dx11", "WindowWidth", 0, ini.c_str() ));
        m_ConfigWindowHeight = static_cast<int>(::GetPrivateProfileIntA( "Dx11", "WindowHeight", 0, ini.c_str() ));
        m_ConfigVsync = ReadIniBool( "VSync", true, ini );
        m_ConfigMinimize = ReadIniBool( "MinimizeOnFocusLoss", true, ini );
        m_ConfigFogEnabled = ReadIniBool( "FogEnabled", true, ini );
        m_ConfigMovie = ReadIniBool( "MovieFilter", true, ini );
        m_ConfigMovieFill = ReadIniBool( "MovieFill", true, ini );
        m_MovieSharpness = static_cast<float>(std::clamp( static_cast<int>(::GetPrivateProfileIntA( "Dx11", "MovieSharpness", 33, ini.c_str() )), 0, 100 )) / 100.0f;
        m_TraceLines = static_cast<int>(::GetPrivateProfileIntA( "Dx11", "Trace", 0, ini.c_str() ));
        const int alpha_edge_mode = static_cast<int>(::GetPrivateProfileIntA( "Dx11", "AlphaEdgeFix", 0, ini.c_str() ));
        m_ConfigAlphaEdgeFix = alpha_edge_mode != 0 && alpha_edge_mode != 3; // 1 and 2: the two pass fix
        m_ConfigAlphaToCoverage = alpha_edge_mode == 3; // 3: alpha to coverage, one pass
        m_ConfigAlphaEdgeRef = std::clamp( static_cast<int>(::GetPrivateProfileIntA( "Dx11", "AlphaEdgeRef", 128, ini.c_str() )), 1, 255 );
        {
            char mip_scale[32] = {};
            ::GetPrivateProfileStringA( "Dx11", "AlphaMipScale", "0", mip_scale, sizeof( mip_scale ), ini.c_str() );
            m_ConfigAlphaMipScale = std::clamp( static_cast<float>(std::atof( mip_scale )), 0.0f, 2.0f );
        }
        m_ConfigForceTwoSided = ::GetPrivateProfileIntA( "Dx11", "ForceTwoSided", 0, ini.c_str() ) != 0;

        Log( "Config ResolutionScale %d Antialiasing %d Anisotropy %d WindowMode %d Window %dx%d", m_ConfigScale, m_ConfigSamples, m_ConfigAnisotropy,
            m_ConfigWindowMode, m_ConfigWindowWidth, m_ConfigWindowHeight );
        Log( "Config VSync %d MinimizeOnFocusLoss %d FogEnabled %d", m_ConfigVsync ? 1 : 0, m_ConfigMinimize ? 1 : 0, m_ConfigFogEnabled ? 1 : 0 );

        m_ConfigTestNoMips = ::GetPrivateProfileIntA( "Dx11", "TestNoMips", 0, ini.c_str() ) != 0;
        m_ConfigTestVertexAlpha = ::GetPrivateProfileIntA( "Dx11", "TestVertexAlpha", 0, ini.c_str() ) != 0;
        m_ConfigTestNoZBias = ::GetPrivateProfileIntA( "Dx11", "TestNoZBias", 0, ini.c_str() ) != 0;
        m_ConfigTestDraw = static_cast<int>(::GetPrivateProfileIntA( "Dx11", "TestDraw", 0, ini.c_str() ));
        Log( "Config TestNoZBias %d TestDraw %d", m_ConfigTestNoZBias ? 1 : 0, m_ConfigTestDraw );
        m_ConfigMenuSpriteMeasure = ::GetPrivateProfileIntA( "Dx11", "MenuSpriteMeasure", 0, ini.c_str() ) != 0;
        if (m_ConfigMenuSpriteMeasure)
            Log( "Config MenuSpriteMeasure 1" );
        m_ConfigMenuFlipFix = ::GetPrivateProfileIntA( "Dx11", "MenuFlipFix", 1, ini.c_str() ) != 0;
        Log( "Config MenuFlipFix %d", m_ConfigMenuFlipFix ? 1 : 0 );
        {
            char value[32] = {};
            ::GetPrivateProfileStringA( "Dx11", "CarDepthBias", "2", value, sizeof( value ), ini.c_str() );
            m_ConfigCarDepthBias = std::clamp( static_cast<float>(std::atof( value )), 0.0f, 100.0f );
            ::GetPrivateProfileStringA( "Dx11", "DepthBiasCap", "0", value, sizeof( value ), ini.c_str() );
            m_ConfigDepthBiasCap = std::clamp( static_cast<float>(std::atof( value )), 0.0f, 0.1f );
            Log( "Config CarDepthBias %.2f m, DepthBiasCap %.4f", m_ConfigCarDepthBias, m_ConfigDepthBiasCap );
            m_ConfigCarGlassLast = ::GetPrivateProfileIntA( "Dx11", "CarGlassLast", 1, ini.c_str() ) != 0;
            Log( "Config CarGlassLast %d (B42)", m_ConfigCarGlassLast ? 1 : 0 );
            m_ConfigDepthBiasMeasure = ::GetPrivateProfileIntA( "Dx11", "DepthBiasMeasure", 0, ini.c_str() ) != 0;
            if (m_ConfigDepthBiasMeasure)
                Log( "Config DepthBiasMeasure 1" );
            m_ConfigLampGlowMeasure = ::GetPrivateProfileIntA( "Dx11", "LampGlowMeasure", 0, ini.c_str() ) != 0;
            if (m_ConfigLampGlowMeasure)
                Log( "Config LampGlowMeasure 1 (B41a)" );
        }
        m_ConfigSkyEdgeFill = std::clamp( static_cast<int>(::GetPrivateProfileIntA( "Dx11", "SkyEdgeFill", 1, ini.c_str() )), 0, 1 );
        m_ConfigSkyEdgeBlend = static_cast<float>(std::clamp( static_cast<int>(::GetPrivateProfileIntA( "Dx11", "SkyEdgeBlend", 12, ini.c_str() )), 0, 64 ));
        Log( "Config SkyEdgeFill %d SkyEdgeBlend %.0f", m_ConfigSkyEdgeFill, m_ConfigSkyEdgeBlend );
        Log( "Config AlphaMipScale %.2f TestNoMips %d TestVertexAlpha %d", m_ConfigAlphaMipScale, m_ConfigTestNoMips ? 1 : 0,
            m_ConfigTestVertexAlpha ? 1 : 0 );
        Log( "Config AlphaEdgeFix %d AlphaEdgeRef %d ForceTwoSided %d", m_ConfigAlphaToCoverage ? 3 : (m_ConfigAlphaEdgeFix ? 1 : 0), m_ConfigAlphaEdgeRef,
            m_ConfigForceTwoSided ? 1 : 0 );

        ReadLfspConfig( false );
    }

    // Everything dx11z takes from lfsp.ini. Also run again by ReloadLfspConfig (with reload = true): then no hooks are
    // installed.
    void Driver::ReadLfspConfig( bool reload )
    {
        char path[MAX_PATH] = {};
        ::GetModuleFileNameA( nullptr, path, MAX_PATH );
        std::string ini = path;
        const std::size_t slash = ini.find_last_of( "\\/" );
        ini = (slash != std::string::npos ? ini.substr( 0, slash + 1 ) : std::string()) + "nfs5_enhanced.ini";

        // The light switches belong to the LFSP mod: '[Lights]' in lfsp.ini next to the game (doc/LICHT.md 8.2a).
        // A key missing there is still read from '[Dx11]' of nfs5_enhanced.ini (installs before 9.11b).
        // lfsp.ini next to lfsp.asi, the file the plugin itself reads (the ASI loader may load it from scripts\ or
        // plugins\); without the plugin the one next to the game.
        std::string lights_ini = (slash != std::string::npos ? std::string( path, slash + 1 ) : std::string()) + "lfsp.ini";
        if (HMODULE lfsp = ::GetModuleHandleA( "lfsp.asi" ))
        {
            char asi[MAX_PATH] = {};
            const DWORD n = ::GetModuleFileNameA( lfsp, asi, MAX_PATH );
            std::string folder( asi, n );
            const std::size_t cut = folder.find_last_of( "\\/" );
            if (n > 0 && cut != std::string::npos)
                lights_ini = folder.substr( 0, cut + 1 ) + "lfsp.ini";
        }
        m_LfspIni = lights_ini;
        // Startup report (LFSP C3): every key missing from lfsp.ini goes into dx11z.log once, with the built-in value used.
        static std::set<std::string> reported;
        static int missing = 0;
        const auto report_missing = [&]( const char * section, const char * key, const char * fallback )
        {
            const LfspDefault * d = LfspFindDefault( section, key );
            if (d != nullptr && (d->flags & (kLfspLegacy | kLfspOptional)) != 0)
                return;
            if (reported.insert( std::string( section ) + "]" + key ).second)
            {
                ++missing;
                Log( "Config lfsp.ini: [%s] %s missing, built-in value '%s'", section, key, fallback );
            }
        };
        const auto has_key = [&]( const char * section, const char * key )
        {
            char probe[4] = {};
            ::GetPrivateProfileStringA( section, key, "\x01", probe, sizeof( probe ), m_LfspIni.c_str() );
            return probe[0] != '\x01';
        };
        // Built-in values from the shared table lfsp/lfsp_defaults.h (the value at the call only for keys not in it); a
        // number outside the range of the table is reported once.
        const auto check_range = [&]( const char * section, const char * key )
        {
            const LfspDefault * d = LfspFindDefault( section, key );
            if (d == nullptr || d->min[0] == 0)
                return;
            char text[64] = {};
            ::GetPrivateProfileStringA( section, key, "", text, sizeof( text ), m_LfspIni.c_str() );
            if (LfspOutOfRange( d, text ) && reported.insert( std::string( "range:" ) + section + "]" + key ).second)
                Log( "Config lfsp.ini: [%s] %s = %s outside %s to %s, clamped", section, key, text, d->min, d->max );
        };
        const auto ini_string = [&]( const char * section, const char * key, const char * fallback, char * out, DWORD size, const char * file )
        {
            fallback = LfspDefaultText( section, key, fallback );
            if (!has_key( section, key ))
                report_missing( section, key, fallback );
            else
                check_range( section, key );
            return ::GetPrivateProfileStringA( section, key, fallback, out, size, file );
        };
        const auto ini_int = [&]( const char * section, const char * key, int fallback, const char * file )
        {
            fallback = LfspDefaultInt( section, key, fallback );
            if (!has_key( section, key ))
            {
                char text[16] = {};
                std::snprintf( text, sizeof( text ), "%d", fallback );
                report_missing( section, key, text );
            }
            else
                check_range( section, key );
            return ::GetPrivateProfileIntA( section, key, fallback, file );
        };
        if (!reload)
            Log( "Config lfsp.ini: %s", lights_ini.c_str() );
        const auto light_value = [&]( const char * key, const char * fallback ) -> std::string
        {
            fallback = LfspDefaultText( "Lights", key, fallback );
            char value[MAX_PATH] = {};
            ::GetPrivateProfileStringA( "Lights", key, "\x01", value, sizeof( value ), lights_ini.c_str() );
            if (value[0] == '\x01')
            {
                ::GetPrivateProfileStringA( "Dx11", key, "\x01", value, sizeof( value ), ini.c_str() );
                if (value[0] == '\x01')
                {
                    report_missing( "Lights", key, fallback );
                    std::snprintf( value, sizeof( value ), "%s", fallback );
                }
            }
            else
                check_range( "Lights", key );
            std::string text = value;
            while (!text.empty() && (text.back() == ' ' || text.back() == '\t'))
                text.pop_back();
            return text;
        };

        m_ConfigNightEdgeLight = ini_int( "Weather", "NightEdgeLight", 1, lights_ini.c_str() ) != 0;
        Log( "Config NightEdgeLight %d", m_ConfigNightEdgeLight ? 1 : 0 );
        // Wet surfaces darker (16.2a): '[Wet]' of lfsp.ini; the wetness comes from LFSP (LfspWeatherState).
        {
            char value[32] = {};
            ini_string( "Wet", "WetDarken", "0.65", value, sizeof( value ), lights_ini.c_str() );
            m_ConfigWetDarken = std::clamp( static_cast<float>(std::atof( value )), 0.2f, 1.0f );
            ini_string( "Wet", "WetDarkenRough", "0.75", value, sizeof( value ), lights_ini.c_str() );
            m_ConfigWetDarkenRough = std::clamp( static_cast<float>(std::atof( value )), 0.2f, 1.0f );
            ini_string( "Wet", "WetRoofDry", "1", value, sizeof( value ), lights_ini.c_str() );
            m_ConfigWetRoofDry = std::clamp( static_cast<float>(std::atof( value )), 0.0f, 1.0f );
            m_ConfigWetDebug = std::clamp( static_cast<int>(ini_int( "Wet", "WetDebug", 0, lights_ini.c_str() )), 0, 2 );
            m_ConfigWetHook = ini_int( "Wet", "Enabled", 1, lights_ini.c_str() ) != 0 &&
                (m_ConfigWetDarken < 0.999f || m_ConfigWetDarkenRough < 0.999f || m_ConfigWetDebug > 0);
            Log( "Wet surfaces (16.2a): %s, darken road %.2f, rough %.2f, roof keeps dry %.2f, test view %d", m_ConfigWetHook ? "on" : "off",
                m_ConfigWetDarken, m_ConfigWetDarkenRough, m_ConfigWetRoofDry, m_ConfigWetDebug );
        }
        {
            char snow[32] = {};
            ini_string( "Weather", "SnowWhite", "0.25", snow, sizeof( snow ), lights_ini.c_str() );
            m_ConfigSnowWhite = ini_int( "Weather", "Enabled", 1, lights_ini.c_str() ) != 0 && std::atof( snow ) > 0.0;
            char cells[32] = {};
            ini_string( "Weather", "CarDropCells", "100", cells, sizeof( cells ), lights_ini.c_str() );
            m_ConfigCarDropCells = std::clamp( static_cast<float>(std::atof( cells )), 4.0f, 400.0f );
            char flow[32] = {};
            ini_string( "Weather", "CarDropFlow", "0.005", flow, sizeof( flow ), lights_ini.c_str() );
            m_ConfigCarDropFlow = std::clamp( static_cast<float>(std::atof( flow )), 0.0f, 0.1f );
            char shine[32] = {};
            ini_string( "Weather", "CarDropShine", "1.6", shine, sizeof( shine ), lights_ini.c_str() );
            m_ConfigCarDropShine = std::clamp( static_cast<float>(std::atof( shine )), 0.0f, 5.0f );
            // Paket B (15.3q): 'CarDropMinPixels' (15.3k) is gone, the beads keep their real size (15.3m).
            char edge[32] = {};
            ini_string( "Weather", "CarDropEdge", "1", edge, sizeof( edge ), lights_ini.c_str() );
            m_ConfigCarDropEdge = std::clamp( static_cast<float>(std::atof( edge )), 0.0f, 3.0f );
            char film[32] = {};
            ini_string( "Weather", "CarDropFilm", "0.5", film, sizeof( film ), lights_ini.c_str() );
            m_ConfigCarDropFilm = std::clamp( static_cast<float>(std::atof( film )), 0.0f, 2.0f );
            m_ConfigCarDropGlass = ini_int( "Weather", "CarDropGlass", 1, lights_ini.c_str() ) != 0;
            char far_drops[32] = {};
            ini_string( "Weather", "CarDropFar", "1", far_drops, sizeof( far_drops ), lights_ini.c_str() );
            m_ConfigCarDropFar = std::clamp( static_cast<float>(std::atof( far_drops )), 0.0f, 3.0f );
            char glints[32] = {};
            ini_string( "Weather", "CarDropGlints", "1", glints, sizeof( glints ), lights_ini.c_str() );
            m_ConfigCarDropGlints = std::clamp( static_cast<float>(std::atof( glints )), 0.0f, 3.0f );
            // Paket B2 (15.3s): beads on paint, contrast, far specks, a less even grid, beads in the cockpit.
            {
                char value[32] = {};
                ini_string( "Weather", "CarDropPaintShine", "0.4", value, sizeof( value ), lights_ini.c_str() );
                m_ConfigCarDropPaintShine = std::clamp( static_cast<float>(std::atof( value )), 0.0f, 2.0f );
                ini_string( "Weather", "CarDropContrast", "1", value, sizeof( value ), lights_ini.c_str() );
                m_ConfigCarDropContrast = std::clamp( static_cast<float>(std::atof( value )), 0.0f, 2.0f );
                ini_string( "Weather", "CarDropSpecks", "1", value, sizeof( value ), lights_ini.c_str() );
                m_ConfigCarDropSpecks = std::clamp( static_cast<float>(std::atof( value )), 0.0f, 3.0f );
                ini_string( "Weather", "CarDropRandom", "1", value, sizeof( value ), lights_ini.c_str() );
                m_ConfigCarDropRandom = std::clamp( static_cast<float>(std::atof( value )), 0.0f, 1.5f );
                m_ConfigCarDropCockpit = ini_int( "Weather", "CarDropCockpit", 1, lights_ini.c_str() ) != 0 ? 1 : 0;
                Log( "Car drops (Paket B2): paint shine %.2f, contrast %.2f, specks %.2f, random %.2f, cockpit %d",
                    m_ConfigCarDropPaintShine, m_ConfigCarDropContrast, m_ConfigCarDropSpecks, m_ConfigCarDropRandom,
                    m_ConfigCarDropCockpit );
            }
            {
                char value[32] = {};
                m_ConfigPrecip = ini_int( "Weather", "Precip", 1, lights_ini.c_str() );
                ini_string( "Weather", "PrecipRain", "7000", value, sizeof( value ), lights_ini.c_str() );
                m_ConfigPrecipRain = std::clamp( static_cast<float>(std::atof( value )), 0.0f, 60000.0f );
                ini_string( "Weather", "PrecipSnow", "5000", value, sizeof( value ), lights_ini.c_str() );
                m_ConfigPrecipSnow = std::clamp( static_cast<float>(std::atof( value )), 0.0f, 60000.0f );
                ini_string( "Weather", "PrecipBright", "0.9", value, sizeof( value ), lights_ini.c_str() );
                m_ConfigPrecipBright = std::clamp( static_cast<float>(std::atof( value )), 0.0f, 4.0f );
                // Soft rain streaks (16.4e).
                ini_string( "Weather", "PrecipOpacity", "0.35", value, sizeof( value ), lights_ini.c_str() );
                m_ConfigPrecipOpacity = std::clamp( static_cast<float>(std::atof( value )), 0.0f, 1.0f );
                ini_string( "Weather", "PrecipNearBlur", "4", value, sizeof( value ), lights_ini.c_str() );
                m_ConfigPrecipNearBlur = std::clamp( static_cast<float>(std::atof( value )), 0.0f, 20.0f );
                ini_string( "Weather", "PrecipFocus", "1.5", value, sizeof( value ), lights_ini.c_str() );
                m_ConfigPrecipFocus = std::clamp( static_cast<float>(std::atof( value )), 0.3f, 10.0f );
                ini_string( "Weather", "PrecipFarBlur", "1", value, sizeof( value ), lights_ini.c_str() );
                m_ConfigPrecipFarBlur = std::clamp( static_cast<float>(std::atof( value )), 0.0f, 10.0f );
                ini_string( "Weather", "PrecipFarFade", "0.5", value, sizeof( value ), lights_ini.c_str() );
                m_ConfigPrecipFarFade = std::clamp( static_cast<float>(std::atof( value )), 0.0f, 1.0f );
                m_ConfigPrecipRefract = ini_int( "Weather", "PrecipRefract", 1, lights_ini.c_str() );
                ini_string( "Weather", "PrecipRefractLift", "0.5", value, sizeof( value ), lights_ini.c_str() );
                m_ConfigPrecipRefractLift = std::clamp( static_cast<float>(std::atof( value )), 0.0f, 2.0f );
                ini_string( "Weather", "PrecipRefractLight", "0.25", value, sizeof( value ), lights_ini.c_str() );
                m_ConfigPrecipRefractLight = std::clamp( static_cast<float>(std::atof( value )), 0.0f, 1.0f );
                // Rain in the light of the cars (16.4f).
                ini_string( "Weather", "PrecipHeadlights", "1", value, sizeof( value ), lights_ini.c_str() );
                m_ConfigPrecipHeadlights = std::clamp( static_cast<float>(std::atof( value )), 0.0f, 5.0f );
                ini_string( "Weather", "PrecipHeadForward", "3", value, sizeof( value ), lights_ini.c_str() );
                m_ConfigPrecipHeadForward = std::clamp( static_cast<float>(std::atof( value )), 0.0f, 10.0f );
                ini_string( "Weather", "PrecipTailLights", "0.5", value, sizeof( value ), lights_ini.c_str() );
                m_ConfigPrecipTailLights = std::clamp( static_cast<float>(std::atof( value )), 0.0f, 3.0f );
                ini_string( "Weather", "PrecipNightMin", "0.06", value, sizeof( value ), lights_ini.c_str() );
                m_ConfigPrecipNightMin = std::clamp( static_cast<float>(std::atof( value )), 0.0f, 0.5f );
                m_ConfigPrecipCabin = std::clamp( static_cast<int>(ini_int( "Weather", "PrecipCabin", 1, lights_ini.c_str() )), 0, 2 );
                Log( "Precipitation (dx11z p2): %s, rain %.0f streaks, snow %.0f flakes, bright %.2f, cabin (B49) %d", m_ConfigPrecip > 0 ? "own" : "the game's",
                    m_ConfigPrecipRain, m_ConfigPrecipSnow, m_ConfigPrecipBright, m_ConfigPrecipCabin );
                Log( "Precipitation rain (16.4e): opacity %.2f, blur near %.1f px (focus %.2f m), far %.1f px, far fade %.2f, "
                    "refract %d (lift %.2f, light %.2f)", m_ConfigPrecipOpacity, m_ConfigPrecipNearBlur, m_ConfigPrecipFocus,
                    m_ConfigPrecipFarBlur, m_ConfigPrecipFarFade, m_ConfigPrecipRefract, m_ConfigPrecipRefractLift, m_ConfigPrecipRefractLight );
                Log( "Precipitation rain (16.4f): headlights %.2f, forward %.2f, tail lights %.2f, night least %.3f",
                    m_ConfigPrecipHeadlights, m_ConfigPrecipHeadForward, m_ConfigPrecipTailLights, m_ConfigPrecipNightMin );
            }
            // Cloud layers in front of the sky dome (16.8, Paket F).
            {
                char value[96] = {};
                // Up to 'count' numbers separated by commas; missing ones keep the value before.
                const auto read_list = [&]( const char * text, float * out, int count, float low, float high ) {
                    const char * at = text;
                    for (int i = 0; i < count && at != nullptr && *at != 0; ++i)
                    {
                        char * end = nullptr;
                        const double number = std::strtod( at, &end );
                        if (end == at)
                            break;
                        out[i] = std::clamp( static_cast<float>(number), low, high );
                        for (int j = i + 1; j < count; ++j)
                            out[j] = out[i];
                        at = std::strchr( end, ',' );
                        if (at != nullptr)
                            ++at;
                    }
                };
                m_ConfigClouds = std::clamp( static_cast<int>(ini_int( "Weather", "Clouds", 1, lights_ini.c_str() )), 0, 2 );
                ini_string( "Weather", "CloudCover", "0.15,0.8,0.75,0.95,0.97", value, sizeof( value ), lights_ini.c_str() );
                read_list( value, m_ConfigCloudCover, 5, 0.0f, 1.0f );
                ini_string( "Weather", "CloudShade", "1,0.62,0.85,0.45,0.38", value, sizeof( value ), lights_ini.c_str() );
                read_list( value, m_ConfigCloudShade, 5, 0.0f, 2.0f );
                ini_string( "Weather", "CloudColour", "D8DCE2", value, sizeof( value ), lights_ini.c_str() );
                m_ConfigCloudColour = static_cast<std::uint32_t>(std::strtoul( value, nullptr, 16 )) & 0xFFFFFFu;
                ini_string( "Weather", "CloudHeight", "600,1500,3000", value, sizeof( value ), lights_ini.c_str() );
                read_list( value, m_ConfigCloudHeight, 3, 0.0f, 20000.0f );
                ini_string( "Weather", "CloudSpeed", "1", value, sizeof( value ), lights_ini.c_str() );
                m_ConfigCloudSpeed = std::clamp( static_cast<float>(std::atof( value )), 0.0f, 10.0f );
                ini_string( "Weather", "CloudHorizon", "2", value, sizeof( value ), lights_ini.c_str() );
                m_ConfigCloudHorizon = std::clamp( static_cast<float>(std::atof( value )), -5.0f, 30.0f );
                m_ConfigCloudDebug = std::clamp( static_cast<int>(ini_int( "Weather", "CloudDebug", 0, lights_ini.c_str() )), 0, 2 );
                ini_string( "Weather", "CloudScud", "0,0.5,0.3,0.9,1", value, sizeof( value ), lights_ini.c_str() );
                read_list( value, m_ConfigCloudScud, 5, 0.0f, 1.0f );
                ini_string( "Weather", "CloudThickness", "0.35", value, sizeof( value ), lights_ini.c_str() );
                m_ConfigCloudThickness = std::clamp( static_cast<float>(std::atof( value )), 0.0f, 1.0f );
                ini_string( "Weather", "CloudSoftness", "1", value, sizeof( value ), lights_ini.c_str() );
                m_ConfigCloudSoftness = std::clamp( static_cast<float>(std::atof( value )), 0.0f, 3.0f );
                Log( "Clouds (16.8): %d, cover %.2f %.2f %.2f %.2f %.2f, shade %.2f %.2f %.2f %.2f %.2f, colour %06X, heights %.0f %.0f %.0f m, "
                    "speed %.2f, horizon %.1f deg, test view %d, scud %.2f %.2f %.2f %.2f %.2f, thickness %.2f, softness %.2f", m_ConfigClouds, m_ConfigCloudCover[0], m_ConfigCloudCover[1],
                    m_ConfigCloudCover[2], m_ConfigCloudCover[3], m_ConfigCloudCover[4], m_ConfigCloudShade[0], m_ConfigCloudShade[1],
                    m_ConfigCloudShade[2], m_ConfigCloudShade[3], m_ConfigCloudShade[4], m_ConfigCloudColour, m_ConfigCloudHeight[0],
                    m_ConfigCloudHeight[1], m_ConfigCloudHeight[2], m_ConfigCloudSpeed, m_ConfigCloudHorizon, m_ConfigCloudDebug,
                    m_ConfigCloudScud[0], m_ConfigCloudScud[1], m_ConfigCloudScud[2], m_ConfigCloudScud[3], m_ConfigCloudScud[4],
                    m_ConfigCloudThickness, m_ConfigCloudSoftness );
            }
            char snow_soft[32] = {};
            ini_string( "Weather", "CarSnowSoft", "1.0", snow_soft, sizeof( snow_soft ), lights_ini.c_str() );
            m_ConfigCarSnowSoft = std::clamp( static_cast<float>(std::atof( snow_soft )), 0.0f, 5.0f );
            char snow_bright[32] = {};
            ini_string( "Weather", "CarSnowBright", "0.5", snow_bright, sizeof( snow_bright ), lights_ini.c_str() );
            m_ConfigCarSnowBright = std::clamp( static_cast<float>(std::atof( snow_bright )), 0.0f, 2.0f );
            char snow_front[32] = {};
            ini_string( "Weather", "CarSnowFront", "0.8", snow_front, sizeof( snow_front ), lights_ini.c_str() );
            m_ConfigCarSnowFront = std::clamp( static_cast<float>(std::atof( snow_front )), 0.0f, 1.0f );
            Log( "Weather fx (dx11z weather w1: storm, lightning, snow white): SnowWhite %s, track draw hook %s", snow,
                m_ConfigSnowWhite ? "wanted" : "not needed" );
        }
        m_ConfigHeadlights = std::clamp( std::atoi( light_value( "Headlights", "1" ).c_str() ), 0, 2 );
        m_ConfigHeadlightsDay = std::clamp( std::atoi( light_value( "HeadlightsDay", "1" ).c_str() ), 0, 2 );
        m_ConfigDayStrength = std::clamp( static_cast<float>(std::atof( light_value( "HeadlightsDayStrength", "1.0" ).c_str() )), 0.0f, 4.0f );
        m_ConfigDayColour = static_cast<std::uint32_t>(std::strtoul( light_value( "HeadlightsDayColour", "808080" ).c_str(), nullptr, 16 )) & 0xFFFFFFu;
        m_ConfigDayRange = std::clamp( static_cast<float>(std::atof( light_value( "HeadlightsDayRange", "0.9" ).c_str() )), 0.25f, 4.0f );

        m_ConfigHeadMapFile = light_value( "HeadlightsMap", "drivers\\headlights_low.bmp" );
        if (!m_ConfigHeadMapFile.empty() && m_ConfigHeadMapFile.find( ':' ) == std::string::npos)
            m_ConfigHeadMapFile = (slash != std::string::npos ? std::string( path, slash + 1 ) : std::string()) + m_ConfigHeadMapFile;

        m_ConfigHighRange = std::clamp( static_cast<float>(std::atof( light_value( "HeadlightsHighRange", "1.5" ).c_str() )), 1.0f, 4.0f );
        m_ConfigHighWidth = std::clamp( static_cast<float>(std::atof( light_value( "HeadlightsHighWidth", "1.2" ).c_str() )), 0.25f, 2.0f );
        m_ConfigHighStrength = std::clamp( static_cast<float>(std::atof( light_value( "HeadlightsHighStrength", "1.5" ).c_str() )), 0.0f, 4.0f );
        // 'HeadlightsHighHeight' is the height reach on walls (1 = as low beam, 2 = twice as high); the shader takes the
        // inverse as factor on the vertical falloff
        m_ConfigHighHeight = 1.0f / std::clamp( static_cast<float>(std::atof( light_value( "HeadlightsHighHeight", "1.5" ).c_str() )), 0.5f, 10.0f );
        Log( "Config high beam: range %.2f width %.2f strength %.2f height %.2f", m_ConfigHighRange, m_ConfigHighWidth, m_ConfigHighStrength,
            m_ConfigHighHeight );

        m_ConfigTailGlow = std::clamp( std::atoi( light_value( "TailGlow", "1" ).c_str() ), 0, 1 );
        m_ConfigTailColour = static_cast<std::uint32_t>(std::strtoul( light_value( "TailGlowColour", "FF1A0A" ).c_str(), nullptr, 16 )) & 0xFFFFFFu;
        m_ConfigTailStrength = std::clamp( static_cast<float>(std::atof( light_value( "TailGlowStrength", "0" ).c_str() )), 0.0f, 4.0f );
        m_ConfigTailBrake = std::clamp( static_cast<float>(std::atof( light_value( "TailGlowBrake", "0.3" ).c_str() )), 0.0f, 4.0f );
        m_ConfigTailSignals = std::clamp( static_cast<float>(std::atof( light_value( "TailGlowSignals", "0.3" ).c_str() )), 0.0f, 4.0f );
        m_ConfigTailLights = std::clamp( static_cast<float>(std::atof( light_value( "TailGlowLights", "0.2" ).c_str() )), 0.0f, 4.0f );
        m_ConfigTailReverse = std::clamp( static_cast<float>(std::atof( light_value( "TailGlowReverse", "0.35" ).c_str() )), 0.0f, 4.0f );
        m_ConfigTailOffset = std::clamp( static_cast<float>(std::atof( light_value( "TailGlowOffset", "2.3" ).c_str() )), 0.0f, 10.0f );
        m_ConfigTailReach = std::clamp( static_cast<float>(std::atof( light_value( "TailGlowReach", "1.5" ).c_str() )), 0.1f, 20.0f );
        m_ConfigTailWidth = std::clamp( static_cast<float>(std::atof( light_value( "TailGlowWidth", "0.6" ).c_str() )), 0.0f, 3.0f );
        m_ConfigTailSpread = std::clamp( static_cast<float>(std::atof( light_value( "TailGlowSpread", "0.5" ).c_str() )), 0.05f, 5.0f );
        Log( "Config tail glow %d colour %06X strength %.2f lights %.2f brake %.2f signals %.2f reverse %.2f, offset %.2f reach %.2f "
            "width %.2f spread %.2f", m_ConfigTailGlow, m_ConfigTailColour, m_ConfigTailStrength, m_ConfigTailLights, m_ConfigTailBrake,
            m_ConfigTailSignals, m_ConfigTailReverse, m_ConfigTailOffset, m_ConfigTailReach, m_ConfigTailWidth, m_ConfigTailSpread );

        m_ConfigHeadlightsObjects = std::clamp( std::atoi( light_value( "HeadlightsObjects", "1" ).c_str() ), 0, 1 );
        Log( "Config HeadlightsObjects %d", m_ConfigHeadlightsObjects );

        // Water reflections, '[Water]' of lfsp.ini (doc/BUGS.md B15 §12).
        {
            const auto water_value = [&]( const char * key, const char * fallback ) -> std::string
            {
                char value[1024] = {};
                ini_string( "Water", key, fallback, value, sizeof( value ), lights_ini.c_str() );
                return value;
            };

            m_ConfigReflections = std::clamp( std::atoi( water_value( "Reflections", "1" ).c_str() ), 0, 1 );
            m_ConfigReflectionStrength = std::clamp( static_cast<float>(std::atof( water_value( "ReflectionStrength", "0.6" ).c_str() )), 0.0f, 1.0f );
            m_ConfigReflectionTint = static_cast<std::uint32_t>(std::strtoul( water_value( "ReflectionTint", "C8D2DC" ).c_str(), nullptr, 16 )) & 0xFFFFFFu;
            m_ConfigGuardBand = ini_int( "World", "GuardBand", 0, lights_ini.c_str() ) != 0;
            {
                char bias[32] = {};
                ini_string( "World", "SkidDepthBias", "0.003", bias, sizeof( bias ), lights_ini.c_str() );
                m_ConfigSkidBias = std::clamp( static_cast<float>(std::atof( bias )), 0.0f, 0.1f );
                ini_string( "World", "TextureLodBias", "0", bias, sizeof( bias ), lights_ini.c_str() );
                m_ConfigTextureLodBias = std::clamp( static_cast<float>(std::atof( bias )), -2.0f, 4.0f );
            }
            m_ConfigForceMips = ini_int( "World", "ForceMips", 0, lights_ini.c_str() ) != 0;
            m_ConfigReflectionDebug = std::clamp( static_cast<int>(ini_int( "Water", "ReflectionDebug", 0, lights_ini.c_str() )), 0, 4 );
            m_ConfigReflectionTwoSided = std::clamp( std::atoi( water_value( "ReflectionTwoSided", "1" ).c_str() ), 0, 1 );
            m_ConfigReflectionWaves = std::clamp( static_cast<float>(std::atof( water_value( "ReflectionWaves", "1" ).c_str() )), 0.0f, 20.0f );
            m_ConfigReflectionBlur = std::clamp( static_cast<float>(std::atof( water_value( "ReflectionBlur", "3" ).c_str() )), 0.0f, 20.0f );
            m_ConfigReflectionFresnel = std::clamp( static_cast<float>(std::atof( water_value( "ReflectionFresnel", "0.3" ).c_str() )), 0.0f, 1.0f );
            m_ConfigShoreFade = std::clamp( static_cast<float>(std::atof( water_value( "ShoreFade", "0.27" ).c_str() )), 0.0f, 0.9f );
            m_ConfigShoreWaterLight = std::clamp( static_cast<float>(std::atof( water_value( "ShoreWaterLight", "1" ).c_str() )), 0.0f, 1.0f );
            Log( "Config water: ShoreWaterLight %.2f", m_ConfigShoreWaterLight );
            m_ConfigWaterFarFade = std::clamp( static_cast<float>(std::atof( water_value( "FarFade", "0.3" ).c_str() )), 0.0f, 0.9f );
            m_ConfigWaterEvenColour = std::clamp( std::atoi( water_value( "WaterEvenColour", "2" ).c_str() ), 0, 2 );
            m_ConfigReflectionScale = std::clamp( static_cast<float>(std::atof( water_value( "ReflectionScale", "0.5" ).c_str() )), 0.25f, 1.0f );
            m_ConfigReflectionGrazing = std::clamp( static_cast<float>(std::atof( water_value( "ReflectionGrazing", "1" ).c_str() )), 0.0f, 1.0f );
            m_ConfigWaterEdgeFade = std::clamp( static_cast<float>(std::atof( water_value( "EdgeFade", "120" ).c_str() )), 0.0f, 200.0f );
            m_ConfigReflectionSky = std::clamp( std::atoi( water_value( "ReflectionSky", "1" ).c_str() ), 0, 1 );
            m_ConfigRemoveBaked = std::clamp( std::atoi( water_value( "RemoveBakedReflections", "1" ).c_str() ), 0, 1 );
            // Cheaper reflections (REFLEXION-WETTER.md 9.13d), each as before by default.
            m_ConfigReflectionSimpleShader = std::clamp( std::atoi( water_value( "ReflectionSimpleShader", "1" ).c_str() ), 0, 1 );
            m_ConfigReflectionMinSize = std::clamp( static_cast<float>(std::atof( water_value( "ReflectionMinSize", "20" ).c_str() )), 0.0f, 200.0f );
            m_ConfigReflectionMirrorView = std::clamp( std::atoi( water_value( "ReflectionMirrorView", "0" ).c_str() ), 0, 1 );
            m_ConfigReflectionSkyScale = std::atof( water_value( "ReflectionSkyScale", "0.5" ).c_str() ) < 0.75 ? 0.5f : 1.0f;
            m_ConfigReflectionLights = std::clamp( std::atoi( water_value( "ReflectionLights", "1" ).c_str() ), 0, 1 );
            m_ConfigReflectionLightBoost = std::clamp( static_cast<float>(std::atof( water_value( "ReflectionLightBoost", "3" ).c_str() )), 0.0f, 16.0f );
            m_ConfigReflectionLightStreak = std::clamp( static_cast<float>(std::atof( water_value( "ReflectionLightStreak", "6.5" ).c_str() )), 0.0f, 40.0f );
            // Waves fixed on the water, sun glint, strength at night (REFLEXION-WETTER.md 9.14b), off by default.
            m_ConfigReflectionWorldWaves = std::clamp( std::atoi( water_value( "ReflectionWorldWaves", "1" ).c_str() ), 0, 1 );
            m_ConfigReflectionWaveSlope = std::clamp( static_cast<float>(std::atof( water_value( "ReflectionWaveSlope", "0.053" ).c_str() )), 0.0f, 0.5f );
            m_ConfigReflectionSunGlint = std::clamp( static_cast<float>(std::atof( water_value( "ReflectionSunGlint", "3" ).c_str() )), 0.0f, 20.0f );
            m_ConfigReflectionWaveSize = std::clamp( static_cast<float>(std::atof( water_value( "ReflectionWaveSize", "7.09" ).c_str() )), 0.25f, 16.0f );
            m_ConfigReflectionWaveDirection = static_cast<float>(std::atof( water_value( "ReflectionWaveDirection", "108" ).c_str() ));
            m_ConfigReflectionWaveSpread = std::clamp( static_cast<float>(std::atof( water_value( "ReflectionWaveSpread", "2.55" ).c_str() )), 0.0f, 3.0f );
            m_ConfigReflectionWaveHeight = std::clamp( static_cast<float>(std::atof( water_value( "ReflectionWaveHeight", "0.72" ).c_str() )), 0.0f, 6.0f );
            {
                char strength[32] = {};
                std::snprintf( strength, sizeof( strength ), "%.3f", m_ConfigReflectionStrength );
                m_ConfigReflectionStrengthNight = std::clamp( static_cast<float>(std::atof( water_value( "ReflectionStrengthNight", strength ).c_str() )), 0.0f, 1.0f );
            }
            Log( "Config water: ReflectionWorldWaves %d, ReflectionWaveSize %.2f, ReflectionWaveDirection %.0f, ReflectionWaveSpread %.2f, ReflectionWaveHeight %.2f, ReflectionWaveSlope %.3f, ReflectionSunGlint %.2f, ReflectionStrengthNight %.2f",
                m_ConfigReflectionWorldWaves, m_ConfigReflectionWaveSize, m_ConfigReflectionWaveDirection, m_ConfigReflectionWaveSpread, m_ConfigReflectionWaveHeight,
                m_ConfigReflectionWaveSlope,
                m_ConfigReflectionSunGlint, m_ConfigReflectionStrengthNight );
            Log( "Config water: ReflectionLights %d, ReflectionLightBoost %.1f, ReflectionLightStreak %.1f", m_ConfigReflectionLights,
                m_ConfigReflectionLightBoost, m_ConfigReflectionLightStreak );
            Log( "Config water: ReflectionSimpleShader %d, ReflectionMinSize %.0f, ReflectionMirrorView %d, ReflectionSkyScale %.1f",
                m_ConfigReflectionSimpleShader, m_ConfigReflectionMinSize, m_ConfigReflectionMirrorView, m_ConfigReflectionSkyScale );

            const auto parse_hashes = [&]( const char * key, const char * fallback, std::vector<std::uint32_t> & out ) {
                out.clear();
                const std::string list = water_value( key, fallback );
                for (std::size_t at = 0; at < list.size();)
                {
                    const std::size_t end = std::min( list.find_first_of( ", ;", at ), list.size() );
                    if (end > at)
                        out.push_back( static_cast<std::uint32_t>(std::strtoul( list.substr( at, end - at ).c_str(), nullptr, 16 )) );
                    at = end + 1;
                }
                return list;
            };
            const std::string list = parse_hashes( "WaterTextures", "28A6F8AA", m_ConfigWaterTextures );
            const std::string shore = parse_hashes( "ShoreTextures", "63B3CF44,A1C11FBF", m_ConfigShoreTextures );
            Log( "Config water: ShoreTextures %s", shore.c_str() );
            // Only these textures are the game's baked reflections; other blended draws of list 1 (trees on rocks) stay.
            const std::string baked = parse_hashes( "BakedTextures", "41C66523,92CDBBAB", m_ConfigBakedTextures );
            const std::string skip = parse_hashes( "ReflectionSkip", "", m_ConfigReflectionSkip );
            const std::string far_water = parse_hashes( "FarWaterTextures", "28884AC8", m_ConfigFarWaterTextures );
            Log( "Config water: EdgeFade %.0f, ReflectionSkip %s, FarWaterTextures %s", m_ConfigWaterEdgeFade, skip.c_str(), far_water.c_str() );

            Log( "Config GuardBand %d", m_ConfigGuardBand ? 1 : 0 );
            Log( "Config water: Reflections %d strength %.2f tint %06X RemoveBakedReflections %d (%s), %zu water textures (%s)", m_ConfigReflections,
                m_ConfigReflectionStrength, m_ConfigReflectionTint, m_ConfigRemoveBaked, baked.c_str(), m_ConfigWaterTextures.size(), list.c_str() );
        }

        m_ConfigOpponents = std::clamp( std::atoi( light_value( "HeadlightsOpponents", "1" ).c_str() ), 0, 1 );
        m_ConfigOpponentsStrength = std::clamp( static_cast<float>(std::atof( light_value( "HeadlightsOpponentsStrength", "0.8" ).c_str() )), 0.0f, 4.0f );
        m_ConfigTrafficGlow = std::clamp( static_cast<float>(std::atof( light_value( "TrafficHeadlightGlow", "0.35" ).c_str() )), 0.0f, 4.0f );
        m_ConfigTrafficRange = std::clamp( static_cast<float>(std::atof( light_value( "TrafficHeadlightRange", "1.0" ).c_str() )), 0.1f, 2.0f );
        m_ConfigOpponentsRange = std::clamp( static_cast<float>(std::atof( light_value( "HeadlightsOpponentsRange", "1.5" ).c_str() )), 0.25f, 4.0f );
        m_ConfigCarLightRadius = std::clamp( static_cast<float>(std::atof( light_value( "CarLightRadius", "300" ).c_str() )), 50.0f, 1000.0f );
        m_ConfigCarLightFadeStart = std::clamp( static_cast<float>(std::atof( light_value( "CarLightFadeStart", "150" ).c_str() )), 0.0f, 1000.0f );
        m_ConfigMaxCarLights = std::clamp( std::atoi( light_value( "MaxCarLights", "16" ).c_str() ), 1, MAX_CAR_LIGHTS );
        m_ConfigCoverageMid = std::clamp( static_cast<float>(std::atof( light_value( "AlphaCoverageMid", "0.12" ).c_str() )), 0.0f, 1.0f );
        m_ConfigEarlyZ = std::clamp( std::atoi( light_value( "EarlyZ", "2" ).c_str() ), 0, 2 );
        m_ConfigLightCulling = std::clamp( std::atoi( light_value( "LightCulling", "1" ).c_str() ), 0, 1 );
        m_ConfigNightGradeBlended = std::clamp( std::atoi( light_value( "NightGradeBlended", "1" ).c_str() ), 0, 1 );
        Log( "Config lights from '%s' [Lights] (missing keys from [Dx11]): HeadlightsOpponents %d strength %.2f range %.2f, traffic range %.2f, "
            "CarLightRadius %.0f, fade from %.0f%s", lights_ini.c_str(), m_ConfigOpponents, m_ConfigOpponentsStrength, m_ConfigOpponentsRange,
            m_ConfigTrafficRange, m_ConfigCarLightRadius, m_ConfigCarLightFadeStart,
            m_ConfigCarLightFadeStart < m_ConfigCarLightRadius ? "" : " (no fade, hard cut at the radius)" );

        // Stage 2 (PLAN.md 9.12b): own reflection pass over the car bodies.
        {
            const auto car_value = [&]( const char * key, const char * fallback ) -> std::string
            {
                char value[MAX_PATH] = {};
                ini_string( "CarReflections", key, fallback, value, sizeof( value ), lights_ini.c_str() );
                std::string text = value;
                const std::size_t comment = text.find( ';' );
                if (comment != std::string::npos)
                    text.erase( comment );
                while (!text.empty() && (text.back() == ' ' || text.back() == '\t'))
                    text.pop_back();
                return text;
            };
            m_ConfigCarRefl = std::clamp( std::atoi( car_value( "Reflections", "1" ).c_str() ), 0, 1 );
            m_ConfigCarReflStrength = std::clamp( static_cast<float>(std::atof( car_value( "Strength", "0.35" ).c_str() )), 0.0f, 1.0f );
            m_ConfigCarReflF0 = std::clamp( static_cast<float>(std::atof( car_value( "Reflectance", "0.06" ).c_str() )), 0.0f, 1.0f );
            m_ConfigCarReflBlur = std::clamp( static_cast<float>(std::atof( car_value( "Blur", "2.0" ).c_str() )), 0.0f, 8.0f );
            m_ConfigCarReflFresnel = std::clamp( static_cast<float>(std::atof( car_value( "Fresnel", "5" ).c_str() )), 1.0f, 8.0f );
            m_ConfigCarReflInterval = std::clamp( std::atoi( car_value( "UpdateInterval", "1" ).c_str() ), 1, 8 );
            m_ConfigCarReflMinSize = std::clamp( static_cast<float>(std::atof( car_value( "MinSize", "0" ).c_str() )), 0.0f, 400.0f );
            m_ConfigCarReflDebug = std::clamp( std::atoi( car_value( "Debug", "0" ).c_str() ), 0, 3 );
            // '[CarReflections] MatteKeep' (B28): the paint/cloth split of a matte part decided once per car and kept.
            m_ConfigCarReflMatteKeep = std::clamp( std::atoi( car_value( "MatteKeep", "1" ).c_str() ), 0, 1 );
            m_ConfigCarReflMatteGrey = std::clamp( std::atoi( car_value( "MatteGrey", "0" ).c_str() ), 0, 1 );
            m_ConfigCarReflMatteDark = std::clamp( std::atoi( car_value( "MatteDarkDistance", "0" ).c_str() ), 0, 64 );
            m_ConfigCarReflPaintMask = std::clamp( std::atoi( car_value( "PaintMask", "1" ).c_str() ), 0, 1 );
            m_ConfigCarReflSkipAlphaMid = std::clamp( static_cast<float>(std::atof( car_value( "SkipAlphaMid", "0.3" ).c_str() )), 0.0f, 1.0f );
            {
                const std::string glass = car_value( "GlassParts", "35,47,48,50,54" );
                m_ConfigCarReflGlassParts.clear();
                for (std::size_t at = 0; at < glass.size();)
                {
                    const std::size_t end = std::min( glass.find_first_of( ", ", at ), glass.size() );
                    if (end > at)
                    {
                        const int part = std::atoi( glass.substr( at, end - at ).c_str() );
                        if (part >= 0 && part < 256)
                            m_ConfigCarReflGlassParts.push_back( part );
                    }
                    at = end + 1;
                }
                m_ConfigCarReflGlassStrength = std::clamp( static_cast<float>(std::atof( car_value( "GlassStrength", "0.5" ).c_str() )), 0.0f, 1.0f );
                m_ConfigCarReflGlassF0 = std::clamp( static_cast<float>(std::atof( car_value( "GlassReflectance", "0.12" ).c_str() )), 0.0f, 1.0f );
                m_ConfigCarReflGlassSkyBoost = std::clamp( static_cast<float>(std::atof( car_value( "GlassSkyBoost", "2" ).c_str() )), 1.0f, 8.0f );
                const std::string skip_parts = car_value( "SkipParts", "19,20,21,40" );
                m_ConfigCarReflSkipParts.clear();
                for (std::size_t at = 0; at < skip_parts.size();)
                {
                    const std::size_t end = std::min( skip_parts.find_first_of( ", ", at ), skip_parts.size() );
                    if (end > at)
                    {
                        const int part = std::atoi( skip_parts.substr( at, end - at ).c_str() );
                        if (part >= 0 && part < 256)
                            m_ConfigCarReflSkipParts.push_back( part );
                    }
                    at = end + 1;
                }
                Log( "Config car reflections: glass parts '%s' as glass (strength %.2f, reflectance %.2f, sky boost %.1f), SkipAlphaMid %.2f, "
                    "no reflection on parts '%s'", glass.c_str(), m_ConfigCarReflGlassStrength, m_ConfigCarReflGlassF0,
                    m_ConfigCarReflGlassSkyBoost, m_ConfigCarReflSkipAlphaMid, skip_parts.c_str() );
            }
            // '[CarReflections] SourceScale' (9.13d): size of the frame copy, 1 = full, 0.5 = half (the blur level keeps the look).
            m_ConfigCarReflSourceScale = std::atof( car_value( "SourceScale", "0.5" ).c_str() ) < 0.75 ? 0.5f : 1.0f;
            // '[CarReflections] BlurChain' (9.16a): the blur from the shared soft chain instead of the mip levels of the copy.
            m_ConfigCarReflBlurChain = std::clamp( std::atoi( car_value( "BlurChain", "1" ).c_str() ), 0, 1 );
            // '[CarReflections] Sky' (9.15a): above the frame the sky image of the water reflection (previous frame) instead of the fog colour.
            m_ConfigCarReflSky = std::clamp( std::atoi( car_value( "Sky", "1" ).c_str() ), 0, 1 );
            m_ConfigCarReflSkyHold = std::clamp( static_cast<float>(std::atof( car_value( "SkyHold", "-1" ).c_str() )), -1.0f, 3600.0f );
            Log( "Config car reflections: Sky %d (sky image of the water reflection, needs '[Water] ReflectionSky'), SkyHold %.1f s",
                m_ConfigCarReflSky, m_ConfigCarReflSkyHold );
            m_ConfigCarReflSkyPanorama = std::clamp( std::atoi( car_value( "SkyByDirection", "1" ).c_str() ), 0, 1 );
            Log( "Config car reflections: SkyByDirection %d (B36)", m_ConfigCarReflSkyPanorama );
            // 9.15b: highlights, crease angle of the normals, clearcoat; all off by default.
            m_ConfigCarReflHighlightBoost = std::clamp( static_cast<float>(std::atof( car_value( "HighlightBoost", "3.4" ).c_str() )), 0.0f, 16.0f );
            m_ConfigCarReflHighlightThreshold = std::clamp( static_cast<float>(std::atof( car_value( "HighlightThreshold", "0.69" ).c_str() )), 0.0f, 1.0f );
            {
                const float crease = std::clamp( static_cast<float>(std::atof( car_value( "CreaseAngle", "55" ).c_str() )), 0.0f, 180.0f );
                m_ConfigCarReflCreaseDeg = crease;
                m_ConfigCarReflCreaseCos = crease > 0.0f && crease < 180.0f ? std::cos( crease * 0.01745329f ) : -2.0f;
            }
            m_ConfigCarReflClearCoat = std::clamp( std::atoi( car_value( "ClearCoat", "1" ).c_str() ), 0, 1 );
            m_ConfigCarReflBaseCoat = std::clamp( static_cast<float>(std::atof( car_value( "BaseCoat", "0.15" ).c_str() )), 0.0f, 1.0f );
            m_ConfigCarReflBaseBlur = std::clamp( static_cast<float>(std::atof( car_value( "BaseCoatBlur", "4.2" ).c_str() )), 0.0f, 6.0f );
            m_ConfigCarReflBaseTint = std::clamp( static_cast<float>(std::atof( car_value( "BaseCoatTint", "0.64" ).c_str() )), 0.0f, 1.0f );
            Log( "Config car reflections 9.15b: HighlightBoost %.2f, HighlightThreshold %.2f, CreaseAngle cos %.3f, ClearCoat %d, BaseCoat %.2f, BaseCoatBlur %.1f, BaseCoatTint %.2f",
                m_ConfigCarReflHighlightBoost, m_ConfigCarReflHighlightThreshold, m_ConfigCarReflCreaseCos, m_ConfigCarReflClearCoat, m_ConfigCarReflBaseCoat,
                m_ConfigCarReflBaseBlur, m_ConfigCarReflBaseTint );
            // 9.15e: normals in the space of the part with one orientation per batch; off by default.
            m_ConfigCarReflObjectNormals = std::clamp( std::atoi( car_value( "ObjectNormals", "1" ).c_str() ), 0, 1 );
            m_ConfigCarReflSeamFix = std::clamp( std::atoi( car_value( "SeamFix", "1" ).c_str() ), 0, 1 );
            Log( "Config car reflections 9.15e: ObjectNormals %d, SeamFix %d (needs ObjectNormals)", m_ConfigCarReflObjectNormals,
                m_ConfigCarReflSeamFix );
            // Ambient occlusion ('[AmbientOcclusion]').
            {
                const auto ao_value = [&]( const char * key, const char * fallback ) -> std::string
                {
                    char value[64] = {};
                    ini_string( "AmbientOcclusion", key, fallback, value, sizeof( value ), lights_ini.c_str() );
                    return value;
                };
                m_ConfigAo = std::clamp( std::atoi( ao_value( "Enable", "1" ).c_str() ), 0, 1 );
                // 'Quality' 0 low, 1 medium, 2 high. Without it the old 'SampleQuality' (0 ... 6) maps to the nearest
                // remaining level: 0/1 -> low, 2 -> medium, 3 and above -> high.
                {
                    const std::string quality = ao_value( "Quality", "" );
                    if (!quality.empty())
                        m_ConfigAoQuality = std::clamp( std::atoi( quality.c_str() ), 0, 2 );
                    else
                    {
                        const int old = std::clamp( std::atoi( ao_value( "SampleQuality", "2" ).c_str() ), 0, 6 );
                        m_ConfigAoQuality = old <= 1 ? 0 : (old == 2 ? 1 : 2);
                    }
                }
                m_ConfigAoShadingRate = std::clamp( std::atoi( ao_value( "ShadingRate", "1" ).c_str() ), 0, 1 );
                m_ConfigAoRadius = std::clamp( static_cast<float>(std::atof( ao_value( "SampleRadius", "0.959" ).c_str() )), 0.5f, 10.0f );
                m_ConfigAoGrow = std::clamp( std::atoi( ao_value( "IncreaseRadiusWithDistance", "1" ).c_str() ), 0, 1 );
                m_ConfigAoAmount = std::clamp( static_cast<float>(std::atof( ao_value( "Amount", "1.10" ).c_str() )), 0.0f, 2.0f );
                // 'FadeDistance' in metres. INIs before it have 'FadeDepth' (0 ... 1 on the normalised depth with far plane
                // 'FadeFarPlane'); those keep working unchanged as long as 'FadeDistance' is missing.
                {
                    const std::string distance = ao_value( "FadeDistance", "" );
                    const std::string old_fade = ao_value( "FadeDepth", "" );
                    if (!distance.empty() || old_fade.empty())
                        m_ConfigAoFadeDistance = std::clamp( static_cast<float>(std::atof( distance.empty() ? "247" : distance.c_str() )), 1.0f, 20000.0f );
                    else
                    {
                        m_ConfigAoFadeDistance = -1.0f;
                        m_ConfigAoFade = std::clamp( static_cast<float>(std::atof( old_fade.c_str() )), 0.01f, 1.0f );
                        m_ConfigAoFarPlane = std::clamp( static_cast<float>(std::atof( ao_value( "FadeFarPlane", "1000" ).c_str() )), 10.0f, 100000.0f );
                    }
                }
                m_ConfigAoFilter = std::clamp( std::atoi( ao_value( "FilterQuality", "1" ).c_str() ), 0, 2 );
                m_ConfigAoDebug = std::clamp( std::atoi( ao_value( "Debug", "0" ).c_str() ), 0, 1 );
                // 9zd: exact weighting, thickness, depth pyramid, accumulation over the frames, multi bounce, fog.
                m_ConfigAoMethod = std::clamp( std::atoi( ao_value( "Method", "1" ).c_str() ), 0, 1 );
                m_ConfigAoThickness = std::clamp( static_cast<float>(std::atof( ao_value( "Thickness", "0.57" ).c_str() )), 0.1f, 4.0f );
                m_ConfigAoAngleBias = std::clamp( static_cast<float>(std::atof( ao_value( "AngleBias", "10" ).c_str() )), 0.0f, 30.0f );
                m_ConfigAoFill = std::clamp( static_cast<float>(std::atof( ao_value( "Fill", "0.35" ).c_str() )), 0.0f, 1.0f );
                m_ConfigAoDepthMips = std::clamp( std::atoi( ao_value( "DepthMips", "1" ).c_str() ), 0, 1 );
                m_ConfigAoHalfRes = std::clamp( std::atoi( ao_value( "HalfRes", "0" ).c_str() ), 0, 1 );
                m_ConfigAoTemporal = std::clamp( std::atoi( ao_value( "Temporal", "0" ).c_str() ), 0, 1 );
                m_ConfigAoTemporalBlend = std::clamp( static_cast<float>(std::atof( ao_value( "TemporalBlend", "0.15" ).c_str() )), 0.0f, 0.97f );
                m_ConfigAoMultiBounce = std::clamp( std::atoi( ao_value( "MultiBounce", "1" ).c_str() ), 0, 1 );
                m_ConfigAoFogFade = std::clamp( std::atoi( ao_value( "FogFade", "1" ).c_str() ), 0, 1 );
                Log( "Config ambient occlusion: Enable %d, Quality %d, ShadingRate %d, SampleRadius %.3f, IncreaseRadiusWithDistance %d, Amount %.2f, FadeDistance %.0f m%s, FilterQuality %d, Debug %d",
                    m_ConfigAo, m_ConfigAoQuality, m_ConfigAoShadingRate, m_ConfigAoRadius, m_ConfigAoGrow, m_ConfigAoAmount,
                    m_ConfigAoFadeDistance > 0.0f ? m_ConfigAoFadeDistance : 0.0f, m_ConfigAoFadeDistance > 0.0f ? "" : " (old FadeDepth/FadeFarPlane)",
                    m_ConfigAoFilter, m_ConfigAoDebug );
                if (m_ConfigAoFadeDistance <= 0.0f)
                    Log( "Config ambient occlusion: old keys FadeDepth %.3f FadeFarPlane %.0f, please use FadeDistance (metres)", m_ConfigAoFade,
                        m_ConfigAoFarPlane );
                Log( "Config ambient occlusion: AngleBias %.1f, Fill %.2f, HalfRes %d", m_ConfigAoAngleBias, m_ConfigAoFill, m_ConfigAoHalfRes );
                Log( "Config ambient occlusion (9zd): Method %d, Thickness %.2f, DepthMips %d, Temporal %d, TemporalBlend %.2f, MultiBounce %d, FogFade %d",
                    m_ConfigAoMethod, m_ConfigAoThickness, m_ConfigAoDepthMips, m_ConfigAoTemporal, m_ConfigAoTemporalBlend, m_ConfigAoMultiBounce,
                    m_ConfigAoFogFade );
            }
            {
                char soft[32] = {};
                ini_string( "Particles", "SoftDistance", "0.2", soft, sizeof( soft ), lights_ini.c_str() );
                m_ConfigSoftDistance = std::clamp( static_cast<float>(std::atof( soft )), 0.0f, 5.0f );
                Log( "Config particles: SoftDistance %.2f m%s", m_ConfigSoftDistance, m_ConfigSoftDistance > 0.0f ? "" : " (soft particles off)" );
            }
            // The game's light decal (Y2T1, Y2T2, doc/LICHT.md 12) is blended over the body with the same state as glass.
            const std::string skip = car_value( "SkipTextures", "4A522215,984E4128" );
            m_ConfigCarReflSkip.clear();
            for (std::size_t at = 0; at < skip.size();)
            {
                const std::size_t end = std::min( skip.find_first_of( ", ", at ), skip.size() );
                if (end > at)
                    m_ConfigCarReflSkip.push_back( static_cast<std::uint32_t>(std::strtoul( skip.substr( at, end - at ).c_str(), nullptr, 16 )) );
                at = end + 1;
            }
            m_ConfigCarReflGround = std::clamp( static_cast<float>(std::atof( car_value( "Ground", "0.35" ).c_str() )), 0.0f, 1.0f );
            // Cloth tops 37 (folding) and 41 (fixed), the interior and what lies under the car; the numbers are the same
            // for all cars (part list of the Carparts Editor, doc/LICHT.md 12). "part/variant" for one variant.
            const std::string matte = car_value( "MatteParts", "9,11,12,15,23,24,25,26,28,29,30,33,37,41,43,44,45,46,49,56,59" );
            m_ConfigCarReflMatte.clear();
            for (std::size_t at = 0; at < matte.size();)
            {
                const std::size_t end = std::min( matte.find_first_of( ", ", at ), matte.size() );
                if (end > at)
                {
                    const std::string item = matte.substr( at, end - at );
                    const std::size_t divider = item.find( '/' );
                    const int part = std::atoi( item.c_str() );
                    const int variant = divider != std::string::npos ? std::atoi( item.c_str() + divider + 1 ) : 0xFF;
                    if (part >= 0 && part < 256 && variant >= 0 && variant < 256)
                        m_ConfigCarReflMatte.push_back( static_cast<std::uint32_t>(part << 8 | variant) );
                }
                at = end + 1;
            }
            {
                const std::string solid = car_value( "MatteSolid", "41" );
                m_ConfigCarReflMatteSolid.clear();
                for (std::size_t at = 0; at < solid.size();)
                {
                    const std::size_t end = std::min( solid.find_first_of( ", ", at ), solid.size() );
                    if (end > at)
                    {
                        const int part = std::atoi( solid.substr( at, end - at ).c_str() );
                        if (part >= 0 && part < 256)
                            m_ConfigCarReflMatteSolid.push_back( part );
                    }
                    at = end + 1;
                }
                Log( "Config car reflections: matte solid '%s', keep %d, grey %d, dark distance %d, paint mask %d", solid.c_str(),
                    m_ConfigCarReflMatteKeep, m_ConfigCarReflMatteGrey, m_ConfigCarReflMatteDark, m_ConfigCarReflPaintMask );
            }
            Log( "Config car reflections: Reflections %d strength %.2f reflectance %.2f fresnel %.1f blur %.1f ground %.2f debug %d, skip '%s', "
                "matte '%s'", m_ConfigCarRefl, m_ConfigCarReflStrength, m_ConfigCarReflF0, m_ConfigCarReflFresnel, m_ConfigCarReflBlur, m_ConfigCarReflGround,
                m_ConfigCarReflDebug, skip.c_str(), matte.c_str() );
            Log( "Config car reflections: SourceScale %.1f, BlurChain %d", m_ConfigCarReflSourceScale, m_ConfigCarReflBlurChain );
            // The part draw hook also serves 'CarDepthBias' (B39), with or without reflections.
            if ((m_ConfigCarRefl > 0 || m_ConfigCarDepthBias > 0.0f || m_ConfigCarGlassLast) && !reload)
                InstallCarReflHook();
        }
        if (!reload)
        {
            InstallPrecipHooks();
            InstallLampGlowHooks();
            InstallParticleHook();
        }

        // Distance probe key, names as for all LFSP keys (lfsp/lfsp_keys.h: a letter, F1..F24, INSERT, HOME, PAGEUP,
        // NUMPAD4, 0x2D ...); empty = off.
        {
            char key[32] = {};
            ini_string( "World", "DistanceKey", "INSERT", key, sizeof( key ), lights_ini.c_str() );
            m_ProbeKey = LfspParseKey( key );
            Log( "Config DistanceKey '%s' (0x%02X)", key, m_ProbeKey );
            ini_string( "Debug", "FrameLogKey", "", key, sizeof( key ), lights_ini.c_str() );
            m_FrameLogKey = LfspParseKey( key );
            m_ConfigFrameLogSeconds = std::clamp( static_cast<int>(ini_int( "Debug", "FrameLogSeconds", 0, lights_ini.c_str() )), 0, 3600 );
            Log( "Config FrameLogKey '%s' (0x%02X), FrameLogSeconds %d", key, m_FrameLogKey, m_ConfigFrameLogSeconds );
        }

        Log( "Config Headlights %d HeadlightsDay %d, day strength %.2f colour %06X range %.2f, map '%s'", m_ConfigHeadlights,
            m_ConfigHeadlightsDay, m_ConfigDayStrength, m_ConfigDayColour, m_ConfigDayRange,
            m_ConfigHeadMapFile.empty() ? "game" : m_ConfigHeadMapFile.c_str() );

        if (m_ConfigHeadlights > 0 && !reload)
        {
            InstallHeadlightHooks();
        }

        Log( "Config SkidDepthBias %.4f", m_ConfigSkidBias );
        Log( "Config TextureLodBias %.2f ForceMips %d", m_ConfigTextureLodBias, m_ConfigForceMips ? 1 : 0 );
        if (m_ConfigSkidBias > 0.0f && !reload)
        {
            InstallSkidHook();
        }
        if (!reload)
            Log( "Config lfsp.ini: %d keys missing, built-in values used (see above)", missing );
    }

    // Reload of lfsp.ini on the LFSP key '[General] ReloadKey' (LfspConfigGeneration counts the reloads). Numbers
    // (strengths, colours, waves, distances) apply at once; switches, sizes and files need resources or hooks that are
    // made at the start, they keep their value until the game restarts.
    void Driver::ReloadLfspConfig()
    {
#define DX11Z_KEEP( member ) const auto keep_##member = member;
#define DX11Z_RESTORE( member ) member = keep_##member;
#define DX11Z_STRUCTURAL( X ) \
        X( m_ConfigAo ) X( m_ConfigAoDepthMips ) X( m_ConfigAoFilter ) X( m_ConfigAoGrow ) X( m_ConfigAoHalfRes ) \
        X( m_ConfigAoMethod ) X( m_ConfigAoMultiBounce ) X( m_ConfigAoQuality ) X( m_ConfigAoShadingRate ) X( m_ConfigAoTemporal ) \
        X( m_ConfigAoFogFade ) X( m_ConfigAoDebug ) \
        X( m_ConfigCarRefl ) X( m_ConfigCarReflBlurChain ) X( m_ConfigCarReflClearCoat ) X( m_ConfigCarReflDebug ) \
        X( m_ConfigCarReflInterval ) X( m_ConfigCarReflMatteGrey ) X( m_ConfigCarReflMatteKeep ) X( m_ConfigCarReflObjectNormals ) \
        X( m_ConfigCarReflPaintMask ) \
        X( m_ConfigCarReflSeamFix ) X( m_ConfigCarReflSky ) X( m_ConfigCarReflSkyPanorama ) X( m_ConfigCarReflSourceScale ) \
        X( m_ConfigCarReflCreaseCos ) X( m_ConfigCarReflCreaseDeg ) \
        X( m_ConfigEarlyZ ) X( m_ConfigForceMips ) X( m_ConfigGuardBand ) X( m_ConfigHeadMapFile ) X( m_ConfigHeadlights ) \
        X( m_ConfigHeadlightsDay ) X( m_ConfigHeadlightsObjects ) X( m_ConfigLightCulling ) X( m_ConfigMaxCarLights ) \
        X( m_ConfigNightEdgeLight ) X( m_ConfigNightGradeBlended ) X( m_ConfigOpponents ) X( m_ConfigPrecip ) \
        X( m_ConfigPrecipRain ) X( m_ConfigPrecipSnow ) X( m_ConfigReflectionDebug ) X( m_ConfigReflectionLights ) \
        X( m_ConfigReflectionMirrorView ) X( m_ConfigReflectionSimpleShader ) X( m_ConfigReflectionSky ) \
        X( m_ConfigReflectionTwoSided ) X( m_ConfigReflectionWorldWaves ) X( m_ConfigReflections ) X( m_ConfigRemoveBaked ) \
        X( m_ConfigReflectionScale ) X( m_ConfigReflectionSkyScale ) X( m_ConfigSnowWhite ) X( m_ConfigTailGlow ) \
        X( m_ConfigWaterEvenColour ) X( m_ConfigAoFadeDistance ) X( m_ConfigAoFade ) X( m_ConfigAoFarPlane ) X( m_LfspIni )
        DX11Z_STRUCTURAL( DX11Z_KEEP )
        const float old_lod_bias = m_ConfigTextureLodBias;
        ReadLfspConfig( true );
        DX11Z_STRUCTURAL( DX11Z_RESTORE )
        // Samplers are cached by the game's states only, a new bias needs new ones (GetSampler).
        if (m_ConfigTextureLodBias != old_lod_bias)
        {
            ++m_SamplerGeneration;
            m_SamplerCache.fill( nullptr );
            Log( "Config: TextureLodBias %.2f -> %.2f, samplers made anew", old_lod_bias, m_ConfigTextureLodBias );
        }
#undef DX11Z_STRUCTURAL
#undef DX11Z_RESTORE
#undef DX11Z_KEEP
        Log( "Config: lfsp.ini reloaded (%s); numbers apply now, switches and sizes after a restart", m_LfspIni.c_str() );
    }

    // Once per frame: has LFSP reloaded lfsp.ini (LfspConfigGeneration, lfsp.asi v9u)?
    void Driver::PollLfspReload()
    {
        static LfspExport<LfspConfigGenerationFn> gen_export( "LfspConfigGeneration" );
        static bool have_seen = false;
        static int seen = 0;
        LfspConfigGenerationFn gen_fn = nullptr;
        gen_export.Get( gen_fn );
        if (gen_fn == nullptr)
            return;
        const int now = gen_fn();
        if (!have_seen)
        {
            // First value from the plugin: the state at start, nothing to reload.
            have_seen = true;
            seen = now;
            return;
        }
        if (now != seen)
        {
            seen = now;
            ReloadLfspConfig();
        }
    }
}
