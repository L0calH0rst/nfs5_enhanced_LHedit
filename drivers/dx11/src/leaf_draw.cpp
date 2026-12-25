#include "leaf_draw.h"

#include "shaders_leaves.h"
#include "shaders_scene.h"

#include <algorithm>
#include <cstring>
#include <iterator>
#include <string>

namespace dx11z
{
    bool LeafDraw::Create( ID3D11Device * device, const CompileFn & compile, bool reversed_z )
    {
        *this = LeafDraw();
        const std::string source = std::string( "#define LOOSE 1\n" ) + shaders::TRACK_SUN + shaders::LITTER + shaders::LEAVES;
        ComPtr<ID3DBlob> vs, ps;
        if (!compile( source.c_str(), source.size(), "LeafVS", "vs_5_0", vs ) || !compile( source.c_str(), source.size(), "LeafPS", "ps_5_0", ps ))
            return false;
        const D3D11_INPUT_ELEMENT_DESC layout[] =
        {
            { "PLACE", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 0, D3D11_INPUT_PER_INSTANCE_DATA, 1 },
            { "TURN", 0, DXGI_FORMAT_R16G16B16A16_SNORM, 0, 12, D3D11_INPUT_PER_INSTANCE_DATA, 1 },
            { "LIGHT", 0, DXGI_FORMAT_R8G8B8A8_UNORM, 0, 20, D3D11_INPUT_PER_INSTANCE_DATA, 1 },
            { "LOOK", 0, DXGI_FORMAT_R8G8B8A8_UNORM, 0, 24, D3D11_INPUT_PER_INSTANCE_DATA, 1 },
            { "GROUND", 0, DXGI_FORMAT_R32_FLOAT, 0, 28, D3D11_INPUT_PER_INSTANCE_DATA, 1 },
        };
        D3D11_BUFFER_DESC buffer = {};
        buffer.ByteWidth = sizeof( Constants );
        buffer.Usage = D3D11_USAGE_DYNAMIC;
        buffer.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
        buffer.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
        bool ok = SUCCEEDED( device->CreateVertexShader( vs->GetBufferPointer(), vs->GetBufferSize(), nullptr, m_Vs.Put() ) ) &&
            SUCCEEDED( device->CreatePixelShader( ps->GetBufferPointer(), ps->GetBufferSize(), nullptr, m_Ps.Put() ) ) &&
            SUCCEEDED( device->CreateInputLayout( layout, static_cast<UINT>(std::size( layout )), vs->GetBufferPointer(), vs->GetBufferSize(), m_Layout.Put() ) ) &&
            SUCCEEDED( device->CreateBuffer( &buffer, nullptr, m_Constants.Put() ) );
        for (int i = 0; i < 2; ++i)
        {
            D3D11_BLEND_DESC blend = {};
            blend.AlphaToCoverageEnable = i == 1;
            // The alpha of the frame stays, it is only the coverage here.
            blend.RenderTarget[0].RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_RED | D3D11_COLOR_WRITE_ENABLE_GREEN | D3D11_COLOR_WRITE_ENABLE_BLUE;
            ok = ok && SUCCEEDED( device->CreateBlendState( &blend, m_Blend[i].Put() ) );
        }
        D3D11_DEPTH_STENCIL_DESC depth = {};
        depth.DepthEnable = TRUE;
        depth.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ALL;
        depth.DepthFunc = reversed_z ? D3D11_COMPARISON_GREATER_EQUAL : D3D11_COMPARISON_LESS_EQUAL;
        // The marks of the road (wet reflection) do not count for the leaves on it.
        depth.StencilEnable = TRUE;
        depth.StencilReadMask = depth.StencilWriteMask = 0xFF;
        depth.FrontFace = { D3D11_STENCIL_OP_KEEP, D3D11_STENCIL_OP_KEEP, D3D11_STENCIL_OP_REPLACE, D3D11_COMPARISON_ALWAYS };
        depth.BackFace = depth.FrontFace;
        D3D11_RASTERIZER_DESC raster = {};
        raster.FillMode = D3D11_FILL_SOLID;
        raster.CullMode = D3D11_CULL_NONE;
        raster.DepthClipEnable = TRUE;
        raster.ScissorEnable = TRUE;
        raster.MultisampleEnable = TRUE;
        return ok && SUCCEEDED( device->CreateDepthStencilState( &depth, m_Depth.Put() ) ) && SUCCEEDED( device->CreateRasterizerState( &raster, m_Raster.Put() ) );
    }

    bool LeafDraw::SetLeaves( ID3D11Device * device, const LeafLitter & litter, std::size_t most_flying )
    {
        m_Lying.Reset();
        m_Flying.Reset();
        m_MostFlying = most_flying;
        if (!m_Vs || litter.Leaves().empty() || most_flying == 0)
            return false;
        D3D11_BUFFER_DESC desc = {};
        desc.ByteWidth = static_cast<UINT>(litter.Leaves().size() * sizeof( LitterLeaf ));
        desc.Usage = D3D11_USAGE_DEFAULT;
        desc.BindFlags = D3D11_BIND_VERTEX_BUFFER;
        const D3D11_SUBRESOURCE_DATA data = { litter.Leaves().data(), 0, 0 };
        if (FAILED( device->CreateBuffer( &desc, &data, m_Lying.Put() ) ))
            return false;
        desc.ByteWidth = static_cast<UINT>(most_flying * sizeof( LitterLeaf ));
        desc.Usage = D3D11_USAGE_DYNAMIC;
        desc.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
        return SUCCEEDED( device->CreateBuffer( &desc, nullptr, m_Flying.Put() ) );
    }

    std::size_t LeafDraw::Draw( ID3D11DeviceContext * context, LeafLitter & litter, Constants & constants, bool multisampled )
    {
        if (!Ready())
            return 0;
        // What cars have moved since the last frame, also in cells that are out of sight now.
        std::vector<LeafLitter::Cell> & cells = litter.Cells();
        for (const std::uint32_t c : litter.Near())
        {
            if (!cells[c].m_Changed)
                continue;
            cells[c].m_Changed = false;
            const D3D11_BOX box = { static_cast<UINT>(cells[c].m_First * sizeof( LitterLeaf )), 0, 0, static_cast<UINT>((cells[c].m_First + cells[c].m_Count) * sizeof( LitterLeaf )), 1, 1 };
            context->UpdateSubresource( m_Lying.Get(), 0, &box, litter.Leaves().data() + cells[c].m_First, 0, 0 );
        }
        constants.m_Depth[3] = multisampled ? 1.0f : 0.0f;
        D3D11_MAPPED_SUBRESOURCE mapped = {};
        if (FAILED( context->Map( m_Constants.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped ) ))
            return 0;
        std::memcpy( mapped.pData, &constants, sizeof( constants ) );
        context->Unmap( m_Constants.Get(), 0 );
        const std::size_t flying = std::min( litter.Flying().size(), m_MostFlying );
        if (flying > 0)
        {
            if (FAILED( context->Map( m_Flying.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped ) ))
                return 0;
            std::memcpy( mapped.pData, litter.Flying().data(), flying * sizeof( LitterLeaf ) );
            context->Unmap( m_Flying.Get(), 0 );
        }

        ID3D11Buffer * buffer = m_Constants.Get();
        context->VSSetConstantBuffers( 0, 1, &buffer );
        context->PSSetConstantBuffers( 0, 1, &buffer );
        context->VSSetShader( m_Vs.Get(), nullptr, 0 );
        context->PSSetShader( m_Ps.Get(), nullptr, 0 );
        context->IASetInputLayout( m_Layout.Get() );
        context->IASetPrimitiveTopology( D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST );
        const float factor[4] = {};
        context->OMSetBlendState( m_Blend[multisampled ? 1 : 0].Get(), factor, 0xFFFFFFFF );
        context->OMSetDepthStencilState( m_Depth.Get(), 0 );
        context->RSSetState( m_Raster.Get() );
        const UINT stride = sizeof( LitterLeaf ), offset = 0;
        constexpr UINT CORNERS = 24;
        std::size_t drawn = 0;
        buffer = m_Lying.Get();
        context->IASetVertexBuffers( 0, 1, &buffer, &stride, &offset );
        for (const std::uint32_t c : litter.Near())
        {
            // Out of sight when all corners lie beyond one edge of the picture.
            const float * m = constants.m_ClipOfWorld;
            unsigned beyond = 0x1F;
            for (int corner = 0; corner < 8; ++corner)
            {
                const float p[3] = { (corner & 1) != 0 ? cells[c].m_High[0] : cells[c].m_Low[0], (corner & 2) != 0 ? cells[c].m_High[1] : cells[c].m_Low[1],
                    (corner & 4) != 0 ? cells[c].m_High[2] : cells[c].m_Low[2] };
                const auto at = [&]( int k ) { return p[0] * m[k] + p[1] * m[4 + k] + p[2] * m[8 + k] + m[12 + k]; };
                const float x = at( 0 ), y = at( 1 ), w = at( 3 );
                beyond &= (x < -w ? 1u : 0u) | (x > w ? 2u : 0u) | (y < -w ? 4u : 0u) | (y > w ? 8u : 0u) | (w < 0.0f ? 16u : 0u);
            }
            if (beyond != 0)
                continue;
            context->DrawInstanced( CORNERS, cells[c].m_Count, 0, cells[c].m_First );
            drawn += cells[c].m_Count;
        }
        if (flying > 0)
        {
            buffer = m_Flying.Get();
            context->IASetVertexBuffers( 0, 1, &buffer, &stride, &offset );
            context->DrawInstanced( CORNERS, static_cast<UINT>(flying), 0, 0 );
        }
        return drawn + flying;
    }
}
