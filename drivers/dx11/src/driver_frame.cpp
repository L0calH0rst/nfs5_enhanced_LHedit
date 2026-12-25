// driver_frame.cpp – THRASH frame buffer calls: windows, clear, page flip, present, lock, movies, read and write.
// Part of the Driver class (driver.h); shared helpers are in driver_internal.h.

#include "driver_internal.h"

namespace dx11z
{
    int Driver::Window(
        int window
    )
    {
        StoreState( 0x3B, static_cast<std::uint32_t>(window) );

        if (window != m_SelectedWindow)
        {
            Trace( "window %d", window );
        }

        m_SelectedWindow = window;
        return window != 0 && m_Frame;
    }

    void Driver::ClearWindow()
    {
        if (!m_FrameView)
            return;

        Flush();
        EndParticleLayer();

        if (m_Locked)
        {
            UnlockWindow( nullptr );
        }

        const bool depth_only = m_SelectedWindow == 3 || m_SelectedWindow == 5;
        const bool full = m_Clip.left <= 0 && m_Clip.top <= 0 && m_Clip.right >= m_Width && m_Clip.bottom >= m_Height;

        float color[4];
        ColorToFloat4( m_BackgroundColor, color );
        // B46: the clear colour is the sky of the rear view mirror wherever its sky dome does not reach (corners, a plain
        // light blue). Night and storm darken it as the sky (the factor of the last graded draw of this frame, 1 at the
        // frame start and in the menus).
        if (!depth_only)
            for (int c = 0; c < 3; ++c)
                color[c] *= m_CarReflSkyGrade[static_cast<std::size_t>(c)];

        if (full)
        {
            if (!depth_only)
            {
                // '[Dx11] SkyEdgeFill' (B32): alpha 1 = all clear colour, the sky draws lower it.
                if (m_ConfigSkyEdgeFill != 0)
                {
                    color[3] = 1.0f;
                    std::memcpy( m_SkyEdgeClear, color, sizeof( color ) );
                    m_SkyEdgeState = 1;
                }
                GpuContext()->ClearRenderTargetView( m_FrameView.Get(), color );
            }

            GpuContext()->ClearDepthStencilView( m_DepthView.Get(), D3D11_CLEAR_DEPTH | D3D11_CLEAR_STENCIL, BufferDepth( m_ClearDepthValue ), 0 );
            return;
        }

        ClearConstants constants = {};
        const D3D11_RECT clip = ScaledClip();
        constants.m_Rect[0] = static_cast<float>(clip.left);
        constants.m_Rect[1] = static_cast<float>(clip.top);
        constants.m_Rect[2] = static_cast<float>(clip.right - clip.left);
        constants.m_Rect[3] = static_cast<float>(clip.bottom - clip.top);
        constants.m_Target[0] = static_cast<float>(m_RenderWidth);
        constants.m_Target[1] = static_cast<float>(m_RenderHeight);
        constants.m_Target[2] = BufferDepth( m_ClearDepthValue );
        std::memcpy( constants.m_Color, color, sizeof( color ) );

        D3D11_MAPPED_SUBRESOURCE mapped = {};
        if (SUCCEEDED( m_Context->Map( m_ClearConstants.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped ) ))
        {
            std::memcpy( mapped.pData, &constants, sizeof( constants ) );
            m_Context->Unmap( m_ClearConstants.Get(), 0 );
        }

        ID3D11RenderTargetView * target = m_FrameView.Get();
        m_Context->OMSetRenderTargets( 1, &target, m_DepthView.Get() );

        D3D11_VIEWPORT viewport = { 0, 0, static_cast<float>(m_RenderWidth), static_cast<float>(m_RenderHeight), 0, 1 };
        m_Context->RSSetViewports( 1, &viewport );
        m_Context->RSSetState( m_PlainRaster.Get() );

        InvalidatePipeline();

        const float factor[4] = {};
        m_Context->OMSetBlendState( depth_only ? m_ClearDepthOnlyBlend.Get() : m_ClearColorBlend.Get(), factor, 0xFFFFFFFF );
        m_Context->OMSetDepthStencilState( m_ClearDepth.Get(), 0 );
        m_Context->IASetInputLayout( nullptr );
        m_Context->IASetPrimitiveTopology( D3D11_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP );
        m_Context->VSSetShader( m_ClearVs.Get(), nullptr, 0 );
        m_Context->PSSetShader( m_ClearPs.Get(), nullptr, 0 );
        ID3D11Buffer * buffer = m_ClearConstants.Get();
        m_Context->VSSetConstantBuffers( 0, 1, &buffer );
        m_Context->PSSetConstantBuffers( 0, 1, &buffer );
        GpuContext()->Draw( 4, 0 );
    }

    int Driver::Clip(
        int x0,
        int y0,
        int x1,
        int y1
    )
    {
        Trace( "clip %d %d %d %d", x0, y0, x1, y1 );
        Flush();

        m_Clip.left = std::clamp( x0, 0, std::max( m_Width, 0 ) );
        m_Clip.top = std::clamp( y0, 0, std::max( m_Height, 0 ) );
        m_Clip.right = std::clamp( x1, 0, std::max( m_Width, 0 ) );
        m_Clip.bottom = std::clamp( y1, 0, std::max( m_Height, 0 ) );
        return 1;
    }

    int Driver::FlushWindow()
    {
        Flush();
        return 1;
    }

    void Driver::PageFlip()
    {
        ++m_FlipCount;
        // Textures kept over a reset: the game uploads its pool in one go, what is left after that frame is not coming back.
        // Also when none is left, for its line in the log.
        if (m_KeptCount > 0 && (m_KeptUsed || ::GetTickCount64() - m_KeptSince > 30000))
            ReleaseKeptTextures( m_KeptUsed ? "after the uploads" : "none came within 30 s" );
        PollLfspReload();
        // B36: a sky image held without water ('SkyHold' -1) belongs to its race; the menus end it.
        if (*reinterpret_cast<const std::int32_t *>(0x0065B928) != 0)
        {
            m_SkyImageFlip = 0xFFFFFFFFu;
            m_CarSkyBlend = 0.0f;
            ReleaseWaterTrack( false ); // the scenery in the water belongs to its race too
        }
        UpdateMenuBake();
        m_HeadMesh = false;
        m_HeadFrameValid = false;
        m_DayMesh = false;
        Flush();
        EndParticleLayer();
        // The queue run never went back to list 0 (no HUD after the world, the game's F5 hides it): reflections and
        // ambient occlusion here, as at the queue end in NoteQueueList.
        if (m_QueueList > 0)
        {
            TestLampGlows();
            if (m_ConfigSun != 0)
                DrawSunShadows();
            DrawLeaves();
            DrawReflections();
            DrawWetRoad();
            if (m_ConfigAo && m_ReflViewIsMain)
                DrawAmbientOcclusion();
            if (m_ReflViewIsMain)
                DrawEyes();
            m_QueueList = 0;
        }
        // B46: the sky factor for the clear colour is set again by the graded draws of the next frame.
        m_CarReflSkyGrade = { 1.0f, 1.0f, 1.0f };
        LogLampGlows();
        // Glows not tested in this frame belong to its depth, not the next one.
        m_GlowProbes.clear();
        m_GlowCurrent = -1;
        m_ReflUsed = 0;
        m_ReflSkyCount = 0;
        m_ReflSkyPhase = true;
        m_ReflSkyRun = false;
        LogLampTable();
        if (m_ConfigCarRefl > 0)
            CarReflReport();
        ProbeFlip();
        PollFrameLog();

        if (m_Locked)
            UnlockWindow( nullptr );

        if (!m_SwapChain || !m_ResolvedView)
            return;

        // DXGI leaves exclusive mode when the window loses focus, return once it is back.
        if (m_ReenterFullscreen && !m_Inactive && !::IsIconic( m_Window ))
        {
            m_ReenterFullscreen = false;
            EnterFullscreen();
        }

        {
            FrameLog::Scope frame_section( m_FrameLog, kFramePresent );
            ResolveFrame();
            GpuContext()->CopyResource( m_Front.Get(), m_Resolved.Get() );
        }
        PresentFront();

        // Follow the window when something else resized it, the next frame renders at the new size.
        RECT client = {};
        ::GetClientRect( m_Window, &client );

        const int client_width = client.right - client.left;
        const int client_height = client.bottom - client.top;

        if (client_width > 0 && client_height > 0 && (client_width != m_BackBufferWidth || client_height != m_BackBufferHeight))
        {
            m_BackBufferWidth = client_width;
            m_BackBufferHeight = client_height;

            if (CreateSwapChain())
            {
                const int render_width = m_RenderWidth;
                const int render_height = m_RenderHeight;

                ComputeRenderSize();

                if (render_width != m_RenderWidth || render_height != m_RenderHeight)
                {
                    const D3D11_RECT clip = m_Clip;
                    CreateFrame( m_Width, m_Height );
                    m_Clip = clip;
                }
            }
        }
    }

    void Driver::PresentFront()
    {
        FrameLog::Scope frame_section( m_FrameLog, kFramePresent );
        if (!m_SwapChain || !m_FrontView)
            return;

        // Fit the frame into the back buffer with its own aspect ratio, a frame rendered at
        // the fitted size is copied one to one.
        const float scale = std::min( static_cast<float>(m_BackBufferWidth) / static_cast<float>(m_RenderWidth),
            static_cast<float>(m_BackBufferHeight) / static_cast<float>(m_RenderHeight) );
        const float width = std::round( static_cast<float>(m_RenderWidth) * scale );
        const float height = std::round( static_cast<float>(m_RenderHeight) * scale );
        const float destination[4] = { std::floor( (static_cast<float>(m_BackBufferWidth) - width) * 0.5f ),
            std::floor( (static_cast<float>(m_BackBufferHeight) - height) * 0.5f ), width, height };
        const float source[4] = { 0, 0, 1, 1 };

        ID3D11RenderTargetView * target = m_BackBufferView.Get();

        const float black[4] = { 0, 0, 0, 1 };
        GpuContext()->ClearRenderTargetView( target, black );
        Blit( m_FrontView.Get(), target, m_BackBufferWidth, m_BackBufferHeight, destination, source, m_Brightness, m_PresentSampler.Get(),
            m_HdrActive ? m_PresentHdrPs.Get() : nullptr );
        PresentBackBuffer();
    }

    void Driver::PresentBackBuffer()
    {
        if (!m_SwapChain)
            return;

        if (m_ProbeOn)
        {
            DrawProbe();
        }
        DrawSmokeInfo();

        // Nothing to show while minimized, a short wait keeps the paused game from spinning.
        if (::IsIconic( m_Window ))
        {
            Trace( "present skipped, minimized" );
            ::Sleep( 16 );
            return;
        }

        // Frame log: a red square at the top left while it records.
        if (m_FrameLog.Recording())
        {
            ID3D11DeviceContext1 * context = nullptr;
            if (SUCCEEDED( m_Context->QueryInterface( __uuidof(ID3D11DeviceContext1), reinterpret_cast<void **>(&context) ) ) && context)
            {
                const int u = std::max( 1, static_cast<int>(m_BackBufferHeight) / 720 );
                const D3D11_RECT rect = { 8 * u, 8 * u, 20 * u, 20 * u };
                const float red[4] = { 0.9f, 0.05f, 0.05f, 1.0f };
                context->ClearView( m_BackBufferView.Get(), DisplayColour( red ).data(), &rect, 1 );
                context->Release();
            }
        }

        BOOL fullscreen = FALSE;
        m_SwapChain->GetFullscreenState( &fullscreen, nullptr );
        const UINT flags = !m_ConfigVsync && m_AllowTearing && !fullscreen ? static_cast<UINT>(DXGI_PRESENT_ALLOW_TEARING) : 0u;
        m_FrameLog.BeforePresent();
        m_SwapChain->Present( m_ConfigVsync ? 1 : 0, flags );
        m_Context.Forget(); // a flip swap chain unbinds its back buffer, overlays may have drawn
        m_Context.TakeCounts( m_FrameLog.Counts().m_Sets, m_FrameLog.Counts().m_SetsSame );
        LogLines( m_Context.TakeErrors() );
        m_FrameLog.AfterPresent( *reinterpret_cast<const std::int32_t *>(0x0065B928) == 0 );

        if (m_FrameLogToggle)
        {
            m_FrameLogToggle = false;
            if (m_FrameLog.Recording())
            {
                StopFrameLog();
            }
            else
            {
                StartFrameLog();
            }
        }
    }

    int Driver::Sync(
        int mode
    )
    {
        Flush();

        if (mode == 0 && m_Context)
        {
            m_Context->Flush();
        }

        return 0;
    }

    LockInfo * Driver::LockWindow()
    {
        if (!m_Frame || !m_Staging || m_SelectedWindow == 0 || m_SelectedWindow == 3 || m_SelectedWindow == 5)
        {
            Trace( "lockwindow refused, window %d", m_SelectedWindow );
            return nullptr;
        }

        Flush();
        EndParticleLayer();

        if (m_Locked)
        {
            Trace( "lockwindow while locked" );
            return &m_Lock;
        }

        Trace( "lockwindow window %d bits %d", m_SelectedWindow, m_FrameBits );

        if (IsDirect())
        {
            GpuContext()->CopyResource( m_Staging.Get(), m_Frame.Get() );
        }
        else
        {
            DownsampleFrame( IsFrontSelected() );
            GpuContext()->CopyResource( m_Staging.Get(), m_GameFrame.Get() );
        }

        D3D11_MAPPED_SUBRESOURCE mapped = {};
        if (FAILED( m_Context->Map( m_Staging.Get(), 0, D3D11_MAP_READ_WRITE, 0, &mapped ) ))
        {
            return nullptr;
        }

        m_LockMapped = mapped.pData;
        m_LockMappedPitch = mapped.RowPitch;

        if (m_FrameBits == 16)
        {
            const std::uint32_t pitch = static_cast<std::uint32_t>(m_Width) * 2;
            m_LockPixels.resize( static_cast<std::size_t>(pitch) * static_cast<std::size_t>(m_Height) );
            ToRgb565( static_cast<const std::uint8_t *>(mapped.pData), mapped.RowPitch, m_LockPixels.data(), pitch, m_Width, m_Height );
            m_Lock.m_Bits = m_LockPixels.data();
            m_Lock.m_Pitch = static_cast<std::int32_t>(pitch);
            m_Lock.m_Format = formats::RGB565;
        }
        else
        {
            m_Lock.m_Bits = mapped.pData;
            m_Lock.m_Pitch = static_cast<std::int32_t>(mapped.RowPitch);
            m_Lock.m_Format = formats::ARGB8888;
        }

        m_Lock.m_Width = m_Width;
        m_Lock.m_Height = m_Height;
        m_Locked = true;

        // Kept to find out on unlock whether the game wrote anything.
        const auto * bits = static_cast<const std::uint8_t *>(m_Lock.m_Bits);
        m_LockSnapshot.assign( bits, bits + static_cast<std::size_t>(m_Lock.m_Pitch) * static_cast<std::size_t>(m_Height) );
        return &m_Lock;
    }

    bool Driver::MovieBlit(
        const void * pixels,
        int pitch,
        int width,
        int height,
        int x,
        int y,
        int scale
    )
    {
        // Only for a movie drawn into the front buffer.
        if (!m_ConfigMovie || !m_MoviePs || !m_Front || !IsFrontSelected() || pixels == nullptr || scale < 1 || width < 8 || height < 8 ||
            width > 2048 || height > 2048 || pitch < width * 2 || (width & 1) != 0)
        {
            return false;
        }

        Flush();

        if (m_MovieWidth != width || m_MovieHeight != height || !m_MovieTexture)
        {
            m_MovieView.Reset();
            m_MovieTexture.Reset();

            D3D11_TEXTURE2D_DESC desc = {};
            desc.Width = static_cast<UINT>(width);
            desc.Height = static_cast<UINT>(height);
            desc.MipLevels = 1;
            desc.ArraySize = 1;
            desc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
            desc.SampleDesc.Count = 1;
            desc.Usage = D3D11_USAGE_DEFAULT;
            desc.BindFlags = D3D11_BIND_SHADER_RESOURCE;

            if (FAILED( m_Device->CreateTexture2D( &desc, nullptr, m_MovieTexture.Put() ) ) ||
                FAILED( m_Device->CreateShaderResourceView( m_MovieTexture.Get(), nullptr, m_MovieView.Put() ) ))
            {
                m_MovieView.Reset();
                m_MovieTexture.Reset();
                return false;
            }

            m_MovieWidth = width;
            m_MovieHeight = height;
            m_MovieBarTop = -1;
            m_MovieBarBottom = -1;
        }

        // A pause between frames means another movie, its bars are measured again.
        const DWORD now = ::GetTickCount();

        if (now - m_MovieTick > 500)
        {
            m_MovieBarTop = -1;
            m_MovieBarBottom = -1;
        }

        m_MovieTick = now;

        if (!m_MovieLogged)
        {
            m_MovieLogged = true;
            Log( "Movie frame %dx%d at %d,%d scale %d, bicubic sharpness %.2f", width, height, x, y, scale, m_MovieSharpness );
        }

        m_MoviePixels.resize( static_cast<std::size_t>(width) * static_cast<std::size_t>(height) * 4 );
        FromMovieYuv( static_cast<const std::uint8_t *>(pixels), static_cast<std::uint32_t>(pitch), m_MoviePixels.data(), static_cast<std::uint32_t>(width) * 4, width, height );
        GpuContext()->UpdateSubresource( m_MovieTexture.Get(), 0, nullptr, m_MoviePixels.data(), static_cast<UINT>(width) * 4, 0 );

        // A movie as wide as the screen fills the window, in the aspect ratio of what is left
        // after the black bars of the frame, the smallest bars seen so far.
        if (m_ConfigMovieFill && x == 0 && width * scale == m_Width && m_BackBufferView && !::IsIconic( m_Window ))
        {
            int top = 0;
            int bottom = 0;

            if (FindMovieBars( static_cast<const std::uint8_t *>(pixels), static_cast<std::uint32_t>(pitch), width, height, top, bottom ))
            {
                const int previous_top = m_MovieBarTop;
                const int previous_bottom = m_MovieBarBottom;
                m_MovieBarTop = m_MovieBarTop < 0 ? top : std::min( m_MovieBarTop, top );
                m_MovieBarBottom = m_MovieBarBottom < 0 ? bottom : std::min( m_MovieBarBottom, bottom );

                if (m_MovieBarTop != previous_top || m_MovieBarBottom != previous_bottom)
                {
                    Log( "Movie black bars %d at the top, %d at the bottom", m_MovieBarTop, m_MovieBarBottom );
                }
            }

            int cut_top = std::max( m_MovieBarTop, 0 );
            int cut_bottom = std::max( m_MovieBarBottom, 0 );

            // A frame that is mostly bars is not trusted.
            if (cut_top + cut_bottom > height / 2)
            {
                cut_top = 0;
                cut_bottom = 0;
            }

            const int visible = height - cut_top - cut_bottom;
            const float region[4] = { 0, static_cast<float>(cut_top) / static_cast<float>(height), 1, static_cast<float>(visible) / static_cast<float>(height) };

            const float target_width = static_cast<float>(m_BackBufferWidth);
            const float target_height = static_cast<float>(m_BackBufferHeight);
            const float movie_width = static_cast<float>(width * scale);
            const float movie_height = static_cast<float>(visible * scale);
            const float fit = std::min( target_width / movie_width, target_height / movie_height );
            const float fitted_width = std::round( movie_width * fit );
            const float fitted_height = std::round( movie_height * fit );
            const float place[4] = { std::floor( (target_width - fitted_width) * 0.5f ), std::floor( (target_height - fitted_height) * 0.5f ), fitted_width, fitted_height };

            const float black[4] = { 0, 0, 0, 1 };
            GpuContext()->ClearRenderTargetView( m_BackBufferView.Get(), black );
            Blit( m_MovieView.Get(), m_BackBufferView.Get(), m_BackBufferWidth, m_BackBufferHeight, place, region, m_Brightness, m_PointSampler.Get(), m_HdrActive ? m_MovieHdrPs.Get() : m_MoviePs.Get(),
                m_MovieSharpness );
            PresentBackBuffer();
            return true;
        }

        // Edges snap to whole pixels of the frame so the picture has no soft border.
        const float left = std::round( static_cast<float>(x) * m_ScaleX );
        const float top = std::round( static_cast<float>(y) * m_ScaleY );
        const float right = std::round( static_cast<float>(x + width * scale) * m_ScaleX );
        const float bottom = std::round( static_cast<float>(y + height * scale) * m_ScaleY );
        const float destination[4] = { left, top, right - left, bottom - top };
        const float source[4] = { 0, 0, 1, 1 };

        Blit( m_MovieView.Get(), m_FrontTarget.Get(), m_RenderWidth, m_RenderHeight, destination, source, 1.0f, m_PointSampler.Get(), m_MoviePs.Get(), m_MovieSharpness );
        PresentFront();
        return true;
    }

    int Driver::UnlockWindow(
        LockInfo *
    )
    {
        if (!m_Locked)
        {
            return 1;
        }

        m_Locked = false;

        const std::size_t size = static_cast<std::size_t>(m_Lock.m_Pitch) * static_cast<std::size_t>(m_Height);
        const bool written = m_LockSnapshot.size() != size || std::memcmp( m_LockSnapshot.data(), m_Lock.m_Bits, size ) != 0;
        Trace( "unlockwindow written %d", written ? 1 : 0 );

        if (written && m_FrameBits == 16)
        {
            FromRgb565( m_LockPixels.data(), static_cast<std::uint32_t>(m_Lock.m_Pitch), static_cast<std::uint8_t *>(m_LockMapped), m_LockMappedPitch,
                m_Width, m_Height );
        }

        m_Context->Unmap( m_Staging.Get(), 0 );
        m_LockMapped = nullptr;

        if (!written)
        {
            return 1;
        }

        if (IsDirect())
        {
            GpuContext()->CopyResource( m_Frame.Get(), m_Staging.Get() );
        }
        else
        {
            // Scale the game image back over the frame or the front buffer.
            GpuContext()->CopyResource( m_Upload.Get(), m_Staging.Get() );
            const float destination[4] = { 0, 0, static_cast<float>(m_RenderWidth), static_cast<float>(m_RenderHeight) };
            const float source[4] = { 0, 0, 1, 1 };
            const bool front = IsFrontSelected();
            Blit( m_UploadView.Get(), front ? m_FrontTarget.Get() : m_FrameView.Get(), m_RenderWidth, m_RenderHeight, destination, source, 1.0f,
                m_PresentSampler.Get() );

            if (front)
            {
                PresentFront();
            }
        }

        return 1;
    }

    int Driver::ReadRect(
        int x,
        int y,
        int width,
        int height,
        void * out
    )
    {
        Trace( "readrect %d %d %d %d", x, y, width, height );

        if (!m_Frame || out == nullptr || width <= 0 || height <= 0)
        {
            return 0;
        }

        Flush();
        EndParticleLayer();

        if (m_Locked)
        {
            UnlockWindow( nullptr );
        }

        const int x0 = std::clamp( x, 0, m_Width );
        const int y0 = std::clamp( y, 0, m_Height );
        const int x1 = std::clamp( x + width, 0, m_Width );
        const int y1 = std::clamp( y + height, 0, m_Height );

        const std::size_t pixel = m_FrameBits == 16 ? 2 : 4;
        std::memset( out, 0, static_cast<std::size_t>(width) * static_cast<std::size_t>(height) * pixel );

        if (x1 <= x0 || y1 <= y0)
        {
            return 1;
        }

        // Small probes skip the downscale of the whole frame, the 4x4 sun probe may take the
        // pixels of its previous request.
        const bool sun_probe = width == 4 && height == 4;

        if ((x1 - x0) * (y1 - y0) <= 32 * 32 && ReadRectProbe( x0, y0, x1, y1, x, y, width, sun_probe, static_cast<std::uint8_t *>(out) ))
        {
            return 1;
        }

        ID3D11Texture2D * source_texture = m_Frame.Get();

        if (!IsDirect())
        {
            DownsampleFrame( IsFrontSelected() );
            source_texture = m_GameFrame.Get();
        }

        D3D11_BOX box = { static_cast<UINT>(x0), static_cast<UINT>(y0), 0, static_cast<UINT>(x1), static_cast<UINT>(y1), 1 };
        GpuContext()->CopySubresourceRegion( m_Staging.Get(), 0, static_cast<UINT>(x0), static_cast<UINT>(y0), 0, source_texture, 0, &box );
        D3D11_MAPPED_SUBRESOURCE mapped = {};

        if (FAILED( m_Context->Map( m_Staging.Get(), 0, D3D11_MAP_READ, 0, &mapped ) ))
        {
            return 0;
        }

        auto * destination = static_cast<std::uint8_t *>(out);

        for (int row = y0; row < y1; ++row)
        {
            const auto * source = static_cast<const std::uint8_t *>( mapped.pData ) + static_cast<std::size_t>( row ) * mapped.RowPitch +
                static_cast<std::size_t>( x0 ) * 4;
            auto * line = destination + (static_cast<std::size_t>( row - y ) * static_cast<std::size_t>( width ) + static_cast<std::size_t>( x0 - x )) * pixel;

            if (pixel == 2)
            {
                ToRgb565( source, 0, line, 0, x1 - x0, 1 );
            }
            else
            {
                std::memcpy( line, source, static_cast<std::size_t>(x1 - x0) * 4 );
            }
        }

        m_Context->Unmap( m_Staging.Get(), 0 );
        return 1;
    }

    bool Driver::ReadRectProbe(
        int x0,
        int y0,
        int x1,
        int y1,
        int x,
        int y,
        int width,
        bool allow_previous,
        std::uint8_t * out
    )
    {
        if (IsFrontSelected() || !m_Resolved)
            return false;

        // Render pixels covered by the game pixels, the source of every game pixel is the render
        // pixel under its center like the linear downscale would pick it for small factors.
        ProbeRead request = {};
        request.m_X0 = x0;
        request.m_Y0 = y0;
        request.m_X1 = x1;
        request.m_Y1 = y1;
        request.m_X = x;
        request.m_Y = y;
        request.m_Width = width;
        request.m_ScaleX = m_ScaleX;
        request.m_ScaleY = m_ScaleY;
        request.m_FrameBits = m_FrameBits;
        request.m_RenderX0 = std::clamp( static_cast<int>(std::floor( static_cast<float>(x0) * m_ScaleX )), 0, m_RenderWidth - 1 );
        request.m_RenderY0 = std::clamp( static_cast<int>(std::floor( static_cast<float>(y0) * m_ScaleY )), 0, m_RenderHeight - 1 );
        request.m_RenderX1 = std::clamp( static_cast<int>(std::ceil( static_cast<float>(x1) * m_ScaleX )), request.m_RenderX0 + 1, m_RenderWidth );
        request.m_RenderY1 = std::clamp( static_cast<int>(std::ceil( static_cast<float>(y1) * m_ScaleY )), request.m_RenderY0 + 1, m_RenderHeight );

        if (request.m_RenderX1 - request.m_RenderX0 > PROBE_SIZE || request.m_RenderY1 - request.m_RenderY0 > PROBE_SIZE)
            return false;

        for (ComPtr<ID3D11Texture2D> & probe : m_Probes)
        {
            if (probe)
                continue;

            D3D11_TEXTURE2D_DESC desc = {};
            desc.Width = PROBE_SIZE;
            desc.Height = PROBE_SIZE;
            desc.MipLevels = 1;
            desc.ArraySize = 1;
            desc.Format = m_FrameFormat;
            desc.SampleDesc.Count = 1;
            desc.Usage = D3D11_USAGE_STAGING;
            desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;

            if (FAILED( m_Device->CreateTexture2D( &desc, nullptr, probe.Put() ) ))
                return false;
        }

        // The current request is copied in any case, it serves the next sun read.
        const std::size_t slot = m_ProbeNext;
        const std::size_t previous = slot ^ 1;
        m_ProbeNext = previous;

        ResolveFrame();

        const D3D11_BOX box = { static_cast<UINT>(request.m_RenderX0), static_cast<UINT>(request.m_RenderY0), 0,
            static_cast<UINT>(request.m_RenderX1), static_cast<UINT>(request.m_RenderY1), 1 };
        GpuContext()->CopySubresourceRegion( m_Probes[slot].Get(), 0, 0, 0, 0, m_Resolved.Get(), 0, &box );

        request.m_Time = std::chrono::steady_clock::now();
        request.m_Valid = true;
        m_ProbeReads[slot] = request;

        // A recent read of the same size and frame layout is answered from the previous copy.
        std::size_t source = slot;
        const ProbeRead & last = m_ProbeReads[previous];

        if (allow_previous && last.m_Valid && request.m_Time - last.m_Time < PROBE_REUSE_WINDOW && last.m_Width == width &&
            last.m_X1 - last.m_X0 == x1 - x0 && last.m_Y1 - last.m_Y0 == y1 - y0 && last.m_ScaleX == m_ScaleX && last.m_ScaleY == m_ScaleY &&
            last.m_FrameBits == m_FrameBits)
        {
            source = previous;
        }

        D3D11_MAPPED_SUBRESOURCE mapped = {};

        if (FAILED( m_Context->Map( m_Probes[source].Get(), 0, D3D11_MAP_READ, 0, &mapped ) ))
        {
            m_ProbeReads[slot].m_Valid = false;
            return false;
        }

        // The game gives up on the lens flare when reads average more than 5 ms.
        const auto waited = std::chrono::duration_cast<std::chrono::microseconds>( std::chrono::steady_clock::now() - request.m_Time );

        if (waited.count() > 5000 && m_SlowProbeLogs < 10)
        {
            ++m_SlowProbeLogs;
            Log( "readrect %dx%d waited %.1f ms for the GPU, %s copy", x1 - x0, y1 - y0, static_cast<double>(waited.count()) / 1000.0,
                source == slot ? "current" : "previous" );
        }

        // A copy that answered is not used twice, the one just made answers the next read.
        const ProbeRead read = m_ProbeReads[source];

        if (source == previous)
        {
            m_ProbeReads[previous].m_Valid = false;
        }

        const std::size_t pixel = read.m_FrameBits == 16 ? 2 : 4;

        // The caller cleared the whole output, only the part inside the frame is written.
        for (int row = read.m_Y0; row < read.m_Y1; ++row)
        {
            const int render_row = std::clamp( static_cast<int>( (static_cast<float>(row) + 0.5f) * read.m_ScaleY ), read.m_RenderY0, read.m_RenderY1 - 1 ) -
                read.m_RenderY0;
            const auto * line_in = static_cast<const std::uint8_t *>( mapped.pData ) + static_cast<std::size_t>( render_row ) * mapped.RowPitch;
            auto * line_out = out + (static_cast<std::size_t>( row - read.m_Y ) * static_cast<std::size_t>( read.m_Width ) +
                static_cast<std::size_t>( read.m_X0 - read.m_X )) * pixel;

            for (int column = read.m_X0; column < read.m_X1; ++column)
            {
                const int render_column = std::clamp( static_cast<int>( (static_cast<float>(column) + 0.5f) * read.m_ScaleX ), read.m_RenderX0,
                    read.m_RenderX1 - 1 ) - read.m_RenderX0;
                const auto * source_pixel = line_in + static_cast<std::size_t>( render_column ) * (m_HdrActive ? 8 : 4);
                std::uint8_t eight_bit[4];
                if (m_HdrActive)
                {
                    HalfToBgra( source_pixel, eight_bit );
                    source_pixel = eight_bit;
                }
                auto * destination = line_out + static_cast<std::size_t>( column - read.m_X0 ) * pixel;

                if (pixel == 2)
                {
                    ToRgb565( source_pixel, 0, destination, 0, 1, 1 );
                }
                else
                {
                    std::memcpy( destination, source_pixel, 4 );
                }
            }
        }

        m_Context->Unmap( m_Probes[source].Get(), 0 );
        return true;
    }

    void Driver::ResetProbes()
    {
        for (ComPtr<ID3D11Texture2D> & probe : m_Probes)
        {
            probe.Reset();
        }

        m_ProbeReads = {};
        m_ProbeNext = 0;
    }

    int Driver::WriteRect(
        int x,
        int y,
        int width,
        int height,
        const void * in
    )
    {
        Trace( "writerect %d %d %d %d", x, y, width, height );

        if (!m_Frame || in == nullptr || width <= 0 || height <= 0)
        {
            return 0;
        }

        Flush();
        EndParticleLayer();

        if (m_Locked)
        {
            UnlockWindow( nullptr );
        }

        if (x < 0 || y < 0 || x + width > m_Width || y + height > m_Height)
        {
            return 0;
        }

        std::vector<std::uint8_t> converted;

        if (m_FrameBits == 16)
        {
            converted.resize( static_cast<std::size_t>(width) * static_cast<std::size_t>(height) * 4 );
            FromRgb565( static_cast<const std::uint8_t *>(in), static_cast<std::uint32_t>(width) * 2, converted.data(), static_cast<std::uint32_t>(width) * 4,
                width, height );
            in = converted.data();
        }

        D3D11_BOX box = { static_cast<UINT>(x), static_cast<UINT>(y), 0, static_cast<UINT>(x + width), static_cast<UINT>(y + height), 1 };

        if (IsDirect())
        {
            GpuContext()->UpdateSubresource( m_Frame.Get(), 0, &box, in, static_cast<UINT>(width) * 4, 0 );
            return 1;
        }

        GpuContext()->UpdateSubresource( m_Upload.Get(), 0, &box, in, static_cast<UINT>(width) * 4, 0 );

        const float destination[4] = { static_cast<float>(x) * m_ScaleX, static_cast<float>(y) * m_ScaleY, static_cast<float>(width) * m_ScaleX,
            static_cast<float>(height) * m_ScaleY };
        const float source[4] = { static_cast<float>(x) / static_cast<float>(m_Width), static_cast<float>(y) / static_cast<float>(m_Height),
            static_cast<float>(width) / static_cast<float>(m_Width), static_cast<float>(height) / static_cast<float>(m_Height) };

        const bool front = IsFrontSelected();
        Blit( m_UploadView.Get(), front ? m_FrontTarget.Get() : m_FrameView.Get(), m_RenderWidth, m_RenderHeight, destination, source, 1.0f,
            m_PresentSampler.Get() );

        if (front)
        {
            PresentFront();
        }

        return 1;
    }
}
