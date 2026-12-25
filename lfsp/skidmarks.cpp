// skidmarks.cpp – skid marks that stay ([World] SkidMarks, SkidMarkRange in lfsp.ini).
//
// The game keeps the marks per square of the track (100 m and more) in a ring of 20 pieces with 12 corners each: five
// steps, about 0.6 s of sliding per wheel. When fewer than two are free, the two oldest fade within a second. One spin on
// the spot with four wheels fills a square in about three seconds, and with opponents a braking zone never keeps its marks.
// Pieces are also only drawn when both ends are within 100 m of the camera.
//
// Here the ring gets SkidMarks pieces with 32 corners (about 1.9 s each). The number stands in 8 bit operands of
// Skid_AllocPoint 0x478C10, so 127 is the most. The corners go into a heap of their own: the main memory pool of the
// game has only 24 MB. All places are checked first; if one does not match, none is changed.

#include "lfsp_internal.h"

namespace lfsp
{
    int g_skidMarks = 120;
    float g_skidRange = 200.0f;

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
        Log("Skid marks: %d pieces per square (game: %d), drawn up to %.0f m (game: 100), %u places changed",
            g_skidMarks > kGamePieces ? g_skidMarks : kGamePieces, kGamePieces, g_skidRange > 0.0f ? g_skidRange : 100.0f,
            static_cast<unsigned>(places.size()));
    }
}
