// driver_pipeline.cpp – ApplyPipeline: shaders, blend, depth and constants for one batch.
// Part of the Driver class (driver.h); shared helpers are in driver_internal.h.

#include "driver_internal.h"
#include "particle_layer.h"

namespace dx11z
{
    void Driver::ApplyPipeline()
    {
        FrameLog::Timer frame_timer( m_FrameLog, kTimerPipeline );
        ++m_FrameLog.Counts().m_Pipelines;
        const auto & render = m_D3D.m_Render;

        // '[Dx11] SkyEdgeFill' (B32): the sky comes right after the full clear; the first other draw ends it.
        m_SkyEdgeDraw = false;
        m_SkyEdgeFlatDraw = false;
        if (m_SkyEdgeState == 1 || m_SkyEdgeState == 2)
        {
            if (BatchIsSky())
            {
                // Some skies start with an opaque untextured plane of one vertex colour behind the band: it stands for the
                // clear colour (share stays 1), the band edge then blends into it like into the clear colour.
                if (m_SkyEdgeState == 1 && m_Bound[0] == nullptr && render[rs::ALPHABLENDENABLE] == 0)
                {
                    const std::uint32_t first = m_BatchVertices.front().m_Diffuse;
                    m_SkyEdgeFlatDraw = (first >> 24) == 0xFF && std::all_of( m_BatchVertices.begin(), m_BatchVertices.end(),
                        [first] ( const TlVertex & v ) { return v.m_Diffuse == first; } );
                }
                m_SkyEdgeState = 2;
                m_SkyEdgeDraw = m_EdgePass != 3;
            }
            else
            {
                if (m_SkyEdgeState == 2)
                    SkyEdgeFill();
                m_SkyEdgeState = 3;
            }
        }

        // Constants.
        DrawConstants constants = {};
        // Offset of the vertices in game pixels. 0: a clip edge of the game lands on the edge of the render pixels the
        // clip rectangle clears (ScaledClip); with +0.5 a sub view (rear view mirror) kept a line of its clear colour
        // left and on top when the frame is drawn larger than the game sees it, and edges were half covered (MSAA).
        constants.m_Target[0] = 0.0f;
        constants.m_Target[1] = 0.0f;
        constants.m_Target[2] = 1.0f / static_cast<float>(std::max( m_Width, 1 ));
        constants.m_Target[3] = 1.0f / static_cast<float>(std::max( m_Height, 1 ));

        for (int stage = 0; stage < MAX_STAGES; ++stage)
        {
            const auto & s = m_D3D.m_Stage[static_cast<std::size_t>( stage )];

            constants.m_ColorOp[stage][0] = static_cast<std::int32_t>( s[tss::COLOROP] );
            constants.m_ColorOp[stage][1] = static_cast<std::int32_t>( s[tss::COLORARG1] );
            constants.m_ColorOp[stage][2] = static_cast<std::int32_t>( s[tss::COLORARG2] );
            constants.m_AlphaOp[stage][0] = static_cast<std::int32_t>( s[tss::ALPHAOP] );
            constants.m_AlphaOp[stage][1] = static_cast<std::int32_t>( s[tss::ALPHAARG1] );
            constants.m_AlphaOp[stage][2] = static_cast<std::int32_t>( s[tss::ALPHAARG2] );
        }

        ColorToFloat4( render[rs::TEXTUREFACTOR], constants.m_Factor );
        ColorToFloat4( render[rs::FOGCOLOR] | 0xFF000000u, constants.m_FogColor );
        // Horizon colour of the clouds (16.8): fog of the world draws, not of the sky or the HUD (depth func ALWAYS).
        if (render[rs::FOGENABLE] != 0 && render[rs::ZFUNC] != 8 && m_QueueList > 0)
            m_CloudFog = render[rs::FOGCOLOR] & 0xFFFFFFu;

        constants.m_FogParams[0] = AsFloat( render[rs::FOGSTART] );
        constants.m_FogParams[1] = AsFloat( render[rs::FOGEND] );
        constants.m_FogParams[2] = AsFloat( render[rs::FOGDENSITY] );
        constants.m_FogParams[3] = static_cast<float>(render[rs::FOGTABLEMODE]);
        constants.m_Flags[0] = m_ConfigFogEnabled && render[rs::FOGENABLE] != 0;
        constants.m_Flags[1] = render[rs::SPECULARENABLE] != 0;
        constants.m_Flags[2] = render[rs::ALPHATESTENABLE] != 0 ? static_cast<std::int32_t>(render[rs::ALPHAFUNC]) : 8;
        constants.m_Flags[3] = (m_Bound[0] != nullptr ? 1 : 0) | (m_Bound[1] != nullptr ? 2 : 0);
        constants.m_AlphaRef[0] = static_cast<float>(render[rs::ALPHAREF] & 0xFF) / 255.0f;
        const bool far_fade = m_ConfigWaterFarFade > 0.0f && m_ReflWaterFar > 0.0f && m_ConfigReflections && m_QueueList > 0 && IsWaterTexture();
        constants.m_AlphaRef[2] = far_fade ? m_ReflWaterFar * (1.0f - m_ConfigWaterFarFade) : 0.0f;
        constants.m_AlphaRef[3] = far_fade ? m_ReflWaterFar : 0.0f;
        constants.m_AlphaRef[1] = m_ConfigShoreFade > 0.0f && m_Bound[0] != nullptr &&
            std::find( m_ConfigShoreTextures.begin(), m_ConfigShoreTextures.end(), m_Bound[0]->m_Hash ) != m_ConfigShoreTextures.end()
            ? m_ConfigShoreFade : 0.0f;
        constants.m_Debug[0] = 0.0f;
        constants.m_Debug[1] = static_cast<float>(m_EdgePass);
        constants.m_Debug[2] = static_cast<float>(m_ConfigAlphaEdgeRef) / 255.0f;
        constants.m_Debug[3] = m_ConfigAlphaMipScale;
        constants.m_Test[0] = m_ConfigTestVertexAlpha ? 1.0f : 0.0f;
        constants.m_Test[1] = m_ConfigNightEdgeLight ? 1.0f : 0.0f;
        // B33: light colour of the water for the see-through part of shore textures (z: RGB packed, exact in a float;
        // w: amount), only on shore draws (g_AlphaRef.y > 0) and once the water colour is known.
        constants.m_Test[2] = 0.0f;
        constants.m_Test[3] = 0.0f;
        if (m_ConfigShoreWaterLight > 0.0f && constants.m_AlphaRef[1] > 0.0f && m_WaterColour[0] >= 0.0f)
        {
            std::uint32_t rgb = 0;
            for (int c = 0; c < 3; ++c)
                rgb = rgb << 8 | static_cast<std::uint32_t>(std::clamp( std::lround( m_WaterColour[static_cast<std::size_t>(c)] ), 0L, 255L ));
            constants.m_Test[2] = static_cast<float>(rgb);
            constants.m_Test[3] = m_ConfigShoreWaterLight;
        }
        constants.m_Clip[0] = static_cast<float>(m_Clip.left);
        constants.m_Clip[1] = static_cast<float>(m_Clip.top);
        constants.m_Clip[2] = static_cast<float>(m_Clip.right);
        constants.m_Clip[3] = static_cast<float>(m_Clip.bottom);

        // World vertices follow z = 1 - n / w = 1 - n * rhw with n the near plane (0.15 bonnet, 0.5 chase view).
        const float ( & flat_z )[2] = m_Bounds.m_Z;
        const float ( & flat_rhw )[2] = m_Bounds.m_Rhw;
        // The HUD phase (Hud_Draw) runs R_SetZFunc 7 = depth func ALWAYS, the world uses LESSEQUAL; rhw 1 and up is screen space. A batch of
        // one camera facing quad (billboard foliage) also has one depth for all its vertices: that alone is no HUD.
        // B2c (2026-12-17): not for car parts. In the driver's view whole batches of the cockpit (pillar, headliner, dashboard,
        // wheel) lie within a metre of the eye, rhw >= 1: they were taken as HUD, kept out of the night and storm grade and
        // the headlight light, and switched from one frame to the next as the head moved (interior flickering bright/dark;
        // log: interior page 604B335A, door 834C2F0D, wheel 45994E3E in 'Night grade textures (HUD/2D)').
        static std::uint64_t car_near_flat = 0;
        const bool car_near = !m_BatchVertices.empty() && m_CarLodMask != 0 && flat_rhw[0] >= 0.999f && render[rs::ZFUNC] != 8;
        if (car_near)
            ++car_near_flat;
        const bool flat_draw = !m_BatchVertices.empty() && ((flat_rhw[0] >= 0.999f && m_CarLodMask == 0) || render[rs::ZFUNC] == 8);

        // Night over a day track (LFSP 'NightGrade'), per draw one of:
        //  1 world: opaque or normally blended draws with depth writing, factor on the world without its lights;
        //  2 sky: depth func ALWAYS at the far end (z near 1, rhw tiny), factor of 'SkyDarken' on the sky and its clouds;
        //  3 light sprites: additive draws (flares, lamps, car light sprites), brightened by 'NightLightBoost'.
        // The HUD (also depth func ALWAYS, but not far), sprites with normal blending and no depth write stay as they are.
        {
            static LfspExport<LfspNightGradeExFn> night_export( "LfspNightGradeEx" );
            LfspNightGradeExFn night_fn = nullptr;
            if (night_export.Get( night_fn ))
                Log( "Night grade (dx11z build 9zk, settings menu removed): LFSP export %s", night_fn != nullptr ? "found" : "not available" );
            const std::uint32_t night_source = render[rs::SRCBLEND];
            const std::uint32_t night_destination = render[rs::DESTBLEND];
            const bool night_normal = night_source == 12 || (night_source == 5 && night_destination == 6);
            const bool night_additive = render[rs::ALPHABLENDENABLE] != 0 && !night_normal && night_destination == 2;
            float grade[9] = {}; // world rgb, sky rgb, light boost rgb
            // Lamps and light shafts of the track (lighthouse): the storm darkens the world around them, not their light.
            const bool storm_glow = m_TrackGlow && m_CarLodMask == 0 && !flat_draw;
            float glow_grade[3] = { 1.0f, 1.0f, 1.0f };
            if (m_TrackBeam && m_CarLodMask == 0 && !flat_draw)
            {
                constants.m_Rear[1] = 1;
                if (!m_TrackBeamLogged)
                {
                    m_TrackBeamLogged = true;
                    Log( "Lighthouse beam: blend %u src %u dst %u, depth write %u, alpha test %u func %u ref %u, %u vertices", static_cast<unsigned>(render[rs::ALPHABLENDENABLE]),
                        static_cast<unsigned>(render[rs::SRCBLEND]), static_cast<unsigned>(render[rs::DESTBLEND]), static_cast<unsigned>(render[rs::ZWRITEENABLE]),
                        static_cast<unsigned>(render[rs::ALPHATESTENABLE]), static_cast<unsigned>(render[rs::ALPHAFUNC]), static_cast<unsigned>(render[rs::ALPHAREF]),
                        static_cast<unsigned>(m_BatchVertices.size()) );
                }
            }
            static std::uint64_t night_counts[6] = {};
            int mode = 0;
            m_NightGradeSeen = night_fn != nullptr && night_fn( grade ) != 0;
            // Weather (LFSP 'Storm', 'Lightning', 'SnowWhite', PLAN.md 15.2): read once per frame, the same draw classes as the
            // night. Storm and lightning multiply the factors of world and sky; snow white is for track draws of class 1 only.
            const bool weather_grade = WeatherFxFrame() && m_WeatherGrade;
            const bool weather_snow = m_WeatherFxOn && m_WeatherFx[7] > 0.0f;
            if (weather_grade)
            {
                if (!m_NightGradeSeen)
                    std::fill( std::begin( grade ), std::end( grade ), 1.0f );
                std::copy( grade, grade + 3, glow_grade );
                for (int c = 0; c < 3; ++c)
                {
                    grade[c] *= m_WeatherFx[c];
                    grade[3 + c] *= m_WeatherFx[3 + c];
                }
                if (m_WeatherFx[6] > 1.0f && !flat_draw && !storm_glow)
                    constants.m_Weather2[0] = m_WeatherFx[6];
            }
            // B47: the factors of world and sky for the car reflections (their sky panorama and fog colour are not drawn).
            for (int c = 0; c < 3; ++c)
            {
                m_CarReflWorldGrade[c] = (m_NightGradeSeen || weather_grade) ? grade[c] : 1.0f;
                m_CarReflSkyGrade[c] = (m_NightGradeSeen || weather_grade) ? grade[3 + c] : 1.0f;
            }
            if (m_NightGradeSeen || weather_grade || weather_snow)
            {
                const bool sky = render[rs::ZFUNC] == 8 && !m_BatchVertices.empty() && flat_z[0] >= 0.99f && flat_rhw[1] < 0.05f;
                // B46 measurement: depth func ALWAYS draws inside a part of the screen (rear view mirror) that are not taken
                // as sky, the first 24 of the session with their depth range.
                if (render[rs::ZFUNC] == 8 && !sky && !m_BatchVertices.empty() &&
                    (m_Clip.left > 0 || m_Clip.top > 0 || m_Clip.right < m_Width || m_Clip.bottom < m_Height))
                {
                    static int b46_logged = 0;
                    if (b46_logged < 24)
                    {
                        ++b46_logged;
                        Log( "B46 mirror: ALWAYS draw not taken as sky, %zu vertices, z %g..%g, rhw %g..%g, blend %u src %u dst %u, "
                            "texture %08X, clip %ld %ld %ld %ld",
                            m_BatchVertices.size(), flat_z[0], flat_z[1], flat_rhw[0], flat_rhw[1], render[rs::ALPHABLENDENABLE],
                            night_source, night_destination, m_Bound[0] != nullptr ? static_cast<std::uint32_t>(m_Bound[0]->m_Hash) : 0u,
                            m_Clip.left, m_Clip.top, m_Clip.right, m_Clip.bottom );
                    }
                }
                if (sky)
                    mode = (render[rs::ALPHABLENDENABLE] == 0 || night_normal) ? 2 : 0;
                else if (flat_draw)
                    mode = 0;
                else if (night_additive)
                    mode = 3;
                else if (render[rs::ZENABLE] != 0 && (render[rs::ALPHABLENDENABLE] == 0 ||
                    (night_normal && (render[rs::ZWRITEENABLE] != 0 || m_ConfigNightGradeBlended != 0))))
                    mode = 1;
                if (m_NightGradeSeen)
                {
                // Which textures stay bright (not graded, not HUD) and which alpha tested ones are graded, to find rims (log below).
                {
                    const std::uint32_t texture = m_Bound[0] != nullptr ? static_cast<std::uint32_t>(m_Bound[0]->m_Hash) : 0u;
                    auto & seen = m_NightTextures[texture];
                    if (mode == 0 && !flat_draw)
                        ++seen[0];
                    else if (mode == 1 && render[rs::ALPHATESTENABLE] != 0)
                        ++seen[1];
                    else if (mode == 0)
                        ++seen[2];
                }
                ++night_counts[mode == 0 ? (flat_draw && !sky ? 4 : 5) : mode - 1 + (mode > 0 ? 0 : 0)];
                static std::uint32_t night_logged_flip = 0;
                static int night_examples = 0;
                if (m_FlipCount / 600 != night_logged_flip)
                {
                    night_logged_flip = m_FlipCount / 600;
                    Log( "Night grade: world %llu, sky %llu, light sprites %llu, HUD/2D %llu, other sprites %llu (frame %u, blended without depth write %s)",
                        static_cast<unsigned long long>(night_counts[0]), static_cast<unsigned long long>(night_counts[1]),
                        static_cast<unsigned long long>(night_counts[2]), static_cast<unsigned long long>(night_counts[4]),
                        static_cast<unsigned long long>(night_counts[5]), m_FlipCount, m_ConfigNightGradeBlended != 0 ? "graded" : "not graded" );
                    Log( "Night grade (B2c): car part draws within 1 m of the eye, graded as world now: %llu",
                        static_cast<unsigned long long>(car_near_flat) );
                    // The textures with the most draws since the last report: kept bright (column 0), graded and alpha tested (1), HUD (2).
                    for (int column = 0; column < 3; ++column)
                    {
                        std::vector<std::pair<std::uint64_t, std::uint32_t>> top;
                        for (const auto & entry : m_NightTextures)
                            if (entry.second[static_cast<std::size_t>(column)] > 0)
                                top.emplace_back( entry.second[static_cast<std::size_t>(column)], entry.first );
                        std::sort( top.begin(), top.end(), []( const auto & a, const auto & b ) { return a.first > b.first; } );
                        std::string line;
                        for (std::size_t i = 0; i < top.size() && i < 8; ++i)
                        {
                            char item[40] = {};
                            std::snprintf( item, sizeof( item ), " %08X:%llu", top[i].second, static_cast<unsigned long long>(top[i].first) );
                            line += item;
                        }
                        Log( "Night grade textures (%s):%s", column == 0 ? "kept bright" : column == 1 ? "graded, alpha tested" : "HUD/2D", line.c_str() );
                    }
                    m_NightTextures.clear();
                }
                if (night_examples < 60 && (mode == 2 || mode == 3 || flat_draw) && (night_counts[mode == 0 ? 4 : mode - 1] % 4000 == 1))
                {
                    ++night_examples;
                    Log( "Night grade example: mode %d, %u vertices, z %g..%g, rhw %g..%g, zfunc %u, zwrite %u, blend %u src %u dst %u, texture %08X",
                        mode, static_cast<unsigned>(m_BatchVertices.size()), flat_z[0], flat_z[1], flat_rhw[0], flat_rhw[1],
                        static_cast<unsigned>(render[rs::ZFUNC]), static_cast<unsigned>(render[rs::ZWRITEENABLE]),
                        static_cast<unsigned>(render[rs::ALPHABLENDENABLE]), night_source, night_destination,
                        m_Bound[0] != nullptr ? static_cast<unsigned>(m_Bound[0]->m_Hash) : 0u );
                }
                }
            }
            // Light sprites (3) only at night; storm alone leaves them as they are.
            if (mode > 0 && (m_NightGradeSeen || (weather_grade && mode != 3)))
            {
                const float * rgb = &grade[(mode - 1) * 3];
                // The lighthouse keeps its full light also in the dark: the night grade is for the daylight on the world.
                static constexpr float full_light[3] = { 1.0f, 1.0f, 1.0f };
                const bool lighthouse = storm_glow && mode == 1 && m_TrackLighthouse;
                const bool bright = lighthouse || (storm_glow && mode == 1 && weather_grade);
                if (bright)
                    rgb = lighthouse ? full_light : glow_grade;
                constants.m_Night[0] = rgb[0];
                constants.m_Night[1] = rgb[1];
                constants.m_Night[2] = rgb[2];
                constants.m_Night[3] = static_cast<float>(mode);
                if (mode == 1 && !bright)
                    m_CarWeatherLightNext = (rgb[0] + rgb[1] + rgb[2]) / 3.0f; // light of the snow on the cars, next frame
                // Lamps of the track on a car: they come on top of the dark world, as on the road. Not on the fog in front of it.
                if (mode == 1 && !bright && m_NightGradeSeen && m_CarDepthDraw)
                    for (int c = 0; c < 3; ++c)
                        if (m_CarLamps[c] > 0.0f)
                        {
                            constants.m_Night[c] = rgb[c] + m_CarLamps[c];
                            constants.m_FogColor[c] *= rgb[c] / constants.m_Night[c];
                        }
            }
            // Snow white: track draws (track chunk draw, not a car part), not the water.
            m_SnowDraw = weather_snow && mode == 1 && m_TrackDrawDepth > 0 && m_CarLodMask == 0 && !IsWaterTexture();
            if (m_SnowDraw)
            {
                constants.m_Weather[0] = m_WeatherFx[7];
                constants.m_Weather[1] = m_WeatherFx[8];
                constants.m_Weather[2] = m_WeatherFx[9];
                constants.m_Weather[3] = m_WeatherFx[10];
                constants.m_Weather2[1] = m_WeatherFx[11];
                constants.m_Weather2[2] = m_WeatherFx[12];
                constants.m_Weather2[3] = m_WeatherFx[13];
                ++m_WeatherStats[0];
            }
            else if (weather_snow && mode == 1)
                ++m_WeatherStats[m_TrackDrawDepth > 0 ? 2 : 1];

            // Wet surfaces darker (16.2a): opaque or normally blended, depth tested draws inside a track chunk with a surface class,
            // not a car part, the water, a particle, the sky or the HUD. Constants in the compared head of the block (cache).
            if (m_WetFrameOn && m_TrackDrawDepth > 0 && m_TrackClass > 0 && m_CarLodMask == 0 && !flat_draw && !m_ParticleDraw &&
                render[rs::ZENABLE] != 0 && render[rs::ZFUNC] != 8 && (render[rs::ALPHABLENDENABLE] == 0 || night_normal) &&
                !IsWaterTexture())
            {
                // In the dark nearly all light on the road is that of the head lights: they keep more of it ('WetDarkenNight').
                const float by_day = m_TrackClass == 1 ? m_ConfigWetDarken : m_TrackClass == 2 ? m_ConfigWetDarkenRough : 1.0f;
                const float darken = by_day + (std::max( by_day, m_ConfigWetDarkenNight ) - by_day) * m_WetDark;
                constants.m_Wet[0] = m_WetAmount * (1.0f - darken);
                constants.m_Wet[1] = static_cast<float>(m_TrackClass);
                constants.m_Wet[2] = m_ConfigWetDebug <= 2 ? static_cast<float>(m_ConfigWetDebug) : 0.0f;
                constants.m_Wet[3] = m_TrackClass < 3 ? m_WetAmount : 0.0f;
                if (m_TrackClass == 3 && m_ConfigWetDebug != 2)
                    constants.m_Wet[1] = 0.0f;
                ++m_WetDraws[m_TrackClass - 1];
            }
        }

        // Other draws of the frame (cars, signs, objects) with the light of the last track mesh (PLAN.md 11.4, doc/LICHT.md 9.7):
        // only depth tested, opaque or normally alpha blended draws; additive and multiplying passes stay as they are.
        bool object_light = false;
        if (m_HeadMesh)
        {
            ++m_ObjectStats.m_Track;
        }
        else if (m_ConfigHeadlightsObjects > 0 && m_HeadMapView)
        {
            const std::uint32_t source = render[rs::SRCBLEND];
            const std::uint32_t destination = render[rs::DESTBLEND];
            const bool normal_blend = render[rs::ALPHABLENDENABLE] == 0 || source == 12 || (source == 5 && destination == 6);
            if (!m_HeadFrameValid)
                ++m_ObjectStats.m_NoState;
            else if (render[rs::ZENABLE] == 0)
                ++m_ObjectStats.m_NoDepth;
            else if (!normal_blend)
                ++m_ObjectStats.m_Blend;
            else
            {
                // HUD and menus (ESC menu over the frozen race) are drawn with depth test on and flat vertices: all the same
                // depth and rhw 1 or higher (nothing nearer than a metre). The light of the world must not reach them.
                if (flat_draw)
                {
                    static int flat_logged = 0;
                    if (flat_logged < 12)
                    {
                        ++flat_logged;
                        Log( "Headlights objects: flat draw left out (HUD/menu), %u vertices, z %g..%g, rhw %g..%g", static_cast<unsigned>(m_BatchVertices.size()),
                            flat_z[0], flat_z[1], flat_rhw[0], flat_rhw[1] );
                    }
                    ++m_ObjectStats.m_NoDepth;
                }
                else
                {
                    ++m_ObjectStats.m_Lit;
                    object_light = true;
                }
            }
        }

        if ((m_HeadMesh || object_light) && m_HeadMapView)
        {
            constants.m_Head[0] = 1.0f;
            constants.m_Head[1] = m_HeadScale[0];
            constants.m_Head[2] = m_HeadScale[1];
            constants.m_Head[3] = m_HeadScale[2];
            std::memcpy( constants.m_HeadColour, m_HeadColour.data(), sizeof( constants.m_HeadColour ) );
            std::memcpy( constants.m_HeadProjection, m_HeadProjection.data(), sizeof( constants.m_HeadProjection ) );
            std::memcpy( constants.m_ViewToLight, m_HeadViewToLight.data(), sizeof( constants.m_ViewToLight ) );
            // Snow slope: the same screen side as the light, to track space (camera position in the last row).
            if (m_SnowDraw && m_HeadMesh)
            {
                std::memcpy( constants.m_SnowToWorld, m_HeadClipToObject.data(), sizeof( constants.m_SnowToWorld ) );
                constants.m_SnowToWorld[15] = 1.0f;
                ++m_WeatherStats[3];
            }
            const int extra_all = std::min( m_HeadExtraCount, std::min( static_cast<int>(m_CarLights.size()), MAX_CAR_LIGHTS ) );
            const int rear_all = std::min( m_HeadRearCount, std::min( static_cast<int>(m_RearLights.size()), MAX_REAR_LIGHTS ) );
            std::memcpy( constants.m_HeadHigh, m_HeadHigh.data(), sizeof( constants.m_HeadHigh ) );
            constants.m_RearShape[0] = m_ConfigTailOffset;
            constants.m_RearShape[1] = m_ConfigTailReach;
            constants.m_RearShape[2] = m_ConfigTailWidth;
            constants.m_RearShape[3] = m_ConfigTailSpread;

            // Light culling (exact, '[Lights] LightCulling'): a light whose area the bounding sphere of this batch does not touch
            // adds nothing to any of its pixels, so it stays out of the constants. The areas are those the shader tests: car lights
            // z in (0.5, 126.5) / z scale, x within 62.5 / x scale, height (map 255) / y scale; tail glows z behind the lamps up to
            // 6 reaches (the shader's own cut) and height up to 8.4 (e^(-height / 1.2) below 1/1000).
            float centre[3] = {};
            float radius = 0.0f;
            const bool cull = m_ConfigLightCulling != 0 && (extra_all > 0 || rear_all > 0) && m_HeadScale[0] > 1e-4f && m_HeadScale[1] > 1e-4f && m_HeadScale[2] > 1e-4f &&
                BatchViewSphere( centre, radius );
            int extra = 0;
            for (int i = 0; i < extra_all; ++i)
            {
                const float * m = m_HeadExtraViewToLight.data() + i * 16;
                if (cull)
                {
                    const float lx = centre[0] * m[0] + centre[1] * m[4] + centre[2] * m[8] + m[12];
                    const float ly = centre[0] * m[1] + centre[1] * m[5] + centre[2] * m[9] + m[13];
                    const float lz = centre[0] * m[2] + centre[1] * m[6] + centre[2] * m[10] + m[14];
                    if (lz + radius < 0.5f / m_HeadScale[1] || lz - radius > 126.5f / m_HeadScale[1] ||
                        std::abs( lx ) - radius > 62.5f / m_HeadScale[0] || std::abs( ly ) - radius > 255.0f / m_HeadScale[2])
                        continue;
                }
                std::memcpy( constants.m_ExtraColour[extra], m_CarLights[static_cast<std::size_t>(i)].m_Colour.data(), sizeof( constants.m_ExtraColour[extra] ) );
                std::memcpy( constants.m_ExtraViewToLight[extra], m, sizeof( constants.m_ExtraViewToLight[extra] ) );
                ++extra;
            }
            constants.m_Extra[0] = extra;
            int rear = 0;
            for (int i = 0; i < rear_all; ++i)
            {
                const RearLight & light = m_RearLights[static_cast<std::size_t>(i)];
                const float * m = m_HeadRearViewToLight.data() + i * 16;
                if (cull)
                {
                    const float ly = centre[0] * m[1] + centre[1] * m[5] + centre[2] * m[9] + m[13];
                    const float lz = centre[0] * m[2] + centre[1] * m[6] + centre[2] * m[10] + m[14];
                    const float offset = light.m_Left[3] > 0.0f ? light.m_Left[3] : m_ConfigTailOffset;
                    if (lz - offset + radius < -0.3f || lz - offset - radius > m_ConfigTailReach * 6.0f || std::abs( ly ) - radius > 8.4f)
                        continue;
                }
                std::memcpy( constants.m_RearLeft[rear], light.m_Left.data(), sizeof( constants.m_RearLeft[rear] ) );
                std::memcpy( constants.m_RearRight[rear], light.m_Right.data(), sizeof( constants.m_RearRight[rear] ) );
                std::memcpy( constants.m_RearViewToLight[rear], m, sizeof( constants.m_RearViewToLight[rear] ) );
                ++rear;
            }
            constants.m_Rear[0] = rear;
        }

        // Fog of the main view's world draws for the ambient occlusion ('[AmbientOcclusion] FogFade'): the first fogged draw
        // of the run (the track fog is the same for all of them). Mode 0 without the game's table is vertex fog the game
        // computed itself, it cannot be followed over the depth.
        if (((m_ConfigAo && m_ConfigAoFogFade) || m_ConfigSun != 0 || WaterTrackOn()) && m_AoFogMode < 0 && m_QueueList > 0 && m_ReflViewIsMain && constants.m_Flags[0] != 0 &&
            !flat_draw && !m_BackPass)
        {
            const int mode = static_cast<int>(constants.m_FogParams[3]);
            if (mode != 0 || m_FogTableActive)
            {
                m_AoFogMode = mode;
                m_AoFogParams[0] = constants.m_FogParams[0];
                m_AoFogParams[1] = constants.m_FogParams[1];
                m_AoFogParams[2] = constants.m_FogParams[2];
                m_AoFogParams[3] = constants.m_Weather2[0];
                m_AoFogTable = m_FogTable;
            }
        }

        // Soft particles (PLAN.md 11.14a): draws of RGenericParticleSystem::Draw (m_ParticleDraw) fade towards what lies
        // behind them; the depth is packed once per frame and view (PackStencil) before the first of them.
        constants.m_Extra[1] = 0;
        constants.m_Extra[2] = 0;
        m_SoftThisDraw = false;
        if (m_ParticleDraw && m_ConfigSoftDistance > 0.0f && !m_BackPass && m_EdgePass == 0 && !m_ShorePass && EnsureSoftDepth())
        {
            constants.m_Extra[1] = std::max( 1, static_cast<int>(m_ConfigSoftDistance * 1000.0f + 0.5f) );
            constants.m_Extra[2] = render[rs::SRCBLEND] == 2 ? 1 : 0;
            m_SoftThisDraw = true;
            ++m_SoftDraws;
        }
        if (m_ParticleDraw && m_SpriteLightWanted)
            SetSpriteLight( constants );
        if (m_GaugeDraw != 0)
            GaugeConstants( constants );

        // Projected headlight overlays share depth with the underlying road geometry (upstream caaa305).
        // Not on car parts: their 64x64 window textures matched too, the bias put them in front of the car reflection (B34).
        const bool projected_candidate = !m_BackPass && m_CarLodMask == 0 && render[rs::ZENABLE] != 0 &&
            render[rs::ZWRITEENABLE] != 0 && render[rs::ALPHABLENDENABLE] != 0 &&
            render[rs::ZFUNC] == 4 && render[rs::STENCILENABLE] == 0 &&
            m_Bound[0] != nullptr && m_Bound[1] == nullptr &&
            m_Bound[0]->m_Width == 64 && m_Bound[0]->m_Height == 64;
        // The depth for the vertex shader (SceneDepth). A float depth buffer takes the bias of the rasterizer as a share of the
        // depth, so the fixed shifts (in steps of 24 bit) go in here: overlays 8 steps nearer, added back faces 64 behind.
        constants.m_Extra[3] = static_cast<std::int32_t>(AsBits( m_ReversedZ ? m_DepthScale : 0.0f ));
        constants.m_Rear[3] = static_cast<std::int32_t>(AsBits( m_ReversedZ ? m_DepthOffset : 0.0f ));
        constants.m_Rear[2] = static_cast<std::int32_t>(AsBits( m_BackPass ? -64.0f / 16777216.0f : projected_candidate ? 8.0f / 16777216.0f : 0.0f ));

        // '[SunShadows] NewLight': draws of the track take the light drawn for the view (TrackSun). Lamps, the water and additive
        // things keep their own; the painted shadows fade.
        const bool track_light = m_TrackLitBatch != 0 && TrackLightReady() && m_CarLodMask == 0 && !flat_draw && !m_ParticleDraw && !m_SkidDraw &&
            render[rs::ZENABLE] != 0 && !IsWaterTexture() &&
            (render[rs::ALPHABLENDENABLE] == 0 || (render[rs::SRCBLEND] == 5 && render[rs::DESTBLEND] == 6));
        constants.m_HeadHigh[3] = !track_light ? 0.0f : m_NightWhole ? (m_TrackLitBatch == 1 ? 3.0f : -m_NightWholeShare) :
            m_NightLamps ? (m_TrackLitBatch == 1 ? 2.0f : 0.0f) : m_TrackLitBatch == 1 ? 1.0f : -m_ConfigSunNewLight;
        // Skid marks in grass and dirt ('[World] SkidMarkSoil'): torn up earth, in the light of the ground they lie on.
        if (m_SkidDraw && m_ConfigSkidSoil && m_CarLodMask == 0)
        {
            constants.m_Flags[3] |= 4;
            if (TrackLightReady() && (!m_NightLamps || m_NightWhole))
                constants.m_HeadHigh[3] = 4.0f;
        }

        UploadDrawConstants( &constants, sizeof( constants ) );

        // Water reflections (B15): the mirrored copy draws without headlight model and without edge split.
        if (m_ReflCapture)
        {
            DrawConstants kept = constants;
            kept.m_Head[0] = 0.0f;
            kept.m_Extra[1] = 0; // no soft particles: the packed depth is of the frame, not of the reflection
            kept.m_Extra[2] = 0;
            kept.m_HeadHigh[3] = 0.0f; // the light of the track is drawn for the frame, not for the reflection
            kept.m_Weather[0] = std::max( kept.m_Weather[0], 0.0f ); // the mirrored vertices bring no light of the track
            kept.m_Debug[1] = 0.0f;
            const auto * bytes = reinterpret_cast<const std::uint8_t *>(&kept);
            m_ReflConstants.assign( bytes, bytes + sizeof( kept ) );
        }

        // Blend. The light cone of a lamp in the air (Car_DrawLampFlare, call 0x43D7D2, doc/re/KEGEL-ALTTAB.md A) comes alpha
        // blended with a dark lamp colour: over a road lit behind it, it darkened the road, seen at its edges and as dark
        // lanes in front of oncoming cars. Light in the air only adds ('[World] LightConeAdd'): destination factor one, the
        // same as before over a dark background.
        if (m_LampStreakDraw)
            m_LampStreakBlend = (render[rs::ALPHABLENDENABLE] != 0 ? 1u << 16 : 0u) | (render[rs::DESTBLEND] & 0xFF) << 8 | (render[rs::SRCBLEND] & 0xFF);
        const bool alpha_blended = render[rs::ALPHABLENDENABLE] != 0 && render[rs::SRCBLEND] == 5 && render[rs::DESTBLEND] == 6;
        if (m_LightConeDraw && !m_LightConeLogged)
        {
            m_LightConeLogged = true;
            Log( "Light cone of a lamp: blend %u source %u destination %u, texture %s, %u vertices%s", static_cast<unsigned>(render[rs::ALPHABLENDENABLE]),
                static_cast<unsigned>(render[rs::SRCBLEND]), static_cast<unsigned>(render[rs::DESTBLEND]), m_Bound[0] != nullptr ? "yes" : "none",
                static_cast<unsigned>(m_BatchVertices.size()), alpha_blended && m_ConfigLightConeAdd ? " -> added" : "" );
        }
        const bool streak_add = alpha_blended && m_LightConeDraw && m_ConfigLightConeAdd;
        const std::uint64_t blend_key = static_cast<std::uint64_t>(render[rs::ALPHABLENDENABLE] != 0) | (static_cast<std::uint64_t>(m_EdgePass == 3) << 32) |
            (static_cast<std::uint64_t>(render[rs::SRCBLEND] & 0xFF) << 8) |
            (static_cast<std::uint64_t>(render[rs::DESTBLEND] & 0xFF) << 16) | (static_cast<std::uint64_t>(m_SkyEdgeDraw) << 40) |
            (static_cast<std::uint64_t>(m_SkyEdgeDraw && m_SkyEdgeFlatDraw) << 41) | (static_cast<std::uint64_t>(streak_add) << 42) |
            (static_cast<std::uint64_t>(m_LayerThisDraw) << 43);

        auto & blend = m_Blends[blend_key];

        if (!blend)
        {
            D3D11_BLEND_DESC desc = {};
            auto & target = desc.RenderTarget[0];
            std::uint32_t source_blend = render[rs::SRCBLEND];
            std::uint32_t destination_blend = render[rs::DESTBLEND];

            // BOTHSRCALPHA and BOTHINVSRCALPHA set both factors
            if (source_blend == 12)
            {
                source_blend = 5;
                destination_blend = 6;
            }
            else if (source_blend == 13)
            {
                source_blend = 6;
                destination_blend = 5;
            }
            if (streak_add)
                destination_blend = 2;

            target.BlendEnable = render[rs::ALPHABLENDENABLE] != 0;
            // Alpha to coverage (AlphaEdgeFix = 3): the alpha picks the covered samples of the MSAA target, no blending on top.
            if (m_EdgePass == 3)
            {
                desc.AlphaToCoverageEnable = TRUE;
                target.BlendEnable = FALSE;
            }
            target.SrcBlend = ToBlend( source_blend, false );
            target.DestBlend = ToBlend( destination_blend, false );
            target.BlendOp = D3D11_BLEND_OP_ADD;
            target.SrcBlendAlpha = ToBlend( source_blend, true );
            target.DestBlendAlpha = ToBlend( destination_blend, true );
            target.BlendOpAlpha = D3D11_BLEND_OP_ADD;
            target.RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL;
            // '[Dx11] SkyEdgeFill' (B32): alpha = share of the clear colour left, it only shrinks by the destination factor
            // (opaque: 0, alpha blended: times 1 - alpha, additive: unchanged).
            if (m_SkyEdgeDraw)
            {
                if (!target.BlendEnable)
                {
                    target.BlendEnable = TRUE;
                    target.SrcBlend = D3D11_BLEND_ONE;
                    target.DestBlend = D3D11_BLEND_ZERO;
                    target.DestBlendAlpha = D3D11_BLEND_ZERO;
                }
                target.SrcBlendAlpha = D3D11_BLEND_ZERO;
                // The flat plane: share 1 again (its alpha, vertex alpha 255 without texture).
                if (m_SkyEdgeFlatDraw)
                {
                    target.SrcBlendAlpha = D3D11_BLEND_ONE;
                    target.DestBlendAlpha = D3D11_BLEND_ZERO;
                }
            }
            if (m_LayerThisDraw)
                ParticleLayer::LayerAlpha( target, destination_blend == 2 );
            m_Device->CreateBlendState( &desc, blend.Put() );
        }

        const float factor[4] = {};
        m_Context->OMSetBlendState( blend.Get(), factor, PartSampleMask() );

        // Shore pass (B15): stencil only, no colour.
        if (m_ShorePass)
        {
            if (!m_ReflNoColour)
            {
                D3D11_BLEND_DESC desc = {};
                desc.RenderTarget[0].RenderTargetWriteMask = 0;
                m_Device->CreateBlendState( &desc, m_ReflNoColour.Put() );
            }
            m_Context->OMSetBlendState( m_ReflNoColour.Get(), factor, 0xFFFFFFFF );

            // 'ReflectionDebug = 2': the marked shore part in green.
            if (m_ConfigReflectionDebug == 2)
            {
                if (!m_ReflShoreDebug)
                {
                    D3D11_BLEND_DESC desc = {};
                    desc.RenderTarget[0].BlendEnable = TRUE;
                    desc.RenderTarget[0].SrcBlend = D3D11_BLEND_BLEND_FACTOR;
                    desc.RenderTarget[0].DestBlend = D3D11_BLEND_ZERO;
                    desc.RenderTarget[0].BlendOp = D3D11_BLEND_OP_ADD;
                    desc.RenderTarget[0].SrcBlendAlpha = D3D11_BLEND_ONE;
                    desc.RenderTarget[0].DestBlendAlpha = D3D11_BLEND_ZERO;
                    desc.RenderTarget[0].BlendOpAlpha = D3D11_BLEND_OP_ADD;
                    desc.RenderTarget[0].RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL;
                    m_Device->CreateBlendState( &desc, m_ReflShoreDebug.Put() );
                }
                const float green[4] = { 0.0f, 1.0f, 0.0f, 1.0f };
                m_Context->OMSetBlendState( m_ReflShoreDebug.Get(), green, 0xFFFFFFFF );
            }
        }

        // Depth and stencil.
        bool depth_enable = render[rs::ZENABLE] != 0;
        bool depth_write = render[rs::ZWRITEENABLE] != 0 && m_EdgePass != 2 && !m_TrackBeam;
        std::uint32_t depth_func = render[rs::ZFUNC];

        // '[Dx11] TestDraw' (BUGS.md B21): opaque triangles drawn without full depth test and write.
        if (m_ConfigTestDraw > 0 && m_BatchPrimitive == Primitive::TRIANGLES && render[rs::ALPHABLENDENABLE] == 0 && m_EdgePass == 0 &&
            !m_BackPass && (!depth_enable || !depth_write || depth_func == 8))
        {
            const std::uint32_t hash = m_Bound[0] != nullptr ? m_Bound[0]->m_Hash : 0;
            const std::uint64_t key = static_cast<std::uint64_t>(hash) | (static_cast<std::uint64_t>(depth_enable) << 32) |
                (static_cast<std::uint64_t>(depth_write) << 33) | (static_cast<std::uint64_t>(depth_func & 15) << 34);

            if (m_LoggedNoDepth.size() < 200 && m_LoggedNoDepth.insert( key ).second)
                Log( "B21 opaque draw without depth: texture %08X z %d zwrite %d zfunc %u, %u triangles", hash, depth_enable ? 1 : 0,
                    depth_write ? 1 : 0, depth_func, static_cast<unsigned>(m_BatchIndices.size() / 3) );

            if (m_ConfigTestDraw == 1)
            {
                depth_enable = true;
                depth_write = true;
                depth_func = 4; // LESSEQUAL
            }
        }

        // The depth packed for the particles is old now.
        if (depth_enable && depth_write && !m_ParticleDraw)
            m_SoftPackFlip = 0xFFFFFFFFu;

        // Water reflections (B15): inside the render queue the water writes stencil bit 1, every solid draw in front
        // of it clears it again, so the reflection only lands on visible water.
        // Wet road (16.2b/c): road draws also set the value 8; opaque draws, car parts and water clear it. Blended things of the
        // track (markings, head light overlays) keep it, the pass itself leaves out what does not lie flat.
        // 1 solid, 2 water, 3 wet road, 4 solid that keeps the road mark, 5 only on marked road (lamp reflection).
        int water_stencil = 0;
        if ((m_ConfigReflections || m_WetReflectOn) && m_QueueList > 0 && m_MirrorVs && m_ReflCompositePs && render[rs::STENCILENABLE] == 0 && depth_enable &&
            m_BatchPrimitive == Primitive::TRIANGLES)
        {
            if (IsWaterTexture() || m_ShorePass)
                water_stencil = 2;
            // Only solid things in front of the water: opaque, or blended while writing depth (boat, cars).
            // Overlays without depth writing (shore fade, shadows) keep the mask, they lie on the water.
            else if (render[rs::ALPHABLENDENABLE] == 0 || render[rs::ZWRITEENABLE] != 0)
                water_stencil = 1;

            if (water_stencil == 1 && m_WetReflectOn)
            {
                if (constants.m_Wet[1] > 0.5f && constants.m_Wet[1] < 1.5f)
                {
                    water_stencil = 3;
                    ++m_WetRoadDraws;
                }
                else if (render[rs::ALPHABLENDENABLE] != 0 && m_CarLodMask == 0)
                    water_stencil = 4;
            }
        }

        // B55: the reflection of a lamp on the wet road is one flat quad towards the camera. Past the edge of the road it hangs in
        // the air or in front of a slope, seen from far below the lamp. It only belongs on the road.
        if (m_LampStreakDraw && !m_ConfigLampStreakTest && m_WetReflectOn && m_WetRoadDraws > 0 && m_QueueList > 0 && render[rs::STENCILENABLE] == 0)
        {
            water_stencil = 5;
            if (!m_LampStreakRoadLogged)
            {
                m_LampStreakRoadLogged = true;
                Log( "Lamp reflections on the road: only on marked road pixels (B55)" );
            }
        }

        const std::uint64_t depth_key = (static_cast<std::uint64_t>(water_stencil) << 40) |
            static_cast<std::uint64_t>(depth_enable) | (static_cast<std::uint64_t>(depth_write) << 1) |
            (static_cast<std::uint64_t>(depth_func & 15) << 2) |
            (static_cast<std::uint64_t>(render[rs::STENCILENABLE] != 0) << 6) |
            (static_cast<std::uint64_t>(render[rs::STENCILFUNC] & 15) << 7) |
            (static_cast<std::uint64_t>(render[rs::STENCILFAIL] & 15) << 11) |
            (static_cast<std::uint64_t>(render[rs::STENCILZFAIL] & 15) << 15) |
            (static_cast<std::uint64_t>(render[rs::STENCILPASS] & 15) << 19) |
            (static_cast<std::uint64_t>(render[rs::STENCILMASK] & 0xFF) << 23) |
            (static_cast<std::uint64_t>(render[rs::STENCILWRITEMASK] & 0xFF) << 31);

        auto & depth = m_DepthStates[depth_key];

        if (!depth)
        {
            D3D11_DEPTH_STENCIL_DESC desc = {};
            desc.DepthEnable = depth_enable;
            desc.DepthWriteMask = depth_enable && depth_write ? D3D11_DEPTH_WRITE_MASK_ALL : D3D11_DEPTH_WRITE_MASK_ZERO;
            desc.DepthFunc = BufferCompare( ToCompare( depth_func ) );
            desc.StencilEnable = render[rs::STENCILENABLE] != 0;
            desc.StencilReadMask = static_cast<UINT8>(render[rs::STENCILMASK] & 0xFF);
            desc.StencilWriteMask = static_cast<UINT8>(render[rs::STENCILWRITEMASK] & 0xFF);
            desc.FrontFace.StencilFunc = ToCompare( render[rs::STENCILFUNC] );
            desc.FrontFace.StencilFailOp = ToStencilOp( render[rs::STENCILFAIL] );
            desc.FrontFace.StencilDepthFailOp = ToStencilOp( render[rs::STENCILZFAIL] );
            desc.FrontFace.StencilPassOp = ToStencilOp( render[rs::STENCILPASS] );
            if (water_stencil == 5)
            {
                desc.StencilEnable = TRUE;
                desc.StencilReadMask = 8;
                desc.StencilWriteMask = 0;
                desc.FrontFace.StencilFunc = D3D11_COMPARISON_EQUAL;
                desc.FrontFace.StencilFailOp = D3D11_STENCIL_OP_KEEP;
                desc.FrontFace.StencilDepthFailOp = D3D11_STENCIL_OP_KEEP;
                desc.FrontFace.StencilPassOp = D3D11_STENCIL_OP_KEEP;
            }
            else if (water_stencil != 0)
            {
                // Water sets bit 1; solid draws clear it and set bit 2, so stencil 0 stays where only the sky is.
                // Solid draws without depth writing (B21) also set bit 3: the depth there is of what lies behind.
                desc.StencilEnable = TRUE;
                desc.StencilReadMask = 1;
                desc.StencilWriteMask = water_stencil == 2 ? 9 : water_stencil == 4 ? 7 : 15;
                desc.FrontFace.StencilFunc = D3D11_COMPARISON_ALWAYS;
                desc.FrontFace.StencilFailOp = D3D11_STENCIL_OP_KEEP;
                desc.FrontFace.StencilDepthFailOp = D3D11_STENCIL_OP_KEEP;
                desc.FrontFace.StencilPassOp = D3D11_STENCIL_OP_REPLACE;
            }
            desc.BackFace = desc.FrontFace;
            m_Device->CreateDepthStencilState( &desc, depth.Put() );
        }

        m_Context->OMSetDepthStencilState( depth.Get(), water_stencil == 5 ? 8u : water_stencil != 0 ? (water_stencil == 2 ? 1u : (depth_write ? 2u : 6u) | (water_stencil == 3 ? 8u : 0u)) : render[rs::STENCILREF] & 0xFF );

        // Rasterizer, D3D7 culls by screen winding like D3D11 with clockwise front faces.
        std::uint32_t cull_mode = render[rs::CULLMODE];

        if (m_BackPass)
        {
            // Keep only the faces the game culls.
            cull_mode = cull_mode == 2 ? 3u : 2u;
        }

        const bool wireframe = render[rs::FILLMODE] == 2 || m_ConfigTestDraw == 2;
        const std::uint64_t raster_key = static_cast<std::uint64_t>(cull_mode & 3) |
            (static_cast<std::uint64_t>(wireframe) << 2) | (static_cast<std::uint64_t>(m_BackPass) << 3) |
            (static_cast<std::uint64_t>(projected_candidate) << 4);

        auto & raster = m_Rasters[raster_key];

        if (!raster)
        {
            D3D11_RASTERIZER_DESC desc = {};
            desc.FillMode = wireframe ? D3D11_FILL_WIREFRAME : D3D11_FILL_SOLID;
            const std::uint32_t cull = cull_mode;
            desc.CullMode = cull == 2 ? D3D11_CULL_FRONT : (cull == 3 ? D3D11_CULL_BACK : D3D11_CULL_NONE);
            desc.FrontCounterClockwise = FALSE;
            desc.DepthClipEnable = TRUE;
            desc.DepthBias = projected_candidate && !m_ReversedZ ? -8 : 0;
            desc.ScissorEnable = TRUE;

            if (m_BackPass)
            {
                // Behind a coplanar front face of the same depth, about 4e-6 plus the slope.
                desc.DepthBias = m_ReversedZ ? 0 : 64;
                desc.SlopeScaledDepthBias = m_ReversedZ ? -1.0f : 1.0f;
            }

            m_Device->CreateRasterizerState( &desc, raster.Put() );
        }

        FrameLog::Timer bind_timer( m_FrameLog, kTimerBind );
        m_Context->RSSetState( raster.Get() );

        D3D11_VIEWPORT viewport = { 0, 0, static_cast<float>(m_RenderWidth), static_cast<float>(m_RenderHeight), 0, 1 };
        D3D11_RECT scissor = ScaledClip();
        if (m_LayerThisDraw)
        {
            viewport = m_ParticleLayer.m_Layer->Viewport();
            scissor = m_ParticleLayer.m_Layer->Rect( scissor );
        }
        m_Context->RSSetViewports( 1, &viewport );
        m_Context->RSSetScissorRects( 1, &scissor );

        ID3D11RenderTargetView * target = m_LayerThisDraw ? m_ParticleLayer.m_Layer->Target() : m_FrameView.Get();
        m_Context->OMSetRenderTargets( 1, &target, m_LayerThisDraw ? m_ParticleLayer.m_Layer->DepthTarget() : m_DepthView.Get() );

        m_Context->IASetInputLayout( m_SceneLayout.Get() );
        UINT stride = sizeof( TlVertex );
        UINT offset = 0;
        ID3D11Buffer * vertex_buffer = m_VertexBuffer.Get();
        m_Context->IASetVertexBuffers( 0, 1, &vertex_buffer, &stride, &offset );
        m_Context->IASetIndexBuffer( m_IndexBuffer.Get(), DXGI_FORMAT_R16_UINT, 0 );
        m_Context->VSSetShader( m_SceneVs.Get(), nullptr, 0 );
        // No alpha test and no edge pass: nothing in the shader can discard this draw, so the depth test may run before it.
        const bool early_depth = m_ScenePsEarly && m_ConfigEarlyZ != 0 && m_EdgePass == 0 && !m_ShorePass && CannotDiscard( constants );
        const bool only_sprite = m_LayerThisDraw && m_ScenePsSprite && OnlySprite( constants );
        m_Context->PSSetShader( only_sprite ? m_ScenePsSprite.Get() : early_depth ? m_ScenePsEarly.Get() : m_ScenePs.Get(), nullptr, 0 );
        BindDrawConstants();

        ID3D11ShaderResourceView * views[MAX_STAGES] = {};
        ID3D11SamplerState * samplers[MAX_STAGES] = {};

        for (int stage = 0; stage < MAX_STAGES; ++stage)
        {
            if (m_Bound[static_cast<std::size_t>( stage )] != nullptr)
            {
                views[stage] = m_Bound[static_cast<std::size_t>( stage )]->m_View.Get();
            }

            samplers[stage] = GetSampler( stage );
        }

        m_Context->PSSetShaderResources( 0, MAX_STAGES, views );
        m_Context->PSSetSamplers( 0, MAX_STAGES, samplers );

        // Headlight map at t2 / s2, '[Dx11] Headlights'.
        ID3D11ShaderResourceView * head_view = m_HeadMapView.Get();
        ID3D11SamplerState * head_sampler = m_HeadSampler.Get();
        m_Context->PSSetShaderResources( 2, 1, &head_view );
        m_Context->PSSetSamplers( 2, 1, &head_sampler );

        // Soft particles: the packed depth at t3, only while a particle draw reads it (PackStencil writes the target).
        ID3D11ShaderResourceView * soft_view = m_SoftThisDraw ? m_ReflMaskDepthSrv.Get() : nullptr;
        if (m_SoftThisDraw && m_LayerThisDraw && m_ParticleLayer.m_Layer->Half())
            soft_view = m_ParticleLayer.m_Layer->HalfScene();
        m_Context->PSSetShaderResources( 3, 1, &soft_view );

        // The new light of the track at t5.
        ID3D11ShaderResourceView * track_view = constants.m_HeadHigh[3] > 0.0f ? m_TrackLight : nullptr;
        m_Context->PSSetShaderResources( 5, 1, &track_view );
        BindLooseLight( constants.m_HeadHigh[3] > 0.0f );

        bind_timer.Stop();
        frame_timer.Stop();
    }

    // Depth for the soft particles: sample 0 of the depth buffer as z (R32F), packed by PackStencil once per frame and
    // view (the rear view mirror draws its own scene into its rectangle afterwards).
    bool Driver::EnsureSoftDepth()
    {
        if (m_SoftPackFlip == m_FlipCount && m_SoftPackClip.left == m_Clip.left && m_SoftPackClip.top == m_Clip.top &&
            m_SoftPackClip.right == m_Clip.right && m_SoftPackClip.bottom == m_Clip.bottom)
            return m_SoftPackOk;

        ID3D11ShaderResourceView * none = nullptr;
        m_Context->PSSetShaderResources( 3, 1, &none );
        m_Context->IASetPrimitiveTopology( D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST );
        m_SoftPackOk = PackStencil() && m_ReflMaskDepthSrv;
        m_SoftPackFlip = m_FlipCount;
        m_SoftPackClip = m_Clip;
        ++m_SoftPacks;
        if (m_SoftPacks == 1)
            Log( "Soft particles (11.14a): depth %s, fade over %.2f m", m_SoftPackOk ? "packed" : "NOT packed, off", m_ConfigSoftDistance );
        return m_SoftPackOk;
    }
}
