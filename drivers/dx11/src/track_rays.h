// track_rays.h – Rays against the triangles of the track, four at a time (SSE2). Used by track_bake.cpp only.

#pragma once

#include <cstdint>
#include <vector>

#include <emmintrin.h>

namespace dx11z
{
    class TrackRays
    {
    public:
        struct Triangle
        {
            const float * m_Corner[3];
            std::uint32_t m_Id; // given back in Hit
            float m_Through; // 0 = solid; a card with holes lets this share of the light through
        };
        struct Hit
        {
            float m_Away = 0.0f;
            float m_Across[2] = {}; // share of the second and the third corner
            std::uint32_t m_Id = NONE;
            float m_Share = 1.0f; // of the light that comes through the leaves before it
            bool m_Back = false; // the back of the face
        };
        static constexpr std::uint32_t NONE = 0xFFFFFFFF;

        void Build( const std::vector<Triangle> & triangles );
        // The first solid face between 'from' and 'reach' metres along the ray; 'direction' has length 1.
        [[nodiscard]] Hit Trace( const float origin[3], const float direction[3], float from, float reach ) const;
        // Share of the light that comes along the ray, 0 behind something solid.
        [[nodiscard]] float Through( const float origin[3], const float direction[3], float from, float reach ) const;

    private:
        struct Node
        {
            __m128 m_Low[3], m_High[3];
            std::uint32_t m_Child[4]; // node, or LEAF | number << 28 | first group; NONE = empty
        };
        struct Group // up to four triangles
        {
            __m128 m_Corner[3], m_Edge[2][3];
            std::uint32_t m_Id[4];
            float m_Through[4];
        };
        static constexpr std::uint32_t LEAF = 0x80000000;
        struct Box
        {
            float m_Low[3], m_High[3];
        };
        struct Item
        {
            Box m_Box;
            std::uint32_t m_Triangle;
        };
        std::uint32_t Split( const std::vector<Triangle> & triangles, std::vector<Item> & items, std::size_t first, std::size_t last );
        template <bool ANY>
        void Walk( const float origin[3], const float direction[3], float from, float reach, Hit & hit ) const;

        std::vector<Node> m_Nodes;
        std::vector<Group> m_Groups;
        std::uint32_t m_Root = NONE;
    };
}
