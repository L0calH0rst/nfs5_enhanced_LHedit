// track_ground.h – The ground of the track to look up from the world: height, slope, baked light and colour at a place. For what
// falls and lies on it (leaf_litter.h, grass_throw.h). No Direct3D, so the test tools can use it as well.

#pragma once

#include "track_geometry.h"

#include <array>
#include <cstdint>
#include <vector>

namespace dx11z
{
    // Distance to the middle of the road, by squares of 4 metres. 'road': points on its middle.
    class RoadMap
    {
    public:
        static constexpr float NEAR_ROAD = 28.0f; // metres from the middle of the road where things lie

        explicit RoadMap( const std::vector<std::array<float, 3>> & road );
        [[nodiscard]] float Away( float x, float z ) const; // metres, about 64 = far

    private:
        float m_Origin[2] = {};
        int m_Width = 0, m_Height = 0;
        std::vector<std::uint8_t> m_Away;
    };

    class TrackGround
    {
    public:
        // The solid faces near the road that something can lie on. False when there are none.
        bool Build( const TrackGeometry & track, const RoadMap & road );
        // Highest ground at x, z that is not above 'top'. False when there is none, then nothing is written. 'albedo' (may be nullptr): mean colour of its texture.
        bool At( float x, float z, float top, float & height, float normal[3], std::uint8_t light[3], float * albedo = nullptr ) const;

    private:
        struct Face
        {
            float m_At[3][3];
            std::uint32_t m_Colour[3];
            std::uint32_t m_Material;
        };

        std::vector<Face> m_Faces;
        std::vector<std::array<float, 3>> m_Albedo; // by material
        std::vector<std::uint32_t> m_GridFirst, m_GridList;
        float m_GridOrigin[2] = {};
        int m_GridWidth = 0, m_GridHeight = 0;
    };
}
