#include "loose_light.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <vector>

namespace dx11z
{
    namespace
    {
        struct ShaderConstants // LooseConstants in shaders_scene.h
        {
            float m_WorldOfPixel[16];
            float m_MapOfWorld[2][16];
            float m_Cells[4]; // x, z of the first cell, 1 / size of a cell, 1 = night
            float m_Sun[4]; // place, w what the clouds leave of it
            float m_SunColour[4]; // w share of the new light
            float m_Sky[4]; // sky in the open; at night the colour of the night, w its brightness by day
            float m_Night[4]; // x share of the moon, y its light, z strength of the lamps
            float m_Texel[4]; // metres per texel of the two maps, z texels along a side, w colour power of the lamps
        };
        static_assert( sizeof( ShaderConstants ) % 16 == 0 );

        float Grey( const float c[3] ) { return 0.30f * c[0] + 0.59f * c[1] + 0.11f * c[2]; }

        bool Upload( ID3D11Device * device, const std::vector<const TrackLight *> & maps, ComPtr<ID3D11ShaderResourceView> & view )
        {
            D3D11_TEXTURE2D_DESC desc = {};
            desc.Width = static_cast<UINT>(maps[0]->m_Width);
            desc.Height = static_cast<UINT>(maps[0]->m_Height);
            desc.MipLevels = 1;
            desc.ArraySize = static_cast<UINT>(maps.size()) * TrackLight::LAYERS;
            desc.Format = DXGI_FORMAT_R16G16B16A16_SNORM;
            desc.SampleDesc.Count = 1;
            desc.Usage = D3D11_USAGE_IMMUTABLE;
            desc.BindFlags = D3D11_BIND_SHADER_RESOURCE;
            std::vector<D3D11_SUBRESOURCE_DATA> data;
            for (const TrackLight * map : maps)
                for (std::size_t layer = 0; layer < TrackLight::LAYERS; ++layer)
                    data.push_back( { map->m_Cells.data() + layer * desc.Width * desc.Height, static_cast<UINT>(desc.Width * sizeof( TrackLight::Cell )), 0 } );
            ComPtr<ID3D11Texture2D> texture;
            view.Reset();
            return SUCCEEDED( device->CreateTexture2D( &desc, data.data(), texture.Put() ) ) && SUCCEEDED( device->CreateShaderResourceView( texture.Get(), nullptr, view.Put() ) );
        }
    }

    bool LooseLight::Build( const TrackGeometry & track, const SunLight & light, Maps & out )
    {
        const std::size_t count = track.m_SolidVertices;
        if (track.m_Around.size() < count || track.m_NightAround.size() < count)
            return false;
        std::vector<std::array<float, 3>> ground( track.m_Around.begin(), track.m_Around.begin() + static_cast<std::ptrdiff_t>(count) );
        for (std::size_t i = 0; i < count; ++i)
        {
            const TrackVertex & v = track.m_Vertices[i];
            float facing = 0.0f, length = 0.0f;
            for (int j = 0; j < 3; ++j)
            {
                const float to_sun = light.m_Position[j] - v.m_Position[j];
                facing += to_sun * v.m_Round[j] / 127.0f;
                length += to_sun * to_sun;
            }
            facing = std::max( facing / std::sqrt( std::max( length, 1.0f ) ), 0.0f ) * v.m_Normal[3] / 127.0f;
            for (std::size_t b = 0; b < 3; ++b)
                ground[i][b] += facing * light.m_NewSun[b];
            const float brightest = std::max( { ground[i][0], ground[i][1], ground[i][2] } );
            if (brightest > 0.8f) // as LightPS
                for (float & one : ground[i])
                    one *= (1.1f - 0.3f * std::exp( (0.8f - brightest) / 0.3f )) / brightest;
        }
        return BuildTrackLight( track, out.m_Around, &track.m_Around ) && BuildTrackLight( track, out.m_Night, &track.m_NightAround ) && BuildTrackLight( track, out.m_Ground, &ground );
    }

    bool LooseLight::SetMaps( ID3D11Device * device, const Maps & maps )
    {
        m_Around.Reset();
        m_Ground.Reset();
        if (maps.m_Around.m_Cells.empty() || maps.m_Night.m_Cells.size() != maps.m_Around.m_Cells.size())
            return false;
        std::copy_n( maps.m_Around.m_Origin, 2, m_Origin );
        m_CellSize = maps.m_Around.m_CellSize;
        if (!m_Constants)
        {
            D3D11_BUFFER_DESC desc = {};
            desc.ByteWidth = sizeof( ShaderConstants );
            desc.Usage = D3D11_USAGE_DYNAMIC;
            desc.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
            desc.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
            if (FAILED( device->CreateBuffer( &desc, nullptr, m_Constants.Put() ) ))
                return false;
        }
        return Upload( device, { &maps.m_Ground }, m_Ground ) && Upload( device, { &maps.m_Around, &maps.m_Night }, m_Around );
    }

    bool LooseLight::Update( ID3D11DeviceContext * context, const SunShadow & sun, const SunShadow::View & view, bool night, UINT width, UINT height )
    {
        if (!m_Around || !m_Constants || width == 0 || height == 0)
            return false;
        ShaderConstants c = {};
        // Pixel -> clip (x, y, w) -> world: the three columns of the view matrix turned round.
        const float * m = view.m_ClipOfWorld;
        const double n[3][3] = { { m[0], m[1], m[3] }, { m[4], m[5], m[7] }, { m[8], m[9], m[11] } }, t[3] = { m[12], m[13], m[15] };
        const double det = n[0][0] * (n[1][1] * n[2][2] - n[1][2] * n[2][1]) - n[0][1] * (n[1][0] * n[2][2] - n[1][2] * n[2][0]) + n[0][2] * (n[1][0] * n[2][1] - n[1][1] * n[2][0]);
        if (std::abs( det ) < 1e-12)
            return false;
        double inverse[3][3];
        for (int r = 0; r < 3; ++r)
            for (int k = 0; k < 3; ++k)
            {
                const int r1 = (k + 1) % 3, r2 = (k + 2) % 3, k1 = (r + 1) % 3, k2 = (r + 2) % 3;
                inverse[r][k] = (n[r1][k1] * n[r2][k2] - n[r1][k2] * n[r2][k1]) / det;
            }
        const double pixel[4][3] = { { 2.0 / width, 0.0, 0.0 }, { 0.0, -2.0 / height, 0.0 }, { -1.0, 1.0, 1.0 }, { -t[0], -t[1], -t[2] } };
        for (int r = 0; r < 4; ++r)
            for (int k = 0; k < 3; ++k)
                c.m_WorldOfPixel[r * 4 + k] = static_cast<float>(pixel[r][0] * inverse[0][k] + pixel[r][1] * inverse[1][k] + pixel[r][2] * inverse[2][k]);
        const SunLight & light = sun.Light();
        const SunShadow::Settings & settings = sun.Set();
        for (int i = 0; i < 2; ++i)
            std::memcpy( c.m_MapOfWorld[i], sun.MapOfWorld( i ), 64 );
        c.m_Cells[0] = m_Origin[0];
        c.m_Cells[1] = m_Origin[1];
        c.m_Cells[2] = 1.0f / m_CellSize;
        c.m_Cells[3] = night ? 1.0f : 0.0f;
        std::copy_n( light.m_Position, 3, c.m_Sun );
        std::copy_n( light.m_NewSun, 3, c.m_SunColour );
        for (int i = 0; i < 3; ++i)
            c.m_Sky[i] = night ? 0.66f * view.m_Night[i] : light.m_NewSky[i]; // LEVEL in sun_shadow.cpp
        c.m_Sun[3] = view.m_Weather;
        c.m_SunColour[3] = night ? settings.m_Night : settings.m_NewLight;
        c.m_Sky[3] = std::max( Grey( light.m_NewSky ), 1e-3f );
        const float up = light.m_Position[1] / std::max( std::hypot( light.m_Position[0], light.m_Position[1], light.m_Position[2] ), 1.0f );
        c.m_Night[0] = settings.m_Moon;
        c.m_Night[1] = 1.0f / std::max( up, 0.5f );
        c.m_Night[2] = settings.m_LampNight;
        c.m_Texel[0] = settings.m_NearSpan / static_cast<float>(settings.m_MapSize);
        c.m_Texel[1] = settings.m_FarSpan / static_cast<float>(settings.m_MapSize);
        c.m_Texel[2] = static_cast<float>(settings.m_MapSize);
        c.m_Texel[3] = settings.m_LampColour;
        D3D11_MAPPED_SUBRESOURCE mapped = {};
        if (FAILED( context->Map( m_Constants.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped ) ))
            return false;
        std::memcpy( mapped.pData, &c, sizeof( c ) );
        context->Unmap( m_Constants.Get(), 0 );
        return true;
    }
}
