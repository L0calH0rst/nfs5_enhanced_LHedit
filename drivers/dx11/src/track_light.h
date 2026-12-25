// track_light.h – The light baked into the track, as a coarse map from above ('[Particles] TrackLight'): what the ground is
// lit with at a place, for sprites that carry no light of their own (spray, tire smoke). No Direct3D, a test tool uses it as well.

#pragma once

#include "track_geometry.h"

#include <array>
#include <cstdint>
#include <vector>

namespace dx11z
{
    struct TrackLight
    {
        // Surfaces one above the other in a cell (road, bridge, hill over a tunnel), the lowest first.
        static constexpr int LAYERS = 3;
        // As the texture holds it (R16G16B16A16_SNORM): light 0 ... 32767, height in decimetres.
        struct Cell
        {
            std::int16_t m_Light[3]; // red, green, blue
            std::int16_t m_Height;
        };
        static constexpr std::int16_t UNUSED = -32767;

        float m_Origin[2] = {}; // x, z of the first cell's edge
        float m_CellSize = 8.0f; // metres
        int m_Width = 0;
        int m_Height = 0;
        std::vector<Cell> m_Cells; // layer after layer; an unused one lies at UNUSED, far below everything
    };

    // Takes some ms, meant for a thread of its own. 'light': by corner, else the light baked into the track.
    bool BuildTrackLight( const TrackGeometry & track, TrackLight & out, const std::vector<std::array<float, 3>> * light = nullptr );

    // The same lookup as SpriteLight in shaders_scene.h.
    void LightAt( const TrackLight & map, const float place[3], float light[3] );
}
