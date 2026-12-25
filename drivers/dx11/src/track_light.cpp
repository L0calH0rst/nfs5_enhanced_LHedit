#include "track_light.h"

#include <algorithm>
#include <cmath>
#include <cstddef>

namespace dx11z
{
    namespace
    {
        constexpr float SAMPLE = 4.0f; // metres between the samples on a triangle
        constexpr float STOREY = 3.0f; // metres without a surface that part two layers
        constexpr int LARGEST = 1024; // cells along a side, larger cells beyond that

        struct Sample
        {
            std::uint32_t m_Cell;
            float m_Height;
            float m_Weight;
            float m_Light[3];
        };

        std::int16_t Pack( float value )
        {
            return static_cast<std::int16_t>(std::lround( std::clamp( value, -32766.0f, 32767.0f ) ));
        }

        // Never quite black: the shader takes black for 'no map there'.
        std::int16_t PackLight( float value )
        {
            return Pack( std::clamp( value, 0.004f, 1.0f ) * 32767.0f );
        }

        struct Sum
        {
            float m_Light[3] = {};
            float m_Height = 0.0f;
            float m_Weight = 0.0f;

            void Add( const float light[3], float height, float weight )
            {
                for (int c = 0; c < 3; ++c)
                    m_Light[c] += light[c] * weight;
                m_Height += height * weight;
                m_Weight += weight;
            }
        };
    }

    bool BuildTrackLight( const TrackGeometry & track, TrackLight & out, const std::vector<std::array<float, 3>> * light_of )
    {
        out = {};
        const std::size_t count = track.m_SolidVertices;
        if (count < 3 || count > track.m_Vertices.size())
            return false;
        float low[2] = { 1e9f, 1e9f }, high[2] = { -1e9f, -1e9f };
        for (std::size_t i = 0; i < count; ++i)
            for (int j = 0; j < 2; ++j)
            {
                low[j] = std::min( low[j], track.m_Vertices[i].m_Position[j * 2] );
                high[j] = std::max( high[j], track.m_Vertices[i].m_Position[j * 2] );
            }
        const float side = std::max( high[0] - low[0], high[1] - low[1] );
        if (!(side > 1.0f && side < 1e6f))
            return false;
        out.m_CellSize = std::max( 8.0f, side / static_cast<float>(LARGEST - 2) );
        out.m_Width = static_cast<int>((high[0] - low[0]) / out.m_CellSize) + 2;
        out.m_Height = static_cast<int>((high[1] - low[1]) / out.m_CellSize) + 2;
        for (int j = 0; j < 2; ++j)
            out.m_Origin[j] = low[j] - 0.5f * out.m_CellSize;
        const std::size_t cells = static_cast<std::size_t>(out.m_Width) * static_cast<std::size_t>(out.m_Height);

        // Ground: faces that point up, sampled evenly over their area.
        std::vector<Sample> samples;
        samples.reserve( count );
        Sum whole;
        for (std::size_t i = 0; i + 2 < count; i += 3)
        {
            const TrackVertex * v = &track.m_Vertices[i];
            if (v->m_Normal[1] < 89) // 45 degrees
                continue;
            float e[2][3], longest = 0.0f;
            for (int j = 0; j < 3; ++j)
            {
                e[0][j] = v[1].m_Position[j] - v[0].m_Position[j];
                e[1][j] = v[2].m_Position[j] - v[0].m_Position[j];
            }
            for (int k = 0; k < 3; ++k)
                longest = std::max( longest, std::hypot( v[(k + 1) % 3].m_Position[0] - v[k].m_Position[0], v[(k + 1) % 3].m_Position[2] - v[k].m_Position[2] ) );
            const float area = 0.5f * std::abs( e[0][0] * e[1][2] - e[0][2] * e[1][0] ); // seen from above
            const int steps = std::clamp( static_cast<int>(longest / SAMPLE) + 1, 1, 64 );
            const float weight = area / static_cast<float>(steps * steps);
            float light[3][3];
            for (int k = 0; k < 3; ++k)
                for (int c = 0; c < 3; ++c)
                    light[k][c] = light_of != nullptr ? (*light_of)[i + static_cast<std::size_t>(k)][static_cast<std::size_t>(c)] : static_cast<float>(v[k].m_Colour >> (16 - 8 * c) & 255) / 255.0f;
            // Middles of the steps x steps small triangles.
            for (int a = 0; a < steps; ++a)
                for (int b = 0; b < steps - a; ++b)
                    for (int half = 0; half < (a + b < steps - 1 ? 2 : 1); ++half)
                    {
                        const float shift = half == 0 ? 1.0f / 3.0f : 2.0f / 3.0f;
                        const float p = (static_cast<float>(a) + shift) / static_cast<float>(steps);
                        const float q = (static_cast<float>(b) + shift) / static_cast<float>(steps);
                        const float r = 1.0f - p - q;
                        float at[3];
                        Sample sample;
                        for (int j = 0; j < 3; ++j)
                        {
                            at[j] = r * v[0].m_Position[j] + p * v[1].m_Position[j] + q * v[2].m_Position[j];
                            sample.m_Light[j] = r * light[0][j] + p * light[1][j] + q * light[2][j];
                        }
                        const int x = std::clamp( static_cast<int>((at[0] - out.m_Origin[0]) / out.m_CellSize), 0, out.m_Width - 1 );
                        const int y = std::clamp( static_cast<int>((at[2] - out.m_Origin[1]) / out.m_CellSize), 0, out.m_Height - 1 );
                        sample.m_Cell = static_cast<std::uint32_t>(y * out.m_Width + x);
                        sample.m_Height = at[1];
                        sample.m_Weight = weight + 1e-6f;
                        samples.push_back( sample );
                        whole.Add( sample.m_Light, 0.0f, sample.m_Weight );
                    }
        }
        if (samples.empty())
            return false;
        std::sort( samples.begin(), samples.end(), []( const Sample & a, const Sample & b )
            { return a.m_Cell != b.m_Cell ? a.m_Cell < b.m_Cell : a.m_Height < b.m_Height; } );

        // Per cell the surfaces from below; what lies above the last layer goes into it.
        std::vector<Sum> sums( cells * TrackLight::LAYERS );
        for (std::size_t i = 0; i < samples.size();)
        {
            const std::uint32_t cell = samples[i].m_Cell;
            int layer = 0;
            float last = samples[i].m_Height;
            for (; i < samples.size() && samples[i].m_Cell == cell; ++i)
            {
                if (samples[i].m_Height > last + STOREY && layer + 1 < TrackLight::LAYERS)
                    ++layer;
                last = samples[i].m_Height;
                sums[cells * static_cast<std::size_t>(layer) + cell].Add( samples[i].m_Light, samples[i].m_Height, samples[i].m_Weight );
            }
        }

        TrackLight::Cell empty;
        for (int c = 0; c < 3; ++c)
            empty.m_Light[c] = PackLight( whole.m_Light[c] / whole.m_Weight );
        empty.m_Height = TrackLight::UNUSED;
        out.m_Cells.assign( cells * TrackLight::LAYERS, empty );
        // A little softer: each surface with the ones at about its height in the cells around it. Light in the air comes from
        // all sides, and one dark corner of a road must not show in the smoke.
        for (int y = 0; y < out.m_Height; ++y)
            for (int x = 0; x < out.m_Width; ++x)
                for (int layer = 0; layer < TrackLight::LAYERS; ++layer)
                {
                    const std::size_t at = cells * static_cast<std::size_t>(layer) + static_cast<std::size_t>(y * out.m_Width + x);
                    if (sums[at].m_Weight <= 0.0f)
                        continue;
                    const float height = sums[at].m_Height / sums[at].m_Weight;
                    Sum sum;
                    for (int dy = -1; dy <= 1; ++dy)
                        for (int dx = -1; dx <= 1; ++dx)
                        {
                            if (x + dx < 0 || x + dx >= out.m_Width || y + dy < 0 || y + dy >= out.m_Height)
                                continue;
                            const float share = (dx == 0 ? 2.0f : 1.0f) * (dy == 0 ? 2.0f : 1.0f);
                            for (int other = 0; other < TrackLight::LAYERS; ++other)
                            {
                                const Sum & from = sums[cells * static_cast<std::size_t>(other) + static_cast<std::size_t>((y + dy) * out.m_Width + x + dx)];
                                if (from.m_Weight <= 0.0f)
                                    continue;
                                const float off = from.m_Height / from.m_Weight - height;
                                if (std::abs( off ) > STOREY)
                                    continue;
                                for (int c = 0; c < 3; ++c)
                                    sum.m_Light[c] += from.m_Light[c] * share;
                                sum.m_Weight += from.m_Weight * share;
                            }
                        }
                    for (int c = 0; c < 3; ++c)
                        out.m_Cells[at].m_Light[c] = PackLight( sum.m_Light[c] / sum.m_Weight );
                    out.m_Cells[at].m_Height = Pack( height * 10.0f );
                }
        return true;
    }

    void LightAt( const TrackLight & map, const float place[3], float light[3] )
    {
        light[0] = light[1] = light[2] = 1.0f;
        if (map.m_Cells.empty())
            return;
        const float x = (place[0] - map.m_Origin[0]) / map.m_CellSize - 0.5f, y = (place[2] - map.m_Origin[1]) / map.m_CellSize - 0.5f;
        const float x0 = std::floor( x ), y0 = std::floor( y );
        float sum[4] = {};
        for (int o = 0; o < 4; ++o)
        {
            const int cx = std::clamp( static_cast<int>(x0) + (o & 1), 0, map.m_Width - 1 ), cy = std::clamp( static_cast<int>(y0) + (o >> 1), 0, map.m_Height - 1 );
            const TrackLight::Cell * cell = &map.m_Cells[static_cast<std::size_t>(cy * map.m_Width + cx)];
            for (int layer = 1; layer < TrackLight::LAYERS; ++layer)
            {
                const TrackLight::Cell & above = map.m_Cells[static_cast<std::size_t>((layer * map.m_Height + cy) * map.m_Width + cx)];
                if (above.m_Height != TrackLight::UNUSED && above.m_Height * 0.1f < place[1] + 1.5f)
                    cell = &above;
            }
            const float off = std::max( std::abs( place[1] - cell->m_Height * 0.1f ) - 3.0f, 0.0f );
            const float weight = (((o & 1) != 0 ? x - x0 : 1.0f - x + x0) * ((o >> 1) != 0 ? y - y0 : 1.0f - y + y0) + 1e-3f) / (1.0f + off * off);
            for (int c = 0; c < 3; ++c)
                sum[c] += cell->m_Light[c] / 32767.0f * weight;
            sum[3] += weight;
        }
        for (int c = 0; c < 3; ++c)
            light[c] = sum[c] / sum[3];
    }
}
