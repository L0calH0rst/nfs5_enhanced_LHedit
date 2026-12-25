// driver_weather.cpp – Rain and snow, cloud layers, wet surfaces and drops on cars.
// Part of the Driver class (driver.h); shared helpers are in driver_internal.h.

#include "driver_internal.h"

namespace dx11z
{
    bool Driver::OnPrecipDraw(
        int kind,
        const void * precipitation,
        bool begin
    )
    {
        // Own batches inside the mark: what is pending belongs to the draws before it.
        Flush();
        EndParticleLayer(); // rain and snow come over the smoke, and drops show what is behind them
        if (!begin)
        {
            m_PrecipMark = 0;
            const ULONGLONG now = ::GetTickCount64();
            if (now >= m_PrecipNextReport && (m_PrecipStats[0].m_Marks + m_PrecipStats[1].m_Marks) > 0)
            {
                m_PrecipNextReport = now + 10000;
                static const char * const names[2] = { "rain", "snow" };
                for (int k = 0; k < 2; ++k)
                {
                    PrecipStats & s = m_PrecipStats[k];
                    if (s.m_MarksWithParticles == 0)
                        continue;
                    char hashes[64] = {};
                    for (int h = 0; h < s.m_HashCount; ++h)
                        std::snprintf( hashes + std::strlen( hashes ), sizeof( hashes ) - std::strlen( hashes ), "%s%08X", h ? "," : "",
                            static_cast<unsigned>(s.m_Hashes[h]) );
                    Log( "Precipitation %s: own draws %llu (%llu particles each on average); "
                        "marks %llu (with particles %llu, most %d), game draws inside %llu, vertices %llu, indices %llu, "
                        "textures %s, blend %u (%u/%u), z enable %u write %u func %u, cull %u, fog %u, queue list %d, primitive %d, "
                        "diffuse %08X, box x %.0f..%.0f y %.0f..%.0f, rhw %.4f..%.4f, z %.4f..%.4f",
                        names[k], static_cast<unsigned long long>(m_PrecipOwn[k]),
                        static_cast<unsigned long long>(m_PrecipOwn[k] ? m_PrecipOwnInstances[k] / m_PrecipOwn[k] : 0),
                        static_cast<unsigned long long>(s.m_Marks), static_cast<unsigned long long>(s.m_MarksWithParticles),
                        s.m_ParticlesMax, static_cast<unsigned long long>(s.m_Draws), static_cast<unsigned long long>(s.m_Vertices),
                        static_cast<unsigned long long>(s.m_Indices), s.m_HashCount ? hashes : "-", s.m_Blend, s.m_Src, s.m_Dst,
                        s.m_ZEnable, s.m_ZWrite, s.m_ZFunc, s.m_Cull, s.m_Fog, s.m_QueueList, s.m_Primitive,
                        static_cast<unsigned>(s.m_Diffuse), s.m_Box[0], s.m_Box[2], s.m_Box[1], s.m_Box[3], s.m_Rhw[0], s.m_Rhw[1],
                        s.m_Z[0], s.m_Z[1] );
                }
                if (m_PrecipBackCopies + m_PrecipBackSkipped > 0)
                    Log( "Precipitation rain (16.4e): frame copies %llu, skipped %llu (another target bound: light grey streaks)",
                        static_cast<unsigned long long>(m_PrecipBackCopies), static_cast<unsigned long long>(m_PrecipBackSkipped) );
                m_PrecipBackCopies = m_PrecipBackSkipped = 0;
                // 16.4f: rain draws with car light, the lights used on average, and the camera in the player's light space
                // (check of the matrices: chase camera some metres behind the car, z < 0, cockpit about 0).
                if (m_PrecipOwn[0] > 0)
                {
                    const double lit = static_cast<double>(std::max<std::uint64_t>( m_PrecipLitDraws, 1 ));
                    Log( "Precipitation rain (16.4f): lit draws %llu of %llu, player light in %llu, others %.1f, tail glows %.1f on average; "
                        "eye in the player's light space %.2f %.2f %.2f", static_cast<unsigned long long>(m_PrecipLitDraws),
                        static_cast<unsigned long long>(m_PrecipOwn[0]), static_cast<unsigned long long>(m_PrecipLitPlayer),
                        static_cast<double>(m_PrecipLitOthers) / lit, static_cast<double>(m_PrecipLitRear) / lit, m_PrecipLitEye[0],
                        m_PrecipLitEye[1], m_PrecipLitEye[2] );
                }
                m_PrecipLitDraws = m_PrecipLitPlayer = m_PrecipLitOthers = m_PrecipLitRear = 0;
                m_PrecipStats[0] = PrecipStats();
                m_PrecipStats[1] = PrecipStats();
                m_PrecipOwn[0] = m_PrecipOwn[1] = 0;
                m_PrecipOwnInstances[0] = m_PrecipOwnInstances[1] = 0;
            }
            return false;
        }
        m_PrecipMark = kind;
        // Clouds (16.8): rain and snow of the track in 'Original' without '[Wet] Enabled'.
        {
            float strength = 0.0f;
            if ((kind == 1 || kind == 2) && SafeCopy( precipitation, &strength, 4 ) && strength >= 0.0f && strength <= 1.0f)
            {
                m_CloudPrecipRaw[kind - 1] = strength;
                m_CloudPrecipTick[kind - 1] = ::GetTickCount64();
            }
        }
        PrecipStats & s = m_PrecipStats[kind - 1];
        ++s.m_Marks;
        int particles = 0;
        if (SafeCopy( static_cast<const std::uint8_t *>(precipitation) + 4, &particles, 4 ) && particles > 0)
        {
            ++s.m_MarksWithParticles;
            s.m_ParticlesMax = std::max( s.m_ParticlesMax, particles );
        }
        if (m_ConfigPrecip > 0 && PrecipDrawOwn( kind, precipitation ))
        {
            m_PrecipMark = 0;
            return true;
        }
        return false;
    }

    namespace
    {
        // B49 (BUGS.md §41): the cabin of the driver's car for PrecipVS (constants 64..87, see CabinCut in shaders_weather.h), in
        // the space of the car (x right, y up, z forward, from its centre). From LfspCabin: eye = the camera in the car
        // (types 0/1 sit at drivercampos of the .tpg, 356 Speedster -0.29, 0.39, -0.22) and the half extents of the car's
        // box (Car_tObj + 0x3A8). The rest are fixed measures from the eye, chosen for the 356 Speedster of the report and
        // typical Porsche cabins, not measured per model:
        //   doors at the half width - 0.12 m (at least |eye x| + 0.25, at most + 0.6), floor at the bottom of the box,
        //   windscreen top edge 0.45 m ahead of the eye and 0.15 m above it, raked 0.8 m forward per m down, at most 1.0 m
        //   ahead of the eye (dashboard); closed: roof at the top of the box (at least eye + 0.2), rear 1.1 m behind the eye
        //   (rear window); open: top at the screen's edge, seat back 0.35 m behind the eye; with the speed (full at 25 m/s)
        //   the wind shadow rises 0.6 m per m behind the screen up to 0.45 m and reaches 1.2 m farther back.
        //   During the roof animation everything goes linearly between closed and open. Soft edge 0.06 m.
        // false: the eye lies outside the car's box (no driver's view, e.g. a changed camera), nothing is left out.
        bool PrecipCabinShape( const LfspCabinData & cabin, const float * camera_pos, int mode, float * out )
        {
            const float * e = cabin.eye;
            const float * h = cabin.half;
            for (int a = 0; a < 3; ++a)
                if (!(h[a] > 0.2f && h[a] < 5.0f))
                    return false;
            if (std::fabs( e[0] ) > h[0] || std::fabs( e[2] ) > h[2] || e[1] < -h[1] || e[1] > h[1] + 0.3f)
                return false;
            const float r = std::clamp( cabin.roof, 0.0f, 1.0f );
            const float f = std::clamp( cabin.speed / 25.0f, 0.0f, 1.0f );
            const auto lerp = []( float a, float b, float t ) { return a + (b - a) * t; };
            // Centre of the car from the camera of this draw, so the cabin sits where the view is (no lag behind it).
            for (int j = 0; j < 3; ++j)
                out[j] = camera_pos[j] - (e[0] * cabin.right[j] + e[1] * cabin.up[j] + e[2] * cabin.forward[j]);
            out[3] = static_cast<float>(mode);
            const float side = std::fabs( e[0] );
            std::memcpy( out + 4, cabin.right, sizeof( float ) * 3 );
            out[7] = std::clamp( h[0] - 0.12f, side + 0.25f, side + 0.6f );
            std::memcpy( out + 8, cabin.up, sizeof( float ) * 3 );
            out[11] = std::min( -h[1], e[1] - 0.7f );
            std::memcpy( out + 12, cabin.forward, sizeof( float ) * 3 );
            const float rear_closed = std::max( -h[2], e[2] - 1.1f );
            const float rear_open = std::max( -h[2], e[2] - 0.35f - 1.2f * f );
            out[15] = lerp( rear_closed, rear_open, r );
            const float shield_z = e[2] + 0.45f;
            const float shield_y = e[1] + 0.15f;
            out[16] = shield_z;
            out[17] = shield_y;
            out[18] = 0.8f;
            out[19] = std::min( e[2] + 1.0f, h[2] );
            const float roof_top = std::max( h[1], e[1] + 0.2f );
            out[20] = lerp( roof_top, shield_y, r );
            out[21] = r * 0.6f * f;
            out[22] = lerp( roof_top, shield_y + 0.45f * f, r );
            out[23] = 0.06f;
            return true;
        }

        // The same as CabinCut in shaders_weather.h.
        float PrecipCabinCut( const float * k, const float * world )
        {
            float d[3], q[3];
            for (int j = 0; j < 3; ++j)
                d[j] = world[j] - k[j];
            for (int a = 0; a < 3; ++a)
                q[a] = d[0] * k[4 + a * 4] + d[1] * k[4 + a * 4 + 1] + d[2] * k[4 + a * 4 + 2];
            const float top = std::min( k[20] + k[21] * std::max( k[16] - q[2], 0.0f ), k[22] );
            const float front = std::min( k[16] + std::max( k[17] - q[1], 0.0f ) * k[18], k[19] );
            const float inside = std::min( { k[7] - std::fabs( q[0] ), q[1] - k[11], top - q[1], front - q[2], q[2] - k[15] } );
            return std::clamp( inside / k[23], 0.0f, 1.0f );
        }

        std::uint32_t PrecipHash( std::uint32_t x )
        {
            x ^= x >> 16;
            x *= 0x7feb352du;
            x ^= x >> 15;
            x *= 0x846ca68bu;
            x ^= x >> 16;
            return x;
        }

        void PrecipRand3( std::uint32_t i, float * out )
        {
            for (std::uint32_t k = 0; k < 3; ++k)
                out[k] = static_cast<float>(static_cast<double>(PrecipHash( i * 3u + 1u + k )) * (1.0 / 4294967296.0));
        }

        // B49 log: the particles of one draw placed like PrecipVS (c = its constants), counted on the CPU: how many lie
        // fully in the cabin (left out), how many within 3 m of the camera and of those how many are left out.
        void PrecipCabinCount( const float * c, UINT instances, int & left_out, int & near_count, int & near_left_out )
        {
            left_out = near_count = near_left_out = 0;
            const bool snow = c[31] > 1.5f;
            const float box = c[27];
            const float t = c[39];
            float centre[3];
            for (int j = 0; j < 3; ++j)
                centre[j] = c[24 + j] + c[36 + j] * box * 0.3f;
            for (UINT i = 0; i < instances; ++i)
            {
                float r[3], r2[3];
                PrecipRand3( i, r );
                PrecipRand3( i + 7919u, r2 );
                const float scale = snow ? 0.6f + 0.7f * r2[0] : 0.85f + 0.3f * r2[0];
                float fall[3], p[3], tail[3];
                for (int j = 0; j < 3; ++j)
                {
                    fall[j] = c[40 + j] * scale;
                    const float x = (r[j] * box + fall[j] * t - centre[j]) / box;
                    p[j] = centre[j] + (x - std::floor( x ) - 0.5f) * box;
                }
                if (snow)
                {
                    const float phase = r2[1] * 6.2832f;
                    p[0] += std::sin( t * (0.7f + r2[2]) + phase ) * 0.3f;
                    p[1] += 0.3f * std::sin( t * 1.3f + phase * 2.0f ) * 0.3f;
                    p[2] += std::cos( t * (0.5f + r2[1]) + phase * 1.3f ) * 0.3f;
                }
                float dist2 = 0.0f;
                for (int j = 0; j < 3; ++j)
                {
                    tail[j] = p[j] - (fall[j] - c[44 + j]) * c[43];
                    dist2 += (p[j] - c[24 + j]) * (p[j] - c[24 + j]);
                }
                const bool gone = std::max( PrecipCabinCut( c + 64, p ), PrecipCabinCut( c + 64, tail ) ) >= 1.0f;
                left_out += gone ? 1 : 0;
                if (dist2 < 9.0f)
                {
                    ++near_count;
                    near_left_out += gone ? 1 : 0;
                }
            }
        }
    }

    // Own rain and snow (16.4 / 16.5). The view of the game is at the origin here (R_WeatherUpdateDraw); the precipitation
    // object keeps the camera of this frame: rows right, up, forward at + 0x85CC, position at + 0x85F0 (R_UpdatePrecipitation).
    // Strength at + 0 (rain or snow 0..1 of the sky track, after LFSP's menu and cover). false: the game draws its own.
    bool Driver::PrecipDrawOwn(
        int kind,
        const void * precipitation
    )
    {
        if (!m_PrecipVs || !m_PrecipPs || !m_FrameView)
            return false;
        const auto * object = static_cast<const std::uint8_t *>(precipitation);
        float strength = 0.0f;
        float camera[12] = {};
        if (!SafeCopy( object, &strength, 4 ) || !SafeCopy( object + 0x85CC, camera, sizeof( camera ) ))
            return false;
        for (int r = 0; r < 3; ++r)
        {
            const float length = camera[r * 3] * camera[r * 3] + camera[r * 3 + 1] * camera[r * 3 + 1] + camera[r * 3 + 2] * camera[r * 3 + 2];
            if (!(length > 0.9f && length < 1.1f))
                return false;
        }
        float clip_of_view[16] = {}, view_of_clip[16] = {}, viewport[4] = {};
        if (!ReadCamera( clip_of_view, view_of_clip, viewport ))
            return false;
        strength = std::clamp( strength, 0.0f, 1.0f );
        const float count_max = kind == 1 ? m_ConfigPrecipRain : m_ConfigPrecipSnow;
        const UINT instances = static_cast<UINT>(strength * count_max);
        if (instances == 0)
            return true; // nothing falls: the game's few particles stay away too

        // Camera velocity once per frame from its place between game steps (64 Hz).
        if (m_PrecipCamFlip != m_FlipCount)
        {
            m_PrecipCamFlip = m_FlipCount;
            int step = 0;
            SafeCopy( reinterpret_cast<const void *>(0x00606AC4), &step, 4 );
            const float * position = camera + 9;
            if (m_PrecipCamHave && step != m_PrecipCamStep)
            {
                const int steps = step - m_PrecipCamStep;
                const float dt = static_cast<float>(steps) / 64.0f;
                float velocity[3] = {};
                float speed2 = 0.0f;
                for (int j = 0; j < 3; ++j)
                {
                    velocity[j] = (position[j] - m_PrecipCamPos[j]) / std::max( dt, 1e-3f );
                    speed2 += velocity[j] * velocity[j];
                }
                const bool jump = steps < 0 || steps > 64 || speed2 > 120.0f * 120.0f;
                for (int j = 0; j < 3; ++j)
                    m_PrecipCamVel[j] = jump ? 0.0f : m_PrecipCamVel[j] + (velocity[j] - m_PrecipCamVel[j]) * std::min( 1.0f, dt * 6.0f );
            }
            std::memcpy( m_PrecipCamPos, position, sizeof( m_PrecipCamPos ) );
            m_PrecipCamStep = step;
            m_PrecipCamHave = true;
        }

        if (!m_PrecipConstants)
        {
            D3D11_BUFFER_DESC desc = {};
            desc.ByteWidth = 352; // 256 + the cabin (B49)
            desc.Usage = D3D11_USAGE_DYNAMIC;
            desc.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
            desc.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
            m_Device->CreateBuffer( &desc, nullptr, m_PrecipConstants.Put() );
        }
        if (!m_PrecipBlend)
        {
            D3D11_BLEND_DESC desc = {};
            auto & target = desc.RenderTarget[0];
            target.BlendEnable = TRUE;
            target.SrcBlend = D3D11_BLEND_SRC_ALPHA;
            target.DestBlend = D3D11_BLEND_INV_SRC_ALPHA;
            target.BlendOp = D3D11_BLEND_OP_ADD;
            target.SrcBlendAlpha = D3D11_BLEND_ZERO;
            target.DestBlendAlpha = D3D11_BLEND_ONE;
            target.BlendOpAlpha = D3D11_BLEND_OP_ADD;
            target.RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL;
            m_Device->CreateBlendState( &desc, m_PrecipBlend.Put() );
        }
        if (!m_PrecipDepth)
        {
            D3D11_DEPTH_STENCIL_DESC desc = {};
            desc.DepthEnable = TRUE;
            desc.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ZERO;
            desc.DepthFunc = BufferCompare( D3D11_COMPARISON_LESS_EQUAL );
            m_Device->CreateDepthStencilState( &desc, m_PrecipDepth.Put() );
        }
        if (!m_PrecipRaster)
        {
            D3D11_RASTERIZER_DESC desc = {};
            desc.FillMode = D3D11_FILL_SOLID;
            desc.CullMode = D3D11_CULL_NONE;
            desc.DepthClipEnable = TRUE;
            desc.ScissorEnable = TRUE;
            desc.MultisampleEnable = TRUE;
            m_Device->CreateRasterizerState( &desc, m_PrecipRaster.Put() );
        }
        if (!m_PrecipConstants || !m_PrecipBlend || !m_PrecipDepth || !m_PrecipRaster)
            return false;

        // Wind: a light breeze, in the storm '[Weather] StormDropWind' (LfspWeatherState, else its default 1.8) x 3 m/s.
        const bool storm = m_WeatherFxOn && (m_WeatherFx[15] > 3.5f);
        const float storm_wind = m_WeatherStateOn && m_WeatherState[5] > 0.0f ? m_WeatherState[5] : 1.8f;
        const float wind = 0.8f + (storm ? storm_wind * 3.0f : 0.0f);
        const bool rain = kind == 1;
        const float fall = rain ? 9.0f : 1.1f;
        const float light = m_CarWeatherLight * m_ConfigPrecipBright;
        const float flash = m_WeatherFxOn ? m_WeatherFx[14] : 0.0f;

        // B49: the cabin of the driver's car (LFSP LfspCabin), asked at each draw: the rear view mirror pass draws the
        // precipitation with its own camera and stays as it was, like every camera outside the car.
        LfspCabinData cabin = {};
        bool cabin_on = false;
        bool cabin_eye_outside = false;
        if (m_ConfigPrecipCabin > 0)
        {
            static LfspExport<LfspCabinFn> cabin_export( "LfspCabin" );
            LfspCabinFn cabin_fn = nullptr;
            if (cabin_export.Get( cabin_fn ))
                Log( "Precipitation cabin (B49): LFSP export LfspCabin %s", cabin_fn != nullptr ? "found" : "not available (lfsp.asi before v9x)" );
            cabin_on = cabin_fn != nullptr && cabin_fn( &cabin ) != 0 && cabin.version >= 1;
        }

        // The frame behind the rain (16.4e): copied once per frame, only while it is the frame target that is drawn to.
        const bool refract = rain && m_ConfigPrecipRefract > 0 && PrecipCopyBack();

        D3D11_MAPPED_SUBRESOURCE mapped = {};
        if (FAILED( m_Context->Map( m_PrecipConstants.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped ) ))
            return false;
        float c[88] = {};
        c[2] = 1.0f / static_cast<float>(std::max( m_Width, 1 ));
        c[3] = 1.0f / static_cast<float>(std::max( m_Height, 1 ));
        std::memcpy( c + 4, viewport, sizeof( viewport ) );
        std::memcpy( c + 8, clip_of_view, sizeof( clip_of_view ) );
        std::memcpy( c + 24, camera + 9, sizeof( float ) * 3 );
        c[27] = rain ? 22.0f : 26.0f; // box
        std::memcpy( c + 28, camera, sizeof( float ) * 3 );
        c[31] = static_cast<float>(kind);
        std::memcpy( c + 32, camera + 3, sizeof( float ) * 3 );
        c[35] = strength;
        std::memcpy( c + 36, camera + 6, sizeof( float ) * 3 );
        c[39] = static_cast<float>(static_cast<double>(::GetTickCount64() % 3600000ull) / 1000.0);
        c[40] = wind * 0.94f * (rain ? 1.0f : 0.8f);
        c[41] = -fall;
        c[42] = wind * 0.34f * (rain ? 1.0f : 0.8f);
        c[43] = rain ? 0.035f : 0.02f; // exposure
        std::memcpy( c + 44, m_PrecipCamVel, sizeof( m_PrecipCamVel ) );
        c[47] = rain ? 0.0035f : 0.018f; // width
        // Rain (16.4c, 2026-12-10): at 0.28 opacity and 1 px the streaks changed a pixel by about 1/255 and were not seen at
        // PrecipBright 0.9; at PrecipBright 4 they were visible and soft. Then light grey 0.9, opacity 0.6 x PrecipBright,
        // at least 1.5 px per 1080 lines, far streaks less faint (snow unchanged).
        // 16.4e (2026-12-15, "visible but very sharp"): opacity '[Weather] PrecipOpacity' (0.35) x PrecipBright, a soft
        // cross section widened near and far with the same water, the colour from the frame behind (PrecipRefract).
        const float lines = std::max( 1.0f, static_cast<float>(m_Height) / 1080.0f );
        c[48] = (rain ? 1.0f : 0.92f) * light;
        c[49] = (rain ? 1.02f : 0.94f) * light;
        c[50] = (rain ? 1.06f : 1.0f) * light;
        c[51] = std::min( (rain ? m_ConfigPrecipOpacity : 0.75f) * m_ConfigPrecipBright, 1.0f );
        c[52] = flash;
        c[53] = rain ? 1.5f * lines : 1.5f; // least width in pixels
        c[54] = rain ? 2.5f : 0.6f; // longest streak
        if (rain)
        {
            c[56] = m_ConfigPrecipNearBlur * lines;
            c[57] = 1.0f / m_ConfigPrecipFocus;
            c[58] = m_ConfigPrecipFarBlur * lines;
            c[59] = m_ConfigPrecipFarFade;
        }
        if (refract)
        {
            D3D11_TEXTURE2D_DESC back = {};
            m_PrecipBack->GetDesc( &back );
            c[0] = 1.0f / static_cast<float>(std::max( back.Width, 1u ));
            c[1] = 1.0f / static_cast<float>(std::max( back.Height, 1u ));
            c[60] = 1.0f;
            c[61] = m_ConfigPrecipRefractLift;
            c[62] = m_ConfigPrecipRefractLight;
        }
        if (cabin_on && !PrecipCabinShape( cabin, camera + 9, m_ConfigPrecipCabin, c + 64 ))
        {
            cabin_on = false;
            cabin_eye_outside = true;
        }
        std::memcpy( mapped.pData, c, sizeof( c ) );
        m_Context->Unmap( m_PrecipConstants.Get(), 0 );

        // B49 log every 10 s (not from the mirror pass): camera, roof and the share of the particles left out.
        if (m_ConfigPrecipCabin > 0)
        {
            ++m_PrecipCabinPasses[cabin_on ? 0 : (cabin.reasons & 4u) ? 1 : 2];
            const ULONGLONG now = ::GetTickCount64();
            if ((cabin.reasons & 4u) == 0 && now - m_PrecipCabinLogTick >= 10000)
            {
                m_PrecipCabinLogTick = now;
                int left_out = 0, near_count = 0, near_left_out = 0;
                if (cabin_on)
                    PrecipCabinCount( c, instances, left_out, near_count, near_left_out );
                static const char * const roof_from[] = { "nothing known, closed", "roof animation", "noroof", "race part 41", "Targa panel" };
                char why[96] = {};
                if (cabin_eye_outside)
                    std::snprintf( why, sizeof( why ), "eye outside the car" );
                else if (!cabin_on)
                    std::snprintf( why, sizeof( why ), "%s%s%s%s%s%s", (cabin.reasons & 1u) ? "menu " : "",
                        (cabin.reasons & 2u) ? "camera outside " : "", (cabin.reasons & 8u) ? "Freecam " : "",
                        (cabin.reasons & 16u) ? "Cinematic " : "", (cabin.reasons & 32u) ? "no car " : "",
                        cabin.version == 0 ? "no LfspCabin" : "" );
                Log( "Precipitation cabin (B49): %s %s, camera type %d, roof %.2f (%s), %.0f km/h, eye %.2f %.2f %.2f, half %.2f %.2f %.2f; "
                    "left out %d of %d particles (%.2f %%), within 3 m %d of %d; draws driver's view %llu, mirror %llu, other %llu",
                    rain ? "rain" : "snow", cabin_on ? "driver's view" : why, cabin.cameraType, cabin.roof,
                    roof_from[std::clamp( cabin.roofSource, 0, 4 )], cabin.speed * 3.6f, cabin.eye[0], cabin.eye[1], cabin.eye[2],
                    cabin.half[0], cabin.half[1], cabin.half[2], left_out, static_cast<int>(instances),
                    instances ? 100.0 * left_out / instances : 0.0, near_left_out, near_count,
                    static_cast<unsigned long long>(m_PrecipCabinPasses[0]), static_cast<unsigned long long>(m_PrecipCabinPasses[1]),
                    static_cast<unsigned long long>(m_PrecipCabinPasses[2]) );
                m_PrecipCabinPasses[0] = m_PrecipCabinPasses[1] = m_PrecipCabinPasses[2] = 0;
            }
        }

        m_Context->IASetInputLayout( nullptr );
        m_Context->IASetPrimitiveTopology( D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST );
        m_Context->VSSetShader( m_PrecipVs.Get(), nullptr, 0 );
        m_Context->PSSetShader( m_PrecipPs.Get(), nullptr, 0 );
        ID3D11Buffer * constant_buffer = m_PrecipConstants.Get();
        m_Context->VSSetConstantBuffers( 0, 1, &constant_buffer );
        m_Context->PSSetConstantBuffers( 0, 1, &constant_buffer );
        const float factor[4] = {};
        m_Context->OMSetBlendState( m_PrecipBlend.Get(), factor, 0xFFFFFFFF );
        m_Context->OMSetDepthStencilState( m_PrecipDepth.Get(), 0 );
        m_Context->RSSetState( m_PrecipRaster.Get() );
        // Own viewport and clip: the particle layer that ends just before leaves the rectangle around the smoke as the clip,
        // the rain was then only seen inside it (B54, BUGS.md section 46).
        const D3D11_VIEWPORT target_viewport = { 0, 0, static_cast<float>(m_RenderWidth), static_cast<float>(m_RenderHeight), 0, 1 };
        m_Context->RSSetViewports( 1, &target_viewport );
        const D3D11_RECT scissor = ScaledClip();
        m_Context->RSSetScissorRects( 1, &scissor );
        if (refract)
        {
            ID3D11ShaderResourceView * back = m_PrecipBackView.Get();
            ID3D11SamplerState * sampler = m_PresentSampler.Get();
            m_Context->PSSetShaderResources( 0, 1, &back );
            m_Context->PSSetSamplers( 0, 1, &sampler );
        }
        // 16.4f: the light of the cars on the rain, read in PrecipVS (b1, light map t1 / s1).
        const bool car_light = rain && PrecipLightsUpload( clip_of_view, c[27] );
        if (car_light)
        {
            ID3D11Buffer * lights = m_PrecipLights.Get();
            ID3D11ShaderResourceView * head_map = m_HeadMapView.Get();
            ID3D11SamplerState * head_sampler = m_HeadSampler.Get();
            m_Context->VSSetConstantBuffers( 1, 1, &lights );
            m_Context->VSSetShaderResources( 1, 1, &head_map );
            m_Context->VSSetSamplers( 1, 1, &head_sampler );
        }
        GpuContext()->DrawInstanced( 6, instances, 0, 0 );
        if (refract)
        {
            ID3D11ShaderResourceView * none = nullptr;
            m_Context->PSSetShaderResources( 0, 1, &none );
        }
        if (car_light)
        {
            ID3D11Buffer * no_buffer = nullptr;
            ID3D11ShaderResourceView * no_view = nullptr;
            m_Context->VSSetConstantBuffers( 1, 1, &no_buffer );
            m_Context->VSSetShaderResources( 1, 1, &no_view );
        }
        ++m_PrecipOwn[kind - 1];
        m_PrecipOwnInstances[kind - 1] += instances;

        // The game's pipeline back (as CarReflDrawPending).
        m_Context->IASetInputLayout( m_SceneLayout.Get() );
        UINT stride = sizeof( TlVertex );
        UINT offset = 0;
        ID3D11Buffer * vertex_buffer = m_VertexBuffer.Get();
        m_Context->IASetVertexBuffers( 0, 1, &vertex_buffer, &stride, &offset );
        m_Context->IASetIndexBuffer( m_IndexBuffer.Get(), DXGI_FORMAT_R16_UINT, 0 );
        InvalidatePipeline();
        return true;
    }

    namespace
    {
        // Constants b1 of PRECIP (cbuffer PrecipLights in shaders_weather.h, 16.4f): keep both in step.
        struct PrecipLightConstants
        {
            float m_Shape[4]; // strength x gain, forward gain, tail light share, night least
            std::int32_t m_Count[4]; // car lights, tail glows
            float m_RearShape[4];
            float m_Unused[4];
            float m_Colour[17][4];
            float m_Scale[17][4];
            float m_ViewToLight[17][16];
            float m_RearLeft[16][4];
            float m_RearRight[16][4];
            float m_RearViewToLight[16][16];
        };

        static_assert( sizeof( PrecipLightConstants ) == 3232, "PrecipLights of shaders_weather.h" );

        // Light of a car on a rain drop against the light of the scene on the ground: the scene adds colour x factor to the
        // vertex colour under the texture (asphalt about 0.3 to 0.5), a drop catches it as a glint. Chosen, not measured.
        constexpr float PRECIP_LIGHT_GAIN = 3.0f;
    }

    // 16.4f (REFLEXION-WETTER.md 16.4g): the lights of this frame (PrepareHeadMesh at the last track mesh before the rain, which
    // R_DrawScene draws last) for PrecipVS. Their matrices take the screen side (xc, yc, wc, 1) to light space; with the clip of
    // the precipitation (ReadCamera, the same projection and w column) in front they take its metric view space there.
    // Lights whose area does not touch the box of the streaks are left out (the tests of the scene's light culling).
    // false: no constants (buffer missing), the shader then reads zeros.
    bool Driver::PrecipLightsUpload(
        const float * clip_of_view,
        float box
    )
    {
        if (!m_PrecipLights)
        {
            D3D11_BUFFER_DESC desc = {};
            desc.ByteWidth = sizeof( PrecipLightConstants );
            desc.Usage = D3D11_USAGE_DYNAMIC;
            desc.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
            desc.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
            m_Device->CreateBuffer( &desc, nullptr, m_PrecipLights.Put() );
            if (!m_PrecipLights)
                return false;
        }

        PrecipLightConstants k = {};
        // Night as the game has it (0x628A28, also LFSP's night on a day track, see NightNative).
        const bool night = *reinterpret_cast<const std::uint16_t *>(0x00628A28) != 0;
        k.m_Shape[0] = m_ConfigPrecipHeadlights * PRECIP_LIGHT_GAIN;
        k.m_Shape[1] = m_ConfigPrecipHeadForward;
        k.m_Shape[2] = m_ConfigPrecipTailLights;
        // Dusk and storm without the night flag: by how dark the world is graded (0 at half the daylight, full at a fifth).
        const float dark = night ? 1.0f : std::clamp( (0.5f - m_CarWeatherLight) / 0.3f, 0.0f, 1.0f );
        k.m_Shape[3] = dark * m_ConfigPrecipNightMin;
        k.m_RearShape[0] = m_ConfigTailOffset;
        k.m_RearShape[1] = m_ConfigTailReach;
        k.m_RearShape[2] = m_ConfigTailWidth;
        k.m_RearShape[3] = m_ConfigTailSpread;

        const bool lights = m_ConfigPrecipHeadlights > 0.0f && m_HeadFrameValid && m_HeadMapView && m_HeadSampler &&
            m_HeadScale[0] > 1e-4f && m_HeadScale[1] > 1e-4f && m_HeadScale[2] > 1e-4f;
        int cars = 0;
        int rears = 0;
        bool player = false;
        if (lights)
        {
            // Box of the streaks in the view space (PrecipVS): centre box x 0.3 ahead, radius half its diagonal plus the
            // longest streak.
            const float centre[3] = { 0.0f, 0.0f, -box * 0.3f };
            const float radius = box * 0.5f * 1.7321f + 2.5f;
            float m[16] = {};
            const auto at = [&]( int column ) {
                return centre[0] * m[column] + centre[1] * m[4 + column] + centre[2] * m[8 + column] + m[12 + column];
            };
            const auto add_car = [&]( const float * clip_to_light, const float * colour, float sx, float sz, float sy ) {
                if (cars >= 17 || colour[0] + colour[1] + colour[2] < 1e-4f)
                    return false;
                Multiply( clip_of_view, clip_to_light, m );
                if (at( 2 ) + radius < 0.5f / sz || at( 2 ) - radius > 126.5f / sz || std::abs( at( 0 ) ) - radius > 62.5f / sx ||
                    std::abs( at( 1 ) ) - radius > 255.0f / sy)
                    return false;
                std::memcpy( k.m_Colour[cars], colour, sizeof( k.m_Colour[cars] ) );
                k.m_Scale[cars][0] = sx;
                k.m_Scale[cars][1] = sz;
                k.m_Scale[cars][2] = sy;
                std::memcpy( k.m_ViewToLight[cars], m, sizeof( m ) );
                ++cars;
                return true;
            };

            // The player's light with the high beam factors (z, x, y as the scene); colour 0 when it is off (m_HeadPlayerOff).
            {
                float eye_matrix[16] = {};
                Multiply( clip_of_view, m_HeadViewToLight.data(), eye_matrix );
                std::memcpy( m_PrecipLitEye, eye_matrix + 12, sizeof( m_PrecipLitEye ) );
            }
            player = add_car( m_HeadViewToLight.data(), m_HeadColour.data(), m_HeadScale[0] * m_HeadHigh[1], m_HeadScale[1] * m_HeadHigh[0],
                m_HeadScale[2] * m_HeadHigh[2] );

            const int extra_all = std::min( m_HeadExtraCount, std::min( static_cast<int>(m_CarLights.size()), MAX_CAR_LIGHTS ) );
            for (int i = 0; i < extra_all; ++i)
                add_car( m_HeadExtraViewToLight.data() + i * 16, m_CarLights[static_cast<std::size_t>(i)].m_Colour.data(), m_HeadScale[0],
                    m_HeadScale[1], m_HeadScale[2] );

            const int rear_all = m_ConfigPrecipTailLights > 0.0f ?
                std::min( m_HeadRearCount, std::min( static_cast<int>(m_RearLights.size()), MAX_REAR_LIGHTS ) ) : 0;
            for (int i = 0; i < rear_all; ++i)
            {
                const RearLight & light = m_RearLights[static_cast<std::size_t>(i)];
                Multiply( clip_of_view, m_HeadRearViewToLight.data() + i * 16, m );
                const float offset = light.m_Left[3] > 0.0f ? light.m_Left[3] : m_ConfigTailOffset;
                if (at( 2 ) - offset + radius < -0.3f || at( 2 ) - offset - radius > m_ConfigTailReach * 6.0f || std::abs( at( 1 ) ) - radius > 8.4f)
                    continue;
                std::memcpy( k.m_RearLeft[rears], light.m_Left.data(), sizeof( k.m_RearLeft[rears] ) );
                std::memcpy( k.m_RearRight[rears], light.m_Right.data(), sizeof( k.m_RearRight[rears] ) );
                std::memcpy( k.m_RearViewToLight[rears], m, sizeof( m ) );
                ++rears;
            }
        }
        k.m_Count[0] = cars;
        k.m_Count[1] = rears;

        D3D11_MAPPED_SUBRESOURCE mapped = {};
        if (FAILED( m_Context->Map( m_PrecipLights.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped ) ))
            return false;
        std::memcpy( mapped.pData, &k, sizeof( k ) );
        m_Context->Unmap( m_PrecipLights.Get(), 0 );

        if (lights)
        {
            ++m_PrecipLitDraws;
            m_PrecipLitPlayer += player ? 1u : 0u;
            m_PrecipLitOthers += static_cast<std::uint64_t>(cars - (player ? 1 : 0));
            m_PrecipLitRear += static_cast<std::uint64_t>(rears);
        }
        return true;
    }

    // The frame before the rain (16.4e): the rain is the last thing R_DrawScene draws (after the world, the cars and the
    // particles), so a resolve here holds everything behind the streaks. Once per frame, and only while the frame target is
    // bound (else the colour falls back to the light grey of 16.4c). Costs one resolve of the frame in rain.
    bool Driver::PrecipCopyBack()
    {
        if (m_PrecipBackFlip == m_FlipCount)
            return m_PrecipBackValid;
        m_PrecipBackFlip = m_FlipCount;
        m_PrecipBackValid = false;
        if (!m_Frame || !m_FrameView || !m_PresentSampler)
            return false;

        ComPtr<ID3D11RenderTargetView> bound;
        m_Context->OMGetRenderTargets( 1, bound.Put(), nullptr );
        if (bound.Get() != m_FrameView.Get())
        {
            ++m_PrecipBackSkipped;
            return false;
        }

        D3D11_TEXTURE2D_DESC desc = {};
        m_Frame->GetDesc( &desc );
        D3D11_TEXTURE2D_DESC have = {};
        if (m_PrecipBack)
            m_PrecipBack->GetDesc( &have );
        if (!m_PrecipBack || have.Width != desc.Width || have.Height != desc.Height || have.Format != desc.Format)
        {
            m_PrecipBackView.Reset();
            m_PrecipBack.Reset();
            D3D11_TEXTURE2D_DESC copy = desc;
            copy.MipLevels = 1;
            copy.ArraySize = 1;
            copy.SampleDesc.Count = 1;
            copy.SampleDesc.Quality = 0;
            copy.Usage = D3D11_USAGE_DEFAULT;
            copy.BindFlags = D3D11_BIND_SHADER_RESOURCE;
            copy.CPUAccessFlags = 0;
            copy.MiscFlags = 0;
            if (FAILED( m_Device->CreateTexture2D( &copy, nullptr, m_PrecipBack.Put() ) ) ||
                FAILED( m_Device->CreateShaderResourceView( m_PrecipBack.Get(), nullptr, m_PrecipBackView.Put() ) ))
            {
                m_PrecipBack.Reset();
                m_PrecipBackView.Reset();
                Log( "Precipitation rain (16.4e): frame copy %ux%u format %u failed, light grey streaks", desc.Width, desc.Height,
                    static_cast<unsigned>(desc.Format) );
                return false;
            }
            Log( "Precipitation rain (16.4e): frame copy %ux%u created (%u samples resolved)", desc.Width, desc.Height, desc.SampleDesc.Count );
        }

        if (desc.SampleDesc.Count > 1)
            GpuContext()->ResolveSubresource( m_PrecipBack.Get(), 0, m_Frame.Get(), 0, desc.Format );
        else
            GpuContext()->CopyResource( m_PrecipBack.Get(), m_Frame.Get() );
        ++m_PrecipBackCopies;
        m_PrecipBackValid = true;
        return true;
    }

    // ---- Cloud layers in front of the sky dome (REFLEXION-WETTER.md 16.8, Paket F) ----

    namespace
    {
        // Gradient noise that repeats every 'period' cells (x, y in cells).
        float CloudGradient( int x, int y, int period, std::uint32_t seed, float dx, float dy )
        {
            x = ((x % period) + period) % period;
            y = ((y % period) + period) % period;
            const std::uint32_t h = PrecipHash( static_cast<std::uint32_t>(x) * 7919u + static_cast<std::uint32_t>(y) * 104729u + seed * 1000003u );
            const float angle = static_cast<float>(static_cast<double>(h) * (6.283185307 / 4294967296.0));
            return std::cos( angle ) * dx + std::sin( angle ) * dy;
        }

        float CloudNoise( float x, float y, int period, std::uint32_t seed )
        {
            const float fx = std::floor( x ), fy = std::floor( y );
            const int ix = static_cast<int>(fx), iy = static_cast<int>(fy);
            const float tx = x - fx, ty = y - fy;
            const float u = tx * tx * tx * (tx * (tx * 6.0f - 15.0f) + 10.0f);
            const float v = ty * ty * ty * (ty * (ty * 6.0f - 15.0f) + 10.0f);
            const float n00 = CloudGradient( ix, iy, period, seed, tx, ty );
            const float n10 = CloudGradient( ix + 1, iy, period, seed, tx - 1.0f, ty );
            const float n01 = CloudGradient( ix, iy + 1, period, seed, tx, ty - 1.0f );
            const float n11 = CloudGradient( ix + 1, iy + 1, period, seed, tx - 1.0f, ty - 1.0f );
            const float a = n00 + (n10 - n00) * u;
            const float b = n01 + (n11 - n01) * u;
            return a + (b - a) * v;
        }

        // Layer 0 the scud at 0.8 x the lowest height (half of it before: it crossed the deck more than twice as fast and looked
        // detached, feedback 2026-12-19), layers 1..3 the cloud layers ('[Weather] CloudHeight', 0 = off).
        float CloudLayerHeight( const float * heights, int layer )
        {
            return layer == 0 ? 0.8f * heights[0] : heights[layer - 1];
        }

        // Tile of the noise per layer: the scud 2.5 x its height (fragments of about 200 m), the higher cloud layers relatively
        // finer (6.5, 4, 2.7 x height). With one ratio for all (Paket F first build: 8) every layer has the same angular size
        // seen from below and they look like one layer at one height (feedback 2026-12-16).
        double CloudTile( const float * heights, int layer )
        {
            // W1 (2026-12-16): scud 2.5 instead of 4 x its height, smaller fragments.
            static const double per_height[4] = { 2.5, 6.5, 4.0, 2.7 };
            return per_height[layer] * std::max( static_cast<double>(CloudLayerHeight( heights, layer )), 100.0 );
        }

        // Tile of the large pattern of a layer, in tiles of the layer itself (no whole numbers, so both do not repeat together).
        constexpr double CLOUD_LARGE[4] = { 2.3, 2.7, 3.3, 3.7 };

        // Turn and stretch of the pattern of a layer on world x and z ('[Weather] CloudVariety', 0 = none, as before). The higher
        // the layer, the more it is drawn out along the wind, as high thin clouds are.
        void CloudAxis( int layer, float variety, float * axis )
        {
            static const float turn[4] = { 0.61f, -0.35f, 0.95f, 0.45f };
            static const float stretch[4] = { 1.2f, 1.15f, 1.4f, 2.0f };
            const float angle = variety > 0.0f ? turn[layer] : 0.0f;
            const float longer = std::sqrt( 1.0f + (stretch[layer] - 1.0f) * std::min( variety, 1.0f ) );
            axis[0] = std::cos( angle ) / longer;
            axis[1] = std::sin( angle ) / longer;
            axis[2] = -std::sin( angle ) * longer;
            axis[3] = std::cos( angle ) * longer;
        }

        // Octaves of the noise over one tile (x, y 0..1), the coarsest with 'cells' cells per tile.
        float CloudFbm( float x, float y, int cells, int octaves, std::uint32_t seed )
        {
            float sum = 0.0f, amplitude = 0.5f, norm = 0.0f;
            for (int o = 0; o < octaves; ++o)
            {
                const int period = cells << o;
                sum += amplitude * CloudNoise( x * static_cast<float>(period), y * static_cast<float>(period), period, seed + static_cast<std::uint32_t>(o) * 131u );
                norm += amplitude;
                amplitude *= 0.5f;
            }
            return sum / norm;
        }
    }

    // The noise of the clouds, once: 256 x 256 RGBA8 with all mip levels, repeats per tile. r, b, a three base patterns
    // (4, 3 and 5 cells per tile, 6 octaves) for the three layers, g finer detail (8 cells, 4 octaves). Each channel is
    // spread to mean 0.5 and deviation 0.17, so the cover maps the same way on every layer.
    bool Driver::MakeCloudNoise()
    {
        if (m_CloudNoiseView)
            return true;
        if (m_CloudNoiseTried || !m_Device)
            return false;
        m_CloudNoiseTried = true;

        constexpr int SIZE = 256;
        constexpr int LEVELS = 9;
        const int cells[4] = { 4, 8, 3, 5 };
        const int octaves[4] = { 6, 4, 6, 6 };
        const std::uint32_t seeds[4] = { 11u, 23u, 37u, 51u };
        std::vector<float> values( static_cast<std::size_t>(SIZE * SIZE * 4) );
        for (int c = 0; c < 4; ++c)
        {
            double sum = 0.0, sum2 = 0.0;
            for (int y = 0; y < SIZE; ++y)
                for (int x = 0; x < SIZE; ++x)
                {
                    const float v = CloudFbm( (x + 0.5f) / SIZE, (y + 0.5f) / SIZE, cells[c], octaves[c], seeds[c] );
                    values[static_cast<std::size_t>((y * SIZE + x) * 4 + c)] = v;
                    sum += v;
                    sum2 += static_cast<double>(v) * v;
                }
            const double mean = sum / (SIZE * SIZE);
            const double deviation = std::sqrt( std::max( sum2 / (SIZE * SIZE) - mean * mean, 1e-12 ) );
            for (int i = 0; i < SIZE * SIZE; ++i)
            {
                float & v = values[static_cast<std::size_t>(i * 4 + c)];
                v = std::clamp( static_cast<float>(0.5 + (v - mean) / deviation * 0.17), 0.0f, 1.0f );
            }
        }

        // Level 0 and the box filtered levels below (the size is a power of two, so the filter repeats like the tile).
        std::vector<std::vector<std::uint8_t>> levels( LEVELS );
        std::vector<float> level = values;
        int size = SIZE;
        for (int l = 0; l < LEVELS; ++l)
        {
            auto & bytes = levels[static_cast<std::size_t>(l)];
            bytes.resize( static_cast<std::size_t>(size * size * 4) );
            for (std::size_t i = 0; i < bytes.size(); ++i)
                bytes[i] = static_cast<std::uint8_t>(std::lround( level[i] * 255.0f ));
            if (size == 1)
                break;
            const int half = size / 2;
            std::vector<float> next( static_cast<std::size_t>(half * half * 4) );
            for (int y = 0; y < half; ++y)
                for (int x = 0; x < half; ++x)
                    for (int c = 0; c < 4; ++c)
                    {
                        const auto at = [&]( int xx, int yy ) { return level[static_cast<std::size_t>((yy * size + xx) * 4 + c)]; };
                        next[static_cast<std::size_t>((y * half + x) * 4 + c)] =
                            0.25f * (at( 2 * x, 2 * y ) + at( 2 * x + 1, 2 * y ) + at( 2 * x, 2 * y + 1 ) + at( 2 * x + 1, 2 * y + 1 ));
                    }
            level.swap( next );
            size = half;
        }

        D3D11_TEXTURE2D_DESC desc = {};
        desc.Width = SIZE;
        desc.Height = SIZE;
        desc.MipLevels = LEVELS;
        desc.ArraySize = 1;
        desc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
        desc.SampleDesc.Count = 1;
        desc.Usage = D3D11_USAGE_IMMUTABLE;
        desc.BindFlags = D3D11_BIND_SHADER_RESOURCE;
        D3D11_SUBRESOURCE_DATA data[LEVELS] = {};
        for (int l = 0; l < LEVELS; ++l)
        {
            data[l].pSysMem = levels[static_cast<std::size_t>(l)].data();
            data[l].SysMemPitch = static_cast<UINT>(std::max( SIZE >> l, 1 ) * 4);
        }
        const bool made = SUCCEEDED( m_Device->CreateTexture2D( &desc, data, m_CloudNoise.Put() ) ) &&
            SUCCEEDED( m_Device->CreateShaderResourceView( m_CloudNoise.Get(), nullptr, m_CloudNoiseView.Put() ) );
        if (!made)
        {
            m_CloudNoiseView.Reset();
            m_CloudNoise.Reset();
        }
        Log( "Clouds (16.8): noise %dx%d with %d levels %s", SIZE, SIZE, LEVELS, made ? "created" : "FAILED, no clouds" );
        return made;
    }

    // Once per frame: the weather (LFSP mode, rain and snow), the colours and the wind drift of the layers.
    void Driver::CloudFrame()
    {
        FrameLog::Scope frame_section( m_FrameLog, kFrameClouds );
        if (m_CloudFlip == m_FlipCount)
            return;
        m_CloudFlip = m_FlipCount;
        m_CloudDone = 0;

        // Weather mode of LFSP: 0 Original, 1 rain, 2 snow, 4 storm, 5 thunderstorm (out[15] is set also when nothing is active).
        WeatherFxFrame();
        const int mode = static_cast<int>(std::lround( m_WeatherFx[15] ));
        const bool storm = mode == 4 || mode == 5;

        // Rain and snow of the precipitation objects: rise within 2 s, fall over 20 s (a bridge or a short tunnel cuts them).
        const ULONGLONG now = ::GetTickCount64();
        const float dt_real = m_CloudPrecipLast != 0 ? std::min( static_cast<float>(now - m_CloudPrecipLast) / 1000.0f, 0.5f ) : 0.0f;
        m_CloudPrecipLast = now;
        for (int k = 0; k < 2; ++k)
        {
            const float target = now - m_CloudPrecipTick[k] < 1000 ? m_CloudPrecipRaw[k] : 0.0f;
            const float rate = (target > m_CloudPrecip[k] ? 0.5f : 0.05f) * dt_real;
            m_CloudPrecip[k] += std::clamp( target - m_CloudPrecip[k], -rate, rate );
        }
        float rain = m_CloudPrecip[0], snow = m_CloudPrecip[1];
        if (m_WeatherStateOn)
        {
            rain = std::max( rain, m_WeatherState[0] );
            snow = std::max( snow, m_WeatherState[1] );
        }

        float * w = m_CloudWeights;
        std::fill( w, w + 5, 0.0f );
        switch (mode)
        {
        case 1: w[1] = 1.0f; break;
        case 2: w[2] = 1.0f; break;
        case 4: w[3] = 1.0f; break;
        case 5: w[4] = 1.0f; break;
        default:
        {
            // 'Original': the weather of the track, half rain counts as full.
            const float wet = std::clamp( std::max( rain, snow ) * 2.0f, 0.0f, 1.0f );
            const float total = rain + snow;
            if (total > 1e-4f)
            {
                w[1] = wet * rain / total;
                w[2] = wet * snow / total;
            }
            w[0] = 1.0f - w[1] - w[2];
            break;
        }
        }
        float cover = 0.0f, shade = 0.0f, scud = 0.0f;
        for (int k = 0; k < 5; ++k)
        {
            cover += w[k] * m_ConfigCloudCover[k];
            shade += w[k] * m_ConfigCloudShade[k];
            scud += w[k] * m_ConfigCloudScud[k];
        }
        m_CloudCoverNow = cover;
        m_CloudScudNow = scud;
        m_CloudOn = (m_ConfigClouds == 2 || w[0] < 0.98f) && cover > 0.005f;

        // Light: the night of LFSP (world factor, then darker still: clouds at night nearly black), the game's own night.
        float night[3] = { 1.0f, 1.0f, 1.0f };
        bool dark = false;
        {
            static LfspExport<LfspNightGradeExFn> night_export( "LfspNightGradeEx" );
            LfspNightGradeExFn night_fn = nullptr;
            night_export.Get( night_fn );
            float grade[9] = {};
            if (night_fn != nullptr && night_fn( grade ) != 0)
            {
                for (int c = 0; c < 3; ++c)
                    night[c] = grade[c] * 0.6f;
                dark = true;
            }
        }
        if (NightNative())
        {
            for (float & n : night)
                n *= 0.12f;
            dark = true;
        }
        const float base[3] = { static_cast<float>((m_ConfigCloudColour >> 16) & 0xFF) / 255.0f,
            static_cast<float>((m_ConfigCloudColour >> 8) & 0xFF) / 255.0f, static_cast<float>(m_ConfigCloudColour & 0xFF) / 255.0f };
        for (int c = 0; c < 3; ++c)
        {
            m_CloudLit[c] = base[c] * shade * night[c];
            m_CloudUnder[c] = m_CloudLit[c] * (0.75f - 0.3f * cover);
        }
        // Horizon: fog colour of the world draws with the factor of night and storm on them (B47), so far clouds meet the haze.
        {
            const float fog[3] = { static_cast<float>((m_CloudFog >> 16) & 0xFF) / 255.0f,
                static_cast<float>((m_CloudFog >> 8) & 0xFF) / 255.0f, static_cast<float>(m_CloudFog & 0xFF) / 255.0f };
            for (int c = 0; c < 3; ++c)
                m_CloudHorizonColour[c] = fog[c] * m_CarReflWorldGrade[c];
            m_CloudHorizonColour[3] = m_CloudFog != 0 ? 0.55f : 0.0f;
        }
        // Sun: by day only, above the horizon.
        m_CloudSun[3] = 0.0f;
        if (!dark && ReadSunDirection( m_CloudSun ) && m_CloudSun[1] > -0.02f)
            m_CloudSun[3] = 1.0f;

        // Lightning (thunderstorm): a new flash lights the clouds about a new direction.
        const float flash = m_WeatherFxOn ? m_WeatherFx[14] : 0.0f;
        if (flash > m_CloudFlash + 0.3f)
        {
            const std::uint32_t h = PrecipHash( m_FlipCount * 2654435761u );
            const float azimuth = static_cast<float>(h & 0xFFFF) / 65536.0f * 6.2831853f;
            const float elevation = (0.15f + 0.45f * static_cast<float>(h >> 16) / 65536.0f);
            const float flat = std::sqrt( 1.0f - elevation * elevation );
            m_CloudFlashDir[0] = flat * std::cos( azimuth );
            m_CloudFlashDir[1] = elevation;
            m_CloudFlashDir[2] = flat * std::sin( azimuth );
        }
        m_CloudFlash = flash;

        // Wind drift in game steps (64 Hz, stands still in the pause), the direction of the rain (PrecipDrawOwn): a breeze,
        // in the storm '[Weather] StormDropWind' x 3 m/s; clouds 6 + 3 x that, higher layers faster.
        int step = 0;
        SafeCopy( reinterpret_cast<const void *>(0x00606AC4), &step, 4 );
        int steps = m_CloudStepHave ? step - m_CloudStep : 0;
        if (steps < 0 || steps > 64)
            steps = 0;
        m_CloudStep = step;
        m_CloudStepHave = true;
        const float storm_wind = m_WeatherStateOn && m_WeatherState[5] > 0.0f ? m_WeatherState[5] : 1.8f;
        const float wind = 0.8f + (storm ? storm_wind * 3.0f : 0.0f);
        const float speed = m_ConfigCloudSpeed * (6.0f + 3.0f * wind);
        const float layer_speed[4] = { 1.0f, 1.0f, 1.35f, 1.8f };
        for (int l = 0; l < 4; ++l)
        {
            // Not wrapped here: the turned pattern does not repeat along world x and z.
            const double move = static_cast<double>(speed * layer_speed[l]) * steps / 64.0;
            m_CloudDrift[l][0] += 0.94 * move;
            m_CloudDrift[l][1] += 0.34 * move;
        }

        if (now >= m_CloudNextReport)
        {
            m_CloudNextReport = now + 10000;
            Log( "Clouds (16.8): mode %d, %s, weights clear %.2f rain %.2f snow %.2f storm %.2f thunder %.2f, scud %.2f (precipitation rain %.2f snow %.2f, "
                "wet state %s), cover %.2f, lit %.2f %.2f %.2f, horizon %06X x %.2f %.2f %.2f, sun %s, wind %.1f m/s; drawn main %llu, mirror %llu, "
                "left out: camera %llu, clear weather %llu, no shader/target %llu; sky edge fill before the clouds %llu",
                mode, m_CloudOn ? "on" : "off", w[0], w[1], w[2], w[3], w[4], m_CloudScudNow, m_CloudPrecip[0], m_CloudPrecip[1], m_WeatherStateOn ? "on" : "off",
                cover, m_CloudLit[0], m_CloudLit[1], m_CloudLit[2], m_CloudFog, m_CarReflWorldGrade[0], m_CarReflWorldGrade[1],
                m_CarReflWorldGrade[2], m_CloudSun[3] > 0.5f ? "yes" : "no", speed,
                static_cast<unsigned long long>(m_CloudDraws[0]), static_cast<unsigned long long>(m_CloudDraws[1]),
                static_cast<unsigned long long>(m_CloudSkipped[0]), static_cast<unsigned long long>(m_CloudSkipped[1]),
                static_cast<unsigned long long>(m_CloudSkipped[2]), static_cast<unsigned long long>(m_CloudEdgeFills) );
            m_CloudDraws[0] = m_CloudDraws[1] = 0;
            m_CloudEdgeFills = 0;
            m_CloudSkipped[0] = m_CloudSkipped[1] = m_CloudSkipped[2] = 0;
        }
    }

    // At the start of the first queue run of a view: the sky dome is drawn, the world not yet, so whatever the world draws
    // covers the clouds. Main view once per frame; the rear view mirror (a part of the screen) once in its own rectangle.
    void Driver::DrawClouds( bool main_view )
    {
        FrameLog::Scope frame_section( m_FrameLog, kFrameClouds );
        if (*reinterpret_cast<const std::int32_t *>(0x0065B928) != 0)
            return; // menus, garage
        CloudFrame();
        const unsigned bit = main_view ? 1u : 2u;
        if ((m_CloudDone & bit) != 0)
            return;
        if (!main_view && !(m_Clip.left > 0 || m_Clip.top > 0 || m_Clip.right < m_Width || m_Clip.bottom < m_Height))
            return; // a later run over the whole screen is no mirror
        if (!m_CloudOn && m_ConfigCloudDebug == 0)
        {
            ++m_CloudSkipped[1];
            return;
        }
        if (!m_CloudVs || !m_CloudPs || !m_FrameView || !m_DepthView || !MakeCloudNoise())
        {
            ++m_CloudSkipped[2];
            return;
        }
        float clip_of_view[16] = {}, view_of_clip[16] = {}, viewport[4] = {};
        const int v = main_view ? 0 : 1;
        float rows[9] = {}, position[3] = {};
        if (ReadWorldCamera( rows, position ))
        {
            std::memcpy( m_CloudRows[v], rows, sizeof( rows ) );
            std::memcpy( m_CloudPosition[v], position, sizeof( position ) );
            m_CloudCameraValid[v] = true;
        }
        if (!m_CloudCameraValid[v] || !ReadCamera( clip_of_view, view_of_clip, viewport ) || viewport[0] == 0.0f || viewport[1] == 0.0f)
        {
            ++m_CloudSkipped[0];
            return;
        }
        m_CloudDone |= bit;
        ++m_CloudDraws[v];
        const float * r = m_CloudRows[v];
        const float * p = m_CloudPosition[v];

        if (!m_CloudConstants)
        {
            D3D11_BUFFER_DESC desc = {};
            desc.ByteWidth = 512;
            desc.Usage = D3D11_USAGE_DYNAMIC;
            desc.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
            desc.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
            m_Device->CreateBuffer( &desc, nullptr, m_CloudConstants.Put() );
        }
        if (!m_CloudBlend)
        {
            // Premultiplied over the sky; the alpha of the frame stays.
            D3D11_BLEND_DESC desc = {};
            auto & target = desc.RenderTarget[0];
            target.BlendEnable = TRUE;
            target.SrcBlend = D3D11_BLEND_ONE;
            target.DestBlend = D3D11_BLEND_INV_SRC_ALPHA;
            target.BlendOp = D3D11_BLEND_OP_ADD;
            target.SrcBlendAlpha = D3D11_BLEND_ZERO;
            target.DestBlendAlpha = D3D11_BLEND_ONE;
            target.BlendOpAlpha = D3D11_BLEND_OP_ADD;
            target.RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL;
            m_Device->CreateBlendState( &desc, m_CloudBlend.Put() );
        }
        if (!m_CloudDepth)
        {
            // Only the sky is drawn before: no depth test, depth and stencil untouched.
            D3D11_DEPTH_STENCIL_DESC desc = {};
            desc.DepthEnable = FALSE;
            desc.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ZERO;
            desc.DepthFunc = D3D11_COMPARISON_ALWAYS;
            m_Device->CreateDepthStencilState( &desc, m_CloudDepth.Put() );
        }
        if (!m_CloudRaster)
        {
            D3D11_RASTERIZER_DESC desc = {};
            desc.FillMode = D3D11_FILL_SOLID;
            desc.CullMode = D3D11_CULL_NONE;
            desc.DepthClipEnable = FALSE;
            desc.ScissorEnable = TRUE;
            m_Device->CreateRasterizerState( &desc, m_CloudRaster.Put() );
        }
        if (!m_CloudSampler)
        {
            D3D11_SAMPLER_DESC desc = {};
            desc.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR;
            desc.AddressU = D3D11_TEXTURE_ADDRESS_WRAP;
            desc.AddressV = D3D11_TEXTURE_ADDRESS_WRAP;
            desc.AddressW = D3D11_TEXTURE_ADDRESS_WRAP;
            desc.MaxLOD = D3D11_FLOAT32_MAX;
            m_Device->CreateSamplerState( &desc, m_CloudSampler.Put() );
        }
        if (!m_CloudConstants || !m_CloudBlend || !m_CloudDepth || !m_CloudRaster || !m_CloudSampler)
        {
            ++m_CloudSkipped[2];
            return;
        }

        D3D11_MAPPED_SUBRESOURCE mapped = {};
        if (FAILED( m_Context->Map( m_CloudConstants.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped ) ))
            return;
        float c[128] = {};
        std::memcpy( c, viewport, sizeof( viewport ) );
        std::memcpy( c + 4, view_of_clip, sizeof( view_of_clip ) );
        c[20] = 1.0f / std::max( m_ScaleX, 1e-3f );
        c[21] = 1.0f / std::max( m_ScaleY, 1e-3f );
        c[22] = static_cast<float>(m_ConfigCloudDebug);
        c[23] = m_CloudFlash;
        // View -> world: x right + y up - z forward (ReadWorldCamera), one row per world axis.
        for (int i = 0; i < 3; ++i)
        {
            c[24 + i * 4] = r[i];
            c[25 + i * 4] = r[3 + i];
            c[26 + i * 4] = -r[6 + i];
        }
        // Layer 0 the scud (rain, storm: '[Weather] CloudScud'), layers 1..3 the cloud slabs, the higher ones thinner and hazier.
        const float layer_cover[4] = { 1.0f, 1.0f, 0.85f, 0.7f };
        const float layer_haze[4] = { 0.0f, 0.0f, 0.12f, 0.25f };
        for (int l = 0; l < 4; ++l)
        {
            const float height = CloudLayerHeight( m_ConfigCloudHeight, l );
            const double tile = CloudTile( m_ConfigCloudHeight, l );
            c[36 + l * 4] = std::max( height, 1.0f );
            if (l == 0)
            {
                c[37] = std::clamp( m_CloudScudNow, 0.0f, 1.0f );
                c[39] = height > 0.0f && m_CloudScudNow > 0.01f ? 0.5f : 0.0f; // W1: 0.85 -> 0.6, then 0.5
            }
            else
            {
                c[37 + l * 4] = std::clamp( m_CloudCoverNow * layer_cover[l], 0.0f, 1.0f );
                // Thin clouds are also less opaque.
                c[39 + l * 4] = height > 0.0f ? layer_cover[l] * (0.55f + 0.45f * m_CloudCoverNow) : 0.0f;
            }
            c[38 + l * 4] = static_cast<float>(1.0 / tile);
            // Where the camera is on the tile, less the drift of the wind (the pattern moves with the wind).
            float axis[4];
            CloudAxis( l, m_ConfigCloudVariety, axis );
            const double x = static_cast<double>(p[0]) - m_CloudDrift[l][0];
            const double z = static_cast<double>(p[2]) - m_CloudDrift[l][1];
            const double u = (axis[0] * x + axis[1] * z) / tile;
            const double w = (axis[2] * x + axis[3] * z) / tile;
            const double large = tile * CLOUD_LARGE[l];
            const double large_u = u / CLOUD_LARGE[l], large_w = w / CLOUD_LARGE[l];
            std::memcpy( c + 96 + l * 4, axis, sizeof( axis ) );
            c[112 + l * 4] = static_cast<float>(large_u - std::floor( large_u ));
            c[113 + l * 4] = static_cast<float>(large_w - std::floor( large_w ));
            c[114 + l * 4] = static_cast<float>(1.0 / large);
            c[115 + l * 4] = m_ConfigCloudVariety;
            c[52 + l * 4] = static_cast<float>(u - std::floor( u ));
            c[53 + l * 4] = static_cast<float>(w - std::floor( w ));
            c[54 + l * 4] = static_cast<float>(std::max( l - 1, 0 ));
            c[55 + l * 4] = layer_haze[l];
        }
        std::memcpy( c + 68, m_CloudSun, sizeof( m_CloudSun ) );
        std::memcpy( c + 72, m_CloudLit, sizeof( m_CloudLit ) );
        c[75] = 0.18f; // edge softness
        std::memcpy( c + 76, m_CloudUnder, sizeof( m_CloudUnder ) );
        std::memcpy( c + 80, m_CloudHorizonColour, sizeof( m_CloudHorizonColour ) );
        // In storm and thunderstorm the deck reaches further down ('CloudHorizonStorm'); 'CloudHorizonFade' degrees to full.
        const float stormy = std::clamp( m_CloudWeights[3] + m_CloudWeights[4], 0.0f, 1.0f );
        const float gone = (m_ConfigCloudHorizon + (m_ConfigCloudHorizonStorm - m_ConfigCloudHorizon) * stormy) * 0.01745329f;
        c[84] = std::sin( gone );
        c[85] = std::sin( gone + m_ConfigCloudHorizonFade * 0.01745329f );
        c[86] = 0.5f; // denser towards the horizon
        c[87] = 60000.0f;
        std::memcpy( c + 88, m_CloudFlashDir, sizeof( m_CloudFlashDir ) );
        c[91] = 0.15f; // reach of a flash, about 32 degrees
        c[92] = m_ConfigCloudThickness;
        c[93] = 0.02f; // step towards the sun (tiles)
        // Scud colour, share from underside to lit top: 0.45 under broken clouds, 0.2 under a closed deck. The deck itself shows
        // about 0.1 to 0.25 there, so with 0.45 the scud stood out as a bright spot (feedback 2026-12-19).
        const float closed = std::clamp( (m_CloudCoverNow - 0.6f) / 0.35f, 0.0f, 1.0f );
        c[94] = 0.45f - 0.25f * closed * closed * (3.0f - 2.0f * closed);
        c[95] = m_ConfigCloudSoftness;
        std::memcpy( mapped.pData, c, sizeof( c ) );
        m_Context->Unmap( m_CloudConstants.Get(), 0 );

        // B32 '[Dx11] SkyEdgeFill' runs at the first draw after the sky, which is after this pass: it copied the frame with the
        // clouds, took the colour at the edge of the dome per column (often a cloud) and filled everything above the dome with
        // it, so the clouds smeared into the fill and bright columns stood in the zenith (feedback 2026-12-16). Done here first,
        // the clouds then lie over the finished sky.
        if (m_SkyEdgeState == 2)
        {
            SkyEdgeFill();
            m_SkyEdgeState = 3;
            ++m_CloudEdgeFills;
        }

        D3D11_VIEWPORT target_viewport = { 0, 0, static_cast<float>(m_RenderWidth), static_cast<float>(m_RenderHeight), 0, 1 };
        m_Context->RSSetViewports( 1, &target_viewport );
        const D3D11_RECT scissor = ScaledClip();
        m_Context->RSSetScissorRects( 1, &scissor );
        ID3D11RenderTargetView * target = m_FrameView.Get();
        m_Context->OMSetRenderTargets( 1, &target, m_DepthView.Get() );
        const float factor[4] = {};
        m_Context->OMSetBlendState( m_CloudBlend.Get(), factor, 0xFFFFFFFF );
        m_Context->OMSetDepthStencilState( m_CloudDepth.Get(), 0 );
        m_Context->RSSetState( m_CloudRaster.Get() );
        m_Context->IASetInputLayout( nullptr );
        m_Context->IASetPrimitiveTopology( D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST );
        m_Context->VSSetShader( m_CloudVs.Get(), nullptr, 0 );
        m_Context->PSSetShader( m_CloudPs.Get(), nullptr, 0 );
        ID3D11Buffer * constant_buffer = m_CloudConstants.Get();
        m_Context->PSSetConstantBuffers( 0, 1, &constant_buffer );
        ID3D11ShaderResourceView * noise = m_CloudNoiseView.Get();
        ID3D11SamplerState * sampler = m_CloudSampler.Get();
        m_Context->PSSetShaderResources( 0, 1, &noise );
        m_Context->PSSetSamplers( 0, 1, &sampler );
        GpuContext()->Draw( 3, 0 );
        ID3D11ShaderResourceView * none = nullptr;
        m_Context->PSSetShaderResources( 0, 1, &none );

        // The game's pipeline back (as PrecipDrawOwn).
        m_Context->IASetInputLayout( m_SceneLayout.Get() );
        UINT stride = sizeof( TlVertex );
        UINT offset = 0;
        ID3D11Buffer * vertex_buffer = m_VertexBuffer.Get();
        m_Context->IASetVertexBuffers( 0, 1, &vertex_buffer, &stride, &offset );
        m_Context->IASetIndexBuffer( m_IndexBuffer.Get(), DXGI_FORMAT_R16_UINT, 0 );
        InvalidatePipeline();
    }

    bool Driver::WeatherFxFrame()
    {
        static LfspExport<LfspWeatherFxFn> weather_export( "LfspWeatherFx" );
        LfspWeatherFxFn weather_fn = nullptr;
        if (weather_export.Get( weather_fn ))
        {
            Log( "Weather fx (dx11z weather w11: storm, lightning, snow white, snow and clear drops on cars, fixed on the car, fine snow, drops flow with speed, renew, visible beads, even snow, varied streaks, drops as w6 with LOD): LFSP export LfspWeatherFx %s",
                weather_fn != nullptr ? "found" : "not available" );
        }
        if (weather_fn == nullptr)
            return false;
        if (m_WeatherFxFlip == m_FlipCount)
            return m_WeatherFxOn;

        m_WeatherFxFlip = m_FlipCount;
        m_WeatherFxOn = weather_fn( m_WeatherFx ) != 0;

        // Snow and drops on the cars (LfspWeatherCar, LFSP v9r): lit like the world of the last frame (night, storm).
        {
            static LfspExport<LfspWeatherCarFn> car_export( "LfspWeatherCar" );
            LfspWeatherCarFn car_fn = nullptr;
            if (car_export.Get( car_fn ))
                Log( "Weather fx (dx11z weather w11): LFSP export LfspWeatherCar %s", car_fn != nullptr ? "found" : "not available" );
            m_CarWeatherOn = car_fn != nullptr && car_fn( m_CarWeather ) != 0;
            // Paket B2: the time of the drops (LFSP, wraps every hour) going back makes every bead jump once.
            if (m_CarWeatherOn && m_CarDropTimeLast >= 0.0f && m_CarWeather[2] < m_CarDropTimeLast - 1e-3f)
                ++m_CarDropTimeBack;
            m_CarDropTimeLast = m_CarWeatherOn ? m_CarWeather[2] : -1.0f;
            m_CarWeatherLight = m_CarWeatherLightNext * (NightNative() ? 0.35f : 1.0f);
            m_CarWeatherLightNext = 1.0f;
        }
        // Wetness of the track (LfspWeatherState, LFSP v9t, PLAN.md 16.1): read once per frame, logged every 10 s, no effect yet.
        {
            static LfspExport<LfspWeatherStateFn> state_export( "LfspWeatherState" );
            LfspWeatherStateFn state_fn = nullptr;
            if (state_export.Get( state_fn ))
                Log( "Wet (dx11z wet w1): LFSP export LfspWeatherState %s", state_fn != nullptr ? "found" : "not available" );
            m_WeatherStateOn = state_fn != nullptr && state_fn( m_WeatherState ) != 0;
            // 16.2a: wet amount of the surfaces for this frame, smoothstep( 0, 0.4, wetness ), the roof over the camera keeps dry.
            m_WetAmount = 0.0f;
            if (m_WeatherStateOn && m_ConfigWetHook)
            {
                const float t = std::clamp( m_WeatherState[2] / 0.4f, 0.0f, 1.0f );
                m_WetAmount = t * t * (3.0f - 2.0f * t) * (1.0f - std::clamp( m_WeatherState[4], 0.0f, 1.0f ) * m_ConfigWetRoofDry);
            }
            m_WetDark = std::clamp( (0.5f - m_CarWeatherLight) / 0.3f, 0.0f, 1.0f );
            m_WetFrameOn = m_ConfigWetHook && (m_WetAmount > 1e-3f || m_ConfigWetDebug > 0);
            // 16.2b/c: gloss of the road, later than the darkening: first damp, then a film of water. The test views show it dry too.
            m_WetGloss = 0.0f;
            if (m_WeatherStateOn && m_ConfigWetHook && m_ConfigWetReflectivity > 0.0f)
            {
                const float t = std::clamp( (m_WeatherState[2] - 0.15f) / 0.55f, 0.0f, 1.0f );
                m_WetGloss = t * t * (3.0f - 2.0f * t) * (1.0f - std::clamp( m_WeatherState[4], 0.0f, 1.0f ) * m_ConfigWetRoofDry) *
                    (1.0f - std::clamp( m_WeatherState[3], 0.0f, 1.0f ));
                if (m_ConfigWetDebug >= 3)
                    m_WetGloss = 1.0f;
            }
            m_WetReflectOn = m_WetFrameOn && m_WetGloss > 1e-3f && *reinterpret_cast<const std::int32_t *>(0x0065B928) == 0;
            const ULONGLONG now = ::GetTickCount64();
            if (m_WeatherStateOn && now >= m_WeatherStateNextReport)
            {
                m_WeatherStateNextReport = now + 10000;
                Log( "Wet: rain %.2f, snow %.2f, wetness %.3f, snow cover %.3f, roof %.2f, wind %.2f, time %.1f s",
                    m_WeatherState[0], m_WeatherState[1], m_WeatherState[2], m_WeatherState[3], m_WeatherState[4], m_WeatherState[5],
                    m_WeatherState[7] );
                if (m_ConfigWetHook)
                {
                    std::string line;
                    for (int i = 0; i < 17; ++i)
                    {
                        if (m_WetChunks[i] == 0)
                            continue;
                        char item[40] = {};
                        if (i < 16)
                            std::snprintf( item, sizeof( item ), " %d:%llu", i, static_cast<unsigned long long>(m_WetChunks[i]) );
                        else
                            std::snprintf( item, sizeof( item ), " unread:%llu", static_cast<unsigned long long>(m_WetChunks[i]) );
                        line += item;
                    }
                    Log( "Wet surfaces (16.2a): amount %.3f, darken road %.2f rough %.2f; wet draws road %llu, rough %llu, other track %llu; "
                        "chunks per surface:%s", m_WetAmount, 1.0f - m_WetAmount * (1.0f - m_ConfigWetDarken),
                        1.0f - m_WetAmount * (1.0f - m_ConfigWetDarkenRough), static_cast<unsigned long long>(m_WetDraws[0]),
                        static_cast<unsigned long long>(m_WetDraws[1]), static_cast<unsigned long long>(m_WetDraws[2]), line.c_str() );
                    std::fill( std::begin( m_WetChunks ), std::end( m_WetChunks ), 0ull );
                    std::fill( std::begin( m_WetDraws ), std::end( m_WetDraws ), 0ull );
                }
            }
        }
        m_WeatherGrade = false;
        if (m_WeatherFxOn)
        {
            for (int i = 0; i < 6; ++i)
                m_WeatherGrade = m_WeatherGrade || std::abs( m_WeatherFx[i] - 1.0f ) > 1e-4f;
            m_WeatherGrade = m_WeatherGrade || m_WeatherFx[6] > 1.0f;
        }
        if (m_WeatherFxOn || m_CarWeatherOn)
        {
            const ULONGLONG now = ::GetTickCount64();
            if (now >= m_WeatherNextReport)
            {
                m_WeatherNextReport = now + 10000;
                Log( "Weather fx: mode %.0f, world %.2f %.2f %.2f, sky %.2f %.2f %.2f, fog x%.2f, lightning %.2f, snow %.2f "
                    "(desaturate %.2f, slope %.2f); snow draws %llu (with slope matrix %llu), left out: outside track draw %llu, car/water %llu; "
                    "cars: snow %.2f (light %.2f), drops %.2f, reflection draws with snow %llu, with drops only %llu; "
                    "car up (B50, snow from the world up): parts upright %llu, upside down %llu, world up unknown %llu; "
                    "car parts mirrored %llu of %llu; "
                    "drops flow: parts with a car track %llu, without %llu, fastest car %.0f km/h; "
                    "drop jumps (B2): tracks begun %llu, taken over %llu, position jumps %llu, time back %llu",
                    m_WeatherFx[15], m_WeatherFx[0], m_WeatherFx[1], m_WeatherFx[2], m_WeatherFx[3], m_WeatherFx[4], m_WeatherFx[5],
                    m_WeatherFx[6], m_WeatherFx[14], m_WeatherFx[7], m_WeatherFx[8], m_WeatherFx[9],
                    static_cast<unsigned long long>(m_WeatherStats[0]), static_cast<unsigned long long>(m_WeatherStats[3]),
                    static_cast<unsigned long long>(m_WeatherStats[1]), static_cast<unsigned long long>(m_WeatherStats[2]),
                    m_CarWeather[0], m_CarWeatherLight, m_CarWeather[1], static_cast<unsigned long long>(m_WeatherStats[4]),
                    static_cast<unsigned long long>(m_WeatherStats[5]), static_cast<unsigned long long>(m_CarUpParts[0]),
                    static_cast<unsigned long long>(m_CarUpParts[1]), static_cast<unsigned long long>(m_CarUpParts[2]),
                    static_cast<unsigned long long>(m_CarMirrorParts[1]),
                    static_cast<unsigned long long>(m_CarMirrorParts[0] + m_CarMirrorParts[1]),
                    static_cast<unsigned long long>(m_CarFlowStats[0]), static_cast<unsigned long long>(m_CarFlowStats[1]),
                    m_CarFlowMaxSpeed * 3.6, static_cast<unsigned long long>(m_CarFlowNew),
                    static_cast<unsigned long long>(m_CarFlowTaken), static_cast<unsigned long long>(m_CarFlowJumps),
                    static_cast<unsigned long long>(m_CarDropTimeBack) );
                m_CarFlowNew = m_CarFlowTaken = m_CarFlowJumps = m_CarDropTimeBack = 0;
                m_CarFlowStats[0] = m_CarFlowStats[1] = 0;
                m_CarFlowMaxSpeed = 0.0f;
                std::fill( std::begin( m_WeatherStats ), std::end( m_WeatherStats ), 0ull );
                m_CarUpParts[0] = m_CarUpParts[1] = m_CarUpParts[2] = 0;
                m_CarMirrorParts[0] = m_CarMirrorParts[1] = 0;
            }
        }
        return m_WeatherFxOn;
    }

    // Rain drops flowing on a car (w5). World place of the part origin from the world camera (as 9.14b: world = position +
    // x right + y up - z forward), the car = the track nearest to it (4 m). Updated once per frame per car, the speed only
    // when the game step (Sim_gStepCount 0x606AC4, 64 Hz) moved on. The drops creep back with the air from about 30 km/h on
    // ('[Weather] CarDropFlow' m/s per m/s above 8 m/s, w6: 0.005 = 0.15 m/s at 140 km/h; w5 had 0.03, drops then ran
    // back nearly with the speed of the car); Paket B2: the hash of the shader no longer repeats, the phase wraps at 1 km.
    // Paket B2: a track belongs to the R3DCarLOD that drew with it (one per car and level of detail). Before, the nearest
    // track within 4 m was taken; two cars side by side could take each other's track from frame to frame and their beads
    // jumped between two places (? candidate for the 'zittern' of 15.3r point 5). Another level of detail of the same car
    // takes its track over (nearest within 4 m that no other R3DCarLOD used in this frame).
    int Driver::CarFlowTrackFor( const float model_view[16], bool mirrored, const void * object )
    {
        std::uintptr_t context = 0;
        std::uintptr_t view = 0;
        float block[12] = {};
        if (!SafeCopy( reinterpret_cast<const void *>(0x00628130), &context, 4 ) || context == 0 ||
            !SafeCopy( reinterpret_cast<const void *>(context + 0x10), &view, 4 ) || view == 0 ||
            !SafeCopy( reinterpret_cast<const void *>(view + 0xE8), block, sizeof( block ) ))
            return -1;
        if (block[9] == 0.0f && block[10] == 0.0f && block[11] == 0.0f)
            return -1; // sky and precipitation draw with the position at the origin
        const float * right = block;
        const float * up = block + 3;
        const float * forward = block + 6;
        const auto to_world = [&]( const float * v, float * out )
        {
            for (int j = 0; j < 3; ++j)
                out[j] = v[0] * right[j] + v[1] * up[j] - v[2] * forward[j];
        };
        float origin[3] = {};
        to_world( model_view + 12, origin );
        for (int j = 0; j < 3; ++j)
            origin[j] += block[9 + j];
        int step = 0;
        SafeCopy( reinterpret_cast<const void *>(0x00606AC4), &step, 4 );

        int best = -1;
        float best_distance = 16.0f; // 4 m squared
        int own = -1;
        float own_distance = 16.0f;
        int oldest = 0;
        std::uint32_t oldest_age = 0;
        for (int k = 0; k < static_cast<int>(std::size( m_CarFlowTracks )); ++k)
        {
            const CarFlowTrack & track = m_CarFlowTracks[k];
            const std::uint32_t age = track.m_Used ? m_FlipCount - track.m_Flip : 0xFFFFFFFFu;
            if (age >= oldest_age)
            {
                oldest_age = age;
                oldest = k;
            }
            if (!track.m_Used)
                continue;
            float distance = 0.0f;
            for (int j = 0; j < 3; ++j)
                distance += (track.m_Position[j] - origin[j]) * (track.m_Position[j] - origin[j]);
            if (track.m_Object == object && distance < own_distance)
            {
                own_distance = distance;
                own = k;
            }
            // Not a track another R3DCarLOD already moved in this frame (that is another car).
            if (distance < best_distance && !(track.m_Flip == m_FlipCount && track.m_Object != object))
            {
                best_distance = distance;
                best = k;
            }
        }
        if (own >= 0)
            best = own;
        if (best < 0)
        {
            CarFlowTrack & track = m_CarFlowTracks[oldest];
            track = CarFlowTrack();
            std::memcpy( track.m_Position, origin, sizeof( origin ) );
            track.m_Step = step;
            track.m_Flip = m_FlipCount;
            track.m_Used = true;
            track.m_Object = object;
            ++m_CarFlowNew;
            return oldest;
        }
        CarFlowTrack & track = m_CarFlowTracks[best];
        if (track.m_Object != object)
        {
            track.m_Object = object;
            ++m_CarFlowTaken;
        }
        if (track.m_Flip == m_FlipCount)
            return best;
        track.m_Flip = m_FlipCount;
        const int steps = step - track.m_Step;
        if (steps <= 0)
            return best;
        const float dt = static_cast<float>(steps) / 64.0f;
        float speed2 = 0.0f;
        float velocity[3] = {};
        for (int j = 0; j < 3; ++j)
        {
            velocity[j] = (origin[j] - track.m_Position[j]) / dt;
            speed2 += velocity[j] * velocity[j];
        }
        std::memcpy( track.m_Position, origin, sizeof( origin ) );
        track.m_Step = step;
        if (steps > 64 || speed2 > 120.0f * 120.0f)
        {
            ++m_CarFlowJumps;
            return best; // pause, replay jump, reset to the track: keep the old speed
        }
        const float blend = std::min( 1.0f, dt * 4.0f );
        for (int j = 0; j < 3; ++j)
            track.m_Velocity[j] += (velocity[j] - track.m_Velocity[j]) * blend;
        const float speed = std::sqrt( track.m_Velocity[0] * track.m_Velocity[0] + track.m_Velocity[1] * track.m_Velocity[1] +
            track.m_Velocity[2] * track.m_Velocity[2] );
        track.m_Speed = speed;
        m_CarFlowMaxSpeed = std::max( m_CarFlowMaxSpeed, speed );
        if (speed < 0.3f)
            return best;
        // Direction of travel in the space of the part: object axis i in the world is row i of object x view turned into the
        // world; o_i = d . a_i / |a_i|^2. Mirrored parts: x of the part is flipped as in the corners (w4).
        float direction[3] = {};
        for (int i = 0; i < 3; ++i)
        {
            float axis[3] = {};
            to_world( model_view + i * 4, axis );
            const float length2 = axis[0] * axis[0] + axis[1] * axis[1] + axis[2] * axis[2];
            direction[i] = length2 > 1e-12f ? (track.m_Velocity[0] * axis[0] + track.m_Velocity[1] * axis[1] +
                track.m_Velocity[2] * axis[2]) / (length2 * speed) : 0.0f;
        }
        if (mirrored)
            direction[0] = -direction[0];
        // Paket B2: the integer hash of the shader has no period (the turned grid of the large beads never had one): wrapped
        // at 1 km of creep (hours of driving), where float keeps 0.06 mm.
        const float period = 1000.0f;
        const float creep = m_ConfigCarDropFlow * std::max( speed - 8.0f, 0.0f );
        for (int j = 0; j < 3; ++j)
        {
            track.m_DirObject[j] = direction[j];
            track.m_Flow[j] += direction[j] * creep * dt;
            track.m_Flow[j] -= std::floor( track.m_Flow[j] / period ) * period;
        }
        // View space of the direction: x right, y up, z = -forward.
        for (int j = 0; j < 3; ++j)
        {
            const float * axis = j == 0 ? right : (j == 1 ? up : forward);
            const float dot = (track.m_Velocity[0] * axis[0] + track.m_Velocity[1] * axis[1] + track.m_Velocity[2] * axis[2]) / speed;
            track.m_DirView[j] = j == 2 ? -dot : dot;
        }
        return best;
    }
}
