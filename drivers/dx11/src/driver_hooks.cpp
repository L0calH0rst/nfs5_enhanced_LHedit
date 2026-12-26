// driver_hooks.cpp – Hooks into Porsche.exe (draw calls of the track, cars, lights, rain) and patch helpers.
// Part of the Driver class (driver.h); shared helpers are in driver_internal.h.

#include "driver_internal.h"

namespace dx11z
{
    // Helpers for reading game memory.

    // Copies memory the game owns, false when it is not readable.
    bool SafeCopy(
        const void * source,
        void * target,
        std::size_t size
    )
    {
#ifdef _MSC_VER
        __try
        {
            std::memcpy( target, source, size );
            return true;
        }
        __except (EXCEPTION_EXECUTE_HANDLER)
        {
            return false;
        }
#else
        SIZE_T read = 0;
        return ::ReadProcessMemory( ::GetCurrentProcess(), source, target, size, &read ) != FALSE && read == size;
#endif
    }

    namespace
    {
        // Headlight factor FUN_00452910 (cdecl), called from the track mesh node FUN_00453110 (doc/LICHT.md 6.15).
        constexpr std::uintptr_t HEADLIGHT_CALL = 0x0045321A;

        constexpr std::uintptr_t HEADLIGHT_FACTOR = 0x00452910;

        using HeadlightFn = void( __cdecl * )(int, const float *, const float *);

        // Second caller, FUN_004535c0 (further scenery).
        constexpr std::uintptr_t HEADLIGHT_CALL_2 = 0x004536B0;

        void __cdecl HeadlightHook(
            int count,
            const float * positions,
            const float * matrix
        )
        {
            reinterpret_cast<HeadlightFn>(HEADLIGHT_FACTOR)(count, positions, matrix);
            Driver & driver = Driver::GetInstance();
            driver.OnHeadlightFactor( count );
        }

        // Redirects 'call rel32' at 'site' from 'expected' to 'hook'.
        bool PatchCall(
            std::uintptr_t site,
            std::uintptr_t expected,
            const void * hook
        )
        {
            auto * call = reinterpret_cast<std::uint8_t *>(site);
            std::int32_t relative = 0;
            std::memcpy( &relative, call + 1, sizeof( relative ) );

            if (call[0] != 0xE8 || site + 5 + static_cast<std::uintptr_t>(relative) != expected)
                return false;

            DWORD old = 0;
            if (!::VirtualProtect( call, 5, PAGE_EXECUTE_READWRITE, &old ))
                return false;

            RememberPatch( site + 1 );
            relative = static_cast<std::int32_t>(reinterpret_cast<std::uintptr_t>(hook) - (site + 5));
            std::memcpy( call + 1, &relative, sizeof( relative ) );
            ::VirtualProtect( call, 5, old, &old );
            ::FlushInstructionCache( ::GetCurrentProcess(), call, 5 );
            return true;
        }

        // World draw FUN_00543ae0, called directly from the draw node FUN_0053f620 (doc/LICHT.md 6.6).
        constexpr std::uintptr_t ROAD_DRAW_CALL = 0x0053F70F;

        constexpr std::uintptr_t ROAD_DRAW = 0x00543AE0;

        using RoadDrawFn = void( __thiscall * )(void *, const void *, const void *, const void *, std::uint32_t, std::uint32_t, void *);

        void __fastcall RoadDrawHook(
            void * self,
            void *,
            const void * a,
            const void * b,
            const void * c,
            std::uint32_t count,
            std::uint32_t second,
            void * third
        )
        {
            Driver & driver = Driver::GetInstance();
            driver.OnBeforeMeshDraw();
            reinterpret_cast<RoadDrawFn>(ROAD_DRAW)(self, a, b, c, count, second, third);
            driver.OnMeshDrawn( self );
        }

        // Sprite and mesh draw FUN_00545ad0, the other branch of the draw node.
        constexpr std::uintptr_t SPRITE_DRAW_CALL = 0x0053F72F;

        constexpr std::uintptr_t SPRITE_DRAW = 0x00545AD0;

        void __fastcall SpriteDrawHook(
            void * self,
            void *,
            const void * a,
            const void * b,
            const void * c,
            std::uint32_t count,
            std::uint32_t second,
            void * third
        )
        {
            reinterpret_cast<RoadDrawFn>(SPRITE_DRAW)(self, a, b, c, count, second, third);
            Driver::GetInstance().OnMeshDrawn( self );
        }

        // Skid mark draw 0x451420, slot 2 of the table 005B3D28 (calls FUN_0047a060), thiscall with two arguments
        // like the track chunk draw (doc/BUGS.md 19.1).
        constexpr std::uintptr_t SKID_DRAW = 0x00451420;

        constexpr std::uintptr_t SKID_DRAW_SLOT = 0x005B3D30;

        void __fastcall SkidDrawHook(
            void * self,
            void *,
            std::uint32_t a,
            std::uint32_t b
        )
        {
            Driver & driver = Driver::GetInstance();
            driver.OnSkidDraw( true );
            reinterpret_cast<void( __thiscall * )(void *, std::uint32_t, std::uint32_t)>(SKID_DRAW)(self, a, b);
            driver.OnSkidDraw( false );
        }

        // Track chunk draw FUN_00450ca0, slot 2 of the table 005B3CF0, thiscall with two arguments. It runs
        // by day and by night; the colour nodes with the headlight code only exist at night (doc/LICHT.md 7.9).
        constexpr std::uintptr_t TRACK_DRAW = 0x00450CA0;

        constexpr std::uintptr_t TRACK_DRAW_SLOT = 0x005B3CF8;

        using TrackDrawFn = void( __thiscall * )(void *, std::uint32_t, std::uint32_t);

        // Surface of the chunk (16.0b/16.2a, knowledge.md "Belag je Strecken-Draw"): the same render method DrawChunk takes,
        // method = (*(*(this + 4) + 0x2C))[chunk[1] & 0xFFFF] with chunk = *param_2 + 0xC (+ *param_2 when flag 2 at +4);
        // the method (Trk_LoadRenderMethods 0x44A770, 0x1C bytes) keeps the pointer to its mt entry at +0x18, mt+0 bits 0-3
        // are the surface. -1 when any pointer cannot be read.
        int ChunkSurface(
            const void * self,
            std::uint32_t b
        )
        {
            __try
            {
                const auto * head = *reinterpret_cast<const std::uint8_t * const *>(static_cast<std::uintptr_t>(b));
                std::uintptr_t chunk = *reinterpret_cast<const std::uint32_t *>(head + 0xC);
                if ((head[4] & 2) != 0)
                    chunk += reinterpret_cast<std::uintptr_t>(head);
                const std::uint32_t index = reinterpret_cast<const std::uint32_t *>(chunk)[1] & 0xFFFFu;
                const auto * set = *reinterpret_cast<const std::uint8_t * const *>(static_cast<const std::uint8_t *>(self) + 4);
                const auto * table = **reinterpret_cast<const std::uint8_t * const * const * const *>(set + 0x2C);
                const auto * method = reinterpret_cast<const std::uint8_t * const *>(table)[index];
                const auto * mt = *reinterpret_cast<const std::uint32_t * const *>(method + 0x18);
                return static_cast<int>(*mt & 0xFu);
            }
            __except (EXCEPTION_EXECUTE_HANDLER)
            {
                return -1;
            }
        }

        // Texture name of a render method's material (method+0x18 = its mt entry, name at mt+0x28, four characters) when the game
        // draws it self lit ('FullAmb...' at mt+0x10: lamps, light shafts, lit windows), else 0.
        std::uint32_t MethodSelfLit(
            const void * method
        )
        {
            __try
            {
                const auto * mt = *reinterpret_cast<const std::uint8_t * const *>(static_cast<const std::uint8_t *>(method) + 0x18);
                if (*reinterpret_cast<const std::uint32_t *>(mt + 0x10) != 0x6C6C7546u || *reinterpret_cast<const std::uint32_t *>(mt + 0x14) << 8 != 0x626D4100u)
                    return 0; // not "Full" + "Amb"
                return *reinterpret_cast<const std::uint32_t *>(mt + 0x28);
            }
            __except (EXCEPTION_EXECUTE_HANDLER)
            {
                return 0;
            }
        }

        // The same for a track chunk, its render method found as in ChunkSurface.
        std::uint32_t ChunkSelfLit(
            const void * self,
            std::uint32_t b
        )
        {
            const void * method = nullptr;
            __try
            {
                const auto * head = *reinterpret_cast<const std::uint8_t * const *>(static_cast<std::uintptr_t>(b));
                std::uintptr_t chunk = *reinterpret_cast<const std::uint32_t *>(head + 0xC);
                if ((head[4] & 2) != 0)
                    chunk += reinterpret_cast<std::uintptr_t>(head);
                const std::uint32_t index = reinterpret_cast<const std::uint32_t *>(chunk)[1] & 0xFFFFu;
                const auto * set = *reinterpret_cast<const std::uint8_t * const *>(static_cast<const std::uint8_t *>(self) + 4);
                const auto * table = **reinterpret_cast<const std::uint8_t * const * const * const *>(set + 0x2C);
                method = reinterpret_cast<const std::uint8_t * const *>(table)[index];
            }
            __except (EXCEPTION_EXECUTE_HANDLER)
            {
                return 0;
            }
            return method != nullptr ? MethodSelfLit( method ) : 0;
        }

        // Whether the material of the chunk is one of the painted shadows of the track ('S_Normal', 'S_UVAnimate' at mt+0x10).
        bool ChunkPaintedShadow(
            const void * self,
            std::uint32_t b
        )
        {
            __try
            {
                const auto * head = *reinterpret_cast<const std::uint8_t * const *>(static_cast<std::uintptr_t>(b));
                std::uintptr_t chunk = *reinterpret_cast<const std::uint32_t *>(head + 0xC);
                if ((head[4] & 2) != 0)
                    chunk += reinterpret_cast<std::uintptr_t>(head);
                const std::uint32_t index = reinterpret_cast<const std::uint32_t *>(chunk)[1] & 0xFFFFu;
                const auto * set = *reinterpret_cast<const std::uint8_t * const *>(static_cast<const std::uint8_t *>(self) + 4);
                const auto * table = **reinterpret_cast<const std::uint8_t * const * const * const *>(set + 0x2C);
                const auto * method = reinterpret_cast<const std::uint8_t * const *>(table)[index];
                const auto * mt = *reinterpret_cast<const std::uint8_t * const *>(method + 0x18);
                return mt[0x10] == 'S' && mt[0x11] == '_';
            }
            __except (EXCEPTION_EXECUTE_HANDLER)
            {
                return false;
            }
        }

        // Animated track objects (the turning lighthouse beam) do not go through the track chunk draw but through 0x450380
        // (thiscall, six arguments, two calls). It links the streams of each of its meshes with 0x44A250 (thiscall, this = the
        // render method) right before that mesh is drawn: there the material is known.
        constexpr std::uintptr_t ANIM_DRAW = 0x00450380;

        constexpr std::uintptr_t ANIM_DRAW_CALLS[] = { 0x004501F1, 0x00450336 };

        constexpr std::uintptr_t MESH_LINK = 0x0044A250;

        constexpr std::uintptr_t ANIM_LINK_CALL = 0x0045073E;

        void __fastcall AnimDrawHook(
            void * self,
            void *,
            std::uint32_t a,
            std::uint32_t b,
            std::uint32_t c,
            std::uint32_t d,
            std::uint32_t e,
            std::uint32_t f
        )
        {
            reinterpret_cast<void( __thiscall * )(void *, std::uint32_t, std::uint32_t, std::uint32_t, std::uint32_t, std::uint32_t, std::uint32_t)>(
                ANIM_DRAW)(self, a, b, c, d, e, f);
            Driver::GetInstance().SetTrackGlow( 0 );
        }

        int __fastcall AnimLinkHook(
            void * method,
            void *,
            std::uint32_t a,
            std::uint32_t b,
            std::uint32_t c
        )
        {
            Driver::GetInstance().SetTrackGlow( MethodSelfLit( method ) );
            return reinterpret_cast<int( __thiscall * )(void *, std::uint32_t, std::uint32_t, std::uint32_t)>(MESH_LINK)(method, a, b, c);
        }

        // Number of the material of the chunk, as in ChunkSurface. 0xFFFFFFFF when not readable.
        std::uint32_t ChunkMaterial( std::uint32_t b )
        {
            __try
            {
                const auto * head = *reinterpret_cast<const std::uint8_t * const *>(static_cast<std::uintptr_t>(b));
                std::uintptr_t chunk = *reinterpret_cast<const std::uint32_t *>(head + 0xC);
                if ((head[4] & 2) != 0)
                    chunk += reinterpret_cast<std::uintptr_t>(head);
                return reinterpret_cast<const std::uint32_t *>(chunk)[1] & 0xFFFFu;
            }
            __except (EXCEPTION_EXECUTE_HANDLER)
            {
                return 0xFFFFFFFFu;
            }
        }

        // Painted shadow under a car: R3DCar::DrawShadow, fastcall, called once in R3DCar::Render.
        constexpr std::uintptr_t CAR_SHADOW_DRAW = 0x0043B820;

        constexpr std::uintptr_t CAR_SHADOW_CALL = 0x00437AE2;

        void __fastcall CarShadowHook( void * car )
        {
            Driver & driver = Driver::GetInstance();
            driver.OnCarShadow( car, true );
            reinterpret_cast<void( __fastcall * )(void *)>(CAR_SHADOW_DRAW)(car);
            driver.OnCarShadow( car, false );
        }

        // Light of the road at a place: TrkPos::Copy( this, float out[4], const float place[3] ), thiscall, here called by
        // R3DCar::SetupLighting for each car and frame.
        constexpr std::uintptr_t ROAD_LIGHT = 0x004746A0;

        constexpr std::uintptr_t CAR_LIGHT_CALL = 0x0043A8D2;

        float * __fastcall CarLightHook(
            void * position,
            void *,
            float * out,
            const float * place
        )
        {
            float * colour = reinterpret_cast<float * ( __thiscall * )(void *, float *, const float *)>(ROAD_LIGHT)(position, out, place);
            Driver::GetInstance().OnCarLight( place, colour );
            return colour;
        }

        void __fastcall TrackDrawHook(
            void * self,
            void *,
            std::uint32_t a,
            std::uint32_t b
        )
        {
            Driver & driver = Driver::GetInstance();
            const bool new_light = driver.NewTrackLightOn();
            driver.OnTrackChunk( true, ChunkSurface( self, b ), driver.StormGlowOn() || new_light ? ChunkSelfLit( self, b ) : 0,
                new_light && ChunkPaintedShadow( self, b ) );
            reinterpret_cast<TrackDrawFn>(TRACK_DRAW)(self, a, b);
            if (driver.SunShadowsOn())
                driver.NoteTrackMaterial( ChunkMaterial( b ) );
            if (driver.WaterTrackOn())
                driver.NoteWaterMaterial( ChunkMaterial( b ) );
            driver.OnTrackChunk( false );
        }

        // Precipitation (PLAN.md 16.0a, measure build p1): R_DrawPrecipitation 0x4564E0, fastcall (ecx = precipitation
        // object, +4 = particles drawn), called in R_WeatherUpdateDraw 0x459020 for rain (0x4591B0) and snow (0x4591B8),
        // with the view at the origin and depth writing off (knowledge.md, row "Niederschlag des Spiels").
        constexpr std::uintptr_t PRECIP_DRAW = 0x004564E0;

        constexpr std::uintptr_t PRECIP_RAIN_CALL = 0x004591B0;

        constexpr std::uintptr_t PRECIP_SNOW_CALL = 0x004591B8;

        using PrecipDrawFn = void( __fastcall * )(void *);

        void __fastcall PrecipRainHook(
            void * precipitation
        )
        {
            Driver & driver = Driver::GetInstance();
            driver.FlushForFrameLog();
            FrameLog::Scope frame_section( driver.Frames(), kFramePrecip );
            if (!driver.OnPrecipDraw( 1, precipitation, true ))
                reinterpret_cast<PrecipDrawFn>(PRECIP_DRAW)(precipitation);
            driver.OnPrecipDraw( 1, precipitation, false );
        }

        void __fastcall PrecipSnowHook(
            void * precipitation
        )
        {
            Driver & driver = Driver::GetInstance();
            driver.FlushForFrameLog();
            FrameLog::Scope frame_section( driver.Frames(), kFramePrecip );
            if (!driver.OnPrecipDraw( 2, precipitation, true ))
                reinterpret_cast<PrecipDrawFn>(PRECIP_DRAW)(precipitation);
            driver.OnPrecipDraw( 2, precipitation, false );
        }

        // Car part draw R3DCarLOD::Draw 0x43C830, slot 2 of the table 0x5B36AC, thiscall (model part list, pass mask,
        // in-car flag); called by R3DObject::Draw 0x444E00 once per pass (doc/re/04-FAHRZEUG.md 3.4, PLAN.md 9.12b).
        constexpr std::uintptr_t CAR_LOD_DRAW = 0x0043C830;

        constexpr std::uintptr_t CAR_LOD_DRAW_SLOT = 0x005B36B4;

        // FRONT_END 0x65B928 (src/game/addresses.h): set while the menus run.
        constexpr std::uintptr_t FRONT_END_PTR = 0x0065B928;

        // The 3D rooms of the menus (garage.crp, dealer2a …) are FE3DObjects drawn like a car, every entry of the layer
        // is part 0 variant 0 (BUGS.md 21). Entries at +0xC, count +0x10, 0x54 bytes each, +0x44 -> head, byte 0 part, 1 variant.
        bool IsMenuRoom(
            const void * self
        )
        {
            if (*reinterpret_cast<const std::uint32_t *>(FRONT_END_PTR) == 0 || self == nullptr)
                return false;
            const auto * layer = static_cast<const std::uint8_t *>(self);
            const auto * entries = *reinterpret_cast<const std::uint8_t * const *>(layer + 0xC);
            const auto count = *reinterpret_cast<const std::uint32_t *>(layer + 0x10);
            if (entries == nullptr || count == 0 || count > 1024)
                return false;
            for (std::uint32_t i = 0; i < count; ++i)
            {
                const auto * head = *reinterpret_cast<const std::uint8_t * const *>(entries + i * 0x54 + 0x44);
                if (head == nullptr || head[0] != 0 || head[1] != 0)
                    return false;
            }
            return true;
        }

        void __fastcall CarLodDrawHook(
            void * self,
            void *,
            std::uint32_t a,
            std::uint32_t mask,
            std::uint32_t inside
        )
        {
            Driver & driver = Driver::GetInstance();
            driver.FlushForFrameLog();
            FrameLog::Scope frame_section( driver.Frames(), kFrameCars );
            const bool room = IsMenuRoom( self );
            // The parts inside: pass 10 of the view from the seat, pass 30 of the car seen from outside.
            driver.SetCarLamps( room ? nullptr : self, (mask & 0xFF) == 0x30 || ((mask & 0xFF) == 0x10 && (inside & 0xFF) != 0) );
            const std::uint32_t previous = driver.BeginCarLodDraw( mask & 0xFF, room, self );
            reinterpret_cast<void( __thiscall * )(void *, std::uint32_t, std::uint32_t, std::uint32_t)>(CAR_LOD_DRAW)(self, a, mask, inside);
            driver.EndCarLodDraw( previous );
            driver.SetCarLamps( nullptr, false );
        }

        // Car_DrawLampGlow 0x43CDD0, cdecl (lamp, x, matrix, strength), called by R3DCarLOD::DrawLamps at 0x43DA77 and
        // 0x43DD62. It sets its own depth bias, scaled with 1/d² (LICHT.md 9.7), and draws at once.
        constexpr std::uintptr_t LAMP_GLOW_DRAW = 0x0043CDD0;

        // B41a: registers of the caller at the call, kept by LampGlowThunk. ebx is the R3DCarLOD (model at +4), ebp the lamp
        // entry at both calls; 'lamp' is that entry at 0x43DA77 but a copy on the stack for the mirrored half at 0x43DD62.
        std::uint32_t g_LampGlowEbx = 0;

        std::uint32_t g_LampGlowEbp = 0;

        void __cdecl LampGlowHook(
            float * lamp,
            float x,
            void * matrix,
            float strength
        )
        {
            Driver & driver = Driver::GetInstance();
            driver.SetLampGlowDraw( true );
            if (driver.LampGlowMeasureOn())
            {
                // Reached by a jump from the thunk: the return address is the one of the game's call.
                const auto site = static_cast<std::uint32_t>(reinterpret_cast<std::uintptr_t>(_ReturnAddress()) - 5);
                driver.BeginLampGlow( g_LampGlowEbx, g_LampGlowEbp, site, lamp, strength );
            }
            reinterpret_cast<void( __cdecl * )(float *, float, void *, float)>(LAMP_GLOW_DRAW)(lamp, x, matrix, strength);
            driver.EndLampGlow();
            driver.SetLampGlowDraw( false );
        }

        // R_DrawGlowSprite 0x451D60, cdecl (place of the lamp, height of the road at the car, size, colour, strength): the
        // reflection of a lamp on the wet road, called at the end of Car_DrawLampGlow (REFLEXION-WETTER.md 16.2d).
        constexpr std::uintptr_t LAMP_STREAK_DRAW = 0x00451D60;

        constexpr std::uintptr_t LAMP_STREAK_CALL = 0x0043D4BE;

        void __cdecl LampStreakHook(
            float * lamp,
            float ground,
            float size,
            std::uint32_t colour,
            float strength
        )
        {
            Driver & driver = Driver::GetInstance();
            ground = driver.BeginLampStreak( lamp, ground );
            reinterpret_cast<void( __cdecl * )(float *, float, float, std::uint32_t, float)>(LAMP_STREAK_DRAW)(lamp, ground, size, colour, strength);
            driver.EndLampStreak();
        }

        // R_DrawImmediateMesh 0x59F1D0, thiscall (mesh, kind, vertex count), called by Car_DrawLampFlare at 0x43D7D2: the
        // light cone of a lamp in the air at night (doc/re/KEGEL-ALTTAB.md A).
        constexpr std::uintptr_t IMMEDIATE_MESH_DRAW = 0x0059F1D0;

        constexpr std::uintptr_t LIGHT_CONE_CALL = 0x0043D7D2;

        void __fastcall LightConeHook(
            void * mesh,
            void *,
            std::uint32_t kind,
            std::int32_t count
        )
        {
            Driver & driver = Driver::GetInstance();
            // The mesh points to its positions at +0x28: x, y, z, w per vertex in world space, near and far ring by turns
            // (Car_DrawLampFlare 0x43D52A, doc/re/KEGEL-ALTTAB.md A.4).
            driver.TiltLightCone( *reinterpret_cast<float **>(static_cast<std::uint8_t *>(mesh) + 0x28), count );
            driver.BeginLightCone();
            reinterpret_cast<void( __thiscall * )(void *, std::uint32_t, std::int32_t)>(IMMEDIATE_MESH_DRAW)(mesh, kind, count);
            driver.EndLightCone();
        }

        const void * g_LampGlowHookAddress = reinterpret_cast<const void *>(&LampGlowHook);

        __declspec(naked) void LampGlowThunk()
        {
            __asm
            {
                mov g_LampGlowEbx, ebx
                mov g_LampGlowEbp, ebp
                jmp dword ptr [g_LampGlowHookAddress]
            }
        }

        // File_CrpGetEntry 0x59F220, thiscall (list entry of the part, id), called by R3DCarLOD::Draw at 0x43C8F8 once
        // for each part it draws, right before its meshes. List entry +0 is the part's .crp entry 'Atri'; its child 'Base'
        // holds part and variant at +0x44 / +0x45 (as LFSP ReadPartBase, doc/FENSTER-VERDECK.md 8.3c).
        constexpr std::uintptr_t CAR_PART_ENTRY_CALL = 0x0043C8F8;

        constexpr std::uintptr_t CRP_GET_ENTRY = 0x0059F220;

        constexpr std::uintptr_t CRP_CHILD = 0x0059F7C0;

        constexpr std::uintptr_t CRP_BASE = 0x0059F870;

        constexpr std::uint32_t CRP_TAG_BASE = 0x42617365;

        std::uint32_t __fastcall CarPartEntryHook(
            void * entry,
            void *,
            std::uint32_t id
        )
        {
            int part = -1;
            int variant = -1;
            auto * atri = *reinterpret_cast<std::uint8_t **>(entry);
            if (atri != nullptr)
            {
                auto * child = reinterpret_cast<std::uint8_t *( __thiscall * )(void *, std::uint32_t)>(CRP_CHILD)(atri, CRP_TAG_BASE);
                auto * first = reinterpret_cast<std::uint8_t *( __thiscall * )(void *)>(CRP_BASE)(atri);
                std::uint32_t words[3] = {};
                std::memcpy( words, atri, sizeof( words ) );
                const std::uint8_t * end = first + ((words[1] >> 5) << 4) + (words[2] << 4);
                if (child != nullptr && child != end)
                {
                    std::uint32_t flags = 0;
                    std::uint32_t offset = 0;
                    std::memcpy( &flags, child + 4, sizeof( flags ) );
                    std::memcpy( &offset, child + 0xC, sizeof( offset ) );
                    const std::uint8_t * data = (flags & 2) != 0 ? child + offset : reinterpret_cast<const std::uint8_t *>(offset);
                    part = data[0x44];
                    variant = data[0x45];
                }
            }
            Driver::GetInstance().OnCarPart( part, variant );
            return reinterpret_cast<std::uint32_t( __thiscall * )(void *, std::uint32_t)>(CRP_GET_ENTRY)(entry, id);
        }

        bool PatchSlot(
            std::uintptr_t slot,
            const void * hook
        )
        {
            auto * entry = reinterpret_cast<std::uintptr_t *>(slot);
            DWORD old = 0;
            if (!::VirtualProtect( entry, sizeof( *entry ), PAGE_READWRITE, &old ))
                return false;

            RememberPatch( slot );
            *entry = reinterpret_cast<std::uintptr_t>(hook);
            ::VirtualProtect( entry, sizeof( *entry ), old, &old );
            return true;
        }

        // Soft particles (PLAN.md 11.14a): RGenericParticleSystem::Draw 0x454430, slot 1 of its table 0x5B3DF8
        // (RGenericParticleSystem__Update 0x454C30 is slot 2). All particle systems of the game draw through it, the world's
        // and the cars' (smoke, dirt, sparks, spray) and LFSP's own emitters.
        constexpr std::uintptr_t PARTICLE_DRAW_SLOT = 0x005B3DFC;

        constexpr std::uintptr_t PARTICLE_DRAW = 0x00454430;

        using ParticleDrawFn = std::uint32_t( __fastcall * )(void *);

        std::uint32_t __fastcall ParticleDrawHook(
            void * system
        )
        {
            Driver & driver = Driver::GetInstance();
            bool mark = true;
            if (!driver.WantsParticles( system, mark ))
                return 0;
            if (!mark)
                return reinterpret_cast<ParticleDrawFn>(PARTICLE_DRAW)(system);
            driver.FlushForFrameLog();
            FrameLog::Scope frame_section( driver.Frames(), kFrameParticles );
            driver.OnParticleDraw( true, system );
            const std::uint32_t result = reinterpret_cast<ParticleDrawFn>(PARTICLE_DRAW)(system);
            driver.OnParticleDraw( false, system );
            return result;
        }
    }

    void Driver::InstallSkidHook()
    {
        if (*reinterpret_cast<const std::uintptr_t *>(SKID_DRAW_SLOT) != SKID_DRAW)
        {
            Log( "Skid hook not installed, table entry %08X does not match", static_cast<unsigned>(SKID_DRAW_SLOT) );
            m_ConfigSkidBias = 0.0f;
            return;
        }

        PatchSlot( SKID_DRAW_SLOT, reinterpret_cast<const void *>(&SkidDrawHook) );
        Log( "Skid hook installed at %08X, depth bias %.4f", static_cast<unsigned>(SKID_DRAW_SLOT), m_ConfigSkidBias );
    }

    void Driver::InstallCarReflHook()
    {
        if (::GetModuleHandleA( nullptr ) != reinterpret_cast<HMODULE>(0x00400000) ||
            *reinterpret_cast<const std::uintptr_t *>(CAR_LOD_DRAW_SLOT) != CAR_LOD_DRAW)
        {
            Log( "Car reflections: hook not installed, table entry %08X does not match", static_cast<unsigned>(CAR_LOD_DRAW_SLOT) );
            m_ConfigCarRefl = 0;
            return;
        }

        PatchSlot( CAR_LOD_DRAW_SLOT, reinterpret_cast<const void *>(&CarLodDrawHook) );
        Log( "Car reflections: part draw hooked at %08X", static_cast<unsigned>(CAR_LOD_DRAW_SLOT) );

        // Part numbers for 'MatteParts' / 'OnlyPart'; without it every part is reflected.
        m_CarPartHooked = PatchCall( CAR_PART_ENTRY_CALL, CRP_GET_ENTRY, reinterpret_cast<const void *>(&CarPartEntryHook) );
        if (m_CarPartHooked)
            Log( "Car reflections: part entry hooked at %08X", static_cast<unsigned>(CAR_PART_ENTRY_CALL) );
        else
            Log( "Car reflections: part entry not hooked, call at %08X does not match", static_cast<unsigned>(CAR_PART_ENTRY_CALL) );

        // B42: the game's paint mask of the car pages (paint_mask.h): the blits of R3DObject::LoadMirror and the hand over of the
        // page window to its texture in LoadTexPages / ReloadTexPages.
        if (m_ConfigCarReflPaintMask != 0)
        {
            paint_mask::SetLog( []( const char * line ) { Driver::GetInstance().Log( "%s", line ); } );
            int blits = 0;
            for (const std::uintptr_t site : paint_mask::BLIT_CALLS)
                blits += PatchCall( site, paint_mask::CAR_BLIT_SHAPE, paint_mask::BlitHook() ) ? 1 : 0;
            const bool bind = blits == 2 && PatchCall( paint_mask::BIND_CALL, paint_mask::TEX_SLOT_BIND, paint_mask::BindHook() );
            const bool upload = blits == 2 && PatchCall( paint_mask::UPLOAD_CALL, paint_mask::TEX_SLOT_UPLOAD, paint_mask::UploadHook() );
            Log( "Car reflections: paint mask (B42) blits hooked at %d of 2 calls, page bind %s, page upload %s", blits,
                bind ? "hooked" : "not hooked", upload ? "hooked" : "not hooked" );
        }
    }

    void Driver::InstallLampGlowHooks()
    {
        if (::GetModuleHandleA( nullptr ) != reinterpret_cast<HMODULE>(0x00400000))
            return;
        int marked = 0;
        for (const std::uintptr_t site : LAMP_GLOW_CALLS)
            marked += PatchCall( site, LAMP_GLOW_DRAW, reinterpret_cast<const void *>(&LampGlowThunk) ) ? 1 : 0;
        Log( "Lamp glow draws marked at %d of 2 calls (B39, left out of DepthBiasCap)", marked );
    }

    void Driver::InstallCarShadowHook()
    {
        if (::GetModuleHandleA( nullptr ) != reinterpret_cast<HMODULE>(0x00400000) || m_ConfigSun == 0)
            return;
        const bool hooked = PatchCall( CAR_SHADOW_CALL, CAR_SHADOW_DRAW, reinterpret_cast<const void *>(&CarShadowHook) );
        Log( "Sun shadows: painted car shadow %s", hooked ? "hooked" : "not hooked (call does not match)" );
    }

    void Driver::InstallCarLightHook()
    {
        if (::GetModuleHandleA( nullptr ) != reinterpret_cast<HMODULE>(0x00400000) || m_ConfigSun == 0 || m_ConfigBake == 0)
            return;
        const bool hooked = PatchCall( CAR_LIGHT_CALL, ROAD_LIGHT, reinterpret_cast<const void *>(&CarLightHook) );
        Log( "Baked light: light on the cars %s", hooked ? "hooked" : "not hooked (call does not match)" );
    }

    void Driver::InstallLampStreakHook()
    {
        if (::GetModuleHandleA( nullptr ) != reinterpret_cast<HMODULE>(0x00400000))
            return;
        const bool hooked = PatchCall( LAMP_STREAK_CALL, LAMP_STREAK_DRAW, reinterpret_cast<const void *>(&LampStreakHook) );
        Log( "Lamp reflections on the road: draw %s", hooked ? "hooked" : "not hooked (call does not match)" );
        const bool cone = PatchCall( LIGHT_CONE_CALL, IMMEDIATE_MESH_DRAW, reinterpret_cast<const void *>(&LightConeHook) );
        Log( "Light cones of the lamps: draw %s", cone ? "hooked" : "not hooked (call does not match)" );
    }

    void Driver::InstallParticleHook()
    {
        if (::GetModuleHandleA( nullptr ) != reinterpret_cast<HMODULE>(0x00400000) || (m_ConfigSoftDistance <= 0.0f && m_ConfigGrass == 0))
            return;
        if (*reinterpret_cast<const std::uintptr_t *>(PARTICLE_DRAW_SLOT) != PARTICLE_DRAW)
        {
            Log( "Soft particles: hook not installed, table entry %08X does not match", static_cast<unsigned>(PARTICLE_DRAW_SLOT) );
            return;
        }
        PatchSlot( PARTICLE_DRAW_SLOT, reinterpret_cast<const void *>(&ParticleDrawHook) );
        Log( "Soft particles: particle draw hooked at %08X", static_cast<unsigned>(PARTICLE_DRAW_SLOT) );
    }

    void Driver::InstallPrecipHooks()
    {
        if (::GetModuleHandleA( nullptr ) != reinterpret_cast<HMODULE>(0x00400000))
            return;
        const bool rain = PatchCall( PRECIP_RAIN_CALL, PRECIP_DRAW, reinterpret_cast<const void *>(&PrecipRainHook) );
        const bool snow = PatchCall( PRECIP_SNOW_CALL, PRECIP_DRAW, reinterpret_cast<const void *>(&PrecipSnowHook) );
        Log( "Precipitation (dx11z p2): rain draw %s at %08X, snow draw %s at %08X", rain ? "marked" : "not marked (call does not match)",
            static_cast<unsigned>(PRECIP_RAIN_CALL), snow ? "marked" : "not marked (call does not match)", static_cast<unsigned>(PRECIP_SNOW_CALL) );
    }

    void Driver::InstallHeadlightHooks()
    {
        if (::GetModuleHandleA( nullptr ) != reinterpret_cast<HMODULE>(0x00400000))
        {
            Log( "Headlight hooks not installed, unexpected image base" );
            return;
        }

        // All four sites are checked before any is changed, a half hooked game would light twice.
        const struct
        {
            std::uintptr_t m_Site;
            std::uintptr_t m_Target;
            const void * m_Hook;
        } sites[] = {
            { HEADLIGHT_CALL, HEADLIGHT_FACTOR, reinterpret_cast<const void *>(&HeadlightHook) },
            { HEADLIGHT_CALL_2, HEADLIGHT_FACTOR, reinterpret_cast<const void *>(&HeadlightHook) },
            { ROAD_DRAW_CALL, ROAD_DRAW, reinterpret_cast<const void *>(&RoadDrawHook) },
            { SPRITE_DRAW_CALL, SPRITE_DRAW, reinterpret_cast<const void *>(&SpriteDrawHook) },
        };

        for (const auto & site : sites)
        {
            const auto * call = reinterpret_cast<const std::uint8_t *>(site.m_Site);
            std::int32_t relative = 0;
            std::memcpy( &relative, call + 1, sizeof( relative ) );

            if (call[0] != 0xE8 || site.m_Site + 5 + static_cast<std::uintptr_t>(relative) != site.m_Target)
            {
                Log( "Headlight hooks not installed, call at %08X does not match", static_cast<unsigned>(site.m_Site) );
                m_ConfigHeadlights = 0;
                return;
            }
        }

        for (const auto & site : sites)
        {
            PatchCall( site.m_Site, site.m_Target, site.m_Hook );
        }

        // By day: the track chunk draw, '[Dx11] HeadlightsDay'; also for snow white (LFSP '[Weather] SnowWhite'), which needs to
        // know the track draws.
        if (m_ConfigHeadlightsDay > 0 || m_ConfigSnowWhite || m_ConfigWetHook || StormGlowOn() || m_ConfigSun != 0 ||
            (m_ConfigReflections != 0 && m_ConfigReflectionTrack != 0 && m_ConfigReflectionAnyAngle != 0))
        {
            if (*reinterpret_cast<const std::uintptr_t *>(TRACK_DRAW_SLOT) == TRACK_DRAW)
            {
                PatchSlot( TRACK_DRAW_SLOT, reinterpret_cast<const void *>(&TrackDrawHook) );
                Log( "Headlights by day: track chunk draw hooked at %08X", static_cast<unsigned>(TRACK_DRAW_SLOT) );
            }
            else
            {
                Log( "Headlights by day: track draw table does not match, off" );
                m_ConfigHeadlightsDay = 0;
                m_ConfigWetHook = false;
            }
        }

        if (StormGlowOn())
        {
            int hooked = PatchCall( ANIM_LINK_CALL, MESH_LINK, reinterpret_cast<const void *>(&AnimLinkHook) ) ? 1 : 0;
            for (const std::uintptr_t site : ANIM_DRAW_CALLS)
                hooked += PatchCall( site, ANIM_DRAW, reinterpret_cast<const void *>(&AnimDrawHook) ) ? 1 : 0;
            Log( "Animated track objects (lighthouse beam): %d of 3 calls hooked", hooked );
        }

        Log( "Headlight hooks installed (factor %08X/%08X, draws %08X/%08X)", static_cast<unsigned>(HEADLIGHT_CALL),
            static_cast<unsigned>(HEADLIGHT_CALL_2), static_cast<unsigned>(ROAD_DRAW_CALL), static_cast<unsigned>(SPRITE_DRAW_CALL) );
    }

    void RestoreGamePatches()
    {
        // Backwards, so an entry changed twice gets the game's own value.
        for (auto patch = g_GamePatches.rbegin(); patch != g_GamePatches.rend(); ++patch)
        {
            void * address = reinterpret_cast<void *>(patch->m_Address);
            DWORD old = 0;
            if (!::VirtualProtect( address, sizeof( patch->m_Original ), PAGE_EXECUTE_READWRITE, &old ))
                continue;
            std::memcpy( address, &patch->m_Original, sizeof( patch->m_Original ) );
            ::VirtualProtect( address, sizeof( patch->m_Original ), old, &old );
        }
        g_GamePatches.clear();
        ::FlushInstructionCache( ::GetCurrentProcess(), nullptr, 0 );
    }
}
