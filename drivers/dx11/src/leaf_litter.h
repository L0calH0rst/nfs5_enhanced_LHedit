// leaf_litter.h – Fallen leaves under the trees of the track ('[Leaves]'): where they lie, and how passing cars whirl them up.
// No Direct3D, so the test tool can use it as well. Drawn by driver_leaves.cpp.

#pragma once

#include "track_ground.h"

#include <array>
#include <cstdint>
#include <memory>
#include <random>
#include <unordered_map>
#include <vector>

namespace dx11z
{
    // One leaf as the vertex shader reads it (LEAVES in shaders_leaves.h).
    struct LitterLeaf
    {
        float m_Position[3];
        std::int16_t m_Turn[4]; // quaternion xyzw x 32767; the leaf lies in its xz plane, z along it
        std::uint8_t m_Light[4]; // light baked into the ground below, red first; a = 255 in the air
        std::uint8_t m_Look[4]; // length (0 = not there), colour from green over yellow and orange to brown, chance, curl
        float m_Ground; // height of the ground below
    };
    static_assert( sizeof( LitterLeaf ) == 32 );

    class LeafLitter
    {
    public:
        struct Settings
        {
            float m_Density = 1.0f;
            float m_Swirl = 1.0f; // how strongly cars throw them up
            std::size_t m_Most = 330000;
            std::size_t m_MostFlying = 4000;
        };

        struct Car
        {
            float m_Place[3] = {}; // middle
            float m_Turn[9] = {}; // right, up, forward
            float m_Half[3] = {}; // width, height, length
            float m_Speed[3] = {}; // metres per second
        };

        struct Cell // a square of the ground, its leaves lie one after another
        {
            std::uint32_t m_First = 0, m_Count = 0;
            float m_Low[3] = {}, m_High[3] = {};
            bool m_Changed = false;
        };

        // Takes some 0.1 s, meant for a thread of its own. Leaves lie only near the road and among several trees. The same
        // leaves in every race. False when the track has no trees that lose leaves.
        bool Build( const TrackGeometry & track, const RoadMap & road, std::shared_ptr<const TrackGround> ground, const Settings & settings );

        // The cells within 'reach' metres of the eye, for this and the next Step.
        void Look( const float eye[3], float reach );
        // 'seconds' of the race; 'wind' in metres per second; 'wet' 0 ... 1: wet leaves stick to the ground.
        void Step( float seconds, const std::vector<Car> & cars, const float wind[3], float wet, float swirl );
        // All leaves back to where they lay at the start.
        void Reset();

        [[nodiscard]] const std::vector<LitterLeaf> & Leaves() const { return m_Leaves; }
        [[nodiscard]] std::vector<Cell> & Cells() { return m_Cells; }
        [[nodiscard]] const std::vector<std::uint32_t> & Near() const { return m_Near; }
        [[nodiscard]] const std::vector<LitterLeaf> & Flying() const { return m_Air; } // after the last Step

        [[nodiscard]] std::size_t Trees() const { return m_Trees; } // that stand near the road, without those of the background

    private:
        class Groves;
        struct Flyer
        {
            std::uint32_t m_Leaf;
            float m_Place[3], m_Speed[3];
            float m_Air[3]; // the wake it is carried by
            float m_Turn[4], m_Spin[3];
            float m_Age, m_Phase, m_Height; // m_Height of the ground below
            float m_Normal[3];
        };

        [[nodiscard]] float Chance() { return static_cast<float>(m_Random() >> 8) / 8388608.0f; }
        void Launch( Flyer & flyer, const Car & car, const float in_car[3], float speed, float swirl );
        bool Fly( Flyer & flyer, float seconds, const float wind[3], float wet ); // false: it lies down
        void Land( const Flyer & flyer );
        [[nodiscard]] LitterLeaf Drawn( const Flyer & flyer ) const;
        void Touch( Cell & cell, const float place[3] );

        std::vector<LitterLeaf> m_Leaves;
        std::vector<Cell> m_Cells;
        std::vector<std::uint32_t> m_CellOf; // by leaf
        std::vector<std::uint32_t> m_Near;
        std::vector<Flyer> m_Flyers;
        std::vector<LitterLeaf> m_Air;
        std::unordered_map<std::uint32_t, LitterLeaf> m_Moved; // where the leaves that have moved lay at the start
        std::size_t m_MostFlying = 0;
        std::size_t m_Trees = 0;

        std::shared_ptr<const TrackGround> m_Ground;
        std::minstd_rand m_Random{ 7 };
    };
}
