// driver_spritelight.cpp – Spray, smoke and dirt of the cars in the light of the track ('[Particles] TrackLight').
// The game draws these sprites in the fixed colour of their definition, on every track and at every place the same: in the
// shadow and at dusk they glowed against the road. Here the vertex shader looks up what the ground around them is lit with
// (track_light.h). Night, storm and fog reach them as before, on top of it.
// Part of the Driver class (driver.h); shared helpers are in driver_internal.h.

#include "driver_internal.h"

#include "track_light.h"

#include <algorithm>
#include <cmath>
#include <future>

namespace dx11z
{
    namespace
    {
        constexpr std::uintptr_t TRACK_WORLD = 0x00628960; // pointer to the loaded track: +0 path, +4 its container

        constexpr float SMOKE_BRIGHTER = 0.9f; // tire smoke against the light on the road, see SpriteLight in shaders_scene.h

        constexpr std::uint32_t Tag( const char ( & name )[5] )
        {
            return static_cast<std::uint32_t>(name[0]) | static_cast<std::uint32_t>(name[1]) << 8 | static_cast<std::uint32_t>(name[2]) << 16 |
                static_cast<std::uint32_t>(name[3]) << 24;
        }

        // The systems of the cars (carpart.dat) and LFSP's exhaust smoke: one colour for all tracks. Those that belong to a track
        // (chimneys, steam, waterfalls, fire) have the light of their place in their colours already.
        // Left out of the cars': sparks (CSPK) and the additive tail pipe smoke (SMTP).
        constexpr std::uint32_t LIT_SYSTEMS[] = { Tag( "WTSP" ), Tag( "SMFT" ), Tag( "SMRT" ), Tag( "SMDG" ), Tag( "RDSN" ), Tag( "RDDT" ), Tag( "RDGR" ), Tag( "VEXH" ) };
        // Large and blurred ones: they lose nothing in a layer of half the size ('[Particles] HalfRes').
        constexpr std::uint32_t SOFT_SYSTEMS[] = { Tag( "WTSP" ), Tag( "SMFT" ), Tag( "SMRT" ), Tag( "SMDG" ), Tag( "RDSN" ), Tag( "RDDT" ), Tag( "VEXH" ) };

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

        template <typename T>
        T Peek( std::uintptr_t address )
        {
            T value = {};
            return SafeCopy( reinterpret_cast<const void *>(address), &value, sizeof( value ) ) ? value : T{};
        }
    }

    struct Driver::SpriteLightState
    {
        std::uint32_t m_Container = 0; // of the track read last
        std::string m_Path;
        std::uint32_t m_TrackFlip = 0xFFFFFFFFu;
        std::future<TrackLight> m_Job;
        ComPtr<ID3D11ShaderResourceView> m_View;
        float m_Origin[2] = {};
        float m_CellSize = 8.0f;

        // Camera of the view drawn now.
        std::uint32_t m_CameraFlip = 0xFFFFFFFFu;
        RECT m_CameraClip = {};
        bool m_CameraOk = false;
        float m_WorldOfScreen[16] = {}; // (x w, y w, w, 1) of a corner -> world
        float m_CellOfScreen[16] = {}; // -> cells of the map, height in metres

        // Sun of the track, noted by the sun shadows in the same frame.
        std::uint32_t m_SunFlip = 0xFFFFFFFFu;
        float m_Shade[3] = {};
        float m_Sun[3] = {}; // on level ground
        float m_Clouds = 0.0f;

        std::uintptr_t m_System = 0;
        std::uint32_t m_Tag = 0;
        std::uint64_t m_Draws = 0;
        ULONGLONG m_NextReport = 0;
    };

    Driver::SpriteLightPtr::SpriteLightPtr() = default;
    Driver::SpriteLightPtr::~SpriteLightPtr() = default;

    void Driver::ReleaseSpriteLight()
    {
        m_SpriteLight.m_State.reset();
        m_SpriteLightWanted = false;
    }

    // From the sun shadows, each time they are drawn over the main view: 'weather' 1 clear sky ... 0 rain clouds. Under clouds
    // the sun goes from the road, so it has to go from the particles too.
    void Driver::NoteSpriteSun( const SunLight & light, float weather )
    {
        SpriteLightState * state = m_SpriteLight.m_State.get();
        if (state == nullptr)
            return;
        const bool fresh = LooseGround() != nullptr;
        const float length = std::sqrt( light.m_Position[0] * light.m_Position[0] + light.m_Position[1] * light.m_Position[1] + light.m_Position[2] * light.m_Position[2] );
        const float up = length > 1.0f ? std::max( light.m_Position[1] / length, 0.0f ) : 0.0f;
        for (int c = 0; c < 3; ++c)
        {
            state->m_Shade[c] = std::max( fresh ? light.m_NewSky[c] : light.m_Shade[c], 0.0f );
            state->m_Sun[c] = std::max( fresh ? light.m_NewSun[c] : light.m_Sun[c], 0.0f ) * up;
        }
        state->m_Clouds = std::clamp( 1.0f - weather, 0.0f, 1.0f );
        state->m_SunFlip = m_FlipCount;
    }

    // Before each particle system of the game: is it one that takes the light, and is there a map of the track?
    void Driver::BeginSpriteLight( const void * system )
    {
        m_SpriteLightWanted = false;
        // System +0x24 its definition, the name stands right before it.
        const auto definition = Peek<std::uint32_t>( reinterpret_cast<std::uintptr_t>(system) + 0x24 );
        const std::uint32_t tag = definition != 0 ? Peek<std::uint32_t>( definition - 4 ) : 0;
        m_ParticleSoft = std::find( std::begin( SOFT_SYSTEMS ), std::end( SOFT_SYSTEMS ), tag ) != std::end( SOFT_SYSTEMS );
        if (m_ConfigTrackLight <= 0.0f || !m_Device)
            return;
        if (!m_SpriteLight.m_State)
            m_SpriteLight.m_State = std::make_unique<SpriteLightState>();
        SpriteLightState & state = *m_SpriteLight.m_State;
        state.m_System = reinterpret_cast<std::uintptr_t>(system);
        state.m_Tag = tag;

        // Another track? The hook runs from the first frame of a race on, also without a single particle.
        if (state.m_TrackFlip != m_FlipCount)
        {
            state.m_TrackFlip = m_FlipCount;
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
                state.m_View.Reset();
                state.m_Job = {};
                const std::int64_t start = PerfNow();
                TrackGeometry geometry;
                if (container == 0 || !GuardedReadTrack( reinterpret_cast<const std::uint8_t *>(static_cast<std::uintptr_t>(container)), geometry ))
                {
                    Log( "Particle light: track '%s' at %08X not readable, particles as in the game", path, static_cast<unsigned>(container) );
                    return;
                }
                LARGE_INTEGER frequency = {};
                ::QueryPerformanceFrequency( &frequency );
                Log( "Particle light: track '%s' read, %.1f ms", path,
                    static_cast<double>(PerfNow() - start) * 1000.0 / static_cast<double>(frequency.QuadPart) );
                state.m_Job = std::async( std::launch::async, [work = std::move( geometry )]()
                {
                    TrackLight map;
                    if (!BuildTrackLight( work, map ))
                        map = {};
                    return map;
                } );
            }
            if (state.m_Job.valid() && state.m_Job.wait_for( std::chrono::seconds( 0 ) ) == std::future_status::ready)
            {
                const TrackLight map = state.m_Job.get();
                ComPtr<ID3D11Texture2D> texture;
                if (!map.m_Cells.empty())
                {
                    D3D11_TEXTURE2D_DESC desc = {};
                    desc.Width = static_cast<UINT>(map.m_Width);
                    desc.Height = static_cast<UINT>(map.m_Height);
                    desc.MipLevels = 1;
                    desc.ArraySize = TrackLight::LAYERS;
                    desc.Format = DXGI_FORMAT_R16G16B16A16_SNORM;
                    desc.SampleDesc.Count = 1;
                    desc.Usage = D3D11_USAGE_IMMUTABLE;
                    desc.BindFlags = D3D11_BIND_SHADER_RESOURCE;
                    D3D11_SUBRESOURCE_DATA data[TrackLight::LAYERS] = {};
                    for (int layer = 0; layer < TrackLight::LAYERS; ++layer)
                    {
                        data[layer].pSysMem = map.m_Cells.data() + static_cast<std::size_t>(layer) * desc.Width * desc.Height;
                        data[layer].SysMemPitch = desc.Width * sizeof( TrackLight::Cell );
                    }
                    if (SUCCEEDED( m_Device->CreateTexture2D( &desc, data, texture.Put() ) ))
                        m_Device->CreateShaderResourceView( texture.Get(), nullptr, state.m_View.Put() );
                }
                std::copy( map.m_Origin, map.m_Origin + 2, state.m_Origin );
                state.m_CellSize = map.m_CellSize;
                state.m_NextReport = 0;
                Log( "Particle light: map of the track %s, %d x %d cells of %.1f m", state.m_View ? "ready" : "FAILED, particles as in the game",
                    map.m_Width, map.m_Height, map.m_CellSize );
            }
        }
        if (!state.m_View)
            return;

        m_SpriteLightWanted = std::find( std::begin( LIT_SYSTEMS ), std::end( LIT_SYSTEMS ), state.m_Tag ) != std::end( LIT_SYSTEMS );
    }

    // Constants of one particle draw. Only normal blending: what adds light (sparks, flames) needs none.
    void Driver::SetSpriteLight( DrawConstants & constants )
    {
        SpriteLightState & state = *m_SpriteLight.m_State;
        const auto & render = m_D3D.m_Render;
        if (render[rs::ALPHABLENDENABLE] == 0 || (render[rs::SRCBLEND] != 12 && (render[rs::SRCBLEND] != 5 || render[rs::DESTBLEND] != 6)))
            return;

        // Once per view; the rear view mirror has a clip rectangle of its own.
        if (state.m_CameraFlip != m_FlipCount || !::EqualRect( &state.m_CameraClip, &m_Clip ))
        {
            state.m_CameraFlip = m_FlipCount;
            state.m_CameraClip = m_Clip;
            float clip_of_view[16] = {}, view_of_clip[16] = {}, viewport[4] = {}, rows[9] = {}, eye[3] = {};
            state.m_CameraOk = ReadCamera( clip_of_view, view_of_clip, viewport ) && ReadWorldCamera( rows, eye );
            if (state.m_CameraOk)
            {
                // Screen x w = xc fx + cx w, back to (xc, yc, w), to the view (right, up, -forward), to the world.
                const float clip_of_screen[16] = { 1.0f / viewport[0], 0.0f, 0.0f, 0.0f, 0.0f, 1.0f / viewport[1], 0.0f, 0.0f,
                    -viewport[2] / viewport[0], -viewport[3] / viewport[1], 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f };
                const float world_of_view[16] = { rows[0], rows[1], rows[2], 0.0f, rows[3], rows[4], rows[5], 0.0f,
                    -rows[6], -rows[7], -rows[8], 0.0f, eye[0], eye[1], eye[2], 1.0f };
                float view_of_screen[16] = {};
                Multiply( clip_of_screen, view_of_clip, view_of_screen );
                Multiply( view_of_screen, world_of_view, state.m_WorldOfScreen );
                std::copy( std::begin( state.m_WorldOfScreen ), std::end( state.m_WorldOfScreen ), state.m_CellOfScreen );
                for (int r = 0; r < 4; ++r)
                {
                    state.m_CellOfScreen[r * 4] /= state.m_CellSize;
                    state.m_CellOfScreen[r * 4 + 2] /= state.m_CellSize;
                }
                state.m_CellOfScreen[12] -= state.m_Origin[0] / state.m_CellSize;
                state.m_CellOfScreen[14] -= state.m_Origin[1] / state.m_CellSize;
            }
        }
        if (!state.m_CameraOk)
            return;

        std::memcpy( constants.m_SnowToWorld, state.m_CellOfScreen, sizeof( constants.m_SnowToWorld ) );
        // In the places of the snow, see g_Weather in shaders_scene.h: the block of the constants keeps its size.
        constants.m_Weather[0] = -m_ConfigTrackLight;
        constants.m_Weather[1] = 0.0f;
        constants.m_Weather[3] = state.m_Tag == Tag( "SMFT" ) || state.m_Tag == Tag( "SMRT" ) ? -SMOKE_BRIGHTER : 0.0f;
        if (state.m_SunFlip == m_FlipCount && m_ReflViewIsMain)
        {
            std::uint32_t sun = 0;
            for (int c = 0; c < 3; ++c)
            {
                sun = sun << 8 | static_cast<std::uint32_t>(std::lround( std::min( state.m_Sun[c], 1.0f ) * 255.0f ));
                constants.m_Weather2[1 + c] = state.m_Shade[c];
            }
            constants.m_Weather[1] = state.m_Clouds;
            constants.m_Weather[2] = static_cast<float>(sun);
        }
        ID3D11ShaderResourceView * const fresh = LooseGround();
        ID3D11ShaderResourceView * view = fresh != nullptr ? fresh : state.m_View.Get();
        m_Context->VSSetShaderResources( 4, 1, &view );
        ++state.m_Draws;

        // Now and then: does a corner of the sprites come out where the game has the particle?
        const ULONGLONG now = ::GetTickCount64();
        if (now < state.m_NextReport)
            return;
        float at[3] = {};
        const auto first = Peek<std::uint32_t>( state.m_System + 0x20 );
        if (first == 0 || !SafeCopy( reinterpret_cast<const void *>(static_cast<std::uintptr_t>(first) + 4), at, sizeof( at ) ))
            return;
        if ((Peek<std::uint8_t>( state.m_System + 0x2E ) & 1) != 0) // places relative to the emitter
            for (int j = 0; j < 3; ++j)
                at[j] += Peek<float>( Peek<std::uint32_t>( state.m_System + 0x4C ) + static_cast<std::uintptr_t>(j) * 4 );
        float nearest = 1e9f;
        for (const TlVertex & corner : m_BatchVertices)
        {
            if (!(corner.m_Rhw > 0.0f))
                continue;
            const float w = 1.0f / corner.m_Rhw, screen[4] = { corner.m_X * w, corner.m_Y * w, w, 1.0f };
            float away = 0.0f;
            for (int j = 0; j < 3; ++j)
            {
                float place = -at[j];
                for (int r = 0; r < 4; ++r)
                    place += screen[r] * state.m_WorldOfScreen[r * 4 + j];
                away += place * place;
            }
            nearest = std::min( nearest, std::sqrt( away ) );
        }
        state.m_NextReport = now + 30000;
        const char name[5] = { static_cast<char>(state.m_Tag), static_cast<char>(state.m_Tag >> 8), static_cast<char>(state.m_Tag >> 16), static_cast<char>(state.m_Tag >> 24), 0 };
        Log( "Particle light: %llu draws; '%s' at %.1f %.1f %.1f, nearest corner %.2f m from it (should be about the size of the sprite), clouds %.2f",
            static_cast<unsigned long long>(state.m_Draws), name, at[0], at[1], at[2], nearest, constants.m_Weather[1] );
    }
}
