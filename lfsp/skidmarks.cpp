// skidmarks.cpp – skid marks that stay ([World] SkidMarks, SkidMarkRange, SkidMarkSoil in lfsp.ini).
//
// The game keeps the marks per square of the track (100 m and more) in a ring of 20 pieces with 12 corners each: five
// steps, about 0.6 s of sliding per wheel. When fewer than two are free, the two oldest fade within a second. One spin on
// the spot with four wheels fills a square in about three seconds, and with opponents a braking zone never keeps its marks.
// Pieces are also only drawn when both ends are within 100 m of the camera.
//
// Here the ring gets SkidMarks pieces with 32 corners (about 1.9 s each). The number stands in 8 bit operands of
// Skid_AllocPoint 0x478C10, so 127 is the most. The corners go into a heap of their own: the main memory pool of the
// game has only 24 MB. All places are checked first; if one does not match, none is changed.
//
// SkidMarkSoil: the game paints marks in grass in a bright yellow brown (785C27) that knows no light, starts and ends every mark
// with full strength, and where the surface changes it cuts the old mark off at half strength and begins the new one at half.
// Here:
//  - Grass and dirt get the colour of dark earth. dx11z knows it by its brown tone and draws torn up soil in the light of the
//    track (driver_pipeline.cpp, shaders_scene.h).
//  - Where the surface changes both marks lie over each other for one step: one fades to nothing, the other comes from nothing.
//  - A mark fades out over its last step when the wheel grips again.
//  - In grass and dirt each corner lies on the ground below it: the flat stripe of the game sank into the slope beside the road.
//  - The v of the texture counts the steps (the game: 0, 1, 0, 1), so that the pattern of the soil goes on. The texture of the
//    game is the same all along v.

#include "lfsp_internal.h"

namespace lfsp
{
    int g_skidMarks = 120;
    float g_skidRange = 200.0f;
    bool g_skidSoil = true;

    namespace
    {
        constexpr int kGamePieces = 20;
        constexpr int kGameCorners = 12;
        constexpr int kCorners = 32; // a multiple of 4 (0x478930 writes the texture places in groups of four)
        constexpr int kPieceSize = 0x14;

        HANDLE g_heap = nullptr;
        float g_range2 = 0.0f; // the game compares squares

        void * __cdecl CornerAlloc(int size)
        {
            return HeapAlloc(g_heap, 0, static_cast<SIZE_T>(size > 0 ? size : 1));
        }

        void __cdecl CornerFree(void * block)
        {
            if (block)
            {
                HeapFree(g_heap, 0, block);
            }
        }

        // Wheel of a car for the marks: +4 square of the track (-1 none), +8 piece (-1 none), +0x20 state (2 = not sliding).
        struct SkidWheel
        {
            float width;
            int cell;
            int piece;
            int surface;
            int unused[4];
            int state;
        };

        struct SkidPiece
        {
            std::uint32_t flags; // bits 0-3 state, 4-13 number of corners
            float (*corners)[4];
            std::uint32_t * colours;
            void * texture;
            const SkidWheel * wheel;
        };
        static_assert(sizeof(SkidPiece) == kPieceSize);

        constexpr std::uintptr_t kSkidManager = 0x628B70;    // +0x30 squares of 0x50 bytes, their pieces at +0x38
        constexpr std::uintptr_t kSkidCorners = 0x628B60;    // int, corners per piece
        constexpr std::uintptr_t kSkidTexturePlaces = 0x628B64; // u, v per corner, for all pieces

        // The last two corners of the piece the wheel draws on, or none.
        SkidPiece * LastPiece(const SkidWheel * wheel, unsigned * last)
        {
            const auto * manager = *reinterpret_cast<unsigned char * const *>(kSkidManager);
            if (!manager || wheel->cell < 0 || wheel->piece < 0)
            {
                return nullptr;
            }
            auto * cells = *reinterpret_cast<unsigned char * const *>(manager + 0x30);
            auto * pieces = cells ? *reinterpret_cast<SkidPiece * const *>(cells + wheel->cell * 0x50 + 0x38) : nullptr;
            if (!pieces)
            {
                return nullptr;
            }
            SkidPiece * piece = pieces + wheel->piece;
            const unsigned count = piece->flags >> 4 & 0x3FF;
            if (piece->wheel != wheel || (piece->flags & 0xF) == 1 || count < 2 || !piece->corners || !piece->colours)
            {
                return nullptr;
            }
            *last = count - 2;
            return piece;
        }

        using AddPointFn = void(__fastcall *)(SkidWheel *, void *, const float *, float, int, const float *, int, float, float);
        constexpr std::uintptr_t kAddPoint = 0x478F30;

        void __fastcall AddPoint(SkidWheel * wheel, void *, const float * place, float strength, int surface, const float * forward, int unknown,
                                 float least, float scale)
        {
            const bool sliding = wheel->state != 2;
            reinterpret_cast<AddPointFn>(kAddPoint)(wheel, nullptr, place, strength, surface, forward, unknown, least, scale);
            unsigned at = 0;
            if (wheel->state == 2)
            {
                if (SkidPiece * piece = sliding ? LastPiece(wheel, &at) : nullptr)
                {
                    piece->colours[at] &= 0xFFFFFFu;
                    piece->colours[at + 1] &= 0xFFFFFFu;
                }
                return;
            }
            if (surface != 3 && surface != 5) // grass, dirt
            {
                return;
            }
            if (SkidPiece * piece = LastPiece(wheel, &at))
            {
                for (unsigned i = at; i < at + 2; ++i)
                {
                    float * corner = piece->corners[i];
                    const float above[3] = { corner[0], place[1] + 1.0f, corner[2] };
                    float ground = 0.0f;
                    if (lfsp_weather::GroundBelow(above, &ground) && std::fabs(ground - place[1]) < 0.6f)
                    {
                        corner[1] = ground + 0.02f;
                    }
                }
            }
        }

        using InitTextureFn = void(__cdecl *)(int);
        constexpr std::uintptr_t kInitTexture = 0x478930;

        void __cdecl InitTexture(int corners)
        {
            reinterpret_cast<InitTextureFn>(kInitTexture)(corners);
            auto * places = *reinterpret_cast<float **>(kSkidTexturePlaces);
            for (int i = 0; places && i < *reinterpret_cast<const int *>(kSkidCorners); ++i)
            {
                places[i * 2] = static_cast<float>(i & 1);
                places[i * 2 + 1] = static_cast<float>(i / 2);
            }
        }

        struct Place
        {
            std::uintptr_t at;
            int size; // 1 or 4 bytes
            std::uint32_t expected;
            std::uint32_t value;
        };

        std::uint32_t Read(const Place & place)
        {
            std::uint32_t value = 0;
            std::memcpy(&value, reinterpret_cast<const void *>(place.at), static_cast<std::size_t>(place.size));
            return value;
        }
    }

    void InstallSkidMarks()
    {
        std::vector<Place> places;
        const auto calls = [&places](std::initializer_list<std::uintptr_t> sites, std::uintptr_t old, void * own) {
            for (const std::uintptr_t at : sites) // the operand of a CALL
            {
                places.push_back({ at + 1, 4, static_cast<std::uint32_t>(old - (at + 5)),
                                   static_cast<std::uint32_t>(reinterpret_cast<std::uintptr_t>(own) - (at + 5)) });
            }
        };
        if (g_skidMarks > kGamePieces)
        {
            const auto pieces = static_cast<std::uint32_t>(g_skidMarks);
            const std::uint32_t bytes = pieces * kPieceSize;
            for (const std::uintptr_t at : { 0x478C24u, 0x478C39u, 0x478C71u, 0x478CA2u, 0x478CC6u, // wrap round, Skid_AllocPoint
                                             0x479033u })                                           // count, Skid_AddWheelPoint
            {
                places.push_back({ at, 1, kGamePieces, pieces });
            }
            for (const std::uintptr_t at : { 0x478E2Fu,                // free ones, Skid_Ctor
                                             0x479026u,                // Skid_AddWheelPoint
                                             0x4797A7u, 0x4797AEu })   // Skid_AllocBlock
            {
                places.push_back({ at, 4, kGamePieces, pieces });
            }
            for (const std::uintptr_t at : { 0x479014u, 0x479790u }) // size of a block, the count stands in front
            {
                places.push_back({ at, 4, kGamePieces * kPieceSize + 4, bytes + 4 });
            }
            for (const std::uintptr_t at : { 0x479EECu, 0x47A0AFu }) // end of the ring, Skid_Tick and DrawSkids
            {
                places.push_back({ at, 4, kGamePieces * kPieceSize, bytes });
            }
            places.push_back({ 0x479940u, 4, kGameCorners, kCorners }); // WLineBundle::Ctor; small tracks have 192
            calls({ 0x47915Fu, 0x479175u, 0x4797CEu, 0x4797E4u }, 0x59EFF0, reinterpret_cast<void *>(&CornerAlloc));
            calls({ 0x478E76u, 0x478E7Eu, 0x479E22u, 0x479E2Au, 0x479DB7u, 0x479DC0u, 0x40EFCBu, 0x40EFD3u, 0x40EFF9u, 0x40F002u },
                  0x59F050, reinterpret_cast<void *>(&CornerFree));
        }
        if (g_skidRange > 0.0f && g_skidRange != 100.0f)
        {
            g_range2 = g_skidRange * g_skidRange;
            for (const std::uintptr_t at : { 0x478B00u, 0x478B42u }) // address of 10000.0, R_SkidBuildVerts
            {
                places.push_back({ at, 4, 0x5B2764u, static_cast<std::uint32_t>(reinterpret_cast<std::uintptr_t>(&g_range2)) });
            }
        }
        if (g_skidSoil)
        {
            for (const std::uintptr_t at : { 0x479310u + 3, 0x4794F1u + 3 }) // AND 7FFFFFFF: old and new mark at a change of the surface
            {
                places.push_back({ at, 1, 0x7F, 0x00 });
            }
            places.push_back({ 0x5D00B4, 4, 0xFF785C27, 0xFF2B1F12 }); // grass
            places.push_back({ 0x5D00BC, 4, 0xFF4E330D, 0xFF35281A }); // dirt
            calls({ 0x4A2936u }, kAddPoint, reinterpret_cast<void *>(&AddPoint));
            calls({ 0x47995Cu }, kInitTexture, reinterpret_cast<void *>(&InitTexture));
        }
        if (places.empty())
        {
            Log("Skid marks: as in the game");
            return;
        }
        for (const Place & place : places)
        {
            if (Read(place) != place.expected)
            {
                Log("Skid marks: bytes at %08X do not match, nothing changed", static_cast<unsigned>(place.at));
                return;
            }
        }
        g_heap = HeapCreate(0, 0, 0);
        if (!g_heap)
        {
            Log("Skid marks: no memory, nothing changed");
            return;
        }
        for (const Place & place : places)
        {
            if (!lfsp_hook::Write(place.at, &place.value, static_cast<std::size_t>(place.size)))
            {
                Log("Skid marks: write at %08X failed", static_cast<unsigned>(place.at));
            }
        }
        Log("Skid marks: %d pieces per square (game: %d), drawn up to %.0f m (game: 100), soil %d, %u places changed",
            g_skidMarks > kGamePieces ? g_skidMarks : kGamePieces, kGamePieces, g_skidRange > 0.0f ? g_skidRange : 100.0f,
            g_skidSoil ? 1 : 0, static_cast<unsigned>(places.size()));
    }
}
