// track_geometry.h – The track as the game holds it in memory (container Trak, docs: SICHTWEITE.md 2b), read into plain
// triangles in world space. No Direct3D, so the test tool can use it as well.

#pragma once

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace dx11z
{
    struct TrackVertex
    {
        float m_Position[3];
        float m_Uv[2];
        std::uint32_t m_Colour; // light baked into the track, BGRA as in the file
        std::int8_t m_Normal[4]; // xyz, w = share of the sun at this corner (0 ... 127), set by FitSunLight
        std::uint8_t m_Tint[4] = {}; // level ground in the open: its light around here against that of the whole track (x 100 / 255), a = 255
        std::int8_t m_Round[4] = {}; // normal over the neighbouring triangles without the hard edges, w how much the least turned to the sun of them faces it, set by FitSunLight
        std::uint8_t m_Sky[4] = {}; // new light without the sun: sky and lamps (x 200 / 255), a = share of the sky seen, set by FitSkyLight
        std::int8_t m_Crown[4] = {}; // plants: place in the crown of the tree, -1 ... 1 from side to side, w how much it is a round thing (track_crowns.h), set by FitSkyLight
        std::uint32_t m_Lamps = 0; // new light: the lamps that reach the triangle, first entry in TrackGeometry::m_LampList << 5 | number of entries; the same at its three corners
    };
    static_assert( sizeof( TrackVertex ) == 48 );

    struct TrackMaterial
    {
        std::uint32_t m_Id = 0; // number of the 'mt' entry
        std::uint32_t m_First = 0; // vertices, three per triangle
        std::uint32_t m_Count = 0;
        bool m_Opaque = false; // solid; otherwise the texture has holes (leaves, fences)
        char m_Image[5] = {};
        float m_Albedo[3] = { 0.40f, 0.38f, 0.35f }; // mean colour of the texture; here that of all tracks, for FitSkyLight
    };

    // A lamp of the track: an 'ef' entry of kind 2 (light sprite) on fixed scenery, placed in the world.
    struct TrackLamp
    {
        float m_Position[3] = {};
        std::uint32_t m_Kind = 0; // name of its sprite in flare.dat ('bldy', 'tuno', ...), with m_Glow of its texture ('ywin', ...)
        bool m_Glow = false; // no sprite but something with a self lit texture: a window, a lantern, a neon sign
        float m_Colour[3] = {}; // of its light by day, set by FitSkyLight; 0 = it does not shine in the baked light
        float m_Night[3] = {}; // and at night, 0 = none; set by FitSkyLight
        float m_Reach = 15.0f; // metres, where its light ends; between the lamps of a tunnel it gets dark as in the baked light. Outside set by FitSkyLight
    };
    constexpr std::uint32_t LAMPS_PER_TRIANGLE = 24;

    struct TrackGeometry
    {
        std::vector<TrackVertex> m_Vertices;
        std::vector<TrackMaterial> m_Materials; // solid ones first
        std::uint32_t m_SolidVertices = 0;
        // Set by FitSkyLight, 0 = none: the triangles with holes once more, lit as solid ones. The game has walls, fences and ground
        // among the leaves whose texture has no hole at all; that is only known when the game draws them.
        std::uint32_t m_AsSolid = 0;
        std::vector<TrackLamp> m_Lamps;
        // Set by FitSkyLight, for TrackVertex::m_Lamps: number of the lamp << 21 | what is seen of it from the three corners, 7 bits each.
        std::vector<std::uint32_t> m_LampList;

        // Set by FitSkyLight, the light of the lamps alone, for the night: the triangles that get some, solid ones first. m_Sky = what comes
        // by way of the faces around, m_Lamps = the lamps of the night.
        struct NightPart // triangles with holes of one material, and once more as solid ones
        {
            std::uint32_t m_Id = 0;
            std::uint32_t m_First = 0, m_Count = 0;
            std::uint32_t m_FirstAsSolid = 0, m_CountAsSolid = 0;
        };
        std::vector<TrackVertex> m_Night;
        // Set by FitSkyLight, by corner: all light there without the sun itself by day, and that of the lamps at night.
        std::vector<std::array<float, 3>> m_Around, m_NightAround;
        std::vector<std::uint32_t> m_NightFrom; // for each of these triangles its first corner in m_Vertices
        std::uint32_t m_NightSolid = 0;
        std::vector<NightPart> m_NightParts;
    };

    // Whether the texture (four characters, as in memory) is a lit window, lantern or neon sign that shines at night.
    bool IsNightGlow( std::uint32_t image );

    // Entry 0 of the container. 'file' is the start of the container when offsets count from there (a file), else nullptr
    // (in the game they are addresses). Only the fixed scenery, nothing with a matrix of its own (signs, crates, animals).
    bool ReadTrackGeometry( const std::uint8_t * container, const std::uint8_t * file, TrackGeometry & out );

    // One part of a car model (.crp, same kind of container), at one level of detail.
    struct CarPartSource
    {
        const std::uint8_t * m_Entry = nullptr; // its 'Arti' entry
        const std::uint8_t * m_Level = nullptr; // 12 bytes of the level: +4 first, +6 end of the 'pr' numbers, +8 number of the level
        const std::uint8_t * m_Positions = nullptr; // corners moved by damage or an animation, else nullptr
        float m_Shift[3] = {}; // movement of the part (springs)
    };

    // Numbers of the materials that are window glass.
    void ReadCarWindows( const std::uint8_t * container, const std::uint8_t * file, std::vector<std::uint32_t> & windows );

    // Appends the triangles of the part without its glass, in the space of the model.
    void ReadCarPart( const CarPartSource & part, const std::uint8_t * file, const std::vector<std::uint32_t> & windows, std::vector<TrackVertex> & out );

    // Light of the track as it was baked: colour = shade + sun x (normal . direction) x visible, per channel 0 ... 1.
    struct SunLight
    {
        float m_Position[3] = {}; // of the sun
        float m_Shade[3] = {};
        float m_Sun[3] = {};
        float m_Fit = 0.0f; // share of the differences in brightness this explains, 0 ... 1
        float m_NewSky[3] = {}; // the light of the track anew ('[SunShadows] NewLight'): the sky on open level ground, set by FitSkyLight
        float m_NewSun[3] = {}; // and the sun on a face turned to it
    };

    // 'sun' is a point high above everything else, far away for parallel rays. Casts the shadow of the track from 'sun' (a grid of 'cell' metres on
    // the ground), writes it into the corners and fits the light of the colours to it. Takes some 0.1 s, meant for a
    // thread of its own.
    bool FitSunLight( TrackGeometry & track, const float sun[3], float cell, SunLight & light );

    // After FitSunLight, for '[SunShadows] NewLight': light for the track that takes only the mean colour of the light around each
    // place (some 50 metres) and the strength of the lamps from the baked colours, nothing of single corners. Rays from every
    // corner, on several threads, give the sky it sees and what the other faces throw back of sky, sun and lamps; some 0.1 s.
    // 'sources' takes the light of the corners apart by where it comes from, for BakeTrack (track_bake.h).
    // 'quiet': few threads of the lowest priority, and it may be stopped, then it returns false.
    struct TrackSources;
    struct QuietFit
    {
        const std::atomic<bool> & m_Stop;
        int m_Threads;
    };
    bool FitSkyLight( TrackGeometry & track, SunLight & light, TrackSources * sources = nullptr, const QuietFit * quiet = nullptr );
}
