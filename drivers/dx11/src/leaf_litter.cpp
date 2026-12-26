#include "leaf_litter.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace dx11z
{
    namespace
    {
        constexpr float CELL = 16.0f; // metres, of the leaves
        constexpr float FALL = 1.25f; // metres per second a leaf sinks in still air
        constexpr float GRIP = 7.0f; // per second: how fast a leaf takes the speed of the air around it
        constexpr float CALM = 1.0f; // seconds until a wake has lost most of its speed
        constexpr float LIFT = 0.012f; // metres over the ground

        // Leaves lie only among several trees: this many of them have to stand close to a place. All rows of trees that are only a
        // picture on a long wall in the background count as one tree together, and lose no leaves themselves.
        constexpr std::size_t SEVERAL = 3;
        constexpr float CLOSE = 5.0f, FAR_OFF = 11.0f; // metres from the crown of the last of them: all leaves lie there ... none
        constexpr float TREE_HIGH = 3.0f; // metres, lower ones are shrubs

        // Textures of the trees and bushes that lose leaves, looked through on all tracks. Not in the list: firs, cypresses,
        // dry shrubs, grass, fern, corn. Leaves per square metre of the cards, colour (0 green, 0.35 yellow, 0.65 orange, 1 brown)
        // and how far it varies.
        struct Tree
        {
            char m_Image[5];
            float m_Leaves, m_Colour, m_Spread;
            enum { TREE, BRANCH, WALL } m_Kind = TREE; // one tree, a part of the crown of one, a row of trees in the background
        };
        constexpr Tree TREES[] = {
            { "cbb1", 1.0f, 0.58f, 0.34f, Tree::BRANCH }, { "cbb2", 1.0f, 0.58f, 0.34f, Tree::WALL }, { "cbb3", 1.0f, 0.58f, 0.34f, Tree::WALL }, { "cbb4", 0.8f, 0.60f, 0.30f, Tree::BRANCH }, // maples
            { "fhca", 1.0f, 0.55f, 0.35f, Tree::WALL }, { "lin1", 0.9f, 0.50f, 0.36f, Tree::WALL }, { "lin2", 0.9f, 0.50f, 0.36f, Tree::WALL },
            { "deca", 1.4f, 0.42f, 0.26f }, { "decc", 1.4f, 0.40f, 0.24f }, { "decb", 0.6f, 0.22f, 0.30f }, { "decf", 0.6f, 0.22f, 0.30f },
            { "fht5", 0.9f, 0.46f, 0.34f, Tree::WALL }, { "fht6", 0.9f, 0.46f, 0.34f }, { "fhtb", 0.9f, 0.46f, 0.34f, Tree::WALL }, { "fhtl", 0.9f, 0.46f, 0.34f, Tree::WALL },
            { "fhtm", 0.9f, 0.46f, 0.34f, Tree::WALL }, { "oaka", 1.0f, 0.68f, 0.30f }, { "oake", 0.8f, 0.68f, 0.30f }, { "oakg", 1.2f, 0.62f, 0.28f },
            { "aldr", 0.6f, 0.25f, 0.30f }, { "evra", 1.0f, 0.85f, 0.18f }, { "bsha", 0.7f, 0.55f, 0.30f }, { "fhb4", 0.8f, 0.48f, 0.26f } };

        const Tree * TreeOf( const char * image )
        {
            for (const Tree & tree : TREES)
                if (std::strncmp( tree.m_Image, image, 4 ) == 0)
                    return &tree;
            return nullptr;
        }

        // The upper half of 'cbb1' is the roof of leaves over the road, the lower half has branches.
        bool IsBackground( const Tree & tree, const TrackVertex * v )
        {
            return tree.m_Kind == Tree::WALL || (std::strncmp( tree.m_Image, "cbb1", 4 ) == 0 && std::max( { v[0].m_Uv[1], v[1].m_Uv[1], v[2].m_Uv[1] } ) < 0.55f);
        }

        float Dot( const float * a, const float * b ) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }

        void Cross( const float * a, const float * b, float * out )
        {
            const float c[3] = { a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0] };
            std::copy( c, c + 3, out );
        }

        bool Unit( float * v, int count = 3 )
        {
            float sum = 0.0f;
            for (int i = 0; i < count; ++i)
                sum += v[i] * v[i];
            if (!(sum > 1e-12f))
                return false;
            sum = 1.0f / std::sqrt( sum );
            for (int i = 0; i < count; ++i)
                v[i] *= sum;
            return true;
        }

        void Times( const float a[4], const float b[4], float out[4] ) // quaternions, b first
        {
            const float q[4] = { a[3] * b[0] + a[0] * b[3] + a[1] * b[2] - a[2] * b[1], a[3] * b[1] - a[0] * b[2] + a[1] * b[3] + a[2] * b[0],
                a[3] * b[2] + a[0] * b[1] - a[1] * b[0] + a[2] * b[3], a[3] * b[3] - a[0] * b[0] - a[1] * b[1] - a[2] * b[2] };
            std::copy( q, q + 4, out );
        }

        // Lying on a face with the normal 'up' (its y above 0), turned by 'yaw'.
        void Lying( const float up[3], float yaw, float out[4] )
        {
            float tilt[4] = { up[2], 0.0f, -up[0], 1.0f + up[1] }; // from y to 'up'
            if (!Unit( tilt, 4 ))
                tilt[3] = 1.0f;
            const float turn[4] = { 0.0f, std::sin( yaw * 0.5f ), 0.0f, std::cos( yaw * 0.5f ) };
            Times( tilt, turn, out );
        }

        void Pack( const float turn[4], std::int16_t out[4] )
        {
            for (int i = 0; i < 4; ++i)
                out[i] = static_cast<std::int16_t>(std::lround( std::clamp( turn[i], -1.0f, 1.0f ) * 32767.0f ));
        }

        std::uint8_t Byte( float share ) { return static_cast<std::uint8_t>(std::lround( std::clamp( share, 0.0f, 1.0f ) * 255.0f )); }

        // Smooth noise 0 ... 1 with bumps of a metre: leaves lie in drifts, not evenly.
        float Drift( float x, float z )
        {
            const auto at = []( int i, int k )
            {
                std::uint32_t h = static_cast<std::uint32_t>(i) * 374761393u + static_cast<std::uint32_t>(k) * 668265263u;
                h = (h ^ (h >> 13)) * 1274126177u;
                return static_cast<float>((h ^ (h >> 16)) & 0xFFFFu) / 65535.0f;
            };
            const float fx = std::floor( x ), fz = std::floor( z );
            const int i = static_cast<int>(fx), k = static_cast<int>(fz);
            float u = x - fx, v = z - fz;
            u = u * u * (3.0f - 2.0f * u);
            v = v * v * (3.0f - 2.0f * v);
            return (at( i, k ) * (1.0f - u) + at( i + 1, k ) * u) * (1.0f - v) + (at( i, k + 1 ) * (1.0f - u) + at( i + 1, k + 1 ) * u) * v;
        }
    }

    // Where the trees of the track stand, to find the places among several of them.
    class LeafLitter::Groves
    {
    public:
        void AddWall( const TrackVertex * v ) // a triangle of the background
        {
            Wall wall;
            for (int c = 0; c < 3; ++c)
            {
                wall.m_At[c][0] = v[c].m_Position[0];
                wall.m_At[c][1] = v[c].m_Position[2];
            }
            float low[2], high[2];
            for (int j = 0; j < 2; ++j)
            {
                low[j] = std::min( { wall.m_At[0][j], wall.m_At[1][j], wall.m_At[2][j] } );
                high[j] = std::max( { wall.m_At[0][j], wall.m_At[1][j], wall.m_At[2][j] } );
            }
            const auto number = static_cast<std::uint32_t>(m_Walls.size());
            m_Walls.push_back( wall );
            Cells( low, high, [&]( Square & square ) { square.m_Walls.push_back( number ); } );
        }

        void AddCard( const Tree & tree, const TrackVertex * v ) // a triangle of a tree
        {
            Card card = { &tree };
            for (int j = 0; j < 3; ++j)
            {
                card.m_Low[j] = std::min( { v[0].m_Position[j], v[1].m_Position[j], v[2].m_Position[j] } );
                card.m_High[j] = std::max( { v[0].m_Position[j], v[1].m_Position[j], v[2].m_Position[j] } );
            }
            m_Cards.push_back( card );
        }

        // Cards across each other are one tree, the branches around a trunk as well. The largest first, the others join them.
        void Finish()
        {
            std::stable_sort( m_Cards.begin(), m_Cards.end(), []( const Card & a, const Card & b ) { return a.Wide() > b.Wide(); } );
            std::unordered_map<std::uint64_t, std::vector<std::uint32_t>> stand;
            for (const Card & card : m_Cards)
            {
                if (card.m_High[1] - card.m_Low[1] < TREE_HIGH)
                    continue;
                const float middle[2] = { 0.5f * (card.m_Low[0] + card.m_High[0]), 0.5f * (card.m_Low[2] + card.m_High[2]) };
                const int x = Of( middle[0] ), z = Of( middle[1] );
                bool part = false;
                for (int i = x - 1; i <= x + 1 && !part; ++i)
                    for (int k = z - 1; k <= z + 1 && !part; ++k)
                        if (const auto found = stand.find( Key( i, k ) ); found != stand.end())
                            for (const std::uint32_t t : found->second)
                            {
                                const Stand & other = m_Stands[t];
                                const bool branches = other.m_Tree->m_Kind == Tree::BRANCH && card.m_Tree->m_Kind == Tree::BRANCH;
                                const float reach = branches ? 8.0f : std::max( other.m_Half * (other.m_Tree == card.m_Tree ? 0.9f : 0.6f), 2.0f );
                                if (std::hypot( other.m_At[0] - middle[0], other.m_At[1] - middle[1] ) < std::min( reach, SQUARE ))
                                {
                                    part = true;
                                    break;
                                }
                            }
                if (part)
                    continue;
                const auto number = static_cast<std::uint32_t>(m_Stands.size());
                const float half = 0.5f * card.Wide();
                m_Stands.push_back( { { middle[0], middle[1] }, half, card.m_Tree } );
                stand[Key( x, z )].push_back( number );
                const float low[2] = { middle[0] - half, middle[1] - half }, high[2] = { middle[0] + half, middle[1] + half };
                Cells( low, high, [&]( Square & square ) { square.m_Trees.push_back( number ); } );
            }
        }

        // 1 among several trees ... 0 where fewer stand.
        [[nodiscard]] float Among( float x, float z )
        {
            // Asked for very often; one answer for each half metre.
            const float i = std::floor( x * 2.0f ), k = std::floor( z * 2.0f );
            const auto [known, fresh] = m_Known.try_emplace( Key( static_cast<int>(i), static_cast<int>(k) ), 0.0f );
            if (fresh)
                known->second = Find( (i + 0.5f) * 0.5f, (k + 0.5f) * 0.5f );
            return known->second;
        }

        [[nodiscard]] std::size_t Trees() const { return m_Stands.size(); }

    private:
        static constexpr float SQUARE = 16.0f;

        [[nodiscard]] float Find( float x, float z ) const
        {
            const auto found = m_Squares.find( Key( Of( x ), Of( z ) ) );
            if (found == m_Squares.end())
                return 0.0f;
            float away[SEVERAL];
            std::fill_n( away, SEVERAL, FAR_OFF );
            const auto add = [&]( float distance )
            {
                for (float & a : away) // the nearest ones, sorted
                    if (distance < a)
                        std::swap( distance, a );
            };
            for (const std::uint32_t t : found->second.m_Trees)
                add( std::max( std::hypot( m_Stands[t].m_At[0] - x, m_Stands[t].m_At[1] - z ) - m_Stands[t].m_Half, 0.0f ) );
            if (away[SEVERAL - 2] >= FAR_OFF)
                return 0.0f; // the background is one tree at most
            float wall = FAR_OFF;
            for (const std::uint32_t w : found->second.m_Walls)
                wall = std::min( wall, m_Walls[w].Away( x, z ) );
            add( wall );
            return std::clamp( (FAR_OFF - away[SEVERAL - 1]) / (FAR_OFF - CLOSE), 0.0f, 1.0f );
        }

        struct Card
        {
            const Tree * m_Tree;
            float m_Low[3] = {}, m_High[3] = {};
            [[nodiscard]] float Wide() const { return std::hypot( m_High[0] - m_Low[0], m_High[2] - m_Low[2] ); }
        };
        struct Stand
        {
            float m_At[2], m_Half;
            const Tree * m_Tree;
        };
        struct Wall
        {
            float m_At[3][2];
            [[nodiscard]] float Away( float x, float z ) const // from its edges; a wall seen from above is a line, a roof has narrow triangles
            {
                float least = 1e9f;
                for (int c = 0; c < 3; ++c)
                {
                    const float * a = m_At[c], * b = m_At[(c + 1) % 3];
                    const float d[2] = { b[0] - a[0], b[1] - a[1] };
                    const float t = std::clamp( ((x - a[0]) * d[0] + (z - a[1]) * d[1]) / std::max( d[0] * d[0] + d[1] * d[1], 1e-6f ), 0.0f, 1.0f );
                    least = std::min( least, std::hypot( a[0] + d[0] * t - x, a[1] + d[1] * t - z ) );
                }
                return least;
            }
        };
        struct Square // with everything that is close to it
        {
            std::vector<std::uint32_t> m_Trees, m_Walls;
        };

        static int Of( float x ) { return static_cast<int>(std::floor( x / SQUARE )); }
        static std::uint64_t Key( int x, int z ) { return static_cast<std::uint64_t>(static_cast<std::uint32_t>(x)) << 32 | static_cast<std::uint32_t>(z); }
        template <typename Add> void Cells( const float low[2], const float high[2], Add add )
        {
            for (int x = Of( low[0] - FAR_OFF ); x <= Of( high[0] + FAR_OFF ); ++x)
                for (int z = Of( low[1] - FAR_OFF ); z <= Of( high[1] + FAR_OFF ); ++z)
                    add( m_Squares[Key( x, z )] );
        }

        std::vector<Card> m_Cards;
        std::vector<Stand> m_Stands;
        std::vector<Wall> m_Walls;
        std::unordered_map<std::uint64_t, Square> m_Squares;
        std::unordered_map<std::uint64_t, float> m_Known;
    };

    bool LeafLitter::Build( const TrackGeometry & track, const RoadMap & map, std::shared_ptr<const TrackGround> ground, const Settings & settings )
    {
        *this = LeafLitter();
        m_MostFlying = settings.m_MostFlying;
        m_Ground = std::move( ground );
        if (!m_Ground)
            return false;

        // Leaves fall from places on the cards of the trees and drift aside.
        const auto bell = [this]() { return Chance() + Chance() + Chance() + Chance() - 2.0f; }; // spread 0.58
        std::unordered_map<std::uint64_t, std::uint8_t> crowded; // leaves per square metre
        std::vector<LitterLeaf> leaves;
        const auto wanted = [&]( const TrackMaterial & material, std::uint32_t i, const Tree & tree, float a[3], float b[3] )
        {
            const TrackVertex * v = &track.m_Vertices[material.m_First + i];
            if (IsBackground( tree, v ))
                return 0.0f;
            for (int j = 0; j < 3; ++j)
            {
                a[j] = v[1].m_Position[j] - v[0].m_Position[j];
                b[j] = v[2].m_Position[j] - v[0].m_Position[j];
            }
            float away = 1e9f, n[3];
            for (int c = 0; c < 3; ++c)
                away = std::min( away, map.Away( v[c].m_Position[0], v[c].m_Position[2] ) );
            if (away > RoadMap::NEAR_ROAD + 8.0f)
                return 0.0f;
            Cross( a, b, n );
            return std::min( 0.5f * std::sqrt( Dot( n, n ) ), 2000.0f ) * tree.m_Leaves * settings.m_Density * 45.0f;
        };
        const auto tree_of = []( const TrackMaterial & material ) { return material.m_Opaque && std::strncmp( material.m_Image, "cbb", 3 ) != 0 ? nullptr : TreeOf( material.m_Image ); };
        Groves groves;
        for (const TrackMaterial & material : track.m_Materials)
            if (const Tree * tree = tree_of( material ); tree != nullptr)
                for (std::uint32_t i = 0; i + 2 < material.m_Count; i += 3)
                {
                    const TrackVertex * v = &track.m_Vertices[material.m_First + i];
                    if (map.Away( v->m_Position[0], v->m_Position[2] ) > 60.0f)
                        continue;
                    if (IsBackground( *tree, v ))
                        groves.AddWall( v );
                    else
                        groves.AddCard( *tree, v );
                }
        groves.Finish();
        m_Trees = groves.Trees();
        // More trees than leaves: all of them get fewer. About one in sixteen tries stays.
        float all = 0.0f, a[3], b[3];
        for (const TrackMaterial & material : track.m_Materials)
            if (const Tree * tree = tree_of( material ); tree != nullptr)
                for (std::uint32_t i = 0; i + 2 < material.m_Count; i += 3)
                    all += wanted( material, i, *tree, a, b );
        const float fewer = std::min( 1.0f, static_cast<float>(settings.m_Most) * 16.0f / std::max( all, 1.0f ) );
        for (const TrackMaterial & material : track.m_Materials)
        {
            const Tree * tree = tree_of( material );
            if (tree == nullptr)
                continue;
            for (std::uint32_t i = 0; i + 2 < material.m_Count && leaves.size() < settings.m_Most; i += 3)
            {
                const TrackVertex * v = &track.m_Vertices[material.m_First + i];
                const float want = wanted( material, i, *tree, a, b );
                if (want <= 0.0f)
                    continue;
                const int tries = static_cast<int>(want * fewer + Chance());
                for (int t = 0; t < tries && leaves.size() < settings.m_Most; ++t)
                {
                    float s = Chance(), r = Chance();
                    if (s + r > 1.0f)
                    {
                        s = 1.0f - s;
                        r = 1.0f - r;
                    }
                    const float drift = Chance() < 0.5f ? 12.0f : 5.0f;
                    const float x = v[0].m_Position[0] + a[0] * s + b[0] * r + bell() * drift, z = v[0].m_Position[2] + a[2] * s + b[2] * r + bell() * drift;
                    const float from = v[0].m_Position[1] + a[1] * s + b[1] * r + 1.0f;
                    const float away = map.Away( x, z );
                    // Dense drifts next to thinly strewn ground, less where the traffic keeps the road clear and far beside it.
                    const float dense = Drift( x * 0.45f, z * 0.45f ) * 0.6f + Drift( x * 0.13f + 31.0f, z * 0.13f ) * 0.4f;
                    float keep = std::clamp( (dense - 0.54f) * 6.0f, 0.05f, 1.0f );
                    if (away < 3.0f)
                        keep *= 0.75f;
                    keep *= std::clamp( 1.0f - (away - 8.0f) / 6.0f, 0.04f, 1.0f );
                    if (away > RoadMap::NEAR_ROAD || Chance() > keep || Chance() > groves.Among( x, z ))
                        continue;
                    LitterLeaf leaf = {};
                    float normal[3];
                    if (!m_Ground->At( x, z, from, leaf.m_Ground, normal, leaf.m_Light ) || normal[1] < 0.72f || from - leaf.m_Ground > 45.0f)
                        continue;
                    const std::uint64_t square = static_cast<std::uint64_t>(static_cast<std::uint32_t>(static_cast<int>(std::floor( x )))) << 32 |
                        static_cast<std::uint32_t>(static_cast<int>(std::floor( z )));
                    std::uint8_t & here = crowded[square];
                    if (here >= 60)
                        continue;
                    leaf.m_Position[0] = x;
                    // In a drift they lie on each other.
                    leaf.m_Position[1] = leaf.m_Ground + LIFT + 0.0010f * static_cast<float>(here);
                    leaf.m_Position[2] = z;
                    ++here;
                    normal[0] += (Chance() - 0.5f) * 0.5f;
                    normal[2] += (Chance() - 0.5f) * 0.5f;
                    Unit( normal );
                    float turn[4];
                    Lying( normal, Chance() * 6.2832f, turn );
                    Pack( turn, leaf.m_Turn );
                    leaf.m_Look[0] = static_cast<std::uint8_t>(std::max<int>( Byte( 0.35f + 0.6f * Chance() * (0.6f + 0.4f * Chance()) ), 1 ));
                    leaf.m_Look[1] = Byte( tree->m_Colour - 0.12f + bell() * tree->m_Spread );
                    leaf.m_Look[2] = Byte( Chance() );
                    leaf.m_Look[3] = Byte( Chance() );
                    leaves.push_back( leaf );
                }
            }
        }
        if (leaves.empty())
            return false;

        // Sorted into squares.
        std::unordered_map<std::uint64_t, std::uint32_t> squares;
        std::vector<std::uint32_t> square_of( leaves.size() );
        for (std::size_t i = 0; i < leaves.size(); ++i)
        {
            const std::uint64_t key = static_cast<std::uint64_t>(static_cast<std::uint32_t>(static_cast<int>(std::floor( leaves[i].m_Position[0] / CELL )))) << 32 |
                static_cast<std::uint32_t>(static_cast<int>(std::floor( leaves[i].m_Position[2] / CELL )));
            const auto [found, fresh] = squares.try_emplace( key, static_cast<std::uint32_t>(m_Cells.size()) );
            if (fresh)
            {
                Cell cell;
                std::fill_n( cell.m_Low, 3, 1e9f );
                std::fill_n( cell.m_High, 3, -1e9f );
                m_Cells.push_back( cell );
            }
            square_of[i] = found->second;
            ++m_Cells[found->second].m_Count;
        }
        std::uint32_t first = 0;
        std::vector<std::uint32_t> next( m_Cells.size() );
        for (std::size_t c = 0; c < m_Cells.size(); ++c)
        {
            m_Cells[c].m_First = next[c] = first;
            first += m_Cells[c].m_Count;
        }
        m_Leaves.resize( leaves.size() );
        m_CellOf.resize( leaves.size() );
        for (std::size_t i = 0; i < leaves.size(); ++i)
        {
            const std::uint32_t to = next[square_of[i]]++;
            m_Leaves[to] = leaves[i];
            m_CellOf[to] = square_of[i];
            Touch( m_Cells[square_of[i]], leaves[i].m_Position );
        }
        for (Cell & cell : m_Cells)
            cell.m_Changed = false;
        return true;
    }

    void LeafLitter::Touch( Cell & cell, const float place[3] )
    {
        for (int j = 0; j < 3; ++j)
        {
            cell.m_Low[j] = std::min( cell.m_Low[j], place[j] - 0.1f );
            cell.m_High[j] = std::max( cell.m_High[j], place[j] + 0.1f );
        }
        cell.m_Changed = true;
    }

    void LeafLitter::Look( const float eye[3], float reach )
    {
        m_Near.clear();
        for (std::uint32_t c = 0; c < m_Cells.size(); ++c)
        {
            float square = 0.0f;
            for (int j = 0; j < 3; ++j)
            {
                const float off = std::max( { m_Cells[c].m_Low[j] - eye[j], eye[j] - m_Cells[c].m_High[j], 0.0f } );
                square += off * off;
            }
            if (square < reach * reach)
                m_Near.push_back( c );
        }
    }

    void LeafLitter::Reset()
    {
        for (const auto & [leaf, home] : m_Moved)
        {
            m_Leaves[leaf] = home;
            m_Cells[m_CellOf[leaf]].m_Changed = true;
        }
        m_Moved.clear();
        m_Flyers.clear();
        m_Air.clear();
    }

    // The wake of a car takes the leaf: forward with the car, up, and to the sides.
    void LeafLitter::Launch( Flyer & flyer, const Car & car, const float in_car[3], float speed, float swirl )
    {
        const float strong = std::min( speed, 60.0f ) * swirl;
        const float along = strong * (0.10f + 0.13f * Chance());
        const float up = std::min( 1.2f + strong * (0.06f + 0.06f * Chance() * Chance()), 9.0f );
        const float aside = (in_car[0] / std::max( car.m_Half[0], 0.5f ) * 0.6f + (Chance() - 0.5f) * 1.4f) * (0.4f + strong * 0.055f);
        for (int j = 0; j < 3; ++j)
        {
            flyer.m_Air[j] = car.m_Turn[j] * aside + car.m_Speed[j] / speed * along + (j == 1 ? up : 0.0f);
            flyer.m_Speed[j] += (flyer.m_Air[j] - flyer.m_Speed[j]) * 0.6f;
            flyer.m_Spin[j] = (Chance() - 0.5f) * (10.0f + strong * 0.9f);
        }
        flyer.m_Age = 0.0f;
    }

    void LeafLitter::Step( float seconds, const std::vector<Car> & cars, const float wind[3], float wet, float swirl )
    {
        if (seconds <= 0.0f || m_Leaves.empty())
            return;
        for (const Car & car : cars)
        {
            const float speed = std::sqrt( Dot( car.m_Speed, car.m_Speed ) );
            if (speed < 3.0f || swirl <= 0.0f)
                continue;
            const float * right = car.m_Turn, * up = car.m_Turn + 3, * forward = car.m_Turn + 6;
            const float wide = car.m_Half[0], high = car.m_Half[1], half = car.m_Half[2];
            // Behind the middle of the car the air closes in again; the leaves come up there. With what it drove since the last step.
            const bool backward = Dot( car.m_Speed, forward ) < 0.0f;
            const float behind = half + 1.0f + speed * (0.04f + seconds), reach = wide + 0.5f + speed * 0.015f;
            const float rate = 34.0f * std::clamp( (speed - 3.0f) / 22.0f, 0.02f, 1.0f ) * std::min( swirl, 1.5f ) * (1.0f - 0.8f * wet);
            const auto in_wake = [&]( const float place[3], float in_car[3] )
            {
                const float d[3] = { place[0] - car.m_Place[0], place[1] - car.m_Place[1], place[2] - car.m_Place[2] };
                in_car[0] = Dot( d, right );
                in_car[1] = Dot( d, up );
                in_car[2] = Dot( d, forward ) * (backward ? -1.0f : 1.0f);
                if (std::abs( in_car[0] ) > reach || in_car[2] > -0.3f * half || in_car[2] < -behind || std::abs( in_car[1] ) > high + 1.5f)
                    return 0.0f;
                return 1.0f - std::clamp( (std::abs( in_car[0] ) - wide) / (reach - wide), 0.0f, 1.0f ) * 0.9f;
            };
            const float around = behind + reach;
            for (const std::uint32_t c : m_Near)
            {
                Cell & cell = m_Cells[c];
                bool close = true;
                for (int j = 0; j < 3; ++j)
                    close = close && car.m_Place[j] + around > cell.m_Low[j] && car.m_Place[j] - around < cell.m_High[j];
                if (!close)
                    continue;
                for (std::uint32_t i = cell.m_First; i < cell.m_First + cell.m_Count && m_Flyers.size() < m_MostFlying; ++i)
                {
                    LitterLeaf & leaf = m_Leaves[i];
                    float in_car[3];
                    if (leaf.m_Look[0] == 0)
                        continue;
                    const float share = in_wake( leaf.m_Position, in_car );
                    if (share <= 0.0f || Chance() > 1.0f - std::exp( -seconds * rate * share ))
                        continue;
                    Flyer flyer = {};
                    flyer.m_Leaf = i;
                    std::copy_n( leaf.m_Position, 3, flyer.m_Place );
                    for (int j = 0; j < 4; ++j)
                        flyer.m_Turn[j] = static_cast<float>(leaf.m_Turn[j]) / 32767.0f;
                    flyer.m_Phase = Chance() * 6.2832f;
                    flyer.m_Height = leaf.m_Ground;
                    flyer.m_Normal[1] = 1.0f;
                    Launch( flyer, car, in_car, speed, swirl * (0.35f + 0.65f * share) );
                    m_Flyers.push_back( flyer );
                    m_Moved.try_emplace( i, leaf );
                    leaf.m_Look[0] = 0;
                    cell.m_Changed = true;
                }
            }
            // Those in the air already get the next car's wake, and nothing flies through a car.
            for (Flyer & flyer : m_Flyers)
            {
                float in_car[3];
                const float share = in_wake( flyer.m_Place, in_car );
                if (share > 0.0f)
                {
                    if (flyer.m_Age > 0.4f && Chance() < 1.0f - std::exp( -seconds * rate * share ))
                        Launch( flyer, car, in_car, speed, swirl * (0.35f + 0.65f * share) );
                }
                else if (std::abs( in_car[0] ) < wide && std::abs( in_car[1] ) < high && std::abs( in_car[2] ) < half)
                {
                    for (int j = 0; j < 3; ++j)
                        flyer.m_Air[j] = flyer.m_Speed[j] = car.m_Speed[j] * 0.85f + up[j] * speed * 0.12f + right[j] * (in_car[0] < 0.0f ? -1.0f : 1.0f) * speed * 0.10f;
                }
            }
        }

        for (std::size_t i = 0; i < m_Flyers.size();)
        {
            float left = seconds;
            bool flies = true;
            while (left > 1e-5f && flies)
            {
                const float step = std::min( left, 1.0f / 60.0f );
                flies = Fly( m_Flyers[i], step, wind, wet );
                left -= step;
            }
            if (flies)
            {
                ++i;
                continue;
            }
            Land( m_Flyers[i] );
            m_Flyers[i] = m_Flyers.back();
            m_Flyers.pop_back();
        }
        m_Air.clear();
        for (const Flyer & flyer : m_Flyers)
            m_Air.push_back( Drawn( flyer ) );
    }

    bool LeafLitter::Fly( Flyer & flyer, float seconds, const float wind[3], float wet )
    {
        flyer.m_Age += seconds;
        const float over = flyer.m_Place[1] - flyer.m_Height;
        // The wake dies away, the wind is weak near the ground. A leaf slides to and fro on the air while it sinks.
        const float calm = std::exp( -seconds / CALM ), take = 1.0f - std::exp( -GRIP * seconds ), windy = std::clamp( over / 1.5f, 0.0f, 1.0f );
        const float swing = 1.1f * std::min( flyer.m_Age, 1.0f ) * std::clamp( over * 3.0f, 0.0f, 1.0f ), phase = flyer.m_Phase + flyer.m_Age * 5.5f;
        const float target[3] = { flyer.m_Air[0] + wind[0] * windy + swing * std::sin( phase ),
            flyer.m_Air[1] - FALL * (1.0f + 0.5f * wet) + 0.4f * swing * std::cos( 2.0f * phase ), flyer.m_Air[2] + wind[2] * windy + swing * std::cos( phase * 0.83f ) };
        for (int j = 0; j < 3; ++j)
        {
            flyer.m_Air[j] *= calm;
            flyer.m_Speed[j] += (target[j] - flyer.m_Speed[j]) * take;
            flyer.m_Place[j] += flyer.m_Speed[j] * seconds;
        }
        const float slower = std::exp( -seconds * 0.9f );
        const float spin[4] = { flyer.m_Spin[0] * seconds * 0.5f, flyer.m_Spin[1] * seconds * 0.5f, flyer.m_Spin[2] * seconds * 0.5f, 1.0f };
        Times( spin, flyer.m_Turn, flyer.m_Turn );
        Unit( flyer.m_Turn, 4 );
        for (float & s : flyer.m_Spin)
            s *= slower;

        std::uint8_t light[3];
        if (!m_Ground->At( flyer.m_Place[0], flyer.m_Place[2], flyer.m_Place[1] + 0.8f, flyer.m_Height, flyer.m_Normal, light ))
            return flyer.m_Age < 6.0f; // over an edge; Land finds no ground either
        if (flyer.m_Place[1] > flyer.m_Height + LIFT)
            return flyer.m_Age < 30.0f;
        flyer.m_Place[1] = flyer.m_Height + LIFT;
        // On the ground: it tumbles on while the air still pushes it.
        const float push = std::hypot( flyer.m_Air[0], flyer.m_Air[2] );
        if (push < 1.0f + wet)
            return false;
        flyer.m_Speed[0] *= 0.7f;
        flyer.m_Speed[2] *= 0.7f;
        flyer.m_Speed[1] = std::min( push * 0.35f, 1.6f ) * Chance();
        return true;
    }

    void LeafLitter::Land( const Flyer & flyer )
    {
        LitterLeaf & leaf = m_Leaves[flyer.m_Leaf];
        Cell & cell = m_Cells[m_CellOf[flyer.m_Leaf]];
        const LitterLeaf & home = m_Moved.at( flyer.m_Leaf );
        float height = 0.0f, normal[3];
        std::uint8_t light[3];
        // Blown away for good, or too far for its square: back to its first place, that has been passed long ago.
        if (!m_Ground->At( flyer.m_Place[0], flyer.m_Place[2], flyer.m_Place[1] + 0.8f, height, normal, light ) || normal[1] < 0.6f || flyer.m_Place[1] - height > 0.5f ||
            std::hypot( flyer.m_Place[0] - home.m_Position[0], flyer.m_Place[2] - home.m_Position[2] ) > 60.0f)
        {
            leaf = home;
            cell.m_Changed = true;
            return;
        }
        leaf = home;
        leaf.m_Position[0] = flyer.m_Place[0];
        leaf.m_Position[1] = height + LIFT;
        leaf.m_Position[2] = flyer.m_Place[2];
        leaf.m_Ground = height;
        std::copy_n( light, 3, leaf.m_Light );
        // Flat on the ground, turned as it came down.
        const float * q = flyer.m_Turn;
        float turn[4];
        normal[0] += (Chance() - 0.5f) * 0.3f;
        normal[2] += (Chance() - 0.5f) * 0.3f;
        Unit( normal );
        Lying( normal, std::atan2( 2.0f * (q[0] * q[2] + q[3] * q[1]), 1.0f - 2.0f * (q[0] * q[0] + q[1] * q[1]) ), turn );
        Pack( turn, leaf.m_Turn );
        Touch( cell, leaf.m_Position );
    }

    LitterLeaf LeafLitter::Drawn( const Flyer & flyer ) const
    {
        LitterLeaf leaf = m_Moved.at( flyer.m_Leaf );
        std::copy_n( flyer.m_Place, 3, leaf.m_Position );
        Pack( flyer.m_Turn, leaf.m_Turn );
        leaf.m_Ground = flyer.m_Height;
        leaf.m_Light[3] = 255;
        return leaf;
    }
}
