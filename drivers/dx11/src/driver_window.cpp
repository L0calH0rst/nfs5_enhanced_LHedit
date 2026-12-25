// driver_window.cpp – The game window, swap chain, render size and video modes.
// Part of the Driver class (driver.h); shared helpers are in driver_internal.h.

#include "driver_internal.h"

namespace dx11z
{
    void Driver::FitWindow()
    {
        if (m_Window == nullptr && m_Callbacks[1] != 0)
            m_Window = reinterpret_cast<HWND( * )()>(m_Callbacks[1])();

        if (m_Window == nullptr)
            return;

        SubclassWindow();

        MONITORINFO info = {};
        info.cbSize = sizeof( info );
        ::GetMonitorInfoA( ::MonitorFromWindow( m_Window, MONITOR_DEFAULTTOPRIMARY ), &info );

        const RECT & area = info.rcMonitor;
        const RECT & work = info.rcWork;

        using GetDpiFn = UINT( WINAPI * )(HWND);
        const auto get_dpi = reinterpret_cast<GetDpiFn>(reinterpret_cast<void *>(::GetProcAddress( ::GetModuleHandleA( "user32.dll" ), "GetDpiForWindow" )));

        Log( "Monitor %ldx%ld, window DPI %u, mode %d", area.right - area.left, area.bottom - area.top, get_dpi != nullptr ? get_dpi( m_Window ) : 0u,
            m_ConfigWindowMode );

        if (m_ConfigWindowMode == WINDOW_WINDOWED)
        {
            // Placed once, later mode changes keep the size and position the player chose.
            if (m_WindowPlaced)
            {
                RECT client = {};
                ::GetClientRect( m_Window, &client );

                m_BackBufferWidth = client.right - client.left;
                m_BackBufferHeight = client.bottom - client.top;
                return;
            }

            m_WindowPlaced = true;

            const int work_width = work.right - work.left;
            const int work_height = work.bottom - work.top;
            int width = m_ConfigWindowWidth;
            int height = m_ConfigWindowHeight;

            if (width <= 0 || height <= 0)
            {
                // Three quarters of the work area with the monitor aspect ratio.
                width = work_width * 3 / 4;
                height = width * (area.bottom - area.top) / std::max<LONG>( area.right - area.left, 1 );

                if (height > work_height * 3 / 4)
                {
                    height = work_height * 3 / 4;
                    width = height * (area.right - area.left) / std::max<LONG>( area.bottom - area.top, 1 );
                }
            }

            const DWORD style = WS_OVERLAPPEDWINDOW | WS_VISIBLE;
            const DWORD ex_style = static_cast<DWORD>(::GetWindowLongPtrA( m_Window, GWL_EXSTYLE )) & ~static_cast<DWORD>(WS_EX_TOPMOST);
            RECT rect = { 0, 0, width, height };
            ::AdjustWindowRectEx( &rect, style, FALSE, ex_style );
            const int outer_width = rect.right - rect.left;
            const int outer_height = rect.bottom - rect.top;
            const int x = work.left + std::max( (work_width - outer_width) / 2, 0 );
            const int y = work.top + std::max( (work_height - outer_height) / 2, 0 );

            ::SetWindowLongPtrA( m_Window, GWL_STYLE, static_cast<LONG_PTR>(style) );
            ::SetWindowLongPtrA( m_Window, GWL_EXSTYLE, static_cast<LONG_PTR>(ex_style) );
            ::SetWindowPos( m_Window, HWND_NOTOPMOST, x, y, outer_width, outer_height, SWP_FRAMECHANGED | SWP_SHOWWINDOW | SWP_ASYNCWINDOWPOS );

            m_BackBufferWidth = width;
            m_BackBufferHeight = height;
            return;
        }

        // Borderless and exclusive fullscreen cover the whole monitor, the frame is scaled into it.
        ::SetWindowLongPtrA( m_Window, GWL_STYLE, WS_POPUP | WS_VISIBLE );
        ::SetWindowPos( m_Window, HWND_TOP, area.left, area.top, area.right - area.left, area.bottom - area.top,
            SWP_FRAMECHANGED | SWP_NOACTIVATE | SWP_SHOWWINDOW | SWP_ASYNCWINDOWPOS );
        m_BackBufferWidth = area.right - area.left;
        m_BackBufferHeight = area.bottom - area.top;
    }

    void Driver::SubclassWindow()
    {
        if (m_Window == nullptr || m_SubclassedWindow == m_Window)
            return;

        RestoreWindowProc();
        PatchFocusImports();
        m_OriginalWndProc = reinterpret_cast<WNDPROC>(::SetWindowLongPtrA( m_Window, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(&WindowProc) ));
        m_SubclassedWindow = m_OriginalWndProc != nullptr ? m_Window : nullptr;
    }

    void Driver::PatchFocusImports()
    {
        if (m_FocusPatched)
            return;

        m_FocusPatched = true;

        const HMODULE game = ::GetModuleHandleA( nullptr );
        g_SetForegroundWindow = reinterpret_cast<SetForegroundWindowFn>(
            PatchImport( game, "USER32.dll", "SetForegroundWindow", reinterpret_cast<void *>(&SetForegroundWindowFilter) ));
        g_SetActiveWindow = reinterpret_cast<SetActiveWindowFn>(
            PatchImport( game, "USER32.dll", "SetActiveWindow", reinterpret_cast<void *>(&SetActiveWindowFilter) ));

        Log( "Focus imports patched %d %d", g_SetForegroundWindow != nullptr ? 1 : 0, g_SetActiveWindow != nullptr ? 1 : 0 );
    }

    BOOL WINAPI Driver::SetForegroundWindowFilter(
        HWND window
    )
    {
        Driver & self = GetInstance();

        if (self.m_Inactive && window == self.m_Window)
        {
            self.Trace( "'SetForegroundWindow' from the game ignored" );
            return TRUE;
        }

        return g_SetForegroundWindow != nullptr ? g_SetForegroundWindow( window ) : ::SetForegroundWindow( window );
    }

    HWND WINAPI Driver::SetActiveWindowFilter(
        HWND window
    )
    {
        Driver & self = GetInstance();

        if (self.m_Inactive && window == self.m_Window)
        {
            self.Trace( "'SetActiveWindow' from the game ignored" );
            return nullptr;
        }

        return g_SetActiveWindow != nullptr ? g_SetActiveWindow( window ) : ::SetActiveWindow( window );
    }

    void Driver::RestoreWindowProc()
    {
        if (m_SubclassedWindow != nullptr && m_OriginalWndProc != nullptr && ::IsWindow( m_SubclassedWindow ))
        {
            ::SetWindowLongPtrA( m_SubclassedWindow, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(m_OriginalWndProc) );
        }

        m_SubclassedWindow = nullptr;
        m_OriginalWndProc = nullptr;
    }

    LRESULT CALLBACK Driver::WindowProc(
        HWND window,
        UINT message,
        WPARAM wparam,
        LPARAM lparam
    )
    {
        Driver & self = GetInstance();

        const WNDPROC original = self.m_OriginalWndProc;
        const LRESULT result = original != nullptr ? ::CallWindowProcA( original, window, message, wparam, lparam )
            : ::DefWindowProcA( window, message, wparam, lparam );

        if (message == WM_ACTIVATEAPP)
        {
            self.Trace( "WM_ACTIVATEAPP %u iconic %d", static_cast<unsigned>(wparam), ::IsIconic( window ) ? 1 : 0 );
            self.m_Inactive = wparam == FALSE;

            if (wparam != FALSE)
            {
                self.m_ReenterFullscreen = self.m_ConfigWindowMode == WINDOW_FULLSCREEN;
            }

            // The full screen modes behave like the exclusive mode of the original driver on
            // alt tab, the window gets out of the way and comes back when activated again.
            if (self.m_ConfigMinimize && self.m_ConfigWindowMode != WINDOW_WINDOWED)
            {
                if (wparam == FALSE)
                {
                    ::ShowWindow( window, SW_SHOWMINNOACTIVE );
                }
                else if (::IsIconic( window ))
                {
                    ::ShowWindow( window, SW_RESTORE );
                }
            }
        }

        return result;
    }

    void Driver::EnterFullscreen()
    {
        if (!m_SwapChain || m_ConfigWindowMode != WINDOW_FULLSCREEN)
            return;

        BOOL fullscreen = FALSE;
        m_SwapChain->GetFullscreenState( &fullscreen, nullptr );

        if (fullscreen)
            return;

        // The output the window is on, at its current desktop mode.
        ComPtr<IDXGIOutput> output;
        m_SwapChain->GetContainingOutput( output.Put() );
        DXGI_OUTPUT_DESC output_desc = {};

        if (output)
        {
            output->GetDesc( &output_desc );
        }

        const int width = output ? output_desc.DesktopCoordinates.right - output_desc.DesktopCoordinates.left : m_BackBufferWidth;
        const int height = output ? output_desc.DesktopCoordinates.bottom - output_desc.DesktopCoordinates.top : m_BackBufferHeight;

        DXGI_MODE_DESC mode = {};
        mode.Width = static_cast<UINT>(width);
        mode.Height = static_cast<UINT>(height);
        mode.Format = m_SwapFormat;

        const HRESULT hr = m_SwapChain->SetFullscreenState( TRUE, output.Get() );

        if (FAILED( hr ))
        {
            // Not possible while another program is active, tried again on a later page flip.
            Trace( "SetFullscreenState failed %08lX", static_cast<unsigned long>(hr) );
            m_ReenterFullscreen = true;
            return;
        }
        m_SwapChain->ResizeTarget( &mode );
        m_BackBufferWidth = width;
        m_BackBufferHeight = height;
        CreateSwapChain();

        Log( "Exclusive fullscreen %dx%d, back buffer view %d", width, height, m_BackBufferView ? 1 : 0 );
    }

    bool Driver::CreateSwapChain()
    {
        if (m_Window == nullptr && m_Callbacks[1] != 0)
        {
            m_Window = reinterpret_cast<HWND( * )()>(m_Callbacks[1])();
        }

        if (m_Window == nullptr)
        {
            Log( "No window for the swap chain" );
            return false;
        }

        if (m_BackBufferWidth <= 0 || m_BackBufferHeight <= 0)
        {
            RECT client = {};
            ::GetClientRect( m_Window, &client );
            m_BackBufferWidth = std::max<LONG>( client.right - client.left, 1 );
            m_BackBufferHeight = std::max<LONG>( client.bottom - client.top, 1 );
        }

        if (m_SwapChain)
        {
            m_BackBufferView.Reset();
            m_Context->OMSetRenderTargets( 0, nullptr, nullptr );
            InvalidatePipeline();
            m_SwapChain->ResizeBuffers( 0, static_cast<UINT>(m_BackBufferWidth), static_cast<UINT>(m_BackBufferHeight), DXGI_FORMAT_UNKNOWN, m_SwapChainFlags );
        }
        else
        {
            ComPtr<IDXGIDevice> dxgi_device;
            ComPtr<IDXGIAdapter> adapter;
            ComPtr<IDXGIFactory2> factory;
            m_Device->QueryInterface( __uuidof(IDXGIDevice), reinterpret_cast<void **>(dxgi_device.Put()) );

            if (dxgi_device)
            {
                dxgi_device->GetAdapter( adapter.Put() );
            }

            if (adapter)
            {
                adapter->GetParent( __uuidof(IDXGIFactory2), reinterpret_cast<void **>(factory.Put()) );
            }

            if (!factory)
            {
                Log( "IDXGIFactory2 not available" );
                return false;
            }

            DXGI_SWAP_CHAIN_DESC1 desc = {};
            desc.Width = static_cast<UINT>(m_BackBufferWidth);
            desc.Height = static_cast<UINT>(m_BackBufferHeight);
            desc.Format = m_SwapFormat;
            desc.SampleDesc.Count = 1;
            desc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
            desc.BufferCount = 2;
            desc.Scaling = DXGI_SCALING_STRETCH;
            desc.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
            desc.AlphaMode = DXGI_ALPHA_MODE_IGNORE;

            // Without vsync the flip model needs tearing support to show frames at once.
            m_AllowTearing = false;

            if (!m_ConfigVsync)
            {
                ComPtr<IDXGIFactory5> factory5;
                factory->QueryInterface( __uuidof(IDXGIFactory5), reinterpret_cast<void **>(factory5.Put()) );
                BOOL tearing = FALSE;

                if (factory5 && SUCCEEDED( factory5->CheckFeatureSupport( DXGI_FEATURE_PRESENT_ALLOW_TEARING, &tearing, sizeof( tearing ) ) ))
                {
                    m_AllowTearing = tearing != FALSE;
                }
            }

            m_SwapChainFlags = m_AllowTearing ? static_cast<UINT>(DXGI_SWAP_CHAIN_FLAG_ALLOW_TEARING) : 0u;
            desc.Flags = m_SwapChainFlags;

            HRESULT hr = factory->CreateSwapChainForHwnd( m_Device.Get(), m_Window, &desc, nullptr, nullptr, m_SwapChain.Put() );
            if (FAILED( hr ))
            {
                // Windows 8.1 and older have no flip discard.
                desc.SwapEffect = DXGI_SWAP_EFFECT_FLIP_SEQUENTIAL;
                hr = factory->CreateSwapChainForHwnd( m_Device.Get(), m_Window, &desc, nullptr, nullptr, m_SwapChain.Put() );
            }
            if (FAILED( hr ))
            {
                Log( "CreateSwapChainForHwnd failed %08lX", static_cast<unsigned long>(hr) );
                return false;
            }

            if (m_HdrActive && !SetHdrColourSpace())
            {
                // The display takes no HDR10 after all: the picture as always.
                m_HdrActive = false;
                m_FrameFormat = m_SwapFormat = desc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
                m_SwapChain.Reset();
                m_Context->ClearState();
                m_Context->Flush();
                InvalidatePipeline();
                if (FAILED( factory->CreateSwapChainForHwnd( m_Device.Get(), m_Window, &desc, nullptr, nullptr, m_SwapChain.Put() ) ))
                    return false;
            }

            factory->MakeWindowAssociation( m_Window, DXGI_MWA_NO_ALT_ENTER );
        }

        ComPtr<ID3D11Texture2D> back_buffer;
        m_SwapChain->GetBuffer( 0, __uuidof(ID3D11Texture2D), reinterpret_cast<void **>(back_buffer.Put()) );
        m_Device->CreateRenderTargetView( back_buffer.Get(), nullptr, m_BackBufferView.Put() );

        Log( "Swap chain %dx%d", m_BackBufferWidth, m_BackBufferHeight );

        return static_cast<bool>(m_BackBufferView);
    }

    bool Driver::CreateFrame(
        int width,
        int height
    )
    {
        ReleaseFrame();

        m_Width = width;
        m_Height = height;

        ComputeRenderSize();

        const DXGI_FORMAT depth_format = m_ReversedZ ? DXGI_FORMAT_D32_FLOAT_S8X24_UINT : DXGI_FORMAT_D24_UNORM_S8_UINT;

        // Highest supported sample count of 16, 8, 4 or 2 up to the configured one, '0' (or '1') is off.
        m_Samples = 1;
        const UINT wanted = static_cast<UINT>(std::clamp( m_ConfigSamples, 1, 16 ));
        for (UINT samples = 16; samples > 1; samples >>= 1)
        {
            if (samples > wanted)
                continue;

            UINT color_levels = 0;
            UINT depth_levels = 0;
            m_Device->CheckMultisampleQualityLevels( m_FrameFormat, samples, &color_levels );
            m_Device->CheckMultisampleQualityLevels( depth_format, samples, &depth_levels );

            if (color_levels > 0 && depth_levels > 0)
            {
                m_Samples = samples;
                break;
            }
        }

        m_Resolve = m_Samples > 1;

        D3D11_TEXTURE2D_DESC desc = {};
        desc.Width = static_cast<UINT>(m_RenderWidth);
        desc.Height = static_cast<UINT>(m_RenderHeight);
        desc.MipLevels = 1;
        desc.ArraySize = 1;
        desc.Format = m_FrameFormat;
        desc.SampleDesc.Count = m_Samples;
        desc.Usage = D3D11_USAGE_DEFAULT;
        desc.BindFlags = D3D11_BIND_RENDER_TARGET | (m_Resolve ? 0u : static_cast<UINT>(D3D11_BIND_SHADER_RESOURCE));

        if (FAILED( m_Device->CreateTexture2D( &desc, nullptr, m_Frame.Put() ) ))
        {
            Log( "Frame %dx%d with %u samples failed", m_RenderWidth, m_RenderHeight, m_Samples );
            return false;
        }

        m_Device->CreateRenderTargetView( m_Frame.Get(), nullptr, m_FrameView.Put() );

        if (m_Resolve)
        {
            desc.SampleDesc.Count = 1;
            desc.BindFlags = D3D11_BIND_SHADER_RESOURCE;
            m_Device->CreateTexture2D( &desc, nullptr, m_Resolved.Put() );
        }
        else
        {
            m_Resolved = m_Frame;
        }

        m_Device->CreateShaderResourceView( m_Resolved.Get(), nullptr, m_ResolvedView.Put() );

        desc.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
        m_Device->CreateTexture2D( &desc, nullptr, m_Front.Put() );
        m_Device->CreateRenderTargetView( m_Front.Get(), nullptr, m_FrontTarget.Put() );
        m_Device->CreateShaderResourceView( m_Front.Get(), nullptr, m_FrontView.Put() );

        // Depth and stencil, a float depth for 'ReversedZ'. Typeless with shader views where the device
        // allows it, so the water reflections read stencil and depth without copying the whole buffer.
        desc.Format = m_ReversedZ ? DXGI_FORMAT_R32G8X24_TYPELESS : DXGI_FORMAT_R24G8_TYPELESS;
        desc.SampleDesc.Count = m_Samples;
        desc.BindFlags = D3D11_BIND_DEPTH_STENCIL | D3D11_BIND_SHADER_RESOURCE;
        {
            const bool multisampled = m_Samples > 1;
            D3D11_DEPTH_STENCIL_VIEW_DESC depth_view = {};
            depth_view.Format = depth_format;
            depth_view.ViewDimension = multisampled ? D3D11_DSV_DIMENSION_TEXTURE2DMS : D3D11_DSV_DIMENSION_TEXTURE2D;
            D3D11_SHADER_RESOURCE_VIEW_DESC stencil_view = {};
            stencil_view.Format = m_ReversedZ ? DXGI_FORMAT_X32_TYPELESS_G8X24_UINT : DXGI_FORMAT_X24_TYPELESS_G8_UINT;
            stencil_view.ViewDimension = multisampled ? D3D11_SRV_DIMENSION_TEXTURE2DMS : D3D11_SRV_DIMENSION_TEXTURE2D;
            stencil_view.Texture2D.MipLevels = multisampled ? 0 : 1;
            D3D11_SHADER_RESOURCE_VIEW_DESC depth_srv = stencil_view;
            depth_srv.Format = m_ReversedZ ? DXGI_FORMAT_R32_FLOAT_X8X24_TYPELESS : DXGI_FORMAT_R24_UNORM_X8_TYPELESS;
            if (FAILED( m_Device->CreateTexture2D( &desc, nullptr, m_Depth.Put() ) ) ||
                FAILED( m_Device->CreateDepthStencilView( m_Depth.Get(), &depth_view, m_DepthView.Put() ) ) ||
                FAILED( m_Device->CreateShaderResourceView( m_Depth.Get(), &stencil_view, m_DepthStencilSrv.Put() ) ) ||
                FAILED( m_Device->CreateShaderResourceView( m_Depth.Get(), &depth_srv, m_DepthSrv.Put() ) ))
            {
                m_DepthStencilSrv.Reset();
                m_DepthSrv.Reset();
                m_DepthView.Reset();
                m_Depth.Reset();
                desc.Format = depth_format;
                desc.BindFlags = D3D11_BIND_DEPTH_STENCIL;
                m_Device->CreateTexture2D( &desc, nullptr, m_Depth.Put() );
                m_Device->CreateDepthStencilView( m_Depth.Get(), nullptr, m_DepthView.Put() );
            }
            Log( "Depth %s, %s", m_ReversedZ ? "32 bit float reversed" : "24 bit", m_DepthSrv ? "readable as texture" : "not readable as texture, the water reflections copy it" );
        }

        // Game sized copies for locks and rectangle copies.
        desc.Width = static_cast<UINT>(width);
        desc.Height = static_cast<UINT>(height);
        desc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
        desc.SampleDesc.Count = 1;
        desc.BindFlags = D3D11_BIND_RENDER_TARGET;

        m_Device->CreateTexture2D( &desc, nullptr, m_GameFrame.Put() );
        m_Device->CreateRenderTargetView( m_GameFrame.Get(), nullptr, m_GameFrameView.Put() );

        desc.BindFlags = D3D11_BIND_SHADER_RESOURCE;
        m_Device->CreateTexture2D( &desc, nullptr, m_Upload.Put() );
        m_Device->CreateShaderResourceView( m_Upload.Get(), nullptr, m_UploadView.Put() );

        desc.Usage = D3D11_USAGE_STAGING;
        desc.BindFlags = 0;
        desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ | D3D11_CPU_ACCESS_WRITE;
        m_Device->CreateTexture2D( &desc, nullptr, m_Staging.Put() );

        m_Clip = { 0, 0, width, height };

        const float black[4] = { 0, 0, 0, 1 };
        GpuContext()->ClearRenderTargetView( m_FrameView.Get(), black );
        GpuContext()->ClearRenderTargetView( m_FrontTarget.Get(), black );
        GpuContext()->ClearDepthStencilView( m_DepthView.Get(), D3D11_CLEAR_DEPTH | D3D11_CLEAR_STENCIL, BufferDepth( 1.0f ), 0 );

        Log( "Frame %dx%d rendered at %dx%d with %u samples", width, height, m_RenderWidth, m_RenderHeight, m_Samples );
        return m_FrameView && m_DepthView && m_ResolvedView && m_FrontView && m_GameFrameView && m_UploadView && m_Staging;
    }

    void Driver::ReleaseFrame()
    {
        if (m_Context)
        {
            m_Context->OMSetRenderTargets( 0, nullptr, nullptr );
            ID3D11ShaderResourceView * none[MAX_STAGES] = {};
            m_Context->PSSetShaderResources( 0, MAX_STAGES, none );
        }

        m_LayerOpen = false; // the particles in it belong to the old frame
        m_Frame.Reset();
        m_FrameView.Reset();
        m_Resolved.Reset();
        m_ResolvedView.Reset();
        m_Front.Reset();
        m_FrontTarget.Reset();
        m_FrontView.Reset();
        m_Depth.Reset();
        m_DepthView.Reset();
        m_DepthStencilSrv.Reset();
        m_DepthSrv.Reset();
        m_GameFrame.Reset();
        m_GameFrameView.Reset();
        m_Upload.Reset();
        m_UploadView.Reset();
        m_Staging.Reset();

        ResetProbes();
        InvalidatePipeline();
    }

    void Driver::ComputeRenderSize()
    {
        int width = m_Width;
        int height = m_Height;

        if (m_ConfigScale > 0)
        {
            width = m_Width * m_ConfigScale;
            height = m_Height * m_ConfigScale;
        }
        else if (m_ConfigScale == 0 && m_BackBufferWidth > 0 && m_BackBufferHeight > 0)
        {
            // The size the frame covers on the display, never below the game resolution.
            const double fit = std::min( static_cast<double>(m_BackBufferWidth) / m_Width, static_cast<double>(m_BackBufferHeight) / m_Height );
            if (fit > 1.0)
            {
                width = static_cast<int>(std::lround( m_Width * fit ));
                height = static_cast<int>(std::lround( m_Height * fit ));
            }
        }

        // D3D11 texture limit.
        const double limit = std::min( 16384.0 / width, 16384.0 / height );
        if (limit < 1.0)
        {
            width = static_cast<int>( width * limit );
            height = static_cast<int>( height * limit );
        }

        m_RenderWidth = std::max( width, m_Width );
        m_RenderHeight = std::max( height, m_Height );
        m_ScaleX = static_cast<float>( m_RenderWidth ) / static_cast<float>( m_Width );
        m_ScaleY = static_cast<float>( m_RenderHeight ) / static_cast<float>( m_Height );
    }

    D3D11_RECT Driver::ScaledClip() const
    {
        D3D11_RECT rect;
        rect.left = static_cast<LONG>(std::lround( static_cast<float>(m_Clip.left) * m_ScaleX ));
        rect.top = static_cast<LONG>(std::lround( static_cast<float>(m_Clip.top) * m_ScaleY ));
        rect.right = static_cast<LONG>(std::lround( static_cast<float>(m_Clip.right) * m_ScaleX ));
        rect.bottom = static_cast<LONG>(std::lround( static_cast<float>(m_Clip.bottom) * m_ScaleY ));
        return rect;
    }

    void Driver::ResolveFrame()
    {
        if (m_Resolve && m_Frame && m_Resolved)
        {
            GpuContext()->ResolveSubresource( m_Resolved.Get(), 0, m_Frame.Get(), 0, m_FrameFormat );
        }
    }

    void Driver::DownsampleFrame(
        bool front
    )
    {
        if (!front)
            ResolveFrame();

        const float destination[4] = { 0, 0, static_cast<float>(m_Width), static_cast<float>(m_Height) };
        const float source[4] = { 0, 0, 1, 1 };

        Blit( front ? m_FrontView.Get() : m_ResolvedView.Get(), m_GameFrameView.Get(), m_Width, m_Height, destination, source, 1.0f,
            m_PresentSampler.Get() );
    }

    void Driver::Blit(
        ID3D11ShaderResourceView * source,
        ID3D11RenderTargetView * target,
        int target_width,
        int target_height,
        const float * destination_rect,
        const float * source_rect,
        float brightness,
        ID3D11SamplerState * sampler,
        ID3D11PixelShader * pixel_shader,
        float shape
    )
    {
        // The blit binds its own targets, shaders and states.
        InvalidatePipeline();

        PresentConstants constants = {};
        std::memcpy( constants.m_Rect, destination_rect, sizeof( constants.m_Rect ) );
        std::memcpy( constants.m_Source, source_rect, sizeof( constants.m_Source ) );

        constants.m_Params[0] = brightness;
        constants.m_Params[1] = static_cast<float>(target_width);
        constants.m_Params[2] = static_cast<float>(target_height);
        constants.m_Params[3] = shape;
        constants.m_Hdr[0] = m_ConfigHdrPaperWhite;
        constants.m_Hdr[1] = HdrPeak();
        constants.m_Hdr[2] = m_ConfigHdrHighlights;

        D3D11_MAPPED_SUBRESOURCE mapped = {};
        if (SUCCEEDED( m_Context->Map( m_PresentConstants.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped ) ))
        {
            std::memcpy( mapped.pData, &constants, sizeof( constants ) );
            m_Context->Unmap( m_PresentConstants.Get(), 0 );
        }

        ID3D11ShaderResourceView * none[MAX_STAGES] = {};
        m_Context->PSSetShaderResources( 0, MAX_STAGES, none );
        m_Context->OMSetRenderTargets( 1, &target, nullptr );
        D3D11_VIEWPORT viewport = { 0, 0, static_cast<float>(target_width), static_cast<float>(target_height), 0, 1 };
        m_Context->RSSetViewports( 1, &viewport );
        m_Context->RSSetState( m_PlainRaster.Get() );

        const float factor[4] = {};
        m_Context->OMSetBlendState( m_OpaqueBlend.Get(), factor, 0xFFFFFFFF );
        m_Context->OMSetDepthStencilState( m_ClearColorOnly.Get(), 0 );
        m_Context->IASetInputLayout( nullptr );
        m_Context->IASetPrimitiveTopology( D3D11_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP );
        m_Context->VSSetShader( m_PresentVs.Get(), nullptr, 0 );
        m_Context->PSSetShader( pixel_shader != nullptr ? pixel_shader : m_PresentPs.Get(), nullptr, 0 );

        ID3D11Buffer * buffer = m_PresentConstants.Get();
        m_Context->VSSetConstantBuffers( 0, 1, &buffer );
        m_Context->PSSetConstantBuffers( 0, 1, &buffer );
        m_Context->PSSetShaderResources( 0, 1, &source );
        m_Context->PSSetSamplers( 0, 1, &sampler );
        GpuContext()->Draw( 4, 0 );
        m_Context->PSSetShaderResources( 0, MAX_STAGES, none );
    }

    void Driver::BuildModeList()
    {
        m_Modes.clear();
        m_Modes.resize( 6 );

        // Entries 1 to 5 are the fixed slots the game expects
        const int fixed[5][2] = { { 640, 480 }, { 800, 600 }, { 1024, 768 }, { 1280, 1024 }, { 1600, 1200 } };

        for (int i = 0; i < 5; ++i)
        {
            ModeRecord & mode = m_Modes[i + 1];
            mode.m_Width = fixed[i][0];
            mode.m_Height = fixed[i][1];
            mode.m_Bpp = 16;
            mode.m_Format = formats::RGB565;
            mode.m_Valid = 1;
            mode.m_Buffers = 3;
            mode.m_Capability = 2;
        }

        auto add = [&] ( int width, int height )
        {
            for (int bpp : { 16, 32 })
            {
                const bool exists = std::any_of( m_Modes.begin() + 1, m_Modes.end(), [&] ( const ModeRecord & mode )
                {
                    return mode.m_Width == width && mode.m_Height == height && mode.m_Bpp == bpp;
                } );

                if (!exists)
                {
                    ModeRecord mode = {};
                    mode.m_Width = width;
                    mode.m_Height = height;
                    mode.m_Bpp = bpp;
                    mode.m_Format = bpp == 32 ? formats::ARGB8888 : formats::RGB565;
                    mode.m_Valid = 1;
                    mode.m_Buffers = 3;
                    mode.m_Capability = 2;
                    m_Modes.push_back( mode );
                }
            }
        };

        // Every mode of the primary display, the frame is rendered at any size anyway.
        DEVMODEA dev = {};
        dev.dmSize = sizeof( dev );

        for (DWORD i = 0; ::EnumDisplaySettingsA( nullptr, i, &dev ) != FALSE; ++i)
        {
            if (dev.dmBitsPerPel >= 16 && dev.dmPelsWidth >= 640 && dev.dmPelsHeight >= 480)
            {
                add( static_cast<int>(dev.dmPelsWidth), static_cast<int>(dev.dmPelsHeight) );
            }
        }

        for (const auto & fixed_mode : fixed)
        {
            add( fixed_mode[0], fixed_mode[1] );
        }

        // The display reports its modes in no particular order and the options list shows them
        // as they come, so everything after the fixed slots is sorted by size and depth.
        std::sort( m_Modes.begin() + 6, m_Modes.end(), [] ( const ModeRecord & left, const ModeRecord & right )
        {
            if (left.m_Width != right.m_Width)
                return left.m_Width < right.m_Width;

            if (left.m_Height != right.m_Height)
                return left.m_Height < right.m_Height;

            return left.m_Bpp < right.m_Bpp;
        } );

        Log( "%d display modes", static_cast<int>(m_Modes.size()) - 1 );
    }

    void Driver::MakeDpiAware()
    {
        // The frame is presented at physical pixels, a DPI virtualized window would be
        // scaled up again by the compositor.
        using SetContextFn = BOOL( WINAPI * )(HANDLE);
        using SetThreadContextFn = HANDLE( WINAPI * )(HANDLE);
        const HMODULE user32 = ::GetModuleHandleA( "user32.dll" );
        const auto set_process = reinterpret_cast<SetContextFn>(reinterpret_cast<void *>(::GetProcAddress( user32, "SetProcessDpiAwarenessContext" )));
        const auto set_thread = reinterpret_cast<SetThreadContextFn>(reinterpret_cast<void *>(::GetProcAddress( user32, "SetThreadDpiAwarenessContext" )));
        const HANDLE per_monitor_v2 = reinterpret_cast<HANDLE>(static_cast<std::intptr_t>(-4));

        if (set_process != nullptr)
        {
            set_process( per_monitor_v2 );
        }

        if (set_thread != nullptr)
        {
            set_thread( per_monitor_v2 );
        }
    }

    int Driver::Is()
    {
        return 0x55;
    }

    int Driver::SelectDisplay(
        int
    )
    {
        return 1;
    }

    int Driver::SetVideoMode(
        int mode,
        int,
        int depth
    )
    {
        if (!CreateDevice())
        {
            return 0;
        }

        if (m_Modes.empty())
        {
            BuildModeList();
        }

        if (mode < 1 || mode >= static_cast<int>( m_Modes.size() ))
        {
            Log( "setvideomode: mode %d out of range", mode );
            return 0;
        }

        const ModeRecord & record = m_Modes[static_cast<std::size_t>( mode )];
        Log( "setvideomode %d: %dx%d depth %d", mode, record.m_Width, record.m_Height, depth );
        // Time of the parts, for the hang after Alt-Tab (doc/re/KEGEL-ALTTAB.md C.4).
        LARGE_INTEGER t0 = {}, t1 = {}, t2 = {}, t3 = {}, t4 = {}, frequency = {};
        ::QueryPerformanceFrequency( &frequency );
        ::QueryPerformanceCounter( &t0 );

        Flush();

        if (m_Locked)
        {
            UnlockWindow( nullptr );
        }

        m_Width = record.m_Width;
        m_Height = record.m_Height;

        // Color depth as dx7z picks it, '1' means 16 bit, '2' means 32 bit, capped by the mode.
        int bits = depth == 1 ? 16 : (depth == 2 ? 32 : depth);
        if (record.m_Bpp < bits)
        {
            bits = 16;
        }

        m_FrameBits = bits >= 24 ? 32 : 16;
        FitWindow();

        if (!CreateSwapChain())
        {
            return 0;
        }

        ::QueryPerformanceCounter( &t1 );
        EnterFullscreen();
        ::QueryPerformanceCounter( &t2 );

        if (!CreateFrame( record.m_Width, record.m_Height ))
        {
            return 0;
        }
        ::QueryPerformanceCounter( &t3 );

        // Defaults as dx7z applies them in 6000A630.
        m_D3D.Reset();
        ResetStateCache();
        SetState( 0x130, 0 );
        SetState( 1, 0 );
        SetState( 2, 1 );
        SetState( 7, 1 );
        SetState( 6, 1 );
        SetState( 10, 2 );
        SetState( 0x24, 0x10 );
        SetState( 0x0B, 1 );
        SetState( 3, 0 );
        SetState( 0x0C, 0 );
        SetState( 5, 1 );
        SetState( 0x14, 0 );
        SetState( 0x15, 0 );
        SetState( 0x0E, 0 );
        SetState( 0x16, 0 );
        SetState( 0x17, 0x3F800000 );
        SetState( 0x0F, 0xFFFFFFFF );
        SetState( 0x38, 0 );
        SetState( 0x0D, 0 );
        SetState( 0x2E, 0x3F800000 );
        SetState( 0x18, 0 );
        SetState( 8, 0 );
        SetState( 0x2A, 0 );
        SetState( 0x29, 0 );
        SetState( 0x10029, 0 );
        SetState( 0x2F, 0 );
        SetState( 0x3B, 0 );
        SetState( 0x43, 0x3F800000 );
        SetState( 0x3C, 1 );
        SetState( 4, depth >= 1 ? 2 : 0 );
        SetState( 0x28, 3 );

        // State '3E' counts mode changes.
        StoreState( 0x3E, static_cast<std::uint32_t>(GetState( 0x3E ) + 1) );

        // State '1D' points to the frame description taken from a lock of the back buffer, the
        // game reads the pixel format from it right after the mode change.
        m_FrameInfo = {};
        Window( 1 );

        if (const LockInfo * lock = LockWindow())
        {
            m_FrameInfo = *lock;
            UnlockWindow( nullptr );
        }

        Window( 0 );

        if (m_FrameInfo.m_Pitch == 0)
        {
            m_FrameInfo.m_Pitch = m_Width * (m_FrameBits / 8);
            m_FrameInfo.m_Format = m_FrameBits == 16 ? formats::RGB565 : formats::ARGB8888;
            m_FrameInfo.m_Width = m_Width;
            m_FrameInfo.m_Height = m_Height;
        }

        m_FrameInfo.m_Bits = nullptr;
        StoreState( 0x1D, static_cast<std::uint32_t>(reinterpret_cast<std::uintptr_t>(&m_FrameInfo)) );

        TextureReset();
        ::QueryPerformanceCounter( &t4 );
        const auto ms = [&frequency] ( const LARGE_INTEGER & a, const LARGE_INTEGER & b )
        {
            return frequency.QuadPart > 0 ? 1000.0 * static_cast<double>(b.QuadPart - a.QuadPart) / static_cast<double>(frequency.QuadPart) : 0.0;
        };
        Log( "setvideomode took %.1f ms: swap chain %.1f, full screen %.1f, frame targets %.1f, states and back buffer read %.1f", ms( t0, t4 ),
            ms( t0, t1 ), ms( t1, t2 ), ms( t2, t3 ), ms( t3, t4 ) );
        return 1;
    }

    int Driver::Restore()
    {
        Log( "THRASH_restore" );
        Flush();

        if (m_Locked)
        {
            UnlockWindow( nullptr );
        }

        TextureReset( false );

        // The game unloads the driver next, everything is released here and not at unload.
        ReleaseAll();
        return 1;
    }
}
