#include "grass_draw.h"

#include "shaders_crash.h"
#include "shaders_grass.h"
#include "shaders_leaves.h"
#include "shaders_scene.h"

#include <algorithm>
#include <cstring>
#include <iterator>
#include <string>

namespace dx11z
{
    bool GrassDraw::Create( ID3D11Device * device, const LeafDraw::CompileFn & compile, bool reversed_z )
    {
        *this = GrassDraw();
        const std::string source = std::string( "#define LOOSE 1\n" ) + shaders::TRACK_SUN + shaders::LITTER + shaders::GRASS + shaders::CRASH;
        ComPtr<ID3DBlob> vs, ps, dust_vs, dust_ps, part_vs, part_ps;
        if (!compile( source.c_str(), source.size(), "GrassVS", "vs_5_0", vs ) || !compile( source.c_str(), source.size(), "GrassPS", "ps_5_0", ps ) ||
            !compile( source.c_str(), source.size(), "DustVS", "vs_5_0", dust_vs ) || !compile( source.c_str(), source.size(), "DustPS", "ps_5_0", dust_ps ) ||
            !compile( source.c_str(), source.size(), "PartVS", "vs_5_0", part_vs ) || !compile( source.c_str(), source.size(), "PartPS", "ps_5_0", part_ps ))
            return false;
        const D3D11_INPUT_ELEMENT_DESC layout[] =
        {
            { "PLACE", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 0, D3D11_INPUT_PER_INSTANCE_DATA, 1 },
            { "TURN", 0, DXGI_FORMAT_R16G16B16A16_SNORM, 0, 12, D3D11_INPUT_PER_INSTANCE_DATA, 1 },
            { "LIGHT", 0, DXGI_FORMAT_R8G8B8A8_UNORM, 0, 20, D3D11_INPUT_PER_INSTANCE_DATA, 1 },
            { "LOOK", 0, DXGI_FORMAT_R8G8B8A8_UNORM, 0, 24, D3D11_INPUT_PER_INSTANCE_DATA, 1 },
            { "TINT", 0, DXGI_FORMAT_R8G8B8A8_UNORM, 0, 28, D3D11_INPUT_PER_INSTANCE_DATA, 1 },
            { "GROUND", 0, DXGI_FORMAT_R32_FLOAT, 0, 32, D3D11_INPUT_PER_INSTANCE_DATA, 1 },
        };
        D3D11_BUFFER_DESC buffer = {};
        buffer.ByteWidth = sizeof( LeafDraw::Constants );
        buffer.Usage = D3D11_USAGE_DYNAMIC;
        buffer.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
        buffer.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
        bool ok = SUCCEEDED( device->CreateVertexShader( vs->GetBufferPointer(), vs->GetBufferSize(), nullptr, m_Vs.Put() ) ) &&
            SUCCEEDED( device->CreatePixelShader( ps->GetBufferPointer(), ps->GetBufferSize(), nullptr, m_Ps.Put() ) ) &&
            SUCCEEDED( device->CreateVertexShader( dust_vs->GetBufferPointer(), dust_vs->GetBufferSize(), nullptr, m_DustVs.Put() ) ) &&
            SUCCEEDED( device->CreatePixelShader( dust_ps->GetBufferPointer(), dust_ps->GetBufferSize(), nullptr, m_DustPs.Put() ) ) &&
            SUCCEEDED( device->CreateVertexShader( part_vs->GetBufferPointer(), part_vs->GetBufferSize(), nullptr, m_PartVs.Put() ) ) &&
            SUCCEEDED( device->CreatePixelShader( part_ps->GetBufferPointer(), part_ps->GetBufferSize(), nullptr, m_PartPs.Put() ) ) &&
            SUCCEEDED( device->CreateInputLayout( layout, static_cast<UINT>(std::size( layout )), vs->GetBufferPointer(), vs->GetBufferSize(), m_Layout.Put() ) ) &&
            SUCCEEDED( device->CreateBuffer( &buffer, nullptr, m_Constants.Put() ) );
        buffer.ByteWidth = static_cast<UINT>((GrassThrow::MOST + CrashParts::MOST + GrassThrow::MOST_DUST) * sizeof( GrassPiece ));
        buffer.BindFlags = D3D11_BIND_VERTEX_BUFFER;
        ok = ok && SUCCEEDED( device->CreateBuffer( &buffer, nullptr, m_Pieces.Put() ) );
        for (int i = 0; i < 3; ++i)
        {
            D3D11_BLEND_DESC blend = {};
            blend.AlphaToCoverageEnable = i == 1;
            D3D11_RENDER_TARGET_BLEND_DESC & target = blend.RenderTarget[0];
            // The alpha of the frame stays.
            target.RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_RED | D3D11_COLOR_WRITE_ENABLE_GREEN | D3D11_COLOR_WRITE_ENABLE_BLUE;
            target.BlendEnable = i == 2;
            target.SrcBlend = target.SrcBlendAlpha = D3D11_BLEND_ONE;
            target.DestBlend = target.DestBlendAlpha = D3D11_BLEND_INV_SRC_ALPHA;
            target.BlendOp = target.BlendOpAlpha = D3D11_BLEND_OP_ADD;
            ok = ok && SUCCEEDED( device->CreateBlendState( &blend, m_Blend[i].Put() ) );
        }
        // As for the leaves: the marks of the road (wet reflection) do not count for the pieces on it.
        D3D11_DEPTH_STENCIL_DESC depth = {};
        depth.DepthEnable = TRUE;
        depth.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ALL;
        depth.DepthFunc = reversed_z ? D3D11_COMPARISON_GREATER_EQUAL : D3D11_COMPARISON_LESS_EQUAL;
        depth.StencilEnable = TRUE;
        depth.StencilReadMask = depth.StencilWriteMask = 0xFF;
        depth.FrontFace = { D3D11_STENCIL_OP_KEEP, D3D11_STENCIL_OP_KEEP, D3D11_STENCIL_OP_REPLACE, D3D11_COMPARISON_ALWAYS };
        depth.BackFace = depth.FrontFace;
        ok = ok && SUCCEEDED( device->CreateDepthStencilState( &depth, m_Depth.Put() ) );
        depth.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ZERO;
        depth.StencilEnable = FALSE;
        ok = ok && SUCCEEDED( device->CreateDepthStencilState( &depth, m_DustDepth.Put() ) );
        D3D11_RASTERIZER_DESC raster = {};
        raster.FillMode = D3D11_FILL_SOLID;
        raster.CullMode = D3D11_CULL_NONE;
        raster.DepthClipEnable = TRUE;
        raster.ScissorEnable = TRUE;
        raster.MultisampleEnable = TRUE;
        return ok && SUCCEEDED( device->CreateRasterizerState( &raster, m_Raster.Put() ) );
    }

    void GrassDraw::Draw( ID3D11DeviceContext * context, GrassThrow & grass, const CrashParts & crash, LeafDraw::Constants & constants, bool multisampled )
    {
        const std::vector<GrassPiece> & pieces = grass.Pieces();
        const std::vector<GrassPiece> & dust = grass.Dust( constants.m_Eye );
        const std::size_t solid = std::min( pieces.size(), GrassThrow::MOST ), soft = std::min( dust.size(), GrassThrow::MOST_DUST ),
            parts = std::min( crash.Pieces().size(), CrashParts::MOST );
        if (!Ready() || solid + parts + soft == 0)
            return;
        constants.m_Depth[3] = multisampled ? 1.0f : 0.0f;
        D3D11_MAPPED_SUBRESOURCE mapped = {};
        if (FAILED( context->Map( m_Constants.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped ) ))
            return;
        std::memcpy( mapped.pData, &constants, sizeof( constants ) );
        context->Unmap( m_Constants.Get(), 0 );
        if (FAILED( context->Map( m_Pieces.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped ) ))
            return;
        auto * to = static_cast<GrassPiece *>(mapped.pData);
        std::copy_n( pieces.data(), solid, to );
        std::copy_n( crash.Pieces().data(), parts, to + solid );
        std::copy_n( dust.data(), soft, to + solid + parts );
        context->Unmap( m_Pieces.Get(), 0 );

        ID3D11Buffer * buffer = m_Constants.Get();
        context->VSSetConstantBuffers( 0, 1, &buffer );
        context->PSSetConstantBuffers( 0, 1, &buffer );
        context->IASetInputLayout( m_Layout.Get() );
        context->IASetPrimitiveTopology( D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST );
        context->RSSetState( m_Raster.Get() );
        const UINT stride = sizeof( GrassPiece ), offset = 0;
        buffer = m_Pieces.Get();
        context->IASetVertexBuffers( 0, 1, &buffer, &stride, &offset );
        const float factor[4] = {};
        context->OMSetBlendState( m_Blend[multisampled ? 1 : 0].Get(), factor, 0xFFFFFFFF );
        context->OMSetDepthStencilState( m_Depth.Get(), 0 );
        if (parts > 0)
        {
            context->VSSetShader( m_PartVs.Get(), nullptr, 0 );
            context->PSSetShader( m_PartPs.Get(), nullptr, 0 );
            context->DrawInstanced( 36, static_cast<UINT>(parts), 0, static_cast<UINT>(solid) );
        }
        if (solid > 0)
        {
            context->VSSetShader( m_Vs.Get(), nullptr, 0 );
            context->PSSetShader( m_Ps.Get(), nullptr, 0 );
            context->DrawInstanced( 24, static_cast<UINT>(solid), 0, 0 );
        }
        if (soft > 0)
        {
            context->VSSetShader( m_DustVs.Get(), nullptr, 0 );
            context->PSSetShader( m_DustPs.Get(), nullptr, 0 );
            context->OMSetBlendState( m_Blend[2].Get(), factor, 0xFFFFFFFF );
            context->OMSetDepthStencilState( m_DustDepth.Get(), 0 );
            context->DrawInstanced( 6, static_cast<UINT>(soft), 0, static_cast<UINT>(solid + parts) );
        }
    }
}
