// particle_layer.cpp – Smoke, dust and spray mixed in a picture of their own, see particle_layer.h.

#include "particle_layer.h"

#include "shaders_particlelayer.h"

namespace dx11z
{
    namespace
    {
        struct LayerConstants
        {
            std::int32_t m_Inside[4];
            float m_Buffer[4];
        };
    }

    bool ParticleLayer::Create( ID3D11Device * device, const CompileFn & compile, bool reversed_z )
    {
        Release();
        m_ReversedZ = reversed_z;
        constexpr std::size_t LENGTH = sizeof( shaders::PARTICLE_LAYER ) - 1;
        ComPtr<ID3DBlob> code;
        if (compile( shaders::PARTICLE_LAYER, LENGTH, "MainVS", "vs_4_0", code ))
            device->CreateVertexShader( code->GetBufferPointer(), code->GetBufferSize(), nullptr, m_Vs.Put() );
        if (compile( shaders::PARTICLE_LAYER, LENGTH, "FarPS", "ps_4_0", code ))
            device->CreatePixelShader( code->GetBufferPointer(), code->GetBufferSize(), nullptr, m_FarPs.Put() );
        if (compile( shaders::PARTICLE_LAYER, LENGTH, "NearPS", "ps_4_0", code ))
            device->CreatePixelShader( code->GetBufferPointer(), code->GetBufferSize(), nullptr, m_NearPs.Put() );
        if (compile( shaders::PARTICLE_LAYER, LENGTH, "DepthPS", "ps_4_0", code ))
            device->CreatePixelShader( code->GetBufferPointer(), code->GetBufferSize(), nullptr, m_DepthPs.Put() );
        if (compile( shaders::PARTICLE_LAYER, LENGTH, "HalfDepthPS", "ps_4_0", code ))
            device->CreatePixelShader( code->GetBufferPointer(), code->GetBufferSize(), nullptr, m_HalfDepthPs.Put() );

        D3D11_BUFFER_DESC buffer = {};
        buffer.ByteWidth = sizeof( LayerConstants );
        buffer.Usage = D3D11_USAGE_DYNAMIC;
        buffer.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
        buffer.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
        device->CreateBuffer( &buffer, nullptr, m_Constants.Put() );

        // Frame = light of the particles + share that stays x frame. The alpha of the frame stays.
        D3D11_BLEND_DESC blend = {};
        blend.RenderTarget[0].BlendEnable = TRUE;
        blend.RenderTarget[0].SrcBlend = D3D11_BLEND_ONE;
        blend.RenderTarget[0].DestBlend = D3D11_BLEND_SRC_ALPHA;
        blend.RenderTarget[0].BlendOp = D3D11_BLEND_OP_ADD;
        blend.RenderTarget[0].SrcBlendAlpha = D3D11_BLEND_ZERO;
        blend.RenderTarget[0].DestBlendAlpha = D3D11_BLEND_ONE;
        blend.RenderTarget[0].BlendOpAlpha = D3D11_BLEND_OP_ADD;
        blend.RenderTarget[0].RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_RED | D3D11_COLOR_WRITE_ENABLE_GREEN | D3D11_COLOR_WRITE_ENABLE_BLUE;
        device->CreateBlendState( &blend, m_Blend.Put() );

        // Far: samples behind the depth of the shader. Near: exactly the other ones.
        D3D11_DEPTH_STENCIL_DESC depth = {};
        depth.DepthEnable = TRUE;
        depth.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ZERO;
        depth.DepthFunc = reversed_z ? D3D11_COMPARISON_GREATER : D3D11_COMPARISON_LESS;
        device->CreateDepthStencilState( &depth, m_FarDepth.Put() );
        depth.DepthFunc = reversed_z ? D3D11_COMPARISON_LESS_EQUAL : D3D11_COMPARISON_GREATER_EQUAL;
        device->CreateDepthStencilState( &depth, m_NearDepth.Put() );
        depth.DepthFunc = D3D11_COMPARISON_ALWAYS;
        depth.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ALL;
        device->CreateDepthStencilState( &depth, m_FillDepth.Put() );

        D3D11_RASTERIZER_DESC raster = {};
        raster.FillMode = D3D11_FILL_SOLID;
        raster.CullMode = D3D11_CULL_NONE;
        raster.DepthClipEnable = TRUE;
        raster.ScissorEnable = TRUE;
        device->CreateRasterizerState( &raster, m_Raster.Put() );

        if (!m_Blend || !m_FarDepth || !m_NearDepth || !m_FillDepth || !m_Raster)
            Release();
        return Ready();
    }

    void ParticleLayer::Release()
    {
        *this = ParticleLayer();
    }

    bool ParticleLayer::Begin( ID3D11Device * device, ID3D11DeviceContext * context, UINT width, UINT height, ID3D11ShaderResourceView * depth, const D3D11_RECT & view, bool light, bool half )
    {
        if (!Ready() || depth == nullptr)
            return false;
        if (!m_Target || m_Width != width || m_Height != height || m_Light != light || m_Half != half)
        {
            m_Target.Reset();
            m_View.Reset();
            m_Texture.Reset();
            m_DepthTarget.Reset();
            m_DepthTexture.Reset();
            m_HalfTarget.Reset();
            m_HalfView.Reset();
            m_HalfTexture.Reset();
            m_Width = width;
            m_Height = height;
            m_Light = light;
            m_Half = half;
            D3D11_TEXTURE2D_DESC desc = {};
            desc.Width = half ? (width + 1) / 2 : width;
            desc.Height = half ? (height + 1) / 2 : height;
            desc.MipLevels = 1;
            desc.ArraySize = 1;
            // Not half floats for the normal picture: near white their steps are 32 times as wide as those of 16 bit numbers,
            // and thin layers would stop a few steps of the frame early again. Light above white needs them.
            desc.Format = light ? DXGI_FORMAT_R16G16B16A16_FLOAT : DXGI_FORMAT_R16G16B16A16_UNORM;
            desc.SampleDesc.Count = 1;
            desc.Usage = D3D11_USAGE_DEFAULT;
            desc.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
            D3D11_TEXTURE2D_DESC depth_desc = desc;
            depth_desc.Format = DXGI_FORMAT_D32_FLOAT;
            depth_desc.BindFlags = D3D11_BIND_DEPTH_STENCIL;
            D3D11_TEXTURE2D_DESC half_desc = desc;
            half_desc.Format = DXGI_FORMAT_R32_FLOAT;
            UINT support = 0;
            if (FAILED( device->CheckFormatSupport( desc.Format, &support ) ) || (support & D3D11_FORMAT_SUPPORT_BLENDABLE) == 0 ||
                FAILED( device->CreateTexture2D( &desc, nullptr, m_Texture.Put() ) ) ||
                FAILED( device->CreateRenderTargetView( m_Texture.Get(), nullptr, m_Target.Put() ) ) ||
                FAILED( device->CreateShaderResourceView( m_Texture.Get(), nullptr, m_View.Put() ) ) ||
                FAILED( device->CreateTexture2D( &depth_desc, nullptr, m_DepthTexture.Put() ) ) ||
                FAILED( device->CreateDepthStencilView( m_DepthTexture.Get(), nullptr, m_DepthTarget.Put() ) ) ||
                (half && (FAILED( device->CreateTexture2D( &half_desc, nullptr, m_HalfTexture.Put() ) ) ||
                FAILED( device->CreateRenderTargetView( m_HalfTexture.Get(), nullptr, m_HalfTarget.Put() ) ) ||
                FAILED( device->CreateShaderResourceView( m_HalfTexture.Get(), nullptr, m_HalfView.Put() ) ))))
            {
                m_Target.Reset();
                m_View.Reset();
                m_Texture.Reset();
                return false;
            }
        }
        const float empty[4] = { 0.0f, 0.0f, 0.0f, 1.0f };
        context->ClearRenderTargetView( m_Target.Get(), empty );
        ID3D11ShaderResourceView * none[2] = {};
        if (m_Half)
        {
            const float factor[4] = {};
            ID3D11RenderTargetView * scene = m_HalfTarget.Get();
            context->PSSetShaderResources( 2, 2, none ); // the draws of the frame before read it
            context->OMSetRenderTargets( 1, &scene, m_DepthTarget.Get() );
            context->OMSetBlendState( nullptr, factor, 0xFFFFFFFF );
        }
        else
            context->OMSetRenderTargets( 0, nullptr, m_DepthTarget.Get() );
        if (!Prepare( context, depth, Viewport(), Rect( view ), view ))
            return false;
        context->PSSetShader( m_Half ? m_HalfDepthPs.Get() : m_DepthPs.Get(), nullptr, 0 );
        context->OMSetDepthStencilState( m_FillDepth.Get(), 0 );
        context->Draw( 3, 0 );
        context->PSSetShaderResources( 0, 2, none );
        return true;
    }

    D3D11_VIEWPORT ParticleLayer::Viewport() const
    {
        const float scale = m_Half ? 0.5f : 1.0f;
        return { 0.0f, 0.0f, static_cast<float>(m_Width) * scale, static_cast<float>(m_Height) * scale, 0.0f, 1.0f };
    }

    D3D11_RECT ParticleLayer::Rect( const D3D11_RECT & full ) const
    {
        return m_Half ? D3D11_RECT{ full.left / 2, full.top / 2, (full.right + 1) / 2, (full.bottom + 1) / 2 } : full;
    }

    bool ParticleLayer::Prepare( ID3D11DeviceContext * context, ID3D11ShaderResourceView * scene, const D3D11_VIEWPORT & viewport, const D3D11_RECT & area, const D3D11_RECT & view )
    {
        D3D11_MAPPED_SUBRESOURCE mapped = {};
        if (FAILED( context->Map( m_Constants.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped ) ))
            return false;
        const LayerConstants constants = { { static_cast<std::int32_t>(view.left), static_cast<std::int32_t>(view.top), static_cast<std::int32_t>(view.right) - 1,
            static_cast<std::int32_t>(view.bottom) - 1 }, { m_ReversedZ ? 1.0f : 0.0f, m_Half ? 1.0f : 0.0f, 0.0f, 0.0f } };
        std::memcpy( mapped.pData, &constants, sizeof( constants ) );
        context->Unmap( m_Constants.Get(), 0 );

        ID3D11Buffer * buffer = m_Constants.Get();
        context->IASetInputLayout( nullptr );
        context->IASetPrimitiveTopology( D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST );
        context->VSSetShader( m_Vs.Get(), nullptr, 0 );
        context->PSSetConstantBuffers( 0, 1, &buffer );
        context->PSSetShaderResources( 1, 1, &scene );
        context->RSSetState( m_Raster.Get() );
        context->RSSetViewports( 1, &viewport );
        context->RSSetScissorRects( 1, &area );
        return true;
    }

    void ParticleLayer::LayerAlpha( D3D11_RENDER_TARGET_BLEND_DESC & blend, bool adds )
    {
        blend.SrcBlendAlpha = D3D11_BLEND_ZERO;
        blend.DestBlendAlpha = adds ? D3D11_BLEND_ONE : D3D11_BLEND_INV_SRC_ALPHA;
        blend.BlendOpAlpha = D3D11_BLEND_OP_ADD;
    }

    void ParticleLayer::Draw( ID3D11DeviceContext * context, ID3D11ShaderResourceView * depth, ID3D11RenderTargetView * target, ID3D11DepthStencilView * depth_target,
        const D3D11_RECT & area, const D3D11_RECT & view )
    {
        // Also unbinds the layer as a target, before it becomes a texture.
        context->OMSetRenderTargets( 1, &target, depth_target );
        if (!m_View || depth == nullptr || area.right <= area.left || area.bottom <= area.top)
            return;
        const D3D11_VIEWPORT viewport = { 0.0f, 0.0f, static_cast<float>(m_Width), static_cast<float>(m_Height), 0.0f, 1.0f };
        if (!Prepare( context, depth, viewport, area, view ))
            return;
        ID3D11ShaderResourceView * layer = m_View.Get();
        ID3D11ShaderResourceView * half = HalfScene();
        context->PSSetShaderResources( 0, 1, &layer );
        context->PSSetShaderResources( 2, 1, &half );
        const float factor[4] = {};
        context->OMSetBlendState( m_Blend.Get(), factor, 0xFFFFFFFF );

        context->PSSetShader( m_FarPs.Get(), nullptr, 0 );
        context->OMSetDepthStencilState( m_FarDepth.Get(), 0 );
        context->Draw( 3, 0 );
        context->PSSetShader( m_NearPs.Get(), nullptr, 0 );
        context->OMSetDepthStencilState( m_NearDepth.Get(), 0 );
        context->Draw( 3, 0 );

        ID3D11ShaderResourceView * none[3] = {};
        context->PSSetShaderResources( 0, 3, none );
    }
}
