#include "track_bake.h"

#include "track_crowns.h"
#include "track_rays.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstring>
#include <mutex>
#include <new>
#include <thread>
#include <unordered_map>

#include <windows.h>

namespace dx11z
{
    namespace
    {
        using Vec = std::array<float, 3>;

        Vec Sub( const float a[3], const float b[3] ) { return { a[0] - b[0], a[1] - b[1], a[2] - b[2] }; }
        float Dot( const Vec & a, const Vec & b ) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
        Vec Cross( const Vec & a, const Vec & b ) { return { a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0] }; }
        Vec Unit( const Vec & a )
        {
            const float length = std::max( std::sqrt( Dot( a, a ) ), 1e-9f );
            return { a[0] / length, a[1] / length, a[2] / length };
        }
        float Grey( const float colour[3] ) { return 0.30f * colour[0] + 0.59f * colour[1] + 0.11f * colour[2]; }

        constexpr float SCREEN = TrackSources::SCREEN;
        constexpr float FAR_GROUND = 0.35f; // what ground beyond the track throws back, as there
        constexpr std::uint32_t LARGEST_CHART = 96; // texels along a side, unless one triangle alone needs more
        constexpr std::uint32_t PICTURE_WIDTH = 2048;
        constexpr float FAR_AWAY = 400.0f;
        // Close to trees the rays between two cards see too much sky. Counts as shade in corners, so it is not made up for by Match.
        constexpr float CROWN_POWER = 1.0f;
        constexpr float CROWN_LEAST = 0.55f; // so much stays in a forest
        constexpr float SHUT_REACH = 6.0f; // metres towards the sun, for level ground at the foot of walls
        constexpr float OFF_THE_FACE = 0.07f; // metres: over road markings that lie on the road

        // A piece of the surface that lies flat enough to be one patch of the picture.
        struct Chart
        {
            std::vector<std::uint32_t> m_Triangles; // first corners
            Vec m_U = {}, m_V = {};
            float m_From[2] = {}; // metres along both, of the first texel's edge
            float m_Texel = 1.0f;
            std::uint32_t m_Size[2] = {};
            std::uint32_t m_Place[2] = {};
            bool m_Lamps = false; // some light of lamps gets there
            bool m_Night = false; // the same at night
            [[nodiscard]] int Kind() const { return m_Lamps ? 0 : m_Night ? 1 : 2; }
        };

        struct Value
        {
            float m_Light[3] = {}, m_Lamps[3] = {}, m_Night[3] = {};
            float m_NightSky = 0.0f, m_NightMoon = 0.0f; // light of a sky and of what is thrown back of a sun of 1, without colour
            float m_Corner = 1.0f; // what the things close by leave of the light
            float m_Sky = 0.0f;
            float m_Shut = 0.0f; // 1 = something solid close by stands before the sun
        };

        struct Texel
        {
            Value m_Value;
            std::uint32_t m_Triangle = TrackRays::NONE; // it lies on; NONE = beside the chart
            float m_Across[2] = {};
            float m_Near = 0.0f; // metres to the nearest thing its rays found
            enum : std::uint8_t { OPEN, TRACED, MIXED, INSIDE } m_State = OPEN; // INSIDE: within something solid
        };

        struct Seen // along one ray
        {
            float m_Sky[3] = {}, m_Sun[3] = {}, m_Lamps[3] = {}, m_Night[3] = {};
            float m_Away = 0.0f, m_Share = 1.0f;
            std::uint32_t m_Id = TrackRays::NONE;
            bool m_Back = false;
        };

        std::uint32_t PackLight( const float light[3], float more = 0.0f )
        {
            std::uint32_t packed = static_cast<std::uint32_t>(std::clamp( more, 0.0f, 1.0f ) * 3.0f + 0.5f) << 30;
            for (int b = 0; b < 3; ++b)
                packed |= static_cast<std::uint32_t>(std::sqrt( std::clamp( light[b] / TrackBake::LIGHT_RANGE, 0.0f, 1.0f ) ) * 1023.0f + 0.5f) << (10 * b);
            return packed;
        }

        // Light of the corners (FitSkyLight) and of the picture over the same texels, by place and by the side they face.
        struct Cell
        {
            float m_Want[3] = {}, m_Have[3] = {}, m_Weight = 0.0f;
        };
        using Cells = std::unordered_map<std::uint64_t, Cell>;
        constexpr float MATCH_CELL = 10.0f; // metres

        std::uint64_t CellKey( int x, int y, int z, std::uint32_t side )
        {
            const auto part = []( int value ) { return static_cast<std::uint64_t>(static_cast<std::uint32_t>(value + (1 << 19)) & 0xFFFFFu); };
            return part( x ) | part( y ) << 20 | part( z ) << 40 | static_cast<std::uint64_t>(side) << 60;
        }

        class Baker
        {
        public:
            Baker( const TrackGeometry & track, const SunLight & light, const TrackSources & sources, const BakeSettings & settings, const std::atomic<bool> & stop,
                TrackBake & out )
                : m_Track( track ), m_Light( light ), m_Sources( sources ), m_Settings( settings ), m_Stop( stop ), m_Out( out )
            {
                m_Sun = Unit( { light.m_Position[0], light.m_Position[1], light.m_Position[2] } );
            }

            bool Run( const std::vector<Vec> & road, const std::vector<std::uint32_t> & whole );

        private:
            void Collect( const std::vector<std::uint32_t> & whole );
            void Measure( const std::vector<Vec> & road );
            void Cut( float coarser );
            bool Pack();
            void Spread( const Chart & chart, std::vector<Texel> & texels ) const;
            Seen Along( const Vec & origin, const Vec & to ) const;
            Value Gather( Texel & texel, std::uint32_t seed ) const;
            void Probes( const std::vector<Vec> & road );
            void Fill( const Chart & chart, std::vector<Texel> & texels, std::uint64_t & traced );
            void Smooth( const Chart & chart, std::vector<Texel> & texels, std::vector<Texel> & other ) const;
            void Store( const Chart & chart, const std::vector<Texel> & texels );
            std::uint32_t SideOf( const Chart & chart ) const;
            void Compare( const Chart & chart, const std::vector<Texel> & texels, Cells & cells ) const;
            void Match( const Chart & chart, const Cells & cells );

            const TrackGeometry & m_Track;
            const SunLight & m_Light;
            const TrackSources & m_Sources;
            const BakeSettings m_Settings;
            const std::atomic<bool> & m_Stop;
            TrackBake & m_Out;
            Vec m_Sun = {};
            TrackRays m_Rays;
            std::vector<std::uint32_t> m_Faces; // first corners of the triangles that get a place
            std::vector<float> m_Fine; // by m_Faces: metres per texel it asks for
            std::vector<Chart> m_Charts;
            std::vector<Vec> m_Directions; // cosine weighted around z
        };

        // The triangles for the rays and those that get a place in the picture: the solid ones and the walls among the leaves.
        void Baker::Collect( const std::vector<std::uint32_t> & whole )
        {
            const std::uint32_t solid = m_Track.m_SolidVertices, copies = m_Track.m_AsSolid;
            std::vector<TrackRays::Triangle> all;
            const auto add = [&]( std::uint32_t first, std::uint32_t count, float through )
            {
                for (std::uint32_t i = first; i + 2 < first + count; i += 3)
                {
                    const TrackVertex * v = &m_Track.m_Vertices[i];
                    all.push_back( { { v[0].m_Position, v[1].m_Position, v[2].m_Position }, i, through } );
                    if (through <= 0.0f)
                        m_Faces.push_back( i );
                }
            };
            for (const TrackMaterial & material : m_Track.m_Materials)
            {
                const bool wall = !material.m_Opaque && copies != 0 && std::find( whole.begin(), whole.end(), material.m_Id ) != whole.end();
                add( wall ? copies + material.m_First - solid : material.m_First, material.m_Count, material.m_Opaque || wall ? 0.0f : IsPlant( material ) ? THROUGH_CROWN : THROUGH_FENCE );
            }
            m_Rays.Build( all );
        }

        // How fine each triangle has to be, by its distance to the road.
        void Baker::Measure( const std::vector<Vec> & road )
        {
            m_Fine.assign( m_Faces.size(), m_Settings.m_Texel );
            if (road.empty())
                return;
            constexpr float ROAD_CELL = 32.0f;
            float low[2] = { 1e9f, 1e9f }, high[2] = { -1e9f, -1e9f };
            for (const Vec & p : road)
                for (std::size_t j = 0; j < 2; ++j)
                {
                    low[j] = std::min( low[j], p[j * 2] );
                    high[j] = std::max( high[j], p[j * 2] );
                }
            const float reach = 8.0f * m_Settings.m_NearRoad;
            const int width = static_cast<int>((high[0] - low[0]) / ROAD_CELL) + 1, height = static_cast<int>((high[1] - low[1]) / ROAD_CELL) + 1;
            std::vector<std::vector<Vec>> cells( static_cast<std::size_t>(width) * static_cast<std::size_t>(height) );
            for (const Vec & p : road)
                cells[static_cast<std::size_t>(static_cast<int>((p[2] - low[1]) / ROAD_CELL) * width + static_cast<int>((p[0] - low[0]) / ROAD_CELL))].push_back( p );
            const auto away = [&]( const Vec & p )
            {
                float best = reach * reach;
                const int around = static_cast<int>(reach / ROAD_CELL) + 1, cx = static_cast<int>(std::floor( (p[0] - low[0]) / ROAD_CELL )), cy = static_cast<int>(std::floor( (p[2] - low[1]) / ROAD_CELL ));
                for (int ring = 0; ring <= around; ++ring)
                {
                    if (const float least = static_cast<float>(ring - 1) * ROAD_CELL; ring > 0 && least * least > best)
                        break;
                    for (int y = std::max( cy - ring, 0 ); y <= std::min( cy + ring, height - 1 ); ++y)
                        for (int x = std::max( cx - ring, 0 ); x <= std::min( cx + ring, width - 1 ); ++x)
                            if (std::max( std::abs( x - cx ), std::abs( y - cy ) ) == ring)
                                for (const Vec & q : cells[static_cast<std::size_t>(y * width + x)])
                                    best = std::min( best, (p[0] - q[0]) * (p[0] - q[0]) + (p[1] - q[1]) * (p[1] - q[1]) + (p[2] - q[2]) * (p[2] - q[2]) );
                }
                return std::sqrt( best );
            };
            for (std::size_t n = 0; n < m_Faces.size(); ++n)
            {
                const TrackVertex * v = &m_Track.m_Vertices[m_Faces[n]];
                float longest = 0.0f;
                for (int k = 0; k < 3; ++k)
                {
                    const Vec e = Sub( v[(k + 1) % 3].m_Position, v[k].m_Position );
                    longest = std::max( longest, std::sqrt( Dot( e, e ) ) );
                }
                const int steps = std::clamp( static_cast<int>(longest / 12.0f) + 1, 1, 8 );
                float nearest = reach;
                for (int a = 0; a <= steps; ++a)
                    for (int b = 0; a + b <= steps; ++b)
                    {
                        const float s = static_cast<float>(a) / static_cast<float>(steps), t = static_cast<float>(b) / static_cast<float>(steps);
                        Vec p;
                        for (std::size_t j = 0; j < 3; ++j)
                            p[j] = v[0].m_Position[j] + s * (v[1].m_Position[j] - v[0].m_Position[j]) + t * (v[2].m_Position[j] - v[0].m_Position[j]);
                        nearest = std::min( nearest, away( p ) );
                    }
                m_Fine[n] *= nearest <= m_Settings.m_NearRoad ? 1.0f : nearest <= 3.0f * m_Settings.m_NearRoad ? 2.0f : nearest < reach ? 4.0f : 8.0f;
            }
        }

        // Charts: neighbours that lie nearly in one plane, need the same texels and do not cover each other seen from the front.
        void Baker::Cut( float coarser )
        {
            m_Charts.clear();
            const std::size_t count = m_Faces.size();
            struct Edge
            {
                std::uint64_t m_Key;
                std::uint32_t m_Face;
            };
            const auto place_key = []( const float p[3] )
            {
                std::uint64_t key = 14695981039346656037ull;
                for (int j = 0; j < 3; ++j)
                {
                    key = (key ^ static_cast<std::uint64_t>(std::llround( p[j] * 50.0f ))) * 1099511628211ull;
                    key ^= key >> 31;
                }
                return key;
            };
            std::vector<Edge> edges;
            edges.reserve( count * 3 );
            std::vector<float> area( count );
            for (std::size_t n = 0; n < count; ++n)
            {
                const TrackVertex * v = &m_Track.m_Vertices[m_Faces[n]];
                std::uint64_t key[3];
                for (int k = 0; k < 3; ++k)
                    key[k] = place_key( v[k].m_Position );
                for (int k = 0; k < 3; ++k)
                    edges.push_back( { key[k] + key[(k + 1) % 3], static_cast<std::uint32_t>(n) } ); // the same from both sides
                const Vec c = Cross( Sub( v[1].m_Position, v[0].m_Position ), Sub( v[2].m_Position, v[0].m_Position ) );
                area[n] = 0.5f * std::sqrt( Dot( c, c ) );
            }
            std::sort( edges.begin(), edges.end(), []( const Edge & a, const Edge & b ) { return a.m_Key != b.m_Key ? a.m_Key < b.m_Key : a.m_Face < b.m_Face; } );
            std::vector<std::vector<std::uint32_t>> beside( count );
            for (std::size_t first = 0; first < edges.size();)
            {
                std::size_t last = first + 1;
                while (last < edges.size() && edges[last].m_Key == edges[first].m_Key)
                    ++last;
                for (std::size_t a = first; a < last && last - first <= 4; ++a)
                    for (std::size_t b = first; b < last; ++b)
                        if (edges[a].m_Face != edges[b].m_Face)
                            beside[edges[a].m_Face].push_back( edges[b].m_Face );
                first = last;
            }

            std::vector<std::uint32_t> order( count );
            for (std::size_t n = 0; n < count; ++n)
                order[n] = static_cast<std::uint32_t>(n);
            std::sort( order.begin(), order.end(), [&]( std::uint32_t a, std::uint32_t b ) { return area[a] != area[b] ? area[a] > area[b] : a < b; } );
            std::vector<char> taken( count );
            using Flat = std::array<std::array<float, 2>, 3>;
            std::vector<Flat> flats;
            std::vector<std::uint32_t> queue;
            for (const std::uint32_t seed : order)
            {
                if (taken[seed] != 0)
                    continue;
                Chart chart;
                chart.m_Texel = m_Fine[seed] * coarser;
                const TrackVertex * s = &m_Track.m_Vertices[m_Faces[seed]];
                const Vec normal = Unit( { static_cast<float>(s->m_Normal[0]), static_cast<float>(s->m_Normal[1]), static_cast<float>(s->m_Normal[2]) } );
                Vec along = {};
                for (int k = 0; k < 3; ++k)
                    if (const Vec e = Sub( s[(k + 1) % 3].m_Position, s[k].m_Position ); Dot( e, e ) > Dot( along, along ))
                        along = e;
                const float off = Dot( along, normal );
                for (std::size_t j = 0; j < 3; ++j)
                    along[j] -= off * normal[j];
                chart.m_U = Unit( along );
                chart.m_V = Cross( normal, chart.m_U );
                float low[2] = { 1e9f, 1e9f }, high[2] = { -1e9f, -1e9f };
                flats.clear();
                queue.assign( 1, seed );
                taken[seed] = 2;
                for (std::size_t q = 0; q < queue.size(); ++q)
                {
                    const std::uint32_t n = queue[q];
                    const TrackVertex * v = &m_Track.m_Vertices[m_Faces[n]];
                    const float facing = (v->m_Normal[0] * normal[0] + v->m_Normal[1] * normal[1] + v->m_Normal[2] * normal[2]) / 127.0f;
                    bool fits = q == 0 || (facing > 0.80f && m_Fine[n] == m_Fine[seed]);
                    Flat flat = {};
                    float to_low[2] = { low[0], low[1] }, to_high[2] = { high[0], high[1] };
                    if (fits)
                    {
                        for (std::size_t k = 0; k < 3; ++k)
                        {
                            const Vec p = { v[k].m_Position[0], v[k].m_Position[1], v[k].m_Position[2] };
                            flat[k] = { Dot( p, chart.m_U ), Dot( p, chart.m_V ) };
                            for (std::size_t j = 0; j < 2; ++j)
                            {
                                to_low[j] = std::min( to_low[j], flat[k][j] );
                                to_high[j] = std::max( to_high[j], flat[k][j] );
                            }
                        }
                        const float most = static_cast<float>(LARGEST_CHART) * chart.m_Texel;
                        fits = q == 0 || (to_high[0] - to_low[0] <= most && to_high[1] - to_low[1] <= most);
                        // Apart from each other along one of their six sides.
                        for (std::size_t o = 0; o < flats.size() && fits; ++o)
                        {
                            bool apart = false;
                            for (int side = 0; side < 6 && !apart; ++side)
                            {
                                const Flat & t = side < 3 ? flat : flats[o];
                                const std::size_t k = static_cast<std::size_t>(side % 3), l = (k + 1) % 3;
                                const float nx = t[l][1] - t[k][1], ny = t[k][0] - t[l][0], length = std::max( std::hypot( nx, ny ), 1e-6f );
                                float ends[2][2] = { { 1e9f, -1e9f }, { 1e9f, -1e9f } };
                                for (std::size_t c = 0; c < 3; ++c)
                                    for (std::size_t which = 0; which < 2; ++which)
                                    {
                                        const auto & p = which == 0 ? flat[c] : flats[o][c];
                                        const float at = (p[0] * nx + p[1] * ny) / length;
                                        ends[which][0] = std::min( ends[which][0], at );
                                        ends[which][1] = std::max( ends[which][1], at );
                                    }
                                const float slack = 0.05f * chart.m_Texel;
                                apart = ends[0][0] >= ends[1][1] - slack || ends[1][0] >= ends[0][1] - slack;
                            }
                            fits = apart;
                        }
                    }
                    if (!fits)
                    {
                        taken[n] = 0;
                        continue;
                    }
                    taken[n] = 1;
                    flats.push_back( flat );
                    chart.m_Triangles.push_back( m_Faces[n] );
                    for (std::size_t j = 0; j < 2; ++j)
                    {
                        low[j] = to_low[j];
                        high[j] = to_high[j];
                    }
                    for (const std::uint32_t next : beside[n])
                        if (taken[next] == 0)
                        {
                            taken[next] = 2;
                            queue.push_back( next );
                        }
                }
                // One texel more on each side, for the soft lookup at the edges.
                const float longest = std::max( high[0] - low[0], high[1] - low[1] );
                chart.m_Texel = std::max( chart.m_Texel, longest / 1000.0f );
                for (std::size_t j = 0; j < 2; ++j)
                {
                    chart.m_From[j] = low[j] - 1.5f * chart.m_Texel;
                    chart.m_Size[j] = static_cast<std::uint32_t>(std::ceil( (high[j] - low[j]) / chart.m_Texel )) + 3;
                }
                for (const std::uint32_t first : chart.m_Triangles)
                    for (std::uint32_t k = 0; k < 3; ++k)
                    {
                        const TrackSources::Corner & corner = m_Sources.m_Corners[m_Sources.m_CornerOf[first + k]];
                        chart.m_Lamps = chart.m_Lamps || corner.m_Lamps[0] + corner.m_Lamps[1] + corner.m_Lamps[2] > 0.003f;
                        chart.m_Night = chart.m_Night || corner.m_Night[0] + corner.m_Night[1] + corner.m_Night[2] > 0.01f;
                    }
                m_Charts.push_back( std::move( chart ) );
            }
        }

        // Shelves: the charts with lamps first, then those with lamps at night only, among them the highest.
        bool Baker::Pack()
        {
            std::uint64_t used = 0;
            for (Chart & chart : m_Charts)
            {
                if (chart.m_Size[1] > chart.m_Size[0])
                {
                    std::swap( chart.m_U, chart.m_V );
                    std::swap( chart.m_From[0], chart.m_From[1] );
                    std::swap( chart.m_Size[0], chart.m_Size[1] );
                }
                used += static_cast<std::uint64_t>(chart.m_Size[0]) * chart.m_Size[1];
            }
            std::sort( m_Charts.begin(), m_Charts.end(), []( const Chart & a, const Chart & b )
            {
                if (a.Kind() != b.Kind())
                    return a.Kind() < b.Kind();
                return a.m_Size[1] != b.m_Size[1] ? a.m_Size[1] > b.m_Size[1] : a.m_Size[0] != b.m_Size[0] ? a.m_Size[0] > b.m_Size[0] : a.m_Triangles[0] < b.m_Triangles[0];
            } );
            std::uint32_t x = 0, y = 0, shelf = 0;
            int kind = m_Charts.empty() ? 2 : m_Charts.front().Kind();
            m_Out.m_LampHeight = m_Out.m_NightHeight = 0;
            for (Chart & chart : m_Charts)
            {
                if (x + chart.m_Size[0] > PICTURE_WIDTH || kind != chart.Kind())
                {
                    y += shelf;
                    x = shelf = 0;
                }
                if (kind < 1 && chart.Kind() >= 1)
                    m_Out.m_LampHeight = y;
                if (kind < 2 && chart.Kind() == 2)
                    m_Out.m_NightHeight = y;
                kind = chart.Kind();
                shelf = std::max( shelf, chart.m_Size[1] );
                chart.m_Place[0] = x;
                chart.m_Place[1] = y;
                x += chart.m_Size[0];
            }
            m_Out.m_Width = PICTURE_WIDTH;
            m_Out.m_Height = (y + shelf + 3) & ~3u;
            if (kind < 1)
                m_Out.m_LampHeight = m_Out.m_Height;
            if (kind < 2)
                m_Out.m_NightHeight = m_Out.m_Height;
            m_Out.m_Report.m_Charts = static_cast<std::uint32_t>(m_Charts.size());
            m_Out.m_Report.m_Used = used;
            return m_Out.m_Height <= 8192 && static_cast<std::uint64_t>(m_Out.m_Width) * m_Out.m_Height <= m_Settings.m_MostTexels;
        }

        // Where on the surface each texel lies. Those beside a triangle, up to two texels, take the nearest place on it.
        void Baker::Spread( const Chart & chart, std::vector<Texel> & texels ) const
        {
            const std::uint32_t width = chart.m_Size[0], height = chart.m_Size[1];
            texels.assign( static_cast<std::size_t>(width) * height, Texel{} );
            std::vector<float> off( texels.size(), 2.0f * 2.0f );
            for (const std::uint32_t first : chart.m_Triangles)
            {
                const TrackVertex * v = &m_Track.m_Vertices[first];
                float at[3][2], low[2] = { 1e9f, 1e9f }, high[2] = { -1e9f, -1e9f };
                for (int k = 0; k < 3; ++k)
                {
                    const Vec p = { v[k].m_Position[0], v[k].m_Position[1], v[k].m_Position[2] };
                    at[k][0] = (Dot( p, chart.m_U ) - chart.m_From[0]) / chart.m_Texel - 0.5f;
                    at[k][1] = (Dot( p, chart.m_V ) - chart.m_From[1]) / chart.m_Texel - 0.5f;
                    for (int j = 0; j < 2; ++j)
                    {
                        low[j] = std::min( low[j], at[k][j] );
                        high[j] = std::max( high[j], at[k][j] );
                    }
                }
                const float e[2] = { at[1][0] - at[0][0], at[1][1] - at[0][1] }, f[2] = { at[2][0] - at[0][0], at[2][1] - at[0][1] };
                const float det = e[0] * f[1] - e[1] * f[0];
                const auto from = [&]( int j ) { return static_cast<std::uint32_t>(std::max( std::floor( low[j] - 2.0f ), 0.0f )); };
                const auto to = [&]( int j ) { return std::min( static_cast<std::uint32_t>(std::max( std::ceil( high[j] + 2.0f ), 0.0f )), chart.m_Size[j] - 1 ); };
                for (std::uint32_t y = from( 1 ); y <= to( 1 ); ++y)
                    for (std::uint32_t x = from( 0 ); x <= to( 0 ); ++x)
                    {
                        const float p[2] = { static_cast<float>(x) - at[0][0], static_cast<float>(y) - at[0][1] };
                        float s = 0.0f, t = 0.0f, square = 1e9f;
                        if (std::abs( det ) > 1e-6f)
                        {
                            s = (p[0] * f[1] - p[1] * f[0]) / det;
                            t = (e[0] * p[1] - e[1] * p[0]) / det;
                            if (s >= 0.0f && t >= 0.0f && s + t <= 1.0f)
                                square = 0.0f;
                        }
                        if (square > 0.0f)
                            for (int k = 0; k < 3; ++k)
                            {
                                const float * a = at[k];
                                const float * b = at[(k + 1) % 3];
                                const float g[2] = { b[0] - a[0], b[1] - a[1] }, q[2] = { static_cast<float>(x) - a[0], static_cast<float>(y) - a[1] };
                                const float part = std::clamp( (g[0] * q[0] + g[1] * q[1]) / std::max( g[0] * g[0] + g[1] * g[1], 1e-9f ), 0.0f, 1.0f );
                                const float d = (q[0] - part * g[0]) * (q[0] - part * g[0]) + (q[1] - part * g[1]) * (q[1] - part * g[1]);
                                if (d < square)
                                {
                                    square = d;
                                    s = k == 0 ? part : k == 1 ? 1.0f - part : 0.0f;
                                    t = k == 0 ? 0.0f : k == 1 ? part : 1.0f - part;
                                }
                            }
                        Texel & texel = texels[static_cast<std::size_t>(y) * width + x];
                        if (float & best = off[static_cast<std::size_t>(y) * width + x]; square < best)
                        {
                            best = square;
                            texel.m_Triangle = first;
                            texel.m_Across[0] = s;
                            texel.m_Across[1] = t;
                        }
                    }
            }
        }

        // Light that comes along a ray, for a sky and a sun of 1.
        Seen Baker::Along( const Vec & origin, const Vec & to ) const
        {
            Seen seen;
            const TrackRays::Hit hit = m_Rays.Trace( origin.data(), to.data(), 0.01f, FAR_AWAY );
            seen.m_Id = hit.m_Id;
            seen.m_Away = hit.m_Away;
            seen.m_Share = hit.m_Share;
            seen.m_Back = hit.m_Back;
            if (hit.m_Id == TrackRays::NONE)
            {
                const bool up = to[1] > 0.0f;
                for (int b = 0; b < 3; ++b)
                {
                    seen.m_Sky[b] = up ? hit.m_Share : FAR_GROUND * hit.m_Share;
                    seen.m_Sun[b] = up ? 0.0f : FAR_GROUND * m_Sun[1] * hit.m_Share;
                }
                return seen;
            }
            if (hit.m_Back)
                return seen;
            const float part[3] = { 1.0f - hit.m_Across[0] - hit.m_Across[1], hit.m_Across[0], hit.m_Across[1] };
            const TrackSources::Corner * from[3];
            float straight = 0.0f, least = 1.0f, most = 0.0f;
            for (std::uint32_t k = 0; k < 3; ++k)
            {
                from[k] = &m_Sources.m_Corners[m_Sources.m_CornerOf[hit.m_Id + k]];
                straight += part[k] * from[k]->m_SunStraight;
                least = std::min( least, from[k]->m_SunStraight );
                most = std::max( most, from[k]->m_SunStraight );
            }
            // The edge of a shadow runs over the face: look whether the sun gets to this place.
            if (most - least > 0.15f && hit.m_Away < 40.0f)
            {
                const std::int8_t * n = m_Track.m_Vertices[hit.m_Id].m_Normal;
                Vec at;
                for (std::size_t j = 0; j < 3; ++j)
                    at[j] = origin[j] + hit.m_Away * to[j] + OFF_THE_FACE * n[j] / 127.0f;
                const float facing = (n[0] * m_Sun[0] + n[1] * m_Sun[1] + n[2] * m_Sun[2]) / 127.0f;
                straight = facing > 0.0f ? facing * m_Rays.Through( at.data(), m_Sun.data(), 0.01f, FAR_AWAY ) : 0.0f;
            }
            for (std::size_t b = 0; b < 3; ++b)
                for (std::size_t k = 0; k < 3; ++k)
                {
                    const float back = hit.m_Share * part[k] * from[k]->m_Albedo[b];
                    seen.m_Sky[b] += back * from[k]->m_Sky[b];
                    seen.m_Sun[b] += back * (from[k]->m_SunBack[b] + straight);
                    seen.m_Lamps[b] += back * from[k]->m_Lamps[b];
                    seen.m_Night[b] += back * from[k]->m_Night[b];
                }
            return seen;
        }

        // The rays of one texel.
        Value Baker::Gather( Texel & texel, std::uint32_t seed ) const
        {
            const TrackVertex * v = &m_Track.m_Vertices[texel.m_Triangle];
            const float share[3] = { 1.0f - texel.m_Across[0] - texel.m_Across[1], texel.m_Across[0], texel.m_Across[1] };
            const TrackSources::Corner * own[3];
            for (std::uint32_t k = 0; k < 3; ++k)
                own[k] = &m_Sources.m_Corners[m_Sources.m_CornerOf[texel.m_Triangle + k]];
            const Vec face = Unit( { static_cast<float>(v->m_Normal[0]), static_cast<float>(v->m_Normal[1]), static_cast<float>(v->m_Normal[2]) } );
            Vec normal = {}, origin = {}, middle = {};
            for (std::size_t j = 0; j < 3; ++j)
                for (std::size_t k = 0; k < 3; ++k)
                {
                    normal[j] += share[k] * v[k].m_Round[j];
                    origin[j] += share[k] * v[k].m_Position[j];
                    middle[j] += v[k].m_Position[j] / 3.0f;
                }
            normal = Unit( normal );
            if (Dot( normal, face ) < 0.3f)
                normal = face;
            // A little towards the middle of the triangle: at its edge the next wall begins.
            const Vec inward = Sub( middle.data(), origin.data() );
            const float inner = std::min( 0.05f / std::max( std::sqrt( Dot( inward, inward ) ), 1e-3f ), 1.0f );
            for (std::size_t j = 0; j < 3; ++j)
                origin[j] += inner * inward[j] + OFF_THE_FACE * face[j];
            const Vec side = Unit( std::abs( normal[1] ) < 0.9f ? Cross( { 0.0f, 1.0f, 0.0f }, normal ) : Cross( { 1.0f, 0.0f, 0.0f }, normal ) );
            const Vec other = Cross( normal, side );
            const float turn = static_cast<float>((seed * 2654435761u) >> 16) / 65536.0f * 6.2831853f, turn_x = std::cos( turn ), turn_y = std::sin( turn );

            struct Sum
            {
                float m_Sky[3] = {}, m_Sun[3] = {}, m_Lamps[3] = {}, m_Night[3] = {}, m_Weight = 0.0f;
            } all, wide; // wide: without the things close by
            float open = 0.0f, nearest = 1e9f, crowns_all = 0.0f, crowns_left = 0.0f;
            int backs = 0;
            for (const Vec & d : m_Directions)
            {
                const float x = d[0] * turn_x - d[1] * turn_y, y = d[0] * turn_y + d[1] * turn_x;
                Vec to;
                for (std::size_t j = 0; j < 3; ++j)
                    to[j] = x * side[j] + y * other[j] + d[2] * normal[j];
                if (Dot( to, face ) <= 0.01f)
                    continue;
                const Seen seen = Along( origin, to );
                float close = 0.0f;
                if (seen.m_Id == TrackRays::NONE)
                    open += to[1] > 0.0f ? seen.m_Share : 0.0f;
                else
                {
                    nearest = std::min( nearest, seen.m_Away );
                    close = std::max( 1.0f - seen.m_Away / m_Settings.m_CornerReach, 0.0f );
                    close *= close;
                    if (seen.m_Back && seen.m_Away < 2.0f)
                        ++backs;
                }
                const float bright = Grey( seen.m_Sky ) + Grey( seen.m_Sun );
                crowns_all += bright;
                crowns_left += bright * std::pow( seen.m_Share, CROWN_POWER );
                for (Sum * sum : { &all, &wide })
                {
                    const float weight = sum == &all ? 1.0f : 1.0f - close;
                    sum->m_Weight += weight;
                    for (int b = 0; b < 3; ++b)
                    {
                        sum->m_Sky[b] += weight * seen.m_Sky[b];
                        sum->m_Sun[b] += weight * seen.m_Sun[b];
                        sum->m_Lamps[b] += weight * seen.m_Lamps[b];
                        sum->m_Night[b] += weight * seen.m_Night[b];
                    }
                }
            }
            Value value;
            const float whole = std::max( all.m_Weight, 1.0f );
            texel.m_Near = nearest;
            texel.m_State = static_cast<float>(backs) > 0.25f * whole ? Texel::INSIDE : Texel::TRACED;
            value.m_Sky = open / whole;
            float roof = 0.0f, rest = 0.0f;
            for (std::size_t k = 0; k < 3; ++k)
            {
                roof += share[k] * own[k]->m_Roof;
                rest += share[k] * own[k]->m_Rest;
            }
            float with[3], without[3], lamps_with[3], lamps_without[3];
            const float some = 0.05f * whole; // nothing but things close by: then they are the light
            for (std::size_t b = 0; b < 3; ++b)
            {
                const auto mix = [&]( float a, float w ) { return (w + some * a / whole) / (wide.m_Weight + some); };
                const float sky_all = all.m_Sky[b] / whole, sun_all = all.m_Sun[b] / whole;
                const float sky_wide = mix( all.m_Sky[b], wide.m_Sky[b] ), sun_wide = mix( all.m_Sun[b], wide.m_Sun[b] );
                const auto together = [&]( float sky, float sun ) { return TrackSources::Together( m_Light.m_NewSky[b], sky, m_Light.m_NewSun[b], sun, roof ); };
                with[b] = together( sky_all, sun_all ) + rest * all.m_Weight / whole;
                without[b] = together( sky_wide, sun_wide ) + rest;
                lamps_with[b] = all.m_Lamps[b] / whole;
                lamps_without[b] = mix( all.m_Lamps[b], wide.m_Lamps[b] );
            }
            // Lit things close by may make it brighter than without them: then that is the light.
            const float grey_with = Grey( with ) + Grey( lamps_with ), grey_without = Grey( without ) + Grey( lamps_without );
            const float left = grey_with / std::max( grey_without, 1e-4f );
            value.m_Corner = std::min( left, 1.0f ) * std::max( crowns_all > 0.0f ? crowns_left / crowns_all : 1.0f, CROWN_LEAST );
            // From the ground itself on: a ray that starts later begins behind a wall close by, and the sun shone in along its foot.
            if (face[1] > 0.5f && Dot( face, m_Sun ) > 0.0f && m_Rays.Trace( origin.data(), m_Sun.data(), 0.01f, SHUT_REACH ).m_Id != TrackRays::NONE)
                value.m_Shut = 1.0f;
            for (int b = 0; b < 3; ++b)
            {
                value.m_Light[b] = left > 1.0f ? with[b] : without[b];
                value.m_Lamps[b] = left > 1.0f ? lamps_with[b] : lamps_without[b];
                value.m_Night[b] = (left > 1.0f ? all.m_Night[b] / whole : (wide.m_Night[b] + some * all.m_Night[b] / whole) / (wide.m_Weight + some));
            }
            const auto grey = [&]( const float (&with_all)[3], const float (&without_close)[3] )
            {
                return left > 1.0f ? Grey( with_all ) / whole : (Grey( without_close ) + some * Grey( with_all ) / whole) / (wide.m_Weight + some);
            };
            value.m_NightSky = std::pow( grey( all.m_Sky, wide.m_Sky ), SCREEN );
            value.m_NightMoon = grey( all.m_Sun, wide.m_Sun );
            return value;
        }

        // Rays every eighth texel, then finer where the light changes, something stands close by or the chart ends.
        void Baker::Fill( const Chart & chart, std::vector<Texel> & texels, std::uint64_t & traced )
        {
            const std::uint32_t width = chart.m_Size[0], height = chart.m_Size[1];
            const auto at = [&]( std::uint32_t x, std::uint32_t y ) -> Texel & { return texels[static_cast<std::size_t>(y) * width + x]; };
            const auto ask = [&]( std::uint32_t x, std::uint32_t y ) -> Texel &
            {
                Texel & texel = at( x, y );
                if (texel.m_Triangle != TrackRays::NONE && (texel.m_State == Texel::OPEN || texel.m_State == Texel::MIXED))
                {
                    texel.m_Value = Gather( texel, (chart.m_Place[0] + x) * 7919u + (chart.m_Place[1] + y) * 104729u );
                    ++traced;
                }
                return texel;
            };
            struct Cell
            {
                std::uint32_t x0, y0, x1, y1;
            };
            std::vector<Cell> cells;
            const std::uint32_t coarse = m_Settings.m_Refine ? 8 : 1;
            for (std::uint32_t y = 0; y + 1 < height; y += coarse)
                for (std::uint32_t x = 0; x + 1 < width; x += coarse)
                    cells.push_back( { x, y, std::min( x + coarse, width - 1 ), std::min( y + coarse, height - 1 ) } );
            while (!cells.empty())
            {
                if (m_Stop)
                    return;
                const Cell c = cells.back();
                cells.pop_back();
                // Beside the triangles: nothing to do.
                bool any = false;
                for (std::uint32_t y = c.y0; y <= c.y1 && !any; ++y)
                    for (std::uint32_t x = c.x0; x <= c.x1 && !any; ++x)
                        any = at( x, y ).m_Triangle != TrackRays::NONE;
                if (!any)
                    continue;
                const Texel * corner[4] = { &ask( c.x0, c.y0 ), &ask( c.x1, c.y0 ), &ask( c.x0, c.y1 ), &ask( c.x1, c.y1 ) };
                const std::uint32_t across = c.x1 - c.x0, down = c.y1 - c.y0;
                if (across <= 1 && down <= 1)
                    continue;
                bool even = true;
                float low[3] = { 1e9f, 1e9f, 1e9f }, high[3] = {}, least = 1e9f;
                const float size = static_cast<float>(std::max( across, down )) * chart.m_Texel;
                for (const Texel * one : corner)
                {
                    even = even && one->m_State == Texel::TRACED;
                    const float light[3] = { Grey( one->m_Value.m_Light ) + Grey( one->m_Value.m_Lamps ), one->m_Value.m_Corner, Grey( one->m_Value.m_Night ) };
                    for (int j = 0; j < 3; ++j)
                    {
                        low[j] = std::min( low[j], light[j] );
                        high[j] = std::max( high[j], light[j] );
                    }
                    least = std::min( least, one->m_Near );
                    even = even && one->m_Value.m_Shut == corner[0]->m_Value.m_Shut;
                }
                even = even && high[0] - low[0] < 0.05f * high[0] + 0.01f && high[1] - low[1] < 0.05f && high[2] - low[2] < 0.05f * high[2] + 0.02f && least > 1.5f * size;
                if (even)
                {
                    for (std::uint32_t y = c.y0; y <= c.y1; ++y)
                        for (std::uint32_t x = c.x0; x <= c.x1; ++x)
                        {
                            Texel & texel = at( x, y );
                            if (texel.m_State != Texel::OPEN || texel.m_Triangle == TrackRays::NONE)
                                continue;
                            const float s = across > 0 ? static_cast<float>(x - c.x0) / static_cast<float>(across) : 0.0f;
                            const float t = down > 0 ? static_cast<float>(y - c.y0) / static_cast<float>(down) : 0.0f;
                            const float share[4] = { (1.0f - s) * (1.0f - t), s * (1.0f - t), (1.0f - s) * t, s * t };
                            Value value;
                            value.m_Corner = 0.0f;
                            for (int k = 0; k < 4; ++k)
                            {
                                const Value & from = corner[k]->m_Value;
                                for (int b = 0; b < 3; ++b)
                                {
                                    value.m_Light[b] += share[k] * from.m_Light[b];
                                    value.m_Lamps[b] += share[k] * from.m_Lamps[b];
                                    value.m_Night[b] += share[k] * from.m_Night[b];
                                }
                                value.m_NightSky += share[k] * from.m_NightSky;
                                value.m_NightMoon += share[k] * from.m_NightMoon;
                                value.m_Corner += share[k] * from.m_Corner;
                                value.m_Sky += share[k] * from.m_Sky;
                                value.m_Shut += share[k] * from.m_Shut;
                            }
                            texel.m_Value = value;
                            texel.m_State = Texel::MIXED;
                        }
                    continue;
                }
                const std::uint32_t mx = across > 1 ? c.x0 + across / 2 : c.x1, my = down > 1 ? c.y0 + down / 2 : c.y1;
                cells.push_back( { c.x0, c.y0, mx, my } );
                if (across > 1)
                    cells.push_back( { mx, c.y0, c.x1, my } );
                if (down > 1)
                    cells.push_back( { c.x0, my, mx, c.y1 } );
                if (across > 1 && down > 1)
                    cells.push_back( { mx, my, c.x1, c.y1 } );
            }
        }

        // Takes the noise of the rays away, and gives the texels beside or within something the light of their neighbours.
        void Baker::Smooth( const Chart & chart, std::vector<Texel> & texels, std::vector<Texel> & other ) const
        {
            const int width = static_cast<int>(chart.m_Size[0]), height = static_cast<int>(chart.m_Size[1]);
            const auto good = []( const Texel & texel ) { return texel.m_State == Texel::TRACED || texel.m_State == Texel::MIXED; };
            const auto mean = [&]( int x, int y, bool corner, Value & value )
            {
                Value sum;
                sum.m_Corner = 0.0f;
                float weight = 0.0f;
                for (int dy = -1; dy <= 1; ++dy)
                    for (int dx = -1; dx <= 1; ++dx)
                    {
                        if (x + dx < 0 || y + dy < 0 || x + dx >= width || y + dy >= height)
                            continue;
                        const Texel & from = texels[static_cast<std::size_t>((y + dy) * width + x + dx)];
                        if (!good( from ))
                            continue;
                        const float share = (dx == 0 ? 2.0f : 1.0f) * (dy == 0 ? 2.0f : 1.0f);
                        weight += share;
                        for (int b = 0; b < 3; ++b)
                        {
                            sum.m_Light[b] += share * from.m_Value.m_Light[b];
                            sum.m_Lamps[b] += share * from.m_Value.m_Lamps[b];
                            sum.m_Night[b] += share * from.m_Value.m_Night[b];
                        }
                        sum.m_NightSky += share * from.m_Value.m_NightSky;
                        sum.m_NightMoon += share * from.m_Value.m_NightMoon;
                        sum.m_Corner += share * from.m_Value.m_Corner;
                        sum.m_Sky += share * from.m_Value.m_Sky;
                        sum.m_Shut += share * from.m_Value.m_Shut;
                    }
                if (weight <= 0.0f)
                    return false;
                for (int b = 0; b < 3; ++b)
                {
                    value.m_Light[b] = sum.m_Light[b] / weight;
                    value.m_Lamps[b] = sum.m_Lamps[b] / weight;
                    value.m_Night[b] = sum.m_Night[b] / weight;
                }
                value.m_NightSky = sum.m_NightSky / weight;
                value.m_NightMoon = sum.m_NightMoon / weight;
                if (corner)
                {
                    value.m_Corner = sum.m_Corner / weight;
                    value.m_Shut = sum.m_Shut / weight;
                }
                value.m_Sky = sum.m_Sky / weight;
                return true;
            };
            for (int round = 0; round < 3; ++round)
            {
                other = texels;
                for (int y = 0; y < height; ++y)
                    for (int x = 0; x < width; ++x)
                        if (Texel & texel = other[static_cast<std::size_t>(y * width + x)]; good( texel ))
                            mean( x, y, round == 0, texel.m_Value );
                texels.swap( other );
            }
            for (int round = 0; round < 6; ++round)
            {
                other = texels;
                bool more = false;
                for (int y = 0; y < height; ++y)
                    for (int x = 0; x < width; ++x)
                    {
                        Texel & texel = other[static_cast<std::size_t>(y * width + x)];
                        if (good( texel ))
                            continue;
                        if (mean( x, y, true, texel.m_Value ))
                            texel.m_State = Texel::MIXED;
                        else
                            more = true;
                    }
                texels.swap( other );
                if (!more)
                    break;
            }
        }

        void Baker::Store( const Chart & chart, const std::vector<Texel> & texels )
        {
            for (std::uint32_t y = 0; y < chart.m_Size[1]; ++y)
                for (std::uint32_t x = 0; x < chart.m_Size[0]; ++x)
                {
                    const Value & value = texels[static_cast<std::size_t>(y) * chart.m_Size[0] + x].m_Value;
                    const std::size_t to = static_cast<std::size_t>(chart.m_Place[1] + y) * m_Out.m_Width + chart.m_Place[0] + x;
                    m_Out.m_Light[to] = PackLight( value.m_Light, value.m_Shut );
                    if (chart.m_Lamps)
                        m_Out.m_LampLight[to] = PackLight( value.m_Lamps );
                    if (chart.Kind() < 2)
                        m_Out.m_NightLight[to] = PackLight( value.m_Night );
                    const auto byte = []( float share ) { return static_cast<std::uint32_t>(std::clamp( share, 0.0f, 1.0f ) * 255.0f + 0.5f); };
                    m_Out.m_Shade[to] = byte( value.m_Corner ) | byte( value.m_Sky ) << 8 | byte( value.m_NightSky ) << 16 | byte( std::sqrt( std::max( value.m_NightMoon, 0.0f ) ) ) << 24;
                }
            // The places of the corners: whole texels are at +0.5.
            for (const std::uint32_t first : chart.m_Triangles)
                for (std::uint32_t k = 0; k < 3; ++k)
                {
                    const float * p = m_Track.m_Vertices[first + k].m_Position;
                    const Vec place = { p[0], p[1], p[2] };
                    const float u = (Dot( place, chart.m_U ) - chart.m_From[0]) / chart.m_Texel + static_cast<float>(chart.m_Place[0]);
                    const float v = (Dot( place, chart.m_V ) - chart.m_From[1]) / chart.m_Texel + static_cast<float>(chart.m_Place[1]);
                    const auto pack = []( float value, std::uint32_t size )
                    {
                        return static_cast<std::uint32_t>(std::clamp( value / static_cast<float>(size) * 65535.0f + 0.5f, 0.0f, 65534.0f ));
                    };
                    m_Out.m_Places[first + k] = pack( u, m_Out.m_Width ) | pack( v, m_Out.m_Height ) << 16;
                }
        }

        std::uint32_t Baker::SideOf( const Chart & chart ) const
        {
            const std::int8_t * n = m_Track.m_Vertices[chart.m_Triangles[0]].m_Normal;
            const int size[3] = { std::abs( static_cast<int>(n[0]) ), std::abs( static_cast<int>(n[1]) ), std::abs( static_cast<int>(n[2]) ) };
            const std::uint32_t axis = size[1] >= size[0] && size[1] >= size[2] ? 1u : size[0] >= size[2] ? 0u : 2u;
            return axis * 2u + (n[axis] < 0 ? 1u : 0u);
        }

        void Baker::Compare( const Chart & chart, const std::vector<Texel> & texels, Cells & cells ) const
        {
            const std::uint32_t side = SideOf( chart );
            for (const Texel & texel : texels)
            {
                if (texel.m_Triangle == TrackRays::NONE || (texel.m_State != Texel::TRACED && texel.m_State != Texel::MIXED))
                    continue;
                const TrackVertex * v = &m_Track.m_Vertices[texel.m_Triangle];
                const float share[3] = { 1.0f - texel.m_Across[0] - texel.m_Across[1], texel.m_Across[0], texel.m_Across[1] };
                float want[3] = {}, at[3] = {};
                for (std::size_t k = 0; k < 3; ++k)
                    for (std::size_t j = 0; j < 3; ++j)
                    {
                        want[j] += share[k] * static_cast<float>(v[k].m_Sky[j]) / 200.0f;
                        at[j] += share[k] * v[k].m_Position[j] / MATCH_CELL;
                    }
                Cell & cell = cells[CellKey( static_cast<int>(std::floor( at[0] )), static_cast<int>(std::floor( at[1] )), static_cast<int>(std::floor( at[2] )), side )];
                const float area = chart.m_Texel * chart.m_Texel;
                cell.m_Weight += area;
                for (int b = 0; b < 3; ++b)
                {
                    cell.m_Want[b] += area * want[b];
                    cell.m_Have[b] += area * (texel.m_Value.m_Light[b] + texel.m_Value.m_Lamps[b]) * texel.m_Value.m_Corner;
                }
            }
        }

        // Trees and far away faces have the light of the corners, so over some 20 m the picture has to have the same light. The fine
        // spread within stays that of the rays.
        void Baker::Match( const Chart & chart, const Cells & cells )
        {
            const std::uint32_t side = SideOf( chart );
            const Vec away = Cross( chart.m_U, chart.m_V );
            float off = 0.0f;
            for (const std::uint32_t first : chart.m_Triangles)
                for (std::uint32_t k = 0; k < 3; ++k)
                {
                    const float * p = m_Track.m_Vertices[first + k].m_Position;
                    off += Dot( { p[0], p[1], p[2] }, away ) / static_cast<float>(3 * chart.m_Triangles.size());
                }
            constexpr std::uint32_t STEP = 4;
            const std::uint32_t across = (chart.m_Size[0] + STEP - 1) / STEP + 1, down = (chart.m_Size[1] + STEP - 1) / STEP + 1;
            std::vector<Vec> factors( static_cast<std::size_t>(across) * down, Vec{ 1.0f, 1.0f, 1.0f } );
            for (std::uint32_t y = 0; y < down; ++y)
                for (std::uint32_t x = 0; x < across; ++x)
                {
                    const float u = chart.m_From[0] + (static_cast<float>(x * STEP) + 0.5f) * chart.m_Texel, v = chart.m_From[1] + (static_cast<float>(y * STEP) + 0.5f) * chart.m_Texel;
                    float at[3];
                    int low[3];
                    for (std::size_t j = 0; j < 3; ++j)
                    {
                        at[j] = (u * chart.m_U[j] + v * chart.m_V[j] + off * away[j]) / MATCH_CELL - 0.5f;
                        low[j] = static_cast<int>(std::floor( at[j] ));
                    }
                    float want[3] = {}, have[3] = {}, weight = 0.0f;
                    for (int dx = -1; dx <= 2; ++dx)
                        for (int dy = -1; dy <= 2; ++dy)
                            for (int dz = -1; dz <= 2; ++dz)
                            {
                                const auto found = cells.find( CellKey( low[0] + dx, low[1] + dy, low[2] + dz, side ) );
                                if (found == cells.end())
                                    continue;
                                float share = 1.0f;
                                for (const float far_off : { at[0] - static_cast<float>(low[0] + dx), at[1] - static_cast<float>(low[1] + dy), at[2] - static_cast<float>(low[2] + dz) })
                                {
                                    const float t = std::max( 1.0f - std::abs( far_off ) * 0.5f, 0.0f ); // falls to 0 two cells away
                                    share *= t * t * (3.0f - 2.0f * t);
                                }
                                weight += share * found->second.m_Weight;
                                for (int b = 0; b < 3; ++b)
                                {
                                    want[b] += share * found->second.m_Want[b];
                                    have[b] += share * found->second.m_Have[b];
                                }
                            }
                    if (weight > 0.0f)
                        for (std::size_t b = 0; b < 3; ++b)
                            factors[static_cast<std::size_t>(y) * across + x][b] = std::clamp( (want[b] + 0.01f * weight) / (have[b] + 0.01f * weight), 0.5f, 2.0f );
                }
            for (std::uint32_t y = 0; y < chart.m_Size[1]; ++y)
                for (std::uint32_t x = 0; x < chart.m_Size[0]; ++x)
                {
                    const std::size_t to = static_cast<std::size_t>(chart.m_Place[1] + y) * m_Out.m_Width + chart.m_Place[0] + x, cell = static_cast<std::size_t>(y / STEP) * across + x / STEP;
                    const float s = static_cast<float>(x % STEP) / STEP, t = static_cast<float>(y % STEP) / STEP;
                    const auto scaled = [&]( std::uint32_t packed )
                    {
                        std::uint32_t result = packed & 0xC0000000u;
                        for (std::size_t b = 0; b < 3; ++b)
                        {
                            const float more = (1.0f - t) * ((1.0f - s) * factors[cell][b] + s * factors[cell + 1][b]) + t * ((1.0f - s) * factors[cell + across][b] + s * factors[cell + across + 1][b]);
                            result |= static_cast<std::uint32_t>(std::min( static_cast<float>(packed >> (10 * b) & 1023u) * std::sqrt( more ) + 0.5f, 1023.0f )) << (10 * b);
                        }
                        return result;
                    };
                    m_Out.m_Light[to] = scaled( m_Out.m_Light[to] );
                    if (chart.m_Lamps)
                        m_Out.m_LampLight[to] = scaled( m_Out.m_LampLight[to] );
                }
        }

        // The light on a car at places along the road, for all of its sides together.
        void Baker::Probes( const std::vector<Vec> & road )
        {
            constexpr int RAYS = 256;
            constexpr float HEIGHT = 0.8f; // metres over the ground
            // Up counts half, the four sides the other half.
            const Vec sides[5] = { { 0.0f, 1.0f, 0.0f }, { 1.0f, 0.0f, 0.0f }, { -1.0f, 0.0f, 0.0f }, { 0.0f, 0.0f, 1.0f }, { 0.0f, 0.0f, -1.0f } };
            const float counts[5] = { 0.5f, 0.125f, 0.125f, 0.125f, 0.125f };
            m_Out.m_Road = road;
            m_Out.PrepareRoad();
            m_Out.m_Probes.assign( road.size() * TrackBake::PROBES_ACROSS, {} );
            struct Found
            {
                float m_Light[3] = {}, m_Lamps[3] = {}, m_Night[3] = {};
                bool m_Good = false;
            };
            std::vector<Found> found( m_Out.m_Probes.size() );
            double before = 0.0, after = 0.0;
            for (std::size_t i = 0; i < road.size() && !m_Stop; ++i)
            {
                const Vec across = TrackBake::Across( road, i );
                for (int lane = 0; lane < TrackBake::PROBES_ACROSS; ++lane)
                {
                    const float off = static_cast<float>(lane - TrackBake::PROBES_ACROSS / 2) * TrackBake::PROBE_STEP;
                    Vec at = { road[i][0] + off * across[0], road[i][1] + 3.0f, road[i][2] + off * across[2] };
                    const Vec down = { 0.0f, -1.0f, 0.0f };
                    const TrackRays::Hit ground = m_Rays.Trace( at.data(), down.data(), 0.0f, 8.0f );
                    if (ground.m_Id == TrackRays::NONE || ground.m_Back)
                        continue;
                    at[1] += HEIGHT - ground.m_Away;
                    float sky[5][3] = {}, sun[5][3] = {}, lamps[5][3] = {}, night[5][3] = {}, weight[5] = {};
                    int backs = 0;
                    for (int r = 0; r < RAYS; ++r)
                    {
                        const float y = 1.0f - (static_cast<float>(r) + 0.5f) * 2.0f / RAYS, wide = std::sqrt( 1.0f - y * y ), angle = static_cast<float>(r) * 2.39996323f;
                        const Vec to = { wide * std::cos( angle ), y, wide * std::sin( angle ) };
                        const Seen seen = Along( at, to );
                        backs += seen.m_Back && seen.m_Away < 2.0f ? 1 : 0;
                        for (int n = 0; n < 5; ++n)
                        {
                            const float facing = std::max( Dot( to, sides[n] ), 0.0f );
                            weight[n] += facing;
                            for (int b = 0; b < 3; ++b)
                            {
                                sky[n][b] += facing * seen.m_Sky[b];
                                sun[n][b] += facing * seen.m_Sun[b];
                                lamps[n][b] += facing * seen.m_Lamps[b];
                            }
                        }
                    }
                    if (backs > RAYS / 5)
                        continue;
                    // The sun over the size of a car.
                    float visible = 0.0f;
                    for (const float dx : { -1.2f, 0.0f, 1.2f })
                        for (const float dz : { -1.2f, 0.0f, 1.2f })
                        {
                            const Vec from = { at[0] + dx, at[1], at[2] + dz };
                            visible += m_Rays.Through( from.data(), m_Sun.data(), 0.01f, FAR_AWAY ) / 9.0f;
                        }
                    for (const TrackLamp & lamp : m_Track.m_Lamps)
                    {
                        Vec to = Sub( lamp.m_Position, at.data() );
                        const float square = Dot( to, to ), far_part = square / (lamp.m_Reach * lamp.m_Reach), edge = 1.0f - far_part;
                        if (edge <= 0.0f || square < 1e-4f || std::max( { lamp.m_Colour[0], lamp.m_Colour[1], lamp.m_Colour[2], lamp.m_Night[0], lamp.m_Night[1], lamp.m_Night[2] } ) <= 0.01f)
                            continue;
                        const float away = std::sqrt( square );
                        to = Unit( to );
                        // The lamp itself hangs on something: not up to it.
                        const float seen = m_Rays.Through( at.data(), to.data(), 0.01f, std::max( away - 0.6f, 0.02f ) ) * edge * edge / (1.0f + 4.0f * far_part);
                        for (int n = 0; n < 5; ++n)
                            for (int b = 0; b < 3; ++b)
                            {
                                const float falls = weight[n] * seen * std::max( (Dot( to, sides[n] ) + 0.2f) / 1.2f, 0.0f );
                                lamps[n][b] += falls * lamp.m_Colour[b];
                                night[n][b] += falls * lamp.m_Night[b];
                            }
                    }
                    // Roof or not: from the ground there.
                    const float part[3] = { 1.0f - ground.m_Across[0] - ground.m_Across[1], ground.m_Across[0], ground.m_Across[1] };
                    float roof = 0.0f, rest = 0.0f, game = 0.0f;
                    for (std::uint32_t k = 0; k < 3; ++k)
                    {
                        const TrackSources::Corner & own = m_Sources.m_Corners[m_Sources.m_CornerOf[ground.m_Id + k]];
                        roof += part[k] * own.m_Roof;
                        rest += part[k] * own.m_Rest;
                        const std::uint32_t colour = m_Track.m_Vertices[ground.m_Id + k].m_Colour;
                        for (int b = 0; b < 3; ++b)
                            game += part[k] * static_cast<float>(colour >> (8 * b) & 0xFF) / 765.0f;
                    }
                    Found & out = found[i * TrackBake::PROBES_ACROSS + static_cast<std::size_t>(lane)];
                    out.m_Good = true;
                    for (int b = 0; b < 3; ++b)
                    {
                        out.m_Light[b] = rest;
                        for (int n = 0; n < 5; ++n)
                        {
                            out.m_Light[b] += counts[n] * (TrackSources::Together( m_Light.m_NewSky[b], sky[n][b] / weight[n], m_Light.m_NewSun[b], sun[n][b] / weight[n], roof ) +
                                m_Light.m_NewSun[b] * std::max( Dot( m_Sun, sides[n] ), 0.0f ) * visible);
                            out.m_Lamps[b] += counts[n] * lamps[n][b] / weight[n];
                            out.m_Night[b] += counts[n] * night[n][b] / weight[n];
                        }
                    }
                    if (lane == TrackBake::PROBES_ACROSS / 2)
                    {
                        before += game;
                        after += Grey( out.m_Light ) + Grey( out.m_Lamps );
                    }
                }
            }
            // All together as bright as the cars are in the game: there they have the colour of the road under them.
            const float scale = after > 0.0 ? std::clamp( static_cast<float>(before / after), 0.6f, 1.6f ) : 1.0f;
            m_Out.m_Report.m_ProbeScale = scale;
            for (std::size_t i = 0; i < road.size(); ++i)
                for (int lane = 0; lane < TrackBake::PROBES_ACROSS; ++lane)
                {
                    // A mean along the road; beside it, in a wall, that of the next lane towards the middle.
                    for (int from = lane, middle = TrackBake::PROBES_ACROSS / 2;; from += from < middle ? 1 : -1)
                    {
                        float light[3] = {}, lamps[3] = {}, night[3] = {}, sum = 0.0f;
                        for (std::size_t k = i > 0 ? i - 1 : 0; k <= std::min( i + 1, road.size() - 1 ); ++k)
                            if (const Found & one = found[k * TrackBake::PROBES_ACROSS + static_cast<std::size_t>(from)]; one.m_Good)
                            {
                                const float share = k == i ? 2.0f : 1.0f;
                                sum += share;
                                for (int b = 0; b < 3; ++b)
                                {
                                    light[b] += share * one.m_Light[b];
                                    lamps[b] += share * one.m_Lamps[b];
                                    night[b] += share * one.m_Night[b];
                                }
                            }
                        if (sum > 0.0f)
                        {
                            TrackBake::Probe & to = m_Out.m_Probes[i * TrackBake::PROBES_ACROSS + static_cast<std::size_t>(lane)];
                            for (int b = 0; b < 3; ++b)
                            {
                                light[b] *= scale / sum;
                                lamps[b] *= scale / sum;
                                night[b] /= sum;
                            }
                            to.m_Light = PackLight( light, 1.0f );
                            to.m_Lamps = PackLight( lamps, 1.0f );
                            to.m_Night = PackLight( night, 1.0f );
                            break;
                        }
                        if (from == middle)
                            break;
                    }
                }
        }

        bool Baker::Run( const std::vector<Vec> & road, const std::vector<std::uint32_t> & whole )
        {
            const auto start = std::chrono::steady_clock::now();
            m_Out = {};
            if (m_Sources.m_CornerOf.size() != m_Track.m_Vertices.size())
                return false;
            Collect( whole );
            Measure( road );
            float coarser = 1.0f;
            for (int attempt = 0;; ++attempt)
            {
                Cut( coarser );
                if (m_Stop || m_Charts.empty() || attempt == 6)
                    return false;
                if (Pack())
                    break;
                coarser *= std::clamp( std::sqrt( static_cast<float>(m_Out.m_Width) * static_cast<float>(m_Out.m_Height) / static_cast<float>(m_Settings.m_MostTexels) ), 1.05f, 2.0f );
            }
            m_Out.m_Report.m_Texel = m_Settings.m_Texel * coarser;
            const std::size_t texels = static_cast<std::size_t>(m_Out.m_Width) * m_Out.m_Height;
            m_Out.m_Light.assign( texels, 0 );
            m_Out.m_NightLight.assign( static_cast<std::size_t>(m_Out.m_Width) * m_Out.m_NightHeight, 0 );
            m_Out.m_Shade.assign( texels, 0xFF );
            m_Out.m_LampLight.assign( static_cast<std::size_t>(m_Out.m_Width) * m_Out.m_LampHeight, 0 );
            m_Out.m_Places.assign( m_Track.m_Vertices.size(), TrackBake::NO_PLACE );

            const int rays = std::clamp( m_Settings.m_Rays, 16, 1024 );
            for (int i = 0; i < rays; ++i)
            {
                const float part = (static_cast<float>(i) + 0.5f) / static_cast<float>(rays), angle = static_cast<float>(i) * 2.39996323f;
                m_Directions.push_back( { std::sqrt( part ) * std::cos( angle ), std::sqrt( part ) * std::sin( angle ), std::sqrt( 1.0f - part ) } );
            }

            Probes( road );
            std::atomic<std::size_t> next = 0;
            std::atomic<std::uint64_t> traced = 0;
            std::mutex lock;
            Cells all;
            const auto work = [&]
            {
                ::SetThreadPriority( ::GetCurrentThread(), THREAD_PRIORITY_LOWEST );
                std::vector<Texel> own, other;
                Cells cells;
                std::uint64_t mine = 0;
                for (std::size_t i = next++; i < m_Charts.size() && !m_Stop; i = next++)
                {
                    Spread( m_Charts[i], own );
                    Fill( m_Charts[i], own, mine );
                    Smooth( m_Charts[i], own, other );
                    Store( m_Charts[i], own );
                    Compare( m_Charts[i], own, cells );
                }
                traced += mine;
                const std::lock_guard<std::mutex> hold( lock );
                for (const auto & [key, cell] : cells)
                {
                    Cell & to = all[key];
                    to.m_Weight += cell.m_Weight;
                    for (int b = 0; b < 3; ++b)
                    {
                        to.m_Want[b] += cell.m_Want[b];
                        to.m_Have[b] += cell.m_Have[b];
                    }
                }
            };
            const auto match = [&]
            {
                ::SetThreadPriority( ::GetCurrentThread(), THREAD_PRIORITY_LOWEST );
                for (std::size_t i = next++; i < m_Charts.size() && !m_Stop; i = next++)
                    Match( m_Charts[i], all );
            };
            const auto run = [&]( const auto & task )
            {
                next = 0;
                // Out of memory on one of the threads: an exception that leaves a thread ends the game, so it is passed on from here.
                std::atomic<bool> failed = false;
                const auto safe = [&]
                {
                    try
                    {
                        task();
                    }
                    catch (const std::exception &)
                    {
                        failed = true;
                        next = m_Charts.size();
                    }
                };
                std::vector<std::thread> threads;
                try
                {
                    for (int i = 0; i < std::clamp( m_Settings.m_Threads, 1, 32 ); ++i)
                        threads.emplace_back( safe );
                }
                catch (const std::exception &) // no room for more threads: fewer do it
                {
                }
                if (threads.empty())
                    safe();
                for (std::thread & one : threads)
                    one.join();
                if (failed)
                    throw std::bad_alloc();
            };
            run( work );
            run( match );
            m_Out.m_NightPlaces.clear();
            for (const std::uint32_t first : m_Track.m_NightFrom)
                for (std::uint32_t k = 0; k < 3; ++k)
                    m_Out.m_NightPlaces.push_back( m_Out.m_Places[first + k] );
            m_Out.m_Report.m_Traced = traced;
            m_Out.m_Report.m_Rays = traced * static_cast<std::uint64_t>(rays);
            m_Out.m_Report.m_Seconds = std::chrono::duration<float>( std::chrono::steady_clock::now() - start ).count();
            return !m_Stop;
        }
    }

    std::array<float, 3> TrackBake::Across( const std::vector<std::array<float, 3>> & road, std::size_t i )
    {
        const std::array<float, 3> & a = road[i > 0 ? i - 1 : i];
        const std::array<float, 3> & b = road[i + 1 < road.size() ? i + 1 : i];
        const float x = b[0] - a[0], z = b[2] - a[2], size = std::max( std::hypot( x, z ), 1e-3f );
        return { z / size, 0.0f, -x / size };
    }

    // Between the four probes around; the nearest piece of the road counts.
    constexpr std::size_t STRETCH = 32;

    void TrackBake::PrepareRoad()
    {
        m_Stretches.clear();
        for (std::size_t from = 0; from + 1 < m_Road.size(); from += STRETCH)
        {
            const std::size_t to = std::min( from + STRETCH, m_Road.size() - 1 );
            float least[2] = { 1e9f, 1e9f }, most[2] = { -1e9f, -1e9f };
            for (std::size_t i = from; i <= to; ++i)
                for (int k = 0; k < 2; ++k)
                {
                    least[k] = std::min( least[k], m_Road[i][k * 2] );
                    most[k] = std::max( most[k], m_Road[i][k * 2] );
                }
            m_Stretches.push_back( { (least[0] + most[0]) * 0.5f, (least[1] + most[1]) * 0.5f, std::hypot( most[0] - least[0], most[1] - least[1] ) * 0.5f } );
        }
    }

    float TrackBake::LightAt( const float place[3], float light[3], float lamps[3], float night[3] ) const
    {
        float best = 1e9f, along = 0.0f;
        std::size_t piece = 0;
        for (std::size_t i = 0; i + 1 < m_Road.size(); ++i)
        {
            if (i % STRETCH == 0 && i / STRETCH < m_Stretches.size())
            {
                const std::array<float, 3> & stretch = m_Stretches[i / STRETCH];
                const float x = place[0] - stretch[0], z = place[2] - stretch[1], reach = stretch[2] + 2.0f * PROBE_STEP * static_cast<float>(PROBES_ACROSS / 2) + 1.0f;
                if (x * x + z * z > reach * reach)
                {
                    i += STRETCH - 1; // too far away to count
                    continue;
                }
            }
            const std::array<float, 3> & a = m_Road[i];
            const std::array<float, 3> & b = m_Road[i + 1];
            const float d[3] = { b[0] - a[0], b[1] - a[1], b[2] - a[2] }, e[3] = { place[0] - a[0], place[1] - a[1], place[2] - a[2] };
            const float size = d[0] * d[0] + d[2] * d[2];
            if (size < 1e-3f || size > 900.0f) // where the list goes on somewhere else
                continue;
            const float t = std::clamp( (d[0] * e[0] + d[2] * e[2]) / size, 0.0f, 1.0f );
            const float x = e[0] - t * d[0], y = e[1] - t * d[1], z = e[2] - t * d[2];
            // Another road above or below is far away.
            if (const float away = x * x + z * z + 9.0f * y * y; away < best)
            {
                best = away;
                along = t;
                piece = i;
            }
        }
        const float off = std::sqrt( best );
        constexpr float EDGE = PROBE_STEP * static_cast<float>(PROBES_ACROSS / 2);
        if (off >= 2.0f * EDGE || m_Probes.size() != m_Road.size() * PROBES_ACROSS)
            return 0.0f;
        float sum = 0.0f;
        std::fill_n( light, 3, 0.0f );
        std::fill_n( lamps, 3, 0.0f );
        std::fill_n( night, 3, 0.0f );
        for (std::size_t k = 0; k < 2; ++k)
        {
            const std::size_t i = piece + k;
            const std::array<float, 3> across = Across( m_Road, i );
            const float lane = std::clamp( ((place[0] - m_Road[i][0]) * across[0] + (place[2] - m_Road[i][2]) * across[2] + EDGE) / PROBE_STEP, 0.0f, static_cast<float>(PROBES_ACROSS - 1) );
            const auto first = std::min( static_cast<std::size_t>(lane), static_cast<std::size_t>(PROBES_ACROSS - 2) );
            for (std::size_t j = 0; j < 2; ++j)
            {
                const Probe & probe = m_Probes[i * PROBES_ACROSS + first + j];
                const float part = lane - static_cast<float>(first), share = (k == 0 ? 1.0f - along : along) * (j == 0 ? 1.0f - part : part);
                if (probe.m_Light == 0)
                    continue;
                sum += share;
                for (int b = 0; b < 3; ++b)
                {
                    const auto open = [&]( std::uint32_t packed )
                    {
                        const float root = static_cast<float>(packed >> (10 * b) & 1023) / 1023.0f;
                        return root * root * LIGHT_RANGE;
                    };
                    light[b] += share * open( probe.m_Light );
                    lamps[b] += share * open( probe.m_Lamps );
                    night[b] += share * open( probe.m_Night );
                }
            }
        }
        if (sum <= 0.0f)
            return 0.0f;
        for (int b = 0; b < 3; ++b)
        {
            light[b] /= sum;
            lamps[b] /= sum;
            night[b] /= sum;
        }
        return std::min( std::min( 2.0f - off / EDGE, 1.0f ), sum * 4.0f );
    }

    bool BakeTrack( const TrackGeometry & track, const SunLight & light, const TrackSources & sources, const std::vector<std::array<float, 3>> & road,
        const std::vector<std::uint32_t> & whole, const BakeSettings & settings, const std::atomic<bool> & stop, TrackBake & out )
    {
        return Baker( track, light, sources, settings, stop, out ).Run( road, whole );
    }
}
