// track_bake.h – The light of the track as a picture of its own ('[BakedLight]', doc/LICHT.md 15): sky, light thrown back by the
// ground and walls and the shade in corners, worked out once by rays for every half metre near the road, kept in a file.
// No Direct3D, the test tool uses it as well.

#pragma once

#include "track_geometry.h"

#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

namespace dx11z
{
    // The light at the corners as FitSkyLight worked it out: what the rays of the bake find where they end.
    struct TrackSources
    {
        static constexpr float SCREEN = 0.6f; // light of the sky to brightness on the screen
        // The light that sky and sun give by way of the faces around ('from_sky' with the sky itself). Below roofs that is all there is, and the
        // eye gets used to the dark: there it reaches further in from the mouth of a tunnel. 'roof': 0 in the open, 1 below a roof.
        static float Together( float sky, float from_sky, float sun, float from_sun, float roof )
        {
            return sky * std::pow( from_sky, SCREEN + (ROOF_SKY - SCREEN) * roof ) + sun * std::pow( from_sun, 1.0f + (ROOF_SUN - 1.0f) * roof );
        }
        static constexpr float ROOF_SKY = 0.27f, ROOF_SUN = 0.38f;

        struct Corner
        {
            float m_Sky[3] = {}; // light of a sky of 1 on it, straight and thrown back
            float m_SunStraight = 0.0f; // of a sun of 1
            float m_SunBack[3] = {}; // the same, thrown back by the faces around
            float m_Lamps[3] = {}; // of the lamps, straight and thrown back
            float m_Albedo[3] = {};
            float m_Night[3] = {}; // at night: of the lamps, straight and thrown back
            float m_Rest = 0.0f; // below roofs it never gets quite dark
            float m_Roof = 0.0f; // 1 = below a roof, 0 = in the open
        };
        std::vector<std::uint32_t> m_CornerOf; // by vertex
        std::vector<Corner> m_Corners;
    };

    // Of the files in dx11z_light. Another one with every change of what FitSunLight, FitSkyLight, LooseLight::Build or BakeTrack work out.
    constexpr std::uint32_t BAKE_VERSION = 14;

    class BakeHash
    {
    public:
        void Add( const void * data, std::size_t size )
        {
            const auto * bytes = static_cast<const std::uint8_t *>(data);
            for (; size >= 8; size -= 8, bytes += 8)
            {
                std::uint64_t value = 0;
                std::memcpy( &value, bytes, 8 );
                Mix( value );
            }
            std::uint64_t rest = size;
            std::memcpy( reinterpret_cast<std::uint8_t *>(&rest) + 1, bytes, size < 7 ? size : 7 );
            Mix( rest );
        }
        template <typename T>
        void AddAll( const std::vector<T> & values ) { Add( values.data(), values.size() * sizeof( T ) ); }
        [[nodiscard]] std::uint64_t Value() const { return m_Value; }

    private:
        void Mix( std::uint64_t value )
        {
            m_Value = (m_Value ^ value) * 1099511628211ull;
            m_Value ^= m_Value >> 32;
        }
        std::uint64_t m_Value = 14695981039346656037ull;
    };

    struct BakeSettings
    {
        float m_Texel = 0.7f; // metres near the road
        float m_NearRoad = 22.0f; // metres from the middle of the road that count as near; twice and four times as coarse beyond 1x, 3x, 8x of it
        int m_Rays = 128;
        float m_CornerReach = 4.0f; // metres, how far away the things are that make the shade in corners
        std::uint32_t m_MostTexels = 4u << 20; // coarser when the track needs more
        int m_Threads = 4;
        bool m_Refine = true; // rays only every fourth texel where the light hardly changes
    };

    struct TrackBake
    {
        static constexpr std::uint32_t NO_PLACE = 0xFFFFFFFF; // of a corner that has no place in the picture (leaves)

        std::uint32_t m_Width = 0, m_Height = 0, m_LampHeight = 0, m_NightHeight = 0;
        std::vector<std::uint32_t> m_Places; // by vertex: u | v << 16, 65535 = the whole picture
        std::vector<std::uint32_t> m_Light; // sky, sun thrown back and the rest, without the shade in corners: roots, R10G10B10A2, 1 = LIGHT_RANGE; the last two bits: something solid within 6 m stands before the sun
        std::vector<std::uint32_t> m_LampLight; // what the walls throw back of the lamps, the same, for the first rows only: the charts with lamps lie there
        std::vector<std::uint32_t> m_NightLight; // the same of the lamps at night; more charts have some, they come right after those with lamps by day
        std::vector<std::uint32_t> m_NightPlaces; // as m_Places, for the corners of TrackGeometry::m_Night
        // Bytes from the lowest: what is left of this light in corners; share of the sky seen; for the night: light of a sky of 1, straight and
        // thrown back; root of the light of a sun of 1 thrown back.
        std::vector<std::uint32_t> m_Shade;

        static constexpr float LIGHT_RANGE = 2.0f;

        // The light on cars: PROBES_ACROSS places across the road at every point of it, PROBE_STEP metres apart.
        static constexpr int PROBES_ACROSS = 5;
        static constexpr float PROBE_STEP = 4.0f;
        struct Probe
        {
            std::uint32_t m_Light = 0, m_Lamps = 0; // packed as above; m_Light 0 = none
            std::uint32_t m_Night = 0; // the lamps at night, straight only
        };
        std::vector<std::array<float, 3>> m_Road;
        std::vector<Probe> m_Probes;
        static std::array<float, 3> Across( const std::vector<std::array<float, 3>> & road, std::size_t i ); // to the right, level
        // Light on a car there, that of the lamps apart, by day and at night. Returns how far it counts, 0 = no road there.
        float LightAt( const float place[3], float light[3], float lamps[3], float night[3] ) const;
        // For LightAt, after m_Road is filled: circles around stretches of the road, so that most of it is left out.
        void PrepareRoad();
        std::vector<std::array<float, 3>> m_Stretches; // x, z, radius of each STRETCH pieces

        struct Report
        {
            std::uint32_t m_Charts = 0;
            std::uint64_t m_Used = 0, m_Traced = 0, m_Rays = 0;
            float m_Texel = 0.0f; // near the road, as it came out
            float m_Seconds = 0.0f;
            float m_ProbeScale = 1.0f; // the light on cars was made this much brighter, to be as bright as in the game altogether
        } m_Report;
    };

    // 'road': points on the middle of the road, some metres apart; empty = everything is near. 'whole': numbers of the materials with
    // holes whose texture has none (walls among the leaves). 'stop' ends it early, then false.
    // Takes seconds; threads of its own with the lowest priority.
    bool BakeTrack( const TrackGeometry & track, const SunLight & light, const TrackSources & sources, const std::vector<std::array<float, 3>> & road,
        const std::vector<std::uint32_t> & whole, const BakeSettings & settings, const std::atomic<bool> & stop, TrackBake & out );

    // One file per track. 'key' stands for everything the light depends on: another track, sun, lamp or setting, another key.
    std::uint64_t BakeKey( const TrackGeometry & track, const SunLight & light, const TrackSources & sources, const std::vector<std::array<float, 3>> & road,
        const std::vector<std::uint32_t> & whole, const BakeSettings & settings );
    bool LoadBake( const std::string & path, std::uint64_t key, TrackBake & out );
    bool SaveBake( const std::string & path, std::uint64_t key, const TrackBake & bake, std::uint64_t stamp = 0 );

    // The key takes a second or two to work out, so menu and race go by a stamp: size and time of the files of the track (path without the
    // ending) and the settings. HasBake: the file is there with this stamp. StampBake: it is there with this key and gets the stamp.
    std::uint64_t BakeStamp( const std::string & track, const float sun[3], const BakeSettings & settings );
    bool HasBake( const std::string & path, std::uint64_t stamp );
    bool HasBakeKey( const std::string & path, std::uint64_t key );
    bool StampBake( const std::string & path, std::uint64_t key, std::uint64_t stamp );
}
