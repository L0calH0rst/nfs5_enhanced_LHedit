// driver_leaves.cpp – Fallen leaves under the trees, whirled up by the cars ('[Leaves]', leaf_litter.h and leaf_draw.h), and what
// the wheels tear out of the grass ('[Grass]', grass_throw.h and grass_draw.h) and the parts that break off in a crash ('[Crash]',
// crash_parts.h): the driver's side of all three. Reads the track once per race, the cars every frame, draws at the end of the main view.
// Part of the Driver class (driver.h); shared helpers are in driver_internal.h.

#include "driver_internal.h"

#include "crash_parts.h"
#include "grass_draw.h"
#include "grass_throw.h"
#include "leaf_draw.h"
#include "leaf_litter.h"
#include "track_ground.h"
#include "track_images.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <exception>
#include <future>

namespace dx11z
{
    namespace
    {
        constexpr std::uintptr_t TRACK_WORLD = 0x00628960; // pointer to the loaded track: +0 path, +4 its container
        constexpr std::uintptr_t MENU = 0x0065B928;
        constexpr std::uintptr_t STEP = 0x00606AC4; // step of the race, 64 per second, stands still in a pause
        constexpr float CARS_WITHIN = 120.0f;
        constexpr float GRASS_WITHIN = 90.0f; // metres, the grass is too small to see farther away
        constexpr std::uintptr_t PARTICLE_DETAIL = 0x006197E0; // particle detail of the game, 0 ... 256
        constexpr std::uint32_t GRASS_SYSTEM = 0x52474452; // 'RDGR', the grass of the game (carpart.dat)
        // Of a wheel of the car (doc/re/05-SIMULATION.md 5.4).
        constexpr std::uintptr_t WHEELS = 0x7B8, WHEEL_SIZE = 0xC4, WHEEL_PLACE = 0x40, WHEEL_IN_AIR = 0x84, WHEEL_SURFACE = 0x8C, WHEEL_SLIDE = 0xB8;
        constexpr std::uint32_t SURFACE_GRASS = 3;
        // Of the car: the last impact, kept until the next one (Sim_CarEventTick 0x410280), and the paint in its description.
        constexpr std::uintptr_t HIT_PLACE = 0x440, HIT_STRENGTH = 0x458, HIT_STEP = 0x45C, DESCRIPTION = 0x558, PAINT = 0x218;

        // Reads the memory of the game: a broken pointer must not end the race.
        bool GuardedReadTrack( const std::uint8_t * container, TrackGeometry & out )
        {
            __try
            {
                return ReadTrackGeometry( container, nullptr, out );
            }
            __except (EXCEPTION_EXECUTE_HANDLER)
            {
                return false;
            }
        }

        bool GuardedReadRoad( const std::uint8_t * container, std::vector<std::array<float, 3>> & out )
        {
            __try
            {
                ReadTrackRoad( container, nullptr, out );
                return true;
            }
            __except (EXCEPTION_EXECUTE_HANDLER)
            {
                return false;
            }
        }

        template <typename T>
        T Peek( std::uintptr_t address )
        {
            T value = {};
            return SafeCopy( reinterpret_cast<const void *>(address), &value, sizeof( value ) ) ? value : T{};
        }
    }

    struct Driver::LeavesState
    {
        LeafDraw m_Draw;
        bool m_Created = false;
        std::uint32_t m_Container = 0; // of the track read last
        std::string m_Path;
        struct Track
        {
            std::shared_ptr<const TrackGround> m_Ground;
            std::unique_ptr<LeafLitter> m_Litter;
        };
        std::future<Track> m_Job;
        std::shared_ptr<const TrackGround> m_Ground;
        std::unique_ptr<LeafLitter> m_Litter;
        std::vector<LeafLitter::Car> m_Cars;
        GrassThrow m_Grass;
        GrassDraw m_GrassDraw;
        bool m_GrassCreated = false; // draws grass and crash parts
        bool m_GrassOn = false, m_CrashOn = false;
        CrashParts m_Crash;
        std::vector<CrashParts::Car> m_CrashCars;
        std::uint32_t m_GrassFlip = 0; // frame in which it was drawn last
        std::vector<GrassThrow::Car> m_GrassCars;
        std::size_t m_MostPieces = 0;
        std::int32_t m_Step = 0;
        std::int64_t m_StepAt = 0, m_FrameAt = 0;
        double m_Frequency = 1.0;
        LeafDraw::Constants m_Constants;
        ULONGLONG m_NextReport = 0;
        std::size_t m_MostFlying = 0;
    };

    Driver::LeavesPtr::LeavesPtr() = default;
    Driver::LeavesPtr::~LeavesPtr() = default;

    void Driver::CreateLeaves( const std::function<bool( const char *, std::size_t, const char *, const char *, ComPtr<ID3DBlob> & )> & build )
    {
        if (m_ConfigLeaves == 0 && m_ConfigGrass == 0 && m_ConfigCrash == 0)
            return;
        m_Leaves.m_State = std::make_unique<LeavesState>();
        m_Leaves.m_State->m_Created = m_ConfigLeaves != 0 && m_Leaves.m_State->m_Draw.Create( m_Device.Get(), build, m_ReversedZ );
        m_Leaves.m_State->m_GrassCreated = (m_ConfigGrass != 0 || m_ConfigCrash != 0) && m_Leaves.m_State->m_GrassDraw.Create( m_Device.Get(), build, m_ReversedZ );
        m_Leaves.m_State->m_GrassOn = m_ConfigGrass != 0 && m_Leaves.m_State->m_GrassCreated;
        m_Leaves.m_State->m_CrashOn = m_ConfigCrash != 0 && m_Leaves.m_State->m_GrassCreated;
        LARGE_INTEGER frequency = {};
        ::QueryPerformanceFrequency( &frequency );
        m_Leaves.m_State->m_Frequency = static_cast<double>(frequency.QuadPart);
        if ((m_ConfigGrass != 0 || m_ConfigCrash != 0) && !m_Leaves.m_State->m_GrassCreated)
            Log( "Grass, crash parts: shaders or states FAILED, as in the game" );
        if (m_ConfigLeaves != 0 && !m_Leaves.m_State->m_Created)
            Log( "Leaves: shaders or states FAILED, no leaves" );
    }

    void Driver::ReleaseLeaves()
    {
        m_Leaves.m_State.reset();
    }

    // The grass of the game, in the view where the new one is drawn. The mirror keeps it.
    bool Driver::HidesGameGrass( const void * system ) const
    {
        const LeavesState * state = m_Leaves.m_State.get();
        if (state == nullptr || !state->m_GrassOn || !m_ReflViewIsMain || state->m_GrassFlip == 0 || m_FlipCount - state->m_GrassFlip > 2)
            return false;
        // System +0x24 its definition, the name stands right before it.
        const auto definition = Peek<std::uint32_t>( reinterpret_cast<std::uintptr_t>(system) + 0x24 );
        return definition != 0 && Peek<std::uint32_t>( definition - 4 ) == GRASS_SYSTEM;
    }

    // Another track: reads it here, lays out the leaves on a thread. True when there are leaves to draw.
    bool Driver::UpdateLeavesTrack()
    {
        LeavesState & state = *m_Leaves.m_State;
        const auto track = Peek<std::uint32_t>( TRACK_WORLD );
        const auto container = track != 0 ? Peek<std::uint32_t>( track + 4 ) : 0u;
        char path[128] = {};
        if (const auto name = track != 0 ? Peek<std::uint32_t>( track ) : 0u; name != 0)
            for (std::size_t i = 0; i + 1 < sizeof( path ); ++i)
                if ((path[i] = Peek<char>( name + i )) == 0)
                    break;
        if (container != state.m_Container || state.m_Path != path)
        {
            state.m_Container = container;
            state.m_Path = path;
            state.m_Draw.Clear();
            state.m_Job = {};
            state.m_Litter.reset();
            state.m_Ground.reset();
            state.m_Grass.Reset();
            state.m_Crash.Reset();
            state.m_Step = 0;
            TrackGeometry geometry;
            std::vector<std::array<float, 3>> road;
            const auto * data = reinterpret_cast<const std::uint8_t *>(static_cast<std::uintptr_t>(container));
            if (container == 0 || !GuardedReadTrack( data, geometry ) || !GuardedReadRoad( data, road ))
            {
                Log( "Leaves: track '%s' at %08X not readable, no leaves, grass on level ground", path, static_cast<unsigned>(container) );
                return false;
            }
            LeafLitter::Settings settings;
            settings.m_Density = m_ConfigLeavesDensity;
            state.m_MostFlying = settings.m_MostFlying;
            state.m_Job = std::async( std::launch::async,
                [work = std::move( geometry ), road = std::move( road ), settings, leaves = state.m_Created, images = state.m_GrassOn ? state.m_Path + ".fsh" : std::string()]() mutable
            {
                LeavesState::Track made;
                try
                {
                    // The colour of the grass is that of its texture. Not readable: a colour for all.
                    std::vector<std::uint32_t> whole;
                    if (!images.empty())
                        ReadTrackImages( images, work, whole );
                    const RoadMap map( road );
                    auto ground = std::make_shared<TrackGround>();
                    if (!ground->Build( work, map ))
                        return made;
                    made.m_Ground = std::move( ground );
                    if (!leaves)
                        return made;
                    auto litter = std::make_unique<LeafLitter>();
                    if (litter->Build( work, map, made.m_Ground, settings ))
                        made.m_Litter = std::move( litter );
                }
                catch (const std::exception &) // the game leaves little room at times
                {
                    made.m_Litter.reset();
                }
                return made;
            } );
        }
        if (state.m_Job.valid() && state.m_Job.wait_for( std::chrono::seconds( 0 ) ) == std::future_status::ready)
        {
            LeavesState::Track made = state.m_Job.get();
            state.m_Ground = std::move( made.m_Ground );
            state.m_Litter = std::move( made.m_Litter );
            const bool ok = state.m_Litter != nullptr && state.m_Draw.SetLeaves( m_Device.Get(), *state.m_Litter, state.m_MostFlying );
            Log( "Leaves: track '%s', ground %s, %zu leaves in %zu squares, %zu trees%s", state.m_Path.c_str(), state.m_Ground ? "read" : "FAILED", state.m_Litter ? state.m_Litter->Leaves().size() : 0,
                state.m_Litter ? state.m_Litter->Cells().size() : 0, state.m_Litter ? state.m_Litter->Trees() : 0, ok || !state.m_Created ? "" : state.m_Litter ? ", buffers FAILED" : ", no group of trees that lose leaves" );
            if (!ok)
                state.m_Litter.reset();
        }
        return state.m_Created && state.m_Litter != nullptr && state.m_Draw.Ready();
    }

    // Moves leaves and grass on by the time since the last frame, while the race runs.
    void Driver::StepLeaves( bool leaves )
    {
        LeavesState & state = *m_Leaves.m_State;
        const std::int64_t now = PerfNow();
        const auto step = Peek<std::int32_t>( STEP );
        if (step < state.m_Step) // the race began again
        {
            if (leaves)
                state.m_Litter->Reset();
            state.m_Grass.Reset();
            state.m_Crash.Reset();
        }
        if (step != state.m_Step)
            state.m_StepAt = now;
        state.m_Step = step;
        const double passed = static_cast<double>(now - state.m_FrameAt) / state.m_Frequency;
        state.m_FrameAt = now;
        // The race moves in 1/64 s, the leaves with every frame. In a pause the steps stand still.
        const bool runs = static_cast<double>(now - state.m_StepAt) / state.m_Frequency < 0.06;
        if (leaves)
            state.m_Litter->Look( m_ReflWorldPosition, m_ConfigLeavesDistance );
        if (!runs)
            return;

        state.m_Cars.clear();
        state.m_GrassCars.clear();
        state.m_CrashCars.clear();
        for (std::uint32_t i = 0; i < 64; ++i)
        {
            const std::uintptr_t car = RacerCar( i );
            LeafLitter::Car c;
            if (car == 0 || !SafeCopy( reinterpret_cast<const void *>(car + 0x330), c.m_Place, sizeof( c.m_Place ) ) ||
                !SafeCopy( reinterpret_cast<const void *>(car + 0x33C), c.m_Speed, sizeof( c.m_Speed ) ) ||
                !SafeCopy( reinterpret_cast<const void *>(car + 0x364), c.m_Turn, sizeof( c.m_Turn ) ) ||
                !SafeCopy( reinterpret_cast<const void *>(car + 0x3A8), c.m_Half, sizeof( c.m_Half ) ))
                continue;
            float away = 0.0f, speed = 0.0f;
            for (int k = 0; k < 3; ++k)
            {
                away += (c.m_Place[k] - m_ReflWorldPosition[k]) * (c.m_Place[k] - m_ReflWorldPosition[k]);
                speed += c.m_Speed[k] * c.m_Speed[k];
            }
            // Written this way round so that broken numbers fail as well.
            if (!(away < CARS_WITHIN * CARS_WITHIN) || !(speed < 200.0f * 200.0f) || !(c.m_Half[0] > 0.3f && c.m_Half[0] < 3.0f) ||
                !(c.m_Half[1] > 0.2f && c.m_Half[1] < 4.0f) || !(c.m_Half[2] > 0.8f && c.m_Half[2] < 12.0f))
                continue;
            state.m_Cars.push_back( c );
            if (state.m_CrashOn)
            {
                CrashParts::Car & h = state.m_CrashCars.emplace_back();
                h.m_Id = static_cast<std::uint32_t>(car);
                std::copy_n( c.m_Place, 3, h.m_Place );
                std::copy_n( c.m_Turn, 9, h.m_Turn );
                std::copy_n( c.m_Half, 3, h.m_Half );
                std::copy_n( c.m_Speed, 3, h.m_Speed );
                h.m_HitStep = Peek<std::int32_t>( car + HIT_STEP );
                h.m_Hit = Peek<float>( car + HIT_STRENGTH );
                if (!SafeCopy( reinterpret_cast<const void *>(car + HIT_PLACE), h.m_HitPlace, sizeof( h.m_HitPlace ) ))
                    h.m_Hit = 0.0f;
                const auto description = Peek<std::uint32_t>( car + DESCRIPTION );
                const auto paint = description != 0 ? Peek<std::uint32_t>( description + PAINT ) : 0u; // ARGB
                if (paint != 0)
                    for (int k = 0; k < 3; ++k)
                        h.m_Paint[k] = static_cast<float>((paint >> (16 - 8 * k)) & 0xFFu) / 255.0f;
            }
            std::uint8_t wheels[4 * WHEEL_SIZE];
            if (!state.m_GrassOn || !(away < GRASS_WITHIN * GRASS_WITHIN) || !SafeCopy( reinterpret_cast<const void *>(car + WHEELS), wheels, sizeof( wheels ) ))
                continue;
            GrassThrow::Car & g = state.m_GrassCars.emplace_back();
            g.m_Id = static_cast<std::uint32_t>(car);
            std::copy_n( c.m_Place, 3, g.m_Place );
            std::copy_n( c.m_Turn, 9, g.m_Turn );
            std::copy_n( c.m_Half, 3, g.m_Half );
            std::copy_n( c.m_Speed, 3, g.m_Speed );
            for (std::size_t w = 0; w < 4; ++w)
            {
                const std::uint8_t * from = wheels + w * WHEEL_SIZE;
                std::uint32_t in_air = 0, surface = 0;
                float slide = 0.0f;
                std::memcpy( g.m_Wheels[w].m_Place, from + WHEEL_PLACE, 12 );
                std::memcpy( &in_air, from + WHEEL_IN_AIR, 4 );
                std::memcpy( &surface, from + WHEEL_SURFACE, 4 );
                std::memcpy( &slide, from + WHEEL_SLIDE, 4 );
                float off = 0.0f;
                for (int k = 0; k < 3; ++k)
                    off += (g.m_Wheels[w].m_Place[k] - c.m_Place[k]) * (g.m_Wheels[w].m_Place[k] - c.m_Place[k]);
                g.m_Wheels[w].m_Slide = slide > 0.0f && slide < 100.0f ? std::min( slide, 1.0f ) : 0.0f;
                g.m_Wheels[w].m_Grass = in_air == 0 && (surface & 0xFu) == SURFACE_GRASS && off < 8.0f * 8.0f;
            }
        }
        const bool storm = m_WeatherFxOn && m_WeatherFx[15] > 3.5f;
        const float blow = storm ? (m_WeatherStateOn && m_WeatherState[5] > 0.0f ? m_WeatherState[5] : 1.8f) : 0.4f;
        const float wind[3] = { blow, 0.0f, 0.5f * blow };
        const float seconds = static_cast<float>(std::clamp( passed, 0.0, 0.05 )), wet = std::clamp( m_WetAmount, 0.0f, 1.0f );
        if (leaves)
            state.m_Litter->Step( seconds, state.m_Cars, wind, wet, m_ConfigLeavesSwirl );
        if (!state.m_GrassCreated)
            return;
        const float detail = static_cast<float>(std::clamp( Peek<std::int32_t>( PARTICLE_DETAIL ), 0, 256 )) / 256.0f;
        if (state.m_CrashOn)
        {
            CrashParts::Settings crash;
            crash.m_Amount = m_ConfigCrashAmount * detail;
            crash.m_Size = m_ConfigCrashSize;
            crash.m_Stay = m_ConfigCrashStay;
            const std::size_t before = state.m_Crash.Crashes(), parts = state.m_Crash.Pieces().size();
            state.m_Crash.Step( seconds, state.m_CrashCars, state.m_Ground.get(), crash );
            if (state.m_Crash.Crashes() != before && state.m_Crash.Crashes() <= 20)
                for (const CrashParts::Car & car : state.m_CrashCars)
                    if (step - car.m_HitStep < 8 && car.m_Hit >= CrashParts::WEAKEST)
                        Log( "Crash parts: car %08X strength %.0f at step %d, paint %.2f %.2f %.2f, parts %zu -> %zu", car.m_Id, car.m_Hit, car.m_HitStep, car.m_Paint[0],
                            car.m_Paint[1], car.m_Paint[2], parts, state.m_Crash.Pieces().size() );
        }
        if (!state.m_GrassOn)
            return;
        GrassThrow::Settings settings;
        settings.m_Amount = m_ConfigGrassAmount * detail;
        settings.m_Dust = m_ConfigGrassDust * detail;
        settings.m_Stay = m_ConfigGrassStay;
        state.m_Grass.Step( seconds, state.m_GrassCars, state.m_Ground.get(), wind, wet, settings );
        state.m_MostPieces = std::max( state.m_MostPieces, state.m_Grass.Pieces().size() );
    }

    // At the end of the main view's render queue, after the light of the track and before anything mirrors or darkens it.
    void Driver::DrawLeaves()
    {
        LeavesState * state = m_Leaves.m_State.get();
        if (state == nullptr || (!state->m_Created && !state->m_GrassCreated) || !m_ReflViewIsMain || !m_ReflCameraValid || !m_ReflWorldFresh || !m_FrameView ||
            !m_DepthView || m_ReflViewport[2] == 0.0f || m_ReflViewport[3] == 0.0f || Peek<std::int32_t>( MENU ) != 0)
            return;
        FrameLog::Scope frame_section( m_FrameLog, kFrameParticles );
        const bool leaves = UpdateLeavesTrack();
        StepLeaves( leaves );
        if (state->m_GrassOn)
            state->m_GrassFlip = m_FlipCount;
        const bool grass = state->m_GrassCreated && !(state->m_Crash.Pieces().empty() && state->m_Grass.Pieces().empty() && state->m_Grass.Dust( m_ReflWorldPosition ).empty());
        if (!leaves && !grass)
            return;

        LeafDraw::Constants & k = state->m_Constants;
        k = {};
        ClipOfWorld( k.m_ClipOfWorld );
        for (int i = 0; i < 3; ++i)
        {
            k.m_Right[i] = m_ReflWorldRows[i];
            k.m_Up[i] = m_ReflWorldRows[3 + i];
            k.m_Forward[i] = m_ReflWorldRows[6 + i];
            k.m_Eye[i] = m_ReflWorldPosition[i];
        }
        k.m_Right[3] = m_ConfigLeavesSize;
        k.m_Up[3] = m_ConfigLeavesDistance;
        const float * m = k.m_ClipOfWorld;
        k.m_Forward[3] = std::max( 0.5f * static_cast<float>(m_RenderHeight) * std::sqrt( m[1] * m[1] + m[5] * m[5] + m[9] * m[9] ), 1.0f );
        k.m_Depth[0] = m_DepthScale;
        k.m_Depth[1] = m_DepthOffset;
        k.m_Depth[2] = std::clamp( m_WetAmount, 0.0f, 1.0f );
        const bool light = m_TrackLight != nullptr && m_TrackLightFlip == m_FlipCount;
        k.m_Grade[3] = !light ? 0.0f : m_NightWhole ? 3.0f : m_NightLamps ? 2.0f : 1.0f;
        const bool weather = WeatherFxFrame();
        if (!NightColour( k.m_Grade ))
            for (int c = 0; c < 3; ++c)
                k.m_Grade[c] = weather && m_WeatherGrade ? m_WeatherFx[c] : 1.0f;
        if (m_AoFogMode >= 0)
        {
            for (int i = 0; i < 3; ++i)
                k.m_Fog[i] = m_AoFogParams[i];
            k.m_Fog[3] = static_cast<float>(m_AoFogMode);
            k.m_FogColour[3] = m_AoFogParams[3];
            for (std::size_t i = 0; i < 256; ++i)
                k.m_FogTable[i] = static_cast<float>(m_AoFogTable[i]) / 255.0f;
        }
        float fog[4] = {};
        ColorToFloat4( 0xFF000000u | m_CloudFog, fog );
        for (int c = 0; c < 3; ++c)
        {
            k.m_FogColour[c] = fog[c] * k.m_Grade[c];
            k.m_Snow[c] = m_WeatherFx[11 + c];
        }
        k.m_Snow[3] = m_WeatherFxOn ? std::clamp( m_WeatherFx[7], 0.0f, 1.0f ) : 0.0f;

        // The lights of the cars, as the rain has them.
        float clip_of_view[16] = {}, view_of_clip[16] = {}, viewport[4] = {};
        const bool car_light = ReadCamera( clip_of_view, view_of_clip, viewport ) && PrecipLightsUpload( clip_of_view, 90.0f ) && m_HeadMapView && m_HeadSampler;
        k.m_Eye[3] = car_light ? 1.0f : 0.0f;
        if (car_light)
        {
            ID3D11Buffer * lights = m_PrecipLights.Get();
            ID3D11ShaderResourceView * head_map = m_HeadMapView.Get();
            ID3D11SamplerState * head_sampler = m_HeadSampler.Get();
            m_Context->VSSetConstantBuffers( 1, 1, &lights );
            m_Context->VSSetShaderResources( 1, 1, &head_map );
            m_Context->VSSetSamplers( 1, 1, &head_sampler );
        }

        ID3D11RenderTargetView * target = m_FrameView.Get();
        m_Context->OMSetRenderTargets( 1, &target, m_DepthView.Get() );
        const D3D11_VIEWPORT full = { 0.0f, 0.0f, static_cast<float>(m_RenderWidth), static_cast<float>(m_RenderHeight), 0.0f, 1.0f };
        m_Context->RSSetViewports( 1, &full );
        const D3D11_RECT scissor = m_ReflClip;
        m_Context->RSSetScissorRects( 1, &scissor );
        ID3D11ShaderResourceView * picture = light ? m_TrackLight : nullptr;
        m_Context->PSSetShaderResources( 5, 1, &picture );
        BindLooseLight( light && !(m_NightLamps && !m_NightWhole) );
        const std::size_t drawn = leaves ? state->m_Draw.Draw( GpuContext(), *state->m_Litter, k, m_Samples > 1 ) : 0;
        if (grass)
        {
            k.m_Right[3] = m_ConfigGrassSize;
            k.m_Up[3] = GRASS_WITHIN;
            state->m_GrassDraw.Draw( GpuContext(), state->m_Grass, state->m_Crash, k, m_Samples > 1 );
        }

        ID3D11Buffer * no_buffer = nullptr;
        ID3D11ShaderResourceView * no_view = nullptr;
        m_Context->VSSetConstantBuffers( 1, 1, &no_buffer );
        m_Context->VSSetShaderResources( 1, 1, &no_view );
        m_Context.Forget();
        InvalidatePipeline();

        if (const ULONGLONG now = ::GetTickCount64(); now >= state->m_NextReport)
        {
            state->m_NextReport = now + 30000;
            Log( "Leaves: %zu drawn, %zu in the air, grass %zu pieces (most %zu), crash parts %zu (%zu crashes), %zu cars near, light %.0f, car lights %d, wet %.2f, snow %.2f", drawn,
                leaves ? state->m_Litter->Flying().size() : 0, state->m_Grass.Pieces().size(), state->m_MostPieces, state->m_Crash.Pieces().size(),
                state->m_Crash.Crashes(),
                state->m_Cars.size(), k.m_Grade[3], car_light ? 1 : 0, k.m_Depth[2], k.m_Snow[3] );
        }
    }
}
