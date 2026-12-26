// driver_sunshadow.cpp – Shadows of the sun on the track ('[SunShadows]'): the driver's side of sun_shadow.h.
// Reads the track and the cars from the game, asks for the light of the track on a thread, draws at the end of the main view.
// Part of the Driver class (driver.h); shared helpers are in driver_internal.h.

#include "driver_internal.h"
#include "loose_light.h"

#include "driver_bake.h"
#include "menu_baker.h"
#include "track_images.h"
#include "track_prep.h"
#include "track_suns.h"
#include "sun_shadow.h"

#include <algorithm>
#include <cmath>
#include <future>

namespace dx11z
{
    namespace
    {
        constexpr std::uintptr_t TRACK_WORLD = 0x00628960; // pointer to the loaded track: +0 path, +4 its container
        constexpr std::uintptr_t MENU = 0x0065B928;
        constexpr std::uintptr_t NIGHT = 0x00628A28;
        constexpr std::size_t MAX_CASTERS = 24;
        constexpr int MOST_WAIT = 2500; // ms, for the light at the start of a race

        // The readers walk through the memory of the game: a broken pointer must not end the race.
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

        bool GuardedReadPart( const CarPartSource & part, const std::vector<std::uint32_t> & windows, std::vector<TrackVertex> & out )
        {
            __try
            {
                ReadCarPart( part, nullptr, windows, out );
                return true;
            }
            __except (EXCEPTION_EXECUTE_HANDLER)
            {
                return false;
            }
        }

        bool GuardedReadWindows( const std::uint8_t * container, std::vector<std::uint32_t> & out )
        {
            __try
            {
                ReadCarWindows( container, nullptr, out );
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

        // Entry of a layer (R3DCarLOD, 0x54 bytes).
        struct LayerEntry
        {
            std::uint32_t m_Part; // 'Arti' entry
            std::uint8_t m_Unused[0x3C];
            std::uint32_t m_Positions; // +0x40 corners moved by damage or an animation, or 0
            std::uint32_t m_Head; // +0x44 kind of the part
            std::uint32_t m_Level; // +0x48
            std::uint8_t m_Rest[8];
        };
        static_assert( sizeof( LayerEntry ) == 0x54 );
    }

    struct Driver::SunState
    {
        struct Job
        {
            TrackPrep m_Prep;
            PrepOrder m_Order;
            std::int64_t m_Took = 0; // PerfNow
        };
        struct Car
        {
            std::uint64_t m_Key = 0;
            std::uint32_t m_Slots = 0; // one bit for each animation that moves a part of the mesh
            struct Spring { int m_Number; float m_Shift[3]; };
            std::vector<Spring> m_Springs; // where the springs (wheels) stood when the mesh was made
            int m_Mesh = -1;
            int m_Waits = 0; // looks since the mesh no longer fits
        };

        SunShadow m_Shadow;
        std::uint32_t m_CarBuildFlip = 0; // frame in which a mesh of a car was made again
        LooseLight m_Loose;
        bool m_LooseOk = false; // its maps are those of the track
        std::uint32_t m_CarAsks = 0, m_CarBuilds = 0;
        bool m_Created = false;
        std::uintptr_t m_Container = 0; // of the track read last
        std::string m_Path;
        std::future<Job> m_Job;
        std::vector<char> m_Wanted; // by number of the material: its texture is still missing
        std::map<std::uintptr_t, Car> m_Cars; // by model
        std::vector<std::uint32_t> m_Windows;
        std::uintptr_t m_WindowsOf = 0;
        std::uint64_t m_Runs = 0;
        std::size_t m_CastersLast = 0;
        bool m_SkyAsked = false, m_Sky = false; // light for 'NewLight' asked for with the track, there
        bool m_LightFailed = false, m_NightFailed = false;
        bool m_NightLogged = false, m_NightWholeLogged = false;
        float m_HeightAsked = 0.0f; // 'SunHeight' of the light asked for
        float m_DetailAsked = 0.0f; // '[BakedLight] Detail', 0 = no baked light
        MenuBaker m_Menu; // '[BakedLight] InMenu'
        std::uint64_t m_MenuSince = 0; // ms, 0 = no menu
        float m_MenuAsked[2] = { -1.0f, -1.0f }; // 'SunHeight' and 'Detail' all tracks were looked at with during this visit
    };

    struct Driver::SunScene
    {
        SunShadow::View m_View;
        std::vector<SunShadow::Caster> m_Casters;
        std::vector<std::uintptr_t> m_Cars; // of the casters
    };

    Driver::SunStatePtr::SunStatePtr() = default;
    Driver::SunStatePtr::~SunStatePtr() = default;

    void Driver::CreateSunShadows( const std::function<bool( const char *, std::size_t, const char *, const char *, ComPtr<ID3DBlob> & )> & compile )
    {
        m_TrackLight = nullptr;
        m_Sun.m_State = std::make_unique<SunState>();
        m_SunShare = 0.0f;
        if (m_ConfigSun == 0)
            return;
        m_Sun.m_State->m_Created = m_Sun.m_State->m_Shadow.Create( m_Device.Get(), compile );
        Log( "Sun shadows: shaders %s", m_Sun.m_State->m_Created ? "ready" : "FAILED, off" );
    }

    void Driver::ReleaseSunShadows()
    {
        m_TrackLight = nullptr;
        ReleaseBake();
        m_Sun.m_State.reset();
        m_SunShare = 0.0f;
    }

    // Texture of a material with holes, seen while the game draws a chunk with it. A chunk out of the picture ends before the game
    // sets its texture (LayerTransformCoords::Apply): the texture bound then is that of the chunk before it, and a guard rail
    // got the holes of a tree. So only a texture that was drawn with counts.
    void Driver::NoteTrackMaterial( std::uint32_t material )
    {
        SunState * state = m_Sun.m_State.get();
        if (state == nullptr || material >= state->m_Wanted.size() || state->m_Wanted[material] == 0 || m_TrackChunkTexture == nullptr ||
            !m_TrackChunkTexture->m_View)
            return;
        state->m_Wanted[material] = 0;
        state->m_Shadow.SetImage( material, m_TrackChunkTexture->m_View.Get(), m_TrackChunkTexture->m_AlphaMin == 0xFF );
    }

    // The painted shadow under a car (R3DCar::DrawShadow): weaker where the car casts a real one. A car with a contact shadow in the
    // light of the track ('CarContact') does not need it: both together would be a dark patch with a hard outline.
    void Driver::OnCarShadow( const void * model, bool begin )
    {
        Flush();
        m_CarShadowAlpha = begin ? 1.0f - m_SunShare * (1.0f - m_ConfigSunCarBlob) : 1.0f;
        constexpr std::uintptr_t CAR_OF_MODEL = 0xF4;
        if (begin && m_ReflViewIsMain && m_ContactFlip == m_FlipCount && !m_ContactCars.empty() &&
            std::find( m_ContactCars.begin(), m_ContactCars.end(), Peek<std::uint32_t>( reinterpret_cast<std::uintptr_t>(model) + CAR_OF_MODEL ) ) != m_ContactCars.end())
            m_CarShadowAlpha *= 1.0f - std::min( m_ConfigSunCarContact, 1.0f ) * (m_NightWhole ? m_NightWholeShare : m_ConfigSunNewLight);
        if (begin && !m_CarShadowLogged && m_SunShare > 0.0f)
        {
            m_CarShadowLogged = true;
            Log( "Sun shadows: painted car shadow at %.2f of its strength", m_CarShadowAlpha );
        }
    }

    // Every frame. In the menu the light of the tracks that have none yet is worked out ahead; a race ends that.
    void Driver::UpdateMenuBake()
    {
        SunState * state = m_Sun.m_State.get();
        if (state == nullptr || !state->m_Created)
            return;
        for (const MenuBaker::Report & one : state->m_Menu.TakeReports())
            Log( "Baked light: in the menu, track '%s' %s, %.1f s", one.m_Track.c_str(), one.m_What, one.m_Seconds );
        const bool wanted = m_ConfigBakeMenu != 0 && BakeOn() && m_ConfigSunNewLight > 0.0f && Peek<std::int32_t>( MENU ) != 0;
        if (!wanted)
        {
            state->m_Menu.Stop();
            state->m_MenuSince = 0;
            state->m_MenuAsked[0] = -1.0f;
            return;
        }
        constexpr std::uint64_t WAIT = 5000; // ms: not while the menu itself still loads
        if (state->m_MenuSince == 0)
            state->m_MenuSince = ::GetTickCount64();
        if (state->m_MenuAsked[0] == m_ConfigSunHeight && state->m_MenuAsked[1] == m_ConfigBakeDetail)
            return;
        if (state->m_Menu.Busy()) // with other settings
        {
            if (state->m_MenuAsked[0] >= 0.0f)
                state->m_Menu.Stop();
            return;
        }
        if (::GetTickCount64() - state->m_MenuSince < WAIT || m_Bake.m_State->m_Baker.Busy()) // the last race still has its own at work
            return;
        MenuBaker::Settings settings;
        settings.m_Tracks = ".\\GameData\\Track\\";
        settings.m_Lights = BakeFile( "" );
        settings.m_Lights.resize( settings.m_Lights.find_last_of( '\\' ) + 1 );
        settings.m_SunHeight = state->m_MenuAsked[0] = m_ConfigSunHeight;
        settings.m_Bake.m_Texel = state->m_MenuAsked[1] = m_ConfigBakeDetail;
        settings.m_Bake.m_Threads = m_ConfigBakeThreads;
        state->m_Menu.Start( settings );
    }

    void Driver::UpdateSunTrack()
    {
        SunState & state = *m_Sun.m_State;
        const std::uintptr_t track = Peek<std::uint32_t>( TRACK_WORLD );
        const auto container = track != 0 ? Peek<std::uint32_t>( track + 4 ) : 0u;
        char path[128] = {};
        if (const auto name = track != 0 ? Peek<std::uint32_t>( track ) : 0u; name != 0)
            for (std::size_t i = 0; i + 1 < sizeof( path ); ++i)
                if ((path[i] = Peek<char>( name + i )) == 0)
                    break;

        SunShadow::Settings settings;
        settings.m_Strength = m_ConfigSunStrength;
        settings.m_FarSpan = m_ConfigSunDistance / 0.7f;
        settings.m_NearSpan = std::min( 150.0f, settings.m_FarSpan * 0.5f );
        settings.m_SunSize = m_ConfigSunSize;
        settings.m_LeastEdge = m_ConfigSunTrackEdge;
        settings.m_Softness = m_ConfigSunSoftness;
        settings.m_CarSoftness = m_ConfigSunCarSoftness;
        settings.m_CarContact = m_ConfigSunCarContact;
        settings.m_MapSize = m_ConfigSunMapSize;
        settings.m_Debug = m_ConfigSunDebug != 0;
        settings.m_NewLight = m_ConfigSunNewLight;
        settings.m_LampColour = m_ConfigSunLampColour;
        settings.m_LampDay = m_ConfigSunLampDay;
        settings.m_LampNight = m_ConfigSunLampNight;

        // 'NewLight' switched on while driving: the track is read once more, with the light it needs.
        const bool sky = m_ConfigSunNewLight > 0.0f;
        const float detail = sky && BakeOn() ? m_ConfigBakeDetail : 0.0f;
        const bool another = container != state.m_Container || state.m_Path != path;
        if (another || (sky && !state.m_SkyAsked) || state.m_HeightAsked != m_ConfigSunHeight ||
            (detail > 0.0f && detail != state.m_DetailAsked))
        {
            state.m_DetailAsked = detail;
            ReleaseBake();
            state.m_HeightAsked = m_ConfigSunHeight;
            state.m_SkyAsked = sky;
            state.m_Sky = state.m_LooseOk = false;
            state.m_Container = container;
            state.m_Path = path;
            state.m_Shadow.ClearTrack();
            state.m_Wanted.clear();
            state.m_Job = {};
            std::string name = path;
            name = name.substr( name.find_last_of( "\\/" ) + 1 );
            std::transform( name.begin(), name.end(), name.begin(), []( unsigned char c ) { return static_cast<char>(std::tolower( c )); } );
            const TrackSun * sun = SunOfTrackName( name );
            if (container == 0 || sun == nullptr)
            {
                Log( "Sun shadows: track '%s' has no sun in its light, off", path );
                return;
            }
            const std::int64_t start = PerfNow();
            SunState::Job job;
            if (!GuardedReadTrack( reinterpret_cast<const std::uint8_t *>(static_cast<std::uintptr_t>(container)), job.m_Prep.m_Track ))
            {
                Log( "Sun shadows: track '%s' at %08X not readable, off", path, container );
                return;
            }
            PrepOrder & order = job.m_Order;
            sun->Place( m_ConfigSunHeight, order.m_Sun );
            order.m_Sky = sky;
            order.m_Track = path;
            if (detail > 0.0f && GuardedReadRoad( reinterpret_cast<const std::uint8_t *>(static_cast<std::uintptr_t>(container)), job.m_Prep.m_Road ))
            {
                order.m_Bake = true;
                order.m_File = BakeFile( name );
                order.m_Settings.m_Texel = detail;
                order.m_Settings.m_Threads = m_ConfigBakeThreads;
            }
            LARGE_INTEGER frequency = {};
            ::QueryPerformanceFrequency( &frequency );
            Log( "Sun shadows: track '%s' read, %zu corners (%u solid), %zu materials, %.1f ms", path, job.m_Prep.m_Track.m_Vertices.size(),
                job.m_Prep.m_Track.m_SolidVertices, job.m_Prep.m_Track.m_Materials.size(),
                static_cast<double>(PerfNow() - start) * 1000.0 / static_cast<double>(frequency.QuadPart) );
            state.m_Job = std::async( std::launch::async, [work = std::move( job )]() mutable
            {
                const std::int64_t begin = PerfNow();
                try // out of memory: no new light instead of a crash in get()
                {
                    if (work.m_Order.m_Bake)
                        work.m_Order.m_Stamp = BakeStamp( work.m_Order.m_Track, work.m_Order.m_Sun, work.m_Order.m_Settings );
                    MakePrep( work.m_Order, work.m_Prep );
                }
                catch (const std::exception &)
                {
                    work.m_Prep.m_Ok = work.m_Prep.m_Sky = false;
                }
                work.m_Took = PerfNow() - begin;
                return std::move( work );
            } );
            // The first picture of a race waits for the light, the loading screen stays up. Read from the files it takes some 0.1 s.
            if (another)
                state.m_Job.wait_for( std::chrono::milliseconds( MOST_WAIT ) );
        }

        if (state.m_Job.valid() && state.m_Job.wait_for( std::chrono::seconds( 0 ) ) == std::future_status::ready)
        {
            SunState::Job whole = state.m_Job.get();
            TrackPrep & job = whole.m_Prep;
            LARGE_INTEGER frequency = {};
            ::QueryPerformanceFrequency( &frequency );
            Log( "Sun shadows: light of the corners %s in %.2f s", job.m_Read ? "read" : "worked out", static_cast<double>(whole.m_Took) / static_cast<double>(frequency.QuadPart) );
            const bool ready = job.m_Ok && state.m_Shadow.SetTrack( m_Device.Get(), job.m_Track, job.m_Light, settings );
            Log( "Sun shadows: light of the track %s, shade %.2f %.2f %.2f, sun %.2f %.2f %.2f, fit %.2f", ready ? "ready" : "not usable, off",
                job.m_Light.m_Shade[0], job.m_Light.m_Shade[1], job.m_Light.m_Shade[2], job.m_Light.m_Sun[0], job.m_Light.m_Sun[1],
                job.m_Light.m_Sun[2], job.m_Light.m_Fit );
            state.m_Sky = ready && job.m_Sky;
            state.m_LooseOk = state.m_Sky && job.m_LooseOk && state.m_Loose.SetMaps( m_Device.Get(), job.m_Loose );
            if (state.m_Sky)
                Log( "Sun shadows: light for signs, crates and animals %s", state.m_LooseOk ? "ready" : "not usable, off" );
            if (state.m_SkyAsked)
                Log( "Sun shadows: new light of the track %s, sky %.2f %.2f %.2f, sun %.2f %.2f %.2f", state.m_Sky ? "ready" : "not usable, off",
                    job.m_Light.m_NewSky[0], job.m_Light.m_NewSky[1], job.m_Light.m_NewSky[2], job.m_Light.m_NewSun[0], job.m_Light.m_NewSun[1],
                    job.m_Light.m_NewSun[2] );
            if (ready)
                for (const TrackMaterial & material : job.m_Track.m_Materials)
                    if (!material.m_Opaque && material.m_Id < 65536)
                    {
                        if (state.m_Wanted.size() <= material.m_Id)
                            state.m_Wanted.resize( material.m_Id + 1, 0 );
                        state.m_Wanted[material.m_Id] = 1;
                    }
            if (state.m_Sky && whole.m_Order.m_Bake)
            {
                TrackBaker::Order order;
                order.m_Track = std::move( job.m_Track );
                order.m_Light = job.m_Light;
                order.m_Sources = std::move( job.m_Sources );
                order.m_Road = std::move( job.m_Road );
                order.m_Whole = std::move( job.m_Whole );
                order.m_Settings = whole.m_Order.m_Settings;
                order.m_File = whole.m_Order.m_File;
                order.m_Stamp = whole.m_Order.m_Stamp;
                order.m_Key = job.m_Key;
                const bool there = HasBakeKey( order.m_File, order.m_Key );
                m_Bake.m_State->m_Baker.Start( m_Device.Get(), std::move( order ) );
                if (another && there)
                    m_Bake.m_State->m_Baker.Wait( MOST_WAIT );
            }
        }
        UpdateBake( another );
        if (state.m_Shadow.Ready())
        {
            if (m_Bake.m_State->m_Light.Ready())
            {
                state.m_Shadow.SetBake( std::move( m_Bake.m_State->m_Light ) );
                m_Bake.m_State->m_Light.Clear();
            }
            const float share = m_Bake.m_State->m_Share;
            settings.m_BakeShare = share * m_ConfigBakeShare;
            settings.m_BakeCorners = share * m_ConfigBakeCorners;
            settings.m_Night = share * m_ConfigBakeNight * m_ConfigSunNewLight;
            settings.m_Moon = m_ConfigBakeMoon;
            state.m_Shadow.SetSettings( settings );
        }
    }

    // Mesh of a car from the layers of its model, made again when parts, damage or an animation (roof, spoiler) change. Most
    // animations of a race move the driver, who casts nothing here: only those of the parts in the mesh count.
    int Driver::SunCarMesh( std::uintptr_t model )
    {
        SunState & state = *m_Sun.m_State;
        const auto layers = Peek<std::uint32_t>( model + 0xB0 ), layers_end = Peek<std::uint32_t>( model + 0xB4 );
        // Always seven layers (R3DObject::RecreateLayers). The second one: full shape, fewer corners. Next ones when it is empty.
        std::uint32_t entries = 0, count = 0, layer = 0;
        for (const int index : { 1, 2, 0, 3 })
        {
            const std::uint32_t at = layers + static_cast<std::uint32_t>(index) * 4;
            if (layers == 0 || at + 4 > layers_end)
                continue;
            layer = Peek<std::uint32_t>( at );
            entries = layer != 0 ? Peek<std::uint32_t>( layer + 0xC ) : 0;
            count = layer != 0 ? Peek<std::uint32_t>( layer + 0x10 ) : 0;
            if (entries != 0 && count != 0 && count < 400)
                break;
            count = 0;
        }
        if (count == 0)
            return -1;

        std::uint8_t damage[0x28] = {}; // by zone
        std::uint8_t frames[8][0x14] = {}; // animations: frame, next frame, share of it, last frame
        SafeCopy( reinterpret_cast<const void *>(model + 0x6A8), damage, sizeof( damage ) );
        SafeCopy( reinterpret_cast<const void *>(model + 0x568), frames, sizeof( frames ) );
        // Parts that LFSP has faded out (roof panel of a Targa) cast nothing.
        LfspPartShare shares[4] = {};
        const int share_count = AskPartShares( reinterpret_cast<const void *>(static_cast<std::uintptr_t>(layer)), shares );
        const auto gone = [&]( int kind )
        {
            return std::any_of( shares, shares + share_count, [kind]( const LfspPartShare & one ) { return one.part == kind && one.share < 0.5f; } );
        };
        const auto key_of = [&]( std::uint32_t slots )
        {
            std::uint64_t key = 14695981039346656037ull;
            const auto mix = [&key]( const void * data, std::size_t size )
            {
                for (std::size_t i = 0; i < size; ++i)
                    key = (key ^ static_cast<const std::uint8_t *>(data)[i]) * 1099511628211ull;
            };
            mix( &entries, 4 );
            mix( &count, 4 );
            mix( damage, sizeof( damage ) );
            for (std::uint32_t slot = 0; slot < 8; ++slot)
                if ((slots >> slot & 1) != 0)
                {
                    std::int32_t frame = 0;
                    float share = 0.0f;
                    std::memcpy( &frame, frames[slot], 4 );
                    std::memcpy( &share, frames[slot] + 8, 4 );
                    const std::int32_t step = frame * 16 + static_cast<std::int32_t>(std::clamp( share, 0.0f, 1.0f ) * 16.0f); // smaller moves are not seen
                    mix( &step, sizeof( step ) );
                }
            for (int i = 0; i < share_count; ++i)
                if (gone( shares[i].part ))
                    mix( &shares[i].part, sizeof( shares[i].part ) );
            return key;
        };
        SunState::Car & car = state.m_Cars[model];
        ++state.m_CarAsks;
        // A wheel that moves less than this in its spring is not seen in the shadow.
        constexpr float SPRING_STEP = 0.05f;
        const bool sprung = std::any_of( car.m_Springs.begin(), car.m_Springs.end(), [&]( const SunState::Car::Spring & spring )
        {
            float shift[3] = {};
            SafeCopy( reinterpret_cast<const void *>(model + 0x6D0 + static_cast<std::uintptr_t>(spring.m_Number) * 12), shift, sizeof( shift ) );
            return std::fabs( shift[0] - spring.m_Shift[0] ) + std::fabs( shift[1] - spring.m_Shift[1] ) + std::fabs( shift[2] - spring.m_Shift[2] ) > SPRING_STEP;
        } );
        if (!sprung && car.m_Key == key_of( car.m_Slots ))
        {
            car.m_Waits = 0;
            return car.m_Mesh;
        }
        // One mesh per frame, and not in the frame of an impact, which has enough to do. The old shape stays for a few frames.
        if (car.m_Mesh >= 0 && (++car.m_Waits < 3 || (state.m_CarBuildFlip == m_FlipCount && car.m_Waits < 12)))
            return car.m_Mesh;
        car.m_Waits = 0;
        state.m_CarBuildFlip = m_FlipCount;
        ++state.m_CarBuilds;
        std::uint32_t slots = 0;
        car.m_Springs.clear();

        const auto container = Peek<std::uint32_t>( model + 0xEC );
        if (container != 0 && state.m_WindowsOf != container && GuardedReadWindows( reinterpret_cast<const std::uint8_t *>(static_cast<std::uintptr_t>(container)), state.m_Windows ))
            state.m_WindowsOf = container;
        std::vector<TrackVertex> corners;
        for (std::uint32_t i = 0; i < count; ++i)
        {
            const auto entry = Peek<LayerEntry>( entries + i * sizeof( LayerEntry ) );
            std::uint8_t head[16] = {};
            if (entry.m_Part == 0 || entry.m_Level == 0 || !SafeCopy( reinterpret_cast<const void *>(static_cast<std::uintptr_t>(entry.m_Head)), head, sizeof( head ) ) ||
                (head[10] & 0x30) == 0 || gone( head[0] )) // drivers and signs (0x80) cast nothing
                continue;
            if (head[9] < 8) // 0 = none; 4 to 6 move the driver and what else casts nothing, 7 one part of a few cars
                slots |= (1u << head[9]) & ~1u;
            CarPartSource part;
            part.m_Entry = reinterpret_cast<const std::uint8_t *>(static_cast<std::uintptr_t>(entry.m_Part));
            part.m_Level = reinterpret_cast<const std::uint8_t *>(static_cast<std::uintptr_t>(entry.m_Level));
            part.m_Positions = reinterpret_cast<const std::uint8_t *>(static_cast<std::uintptr_t>(entry.m_Positions));
            if (const auto spring = static_cast<std::int8_t>(head[4]); spring >= 0)
            {
                SafeCopy( reinterpret_cast<const void *>(model + 0x6D0 + static_cast<std::uintptr_t>(spring) * 12), part.m_Shift, 12 );
                if (std::none_of( car.m_Springs.begin(), car.m_Springs.end(), [&]( const SunState::Car::Spring & one ) { return one.m_Number == spring; } ))
                    car.m_Springs.push_back( { spring, { part.m_Shift[0], part.m_Shift[1], part.m_Shift[2] } } );
            }
            GuardedReadPart( part, state.m_Windows, corners );
        }
        car.m_Slots = slots;
        car.m_Key = key_of( slots );
        const bool first = car.m_Mesh < 0;
        car.m_Mesh = state.m_Shadow.AddMesh( m_Device.Get(), corners, car.m_Mesh );
        if (first)
            Log( "Sun shadows: car model %08X, %u parts, %zu triangles, moved by animations %02X, %zu springs", static_cast<unsigned>(model), count,
                corners.size() / 3, slots, car.m_Springs.size() );
        // How often the meshes are made again: a high share costs CPU time in every frame.
        if (state.m_CarAsks >= 100000)
        {
            Log( "Sun shadows: car meshes made again %u times in %u looks", state.m_CarBuilds, state.m_CarAsks );
            state.m_CarAsks = state.m_CarBuilds = 0;
        }
        return car.m_Mesh;
    }

    float Driver::SunWeather() const
    {
        const float falling = m_WeatherStateOn ? std::max( m_WeatherState[0], m_WeatherState[1] ) : 0.0f;
        return m_WeatherFxOn && m_WeatherFx[15] > 3.5f ? 0.0f : 1.0f - std::clamp( falling * 2.5f, 0.0f, 1.0f );
    }

    // Direction to the sun the shadows come from and the hue of its light (brightest channel 1), for the sun in the sky.
    bool Driver::SunOfTrack( float direction[3], float colour[3] ) const
    {
        const SunState * state = m_Sun.m_State.get();
        if (m_ConfigSun == 0 || state == nullptr || !state->m_Created || !state->m_Shadow.Ready() || Peek<std::int32_t>( MENU ) != 0 ||
            Peek<std::uint16_t>( NIGHT ) != 0)
            return false;
        const SunLight & light = state->m_Shadow.Light();
        const float * place = light.m_Position;
        const float * hue = state->m_Sky ? light.m_NewSun : light.m_Sun;
        const float length = std::sqrt( place[0] * place[0] + place[1] * place[1] + place[2] * place[2] );
        const float most = std::max( { hue[0], hue[1], hue[2] } );
        if (!(length > 1.0f))
            return false;
        for (int i = 0; i < 3; ++i)
        {
            direction[i] = place[i] / length;
            colour[i] = most > 1e-3f ? std::clamp( hue[i] / most, 0.0f, 1.0f ) : 1.0f;
        }
        return true;
    }

    bool Driver::NightColour( float colour[3] )
    {
        static LfspExport<LfspNightGradeExFn> night_export( "LfspNightGradeEx" );
        LfspNightGradeExFn night_fn = nullptr;
        night_export.Get( night_fn );
        float grade[9] = {};
        if (night_fn == nullptr || night_fn( grade ) == 0)
            return false;
        const bool weather = WeatherFxFrame() && m_WeatherGrade;
        for (int c = 0; c < 3; ++c)
            colour[c] = grade[c] * (weather ? m_WeatherFx[c] : 1.0f);
        return true;
    }

    // World -> view (right, up, -forward) -> clip as the game computes it, for the whole render target (row vectors; z is left out).
    void Driver::ClipOfWorld( float out[16] ) const
    {
        const float * rows = m_ReflWorldRows;
        const float * eye = m_ReflWorldPosition;
        float world[16] = {};
        for (int i = 0; i < 3; ++i)
        {
            world[i * 4] = rows[i];
            world[i * 4 + 1] = rows[3 + i];
            world[i * 4 + 2] = -rows[6 + i];
        }
        for (int c = 0; c < 3; ++c)
            world[12 + c] = -(eye[0] * world[c] + eye[1] * world[4 + c] + eye[2] * world[8 + c]);
        world[15] = 1.0f;
        float clip[16] = {};
        Multiply( world, m_ReflClipOfView.data(), clip );
        for (int r = 0; r < 4; ++r)
        {
            out[r * 4] = clip[r * 4] * m_ReflViewport[0] / m_ReflViewport[2];
            out[r * 4 + 1] = -clip[r * 4 + 1] * m_ReflViewport[1] / m_ReflViewport[3];
            out[r * 4 + 3] = clip[r * 4 + 2];
        }
    }

    // The view and the casters. False when there is nothing to draw: no main view, a menu, no sun. A mirrored race turns only the right axis of the camera round
    // (m_ReflWorldRows has it so), the world stays. 'night': in
    // LFSP's night on a day track, else false at night. 'cars': with what casts besides the track.
    bool Driver::PrepareSunScene( SunScene & scene, bool night, bool cars_cast )
    {
        SunState * state = m_Sun.m_State.get();
        if (m_ConfigSun == 0 || state == nullptr || !state->m_Created || !m_ReflViewIsMain || !m_ReflCameraValid || !m_ReflWorldFresh || !m_FrameView ||
            !m_DepthView || m_ReflViewport[2] == 0.0f || m_ReflViewport[3] == 0.0f || Peek<std::int32_t>( MENU ) != 0)
            return false;
        UpdateSunTrack();
        if (!state->m_Shadow.Ready() || (Peek<std::uint16_t>( NIGHT ) != 0) != night)
            return false;

        // Rain, snow and storm come with clouds.
        SunShadow::View & view = scene.m_View;
        view.m_Weather = SunWeather();

        const float * eye = m_ReflWorldPosition;
        ClipOfWorld( view.m_ClipOfWorld );
        for (int i = 0; i < 3; ++i)
        {
            view.m_Eye[i] = eye[i];
            view.m_Forward[i] = view.m_ClipOfWorld[i * 4 + 3];
        }
        view.m_DepthScale = m_DepthScale;
        view.m_DepthOffset = m_DepthOffset;
        view.m_ReversedZ = m_ReversedZ;
        view.m_TwoSided = m_ConfigForceTwoSided;
        if (m_AoFogMode >= 0)
        {
            for (int i = 0; i < 3; ++i)
                view.m_Fog[i] = m_AoFogParams[i];
            view.m_Fog[3] = static_cast<float>(m_AoFogMode);
            view.m_FogPower = m_AoFogParams[3];
            view.m_FogTable = m_AoFogTable.data();
        }

        if (!cars_cast)
            return true;

        // Cars near the camera, nearest first.
        std::vector<std::pair<float, std::uintptr_t>> cars;
        for (std::uint32_t i = 0; i < 64; ++i)
        {
            const std::uintptr_t car = RacerCar( i );
            float at[3] = {};
            if (car == 0 || !SafeCopy( reinterpret_cast<const void *>(car + 0x330), at, sizeof( at ) ))
                continue;
            const float away = std::hypot( at[0] - eye[0], at[1] - eye[1], at[2] - eye[2] );
            if (away < 260.0f) // as far as the wide map of the cars reaches
                cars.emplace_back( away, car );
        }
        std::sort( cars.begin(), cars.end() );
        cars.resize( std::min( cars.size(), MAX_CASTERS ) );
        std::vector<SunShadow::Caster> & casters = scene.m_Casters;
        for (const auto & [away, car] : cars)
        {
            const std::uintptr_t model = Peek<std::uint32_t>( car + 0x74C );
            float turn[9] = {}, at[3] = {}, half_height = 0.0f;
            if (model == 0 || Peek<std::uint8_t>( model + 0x470 ) == 0 || !SafeCopy( reinterpret_cast<const void *>(car + 0x364), turn, sizeof( turn ) ) ||
                !SafeCopy( reinterpret_cast<const void *>(car + 0x330), at, sizeof( at ) ) ||
                !SafeCopy( reinterpret_cast<const void *>(car + 0x3AC), &half_height, sizeof( half_height ) ))
                continue;
            // The position is the middle of the car, the model starts at the ground below it.
            for (int c = 0; c < 3; ++c)
                at[c] -= turn[3 + c] * half_height;
            SunShadow::Caster caster;
            caster.m_Mesh = SunCarMesh( model );
            if (caster.m_Mesh < 0)
                continue;
            // As R3DObject::Render: x and z of the model turned round, the toy cars at 0.4.
            const auto description = Peek<std::uint32_t>( car + 0x558 );
            const float scale = description != 0 && Peek<std::int32_t>( description + 0x518 ) != 0 ? 0.4f : 1.0f;
            for (int r = 0; r < 3; ++r)
                for (int c = 0; c < 3; ++c)
                    caster.m_World[r * 4 + c] = turn[r * 3 + c] * (r == 1 ? scale : -scale);
            std::memcpy( caster.m_World + 12, at, sizeof( at ) );
            caster.m_World[15] = 1.0f;
            casters.push_back( caster );
            scene.m_Cars.push_back( car );
        }
        state->m_CastersLast = casters.size();
        return true;
    }

    bool Driver::LampsAtCar( const float place[3], float light[3] ) const
    {
        const SunState * state = m_Sun.m_State.get();
        if (state == nullptr || !state->m_Shadow.Ready() || !state->m_Shadow.HasNight())
            return false;
        state->m_Shadow.LampsAt( place, light );
        return true;
    }

    // '[CarReflections] TrackLamps': the lamps of the track around the camera for the paint of the cars (g_CarLamps in shaders::CAR_REFLECT),
    // in the space of the view. 'rows' and 'eye' of ReadWorldCamera, each view has its own.
    void Driver::UpdateCarLampList( const float rows[9], const float eye[3] )
    {
        constexpr std::size_t MOST = 12;
        constexpr float WITHIN = 50.0f, FADE = 12.0f; // metres
        if (!m_CarLampConstants)
            return;
        if (m_CarLampFlip == m_FlipCount && std::equal( eye, eye + 3, m_CarLampEye ) && std::equal( rows, rows + 9, m_CarLampRows ))
            return;
        m_CarLampFlip = m_FlipCount;
        std::copy_n( eye, 3, m_CarLampEye );
        std::copy_n( rows, 9, m_CarLampRows );
        const SunState * state = m_Sun.m_State.get();
        std::array<float, 8> near_by[MOST];
        std::size_t number = 0;
        // Only with the new light: without it the lamps have no light of their own.
        if (m_ConfigCarReflTrackLamps > 0.0f && state != nullptr && state->m_Shadow.Ready() && m_TrackLight != nullptr && m_FlipCount - m_TrackLightFlip <= 2u)
            number = state->m_Shadow.NearLamps( eye, m_NightLamps, WITHIN, near_by, MOST );
        if (number == 0 && m_CarLampNumber == 0)
            return; // the buffer says so already
        D3D11_MAPPED_SUBRESOURCE mapped = {};
        if (FAILED( m_Context->Map( m_CarLampConstants.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped ) ))
            return;
        float constants[4 + MOST * 8] = {};
        constants[0] = static_cast<float>(number);
        constants[1] = m_ConfigCarReflTrackLamps;
        // At night the colour of the car has the lamps of its place already (KeepCarLamps), by day only a mean of the road.
        constants[2] = m_ConfigCarReflTrackLamps * (m_NightLamps ? 0.25f : 0.8f);
        for (std::size_t i = 0; i < number; ++i)
        {
            float * to = constants + 4 + i * 8;
            const float d[3] = { near_by[i][0] - eye[0], near_by[i][1] - eye[1], near_by[i][2] - eye[2] };
            for (std::size_t r = 0; r < 3; ++r)
                to[r] = (r == 2 ? -1.0f : 1.0f) * (rows[r * 3] * d[0] + rows[r * 3 + 1] * d[1] + rows[r * 3 + 2] * d[2]);
            to[3] = near_by[i][3];
            const float away = std::sqrt( d[0] * d[0] + d[1] * d[1] + d[2] * d[2] ), here = std::clamp( (WITHIN - away) / FADE, 0.0f, 1.0f );
            for (std::size_t b = 4; b < 7; ++b)
                to[b] = near_by[i][b] * here;
        }
        std::memcpy( mapped.pData, constants, sizeof( constants ) );
        m_Context->Unmap( m_CarLampConstants.Get(), 0 );
        if (m_CarLampNumber == 0 && !m_CarLampLogged)
        {
            m_CarLampLogged = true;
            Log( "Car reflections: %zu lamps of the track near the cars, %s", number, m_NightLamps ? "night" : "day" );
        }
        m_CarLampNumber = number;
    }

    // Before the world of the main view is drawn ('NewLight'): the light of the track for each pixel, the scene shader takes it in
    // place of the baked one. Then DrawSunShadows has nothing to do.
    void Driver::DrawTrackLight()
    {
        m_TrackLight = nullptr;
        m_NightLamps = m_NightWhole = m_LooseReady = false;
        FrameLog::Scope frame_section( m_FrameLog, kFrameSun );
        SunScene scene;
        SunState * state = m_Sun.m_State.get();
        // At night the world keeps the game's darkened light and only the lamps of the track are added to it, until the baked light is
        // there: that has the whole light of the night for the track.
        if (Peek<std::uint16_t>( NIGHT ) != 0)
        {
            m_SunShare = 0.0f;
            if (state == nullptr || state->m_NightFailed || NightNative())
                return;
            float colour[3] = {};
            const bool dark = NightColour( colour );
            const bool moon = dark && m_ConfigBakeMoon > 0.0f && state->m_Shadow.NightWhole();
            if (!PrepareSunScene( scene, true, moon ) || !state->m_Sky)
                return;
            const bool whole = dark && state->m_Shadow.NightWhole();
            if (!whole && (m_ConfigSunLampNight <= 0.0f || !state->m_Shadow.HasNight()))
                return;
            std::copy_n( colour, 3, scene.m_View.m_Night );
            if (!dark)
                state->m_Shadow.DropNight();
            ID3D11ShaderResourceView * const nothing[3] = {};
            GpuContext()->PSSetShaderResources( 5, 3, nothing );
            m_TrackLight = state->m_Shadow.DrawNight( GpuContext(), scene.m_View, scene.m_Casters, static_cast<UINT>(m_RenderWidth), static_cast<UINT>(m_RenderHeight) );
            m_TrackLightFlip = m_FlipCount;
            m_NightLamps = m_TrackLight != nullptr;
            m_NightWhole = m_NightLamps && whole;
            m_LooseReady = m_NightWhole && state->m_LooseOk && state->m_Loose.Update( GpuContext(), state->m_Shadow, scene.m_View, true, static_cast<UINT>(m_RenderWidth), static_cast<UINT>(m_RenderHeight) );
            m_NightWholeShare = m_NightWhole ? state->m_Shadow.NightShare() : 0.0f;
            if (m_NightWhole)
            {
                m_ContactCars = scene.m_Cars;
                m_ContactFlip = m_FlipCount;
            }
            if (m_NightWhole)
                m_SunShare = m_ConfigBakeMoon * m_NightWholeShare * scene.m_View.m_Weather;
            m_Context.Forget();
            InvalidatePipeline();
            if (m_NightLamps != state->m_NightLogged)
                Log( "Sun shadows: lamps of the track at night %s", m_NightLamps ? "on" : "FAILED, off" );
            if (m_NightWhole && !state->m_NightWholeLogged)
                Log( "Baked light: the track has its own light at night, colour %.2f %.2f %.2f, moon %.2f", colour[0], colour[1], colour[2], m_ConfigBakeMoon );
            state->m_NightWholeLogged = state->m_NightWholeLogged || m_NightWhole;
            state->m_NightLogged = m_NightLamps;
            state->m_NightFailed = !m_NightLamps;
            return;
        }
        if (state == nullptr || state->m_LightFailed || !PrepareSunScene( scene ) || !state->m_Sky)
            return;
        ID3D11ShaderResourceView * const none[3] = {};
        GpuContext()->PSSetShaderResources( 5, 3, none ); // the picture of the last frame is the target now
        m_TrackLight = state->m_Shadow.DrawLight( GpuContext(), scene.m_View, scene.m_Casters, static_cast<UINT>(m_RenderWidth), static_cast<UINT>(m_RenderHeight) );
        m_TrackLightFlip = m_FlipCount;
        m_Context.Forget();
        InvalidatePipeline();
        if (m_TrackLight == nullptr)
        {
            state->m_LightFailed = true;
            Log( "Sun shadows: new light of the track FAILED, the shadows are drawn over the baked light" );
            return;
        }
        m_LooseReady = state->m_LooseOk && state->m_Loose.Update( GpuContext(), state->m_Shadow, scene.m_View, false, static_cast<UINT>(m_RenderWidth), static_cast<UINT>(m_RenderHeight) );
        NoteSpriteSun( state->m_Shadow.Light(), scene.m_View.m_Weather ); // asks LooseGround
        m_ContactCars = scene.m_Cars;
        m_ContactFlip = m_FlipCount;
        m_SunShare = scene.m_View.m_Weather;
        SunReport( scene );
    }

    // Same cells as the map of the particles: both come from BuildTrackLight for the same track.
    ID3D11ShaderResourceView * Driver::LooseGround() const
    {
        const SunState * state = m_Sun.m_State.get();
        return state != nullptr && state->m_LooseOk && m_LooseReady && m_ConfigSunNewLight >= 0.5f ? state->m_Loose.Ground() : nullptr;
    }

    // For the scene shader, with the light of the track at t5.
    void Driver::BindLooseLight( bool on )
    {
        const SunState * state = m_Sun.m_State.get();
        on = on && m_LooseReady && state != nullptr;
        ID3D11ShaderResourceView * const views[2] = { on ? state->m_Loose.Around() : nullptr, on ? state->m_Shadow.Maps() : nullptr };
        ID3D11Buffer * const constants = on ? state->m_Loose.Constants() : nullptr;
        m_Context->PSSetShaderResources( LooseLight::TEXTURES, 2, views );
        m_Context->PSSetConstantBuffers( LooseLight::CONSTANTS, 1, &constants );
        if (!on)
            return;
        ID3D11SamplerState * const compare = state->m_Shadow.Compare();
        m_Context->PSSetSamplers( LooseLight::SAMPLER, 1, &compare );
    }

    ID3D11ShaderResourceView * Driver::SunCorners() const
    {
        return m_Sun.m_State != nullptr ? m_Sun.m_State->m_Shadow.CornerView() : nullptr;
    }

    // The kind of the track draw belongs to its batch: only a change ends the one before.
    void Driver::NoteTrackLit()
    {
        if (m_TrackDrawDepth > 0 && m_TrackChunkTexture == nullptr)
            m_TrackChunkTexture = m_Bound[0];
        if (m_TrackLitBatch == m_TrackLitNext)
            return;
        Flush();
        m_TrackLitBatch = m_TrackLitNext;
    }

    // At the end of the main view's render queue: the world and the cars are in the frame, water, wet road and ambient
    // occlusion come after it.
    void Driver::DrawSunShadows()
    {
        if (m_TrackLight != nullptr && m_TrackLightFlip == m_FlipCount)
            return; // in the light of the track already
        m_SunShare = 0.0f;
        if (m_ConfigSun == 0 || !m_ReflViewIsMain)
            return;
        FrameLog::Scope frame_section( m_FrameLog, kFrameSun );
        SunScene scene;
        if (!PrepareSunScene( scene ))
            return;
        SunState * state = m_Sun.m_State.get();
        const D3D11_VIEWPORT viewport = { 0.0f, 0.0f, static_cast<float>(m_RenderWidth), static_cast<float>(m_RenderHeight), 0.0f, 1.0f };
        NoteSpriteSun( state->m_Shadow.Light(), scene.m_View.m_Weather );
        state->m_Shadow.Draw( GpuContext(), scene.m_View, scene.m_Casters, m_FrameView.Get(), m_DepthView.Get(), viewport, m_ReflClip );
        m_Context.Forget();
        InvalidatePipeline();
        m_SunShare = scene.m_View.m_Weather * std::min( m_ConfigSunStrength, 1.0f );
        SunReport( scene );
    }

    void Driver::SunReport( const SunScene & scene )
    {
        SunState * state = m_Sun.m_State.get();
        const ULONGLONG now = ::GetTickCount64();
        if (++state->m_Runs == 1 || now >= m_SunNextReport)
        {
            m_SunNextReport = now + 30000;
            const auto missing = std::count( state->m_Wanted.begin(), state->m_Wanted.end(), static_cast<char>(1) );
            Log( "Sun shadows: run %llu, maps of the track drawn %u times, %zu cars cast, %lld leaf textures not seen yet, weather %.2f, fog mode %d",
                static_cast<unsigned long long>(state->m_Runs), state->m_Shadow.StaticDraws(), scene.m_Casters.size(), static_cast<long long>(missing), scene.m_View.m_Weather,
                m_AoFogMode );
        }
    }
}
