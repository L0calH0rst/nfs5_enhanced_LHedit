#include "sun_shadow.h"
#include "track_crowns.h"

#include "shaders_sun.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <string>

namespace dx11z
{
    namespace
    {
        constexpr int MAP_PLACES = 4; // as SunShadow::MAP_PLACES
        constexpr std::size_t MAX_CONTACTS = 24; // g_ContactCars
        constexpr UINT STENCIL_DONE = 16; // the light went over this sample already

        struct Constants
        {
            float m_ClipOfWorld[16];
            float m_MapOfWorld[MAP_PLACES][16];
            float m_Lamp[4];
            float m_Shade[4];
            float m_Sun[4];
            float m_Eye[4];
            float m_Texel[4];
            float m_Bias[4];
            float m_Fog[4];
            float m_FogMore[4];
            float m_Depth[4];
            float m_NewSun[4];
            float m_Size[4];
            float m_Bake[4];
            float m_Night[4];
            float m_Moon[4];
            float m_FogTable[256];
            float m_Contact[4];
            float m_ContactCars[MAX_CONTACTS][4][4];
        };
    }

    bool SunShadow::Create( ID3D11Device * device, const CompileFn & compile )
    {
        static_assert( SunShadow::MAP_PLACES == dx11z::MAP_PLACES && sizeof( m_MapOfWorld ) == sizeof( Constants::m_MapOfWorld ) );
        const auto build = [&]( const char * entry, const char * profile, ComPtr<ID3DBlob> & blob )
        {
            return compile( shaders::SUN, sizeof( shaders::SUN ) - 1, entry, profile, blob );
        };
        ComPtr<ID3DBlob> caster, leaves, receiver, light;
        if (!build( "CasterVS", "vs_5_0", caster ) || !build( "LeavesPS", "ps_5_0", leaves ) || !build( "ReceiverVS", "vs_5_0", receiver ) ||
            !build( "ReceiverPS", "ps_5_0", light ))
            return false;
        bool ok = SUCCEEDED( device->CreateVertexShader( caster->GetBufferPointer(), caster->GetBufferSize(), nullptr, m_CasterVs.Put() ) );
        ok = ok && SUCCEEDED( device->CreatePixelShader( leaves->GetBufferPointer(), leaves->GetBufferSize(), nullptr, m_LeavesPs.Put() ) );
        ok = ok && SUCCEEDED( device->CreateVertexShader( receiver->GetBufferPointer(), receiver->GetBufferSize(), nullptr, m_ReceiverVs.Put() ) );
        ok = ok && SUCCEEDED( device->CreatePixelShader( light->GetBufferPointer(), light->GetBufferSize(), nullptr, m_ReceiverPs.Put() ) );

        // 'NewLight', the shadows work without it.
        {
            const std::string leaves_source = std::string( "#define LEAVES 1\n" ) + shaders::SUN;
            ComPtr<ID3DBlob> vertex, holes, solid, leaf;
            if (build( "LightVS", "vs_5_0", vertex ) && build( "LightHolesPS", "ps_5_0", holes ) && build( "LightPS", "ps_5_0", solid ) &&
                compile( leaves_source.c_str(), leaves_source.size(), "LightPS", "ps_5_0", leaf ))
            {
                const bool made = SUCCEEDED( device->CreateVertexShader( vertex->GetBufferPointer(), vertex->GetBufferSize(), nullptr, m_LightVs.Put() ) ) &&
                    SUCCEEDED( device->CreatePixelShader( holes->GetBufferPointer(), holes->GetBufferSize(), nullptr, m_LightHolesPs.Put() ) ) &&
                    SUCCEEDED( device->CreatePixelShader( solid->GetBufferPointer(), solid->GetBufferSize(), nullptr, m_LightPs.Put() ) ) &&
                    SUCCEEDED( device->CreatePixelShader( leaf->GetBufferPointer(), leaf->GetBufferSize(), nullptr, m_LightLeavesPs.Put() ) );
                if (!made)
                    m_LightVs.Reset();
                // The lamps at night, the rest works without them.
                ComPtr<ID3DBlob> night, night_leaf;
                if (made && build( "NightPS", "ps_5_0", night ) && compile( leaves_source.c_str(), leaves_source.size(), "NightPS", "ps_5_0", night_leaf ) &&
                    SUCCEEDED( device->CreatePixelShader( night->GetBufferPointer(), night->GetBufferSize(), nullptr, m_NightPs.Put() ) ) &&
                    SUCCEEDED( device->CreatePixelShader( night_leaf->GetBufferPointer(), night_leaf->GetBufferSize(), nullptr, m_NightLeavesPs.Put() ) ))
                    m_NightVs = m_LightVs;
                bool all = made;
                for (int i = 0; i < 4 && all; ++i)
                {
                    const std::string source = std::string( (i & 1) != 0 ? "#define LEAVES 1\n" : "" ) + ((i & 2) != 0 ? "#define LAMPS 1\n" : "") + shaders::SUN;
                    ComPtr<ID3DBlob> world;
                    all = compile( source.c_str(), source.size(), "NightWorldPS", "ps_5_0", world ) &&
                        SUCCEEDED( device->CreatePixelShader( world->GetBufferPointer(), world->GetBufferSize(), nullptr, m_NightWorldPs[i].Put() ) );
                }
                if (!all)
                    for (auto & one : m_NightWorldPs)
                        one.Reset();
            }
        }

        const D3D11_INPUT_ELEMENT_DESC layout[] = {
            { "POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 0, D3D11_INPUT_PER_VERTEX_DATA, 0 },
            { "TEXCOORD", 0, DXGI_FORMAT_R32G32_FLOAT, 0, 12, D3D11_INPUT_PER_VERTEX_DATA, 0 },
            { "COLOR", 0, DXGI_FORMAT_B8G8R8A8_UNORM, 0, 20, D3D11_INPUT_PER_VERTEX_DATA, 0 },
            { "NORMAL", 0, DXGI_FORMAT_R8G8B8A8_SNORM, 0, 24, D3D11_INPUT_PER_VERTEX_DATA, 0 },
            { "COLOR", 1, DXGI_FORMAT_R8G8B8A8_UNORM, 0, 28, D3D11_INPUT_PER_VERTEX_DATA, 0 },
            { "NORMAL", 1, DXGI_FORMAT_R8G8B8A8_SNORM, 0, 32, D3D11_INPUT_PER_VERTEX_DATA, 0 },
            { "COLOR", 2, DXGI_FORMAT_R8G8B8A8_UNORM, 0, 36, D3D11_INPUT_PER_VERTEX_DATA, 0 },
            { "NORMAL", 2, DXGI_FORMAT_R8G8B8A8_SNORM, 0, 40, D3D11_INPUT_PER_VERTEX_DATA, 0 },
            { "LAMPS", 0, DXGI_FORMAT_R32_UINT, 0, 44, D3D11_INPUT_PER_VERTEX_DATA, 0 },
            { "PLACE", 0, DXGI_FORMAT_R16G16_UNORM, 1, 0, D3D11_INPUT_PER_VERTEX_DATA, 0 } };
        ok = ok && SUCCEEDED( device->CreateInputLayout( layout, 10, receiver->GetBufferPointer(), receiver->GetBufferSize(), m_Layout.Put() ) );

        D3D11_BUFFER_DESC buffer = {};
        buffer.ByteWidth = sizeof( Constants );
        buffer.Usage = D3D11_USAGE_DYNAMIC;
        buffer.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
        buffer.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
        ok = ok && SUCCEEDED( device->CreateBuffer( &buffer, nullptr, m_Constants.Put() ) );
        buffer.ByteWidth = 64;
        ok = ok && SUCCEEDED( device->CreateBuffer( &buffer, nullptr, m_CasterConstants.Put() ) );

        D3D11_DEPTH_STENCIL_DESC depth = {};
        depth.DepthEnable = TRUE;
        depth.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ALL;
        depth.DepthFunc = D3D11_COMPARISON_LESS;
        ok = ok && SUCCEEDED( device->CreateDepthStencilState( &depth, m_CasterDepth.Put() ) );

        D3D11_RASTERIZER_DESC raster = {};
        raster.FillMode = D3D11_FILL_SOLID;
        raster.CullMode = D3D11_CULL_NONE;
        raster.DepthClipEnable = FALSE;
        raster.SlopeScaledDepthBias = 1.0f;
        ok = ok && SUCCEEDED( device->CreateRasterizerState( &raster, m_CasterRaster.Put() ) );
        raster.SlopeScaledDepthBias = 0.0f;
        raster.DepthClipEnable = TRUE;
        raster.ScissorEnable = TRUE;
        raster.MultisampleEnable = TRUE;
        ok = ok && SUCCEEDED( device->CreateRasterizerState( &raster, m_ReceiverRaster.Put() ) );
        // The game has one cull mode for the whole track (R_SetCullMode 0x537890): 2, clockwise faces are left out, and 1 on mirrored tracks.
        raster.CullMode = D3D11_CULL_FRONT;
        ok = ok && SUCCEEDED( device->CreateRasterizerState( &raster, m_LightRaster[0].Put() ) );
        raster.CullMode = D3D11_CULL_BACK;
        ok = ok && SUCCEEDED( device->CreateRasterizerState( &raster, m_LightRaster[1].Put() ) );

        // frame = 2 x frame x light
        D3D11_BLEND_DESC blend = {};
        auto & target = blend.RenderTarget[0];
        target.BlendEnable = TRUE;
        target.SrcBlend = D3D11_BLEND_DEST_COLOR;
        target.DestBlend = D3D11_BLEND_SRC_COLOR;
        target.BlendOp = D3D11_BLEND_OP_ADD;
        target.SrcBlendAlpha = D3D11_BLEND_ZERO;
        target.DestBlendAlpha = D3D11_BLEND_ONE;
        target.BlendOpAlpha = D3D11_BLEND_OP_ADD;
        target.RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_RED | D3D11_COLOR_WRITE_ENABLE_GREEN | D3D11_COLOR_WRITE_ENABLE_BLUE;
        ok = ok && SUCCEEDED( device->CreateBlendState( &blend, m_Multiply.Put() ) );

        D3D11_SAMPLER_DESC sampler = {};
        sampler.Filter = D3D11_FILTER_COMPARISON_MIN_MAG_LINEAR_MIP_POINT;
        sampler.AddressU = sampler.AddressV = sampler.AddressW = D3D11_TEXTURE_ADDRESS_BORDER;
        sampler.BorderColor[0] = 1.0f; // outside of a map: sun
        sampler.ComparisonFunc = D3D11_COMPARISON_LESS_EQUAL;
        sampler.MaxLOD = D3D11_FLOAT32_MAX;
        ok = ok && SUCCEEDED( device->CreateSamplerState( &sampler, m_Compare.Put() ) );
        sampler.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR;
        sampler.AddressU = sampler.AddressV = sampler.AddressW = D3D11_TEXTURE_ADDRESS_WRAP;
        sampler.ComparisonFunc = D3D11_COMPARISON_NEVER;
        ok = ok && SUCCEEDED( device->CreateSamplerState( &sampler, m_Wrap.Put() ) );
        if (!ok)
            Release();
        return ok;
    }

    void SunShadow::Release()
    {
        *this = SunShadow();
    }

    void SunShadow::ClearTrack()
    {
        m_TrackBuffer.Reset();
        m_Baked.Clear();
        m_Images.clear();
        m_Whole.clear();
        m_Hard.clear();
        m_AsSolid = 0;
        m_Materials.clear();
        m_SolidVertices = 0;
        m_Drawn[0] = m_Drawn[1] = false;
    }

    bool SunShadow::SetTrack( ID3D11Device * device, const TrackGeometry & track, const SunLight & light, const Settings & settings )
    {
        ClearTrack();
        if (!m_CasterVs || track.m_Vertices.empty())
            return false;

        if (!m_Map || settings.m_MapSize != m_Settings.m_MapSize)
        {
            for (auto & one : m_MapDepth)
                one.Reset();
            m_MapView.Reset();
            m_Map.Reset();
            D3D11_TEXTURE2D_DESC desc = {};
            desc.Width = desc.Height = static_cast<UINT>(settings.m_MapSize);
            desc.MipLevels = 1;
            desc.ArraySize = MAPS;
            desc.Format = DXGI_FORMAT_R32_TYPELESS;
            desc.SampleDesc.Count = 1;
            desc.Usage = D3D11_USAGE_DEFAULT;
            desc.BindFlags = D3D11_BIND_DEPTH_STENCIL | D3D11_BIND_SHADER_RESOURCE;
            D3D11_SHADER_RESOURCE_VIEW_DESC view = {};
            view.Format = DXGI_FORMAT_R32_FLOAT;
            view.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2DARRAY;
            view.Texture2DArray.MipLevels = 1;
            view.Texture2DArray.ArraySize = MAPS;
            bool ok = SUCCEEDED( device->CreateTexture2D( &desc, nullptr, m_Map.Put() ) ) &&
                SUCCEEDED( device->CreateShaderResourceView( m_Map.Get(), &view, m_MapView.Put() ) );
            for (UINT i = 0; i < MAPS; ++i)
            {
                D3D11_DEPTH_STENCIL_VIEW_DESC slice = {};
                slice.Format = DXGI_FORMAT_D32_FLOAT;
                slice.ViewDimension = D3D11_DSV_DIMENSION_TEXTURE2DARRAY;
                slice.Texture2DArray.FirstArraySlice = i;
                slice.Texture2DArray.ArraySize = 1;
                ok = ok && SUCCEEDED( device->CreateDepthStencilView( m_Map.Get(), &slice, m_MapDepth[i].Put() ) );
            }
            if (!ok)
            {
                m_MapView.Reset();
                m_Map.Reset();
                return false;
            }
        }

        D3D11_BUFFER_DESC desc = {};
        desc.ByteWidth = static_cast<UINT>(track.m_Vertices.size() * sizeof( TrackVertex ));
        desc.Usage = D3D11_USAGE_IMMUTABLE;
        desc.BindFlags = D3D11_BIND_VERTEX_BUFFER;
        const D3D11_SUBRESOURCE_DATA data = { track.m_Vertices.data(), 0, 0 };
        if (FAILED( device->CreateBuffer( &desc, &data, m_TrackBuffer.Put() ) ))
            return false;
        // Lamps of the new light. Without them it is only darker in the tunnels.
        m_LampView.Reset();
        m_LampListView.Reset();
        m_NightLampView.Reset();
        m_NightLampList.clear();
        m_DayLampList.clear();
        m_NightBuffer.Reset();
        m_NightParts = track.m_NightParts;
        m_NightSolid = track.m_NightSolid;
        if (!track.m_Night.empty())
        {
            D3D11_BUFFER_DESC one = desc;
            one.ByteWidth = static_cast<UINT>(track.m_Night.size() * sizeof( TrackVertex ));
            const D3D11_SUBRESOURCE_DATA from = { track.m_Night.data(), 0, 0 };
            if (FAILED( device->CreateBuffer( &one, &from, m_NightBuffer.Put() ) ))
                m_NightBuffer.Reset();
        }
        if (!track.m_LampList.empty())
        {
            std::vector<std::array<float, 8>> lamps( track.m_Lamps.size() ), night( track.m_Lamps.size() );
            for (std::size_t i = 0; i < lamps.size(); ++i)
            {
                std::copy_n( track.m_Lamps[i].m_Position, 3, lamps[i].data() );
                lamps[i][3] = 1.0f / (track.m_Lamps[i].m_Reach * track.m_Lamps[i].m_Reach);
                night[i] = lamps[i];
                std::copy_n( track.m_Lamps[i].m_Colour, 3, lamps[i].data() + 4 );
                std::copy_n( track.m_Lamps[i].m_Night, 3, night[i].data() + 4 );
                if (night[i][4] + night[i][5] + night[i][6] > 0.0f)
                    m_NightLampList.push_back( night[i] );
                if (std::max( { lamps[i][4], lamps[i][5], lamps[i][6] } ) > 0.05f)
                    m_DayLampList.push_back( lamps[i] );
            }
            const auto create = [device]( const void * values, UINT size, std::size_t number, ComPtr<ID3D11ShaderResourceView> & view )
            {
                D3D11_BUFFER_DESC one = {};
                one.ByteWidth = size * static_cast<UINT>(number);
                one.Usage = D3D11_USAGE_IMMUTABLE;
                one.BindFlags = D3D11_BIND_SHADER_RESOURCE;
                one.MiscFlags = D3D11_RESOURCE_MISC_BUFFER_STRUCTURED;
                one.StructureByteStride = size;
                const D3D11_SUBRESOURCE_DATA from = { values, 0, 0 };
                ComPtr<ID3D11Buffer> buffer;
                if (SUCCEEDED( device->CreateBuffer( &one, &from, buffer.Put() ) ))
                    device->CreateShaderResourceView( buffer.Get(), nullptr, view.Put() );
            };
            create( lamps.data(), 32, lamps.size(), m_LampView );
            create( night.data(), 32, night.size(), m_NightLampView );
            create( track.m_LampList.data(), 4, track.m_LampList.size(), m_LampListView );
        }
        m_Materials = track.m_Materials;
        m_SolidVertices = track.m_SolidVertices;
        m_AsSolid = track.m_AsSolid;
        for (const TrackMaterial & material : track.m_Materials)
            if (IsHard( material ))
                m_Hard.insert( material.m_Id );
        m_Light = light;
        m_Settings = settings;
        m_Low = 1e9f;
        m_High = -1e9f;
        for (const TrackVertex & vertex : track.m_Vertices)
        {
            m_Low = std::min( m_Low, vertex.m_Position[1] );
            m_High = std::max( m_High, vertex.m_Position[1] );
        }
        m_Low -= 5.0f;
        m_High += 5.0f;
        if (light.m_Position[1] < m_High + 5.0f)
        {
            ClearTrack();
            return false;
        }
        return true;
    }

    void SunShadow::SetImage( std::uint32_t material, ID3D11ShaderResourceView * view, bool whole )
    {
        const auto leaf_wall = [material]( const TrackMaterial & one ) { return one.m_Id == material && IsLeafWall( one.m_Image ); };
        if (whole && std::none_of( m_Materials.begin(), m_Materials.end(), leaf_wall ))
            m_Whole.insert( material );
        else
            m_Whole.erase( material );
        auto & image = m_Images[material];
        if (image.Get() == view)
            return;
        // Leaves not cast so far: draw the maps again.
        if (!image)
            for (const TrackMaterial & one : m_Materials)
                if (one.m_Id == material && !one.m_Opaque)
                    m_Drawn[0] = m_Drawn[1] = false;
        if (view != nullptr)
            view->AddRef();
        image.Reset();
        *image.Put() = view;
    }

    int SunShadow::AddMesh( ID3D11Device * device, const std::vector<TrackVertex> & vertices, int replace )
    {
        if (vertices.empty())
            return -1;
        Mesh mesh;
        D3D11_BUFFER_DESC desc = {};
        desc.ByteWidth = static_cast<UINT>(vertices.size() * sizeof( TrackVertex ));
        desc.Usage = D3D11_USAGE_IMMUTABLE;
        desc.BindFlags = D3D11_BIND_VERTEX_BUFFER;
        const D3D11_SUBRESOURCE_DATA data = { vertices.data(), 0, 0 };
        if (FAILED( device->CreateBuffer( &desc, &data, mesh.m_Buffer.Put() ) ))
            return -1;
        mesh.m_Count = static_cast<UINT>(vertices.size());
        // The floor of a car: only its lower half, without mirrors and wings.
        for (const TrackVertex & one : vertices)
            mesh.m_Height = std::max( mesh.m_Height, one.m_Position[1] );
        float least[2] = { 1e9f, 1e9f }, most[2] = { -1e9f, -1e9f };
        for (const TrackVertex & one : vertices)
            for (int i = 0; i < 2 && one.m_Position[1] <= 0.45f * mesh.m_Height; ++i)
            {
                least[i] = std::min( least[i], one.m_Position[i * 2] );
                most[i] = std::max( most[i], one.m_Position[i * 2] );
            }
        for (int i = 0; i < 2 && least[i] <= most[i]; ++i)
        {
            mesh.m_Floor[i] = 0.5f * (least[i] + most[i]);
            mesh.m_Floor[2 + i] = 0.5f * (most[i] - least[i]);
        }
        if (replace >= 0 && replace < static_cast<int>(m_Meshes.size()))
        {
            m_Meshes[static_cast<std::size_t>(replace)] = mesh;
            return replace;
        }
        m_Meshes.push_back( mesh );
        return static_cast<int>(m_Meshes.size()) - 1;
    }

    void SunShadow::SetSettings( const Settings & settings )
    {
        const int size = m_Settings.m_MapSize;
        m_Drawn[0] = m_Drawn[0] && settings.m_NearSpan == m_Settings.m_NearSpan;
        m_Drawn[1] = m_Drawn[1] && settings.m_FarSpan == m_Settings.m_FarSpan;
        m_Settings = settings;
        m_Settings.m_MapSize = size;
    }

    // Where the ray of the sun through a point meets the level the maps are measured at, x and z from below the sun. The
    // same for all maps and frames, so whole texels keep their place.
    void SunShadow::Flat( const float point[3], float flat[2] ) const
    {
        const float * sun = m_Light.m_Position;
        const float scale = (sun[1] - m_Low) / std::max( sun[1] - point[1], 1.0f );
        flat[0] = (point[0] - sun[0]) * scale;
        flat[1] = (point[2] - sun[2]) * scale;
    }

    // World -> map, over w: xy 0 ... 1 around the centre, z 0 at the top of the track, 1 at its lowest point. The sun is a
    // lamp: w is the height below it.
    void SunShadow::MapMatrix( const float centre[2], float span, float matrix[16] ) const
    {
        const float * sun = m_Light.m_Position;
        const float over = sun[1] - m_Low, near_plane = sun[1] - m_High;
        const float along = over / (over - near_plane);
        const float columns[4][4] = { // of x, y, z and one
            { over / span, 0.0f, 0.0f, 0.0f },
            { centre[0] / span - 0.5f, centre[1] / span - 0.5f, -along, -1.0f },
            { 0.0f, over / span, 0.0f, 0.0f },
            { 0.0f, 0.0f, 0.0f, 0.0f } };
        std::memcpy( matrix, columns, sizeof( columns ) );
        for (int c = 0; c < 4; ++c)
            matrix[12 + c] = -(sun[0] * matrix[c] + sun[1] * matrix[4 + c] + sun[2] * matrix[8 + c]);
        matrix[14] -= along * near_plane;
    }

    bool SunShadow::Upload( ID3D11DeviceContext * context, ID3D11Buffer * buffer, const void * data, std::size_t size ) const
    {
        D3D11_MAPPED_SUBRESOURCE mapped = {};
        if (FAILED( context->Map( buffer, 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped ) ))
            return false;
        std::memcpy( mapped.pData, data, size );
        context->Unmap( buffer, 0 );
        return true;
    }

    void SunShadow::BindCasters( ID3D11DeviceContext * context, int map )
    {
        context->ClearDepthStencilView( m_MapDepth[map].Get(), D3D11_CLEAR_DEPTH, 1.0f, 0 );
        context->OMSetRenderTargets( 0, nullptr, m_MapDepth[map].Get() );
        const float size = static_cast<float>(m_Settings.m_MapSize);
        const D3D11_VIEWPORT viewport = { 0.0f, 0.0f, size, size, 0.0f, 1.0f };
        context->RSSetViewports( 1, &viewport );
        context->RSSetState( m_CasterRaster.Get() );
        context->OMSetDepthStencilState( m_CasterDepth.Get(), 0 );
        context->OMSetBlendState( nullptr, nullptr, 0xFFFFFFFF );
        context->IASetPrimitiveTopology( D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST );
        context->IASetInputLayout( m_Layout.Get() );
        context->VSSetShader( m_CasterVs.Get(), nullptr, 0 );
        context->PSSetShader( nullptr, nullptr, 0 );
        ID3D11Buffer * constants = m_CasterConstants.Get();
        context->VSSetConstantBuffers( 1, 1, &constants );
    }

    // The maps as seen from the sun, those that are out of date.
    void SunShadow::DrawMaps( ID3D11DeviceContext * context, const View & view, const std::vector<Caster> & casters )
    {
        ID3D11ShaderResourceView * none = nullptr;
        context->PSSetShaderResources( 0, 1, &none );
        const float spans[MAP_PLACES] = { m_Settings.m_NearSpan, m_Settings.m_FarSpan, m_Settings.m_CarSpan, m_Settings.m_FarCarSpan };
        const float size = static_cast<float>(m_Settings.m_MapSize);
        const UINT stride = sizeof( TrackVertex ), zero = 0;

        // The two maps of the track stay until the camera has moved on by a sixteenth of them.
        float flat[3] = { view.m_Forward[0], 0.0f, view.m_Forward[2] };
        const float length = std::max( std::sqrt( flat[0] * flat[0] + flat[2] * flat[2] ), 1e-3f );
        for (int map = 0; map < MAP_PLACES && view.m_Weather > 0.0f; ++map) // none under rain clouds
        {
            float place[3], centre[2];
            const float ahead = spans[map] * (map == 2 ? 0.28f : 0.34f);
            for (int i = 0; i < 3; ++i)
                place[i] = view.m_Eye[i] + flat[i] / length * ahead;
            Flat( place, centre );
            if (map < 2)
            {
                if (m_Drawn[map] && std::max( std::abs( centre[0] - m_Centre[map][0] ), std::abs( centre[1] - m_Centre[map][1] ) ) < spans[map] / 16.0f)
                    continue;
            }
            // Whole texels, so the edges do not crawl.
            const float texel = spans[map] / size;
            for (float & one : centre)
                one = std::round( one / texel ) * texel;
            MapMatrix( centre, spans[map], m_MapOfWorld[map] );

            if (map >= 2)
            {
                if (casters.empty())
                    continue;
                BindCasters( context, map );
                for (const Caster & caster : casters)
                {
                    if (caster.m_Mesh < 0 || caster.m_Mesh >= static_cast<int>(m_Meshes.size()))
                        continue;
                    // The fine map holds only what comes near it.
                    float car_at[2];
                    Flat( caster.m_World + 12, car_at );
                    if (std::max( std::abs( car_at[0] - centre[0] ), std::abs( car_at[1] - centre[1] ) ) > spans[map] * 0.5f + 6.0f)
                        continue;
                    float matrix[16] = {};
                    for (int r = 0; r < 4; ++r)
                        for (int c = 0; c < 4; ++c)
                            for (int k = 0; k < 4; ++k)
                                matrix[r * 4 + c] += caster.m_World[r * 4 + k] * m_MapOfWorld[map][k * 4 + c];
                    if (!Upload( context, m_CasterConstants.Get(), matrix, sizeof( matrix ) ))
                        continue;
                    const Mesh & mesh = m_Meshes[static_cast<std::size_t>(caster.m_Mesh)];
                    ID3D11Buffer * buffer = mesh.m_Buffer.Get();
                    context->IASetVertexBuffers( 0, 1, &buffer, &stride, &zero );
                    context->Draw( mesh.m_Count, 0 );
                }
                continue;
            }

            std::memcpy( m_Centre[map], centre, sizeof( centre ) );
            m_Drawn[map] = true;
            ++m_StaticDraws;
            BindCasters( context, map );
            Upload( context, m_CasterConstants.Get(), m_MapOfWorld[map], 64 );
            ID3D11Buffer * buffer = m_TrackBuffer.Get();
            context->IASetVertexBuffers( 0, 1, &buffer, &stride, &zero );
            context->Draw( m_SolidVertices, 0 );
            BindCasters( context, MAP_PLACES + map );
            context->PSSetShader( m_LeavesPs.Get(), nullptr, 0 );
            ID3D11SamplerState * wrap = m_Wrap.Get();
            context->PSSetSamplers( 0, 1, &wrap );
            for (const TrackMaterial & material : m_Materials)
            {
                const auto image = material.m_Opaque ? m_Images.end() : m_Images.find( material.m_Id );
                if (image == m_Images.end() || !image->second)
                    continue;
                ID3D11ShaderResourceView * texture = image->second.Get();
                context->PSSetShaderResources( 0, 1, &texture );
                context->Draw( material.m_Count, material.m_First );
            }
            context->PSSetShaderResources( 0, 1, &none );
        }
    }

    bool SunShadow::UploadConstants( ID3D11DeviceContext * context, const View & view, const std::vector<Caster> & casters, bool night )
    {
        const float spans[MAP_PLACES] = { m_Settings.m_NearSpan, m_Settings.m_FarSpan, m_Settings.m_CarSpan, m_Settings.m_FarCarSpan };
        const float size = static_cast<float>(m_Settings.m_MapSize);
        Constants c = {};
        std::memcpy( c.m_ClipOfWorld, view.m_ClipOfWorld, 64 );
        std::memcpy( c.m_MapOfWorld, m_MapOfWorld, sizeof( m_MapOfWorld ) );
        for (int i = 0; i < MAP_PLACES; ++i)
            c.m_Texel[i] = spans[i] / size;
        for (int i = 0; i < 3; ++i)
        {
            c.m_Lamp[i] = m_Light.m_Position[i];
            c.m_Shade[i] = m_Light.m_Shade[i];
            c.m_Sun[i] = m_Light.m_Sun[i];
            c.m_Eye[i] = view.m_Eye[i];
        }
        const float nearest = m_Light.m_Position[1] - m_High, farthest = m_Light.m_Position[1] - m_Low;
        c.m_Bias[0] = farthest * nearest / (farthest - nearest);
        c.m_Lamp[3] = m_Settings.m_Strength;
        c.m_Shade[3] = view.m_Weather;
        c.m_Sun[3] = m_Settings.m_Debug ? 1.0f : 0.0f;
        c.m_Eye[3] = m_Settings.m_FarSpan * 0.7f;
        c.m_Size[0] = 1.0f / size;
        c.m_Size[1] = std::tan( m_Settings.m_SunSize * m_Settings.m_CarEdge * 0.0174533f );
        c.m_Size[2] = m_Settings.m_LampColour;
        c.m_Size[3] = night ? m_Settings.m_LampNight : m_Settings.m_LampDay;
        c.m_Bias[3] = m_Settings.m_Softness;
        std::memcpy( c.m_Fog, view.m_Fog, sizeof( c.m_Fog ) );
        c.m_FogMore[0] = view.m_FogPower;
        c.m_Depth[0] = view.m_DepthScale;
        c.m_Depth[1] = view.m_DepthOffset;
        c.m_Depth[2] = std::tan( m_Settings.m_SunSize * 0.0174533f );
        c.m_Depth[3] = m_Settings.m_WidestEdge;
        c.m_FogMore[1] = m_Settings.m_Relight;
        c.m_FogMore[2] = casters.empty() ? 0.0f : 1.0f;
        c.m_FogMore[3] = m_Settings.m_LeastEdge;
        for (int i = 0; i < 3; ++i)
            c.m_NewSun[i] = m_Light.m_NewSun[i];
        c.m_NewSun[3] = m_Settings.m_NewLight;
        if (m_Baked.Ready())
        {
            c.m_Bake[0] = m_Settings.m_BakeShare;
            c.m_Bake[1] = m_Settings.m_BakeCorners;
            c.m_Bake[2] = m_Baked.LampRows();
            c.m_Bake[3] = m_Baked.NightRows();
        }
        if (night)
        {
            constexpr float LEVEL = 0.66f; // so that the tracks are as bright on the whole as with the darkened daylight
            const float * place = m_Light.m_Position;
            const float height = place[1] / std::max( std::sqrt( place[0] * place[0] + place[1] * place[1] + place[2] * place[2] ), 1.0f );
            for (int i = 0; i < 3; ++i)
                c.m_Night[i] = LEVEL * view.m_Night[i];
            c.m_Night[3] = m_Settings.m_Night;
            c.m_Moon[0] = m_Settings.m_Moon;
            c.m_Moon[2] = 1.0f / LEVEL;
            c.m_Moon[1] = 1.0f / std::max( height, 0.5f ); // a low moon is not brighter on walls than twice that on the ground
        }
        for (int i = 0; i < 256; ++i)
            c.m_FogTable[i] = view.m_FogTable != nullptr ? static_cast<float>(view.m_FogTable[i]) / 255.0f : 1.0f;
        const float edge = std::tan( m_Settings.m_SunSize * m_Settings.m_CarSoftness * 0.0174533f );
        c.m_Contact[1] = 0.8f * m_Settings.m_CarContact; // matched to a picture, the ambient occlusion of the frame comes on top
        c.m_Contact[2] = edge;
        c.m_Contact[3] = std::clamp( 4.5f * edge, 0.3f, 1.0f ); // the edge of the roof's shadow with a low sun
        std::size_t number = 0;
        for (const Caster & caster : casters)
        {
            if (number >= MAX_CONTACTS || caster.m_Mesh < 0 || caster.m_Mesh >= static_cast<int>(m_Meshes.size()))
                continue;
            const Mesh & mesh = m_Meshes[static_cast<std::size_t>(caster.m_Mesh)];
            const float * world = caster.m_World;
            const float square = world[4] * world[4] + world[5] * world[5] + world[6] * world[6];
            if (square < 1e-6f || mesh.m_Floor[2] <= 0.0f || mesh.m_Floor[3] <= 0.0f)
                continue;
            const float scale = std::sqrt( square ); // of the model, the same on all axes
            auto & to = c.m_ContactCars[number++];
            for (int r = 0; r < 3; ++r)
            {
                for (int i = 0; i < 3; ++i)
                {
                    to[r][i] = world[r * 4 + i] / scale;
                    to[r][3] -= to[r][i] * world[12 + i];
                }
                if (r != 1)
                    to[r][3] -= mesh.m_Floor[r / 2] * scale;
            }
            to[3][0] = mesh.m_Floor[2] * scale;
            to[3][1] = mesh.m_Floor[3] * scale;
            to[3][2] = 0.25f * mesh.m_Height * scale; // the body leans away above the bumpers and lets the sky in
            to[3][3] = 0.18f * scale;
        }
        c.m_Contact[0] = static_cast<float>(number);
        return Upload( context, m_Constants.Get(), &c, sizeof( c ) );
    }

    void SunShadow::Draw( ID3D11DeviceContext * context, const View & view, const std::vector<Caster> & casters, ID3D11RenderTargetView * target,
        ID3D11DepthStencilView * depth, const D3D11_VIEWPORT & viewport, const D3D11_RECT & scissor )
    {
        if (!Ready())
            return;
        if (!m_ReceiverDepth)
        {
            // Where the track is what one sees (within the small shift of the shader), and once per sample.
            ComPtr<ID3D11Device> device;
            context->GetDevice( device.Put() );
            D3D11_DEPTH_STENCIL_DESC desc = {};
            desc.DepthEnable = TRUE;
            desc.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ZERO;
            D3D11_DEPTH_STENCIL_VIEW_DESC format = {};
            depth->GetDesc( &format );
            desc.DepthFunc = format.Format == DXGI_FORMAT_D32_FLOAT_S8X24_UINT ? D3D11_COMPARISON_GREATER_EQUAL : D3D11_COMPARISON_LESS_EQUAL;
            desc.StencilEnable = TRUE;
            desc.StencilReadMask = STENCIL_DONE;
            desc.StencilWriteMask = STENCIL_DONE;
            desc.FrontFace.StencilFunc = D3D11_COMPARISON_NOT_EQUAL;
            desc.FrontFace.StencilFailOp = D3D11_STENCIL_OP_KEEP;
            desc.FrontFace.StencilDepthFailOp = D3D11_STENCIL_OP_KEEP;
            desc.FrontFace.StencilPassOp = D3D11_STENCIL_OP_REPLACE;
            desc.BackFace = desc.FrontFace;
            if (FAILED( device->CreateDepthStencilState( &desc, m_ReceiverDepth.Put() ) ))
                return;
        }

        DrawMaps( context, view, casters );
        if (!UploadConstants( context, view, casters ))
            return;

        ID3D11ShaderResourceView * none = nullptr;
        const UINT stride = sizeof( TrackVertex ), zero = 0;
        context->OMSetRenderTargets( 1, &target, depth );
        context->RSSetViewports( 1, &viewport );
        context->RSSetScissorRects( 1, &scissor );
        context->RSSetState( m_ReceiverRaster.Get() );
        context->OMSetDepthStencilState( m_ReceiverDepth.Get(), STENCIL_DONE );
        const float factor[4] = {};
        context->OMSetBlendState( m_Settings.m_Debug ? nullptr : m_Multiply.Get(), factor, 0xFFFFFFFF );
        context->IASetPrimitiveTopology( D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST );
        context->IASetInputLayout( m_Layout.Get() );
        ID3D11Buffer * buffer = m_TrackBuffer.Get();
        context->IASetVertexBuffers( 0, 1, &buffer, &stride, &zero );
        ID3D11Buffer * constants = m_Constants.Get();
        context->VSSetConstantBuffers( 0, 1, &constants );
        context->PSSetConstantBuffers( 0, 1, &constants );
        context->VSSetShader( m_ReceiverVs.Get(), nullptr, 0 );
        context->PSSetShader( m_ReceiverPs.Get(), nullptr, 0 );
        ID3D11ShaderResourceView * maps = m_MapView.Get();
        context->PSSetShaderResources( 0, 1, &maps );
        ID3D11SamplerState * compare = m_Compare.Get();
        context->PSSetSamplers( 0, 1, &compare );
        context->Draw( m_SolidVertices, 0 );
        context->PSSetShaderResources( 0, 1, &none );
    }

    bool SunShadow::CreateLightTarget( ID3D11Device * device, UINT width, UINT height )
    {
        D3D11_TEXTURE2D_DESC desc = {};
        if (m_LightTexture)
            m_LightTexture->GetDesc( &desc );
        if (m_LightTarget && desc.Width == width && desc.Height == height)
            return true;
        m_LightTarget.Reset();
        m_LightView.Reset();
        m_CornerTarget.Reset();
        m_CornerView.Reset();
        m_LightDepth.Reset();
        m_LightTexture.Reset();
        desc = {};
        desc.Width = width;
        desc.Height = height;
        desc.MipLevels = desc.ArraySize = 1;
        desc.Format = DXGI_FORMAT_R16G16B16A16_FLOAT;
        desc.SampleDesc.Count = 1;
        desc.Usage = D3D11_USAGE_DEFAULT;
        desc.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
        ComPtr<ID3D11Texture2D> depth;
        bool ok = SUCCEEDED( device->CreateTexture2D( &desc, nullptr, m_LightTexture.Put() ) ) &&
            SUCCEEDED( device->CreateShaderResourceView( m_LightTexture.Get(), nullptr, m_LightView.Put() ) );
        desc.Format = DXGI_FORMAT_R8_UNORM;
        ComPtr<ID3D11Texture2D> corners;
        ok = ok && SUCCEEDED( device->CreateTexture2D( &desc, nullptr, corners.Put() ) ) &&
            SUCCEEDED( device->CreateShaderResourceView( corners.Get(), nullptr, m_CornerView.Put() ) ) &&
            SUCCEEDED( device->CreateRenderTargetView( corners.Get(), nullptr, m_CornerTarget.Put() ) );
        desc.Format = DXGI_FORMAT_D32_FLOAT;
        desc.BindFlags = D3D11_BIND_DEPTH_STENCIL;
        ok = ok && SUCCEEDED( device->CreateTexture2D( &desc, nullptr, depth.Put() ) ) &&
            SUCCEEDED( device->CreateDepthStencilView( depth.Get(), nullptr, m_LightDepth.Put() ) );
        D3D11_DEPTH_STENCIL_DESC state = {};
        state.DepthEnable = TRUE;
        state.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ALL;
        for (int i = 0; i < 2; ++i)
        {
            state.DepthFunc = i == 1 ? D3D11_COMPARISON_GREATER : D3D11_COMPARISON_LESS;
            ok = ok && (m_LightFirst[i] || SUCCEEDED( device->CreateDepthStencilState( &state, m_LightFirst[i].Put() ) ));
        }
        state.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ZERO;
        state.DepthFunc = D3D11_COMPARISON_EQUAL;
        ok = ok && (m_LightSecond || SUCCEEDED( device->CreateDepthStencilState( &state, m_LightSecond.Put() ) ));
        // Last: this one says that all of it is there.
        return ok && SUCCEEDED( device->CreateRenderTargetView( m_LightTexture.Get(), nullptr, m_LightTarget.Put() ) );
    }

    // The materials with holes whose texture is known, at t0. What is lit as a wall comes with its fronts only, as in the game.
    void SunShadow::DrawLeaves( ID3D11DeviceContext * context, ID3D11RasterizerState * fronts )
    {
        for (const TrackMaterial & material : m_Materials)
        {
            const auto image = material.m_Opaque ? m_Images.end() : m_Images.find( material.m_Id );
            if (image == m_Images.end() || !image->second)
                continue;
            ID3D11ShaderResourceView * texture = image->second.Get();
            context->PSSetShaderResources( 0, 1, &texture );
            context->RSSetState( LitAsWall( material.m_Id ) ? fronts : m_ReceiverRaster.Get() );
            context->Draw( material.m_Count, material.m_First );
        }
    }

    // Solid faces as the game draws them, without their backs: with the camera behind a rock wall the wall is not in the picture,
    // and its distance here would keep the light from what is seen through it. Leaves from both sides.
    ID3D11RasterizerState * SunShadow::Fronts( const View & view ) const
    {
        const float * m = view.m_ClipOfWorld;
        const float turn = m[0] * (m[5] * m[11] - m[7] * m[9]) - m[1] * (m[4] * m[11] - m[7] * m[8]) + m[3] * (m[4] * m[9] - m[5] * m[8]);
        return view.m_TwoSided ? m_ReceiverRaster.Get() : m_LightRaster[turn > 0.0f ? 0 : 1].Get();
    }

    ID3D11ShaderResourceView * SunShadow::DrawLight( ID3D11DeviceContext * context, const View & view, const std::vector<Caster> & casters, UINT width,
        UINT height )
    {
        if (!Ready() || !m_LightVs || width == 0 || height == 0)
            return nullptr;
        ComPtr<ID3D11Device> device;
        context->GetDevice( device.Put() );
        if (!CreateLightTarget( device.Get(), width, height ))
            return nullptr;
        DrawMaps( context, view, casters );
        if (!UploadConstants( context, view, casters ))
            return nullptr;

        DrawTrackDepth( context, view, width, height );

        ID3D11ShaderResourceView * maps = m_MapView.Get();
        ID3D11SamplerState * compare = m_Compare.Get();
        ID3D11RenderTargetView * targets[2] = { m_LightTarget.Get(), m_CornerTarget.Get() };
        context->OMSetRenderTargets( m_Baked.Ready() ? 2 : 1, targets, m_LightDepth.Get() );
        m_Baked.Bind( context );
        context->OMSetDepthStencilState( m_LightSecond.Get(), 0 );
        ID3D11ShaderResourceView * lamps[2] = { m_LampView.Get(), m_LampListView.Get() };
        context->PSSetShaderResources( 0, 1, &maps );
        context->PSSetShaderResources( 1, 2, lamps );
        context->PSSetSamplers( 0, 1, &compare );
        DrawTrackFaces( context, Fronts( view ), m_LightPs.Get(), m_LightLeavesPs.Get() );
        ID3D11ShaderResourceView * const none[3] = {};
        context->PSSetShaderResources( 0, 3, none );
        BakedLight::Unbind( context );
        context->OMSetRenderTargets( 0, nullptr, nullptr );
        return m_LightView.Get();
    }

    // Depth first, so that the light is worked out once per pixel. Leaves the track and the constants bound, the light empty.
    void SunShadow::DrawTrackDepth( ID3D11DeviceContext * context, const View & view, UINT width, UINT height )
    {
        const D3D11_VIEWPORT viewport = { 0.0f, 0.0f, static_cast<float>(width), static_cast<float>(height), 0.0f, 1.0f };
        const D3D11_RECT scissor = { 0, 0, static_cast<LONG>(width), static_cast<LONG>(height) };
        const float nothing[4] = {}, all[4] = { 1.0f, 1.0f, 1.0f, 1.0f };
        context->OMSetRenderTargets( 0, nullptr, m_LightDepth.Get() );
        context->ClearRenderTargetView( m_LightTarget.Get(), nothing );
        if (m_Baked.Ready())
            context->ClearRenderTargetView( m_CornerTarget.Get(), all );
        context->ClearDepthStencilView( m_LightDepth.Get(), D3D11_CLEAR_DEPTH, view.m_ReversedZ ? 0.0f : 1.0f, 0 );
        context->RSSetViewports( 1, &viewport );
        context->RSSetScissorRects( 1, &scissor );
        ID3D11RasterizerState * const fronts = Fronts( view );
        context->RSSetState( fronts );
        context->OMSetDepthStencilState( m_LightFirst[view.m_ReversedZ ? 1 : 0].Get(), 0 );
        context->OMSetBlendState( nullptr, nullptr, 0xFFFFFFFF );
        context->IASetPrimitiveTopology( D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST );
        context->IASetInputLayout( m_Layout.Get() );
        const UINT stride = sizeof( TrackVertex ), zero = 0;
        ID3D11Buffer * buffer = m_TrackBuffer.Get();
        context->IASetVertexBuffers( 0, 1, &buffer, &stride, &zero );
        ID3D11Buffer * constants = m_Constants.Get();
        context->VSSetConstantBuffers( 0, 1, &constants );
        context->PSSetConstantBuffers( 0, 1, &constants );
        context->VSSetShader( m_LightVs.Get(), nullptr, 0 );
        context->PSSetShader( nullptr, nullptr, 0 );
        context->Draw( m_SolidVertices, 0 );
        ID3D11SamplerState * wrap = m_Wrap.Get();
        context->PSSetSamplers( 0, 1, &wrap );
        context->PSSetShader( m_LightHolesPs.Get(), nullptr, 0 );
        DrawLeaves( context, fronts );
    }

    // All faces of the track whose texture is known: solid ones, hard ones whose texture may have holes, and leaves. As leaves a house
    // front with a hole in its texture let the sun through from behind.
    void SunShadow::DrawTrackFaces( ID3D11DeviceContext * context, ID3D11RasterizerState * fronts, ID3D11PixelShader * solid, ID3D11PixelShader * leaves )
    {
        context->PSSetShader( solid, nullptr, 0 );
        context->RSSetState( fronts );
        context->Draw( m_SolidVertices, 0 );
        const auto as_wall = [this]( const TrackMaterial & material ) { return m_AsSolid != 0 && LitAsWall( material.m_Id ); };
        for (const TrackMaterial & material : m_Materials)
            if (!material.m_Opaque && as_wall( material ) && m_Images.find( material.m_Id ) != m_Images.end())
                context->Draw( material.m_Count, m_AsSolid + material.m_First - m_SolidVertices );
        context->PSSetShader( leaves, nullptr, 0 );
        context->RSSetState( m_ReceiverRaster.Get() );
        for (const TrackMaterial & material : m_Materials)
            if (!material.m_Opaque && !as_wall( material ) && m_Images.find( material.m_Id ) != m_Images.end())
                context->Draw( material.m_Count, material.m_First );
    }

    // As LampLight and NightPS in shaders_sun.h.
    void SunShadow::LampsAt( const float place[3], float light[3] ) const
    {
        constexpr float ROOF = 0.65f; // share of the faces that look up, the rest are the sides
        std::fill_n( light, 3, 0.0f );
        for (const std::array<float, 8> & lamp : m_NightLampList)
        {
            const float x = lamp[0] - place[0], y = lamp[1] - place[1], z = lamp[2] - place[2], square = x * x + y * y + z * z, far_part = square * lamp[3];
            if (far_part >= 1.0f)
                continue;
            const float away = std::sqrt( std::max( square, 1e-4f ) ), edge = 1.0f - far_part;
            const float facing = ROOF * std::max( (y / away + 0.2f) / 1.2f, 0.0f ) + (1.0f - ROOF) * (std::hypot( x, z ) / away + 0.2f) / 1.2f;
            for (int b = 0; b < 3; ++b)
                light[b] += lamp[4 + static_cast<std::size_t>(b)] * facing * edge * edge / (1.0f + 4.0f * far_part);
        }
        const float most = std::max( { light[0], light[1], light[2], 1e-3f } ), least = std::min( { light[0], light[1], light[2] } );
        const float power = std::min( m_Settings.m_LampColour, most / std::max( most - least, 1e-4f ) ), brightest = most * m_Settings.m_LampNight;
        const float soft = brightest > 0.8f ? (1.1f - 0.3f * std::exp( (0.8f - brightest) / 0.3f )) / brightest : 1.0f;
        for (int b = 0; b < 3; ++b)
            light[b] = (most - (most - light[b]) * power) * m_Settings.m_LampNight * soft;
    }

    std::size_t SunShadow::NearLamps( const float place[3], bool night, float within, std::array<float, 8> * out, std::size_t most ) const
    {
        std::vector<std::pair<float, const std::array<float, 8> *>> found;
        for (const std::array<float, 8> & lamp : night ? m_NightLampList : m_DayLampList)
        {
            const float x = lamp[0] - place[0], y = lamp[1] - place[1], z = lamp[2] - place[2], square = x * x + y * y + z * z;
            if (square < within * within)
                found.emplace_back( square, &lamp );
        }
        const std::size_t number = std::min( found.size(), most );
        std::partial_sort( found.begin(), found.begin() + static_cast<std::ptrdiff_t>(number), found.end() );
        for (std::size_t i = 0; i < number; ++i)
        {
            out[i] = *found[i].second;
            const float brightest = std::max( { out[i][4], out[i][5], out[i][6], 1e-3f } ), least = std::min( { out[i][4], out[i][5], out[i][6] } );
            const float power = std::min( m_Settings.m_LampColour, brightest / std::max( brightest - least, 1e-4f ) ), level = std::min( brightest / 0.3f, 1.0f ) / brightest;
            for (std::size_t b = 4; b < 7; ++b)
                out[i][b] = (brightest - (brightest - out[i][b]) * power) * level;
        }
        return number;
    }

    // The triangles near lamps, with the light at t3 ... t5 bound or not. Depth of all that is seen drawn before.
    void SunShadow::DrawNightLamps( ID3D11DeviceContext * context, ID3D11RasterizerState * fronts, ID3D11PixelShader * solid, ID3D11PixelShader * leaves )
    {
        ID3D11ShaderResourceView * lamps[2] = { m_NightLampView.Get(), m_LampListView.Get() };
        context->PSSetShaderResources( 1, 2, lamps );
        context->PSSetShader( solid, nullptr, 0 );
        context->RSSetState( fronts );
        context->Draw( m_NightSolid, 0 );
        const auto there = [this]( const TrackGeometry::NightPart & part )
        {
            const auto image = m_Images.find( part.m_Id );
            return image != m_Images.end() && image->second;
        };
        for (const TrackGeometry::NightPart & part : m_NightParts)
            if (LitAsWall( part.m_Id ) && there( part ))
                context->Draw( part.m_CountAsSolid, part.m_FirstAsSolid );
        context->PSSetShader( leaves, nullptr, 0 );
        context->RSSetState( m_ReceiverRaster.Get() );
        for (const TrackGeometry::NightPart & part : m_NightParts)
            if (!LitAsWall( part.m_Id ) && there( part ))
                context->Draw( part.m_Count, part.m_First );
    }

    // As DrawLight; where lamps reach, their triangles come once more on top, with the values of the night in their corners.
    bool SunShadow::DrawNightWorld( ID3D11DeviceContext * context, const View & view, const std::vector<Caster> & casters, UINT width, UINT height )
    {
        ComPtr<ID3D11Device> device;
        context->GetDevice( device.Put() );
        if (!CreateLightTarget( device.Get(), width, height ))
            return false;
        const bool moon = m_Settings.m_Moon > 0.0f && view.m_Weather > 0.0f;
        if (moon)
            DrawMaps( context, view, casters );
        if (!UploadConstants( context, view, moon ? casters : std::vector<Caster>(), true ))
            return false;
        DrawTrackDepth( context, view, width, height );

        ID3D11RasterizerState * const fronts = Fronts( view );
        ID3D11ShaderResourceView * maps = m_MapView.Get();
        ID3D11SamplerState * compare = m_Compare.Get();
        ID3D11RenderTargetView * targets[2] = { m_LightTarget.Get(), m_CornerTarget.Get() };
        context->OMSetRenderTargets( 2, targets, m_LightDepth.Get() );
        m_Baked.Bind( context, true );
        context->OMSetDepthStencilState( m_LightSecond.Get(), 0 );
        context->PSSetShaderResources( 0, 1, &maps );
        context->PSSetSamplers( 0, 1, &compare );
        DrawTrackFaces( context, fronts, m_NightWorldPs[0].Get(), m_NightWorldPs[1].Get() );
        if (HasNight() && m_Settings.m_LampNight > 0.0f)
        {
            const UINT stride = sizeof( TrackVertex ), zero = 0;
            ID3D11Buffer * buffer = m_NightBuffer.Get();
            context->IASetVertexBuffers( 0, 1, &buffer, &stride, &zero );
            m_Baked.BindNightPlaces( context );
            DrawNightLamps( context, fronts, m_NightWorldPs[2].Get(), m_NightWorldPs[3].Get() );
        }
        ID3D11ShaderResourceView * const none[3] = {};
        context->PSSetShaderResources( 0, 3, none );
        BakedLight::Unbind( context );
        context->OMSetRenderTargets( 0, nullptr, nullptr );
        return true;
    }

    ID3D11ShaderResourceView * SunShadow::DrawNight( ID3D11DeviceContext * context, const View & view, const std::vector<Caster> & casters, UINT width, UINT height )
    {
        if (NightWhole() && width != 0 && height != 0)
            return DrawNightWorld( context, view, casters, width, height ) ? m_LightView.Get() : nullptr;
        if (!Ready() || !HasNight() || width == 0 || height == 0)
            return nullptr;
        ComPtr<ID3D11Device> device;
        context->GetDevice( device.Put() );
        if (!CreateLightTarget( device.Get(), width, height ) || !UploadConstants( context, view, {}, true ))
            return nullptr;

        // What stands before these triangles is not in the picture: the scene shader compares the distances (TrackSun).
        const D3D11_VIEWPORT viewport = { 0.0f, 0.0f, static_cast<float>(width), static_cast<float>(height), 0.0f, 1.0f };
        const D3D11_RECT scissor = { 0, 0, static_cast<LONG>(width), static_cast<LONG>(height) };
        const float nothing[4] = {};
        ID3D11RasterizerState * const both = m_ReceiverRaster.Get();
        ID3D11RasterizerState * const fronts = Fronts( view );
        context->OMSetRenderTargets( 0, nullptr, m_LightDepth.Get() );
        context->ClearRenderTargetView( m_LightTarget.Get(), nothing );
        context->ClearDepthStencilView( m_LightDepth.Get(), D3D11_CLEAR_DEPTH, view.m_ReversedZ ? 0.0f : 1.0f, 0 );
        context->RSSetViewports( 1, &viewport );
        context->RSSetScissorRects( 1, &scissor );
        context->RSSetState( fronts );
        context->OMSetDepthStencilState( m_LightFirst[view.m_ReversedZ ? 1 : 0].Get(), 0 );
        context->OMSetBlendState( nullptr, nullptr, 0xFFFFFFFF );
        context->IASetPrimitiveTopology( D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST );
        context->IASetInputLayout( m_Layout.Get() );
        const UINT stride = sizeof( TrackVertex ), zero = 0;
        ID3D11Buffer * buffer = m_NightBuffer.Get();
        context->IASetVertexBuffers( 0, 1, &buffer, &stride, &zero );
        ID3D11Buffer * constants = m_Constants.Get();
        context->VSSetConstantBuffers( 0, 1, &constants );
        context->PSSetConstantBuffers( 0, 1, &constants );
        context->VSSetShader( m_NightVs.Get(), nullptr, 0 );
        context->PSSetShader( nullptr, nullptr, 0 );
        context->Draw( m_NightSolid, 0 );
        context->RSSetState( both );
        ID3D11SamplerState * wrap = m_Wrap.Get();
        context->PSSetSamplers( 0, 1, &wrap );
        context->PSSetShader( m_LightHolesPs.Get(), nullptr, 0 );
        const auto texture_of = [this]( const TrackGeometry::NightPart & part )
        {
            const auto image = m_Images.find( part.m_Id );
            return image != m_Images.end() ? image->second.Get() : nullptr;
        };
        for (const TrackGeometry::NightPart & part : m_NightParts)
            if (ID3D11ShaderResourceView * texture = texture_of( part ); texture != nullptr)
            {
                context->PSSetShaderResources( 0, 1, &texture );
                context->RSSetState( LitAsWall( part.m_Id ) ? fronts : both );
                context->Draw( part.m_Count, part.m_First );
            }

        ID3D11RenderTargetView * target = m_LightTarget.Get();
        context->OMSetRenderTargets( 1, &target, m_LightDepth.Get() );
        context->OMSetDepthStencilState( m_LightSecond.Get(), 0 );
        ID3D11ShaderResourceView * const none[3] = {};
        context->PSSetShaderResources( 0, 1, none );
        DrawNightLamps( context, fronts, m_NightPs.Get(), m_NightLeavesPs.Get() );
        context->PSSetShaderResources( 0, 3, none );
        context->OMSetRenderTargets( 0, nullptr, nullptr );
        return m_LightView.Get();
    }
}
