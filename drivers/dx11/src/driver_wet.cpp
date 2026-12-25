#include "driver.h"

#include <algorithm>
#include <cmath>
#include <cstring>

// Reflection on the wet road (REFLEXION-WETTER.md 16.2b and 16.2c, '[Wet] Reflectivity', 'Ssr').

namespace dx11z
{
    bool Driver::WetTargets()
    {
        const UINT width = static_cast<UINT>(std::max( m_RenderWidth / 2, 1 ));
        const UINT height = static_cast<UINT>(std::max( m_RenderHeight / 2, 1 ));
        D3D11_TEXTURE2D_DESC have = {};
        if (m_WetSource[0])
            m_WetSource[0]->GetDesc( &have );
        if (m_WetSource[0] && m_WetSourceSrv[WET_TARGETS - 1] && have.Width == width && have.Height == height)
            return true;

        // All levels: the hits and the sky are looked up blurred.
        D3D11_TEXTURE2D_DESC desc = {};
        desc.Width = width;
        desc.Height = height;
        desc.MipLevels = 0;
        desc.ArraySize = 1;
        desc.Format = DXGI_FORMAT_R16G16B16A16_FLOAT;
        desc.SampleDesc.Count = 1;
        desc.Usage = D3D11_USAGE_DEFAULT;
        desc.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
        desc.MiscFlags = D3D11_RESOURCE_MISC_GENERATE_MIPS;
        WetRelease();
        bool made = true;
        for (int i = 0; i < WET_TARGETS; ++i)
        {
            made = made && SUCCEEDED( m_Device->CreateTexture2D( &desc, nullptr, m_WetSource[i].Put() ) ) &&
                SUCCEEDED( m_Device->CreateRenderTargetView( m_WetSource[i].Get(), nullptr, m_WetSourceRtv[i].Put() ) ) &&
                SUCCEEDED( m_Device->CreateShaderResourceView( m_WetSource[i].Get(), nullptr, m_WetSourceSrv[i].Put() ) );
        }
        Log( "Wet road reflection: source %ux%u with levels %s", width, height, made ? "created" : "FAILED" );
        if (!made)
            WetRelease();
        return made;
    }

    void Driver::WetRelease()
    {
        for (int i = 0; i < WET_TARGETS; ++i)
        {
            m_WetSourceRtv[i].Reset();
            m_WetSourceSrv[i].Reset();
            m_WetSource[i].Reset();
        }
    }

    // At the end of the queue run of the main view, after the water reflection, before the ambient occlusion and the HUD. The
    // road pixels carry the stencil value 8 (ApplyPipeline), so nothing in front of the road is touched.
    void Driver::DrawWetRoad()
    {
        if (!m_WetReflectOn || !m_ReflViewIsMain)
            return;
        const std::uint64_t marked = m_WetRoadDraws;
        m_WetRoadDraws = 0;
        const char * missing = nullptr;
        if (marked == 0)
            missing = "no road drawn";
        else if (!m_ReflCameraValid || !m_ReflWorldValid)
            missing = "camera not readable";
        else if (!m_WetSourcePs || !m_WetTracePs || !m_WetRoadPs || !m_ReflCompositeVs || !m_FrameView || !m_DepthView)
            missing = "shader or target missing";

        const ULONGLONG now = ::GetTickCount64();
        if (now >= m_WetReflectNextReport)
        {
            m_WetReflectNextReport = now + 10000;
            Log( "Wet road reflection (16.2b/c/d): gloss %.2f, reflectivity %.2f, ssr %d with %d steps, puddle cover %.2f, road draws %llu, near %.3f, drawn %llu times, now %s",
                m_WetGloss, m_ConfigWetReflectivity, m_ConfigWetSsr ? 1 : 0, m_ConfigWetSsrSteps, m_ConfigWetPuddles * m_WetGloss * m_WetGloss, static_cast<unsigned long long>(marked),
                m_ReflNear, static_cast<unsigned long long>(m_WetReflectRuns), missing != nullptr ? missing : "on" );
        }
        if (missing != nullptr)
            return;

        FrameLog::Scope frame_section( m_FrameLog, kFrameWet );

        if (!m_WetConstants)
        {
            D3D11_BUFFER_DESC desc = {};
            desc.ByteWidth = sizeof( float ) * 68;
            desc.Usage = D3D11_USAGE_DYNAMIC;
            desc.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
            desc.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
            m_Device->CreateBuffer( &desc, nullptr, m_WetConstants.Put() );
        }
        if (!m_WetRaster[0] || !m_WetRaster[1])
        {
            D3D11_RASTERIZER_DESC desc = {};
            desc.FillMode = D3D11_FILL_SOLID;
            desc.CullMode = D3D11_CULL_NONE;
            desc.DepthClipEnable = FALSE;
            m_Device->CreateRasterizerState( &desc, m_WetRaster[0].Put() );
            desc.ScissorEnable = TRUE;
            m_Device->CreateRasterizerState( &desc, m_WetRaster[1].Put() );
        }
        if (!m_WetBlend)
        {
            D3D11_BLEND_DESC desc = {};
            auto & target = desc.RenderTarget[0];
            target.BlendEnable = TRUE;
            target.SrcBlend = D3D11_BLEND_ONE;
            target.DestBlend = D3D11_BLEND_INV_SRC_ALPHA;
            target.BlendOp = D3D11_BLEND_OP_ADD;
            target.SrcBlendAlpha = D3D11_BLEND_ZERO;
            target.DestBlendAlpha = D3D11_BLEND_ONE;
            target.BlendOpAlpha = D3D11_BLEND_OP_ADD;
            target.RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL;
            m_Device->CreateBlendState( &desc, m_WetBlend.Put() );
        }
        if (!m_WetStencil)
        {
            D3D11_DEPTH_STENCIL_DESC desc = {};
            desc.DepthEnable = FALSE;
            desc.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ZERO;
            desc.DepthFunc = D3D11_COMPARISON_ALWAYS;
            desc.StencilEnable = TRUE;
            desc.StencilReadMask = 8;
            desc.StencilWriteMask = 0;
            desc.FrontFace.StencilFunc = D3D11_COMPARISON_EQUAL;
            desc.FrontFace.StencilFailOp = D3D11_STENCIL_OP_KEEP;
            desc.FrontFace.StencilDepthFailOp = D3D11_STENCIL_OP_KEEP;
            desc.FrontFace.StencilPassOp = D3D11_STENCIL_OP_KEEP;
            desc.BackFace = desc.FrontFace;
            m_Device->CreateDepthStencilState( &desc, m_WetStencil.Put() );
        }

        m_Context->IASetPrimitiveTopology( D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST );
        D3D11_MAPPED_SUBRESOURCE mapped = {};
        if (!m_WetConstants || !m_WetRaster[0] || !m_WetRaster[1] || !m_WetBlend || !m_WetStencil || !WetTargets() || !PackStencil() ||
            !m_ReflMaskDepthSrv || !CopyFrame() || FAILED( m_Context->Map( m_WetConstants.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped ) ))
        {
            InvalidatePipeline();
            return;
        }
        {
            float c[68] = {};
            std::memcpy( c, m_ReflViewport.data(), sizeof( float ) * 4 );
            std::memcpy( c + 4, m_ReflViewOfClip.data(), sizeof( float ) * 16 );
            std::memcpy( c + 20, m_ReflClipOfView.data(), sizeof( float ) * 16 );
            c[36] = static_cast<float>(m_RenderWidth);
            c[37] = static_cast<float>(m_RenderHeight);
            c[38] = m_ReflNear;
            c[39] = static_cast<float>(m_RenderHeight) / 1080.0f;
            // World y (up) in view space: dot with the camera rows, z negated (ReadWorldCamera).
            c[40] = m_ReflWorldRows[1];
            c[41] = m_ReflWorldRows[4];
            c[42] = -m_ReflWorldRows[7];
            c[43] = m_WetGloss * m_ConfigWetReflectivity;
            c[44] = m_ConfigWetSsr ? 1.0f : 0.0f;
            c[45] = static_cast<float>(m_ConfigWetSsrSteps);
            c[46] = 60.0f;
            c[47] = m_ConfigWetReflectBlur;
            c[48] = static_cast<float>(m_ConfigWetDebug);
            c[49] = m_ConfigWetReflectSmooth;
            c[50] = m_WetDark;
            // 16.2d: the camera in the world for the puddles, which stay in place; they grow with the gloss.
            for (int i = 0; i < 3; ++i)
            {
                c[52 + i] = m_ReflWorldRows[i];
                c[56 + i] = m_ReflWorldRows[3 + i];
                c[60 + i] = m_ReflWorldRows[6 + i];
                c[64 + i] = m_ReflWorldPosition[i];
            }
            c[55] = m_ConfigWetPuddles * m_WetGloss * m_WetGloss;
            c[59] = m_ConfigWetPuddleSize;
            c[63] = m_ConfigWetLightStreak;
            std::memcpy( mapped.pData, c, sizeof( c ) );
        }
        m_Context->Unmap( m_WetConstants.Get(), 0 );

        m_Context->IASetInputLayout( nullptr );
        m_Context->VSSetShader( m_ReflCompositeVs.Get(), nullptr, 0 );
        ID3D11Buffer * constant_buffer = m_WetConstants.Get();
        m_Context->PSSetConstantBuffers( 0, 1, &constant_buffer );
        ID3D11SamplerState * sampler = m_PresentSampler.Get();
        m_Context->PSSetSamplers( 0, 1, &sampler );
        ID3D11ShaderResourceView * none[9] = {};
        const float factor[4] = {};

        // 1: the frame, its far part and the normals at half size, then their levels. 2: the reflection, also at half size.
        {
            const D3D11_VIEWPORT half = { 0, 0, static_cast<float>(std::max( m_RenderWidth / 2, 1 )),
                static_cast<float>(std::max( m_RenderHeight / 2, 1 )), 0, 1 };
            m_Context->RSSetViewports( 1, &half );
            m_Context->RSSetState( m_WetRaster[0].Get() );
            m_Context->OMSetBlendState( nullptr, factor, 0xFFFFFFFF );
            m_Context->OMSetDepthStencilState( nullptr, 0 );
            ID3D11RenderTargetView * targets[4] = { m_WetSourceRtv[0].Get(), m_WetSourceRtv[1].Get(), m_WetSourceRtv[2].Get(),
                m_WetSourceRtv[5].Get() };
            m_Context->OMSetRenderTargets( 4, targets, nullptr );
            ID3D11ShaderResourceView * views[4] = { m_ReflFrameCopyView.Get(), m_ReflMaskDepthSrv.Get(), nullptr, m_ReflMaskSrv.Get() };
            m_Context->PSSetShaderResources( 0, 4, views );
            m_Context->PSSetShader( m_WetSourcePs.Get(), nullptr, 0 );
            GpuContext()->Draw( 3, 0 );
            m_Context->OMSetRenderTargets( 0, nullptr, nullptr );
            m_Context->PSSetShaderResources( 0, 9, none );
            for (int i : { 0, 1, 2, 5 })
                GpuContext()->GenerateMips( m_WetSourceSrv[i].Get() );

            const float empty[4] = {};
            ID3D11RenderTargetView * trace[2] = { m_WetSourceRtv[3].Get(), m_WetSourceRtv[4].Get() };
            GpuContext()->ClearRenderTargetView( trace[0], empty );
            GpuContext()->ClearRenderTargetView( trace[1], empty );
            m_Context->OMSetRenderTargets( 2, trace, nullptr );
            ID3D11ShaderResourceView * inputs[9] = { m_WetSourceSrv[0].Get(), m_ReflMaskDepthSrv.Get(), m_WetSourceSrv[1].Get(), m_ReflMaskSrv.Get(),
                m_WetSourceSrv[2].Get(), nullptr, nullptr, nullptr, m_WetSourceSrv[5].Get() };
            m_Context->PSSetShaderResources( 0, 9, inputs );
            m_Context->PSSetShader( m_WetTracePs.Get(), nullptr, 0 );
            GpuContext()->Draw( 3, 0 );
            m_Context->OMSetRenderTargets( 0, nullptr, nullptr );
            m_Context->PSSetShaderResources( 0, 9, none );
            GpuContext()->GenerateMips( m_WetSourceSrv[3].Get() );
            GpuContext()->GenerateMips( m_WetSourceSrv[4].Get() );
        }

        // 3: the reflection over the road pixels of the frame.
        const D3D11_VIEWPORT full = { 0, 0, static_cast<float>(m_RenderWidth), static_cast<float>(m_RenderHeight), 0, 1 };
        m_Context->RSSetViewports( 1, &full );
        const D3D11_RECT scissor = m_ReflClip;
        m_Context->RSSetScissorRects( 1, &scissor );
        m_Context->RSSetState( m_WetRaster[1].Get() );
        m_Context->OMSetBlendState( m_WetBlend.Get(), factor, 0xFFFFFFFF );
        m_Context->OMSetDepthStencilState( m_WetStencil.Get(), 8 );
        ID3D11RenderTargetView * target = m_FrameView.Get();
        m_Context->OMSetRenderTargets( 1, &target, m_DepthView.Get() );
        ID3D11ShaderResourceView * views[9] = { m_WetSourceSrv[0].Get(), m_ReflMaskDepthSrv.Get(), nullptr, nullptr, m_WetSourceSrv[2].Get(),
            m_WetSourceSrv[3].Get(), m_WetSourceSrv[4].Get(), m_ReflFrameCopyView.Get(), m_WetSourceSrv[5].Get() };
        m_Context->PSSetShaderResources( 0, 9, views );
        m_Context->PSSetShader( m_WetRoadPs.Get(), nullptr, 0 );
        GpuContext()->Draw( 3, 0 );
        m_Context->PSSetShaderResources( 0, 9, none );
        ++m_WetReflectRuns;
        InvalidatePipeline();
    }
}
