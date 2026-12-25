// driver_reflect.cpp – Water and mirror reflections, the sky image and the sky edge fill.
// Part of the Driver class (driver.h); shared helpers are in driver_internal.h.

#include "driver_internal.h"

namespace dx11z
{
    // ---- Water reflections, doc/BUGS.md B15 §12 (way E) ----

    int Driver::QueryQueueList()
    {
        static LfspExport<LfspQueueListFn> queue_export( "LfspQueueList" );
        LfspQueueListFn fn = nullptr;

        if (queue_export.Get( fn ))
            Log( "Water: queue list from LFSP %s", fn != nullptr ? "found" : "not available (lfsp.asi missing or older than v7f), no reflections" );

        return fn != nullptr ? fn() : -1;
    }

    void Driver::NoteQueueList()
    {
        // The queue end also serves the ambient occlusion ('[AmbientOcclusion]'), with or without water reflections, and the lamp
        // glow measurement (B41a).
        // And the cloud layers (16.8), drawn at the start of a view's first queue run, and the near plane for 'ReversedZ'.
        const bool queue_users = m_ConfigReflections || m_ConfigAo || m_ConfigLampGlowMeasure || m_ConfigWetReflectivity > 0.0f || m_ConfigSun != 0;
        if (!(queue_users || m_ConfigClouds > 0 || m_ReversedZ) || !m_MirrorVs || !m_ReflCompositePs)
            return;

        const int list = std::max( QueryQueueList(), 0 );

        if (list == m_QueueList)
            return;

        // The pending batch still belongs to the old list.
        Flush();
        EndParticleLayer();
        const int previous = m_QueueList;
        m_QueueList = list;

        // Clip and camera belong to the view of this queue run: at its end the game may already have
        // switched to the next view (rear view mirror after the main view).
        if (previous == 0 && list > 0)
        {
            m_ReflSkyRun = false;
            // The run after the sky phase is the main view; later runs of the frame are the rear view mirror.
            m_ReflViewIsMain = m_ReflSkyPhase;
            if (m_ReflSkyPhase)
            {
                m_ReflSkyPhase = false;
                m_ReflSkyCount = m_ReflUsed;
                m_ReflSkyRun = m_ConfigReflectionSky != 0;
            }
            m_ReflShoreDraws = 0;
            if (queue_users)
                PrepareReflWeight();
            m_ReflClip = ScaledClip();
            m_ReflCameraValid = ReadCamera( m_ReflClipOfView.data(), m_ReflViewOfClip.data(), m_ReflViewport.data() );
            // World camera for the waves (9.14b). At the end of the run the rain may have set the view to the origin.
            ++m_ReflWorldReads;
            m_ReflWorldFresh = ReadWorldCamera( m_ReflWorldRows, m_ReflWorldPosition );
            if (m_ReflWorldFresh)
                m_ReflWorldValid = true;
            else
                ++m_ReflWorldFails;
            // Fog of this view for the ambient occlusion ('FogFade'), taken from its world draws.
            if (m_ReflViewIsMain)
                m_AoFogMode = -1;
            // Near plane of the view (R_View + 0x18, doc/re/STRUKTUREN.md 2.2): n of the game depth z = 1 - n / w.
            {
                std::uintptr_t context = 0;
                std::uintptr_t view = 0;
                float near_plane = 0.0f;
                if (SafeCopy( reinterpret_cast<const void *>(0x00628130), &context, 4 ) && context != 0 &&
                    SafeCopy( reinterpret_cast<const void *>(context + 0x10), &view, 4 ) && view != 0 &&
                    SafeCopy( reinterpret_cast<const void *>(view + 0x18), &near_plane, 4 ) && near_plane > 0.01f && near_plane < 10.0f)
                {
                    m_ReflNear = near_plane;
                    // Far plane (R_View + 0x24). A as a float, as the game keeps it: its rounding is in every z.
                    float far_plane = 0.0f;
                    if (SafeCopy( reinterpret_cast<const void *>(view + 0x24), &far_plane, 4 ) && far_plane > near_plane * 2.0f && far_plane < 1e7f)
                    {
                        const float a = far_plane / (far_plane - near_plane);
                        m_DepthScale = a * near_plane;
                        m_DepthOffset = a - 1.0f;
                        m_DepthFar = far_plane;
                    }
                    else
                    {
                        m_DepthScale = near_plane;
                        m_DepthOffset = 0.0f;
                        m_DepthFar = 0.0f;
                    }
                }
            }
            // After the sky, before the world of this view (16.8). The sun below the clouds.
            if (m_ConfigSun != 0)
                DrawSunDisc( m_ReflViewIsMain );
            if (m_ConfigClouds > 0)
                DrawClouds( m_ReflViewIsMain );
            if (m_ReflViewIsMain && WaterTrackOn())
                UpdateWaterTrack();
            // The new light of the track ('[SunShadows] NewLight'), read by the world draws of this view.
            if (m_ReflViewIsMain && NewTrackLightOn())
                DrawTrackLight();
        }

        if (previous > 0 && list == 0)
        {
            // B41a: before the reflections, the depth of the view is complete here.
            TestLampGlows();
            // The light of the track itself, before anything mirrors or darkens it.
            if (m_ConfigSun != 0)
                DrawSunShadows();
            DrawLeaves();
            if (m_ConfigReflections)
                DrawReflections();
            DrawWetRoad();
            // Ambient occlusion after the world, the cars and the water, before the HUD; main view only.
            if (m_ConfigAo && m_ReflViewIsMain)
                DrawAmbientOcclusion();
            if (m_ReflViewIsMain)
                DrawEyes();
        }
    }

    void Driver::PrepareReflWeight()
    {
        if (m_ConfigShoreTextures.empty() || m_RenderWidth <= 0 || m_RenderHeight <= 0)
            return;

        D3D11_TEXTURE2D_DESC have = {};
        if (m_ReflWeight)
            m_ReflWeight->GetDesc( &have );

        if (!m_ReflWeight || have.Width != static_cast<UINT>(m_RenderWidth) || have.Height != static_cast<UINT>(m_RenderHeight))
        {
            m_ReflWeightRtv.Reset();
            m_ReflWeightSrv.Reset();
            m_ReflWeight.Reset();
            D3D11_TEXTURE2D_DESC desc = {};
            desc.Width = static_cast<UINT>(m_RenderWidth);
            desc.Height = static_cast<UINT>(m_RenderHeight);
            desc.MipLevels = 1;
            desc.ArraySize = 1;
            desc.Format = DXGI_FORMAT_R8_UNORM;
            desc.SampleDesc.Count = 1;
            desc.Usage = D3D11_USAGE_DEFAULT;
            desc.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
            if (FAILED( m_Device->CreateTexture2D( &desc, nullptr, m_ReflWeight.Put() ) ) ||
                FAILED( m_Device->CreateRenderTargetView( m_ReflWeight.Get(), nullptr, m_ReflWeightRtv.Put() ) ) ||
                FAILED( m_Device->CreateShaderResourceView( m_ReflWeight.Get(), nullptr, m_ReflWeightSrv.Put() ) ))
            {
                m_ReflWeightRtv.Reset();
                m_ReflWeightSrv.Reset();
                m_ReflWeight.Reset();
                return;
            }
        }

        if (!m_ReflWeightBlend)
        {
            // weight = weight * (1 - alpha), the target starts at 1.
            D3D11_BLEND_DESC desc = {};
            auto & target = desc.RenderTarget[0];
            target.BlendEnable = TRUE;
            target.SrcBlend = D3D11_BLEND_ZERO;
            target.DestBlend = D3D11_BLEND_INV_SRC_ALPHA;
            target.BlendOp = D3D11_BLEND_OP_ADD;
            target.SrcBlendAlpha = D3D11_BLEND_ZERO;
            target.DestBlendAlpha = D3D11_BLEND_ONE;
            target.BlendOpAlpha = D3D11_BLEND_OP_ADD;
            target.RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_RED;
            m_Device->CreateBlendState( &desc, m_ReflWeightBlend.Put() );
        }

        const float one[4] = { 1.0f, 1.0f, 1.0f, 1.0f };
        GpuContext()->ClearRenderTargetView( m_ReflWeightRtv.Get(), one );
    }

    // ---- Sky edge, doc/BUGS.md B32 ----

    bool Driver::BatchIsSky() const
    {
        const auto & render = m_D3D.m_Render;

        if (render[rs::ZFUNC] != 8 || m_BatchVertices.empty())
            return false;

        // As the profile tells the sky: depth func ALWAYS at the far end (z near 1, rhw tiny).
        float z_min = 1e30f, rhw_max = -1e30f;
        for (const TlVertex & v : m_BatchVertices)
        {
            z_min = std::min( z_min, v.m_Z );
            rhw_max = std::max( rhw_max, v.m_Rhw );
        }
        return z_min >= 0.99f && rhw_max < 0.05f;
    }

    void Driver::SkyEdgeFill()
    {
        FrameLog::Scope frame_section( m_FrameLog, kFrameSky );
        if (!m_Frame || !m_FrameView || !m_ReflCompositeVs || !m_SkyEdgeColumnPs || !m_SkyEdgeSmoothPs || !m_SkyEdgeFillPs || m_RenderWidth <= 0 ||
            m_RenderHeight <= 0)
            return;

        D3D11_TEXTURE2D_DESC desc = {};
        m_Frame->GetDesc( &desc );

        D3D11_TEXTURE2D_DESC have = {};
        if (m_SkyEdgeCopy)
            m_SkyEdgeCopy->GetDesc( &have );

        if (!m_SkyEdgeCopy || have.Width != desc.Width || have.Height != desc.Height || have.Format != desc.Format)
        {
            m_SkyEdgeCopyView.Reset();
            m_SkyEdgeCopy.Reset();
            D3D11_TEXTURE2D_DESC copy = desc;
            copy.MipLevels = 1;
            copy.ArraySize = 1;
            copy.SampleDesc.Count = 1;
            copy.SampleDesc.Quality = 0;
            copy.Usage = D3D11_USAGE_DEFAULT;
            copy.BindFlags = D3D11_BIND_SHADER_RESOURCE;
            copy.CPUAccessFlags = 0;
            copy.MiscFlags = 0;
            if (FAILED( m_Device->CreateTexture2D( &copy, nullptr, m_SkyEdgeCopy.Put() ) ) ||
                FAILED( m_Device->CreateShaderResourceView( m_SkyEdgeCopy.Get(), nullptr, m_SkyEdgeCopyView.Put() ) ))
            {
                m_SkyEdgeCopyView.Reset();
                m_SkyEdgeCopy.Reset();
                Log( "SkyEdgeFill: frame copy %ux%u failed, off", desc.Width, desc.Height );
                m_ConfigSkyEdgeFill = 0;
                return;
            }
        }

        const UINT width = static_cast<UINT>(m_RenderWidth);
        const UINT height = static_cast<UINT>(m_RenderHeight);

        have = {};
        if (m_SkyEdgeTable)
            m_SkyEdgeTable->GetDesc( &have );

        if (!m_SkyEdgeTable || !m_SkyEdgeSmooth || have.Width != width)
        {
            m_SkyEdgeTableRtv.Reset();
            m_SkyEdgeTableView.Reset();
            m_SkyEdgeTable.Reset();
            m_SkyEdgeSmoothRtv.Reset();
            m_SkyEdgeSmoothView.Reset();
            m_SkyEdgeSmooth.Reset();
            D3D11_TEXTURE2D_DESC table = {};
            table.Width = width;
            table.Height = 2;
            table.MipLevels = 1;
            table.ArraySize = 1;
            table.Format = DXGI_FORMAT_R32G32B32A32_FLOAT;
            table.SampleDesc.Count = 1;
            table.Usage = D3D11_USAGE_DEFAULT;
            table.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
            if (FAILED( m_Device->CreateTexture2D( &table, nullptr, m_SkyEdgeTable.Put() ) ) ||
                FAILED( m_Device->CreateRenderTargetView( m_SkyEdgeTable.Get(), nullptr, m_SkyEdgeTableRtv.Put() ) ) ||
                FAILED( m_Device->CreateShaderResourceView( m_SkyEdgeTable.Get(), nullptr, m_SkyEdgeTableView.Put() ) ) ||
                FAILED( m_Device->CreateTexture2D( &table, nullptr, m_SkyEdgeSmooth.Put() ) ) ||
                FAILED( m_Device->CreateRenderTargetView( m_SkyEdgeSmooth.Get(), nullptr, m_SkyEdgeSmoothRtv.Put() ) ) ||
                FAILED( m_Device->CreateShaderResourceView( m_SkyEdgeSmooth.Get(), nullptr, m_SkyEdgeSmoothView.Put() ) ))
            {
                m_SkyEdgeTableRtv.Reset();
                m_SkyEdgeTableView.Reset();
                m_SkyEdgeTable.Reset();
                m_SkyEdgeSmoothRtv.Reset();
                m_SkyEdgeSmoothView.Reset();
                m_SkyEdgeSmooth.Reset();
                Log( "SkyEdgeFill: edge table %u failed, off", width );
                m_ConfigSkyEdgeFill = 0;
                return;
            }
        }

        if (!m_SkyEdgeConstants)
        {
            D3D11_BUFFER_DESC buffer = {};
            buffer.ByteWidth = 48;
            buffer.Usage = D3D11_USAGE_DYNAMIC;
            buffer.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
            buffer.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
            if (FAILED( m_Device->CreateBuffer( &buffer, nullptr, m_SkyEdgeConstants.Put() ) ))
                return;
        }

        if (!m_SkyEdgeRaster)
        {
            D3D11_RASTERIZER_DESC raster = {};
            raster.FillMode = D3D11_FILL_SOLID;
            raster.CullMode = D3D11_CULL_NONE;
            raster.DepthClipEnable = FALSE;
            if (FAILED( m_Device->CreateRasterizerState( &raster, m_SkyEdgeRaster.Put() ) ))
                return;
        }

        // Smoothing radius 12 columns and soft seam 6 rows at 2560 x 1440, scaled with the render size.
        const float radius = std::max( 4.0f, std::round( 12.0f * static_cast<float>(width) / 2560.0f ) );
        const float seam = std::max( 3.0f, 6.0f * static_cast<float>(height) / 1440.0f );
        // Into the band '[Dx11] SkyEdgeBlend' rows (at 1440): the top rows of a 16 bit band texture keep a colour step there.
        const float seam_in = m_ConfigSkyEdgeBlend * static_cast<float>(height) / 1440.0f;
        float constants[12] = { m_SkyEdgeClear[0], m_SkyEdgeClear[1], m_SkyEdgeClear[2], 1.0f,
            static_cast<float>(width), static_cast<float>(height), radius, seam, seam_in, 0.0f, 0.0f, 0.0f };
        D3D11_MAPPED_SUBRESOURCE mapped = {};
        if (FAILED( m_Context->Map( m_SkyEdgeConstants.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped ) ))
            return;
        std::memcpy( mapped.pData, constants, sizeof( constants ) );
        m_Context->Unmap( m_SkyEdgeConstants.Get(), 0 );

        ID3D11ShaderResourceView * none[2] = {};
        m_Context->PSSetShaderResources( 0, 2, none );

        if (desc.SampleDesc.Count > 1)
            GpuContext()->ResolveSubresource( m_SkyEdgeCopy.Get(), 0, m_Frame.Get(), 0, desc.Format );
        else
            GpuContext()->CopyResource( m_SkyEdgeCopy.Get(), m_Frame.Get() );

        m_Context->OMSetBlendState( nullptr, nullptr, 0xFFFFFFFF );
        m_Context->OMSetDepthStencilState( nullptr, 0 );
        m_Context->RSSetState( m_SkyEdgeRaster.Get() );
        m_Context->IASetInputLayout( nullptr );
        m_Context->IASetPrimitiveTopology( D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST );
        m_Context->VSSetShader( m_ReflCompositeVs.Get(), nullptr, 0 );
        ID3D11Buffer * buffer = m_SkyEdgeConstants.Get();
        m_Context->PSSetConstantBuffers( 0, 1, &buffer );

        // Pass 1: per column the first fully covered pixel from the top (row 0) and from the bottom (row 1).
        ID3D11RenderTargetView * table_target = m_SkyEdgeTableRtv.Get();
        m_Context->OMSetRenderTargets( 1, &table_target, nullptr );
        D3D11_VIEWPORT viewport = { 0, 0, static_cast<float>(width), 2.0f, 0, 1 };
        m_Context->RSSetViewports( 1, &viewport );
        ID3D11ShaderResourceView * frame_view = m_SkyEdgeCopyView.Get();
        m_Context->PSSetShaderResources( 0, 1, &frame_view );
        m_Context->PSSetShader( m_SkyEdgeColumnPs.Get(), nullptr, 0 );
        GpuContext()->Draw( 3, 0 );

        // Pass 1b: edge colours averaged over the columns around, so neighbouring columns differ by almost nothing.
        ID3D11RenderTargetView * smooth_target = m_SkyEdgeSmoothRtv.Get();
        m_Context->OMSetRenderTargets( 1, &smooth_target, nullptr );
        ID3D11ShaderResourceView * table_views[2] = { nullptr, m_SkyEdgeTableView.Get() };
        m_Context->PSSetShaderResources( 0, 2, table_views );
        m_Context->PSSetShader( m_SkyEdgeSmoothPs.Get(), nullptr, 0 );
        GpuContext()->Draw( 3, 0 );
        m_Context->PSSetShaderResources( 0, 2, none );

        // Pass 2: the clear colour left in a pixel becomes the colour of the sky edge of its column. Depth stays as cleared.
        ID3D11RenderTargetView * frame_target = m_FrameView.Get();
        m_Context->OMSetRenderTargets( 1, &frame_target, nullptr );
        viewport = { 0, 0, static_cast<float>(width), static_cast<float>(height), 0, 1 };
        m_Context->RSSetViewports( 1, &viewport );
        ID3D11ShaderResourceView * views[2] = { m_SkyEdgeCopyView.Get(), m_SkyEdgeSmoothView.Get() };
        m_Context->PSSetShaderResources( 0, 2, views );
        m_Context->PSSetShader( m_SkyEdgeFillPs.Get(), nullptr, 0 );
        GpuContext()->Draw( 3, 0 );

        m_Context->PSSetShaderResources( 0, 2, none );
        InvalidatePipeline();
    }

    bool Driver::PrepareSkyImage()
    {
        FrameLog::Scope frame_section( m_FrameLog, kFrameSky );
        if (m_RenderWidth <= 0 || m_RenderHeight <= 0)
            return false;

        // '[Water] ReflectionSkyScale': the sky is smooth, half the render size is enough (9.13d).
        const UINT width = static_cast<UINT>(std::max( 1L, std::lround( m_RenderWidth * m_ConfigReflectionSkyScale ) ));
        const UINT height = static_cast<UINT>(std::max( 1L, std::lround( m_RenderHeight * m_ConfigReflectionSkyScale ) ));

        D3D11_TEXTURE2D_DESC have = {};
        if (m_ReflSky)
            m_ReflSky->GetDesc( &have );

        if (!m_ReflSky || have.Width != width || have.Height != height)
        {
            m_ReflSkyRtv.Reset();
            m_ReflSkyView.Reset();
            m_ReflSky.Reset();
            m_SkyImageFlip = 0xFFFFFFFFu; // B36: the new texture holds no sky yet
            D3D11_TEXTURE2D_DESC desc = {};
            desc.Width = width;
            desc.Height = height;
            desc.MipLevels = 1;
            desc.ArraySize = 1;
            desc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
            desc.SampleDesc.Count = 1;
            desc.Usage = D3D11_USAGE_DEFAULT;
            desc.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
            if (FAILED( m_Device->CreateTexture2D( &desc, nullptr, m_ReflSky.Put() ) ) ||
                FAILED( m_Device->CreateRenderTargetView( m_ReflSky.Get(), nullptr, m_ReflSkyRtv.Put() ) ) ||
                FAILED( m_Device->CreateShaderResourceView( m_ReflSky.Get(), nullptr, m_ReflSkyView.Put() ) ))
            {
                m_ReflSky.Reset();
                m_ReflSkyRtv.Reset();
                m_ReflSkyView.Reset();
                return false;
            }
        }
        return true;
    }

    bool Driver::CopyFrame()
    {
        if (!m_Frame)
            return false;

        D3D11_TEXTURE2D_DESC desc = {};
        m_Frame->GetDesc( &desc );

        D3D11_TEXTURE2D_DESC have = {};
        if (m_ReflFrameCopy)
            m_ReflFrameCopy->GetDesc( &have );

        if (!m_ReflFrameCopy || have.Width != desc.Width || have.Height != desc.Height || have.Format != desc.Format)
        {
            m_ReflFrameCopyView.Reset();
            m_ReflFrameCopy.Reset();
            desc.SampleDesc.Count = 1;
            desc.SampleDesc.Quality = 0;
            desc.BindFlags = D3D11_BIND_SHADER_RESOURCE;
            desc.CPUAccessFlags = 0;
            desc.MiscFlags = 0;
            if (FAILED( m_Device->CreateTexture2D( &desc, nullptr, m_ReflFrameCopy.Put() ) ) ||
                FAILED( m_Device->CreateShaderResourceView( m_ReflFrameCopy.Get(), nullptr, m_ReflFrameCopyView.Put() ) ))
            {
                m_ReflFrameCopy.Reset();
                m_ReflFrameCopyView.Reset();
                return false;
            }
            m_Frame->GetDesc( &desc );
        }

        if (desc.SampleDesc.Count > 1)
            GpuContext()->ResolveSubresource( m_ReflFrameCopy.Get(), 0, m_Frame.Get(), 0, desc.Format );
        else
            GpuContext()->CopyResource( m_ReflFrameCopy.Get(), m_Frame.Get() );
        return true;
    }

    bool Driver::CopyStencil()
    {
        if (!m_Depth)
            return false;

        D3D11_TEXTURE2D_DESC desc = {};
        m_Depth->GetDesc( &desc );

        D3D11_TEXTURE2D_DESC have = {};
        if (m_ReflStencil)
            m_ReflStencil->GetDesc( &have );

        if (!m_ReflStencil || have.Width != desc.Width || have.Height != desc.Height || have.SampleDesc.Count != desc.SampleDesc.Count)
        {
            m_ReflStencilView.Reset();
            m_ReflDepthCopyView.Reset();
            m_ReflStencil.Reset();
            // Same typeless group as the depth buffer, so the whole depth buffer copies over; read as stencil and as depth.
            desc.Format = m_ReversedZ ? DXGI_FORMAT_R32G8X24_TYPELESS : DXGI_FORMAT_R24G8_TYPELESS;
            desc.BindFlags = D3D11_BIND_SHADER_RESOURCE;
            desc.CPUAccessFlags = 0;
            desc.MiscFlags = 0;
            D3D11_SHADER_RESOURCE_VIEW_DESC view = {};
            view.Format = m_ReversedZ ? DXGI_FORMAT_X32_TYPELESS_G8X24_UINT : DXGI_FORMAT_X24_TYPELESS_G8_UINT;
            if (desc.SampleDesc.Count > 1)
            {
                view.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2DMS;
            }
            else
            {
                view.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D;
                view.Texture2D.MipLevels = 1;
            }
            D3D11_SHADER_RESOURCE_VIEW_DESC depth_view = view;
            depth_view.Format = m_ReversedZ ? DXGI_FORMAT_R32_FLOAT_X8X24_TYPELESS : DXGI_FORMAT_R24_UNORM_X8_TYPELESS;
            if (FAILED( m_Device->CreateTexture2D( &desc, nullptr, m_ReflStencil.Put() ) ) ||
                FAILED( m_Device->CreateShaderResourceView( m_ReflStencil.Get(), &view, m_ReflStencilView.Put() ) ) ||
                FAILED( m_Device->CreateShaderResourceView( m_ReflStencil.Get(), &depth_view, m_ReflDepthCopyView.Put() ) ))
            {
                m_ReflStencil.Reset();
                m_ReflStencilView.Reset();
                m_ReflDepthCopyView.Reset();
                Log( "Water: depth and stencil copy %ux%u x%u failed", desc.Width, desc.Height, desc.SampleDesc.Count );
                return false;
            }
        }

        GpuContext()->CopyResource( m_ReflStencil.Get(), m_Depth.Get() );
        return true;
    }

    bool Driver::PackStencil()
    {
        ID3D11PixelShader * pack = m_Samples > 1 ? m_ReflPackMsPs.Get() : m_ReflPackPs.Get();
        if (pack == nullptr || m_RenderWidth <= 0 || m_RenderHeight <= 0)
            return false;

        // The depth buffer itself, or a copy of it where it cannot be read as a texture.
        ID3D11ShaderResourceView * sources[2] = { m_DepthStencilSrv.Get(), m_DepthSrv.Get() };
        if (sources[0] == nullptr || sources[1] == nullptr)
        {
            if (!CopyStencil())
                return false;
            sources[0] = m_ReflStencilView.Get();
            sources[1] = m_ReflDepthCopyView.Get();
        }

        D3D11_TEXTURE2D_DESC have = {};
        if (m_ReflMask)
            m_ReflMask->GetDesc( &have );

        if (!m_ReflMask || !m_ReflMaskDepth || have.Width != static_cast<UINT>(m_RenderWidth) || have.Height != static_cast<UINT>(m_RenderHeight))
        {
            m_ReflMaskRtv.Reset();
            m_ReflMaskSrv.Reset();
            m_ReflMask.Reset();
            m_ReflMaskDepthRtv.Reset();
            m_ReflMaskDepthSrv.Reset();
            m_ReflMaskDepth.Reset();
            D3D11_TEXTURE2D_DESC desc = {};
            desc.Width = static_cast<UINT>(m_RenderWidth);
            desc.Height = static_cast<UINT>(m_RenderHeight);
            desc.MipLevels = 1;
            desc.ArraySize = 1;
            desc.Format = DXGI_FORMAT_R8_UINT;
            desc.SampleDesc.Count = 1;
            desc.Usage = D3D11_USAGE_DEFAULT;
            desc.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
            bool made = SUCCEEDED( m_Device->CreateTexture2D( &desc, nullptr, m_ReflMask.Put() ) ) &&
                SUCCEEDED( m_Device->CreateRenderTargetView( m_ReflMask.Get(), nullptr, m_ReflMaskRtv.Put() ) ) &&
                SUCCEEDED( m_Device->CreateShaderResourceView( m_ReflMask.Get(), nullptr, m_ReflMaskSrv.Put() ) );
            desc.Format = DXGI_FORMAT_R32_FLOAT;
            made = made && SUCCEEDED( m_Device->CreateTexture2D( &desc, nullptr, m_ReflMaskDepth.Put() ) ) &&
                SUCCEEDED( m_Device->CreateRenderTargetView( m_ReflMaskDepth.Get(), nullptr, m_ReflMaskDepthRtv.Put() ) ) &&
                SUCCEEDED( m_Device->CreateShaderResourceView( m_ReflMaskDepth.Get(), nullptr, m_ReflMaskDepthSrv.Put() ) );
            Log( "Water: stencil and depth pack %dx%d %s", m_RenderWidth, m_RenderHeight, made ? "created" : "FAILED" );
            if (!made)
            {
                m_ReflMaskRtv.Reset();
                m_ReflMaskSrv.Reset();
                m_ReflMask.Reset();
                m_ReflMaskDepthRtv.Reset();
                m_ReflMaskDepthSrv.Reset();
                m_ReflMaskDepth.Reset();
                return false;
            }
        }

        // The whole render size: the lookups of the composite reach past the clip of the view. The scissor of the
        // composite stays set, this pass draws without it.
        ID3D11RenderTargetView * targets[2] = { m_ReflMaskRtv.Get(), m_ReflMaskDepthRtv.Get() };
        m_Context->OMSetRenderTargets( 2, targets, nullptr );
        m_Context->OMSetBlendState( nullptr, nullptr, 0xFFFFFFFF );
        m_Context->OMSetDepthStencilState( nullptr, 0 );

        auto & raster = m_ReflRasters[0x300];
        if (!raster)
        {
            D3D11_RASTERIZER_DESC desc = {};
            desc.FillMode = D3D11_FILL_SOLID;
            desc.CullMode = D3D11_CULL_NONE;
            desc.DepthClipEnable = FALSE;
            m_Device->CreateRasterizerState( &desc, raster.Put() );
        }
        m_Context->RSSetState( raster.Get() );

        m_Context->IASetInputLayout( nullptr );
        m_Context->VSSetShader( m_ReflCompositeVs.Get(), nullptr, 0 );
        m_Context->PSSetShader( pack, nullptr, 0 );
        m_Context->PSSetShaderResources( 0, 2, sources );
        GpuContext()->Draw( 3, 0 );

        // The depth buffer is bound again for the composite: not as a texture at the same time.
        ID3D11ShaderResourceView * none[2] = {};
        m_Context->PSSetShaderResources( 0, 2, none );
        return true;
    }

    bool Driver::IsWaterTexture() const
    {
        const Texture * texture = m_Bound[0];

        if (texture == nullptr)
            return false;

        return std::find( m_ConfigWaterTextures.begin(), m_ConfigWaterTextures.end(), texture->m_Hash ) != m_ConfigWaterTextures.end() ||
            std::find( m_ConfigFarWaterTextures.begin(), m_ConfigFarWaterTextures.end(), texture->m_Hash ) != m_ConfigFarWaterTextures.end();
    }

    bool Driver::IsFarWaterTexture() const
    {
        const Texture * texture = m_Bound[0];
        return texture != nullptr &&
            std::find( m_ConfigFarWaterTextures.begin(), m_ConfigFarWaterTextures.end(), texture->m_Hash ) != m_ConfigFarWaterTextures.end();
    }

    bool Driver::IsBakedTexture() const
    {
        const Texture * texture = m_Bound[0];

        if (texture == nullptr)
            return false;

        return std::find( m_ConfigBakedTextures.begin(), m_ConfigBakedTextures.end(), texture->m_Hash ) != m_ConfigBakedTextures.end();
    }

    bool Driver::ReadCamera(
        float clip_of_view[16],
        float view_of_clip[16],
        float viewport[4]
    )
    {
        const std::uintptr_t renderer = *reinterpret_cast<const std::uintptr_t *>(0x0069E0D4);
        std::uintptr_t camera = 0;
        float projection_matrix[16] = {};

        if (renderer == 0 || !SafeCopy( reinterpret_cast<const void *>(renderer), &camera, 4 ) || camera == 0 ||
            !SafeCopy( reinterpret_cast<const void *>(camera + 0x148), projection_matrix, sizeof( projection_matrix ) ) ||
            !SafeCopy( reinterpret_cast<const void *>(renderer + 0x2C), viewport, 8 ) ||
            !SafeCopy( reinterpret_cast<const void *>(renderer + 0x38), viewport + 2, 8 ) || viewport[0] == 0.0f || viewport[1] == 0.0f)
            return false;

        // w from column 3 at night, column 2 by day (doc/LICHT.md 7.12), as PrepareHeadMesh.
        const bool affine = std::abs( projection_matrix[3] ) < 1e-6f && std::abs( projection_matrix[7] ) < 1e-6f &&
            std::abs( projection_matrix[11] ) < 1e-6f;
        const int w = affine ? 2 : 3;
        const float matrix[16] = {
            projection_matrix[0], projection_matrix[1], projection_matrix[w], 0.0f,
            projection_matrix[4], projection_matrix[5], projection_matrix[4 + w], 0.0f,
            projection_matrix[8], projection_matrix[9], projection_matrix[8 + w], 0.0f,
            projection_matrix[12], projection_matrix[13], projection_matrix[12 + w], 1.0f };
        std::memcpy( clip_of_view, matrix, sizeof( matrix ) );
        return InvertAffine( clip_of_view, view_of_clip );
    }

    // World position and axes of the active view (REFLEXION-WETTER.md 9.14b, doc/KAMERA.md §6): R_View in RENDER_CONTEXT + 0x10,
    // camera block at + 0xB8: rows right, up, forward at + 0x30 (view + 0xE8), position at + 0x54 (view + 0x10C).
    // R_ViewApplyViewport -> Game_ViewMirror negates forward and transposes, so the view space of the game is
    // (right, up, -forward) about the position: world = position + x right + y up - z forward.
    bool Driver::ReadWorldCamera( float rows[9], float position[3] )
    {
        std::uintptr_t context = 0;
        std::uintptr_t view = 0;
        float block[12] = {};
        if (!SafeCopy( reinterpret_cast<const void *>(0x00628130), &context, 4 ) || context == 0 ||
            !SafeCopy( reinterpret_cast<const void *>(context + 0x10), &view, 4 ) || view == 0 ||
            !SafeCopy( reinterpret_cast<const void *>(view + 0xE8), block, sizeof( block ) ))
            return false;
        for (int r = 0; r < 3; ++r)
        {
            const float length = block[r * 3] * block[r * 3] + block[r * 3 + 1] * block[r * 3 + 1] + block[r * 3 + 2] * block[r * 3 + 2];
            if (!(length > 0.9f && length < 1.1f))
                return false;
        }
        // The sky and the precipitation draw with the position briefly at the origin.
        if (block[9] == 0.0f && block[10] == 0.0f && block[11] == 0.0f)
            return false;
        std::memcpy( rows, block, sizeof( float ) * 9 );
        std::memcpy( position, block + 9, sizeof( float ) * 3 );
        return true;
    }

    // Sun of the sky (R_SunCtor 0x460780, object in 0x627E5C): + 0x11C its place on the sky from R_SkyDirFromAngles, drawn
    // with the camera at the origin, so a direction in world axes; + 0x140 set when the track has a sun (angles not 0).
    bool Driver::ReadSunDirection( float direction[3] )
    {
        std::uintptr_t sun = 0;
        unsigned char present = 0;
        float place[3] = {};
        if (!SafeCopy( reinterpret_cast<const void *>(0x00627E5C), &sun, 4 ) || sun == 0 ||
            !SafeCopy( reinterpret_cast<const void *>(sun + 0x140), &present, 1 ) || present == 0 ||
            !SafeCopy( reinterpret_cast<const void *>(sun + 0x11C), place, sizeof( place ) ))
            return false;
        const float length = std::sqrt( place[0] * place[0] + place[1] * place[1] + place[2] * place[2] );
        if (!(length > 1e-3f))
            return false;
        for (int i = 0; i < 3; ++i)
            direction[i] = place[i] / length;
        return true;
    }

    void Driver::CaptureMirrorBatch()
    {
        FrameLog::Scope frame_section( m_FrameLog, kFrameWater, false );
        // Bounded per queue run, a frame of the game stays far below.
        constexpr std::size_t MAX_BATCHES = 8192;

        if (m_ReflUsed >= MAX_BATCHES || m_ReflConstants.empty())
            return;

        const std::uint32_t hash = m_Bound[0] != nullptr ? m_Bound[0]->m_Hash : 0;
        if (std::find( m_ConfigReflectionSkip.begin(), m_ConfigReflectionSkip.end(), hash ) != m_ConfigReflectionSkip.end())
            return;

        if (m_ReflUsed == m_ReflBatches.size())
            m_ReflBatches.emplace_back();

        MirrorBatch & batch = m_ReflBatches[m_ReflUsed++];
        const auto & render = m_D3D.m_Render;
        batch.m_Vertices.assign( m_BatchVertices.begin(), m_BatchVertices.end() );
        batch.m_Indices.assign( m_BatchIndices.begin(), m_BatchIndices.end() );
        batch.m_Constants = m_ReflConstants;
        batch.m_BlendKey = render[rs::ALPHABLENDENABLE] != 0 ? 1u : 0u;
        // Additive lights (9.14a): One onto the frame, kept only with '[Water] ReflectionLights'.
        if (render[rs::ALPHABLENDENABLE] != 0 && render[rs::DESTBLEND] == 2 && (render[rs::SRCBLEND] == 5 || render[rs::SRCBLEND] == 2))
            batch.m_BlendKey = render[rs::SRCBLEND] == 2 ? 3u : 2u; // 2: SrcAlpha + One, 3: One + One
        batch.m_DepthWrite = render[rs::ZWRITEENABLE] != 0;
        batch.m_Cull = render[rs::CULLMODE];
        batch.m_Hash = hash;

        for (int stage = 0; stage < 2; ++stage)
        {
            const Texture * texture = m_Bound[static_cast<std::size_t>(stage)];
            batch.m_Views[static_cast<std::size_t>(stage)] = texture != nullptr ? texture->m_View.Get() : nullptr;
            batch.m_Samplers[static_cast<std::size_t>(stage)] = GetSampler( stage );
        }
    }

    void Driver::DrawReflections()
    {
        FrameLog::Scope frame_section( m_FrameLog, kFrameWater );
        const std::size_t batches = m_ReflUsed;
        const std::size_t water = m_ReflWater.size() / 3;
        m_ReflUsed = m_ReflSkyCount; // the sky stays for the next view of the frame

        struct ClearWater
        {
            std::vector<std::array<float, 3>> & m_Water;
            std::vector<std::uint32_t> & m_Hash;
            ~ClearWater() { m_Water.clear(); m_Hash.clear(); }
        } clear_water{ m_ReflWater, m_ReflWaterHash };

        // The queue end may run for the ambient occlusion alone.
        if (!m_ConfigReflections)
            return;

        // '[Water] ReflectionMirrorView' 0: no reflection in the rear view mirror (9.13d).
        if (m_ConfigReflectionMirrorView == 0 && !m_ReflViewIsMain)
        {
            ++m_ReflMirrorViewSkipped;
            return;
        }

        if (batches == 0 || water == 0 || !m_FrameView || !m_DepthView)
        {
            return;
        }

        ++m_ReflFrames;

        float clip_of_view[16] = {};
        float view_of_clip[16] = {};
        float viewport[4] = {};
        std::memcpy( clip_of_view, m_ReflClipOfView.data(), sizeof( clip_of_view ) );
        std::memcpy( view_of_clip, m_ReflViewOfClip.data(), sizeof( view_of_clip ) );
        std::memcpy( viewport, m_ReflViewport.data(), sizeof( viewport ) );

        if (!m_ReflCameraValid)
        {
            if (m_ReflLogged < 3)
            {
                ++m_ReflLogged;
                Log( "Water: camera not readable, no reflection" );
            }
            return;
        }

        // Water plane in view space from the water triangles (Newell normal, centroid).
        const auto to_view = [&]( const std::array<float, 3> & p, double out[3] )
        {
            const double w = p[2];
            const double clip[4] = { (p[0] - viewport[2]) * w / viewport[0], (p[1] - viewport[3]) * w / viewport[1], w, 1.0 };
            for (int j = 0; j < 3; ++j)
                out[j] = clip[0] * view_of_clip[j] + clip[1] * view_of_clip[4 + j] + clip[2] * view_of_clip[8 + j] + clip[3] * view_of_clip[12 + j];
        };

        double normal[3] = {};
        double centre[3] = {};
        double total_weight = 0.0;

        // Far end of the water surface (largest w) for '[Water] FarFade', main view only, smoothed.
        if (m_ReflSkyRun)
        {
            float farthest = 0.0f;
            float top = 0.0f; // the farthest water at the top edge of the frame
            for (const auto & corner : m_ReflWater)
            {
                farthest = std::max( farthest, corner[2] );
                if (corner[1] <= static_cast<float>(m_Clip.top) + 1.5f)
                    top = std::max( top, corner[2] );
            }
            // Looking down, the frame cuts the water off, not its far end: the water at the top edge stays whole.
            if (WaterAnyAngle() && top >= farthest * 0.98f)
                farthest /= std::max( 1.0f - m_ConfigWaterFarFade, 0.1f );
            m_ReflWaterFar = m_ReflWaterFar <= 0.0f ? farthest : m_ReflWaterFar * 0.9f + farthest * 0.1f;
        }

        for (std::size_t t = 0; t < water; ++t)
        {
            double a[3], b[3], c[3];
            to_view( m_ReflWater[t * 3], a );
            to_view( m_ReflWater[t * 3 + 1], b );
            to_view( m_ReflWater[t * 3 + 2], c );
            const double u[3] = { b[0] - a[0], b[1] - a[1], b[2] - a[2] };
            const double v[3] = { c[0] - a[0], c[1] - a[1], c[2] - a[2] };
            const double cross[3] = { u[1] * v[2] - u[2] * v[1], u[2] * v[0] - u[0] * v[2], u[0] * v[1] - u[1] * v[0] };

            // All triangles the same way round: towards the camera (the origin).
            const double towards = -(cross[0] * a[0] + cross[1] * a[1] + cross[2] * a[2]);
            const double size = std::sqrt( cross[0] * cross[0] + cross[1] * cross[1] + cross[2] * cross[2] );
            if (size < 1e-12)
                continue;

            // Near water counts most: far, huge triangles let small errors tilt the plane and move the whole
            // reflection (B15, jumps between frames). Unit normal and centre, weighted by 1 / distance².
            const double mid[3] = { (a[0] + b[0] + c[0]) / 3.0, (a[1] + b[1] + c[1]) / 3.0, (a[2] + b[2] + c[2]) / 3.0 };
            const double distance2 = mid[0] * mid[0] + mid[1] * mid[1] + mid[2] * mid[2];
            const double weight = 1.0 / std::max( distance2, 1.0 );
            const double sign = (towards < 0.0 ? -1.0 : 1.0) * weight / size;

            for (int j = 0; j < 3; ++j)
            {
                normal[j] += sign * cross[j];
                centre[j] += mid[j] * weight;
            }
            total_weight += weight;
        }

        const double length = std::sqrt( normal[0] * normal[0] + normal[1] * normal[1] + normal[2] * normal[2] );

        if (length < 1e-9 || total_weight <= 0.0)
            return;

        float plane[4] = {};
        for (int j = 0; j < 3; ++j)
        {
            plane[j] = static_cast<float>(normal[j] / length);
            centre[j] /= total_weight;
        }
        plane[3] = static_cast<float>(-(plane[0] * centre[0] + plane[1] * centre[1] + plane[2] * centre[2]));

        if (plane[3] <= 0.0f)
            return; // camera under the water plane

        if (m_ReflLogged < 6)
        {
            ++m_ReflLogged;
            Log( "Water: reflection #%llu flip %u, %zu draws, %zu water triangles, %u shore draws, sky %d, plane %.3f %.3f %.3f %.2f, viewport %.1f %.1f %.1f %.1f, clip %ld %ld %ld %ld",
                static_cast<unsigned long long>(m_ReflFrames), m_FlipCount, batches, water, m_ReflShoreDraws, m_ReflSkyRun && m_ReflSkyView ? 1 : 0, plane[0], plane[1], plane[2], plane[3],
                viewport[0], viewport[1], viewport[2], viewport[3], m_ReflClip.left, m_ReflClip.top, m_ReflClip.right, m_ReflClip.bottom );
        }

        // Target and depth of the reflection, one sample, the render size times '[Water] ReflectionScale'.
        const int refl_width = std::max( 1, static_cast<int>(std::lround( m_RenderWidth * m_ConfigReflectionScale )) );
        const int refl_height = std::max( 1, static_cast<int>(std::lround( m_RenderHeight * m_ConfigReflectionScale )) );
        if (m_ReflWidth != refl_width || m_ReflHeight != refl_height || !m_ReflTargetView)
        {
            m_ReflTargetSrv.Reset();
            m_ReflTargetView.Reset();
            m_ReflTarget.Reset();
            m_ReflDepthView.Reset();
            m_ReflDepth.Reset();

            D3D11_TEXTURE2D_DESC desc = {};
            desc.Width = static_cast<UINT>(refl_width);
            desc.Height = static_cast<UINT>(refl_height);
            desc.MipLevels = 6; // for the blur of '[Water] SeaWaves'
            desc.ArraySize = 1;
            desc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
            desc.SampleDesc.Count = 1;
            desc.Usage = D3D11_USAGE_DEFAULT;
            desc.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
            desc.MiscFlags = D3D11_RESOURCE_MISC_GENERATE_MIPS;
            m_Device->CreateTexture2D( &desc, nullptr, m_ReflTarget.Put() );
            desc.MipLevels = 1;
            desc.MiscFlags = 0;
            desc.Format = DXGI_FORMAT_D32_FLOAT;
            desc.BindFlags = D3D11_BIND_DEPTH_STENCIL;
            m_Device->CreateTexture2D( &desc, nullptr, m_ReflDepth.Put() );

            if (m_ReflTarget && m_ReflDepth)
            {
                m_Device->CreateRenderTargetView( m_ReflTarget.Get(), nullptr, m_ReflTargetView.Put() );
                m_Device->CreateShaderResourceView( m_ReflTarget.Get(), nullptr, m_ReflTargetSrv.Put() );
                m_Device->CreateDepthStencilView( m_ReflDepth.Get(), nullptr, m_ReflDepthView.Put() );
            }

            m_ReflWidth = refl_width;
            m_ReflHeight = refl_height;
            Log( "Water: reflection target %dx%d %s", m_ReflWidth, m_ReflHeight, m_ReflTargetView && m_ReflDepthView ? "created" : "FAILED" );
        }

        if (!m_ReflTargetView || !m_ReflDepthView || !m_ReflTargetSrv)
            return;

        // Target of the mirrored lights (9.14a), half float: lights add up past 1, the composite boosts them.
        if (m_ConfigReflectionLights != 0)
        {
            D3D11_TEXTURE2D_DESC have = {};
            if (m_ReflLight)
                m_ReflLight->GetDesc( &have );
            if (!m_ReflLight || have.Width != static_cast<UINT>(refl_width) || have.Height != static_cast<UINT>(refl_height))
            {
                m_ReflLightView.Reset();
                m_ReflLightSrv.Reset();
                m_ReflLight.Reset();
                D3D11_TEXTURE2D_DESC desc = {};
                desc.Width = static_cast<UINT>(refl_width);
                desc.Height = static_cast<UINT>(refl_height);
                desc.MipLevels = 1;
                desc.ArraySize = 1;
                desc.Format = DXGI_FORMAT_R16G16B16A16_FLOAT;
                desc.SampleDesc.Count = 1;
                desc.Usage = D3D11_USAGE_DEFAULT;
                desc.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
                const bool made = SUCCEEDED( m_Device->CreateTexture2D( &desc, nullptr, m_ReflLight.Put() ) ) &&
                    SUCCEEDED( m_Device->CreateRenderTargetView( m_ReflLight.Get(), nullptr, m_ReflLightView.Put() ) ) &&
                    SUCCEEDED( m_Device->CreateShaderResourceView( m_ReflLight.Get(), nullptr, m_ReflLightSrv.Put() ) );
                Log( "Water: light target %dx%d %s", refl_width, refl_height, made ? "created" : "FAILED" );
                if (!made)
                {
                    m_ReflLightView.Reset();
                    m_ReflLightSrv.Reset();
                    m_ReflLight.Reset();
                }
            }
        }

        const float transparent[4] = {};
        GpuContext()->ClearRenderTargetView( m_ReflTargetView.Get(), transparent );
        GpuContext()->ClearDepthStencilView( m_ReflDepthView.Get(), D3D11_CLEAR_DEPTH, 1.0f, 0 );

        D3D11_MAPPED_SUBRESOURCE mapped = {};
        // '[Water] ReflectionAnyAngle': the sky by its direction (the panorama of the car reflections), the kept draws fade where the
        // frame has cut them, and the scenery of the track lies below them.
        const bool any_angle = WaterAnyAngle() && m_ReflSkyRun;
        if (any_angle)
            CarSkyBuildPanorama();
        // The sky dome moves with the camera and is smaller than the camera height over the water: mirrored at
        // the water its lower, blue half came into view. The sky is far away, so it is mirrored at the plane
        // through the camera (d = 0) instead, that only turns the directions round.
        const auto set_mirror_plane = [&]( bool sky )
        {
            if (SUCCEEDED( m_Context->Map( m_MirrorConstants.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped ) ))
            {
                auto * out = static_cast<float *>(mapped.pData);
                std::memcpy( out, plane, sizeof( plane ) );
                if (sky)
                    out[3] = 0.0f;
                std::memcpy( out + 4, viewport, sizeof( float ) * 4 );
                std::memcpy( out + 8, view_of_clip, sizeof( float ) * 16 );
                std::memcpy( out + 24, clip_of_view, sizeof( float ) * 16 );
                out[40] = any_angle ? 1.0f : 0.0f;
                out[41] = out[42] = out[43] = 0.0f;
                m_Context->Unmap( m_MirrorConstants.Get(), 0 );
            }
        };
        const std::size_t sky_batches = std::min( m_ReflSkyCount, batches );

        // Depth of the game z = 1 - n / w; n follows the near plane of the camera (0.5 chase view, 0.15 bonnet and
        // cockpit). Median of (1 - z) * w over the kept draws, for the depth lookups of the composite.
        float depth_scale = 0.5f;
        {
            std::vector<float> samples;
            for (std::size_t i = sky_batches; i < batches && samples.size() < 4096; ++i)
                for (const TlVertex & v : m_ReflBatches[i].m_Vertices)
                    if (v.m_Rhw > 0.0f && v.m_Rhw < 1e30f && v.m_Z < 1.0f && samples.size() < 4096)
                        samples.push_back( (1.0f - v.m_Z) / v.m_Rhw );
            if (!samples.empty())
            {
                std::nth_element( samples.begin(), samples.begin() + samples.size() / 2, samples.end() );
                depth_scale = std::clamp( samples[samples.size() / 2], 0.01f, 10.0f );
            }
        }
        set_mirror_plane( sky_batches > 0 );

        ID3D11RenderTargetView * reflection_target = m_ReflTargetView.Get();
        m_Context->OMSetRenderTargets( 1, &reflection_target, m_ReflDepthView.Get() );
        D3D11_VIEWPORT view = { 0, 0, static_cast<float>(refl_width), static_cast<float>(refl_height), 0, 1 };
        m_Context->RSSetViewports( 1, &view );
        const float sx = static_cast<float>(refl_width) / static_cast<float>(std::max( m_RenderWidth, 1 ));
        const float sy = static_cast<float>(refl_height) / static_cast<float>(std::max( m_RenderHeight, 1 ));
        const D3D11_RECT scissor = { static_cast<LONG>(m_ReflClip.left * sx), static_cast<LONG>(m_ReflClip.top * sy),
            static_cast<LONG>(std::ceil( m_ReflClip.right * sx )), static_cast<LONG>(std::ceil( m_ReflClip.bottom * sy )) };
        m_Context->RSSetScissorRects( 1, &scissor );

        const bool track_drawn = any_angle && DrawWaterTrack( plane, clip_of_view, viewport );

        m_Context->IASetInputLayout( m_SceneLayout.Get() );
        UINT stride = sizeof( TlVertex );
        UINT offset = 0;
        ID3D11Buffer * vertex_buffer = m_VertexBuffer.Get();
        m_Context->IASetVertexBuffers( 0, 1, &vertex_buffer, &stride, &offset );
        m_Context->IASetIndexBuffer( m_IndexBuffer.Get(), DXGI_FORMAT_R16_UINT, 0 );
        m_Context->IASetPrimitiveTopology( D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST );
        m_Context->VSSetShader( m_MirrorVs.Get(), nullptr, 0 );
        // The kept draws have no headlights (CaptureMirrorBatch): '[Water] ReflectionSimpleShader' leaves the light loops out.
        ID3D11PixelShader * const mirror_ps = (m_ConfigReflectionSimpleShader != 0 || any_angle) && m_MirrorPs ? m_MirrorPs.Get() : m_ScenePs.Get();
        ID3D11PixelShader * bound_ps = mirror_ps;
        m_Context->PSSetShader( mirror_ps, nullptr, 0 );
        ID3D11Buffer * mirror_constants = m_MirrorConstants.Get(); // slot 0: the draw constants, bound by upload below
        m_Context->VSSetConstantBuffers( 1, 1, &mirror_constants );
        // '[Water] ReflectionLights' (9.14a): the additive lights go into a target of their own (same depth), boosted and
        // streaked by the composite.
        bool lights_bound = false;
        const bool lights_target = m_ConfigReflectionLights != 0 && m_ReflLightView;
        if (lights_target)
            GpuContext()->ClearRenderTargetView( m_ReflLightView.Get(), transparent );
        ID3D11ShaderResourceView * no_view = nullptr;
        m_Context->PSSetShaderResources( 2, 1, &no_view );

        const float one[4] = { 1.0f, 1.0f, 1.0f, 1.0f };

        // Vertices, indices, constants, textures and samplers of a kept draw; where its vertices and indices lie.
        UINT base_vertex = 0;
        UINT first_index = 0;
        const auto upload = [&]( const MirrorBatch & batch )
        {
            if (!UploadRing( batch.m_Vertices.data(), batch.m_Vertices.size(), batch.m_Indices.data(), batch.m_Indices.size(),
                base_vertex, first_index ))
                return false;

            UploadDrawConstants( batch.m_Constants.data(), batch.m_Constants.size() );
            BindDrawConstants();

            ID3D11ShaderResourceView * views[2] = { batch.m_Views[0], batch.m_Views[1] };
            ID3D11SamplerState * samplers[2] = { batch.m_Samplers[0], batch.m_Samplers[1] };
            m_Context->PSSetShaderResources( 0, 2, views );
            m_Context->PSSetSamplers( 0, 2, samplers );
            return true;
        };

        for (std::size_t i = 0; i < batches; ++i)
        {
            if (i == sky_batches && i > 0)
                set_mirror_plane( false );
            // With the sky lookup of the composite the sky comes from the frame itself, in one piece with the
            // part above the top edge; the mirrored dome would leave a seam where it ends.
            if (i < sky_batches && m_ReflSkyRun)
                continue;

            const MirrorBatch & batch = m_ReflBatches[i];

            // Sorted out on the CPU (9.13d), not the sky: wholly under the water plane (the mirror pass clips it away anyway),
            // or smaller on screen than '[Water] ReflectionMinSize'. Corners without a valid w count as above (drawn).
            if (i >= sky_batches)
            {
                const bool size_test = m_ConfigReflectionMinSize > 0.0f;
                bool above = false;
                float low_x = 1e30f, high_x = -1e30f, low_y = 1e30f, high_y = -1e30f;
                for (const TlVertex & v : batch.m_Vertices)
                {
                    if (size_test)
                    {
                        low_x = std::min( low_x, v.m_X );
                        high_x = std::max( high_x, v.m_X );
                        low_y = std::min( low_y, v.m_Y );
                        high_y = std::max( high_y, v.m_Y );
                    }
                    if (above)
                    {
                        if (!size_test)
                            break;
                        continue;
                    }
                    if (!(v.m_Rhw > 0.0f && v.m_Rhw < 1e30f))
                    {
                        above = true;
                        continue;
                    }
                    double view_point[3];
                    to_view( { v.m_X, v.m_Y, 1.0f / v.m_Rhw }, view_point );
                    above = plane[0] * view_point[0] + plane[1] * view_point[1] + plane[2] * view_point[2] + plane[3] >= 0.0;
                }
                if (!above)
                {
                    ++m_ReflCulledBelow;
                    continue;
                }
                if (m_ConfigReflectionMinSize > 0.0f && !batch.m_Vertices.empty() &&
                    std::max( high_x - low_x, high_y - low_y ) * 1440.0f / static_cast<float>(std::max( m_Height, 1 )) < m_ConfigReflectionMinSize)
                {
                    ++m_ReflCulledSmall;
                    continue;
                }
                ++m_ReflKept;
            }

            // Additive lights (9.14a) into their own target, everything else into the reflection target.
            const bool light = batch.m_BlendKey >= 2;
            if (light && !lights_target)
                continue;
            if (light != lights_bound)
            {
                lights_bound = light;
                ID3D11RenderTargetView * target = light ? m_ReflLightView.Get() : m_ReflTargetView.Get();
                m_Context->OMSetRenderTargets( 1, &target, m_ReflDepthView.Get() );
            }
            if (light)
                ++m_ReflLightsKept;

            if (!upload( batch ))
                continue;

            // Any view: opaque and One + One draws bring their coverage multiplied in.
            const bool premultiplied = any_angle && (batch.m_BlendKey == 0 || batch.m_BlendKey == 3);
            ID3D11PixelShader * const wanted_ps = premultiplied ? m_MirrorSolidPs.Get() : mirror_ps;
            if (wanted_ps != bound_ps)
            {
                bound_ps = wanted_ps;
                m_Context->PSSetShader( wanted_ps, nullptr, 0 );
            }

            // Opaque: colour as is, coverage 1 (blend factor). Blended: over the target, coverage accumulated.
            auto & blend = m_ReflBlends[premultiplied && batch.m_BlendKey == 0 ? 0x10u : batch.m_BlendKey];
            if (!blend)
            {
                D3D11_BLEND_DESC desc = {};
                auto & target = desc.RenderTarget[0];
                target.BlendEnable = TRUE;
                target.BlendOp = D3D11_BLEND_OP_ADD;
                target.BlendOpAlpha = D3D11_BLEND_OP_ADD;
                target.RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL;
                if (batch.m_BlendKey >= 2)
                {
                    // Lights add up in their own target, as the game adds them to the frame.
                    target.SrcBlend = batch.m_BlendKey == 3 ? D3D11_BLEND_ONE : D3D11_BLEND_SRC_ALPHA;
                    target.DestBlend = D3D11_BLEND_ONE;
                    target.SrcBlendAlpha = D3D11_BLEND_ONE;
                    target.DestBlendAlpha = D3D11_BLEND_ONE;
                    target.BlendOpAlpha = D3D11_BLEND_OP_MAX;
                }
                else if (premultiplied)
                {
                    target.SrcBlend = target.SrcBlendAlpha = D3D11_BLEND_ONE;
                    target.DestBlend = target.DestBlendAlpha = D3D11_BLEND_INV_SRC_ALPHA;
                }
                else if (batch.m_BlendKey != 0)
                {
                    target.SrcBlend = D3D11_BLEND_SRC_ALPHA;
                    target.DestBlend = D3D11_BLEND_INV_SRC_ALPHA;
                    target.SrcBlendAlpha = D3D11_BLEND_ONE;
                    target.DestBlendAlpha = D3D11_BLEND_INV_SRC_ALPHA;
                }
                else
                {
                    target.SrcBlend = D3D11_BLEND_ONE;
                    target.DestBlend = D3D11_BLEND_ZERO;
                    target.SrcBlendAlpha = D3D11_BLEND_BLEND_FACTOR;
                    target.DestBlendAlpha = D3D11_BLEND_ZERO;
                }
                m_Device->CreateBlendState( &desc, blend.Put() );
            }
            m_Context->OMSetBlendState( blend.Get(), one, 0xFFFFFFFF );

            auto & depth = m_ReflDepthStates[batch.m_DepthWrite ? 1u : 0u];
            if (!depth)
            {
                D3D11_DEPTH_STENCIL_DESC desc = {};
                desc.DepthEnable = TRUE;
                desc.DepthWriteMask = batch.m_DepthWrite ? D3D11_DEPTH_WRITE_MASK_ALL : D3D11_DEPTH_WRITE_MASK_ZERO;
                desc.DepthFunc = D3D11_COMPARISON_LESS_EQUAL;
                m_Device->CreateDepthStencilState( &desc, depth.Put() );
            }
            m_Context->OMSetDepthStencilState( depth.Get(), 0 );

            // Mirroring turns the screen winding round.
            auto & raster = m_ReflRasters[batch.m_Cull & 3];
            if (!raster)
            {
                D3D11_RASTERIZER_DESC desc = {};
                desc.FillMode = D3D11_FILL_SOLID;
                const std::uint32_t cull = batch.m_Cull & 3;
                desc.CullMode = cull == 2 ? D3D11_CULL_BACK : (cull == 3 ? D3D11_CULL_FRONT : D3D11_CULL_NONE);
                // '[Water] ReflectionTwoSided': the mirrored camera looks from below and sees faces the game culls.
                if (m_ConfigReflectionTwoSided)
                    desc.CullMode = D3D11_CULL_NONE;
                desc.FrontCounterClockwise = FALSE;
                desc.DepthClipEnable = TRUE;
                desc.ScissorEnable = TRUE;
                m_Device->CreateRasterizerState( &desc, raster.Put() );
            }
            m_Context->RSSetState( raster.Get() );

            GpuContext()->DrawIndexed( static_cast<UINT>(batch.m_Indices.size()), first_index, static_cast<INT>(base_vertex) );
        }

        // The sky alone, the draws of the sky phase as the game made them (not mirrored): the composite looks up
        // the reflected sky there. Taken from the frame, anything in front of the sky (flags, poles) would be
        // mirrored at the horizon like the sky itself.
        if (m_ReflSkyRun)
            m_ReflSkyRun = PrepareSkyImage();
        // The sky image and the composite are of the render size.
        const D3D11_VIEWPORT full = { 0, 0, static_cast<float>(m_RenderWidth), static_cast<float>(m_RenderHeight), 0, 1 };
        m_Context->RSSetViewports( 1, &full );
        const D3D11_RECT full_scissor = m_ReflClip;
        m_Context->RSSetScissorRects( 1, &full_scissor );
        if (m_ReflSkyRun)
        {
            // '[Water] ReflectionSkyScale' 0.5: the sky image half size, the composite looks it up by texture coordinates.
            D3D11_TEXTURE2D_DESC sky_desc = {};
            m_ReflSky->GetDesc( &sky_desc );
            const float kx = static_cast<float>(sky_desc.Width) / static_cast<float>(std::max( m_RenderWidth, 1 ));
            const float ky = static_cast<float>(sky_desc.Height) / static_cast<float>(std::max( m_RenderHeight, 1 ));
            const D3D11_VIEWPORT sky_view = { 0, 0, static_cast<float>(sky_desc.Width), static_cast<float>(sky_desc.Height), 0, 1 };
            m_Context->RSSetViewports( 1, &sky_view );
            const D3D11_RECT sky_scissor = { static_cast<LONG>(m_ReflClip.left * kx), static_cast<LONG>(m_ReflClip.top * ky),
                static_cast<LONG>(std::ceil( m_ReflClip.right * kx )), static_cast<LONG>(std::ceil( m_ReflClip.bottom * ky )) };
            m_Context->RSSetScissorRects( 1, &sky_scissor );
            ID3D11RenderTargetView * sky_target = m_ReflSkyRtv.Get();
            m_Context->OMSetRenderTargets( 1, &sky_target, nullptr );
            // The sky dome is blended, over the background colour of the game like in the frame.
            float background[4];
            ColorToFloat4( m_BackgroundColor, background );
            background[3] = 1.0f;
            GpuContext()->ClearRenderTargetView( sky_target, background );
            m_Context->VSSetShader( m_SceneVs.Get(), nullptr, 0 );

            auto & sky_depth = m_ReflDepthStates[0x200];
            if (!sky_depth)
            {
                D3D11_DEPTH_STENCIL_DESC desc = {};
                desc.DepthEnable = FALSE;
                desc.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ZERO;
                desc.DepthFunc = D3D11_COMPARISON_ALWAYS;
                m_Device->CreateDepthStencilState( &desc, sky_depth.Put() );
            }
            m_Context->OMSetDepthStencilState( sky_depth.Get(), 0 );

            auto & sky_raster = m_ReflRasters[0x200];
            if (!sky_raster)
            {
                D3D11_RASTERIZER_DESC desc = {};
                desc.FillMode = D3D11_FILL_SOLID;
                desc.CullMode = D3D11_CULL_NONE;
                desc.DepthClipEnable = FALSE;
                m_Device->CreateRasterizerState( &desc, sky_raster.Put() );
            }
            m_Context->RSSetState( sky_raster.Get() );

            for (std::size_t i = 0; i < sky_batches; ++i)
            {
                const MirrorBatch & batch = m_ReflBatches[i];
                if (!upload( batch ))
                    continue;
                const bool blended = batch.m_BlendKey != 0;
                auto & blend = m_ReflBlends[blended ? 0x201u : 0x200u];
                if (!blend)
                {
                    D3D11_BLEND_DESC desc = {};
                    auto & target = desc.RenderTarget[0];
                    target.BlendEnable = blended ? TRUE : FALSE;
                    target.SrcBlend = D3D11_BLEND_SRC_ALPHA;
                    target.DestBlend = D3D11_BLEND_INV_SRC_ALPHA;
                    target.BlendOp = D3D11_BLEND_OP_ADD;
                    target.SrcBlendAlpha = D3D11_BLEND_ZERO;
                    target.DestBlendAlpha = D3D11_BLEND_ONE;
                    target.BlendOpAlpha = D3D11_BLEND_OP_ADD;
                    target.RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL;
                    m_Device->CreateBlendState( &desc, blend.Put() );
                }
                m_Context->OMSetBlendState( blend.Get(), one, 0xFFFFFFFF );
                GpuContext()->DrawIndexed( static_cast<UINT>(batch.m_Indices.size()), first_index, static_cast<INT>(base_vertex) );
            }
            m_Context->RSSetViewports( 1, &full );
            m_Context->RSSetScissorRects( 1, &full_scissor );
            // The car reflections of the next frame look the sky up here (9.15a, main view only).
            if (m_ReflViewIsMain)
                m_SkyImageFlip = m_FlipCount;
        }
        // Before the composite clears the water bit: open sky (stencil 0) next to the water for '[Water] EdgeFade',
        // solid draws in front of the sky for the sky lookup.
        // The frame and its depth: holes of the mirrored scene (geometry the game never drew) take the frame in the
        // mirrored direction where what is seen there is far away (then it lies like the sky, mirrored at the horizon).
        const bool stencil = m_ReflSkyRun && PackStencil() && CopyFrame();
        const bool edge_fade = stencil && m_ConfigWaterEdgeFade > 0.0f;

        const bool sky_by_direction = any_angle && m_CarSkyPanoValid && m_CarSkyPanoView && m_CarSkyPanoSampler && m_ReflWorldValid;

        // '[Water] SeaWaves': the waves of this moment and the mips of the mirrored scene for their blur.
        const ULONGLONG water_ticks = ::GetTickCount64() % 3600000ull;
        const bool sea = m_ConfigSeaWaves != 0 && any_angle && sky_by_direction && m_ConfigReflectionWorldWaves != 0 && m_ReflSeaPs &&
            DrawSeaWaves( static_cast<double>(water_ticks) / 1000.0 );
        bool sea_axes = false;
        if (sea)
        {
            GpuContext()->GenerateMips( m_ReflTargetSrv.Get() );
            m_Context->RSSetViewports( 1, &full );
            m_Context->RSSetScissorRects( 1, &full_scissor );
        }

        // Over the water pixels of the frame (stencil bit 1, then cleared), tinted and with the strength as alpha.
        ID3D11RenderTargetView * frame_target = m_FrameView.Get();
        m_Context->OMSetRenderTargets( 1, &frame_target, m_DepthView.Get() );

        if (SUCCEEDED( m_Context->Map( m_MirrorConstants.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped ) ))
        {
            auto * out = static_cast<float *>(mapped.pData);
            out[0] = static_cast<float>((m_ConfigReflectionTint >> 16) & 0xFF) / 255.0f;
            out[1] = static_cast<float>((m_ConfigReflectionTint >> 8) & 0xFF) / 255.0f;
            out[2] = static_cast<float>(m_ConfigReflectionTint & 0xFF) / 255.0f;
            const bool night_water = NightNative() || m_NightGradeSeen;
            out[3] = m_ConfigReflectionDebug == 1 || m_ConfigReflectionDebug == 2 ? -1.0f :
                (night_water ? m_ConfigReflectionStrengthNight : m_ConfigReflectionStrength);
            // Reflected sky where the mirrored scene is empty: plane, viewport, camera and whether the sky copy is valid.
            std::memcpy( out + 4, plane, sizeof( plane ) );
            std::memcpy( out + 8, viewport, sizeof( float ) * 4 );
            out[12] = m_ReflSkyRun && m_ReflSkyView ? 1.0f : 0.0f;
            out[13] = static_cast<float>(water_ticks) / 1000.0f;
            out[14] = m_ConfigReflectionWaves;
            out[15] = m_ConfigReflectionBlur;
            std::memcpy( out + 16, view_of_clip, sizeof( float ) * 16 );
            std::memcpy( out + 32, clip_of_view, sizeof( float ) * 16 );
            out[48] = m_ConfigReflectionFresnel;
            out[49] = m_ReflWeightSrv ? 1.0f : 0.0f;
            const bool far_fade = m_ConfigWaterFarFade > 0.0f && m_ReflWaterFar > 0.0f && m_ReflSkyRun;
            out[50] = far_fade ? m_ReflWaterFar * (1.0f - m_ConfigWaterFarFade) : 0.0f;
            out[51] = far_fade ? m_ReflWaterFar : 0.0f;
            out[52] = edge_fade ? m_ConfigWaterEdgeFade : 0.0f;
            out[53] = m_ConfigReflectionDebug >= 3 ? static_cast<float>(m_ConfigReflectionDebug) : 0.0f;
            out[54] = stencil ? 1.0f : 0.0f;
            out[55] = m_ConfigReflectionGrazing;
            out[56] = static_cast<float>(m_RenderWidth);
            out[57] = static_cast<float>(m_RenderHeight);
            out[58] = depth_scale;
            out[59] = 0.0f;
            // Mirrored lights (9.14a): boost, streak step (pixels at 1080 lines), light target bound.
            out[60] = m_ConfigReflectionLightBoost;
            out[61] = m_ConfigReflectionLightStreak;
            out[62] = lights_target ? 1.0f : 0.0f;
            out[63] = 0.0f;
            // Waves fixed on the water and sun glint (9.14b): two world axes on the water plane in view space with the
            // world coordinate of the camera along them (wrapped to the 32 m tile of the waves), the sun in view space.
            for (int i = 64; i < 132; ++i)
                out[i] = 0.0f;
            // Any view: view -> world (x right + y up - z forward) for the sky by direction.
            if (any_angle)
            {
                for (int j = 0; j < 3; ++j)
                {
                    out[92 + j * 4] = m_ReflWorldRows[j];
                    out[93 + j * 4] = m_ReflWorldRows[3 + j];
                    out[94 + j * 4] = -m_ReflWorldRows[6 + j];
                    out[104 + j] = m_CarReflSkyGrade[static_cast<std::size_t>(j)];
                }
                out[95] = sky_by_direction ? 1.0f : 0.0f;
                out[99] = m_ConfigReflectionWaveShade;
                out[103] = track_drawn ? 2.0f : 1.0f;
            }
            float rows[9] = {};
            float position[3] = {};
            const bool world_waves = m_ConfigReflectionWorldWaves != 0 && (sea || m_ConfigReflectionWaveSlope > 0.0f);
            const bool glint = m_ConfigReflectionSunGlint > 0.0f && !night_water;
            if ((world_waves || glint) && m_ReflWorldValid)
            {
                std::memcpy( rows, m_ReflWorldRows, sizeof( rows ) );
                std::memcpy( position, m_ReflWorldPosition, sizeof( position ) );
                // View -> world direction: x right + y up - z forward; world -> view: dot with each row, z negated.
                const auto view_to_world = [&]( const float * v, float * w ) {
                    for (int i = 0; i < 3; ++i)
                        w[i] = v[0] * rows[i] + v[1] * rows[3 + i] - v[2] * rows[6 + i];
                };
                const auto world_to_view = [&]( const float * w, float * v ) {
                    v[0] = w[0] * rows[0] + w[1] * rows[1] + w[2] * rows[2];
                    v[1] = w[0] * rows[3] + w[1] * rows[4] + w[2] * rows[5];
                    v[2] = -(w[0] * rows[6] + w[1] * rows[7] + w[2] * rows[8]);
                };
                float normal_world[3] = {};
                view_to_world( plane, normal_world );
                // Up of the world: the world axis closest to the water normal; the other two span the water (stable
                // from frame to frame, the fitted plane wobbles a little).
                int up = 0;
                for (int i = 1; i < 3; ++i)
                    if (std::abs( normal_world[i] ) > std::abs( normal_world[up] ))
                        up = i;
                const int axis_u = up == 0 ? 1 : 0;
                const int axis_v = up == 2 ? 1 : 2;
                if (world_waves && std::abs( normal_world[up] ) > 0.9f)
                {
                    float world_u[3] = {};
                    float world_v[3] = {};
                    world_u[axis_u] = 1.0f;
                    world_v[axis_v] = 1.0f;
                    world_to_view( world_u, out + 64 );
                    world_to_view( world_v, out + 68 );
                    const double tile = sea ? 1024.0 : 32.0 * m_ConfigReflectionWaveSize;
                    out[67] = static_cast<float>(std::fmod( static_cast<double>(position[axis_u]), tile ));
                    out[71] = static_cast<float>(std::fmod( static_cast<double>(position[axis_v]), tile ));
                    out[79] = static_cast<float>(tile);
                    // Like the wave areas of GTA V: one main direction (wind, swell), the shorter waves spread more about it.
                    // Whole cycles per tile, so the pattern still repeats per tile; the direction is good to a few degrees.
                    const float cycles[4] = { 9.2f, 13.9f, 26.4f, 49.0f };
                    const float offsets[4] = { 0.0f, 22.0f, -28.0f, 50.0f };
                    const float main = m_ConfigReflectionWaveDirection * 0.01745329f;
                    for (int i = 0; i < 4; ++i)
                    {
                        const float angle = main + offsets[i] * m_ConfigReflectionWaveSpread * 0.01745329f;
                        float kx = std::round( cycles[i] * std::cos( angle ) );
                        float ky = std::round( cycles[i] * std::sin( angle ) );
                        if (kx == 0.0f && ky == 0.0f)
                            kx = 1.0f;
                        out[80 + i * 2] = kx;
                        out[81 + i * 2] = ky;
                    }
                    out[88] = std::cos( main );
                    out[89] = std::sin( main );
                    out[90] = m_ConfigReflectionWaveHeight;
                    out[76] = 1.0f;
                    out[77] = m_ConfigReflectionWaveSlope;
                    out[78] = 40.0f; // largest shift of the lookup (pixels at 1080 lines)
                    if (sea)
                    {
                        // The four readings of the waves: metres of a tile and turn against the wind. Whole numbers, so the
                        // pattern goes on where the position of the camera wraps.
                        // One main direction: the second reading only breaks the repetition, it is no second set of waves.
                        const float metres[4] = { 5.0f * m_ConfigSeaWaveLength, 3.1f * m_ConfigSeaWaveLength, 28.8f * m_ConfigSeaRippleSize, 11.2f * m_ConfigSeaRippleSize };
                        const float turns[4] = { 0.0f, 0.22f, 0.35f, 2.2f };
                        for (int i = 0; i < 4; ++i)
                        {
                            const float count = static_cast<float>(tile) / metres[i];
                            out[108 + i * 2] = std::round( count * std::cos( main + turns[i] ) );
                            out[109 + i * 2] = std::round( count * std::sin( main + turns[i] ) );
                        }
                        out[116] = m_ConfigSeaBlur;
                        for (int i = 0; i < 2; ++i)
                        {
                            // Triangles of a fifth of the picture; half of the rows, so the grid fits the tile.
                            const float across = std::round( static_cast<float>(tile) / metres[2 + i] * 4.0f );
                            out[124 + i * 2] = across;
                            out[125 + i * 2] = std::round( across * 0.57735f );
                        }
                        out[119] = static_cast<float>(m_ReflHeight);
                        out[120] = m_ConfigSeaSwell;
                        out[121] = m_ConfigSeaRipple;
                        out[122] = m_ConfigSeaCalm;
                        out[123] = m_ConfigSeaDark;
                        sea_axes = true;
                    }
                }
                float sun[3] = {};
                float sun_colour[3] = { 1.0f, 0.96f, 0.88f };
                // The sun of the shadows and of '[SunShadows] VisibleSun', else the one of the game.
                const bool sun_found = SunOfTrack( sun, sun_colour ) || ReadSunDirection( sun );
                if (glint && sun_found)
                {
                    world_to_view( sun, out + 72 );
                    out[75] = m_ConfigReflectionSunGlint * (sea_axes ? SunWeather() : 1.0f);
                    std::memcpy( out + 128, sun_colour, sizeof( sun_colour ) );
                }
            }
            m_Context->Unmap( m_MirrorConstants.Get(), 0 );
        }

        auto & composite_blend = m_ReflBlends[0x100];
        if (!composite_blend)
        {
            D3D11_BLEND_DESC desc = {};
            auto & target = desc.RenderTarget[0];
            target.BlendEnable = TRUE;
            target.SrcBlend = D3D11_BLEND_SRC_ALPHA;
            target.DestBlend = D3D11_BLEND_INV_SRC_ALPHA;
            target.BlendOp = D3D11_BLEND_OP_ADD;
            target.SrcBlendAlpha = D3D11_BLEND_ZERO;
            target.DestBlendAlpha = D3D11_BLEND_ONE;
            target.BlendOpAlpha = D3D11_BLEND_OP_ADD;
            target.RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL;
            m_Device->CreateBlendState( &desc, composite_blend.Put() );
        }
        m_Context->OMSetBlendState( composite_blend.Get(), one, 0xFFFFFFFF );

        // With the stencil copy the shader picks the pixels itself (water, holes in it); the water bit is cleared everywhere.
        auto & composite_depth = m_ReflDepthStates[stencil ? 0x101u : 0x100u];
        if (!composite_depth)
        {
            D3D11_DEPTH_STENCIL_DESC desc = {};
            desc.DepthEnable = FALSE;
            desc.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ZERO;
            desc.DepthFunc = D3D11_COMPARISON_ALWAYS;
            desc.StencilEnable = TRUE;
            desc.StencilReadMask = 1;
            desc.StencilWriteMask = 1;
            desc.FrontFace.StencilFunc = stencil ? D3D11_COMPARISON_ALWAYS : D3D11_COMPARISON_EQUAL;
            desc.FrontFace.StencilFailOp = D3D11_STENCIL_OP_KEEP;
            desc.FrontFace.StencilDepthFailOp = D3D11_STENCIL_OP_KEEP;
            desc.FrontFace.StencilPassOp = D3D11_STENCIL_OP_ZERO;
            desc.BackFace = desc.FrontFace;
            m_Device->CreateDepthStencilState( &desc, composite_depth.Put() );
        }
        m_Context->OMSetDepthStencilState( composite_depth.Get(), 1 );

        auto & composite_raster = m_ReflRasters[0x100];
        if (!composite_raster)
        {
            D3D11_RASTERIZER_DESC desc = {};
            desc.FillMode = D3D11_FILL_SOLID;
            desc.CullMode = D3D11_CULL_NONE;
            desc.DepthClipEnable = FALSE;
            desc.ScissorEnable = TRUE;
            m_Device->CreateRasterizerState( &desc, composite_raster.Put() );
        }
        m_Context->RSSetState( composite_raster.Get() );

        m_Context->IASetInputLayout( nullptr );
        m_Context->VSSetShader( m_ReflCompositeVs.Get(), nullptr, 0 );
        m_Context->PSSetShader( sea && sea_axes ? m_ReflSeaPs.Get() : m_ReflCompositePs.Get(), nullptr, 0 );
        ID3D11Buffer * tint_buffer = m_MirrorConstants.Get();
        m_Context->PSSetConstantBuffers( 0, 1, &tint_buffer );
        ID3D11ShaderResourceView * reflection[10] = { m_ReflTargetSrv.Get(), m_ReflSkyView.Get(), m_ReflWeightSrv.Get(),
            stencil ? m_ReflMaskSrv.Get() : nullptr, stencil ? m_ReflFrameCopyView.Get() : nullptr, stencil ? m_ReflMaskDepthSrv.Get() : nullptr,
            lights_target ? m_ReflLightSrv.Get() : nullptr, sky_by_direction ? m_CarSkyPanoView.Get() : nullptr, sea ? m_SeaWavesView.Get() : nullptr, sea ? m_SeaNoiseView.Get() : nullptr };
        m_Context->PSSetShaderResources( 0, 10, reflection );
        ID3D11SamplerState * sky_samplers[2] = { m_PresentSampler.Get(), sky_by_direction ? m_CarSkyPanoSampler.Get() : m_PresentSampler.Get() };
        m_Context->PSSetSamplers( 1, 2, sky_samplers );
        if (sea)
        {
            ID3D11SamplerState * sea_samplers[2] = { m_SeaWavesSampler.Get(), m_ReflMipSampler.Get() };
            m_Context->PSSetSamplers( 3, 2, sea_samplers );
        }
        GpuContext()->Draw( 3, 0 );

        // The next draws set their own state; the target must not stay bound as a texture.
        ID3D11ShaderResourceView * none[10] = {};
        m_Context->PSSetShaderResources( 0, 10, none );
    }
}
