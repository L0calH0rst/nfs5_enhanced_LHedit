#include "track_rays.h"

#include <algorithm>
#include <array>
#include <cstddef>

namespace dx11z
{
    namespace
    {
        constexpr float FAR_AWAY = 1e30f;
    }

    void TrackRays::Build( const std::vector<Triangle> & triangles )
    {
        m_Nodes.clear();
        m_Groups.clear();
        m_Root = NONE;
        if (triangles.empty())
            return;
        std::vector<Item> items( triangles.size() );
        for (std::size_t i = 0; i < items.size(); ++i)
        {
            Item & item = items[i];
            item.m_Triangle = static_cast<std::uint32_t>(i);
            for (int j = 0; j < 3; ++j)
            {
                const float a = triangles[i].m_Corner[0][j], b = triangles[i].m_Corner[1][j], c = triangles[i].m_Corner[2][j];
                item.m_Box.m_Low[j] = std::min( { a, b, c } ) - 1e-3f;
                item.m_Box.m_High[j] = std::max( { a, b, c } ) + 1e-3f;
            }
        }
        m_Nodes.reserve( items.size() / 4 + 16 );
        m_Groups.reserve( items.size() / 2 + 16 );
        m_Root = Split( triangles, items, 0, items.size() );
    }

    // Two halves by the surface area rule over 12 bins, twice, gives a node of four.
    std::uint32_t TrackRays::Split( const std::vector<Triangle> & triangles, std::vector<Item> & items, std::size_t first, std::size_t last )
    {
        if (last - first <= 4)
        {
            Group group;
            alignas( 16 ) float corner[3][4] = {}, edge[2][3][4] = {};
            for (std::size_t k = 0; k < 4; ++k)
                group.m_Id[k] = NONE;
            for (std::size_t k = 0; k < last - first; ++k)
            {
                const Triangle & t = triangles[items[first + k].m_Triangle];
                for (std::size_t j = 0; j < 3; ++j)
                {
                    corner[j][k] = t.m_Corner[0][j];
                    edge[0][j][k] = t.m_Corner[1][j] - t.m_Corner[0][j];
                    edge[1][j][k] = t.m_Corner[2][j] - t.m_Corner[0][j];
                }
                group.m_Id[k] = t.m_Id;
                    group.m_Through[k] = t.m_Through;
            }
            for (int j = 0; j < 3; ++j)
            {
                group.m_Corner[j] = _mm_load_ps( corner[j] );
                group.m_Edge[0][j] = _mm_load_ps( edge[0][j] );
                group.m_Edge[1][j] = _mm_load_ps( edge[1][j] );
            }
            m_Groups.push_back( group );
            return LEAF | static_cast<std::uint32_t>(m_Groups.size() - 1);
        }

        const auto grow = []( Box & box, const Box & by )
        {
            for (int j = 0; j < 3; ++j)
            {
                box.m_Low[j] = std::min( box.m_Low[j], by.m_Low[j] );
                box.m_High[j] = std::max( box.m_High[j], by.m_High[j] );
            }
        };
        constexpr Box EMPTY = { { FAR_AWAY, FAR_AWAY, FAR_AWAY }, { -FAR_AWAY, -FAR_AWAY, -FAR_AWAY } };
        const auto surface = []( const Box & box )
        {
            const float x = box.m_High[0] - box.m_Low[0], y = box.m_High[1] - box.m_Low[1], z = box.m_High[2] - box.m_Low[2];
            return x < 0.0f ? 0.0f : x * y + y * z + z * x;
        };
        const auto halve = [&]( std::size_t from, std::size_t to )
        {
            constexpr std::size_t BINS = 12;
            Box middles = EMPTY;
            const auto middle = []( const Item & item, int j ) { return 0.5f * (item.m_Box.m_Low[j] + item.m_Box.m_High[j]); };
            for (std::size_t i = from; i < to; ++i)
                for (int j = 0; j < 3; ++j)
                {
                    middles.m_Low[j] = std::min( middles.m_Low[j], middle( items[i], j ) );
                    middles.m_High[j] = std::max( middles.m_High[j], middle( items[i], j ) );
                }
            float best = FAR_AWAY;
            int best_axis = -1;
            std::size_t best_bin = 0;
            const auto bin_of = [&]( const Item & item, int j )
            {
                const float across = (middle( item, j ) - middles.m_Low[j]) / (middles.m_High[j] - middles.m_Low[j]);
                return std::min( static_cast<std::size_t>(across * static_cast<float>(BINS)), BINS - 1 );
            };
            for (int j = 0; j < 3; ++j)
            {
                if (!(middles.m_High[j] - middles.m_Low[j] > 1e-4f))
                    continue;
                std::array<Box, BINS> boxes;
                boxes.fill( EMPTY );
                std::array<std::size_t, BINS> counts = {};
                for (std::size_t i = from; i < to; ++i)
                {
                    const std::size_t bin = bin_of( items[i], j );
                    grow( boxes[bin], items[i].m_Box );
                    ++counts[bin];
                }
                std::array<float, BINS> behind = {};
                Box all = EMPTY;
                std::size_t number = 0;
                for (std::size_t b = BINS - 1; b > 0; --b)
                {
                    grow( all, boxes[b] );
                    number += counts[b];
                    behind[b] = surface( all ) * static_cast<float>(number);
                }
                all = EMPTY;
                number = 0;
                for (std::size_t b = 0; b + 1 < BINS; ++b)
                {
                    grow( all, boxes[b] );
                    number += counts[b];
                    const float cost = surface( all ) * static_cast<float>(number) + behind[b + 1];
                    if (number > 0 && number < to - from && cost < best)
                    {
                        best = cost;
                        best_axis = j;
                        best_bin = b;
                    }
                }
            }
            if (best_axis < 0)
                return (from + to) / 2;
            const auto cut = std::partition( items.begin() + static_cast<std::ptrdiff_t>(from), items.begin() + static_cast<std::ptrdiff_t>(to),
                [&]( const Item & item ) { return bin_of( item, best_axis ) <= best_bin; } );
            return static_cast<std::size_t>(cut - items.begin());
        };

        const std::size_t half = halve( first, last );
        std::size_t ends[5] = { first, half, half, half, last };
        ends[1] = half - first > 4 ? halve( first, half ) : half;
        ends[3] = last - half > 4 ? halve( half, last ) : last;
        const auto own = static_cast<std::uint32_t>(m_Nodes.size());
        m_Nodes.emplace_back();
        alignas( 16 ) float low[3][4], high[3][4];
        std::uint32_t child[4];
        for (std::size_t k = 0; k < 4; ++k)
        {
            Box box = EMPTY;
            for (std::size_t i = ends[k]; i < ends[k + 1]; ++i)
                grow( box, items[i].m_Box );
            for (int j = 0; j < 3; ++j)
            {
                low[j][k] = box.m_Low[j];
                high[j][k] = box.m_High[j];
            }
            child[k] = ends[k] < ends[k + 1] ? Split( triangles, items, ends[k], ends[k + 1] ) : NONE;
        }
        Node & node = m_Nodes[own];
        for (int j = 0; j < 3; ++j)
        {
            node.m_Low[j] = _mm_load_ps( low[j] );
            node.m_High[j] = _mm_load_ps( high[j] );
        }
        std::copy_n( child, 4, node.m_Child );
        return own;
    }

    template <bool ANY>
    void TrackRays::Walk( const float origin[3], const float direction[3], float from, float reach, Hit & hit ) const
    {
        if (m_Root == NONE)
            return;
        __m128 o[3], d[3], over[3];
        for (int j = 0; j < 3; ++j)
        {
            const float along = direction[j] > -1e-9f && direction[j] < 1e-9f ? 1e-9f : direction[j];
            o[j] = _mm_set1_ps( origin[j] );
            d[j] = _mm_set1_ps( direction[j] );
            over[j] = _mm_set1_ps( 1.0f / along );
        }
        const __m128 zero = _mm_setzero_ps(), one = _mm_set1_ps( 1.0f ), start = _mm_set1_ps( from );
        float nearest = reach;
        float leaves[16], lets_through[16];
        int cards = 0;
        struct Step
        {
            std::uint32_t m_Node;
            float m_Away;
        } stack[64];
        int depth = 0;
        stack[depth++] = { m_Root, 0.0f };
        while (depth > 0)
        {
            const Step step = stack[--depth];
            if (step.m_Away >= nearest)
                continue;
            if ((step.m_Node & LEAF) == 0)
            {
                const Node & node = m_Nodes[step.m_Node];
                __m128 enter = start, leave = _mm_set1_ps( nearest );
                for (int j = 0; j < 3; ++j)
                {
                    const __m128 a = _mm_mul_ps( _mm_sub_ps( node.m_Low[j], o[j] ), over[j] ), b = _mm_mul_ps( _mm_sub_ps( node.m_High[j], o[j] ), over[j] );
                    enter = _mm_max_ps( enter, _mm_min_ps( a, b ) );
                    leave = _mm_min_ps( leave, _mm_max_ps( a, b ) );
                }
                const int inside = _mm_movemask_ps( _mm_cmple_ps( enter, leave ) );
                alignas( 16 ) float away[4];
                _mm_store_ps( away, enter );
                const int bottom = depth;
                for (int k = 0; k < 4; ++k)
                    if ((inside >> k & 1) != 0 && node.m_Child[k] != NONE && depth < 64)
                    {
                        // The nearest one on top.
                        int at = depth++;
                        for (; at > bottom && stack[at - 1].m_Away < away[k]; --at)
                            stack[at] = stack[at - 1];
                        stack[at] = { node.m_Child[k], away[k] };
                    }
                continue;
            }
            const Group & group = m_Groups[step.m_Node & ~LEAF];
            const auto & e = group.m_Edge[0];
            const auto & f = group.m_Edge[1];
            const auto cross = []( const __m128 * a, const __m128 * b, __m128 * out )
            {
                for (int j = 0; j < 3; ++j)
                    out[j] = _mm_sub_ps( _mm_mul_ps( a[(j + 1) % 3], b[(j + 2) % 3] ), _mm_mul_ps( a[(j + 2) % 3], b[(j + 1) % 3] ) );
            };
            const auto dot = []( const __m128 * a, const __m128 * b )
            {
                return _mm_add_ps( _mm_add_ps( _mm_mul_ps( a[0], b[0] ), _mm_mul_ps( a[1], b[1] ) ), _mm_mul_ps( a[2], b[2] ) );
            };
            __m128 p[3], q[3], s[3];
            cross( d, f, p );
            const __m128 det = dot( e, p );
            const __m128 inverse = _mm_div_ps( one, det );
            for (int j = 0; j < 3; ++j)
                s[j] = _mm_sub_ps( o[j], group.m_Corner[j] );
            const __m128 u = _mm_mul_ps( dot( s, p ), inverse );
            cross( s, e, q );
            const __m128 v = _mm_mul_ps( dot( d, q ), inverse );
            const __m128 t = _mm_mul_ps( dot( f, q ), inverse );
            __m128 good = _mm_and_ps( _mm_cmpge_ps( u, zero ), _mm_cmpge_ps( v, zero ) );
            good = _mm_and_ps( good, _mm_cmple_ps( _mm_add_ps( u, v ), one ) );
            good = _mm_and_ps( good, _mm_and_ps( _mm_cmpgt_ps( t, start ), _mm_cmplt_ps( t, _mm_set1_ps( nearest ) ) ) );
            int found = _mm_movemask_ps( good );
            if (found == 0)
                continue;
            alignas( 16 ) float away[4], across[2][4], side[4];
            _mm_store_ps( away, t );
            _mm_store_ps( across[0], u );
            _mm_store_ps( across[1], v );
            _mm_store_ps( side, det );
            for (int k = 0; k < 4; ++k)
            {
                if ((found >> k & 1) == 0 || group.m_Id[k] == NONE || away[k] >= nearest)
                    continue;
                if (group.m_Through[k] > 0.0f)
                {
                    if (cards < 16)
                    {
                        leaves[cards] = away[k];
                        lets_through[cards++] = group.m_Through[k];
                    }
                    continue;
                }
                nearest = away[k];
                hit.m_Id = group.m_Id[k];
                hit.m_Away = away[k];
                hit.m_Across[0] = across[0][k];
                hit.m_Across[1] = across[1][k];
                // The outside of the track's faces lies opposite to the cross product of their edges (ReadPrimitive).
                hit.m_Back = side[k] > 0.0f;
                if constexpr (ANY)
                    return;
            }
        }
        for (int k = 0; k < cards; ++k)
            if (leaves[k] < nearest)
                hit.m_Share *= lets_through[k];
    }

    TrackRays::Hit TrackRays::Trace( const float origin[3], const float direction[3], float from, float reach ) const
    {
        Hit hit;
        Walk<false>( origin, direction, from, reach, hit );
        return hit;
    }

    float TrackRays::Through( const float origin[3], const float direction[3], float from, float reach ) const
    {
        Hit hit;
        Walk<true>( origin, direction, from, reach, hit );
        return hit.m_Id != NONE ? 0.0f : hit.m_Share;
    }
}
