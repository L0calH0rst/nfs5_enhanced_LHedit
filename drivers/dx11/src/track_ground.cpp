#include "track_ground.h"

#include <algorithm>
#include <cmath>

namespace dx11z
{
    namespace
    {
        constexpr float GRID = 4.0f; // metres

        void Cross( const float * a, const float * b, float * out )
        {
            const float c[3] = { a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0] };
            std::copy( c, c + 3, out );
        }

        bool Unit( float * v )
        {
            float sum = v[0] * v[0] + v[1] * v[1] + v[2] * v[2];
            if (!(sum > 1e-12f))
                return false;
            sum = 1.0f / std::sqrt( sum );
            for (int i = 0; i < 3; ++i)
                v[i] *= sum;
            return true;
        }
    }

    RoadMap::RoadMap( const std::vector<std::array<float, 3>> & road )
    {
        float low[2] = { 1e9f, 1e9f }, high[2] = { -1e9f, -1e9f };
        for (const auto & p : road)
            for (int j = 0; j < 2; ++j)
            {
                low[j] = std::min( low[j], p[static_cast<std::size_t>(j) * 2] );
                high[j] = std::max( high[j], p[static_cast<std::size_t>(j) * 2] );
            }
        if (road.empty() || high[0] - low[0] > 50000.0f || high[1] - low[1] > 50000.0f)
            return;
        constexpr int AROUND = 13; // squares, a little more than the ground is kept for
        m_Origin[0] = low[0] - (AROUND + 1) * GRID;
        m_Origin[1] = low[1] - (AROUND + 1) * GRID;
        m_Width = static_cast<int>((high[0] - m_Origin[0]) / GRID) + AROUND + 2;
        m_Height = static_cast<int>((high[1] - m_Origin[1]) / GRID) + AROUND + 2;
        m_Away.assign( static_cast<std::size_t>(m_Width) * static_cast<std::size_t>(m_Height), 255 );
        for (const auto & p : road)
        {
            const int x = static_cast<int>((p[0] - m_Origin[0]) / GRID), z = static_cast<int>((p[2] - m_Origin[1]) / GRID);
            for (int dz = -AROUND; dz <= AROUND; ++dz)
                for (int dx = -AROUND; dx <= AROUND; ++dx)
                {
                    const float cx = m_Origin[0] + (static_cast<float>(x + dx) + 0.5f) * GRID, cz = m_Origin[1] + (static_cast<float>(z + dz) + 0.5f) * GRID;
                    auto & away = m_Away[static_cast<std::size_t>(z + dz) * static_cast<std::size_t>(m_Width) + static_cast<std::size_t>(x + dx)];
                    away = std::min( away, static_cast<std::uint8_t>(std::min( std::hypot( cx - p[0], cz - p[2] ) * 4.0f, 255.0f )) );
                }
        }
    }

    float RoadMap::Away( float x, float z ) const
    {
        const float gx = (x - m_Origin[0]) / GRID, gz = (z - m_Origin[1]) / GRID;
        if (!(gx >= 0.0f && gz >= 0.0f && gx < static_cast<float>(m_Width) && gz < static_cast<float>(m_Height)))
            return 64.0f;
        return static_cast<float>(m_Away[static_cast<std::size_t>(gz) * static_cast<std::size_t>(m_Width) + static_cast<std::size_t>(gx)]) * 0.25f;
    }


    bool TrackGround::Build( const TrackGeometry & track, const RoadMap & road )
    {
        *this = TrackGround();
        // The solid faces near the road that something can lie on.
        float low[2] = { 1e9f, 1e9f }, high[2] = { -1e9f, -1e9f };
        for (const TrackMaterial & material : track.m_Materials)
        {
            m_Albedo.push_back( { material.m_Albedo[0], material.m_Albedo[1], material.m_Albedo[2] } );
            if (!material.m_Opaque)
                continue;
            for (std::uint32_t i = 0; i + 2 < material.m_Count; i += 3)
            {
                const TrackVertex * v = &track.m_Vertices[material.m_First + i];
                float a[3], b[3], n[3];
                for (int j = 0; j < 3; ++j)
                {
                    a[j] = v[1].m_Position[j] - v[0].m_Position[j];
                    b[j] = v[2].m_Position[j] - v[0].m_Position[j];
                }
                Cross( a, b, n );
                const float middle[2] = { (v[0].m_Position[0] + v[1].m_Position[0] + v[2].m_Position[0]) / 3.0f, (v[0].m_Position[2] + v[1].m_Position[2] + v[2].m_Position[2]) / 3.0f };
                const float size = std::max( std::hypot( a[0], a[2] ), std::hypot( b[0], b[2] ) );
                if (!Unit( n ) || std::abs( n[1] ) < 0.5f || (size < 40.0f && road.Away( middle[0], middle[1] ) > RoadMap::NEAR_ROAD + 10.0f + size))
                    continue;
                Face ground;
                ground.m_Material = static_cast<std::uint32_t>(m_Albedo.size() - 1);
                for (int c = 0; c < 3; ++c)
                {
                    std::copy_n( v[c].m_Position, 3, ground.m_At[c] );
                    ground.m_Colour[c] = v[c].m_Colour;
                    for (int j = 0; j < 2; ++j)
                    {
                        low[j] = std::min( low[j], v[c].m_Position[j * 2] );
                        high[j] = std::max( high[j], v[c].m_Position[j * 2] );
                    }
                }
                m_Faces.push_back( ground );
            }
        }
        if (m_Faces.empty() || high[0] - low[0] > 50000.0f || high[1] - low[1] > 50000.0f)
            return false;
        std::copy( low, low + 2, m_GridOrigin );
        m_GridWidth = static_cast<int>((high[0] - low[0]) / GRID) + 1;
        m_GridHeight = static_cast<int>((high[1] - low[1]) / GRID) + 1;
        m_GridFirst.assign( static_cast<std::size_t>(m_GridWidth) * static_cast<std::size_t>(m_GridHeight) + 1, 0 );
        const auto each_square = [&]( const Face & g, const auto & use )
        {
            int from[2], to[2];
            for (int j = 0; j < 2; ++j)
            {
                const auto [least, most] = std::minmax( { g.m_At[0][j * 2], g.m_At[1][j * 2], g.m_At[2][j * 2] } );
                from[j] = static_cast<int>((least - m_GridOrigin[j]) / GRID);
                to[j] = std::min( static_cast<int>((most - m_GridOrigin[j]) / GRID), (j == 0 ? m_GridWidth : m_GridHeight) - 1 );
            }
            for (int z = from[1]; z <= to[1]; ++z)
                for (int x = from[0]; x <= to[0]; ++x)
                    use( static_cast<std::size_t>(z) * static_cast<std::size_t>(m_GridWidth) + static_cast<std::size_t>(x) );
        };
        for (const Face & g : m_Faces)
            each_square( g, [&]( std::size_t s ) { ++m_GridFirst[s + 1]; } );
        for (std::size_t s = 1; s < m_GridFirst.size(); ++s)
            m_GridFirst[s] += m_GridFirst[s - 1];
        m_GridList.resize( m_GridFirst.back() );
        {
            std::vector<std::uint32_t> next( m_GridFirst.begin(), m_GridFirst.end() - 1 );
            for (std::uint32_t i = 0; i < m_Faces.size(); ++i)
                each_square( m_Faces[i], [&]( std::size_t s ) { m_GridList[next[s]++] = i; } );
        }
        return true;
    }

    bool TrackGround::At( float x, float z, float top, float & height, float normal[3], std::uint8_t light[3], float * albedo ) const
    {
        const float gx = (x - m_GridOrigin[0]) / GRID, gz = (z - m_GridOrigin[1]) / GRID;
        if (!(gx >= 0.0f && gz >= 0.0f && gx < static_cast<float>(m_GridWidth) && gz < static_cast<float>(m_GridHeight)))
            return false;
        const std::size_t square = static_cast<std::size_t>(gz) * static_cast<std::size_t>(m_GridWidth) + static_cast<std::size_t>(gx);
        const Face * best = nullptr;
        float share[3] = {};
        float highest = -1e9f;
        for (std::uint32_t i = m_GridFirst[square]; i < m_GridFirst[square + 1]; ++i)
        {
            const Face & g = m_Faces[m_GridList[i]];
            const float ax = g.m_At[1][0] - g.m_At[0][0], az = g.m_At[1][2] - g.m_At[0][2], bx = g.m_At[2][0] - g.m_At[0][0], bz = g.m_At[2][2] - g.m_At[0][2];
            const float all = ax * bz - az * bx;
            if (std::abs( all ) < 1e-6f)
                continue;
            const float px = x - g.m_At[0][0], pz = z - g.m_At[0][2];
            const float u = (px * bz - pz * bx) / all, v = (ax * pz - az * px) / all;
            if (u < -1e-4f || v < -1e-4f || u + v > 1.0001f)
                continue;
            const float y = g.m_At[0][1] + u * (g.m_At[1][1] - g.m_At[0][1]) + v * (g.m_At[2][1] - g.m_At[0][1]);
            if (y > top || y <= highest)
                continue;
            highest = y;
            best = &g;
            share[0] = 1.0f - u - v;
            share[1] = u;
            share[2] = v;
        }
        if (best == nullptr)
            return false;
        height = highest;
        float a[3], b[3];
        for (int j = 0; j < 3; ++j)
        {
            a[j] = best->m_At[1][j] - best->m_At[0][j];
            b[j] = best->m_At[2][j] - best->m_At[0][j];
        }
        Cross( a, b, normal );
        Unit( normal );
        if (normal[1] < 0.0f)
            for (int j = 0; j < 3; ++j)
                normal[j] = -normal[j];
        for (int c = 0; c < 3; ++c) // blue is the lowest byte in the file
            light[c] = static_cast<std::uint8_t>(std::clamp( share[0] * static_cast<float>(best->m_Colour[0] >> (16 - 8 * c) & 255u) +
                share[1] * static_cast<float>(best->m_Colour[1] >> (16 - 8 * c) & 255u) + share[2] * static_cast<float>(best->m_Colour[2] >> (16 - 8 * c) & 255u), 0.0f, 255.0f ));
        if (albedo != nullptr)
            std::copy_n( m_Albedo[best->m_Material].data(), 3, albedo );
        return true;
    }
}
