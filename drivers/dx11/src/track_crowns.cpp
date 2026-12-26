#include "track_crowns.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <initializer_list>
#include <numeric>
#include <unordered_map>

namespace dx11z
{
    namespace
    {
        struct Crown
        {
            float m_Low[3] = { 1e9f, 1e9f, 1e9f }, m_High[3] = { -1e9f, -1e9f, -1e9f };

            void Add( const float p[3] )
            {
                for (int j = 0; j < 3; ++j)
                {
                    m_Low[j] = std::min( m_Low[j], p[j] );
                    m_High[j] = std::max( m_High[j], p[j] );
                }
            }
            [[nodiscard]] float Size( int j ) const { return m_High[j] - m_Low[j]; }
            [[nodiscard]] float Middle( int j ) const { return 0.5f * (m_High[j] + m_Low[j]); }
        };

        class Sets // of things that belong together
        {
        public:
            explicit Sets( std::size_t count ) : m_Up( count ) { std::iota( m_Up.begin(), m_Up.end(), 0u ); }
            std::uint32_t Of( std::uint32_t i )
            {
                while (m_Up[i] != i)
                    i = m_Up[i] = m_Up[m_Up[i]];
                return i;
            }
            void Join( std::uint32_t a, std::uint32_t b ) { m_Up[Of( a )] = Of( b ); }

        private:
            std::vector<std::uint32_t> m_Up;
        };
    }

    static bool OneOf( const char * image, std::initializer_list<const char *> names )
    {
        return std::any_of( names.begin(), names.end(), [image]( const char * name ) { return std::strncmp( name, image, 4 ) == 0; } );
    }

    bool IsLeafWall( const char * image ) { return OneOf( image, { "cbb2", "cbb3", "ftl1", "trl1" } ); }

    bool IsPlant( const TrackMaterial & material )
    {
        if (material.m_Opaque)
            return false;
        if (IsLeafWall( material.m_Image ) || OneOf( material.m_Image, { "alt1", "alt2", "evra", "evrs", "evrt" } )) // grey ones, or with snow
            return true;
        if (OneOf( material.m_Image, { "abr1", "abwa", "bar2", "bar4", "brdg", "fi10", "wf04", "ywin" } )) // barriers, bridges and windows in the colours of leaves
            return false;
        // Green, or yellow to red as in autumn; wood is redder, stone and metal are greyer.
        const float r = material.m_Albedo[0], g = material.m_Albedo[1], b = std::max( material.m_Albedo[2], 0.01f );
        return (g > 1.4f * b && r < 1.2f * g) || (g > 1.8f * b && r < 1.6f * g) || (g > r && g > 1.25f * b);
    }

    bool IsHard( const TrackMaterial & material )
    {
        return !material.m_Opaque && !IsPlant( material ) && !OneOf( material.m_Image, { "dedt", "oakf" } ); // a bare tree and a red one
    }

    void FindCrowns( TrackGeometry & track )
    {
        for (const TrackMaterial & material : track.m_Materials)
        {
            if (!IsPlant( material ))
                continue;
            const std::uint32_t triangles = material.m_Count / 3;
            // Triangles that share a corner are one card.
            Sets cards( triangles );
            std::unordered_map<std::uint64_t, std::uint32_t> at_place;
            for (std::uint32_t i = 0; i < triangles * 3; ++i)
            {
                const float * p = track.m_Vertices[material.m_First + i].m_Position;
                std::uint64_t key = 0;
                for (int j = 0; j < 3; ++j)
                    key = key << 21 | (static_cast<std::uint64_t>(std::lround( p[j] * 20.0f )) & 0x1FFFFFu);
                if (const auto [found, first] = at_place.try_emplace( key, i / 3 ); !first)
                    cards.Join( i / 3, found->second );
            }
            std::vector<Crown> crowns( triangles );
            for (std::uint32_t i = 0; i < triangles * 3; ++i)
                crowns[cards.Of( i / 3 )].Add( track.m_Vertices[material.m_First + i].m_Position );
            // Cards that stand across each other are one tree: the same middle, about the same height.
            constexpr float CELL = 8.0f;
            std::unordered_map<std::uint64_t, std::vector<std::uint32_t>> cells;
            const auto cell_of = []( int x, int z ) { return static_cast<std::uint64_t>(static_cast<std::uint32_t>(x)) << 32 | static_cast<std::uint32_t>(z); };
            const auto place_of = [&]( std::uint32_t c, int j ) { return static_cast<int>(std::floor( crowns[c].Middle( j ) / CELL )); };
            std::vector<std::uint32_t> roots;
            for (std::uint32_t t = 0; t < triangles; ++t)
                if (cards.Of( t ) == t)
                {
                    roots.push_back( t );
                    cells[cell_of( place_of( t, 0 ), place_of( t, 2 ) )].push_back( t );
                }
            Sets trees( triangles );
            for (const std::uint32_t a : roots)
                for (int dx = -1; dx <= 1; ++dx)
                    for (int dz = -1; dz <= 1; ++dz)
                    {
                        const auto found = cells.find( cell_of( place_of( a, 0 ) + dx, place_of( a, 2 ) + dz ) );
                        if (found == cells.end())
                            continue;
                        for (const std::uint32_t b : found->second)
                        {
                            const Crown & one = crowns[a];
                            const Crown & other = crowns[b];
                            const float wide = std::min( std::hypot( one.Size( 0 ), one.Size( 2 ) ), std::hypot( other.Size( 0 ), other.Size( 2 ) ) );
                            if (b < a && std::hypot( one.Middle( 0 ) - other.Middle( 0 ), one.Middle( 2 ) - other.Middle( 2 ) ) < 0.25f * wide &&
                                std::abs( one.Middle( 1 ) - other.Middle( 1 ) ) < 0.3f * std::min( one.Size( 1 ), other.Size( 1 ) ))
                                trees.Join( a, b );
                        }
                    }
            std::vector<Crown> whole( triangles );
            for (const std::uint32_t root : roots)
                for (const float * p : { crowns[root].m_Low, crowns[root].m_High })
                    whole[trees.Of( root )].Add( p );
            for (std::uint32_t i = 0; i < triangles * 3; ++i)
            {
                const Crown & crown = whole[trees.Of( cards.Of( i / 3 ) )];
                TrackVertex & v = track.m_Vertices[material.m_First + i];
                const float high = std::max( crown.Size( 1 ), 0.1f ), wide = std::max( { crown.Size( 0 ), crown.Size( 2 ), 0.1f } );
                // A hedge or a row of trees on one card is round over its height only.
                const float along = std::clamp( 2.6f - wide / high, 0.0f, 1.0f );
                float place[3];
                for (int j = 0; j < 3; ++j)
                    place[j] = (v.m_Position[j] - crown.Middle( j )) / (0.5f * (j == 1 ? high : wide)) * (j == 1 ? 1.0f : along);
                for (int j = 0; j < 3; ++j)
                    v.m_Crown[j] = static_cast<std::int8_t>(std::lround( std::clamp( place[j], -1.0f, 1.0f ) * 127.0f ));
                // Grass and flowers stay as bright as the ground they stand on; a roof of leaves seen from below is no ball.
                v.m_Crown[3] = static_cast<std::int8_t>(std::lround( std::clamp( (high - 1.2f) / 2.5f, 0.0f, 1.0f ) * std::clamp( high / wide * 5.0f, 0.0f, 1.0f ) * 127.0f ));
            }
        }
    }
}
