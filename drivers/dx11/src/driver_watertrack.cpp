// driver_watertrack.cpp – The scenery of the track mirrored in the water ('[Water] ReflectionTrack').
// The game draws only what is in the frame, and the mirrored scene is made of those draws: looking down, everything above the
// top edge of the frame was missing in the water. Here the whole fixed scenery is mirrored first, from the container of the
// track, and the draws of the game go over it; where they end at the edge of the frame they fade into it.
// Part of the Driver class (driver.h); shared helpers are in driver_internal.h.

#include "driver_internal.h"

#include "shaders_reflect.h"
#include "track_geometry.h"

namespace dx11z
{
    namespace
    {
        constexpr std::uintptr_t TRACK_WORLD = 0x00628960; // as in driver_sunshadow.cpp: +0 path, +4 its container

        // The front part of TrackVertex, all this pass needs.
        struct WaterVertex
        {
            float m_Position[3];
            float m_Uv[2];
            std::uint32_t m_Colour;
        };
        static_assert( sizeof( WaterVertex ) == 24 && offsetof( TrackVertex, m_Uv ) == 12 && offsetof( TrackVertex, m_Colour ) == 20 );

        // 'WaterTrack' in shaders::WATER_TRACK.
        struct WaterTrackConstants
        {
            float m_ClipOfWorld[16]; // world -> mirrored -> SV_Position
            float m_Plane[4]; // the water in the world
            float m_Grade[4]; // rgb night and storm factor of the world, w far plane (0 = none)
            float m_FogColour[4]; // w: storm exponent
            float m_Fog[4]; // start, end, density, mode (-1 none)
            float m_Depth[4]; // x A n, y A - 1 of the depth of the game, z desaturation of the snow
            float m_Snow[4]; // rgb, w amount
            float m_FogTable[256];
        };

        // The reader walks through the memory of the game: a broken pointer must not end the race.
        bool GuardedReadWaterTrack( const std::uint8_t * container, TrackGeometry & out )
        {
            __try
            {
                return ReadTrackGeometry( container, nullptr, out );
            }
            __except (EXCEPTION_EXECUTE_HANDLER)
            {
                return false;
            }
        }
    }

    void Driver::CreateWaterTrack( const std::function<bool( const char *, std::size_t, const char *, const char *, ComPtr<ID3DBlob> & )> & compile )
    {
        const char * source = shaders::WATER_TRACK;
        const std::size_t length = sizeof( shaders::WATER_TRACK ) - 1;
        ComPtr<ID3DBlob> vs, ps, holes;
        if (!compile( source, length, "MainVS", "vs_4_0", vs ) || !compile( source, length, "MainPS", "ps_4_0", ps ) ||
            !compile( source, length, "HolesPS", "ps_4_0", holes ))
            return;
        m_Device->CreateVertexShader( vs->GetBufferPointer(), vs->GetBufferSize(), nullptr, m_WaterTrackVs.Put() );
        m_Device->CreatePixelShader( ps->GetBufferPointer(), ps->GetBufferSize(), nullptr, m_WaterTrackPs.Put() );
        m_Device->CreatePixelShader( holes->GetBufferPointer(), holes->GetBufferSize(), nullptr, m_WaterTrackHolesPs.Put() );
        const D3D11_INPUT_ELEMENT_DESC layout[] =
        {
            { "POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 0, D3D11_INPUT_PER_VERTEX_DATA, 0 },
            { "TEXCOORD", 0, DXGI_FORMAT_R32G32_FLOAT, 0, 12, D3D11_INPUT_PER_VERTEX_DATA, 0 },
            { "COLOR", 0, DXGI_FORMAT_B8G8R8A8_UNORM, 0, 20, D3D11_INPUT_PER_VERTEX_DATA, 0 },
        };
        m_Device->CreateInputLayout( layout, 3, vs->GetBufferPointer(), vs->GetBufferSize(), m_WaterTrackLayout.Put() );
        D3D11_BUFFER_DESC buffer = {};
        buffer.ByteWidth = sizeof( WaterTrackConstants );
        buffer.Usage = D3D11_USAGE_DYNAMIC;
        buffer.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
        buffer.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
        m_Device->CreateBuffer( &buffer, nullptr, m_WaterTrackConstants.Put() );
        D3D11_SAMPLER_DESC sampler = {};
        sampler.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR;
        sampler.AddressU = sampler.AddressV = sampler.AddressW = D3D11_TEXTURE_ADDRESS_WRAP;
        sampler.MaxLOD = D3D11_FLOAT32_MAX;
        m_Device->CreateSamplerState( &sampler, m_WaterTrackSampler.Put() );
    }

    // The scenery and its textures belong to one race; 'shaders': the device goes as well.
    void Driver::ReleaseWaterTrack( bool shaders )
    {
        m_WaterTrackVertices.Reset();
        m_WaterTrackParts.clear();
        m_WaterTrackImages.clear();
        m_WaterTrackContainer = 0;
        if (!shaders)
            return;
        m_WaterTrackVs.Reset();
        m_WaterTrackPs.Reset();
        m_WaterTrackHolesPs.Reset();
        m_WaterTrackLayout.Reset();
        m_WaterTrackConstants.Reset();
        m_WaterTrackSampler.Reset();
    }

    // Texture of a material, seen while the game draws a chunk with it.
    void Driver::NoteWaterMaterial( std::uint32_t material )
    {
        const Texture * texture = m_TrackChunkTexture; // drawn with, see NoteTrackMaterial
        if (material >= m_WaterTrackImages.size() || texture == nullptr || !texture->m_View)
            return;
        WaterTrackImage & image = m_WaterTrackImages[material];
        if (image.m_View.Get() == texture->m_View.Get())
            return;
        image.m_View = texture->m_View;
        const auto listed = [&]( const std::vector<std::uint32_t> & list ) { return std::find( list.begin(), list.end(), texture->m_Hash ) != list.end(); };
        image.m_Skip = listed( m_ConfigWaterTextures ) || listed( m_ConfigFarWaterTextures ) || listed( m_ConfigBakedTextures ) ||
            listed( m_ConfigReflectionSkip ) || listed( m_ConfigShoreTextures );
    }

    // Reads the scenery once per race (main view, before the world is drawn).
    void Driver::UpdateWaterTrack()
    {
        if (!m_WaterTrackVs || !m_WaterTrackPs || !m_WaterTrackHolesPs || !m_WaterTrackLayout || !m_WaterTrackConstants || !m_WaterTrackSampler ||
            *reinterpret_cast<const std::int32_t *>(0x0065B928) != 0)
            return;
        std::uint32_t track = 0, container = 0, name = 0;
        if (!SafeCopy( reinterpret_cast<const void *>(TRACK_WORLD), &track, 4 ) || track == 0 ||
            !SafeCopy( reinterpret_cast<const void *>(static_cast<std::uintptr_t>(track) + 4), &container, 4 ) || container == 0)
            return;
        if (container == m_WaterTrackContainer)
            return; // the menus end a race (PageFlip) and with it this one
        char path[128] = {};
        if (SafeCopy( reinterpret_cast<const void *>(static_cast<std::uintptr_t>(track)), &name, 4 ) && name != 0)
            for (std::size_t i = 0; i + 1 < sizeof( path ); ++i)
                if (!SafeCopy( reinterpret_cast<const void *>(static_cast<std::uintptr_t>(name) + i), path + i, 1 ) || path[i] == 0)
                    break;
        path[sizeof( path ) - 1] = 0;
        ReleaseWaterTrack( false );
        m_WaterTrackContainer = container;
        const std::int64_t start = PerfNow();
        TrackGeometry geometry;
        if (!GuardedReadWaterTrack( reinterpret_cast<const std::uint8_t *>(static_cast<std::uintptr_t>(container)), geometry ) || geometry.m_Vertices.empty())
        {
            Log( "Water: scenery of the track '%s' not readable, only the draws of the game are mirrored", path );
            return;
        }
        if (!SetWaterTrack( geometry ))
            return;
        LARGE_INTEGER frequency = {};
        ::QueryPerformanceFrequency( &frequency );
        Log( "Water: scenery of the track '%s' for the reflection, %zu corners, %zu materials, %.1f ms", path, geometry.m_Vertices.size(), m_WaterTrackParts.size(),
            static_cast<double>(PerfNow() - start) * 1000.0 / static_cast<double>(frequency.QuadPart) );
    }

    // Buffer and materials of the scenery. The sea and the shore are sheets of the scenery as well: a level triangle gets alpha 0
    // and is left out by the shader where it lies close above the water. Told by the texture alone, a sheet could slip through, and
    // a few centimetres of error in the fitted plane decided in every frame whether it covered the water (a dark area, flickering).
    bool Driver::SetWaterTrack( const TrackGeometry & geometry )
    {
        std::vector<WaterVertex> vertices( geometry.m_Vertices.size() );
        for (std::size_t i = 0; i < vertices.size(); ++i)
            std::memcpy( &vertices[i], &geometry.m_Vertices[i], sizeof( WaterVertex ) );
        for (std::size_t i = 0; i + 2 < vertices.size(); i += 3)
        {
            const float a = vertices[i].m_Position[1], b = vertices[i + 1].m_Position[1], c = vertices[i + 2].m_Position[1];
            const bool level = std::max( { a, b, c } ) - std::min( { a, b, c } ) < 0.1f;
            for (std::size_t k = i; k < i + 3; ++k)
                vertices[k].m_Colour = (vertices[k].m_Colour & 0x00FFFFFFu) | (level ? 0u : 0xFF000000u);
        }
        D3D11_BUFFER_DESC desc = {};
        desc.ByteWidth = static_cast<UINT>(vertices.size() * sizeof( WaterVertex ));
        desc.Usage = D3D11_USAGE_IMMUTABLE;
        desc.BindFlags = D3D11_BIND_VERTEX_BUFFER;
        D3D11_SUBRESOURCE_DATA data = {};
        data.pSysMem = vertices.data();
        if (FAILED( m_Device->CreateBuffer( &desc, &data, m_WaterTrackVertices.Put() ) ))
        {
            Log( "Water: buffer for the scenery of the track failed" );
            return false;
        }
        std::uint32_t most = 0;
        for (const TrackMaterial & material : geometry.m_Materials)
            if (material.m_Id < 65536 && material.m_Count != 0)
            {
                m_WaterTrackParts.push_back( { material.m_Id, material.m_First, material.m_Count, material.m_Opaque } );
                most = std::max( most, material.m_Id + 1 );
            }
        m_WaterTrackImages.resize( most );
        return true;
    }

    // False when there is nothing to draw: not the main view, night of the game (other light in the corners).
    bool Driver::DrawWaterTrack( const float plane[4], const float clip_of_view[16], const float viewport[4] )
    {
        if (!WaterTrackOn() || !m_ReflViewIsMain || !m_ReflWorldFresh || !m_WaterTrackVertices || m_WaterTrackParts.empty() || NightNative())
            return false;

        WaterTrackConstants constants = {};
        // World -> view (right, up, -forward), mirrored at the water, -> clip -> SV_Position as MirrorVS.
        const float * rows = m_ReflWorldRows;
        const float * eye = m_ReflWorldPosition;
        double view_of_world[4][3] = {};
        for (int i = 0; i < 3; ++i)
        {
            view_of_world[i][0] = rows[i];
            view_of_world[i][1] = rows[3 + i];
            view_of_world[i][2] = -rows[6 + i];
        }
        for (int c = 0; c < 3; ++c)
            view_of_world[3][c] = -(eye[0] * view_of_world[0][c] + eye[1] * view_of_world[1][c] + eye[2] * view_of_world[2][c]);
        for (int r = 0; r < 4; ++r)
        {
            const double * v = view_of_world[r];
            const double last = r == 3 ? 1.0 : 0.0;
            const double above = plane[0] * v[0] + plane[1] * v[1] + plane[2] * v[2] + plane[3] * last;
            constants.m_Plane[r] = static_cast<float>(above);
            const double m[3] = { v[0] - 2.0 * above * plane[0], v[1] - 2.0 * above * plane[1], v[2] - 2.0 * above * plane[2] };
            double clip[3];
            for (int c = 0; c < 3; ++c)
                clip[c] = m[0] * clip_of_view[c] + m[1] * clip_of_view[4 + c] + m[2] * clip_of_view[8 + c] + last * clip_of_view[12 + c];
            const double sx = clip[0] * viewport[0] + viewport[2] * clip[2];
            const double sy = clip[1] * viewport[1] + viewport[3] * clip[2];
            float * out = constants.m_ClipOfWorld + r * 4;
            out[0] = static_cast<float>(sx * 2.0 / std::max( m_Width, 1 ) - clip[2]);
            out[1] = static_cast<float>(clip[2] - sy * 2.0 / std::max( m_Height, 1 ));
            // One percent further away than the same surface of the kept draws (0.05 there): they win.
            out[2] = static_cast<float>(clip[2] - 0.0495 * last);
            out[3] = static_cast<float>(clip[2]);
        }
        for (int c = 0; c < 3; ++c)
        {
            constants.m_Grade[c] = m_CarReflWorldGrade[static_cast<std::size_t>(c)];
            constants.m_FogColour[c] = static_cast<float>((m_CloudFog >> (16 - c * 8)) & 0xFF) / 255.0f * constants.m_Grade[c];
        }
        constants.m_Grade[3] = m_DepthFar;
        constants.m_FogColour[3] = m_AoFogParams[3];
        constants.m_Fog[3] = -1.0f;
        if (m_AoFogMode >= 0)
        {
            std::memcpy( constants.m_Fog, m_AoFogParams, sizeof( float ) * 3 );
            constants.m_Fog[3] = static_cast<float>(m_AoFogMode);
            for (std::size_t i = 0; i < 256; ++i)
                constants.m_FogTable[i] = static_cast<float>(m_AoFogTable[i]) / 255.0f;
        }
        constants.m_Depth[0] = m_DepthScale;
        constants.m_Depth[1] = m_DepthOffset;
        if (m_WeatherFxOn && m_WeatherFx[7] > 0.0f)
        {
            constants.m_Depth[2] = m_WeatherFx[8];
            for (int c = 0; c < 3; ++c)
                constants.m_Snow[c] = m_WeatherFx[11 + c] * constants.m_Grade[c];
            constants.m_Snow[3] = m_WeatherFx[7];
        }
        D3D11_MAPPED_SUBRESOURCE mapped = {};
        if (FAILED( m_Context->Map( m_WaterTrackConstants.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped ) ))
            return false;
        std::memcpy( mapped.pData, &constants, sizeof( constants ) );
        m_Context->Unmap( m_WaterTrackConstants.Get(), 0 );

        auto & depth = m_ReflDepthStates[1u];
        if (!depth)
        {
            D3D11_DEPTH_STENCIL_DESC desc = {};
            desc.DepthEnable = TRUE;
            desc.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ALL;
            desc.DepthFunc = D3D11_COMPARISON_LESS_EQUAL;
            m_Device->CreateDepthStencilState( &desc, depth.Put() );
        }
        auto & raster = m_ReflRasters[0x400];
        if (!raster)
        {
            D3D11_RASTERIZER_DESC desc = {};
            desc.FillMode = D3D11_FILL_SOLID;
            desc.CullMode = D3D11_CULL_NONE;
            desc.DepthClipEnable = TRUE;
            desc.ScissorEnable = TRUE;
            m_Device->CreateRasterizerState( &desc, raster.Put() );
        }
        const float one[4] = { 1.0f, 1.0f, 1.0f, 1.0f };
        m_Context->OMSetBlendState( nullptr, one, 0xFFFFFFFF );
        m_Context->OMSetDepthStencilState( depth.Get(), 0 );
        m_Context->RSSetState( raster.Get() );
        m_Context->IASetInputLayout( m_WaterTrackLayout.Get() );
        UINT stride = sizeof( WaterVertex );
        UINT offset = 0;
        ID3D11Buffer * vertices = m_WaterTrackVertices.Get();
        m_Context->IASetVertexBuffers( 0, 1, &vertices, &stride, &offset );
        m_Context->IASetPrimitiveTopology( D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST );
        m_Context->VSSetShader( m_WaterTrackVs.Get(), nullptr, 0 );
        ID3D11Buffer * buffer = m_WaterTrackConstants.Get();
        m_Context->VSSetConstantBuffers( 0, 1, &buffer );
        m_Context->PSSetConstantBuffers( 0, 1, &buffer );
        ID3D11SamplerState * sampler = m_WaterTrackSampler.Get();
        m_Context->PSSetSamplers( 0, 1, &sampler );
        int kind = -1;
        std::size_t missing = 0;
        for (const WaterTrackPart & part : m_WaterTrackParts)
        {
            const WaterTrackImage & image = m_WaterTrackImages[part.m_Material];
            if (!image.m_View || image.m_Skip)
            {
                missing += image.m_View ? 0 : 1;
                continue;
            }
            if (kind != (part.m_Opaque ? 1 : 0))
            {
                kind = part.m_Opaque ? 1 : 0;
                m_Context->PSSetShader( part.m_Opaque ? m_WaterTrackPs.Get() : m_WaterTrackHolesPs.Get(), nullptr, 0 );
            }
            ID3D11ShaderResourceView * view = image.m_View.Get();
            m_Context->PSSetShaderResources( 0, 1, &view );
            GpuContext()->Draw( part.m_Count, part.m_First );
        }
        const ULONGLONG now = ::GetTickCount64();
        if (++m_WaterTrackRuns == 1 || now >= m_WaterTrackNextReport)
        {
            m_WaterTrackNextReport = now + 30000;
            Log( "Water: scenery of the track mirrored, run %llu, %zu of %zu materials not seen yet, fog mode %d", static_cast<unsigned long long>(m_WaterTrackRuns),
                missing, m_WaterTrackParts.size(), m_AoFogMode );
        }
        return true;
    }
}
