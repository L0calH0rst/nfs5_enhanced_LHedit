// driver_ao.cpp – Screen space ambient occlusion.
// Part of the Driver class (driver.h); shared helpers are in driver_internal.h.

#include "driver_internal.h"

#include "shaders_ao.h"

namespace dx11z
{
    // Ambient occlusion ('[AmbientOcclusion]', shaders::AO): at the end of the main view's render queue, after the world, the
    // cars and the water, before the HUD. Depth sample 0 single sampled (PackStencil); with 'DepthMips' a pyramid of the linear
    // depth from half size on; raw occlusion into a persistent target (with 'ShadingRate' 1 only half the pixels per frame),
    // one filter pass (with 'Temporal' also the reprojected last frame) into one of two alternating targets, the second filter
    // and the factor in the pass over the frame (multiplicative blend over the MSAA samples; the colour for the factor from the
    // resolved copy, CopyFrame). The game's next draw sets its own state again (ApplyPipeline).
    // The three cars nearest to the camera for CalmWheels: 36 floats each (NearCar in shaders_ao.h). Without the last frame, or for
    // a car that was not among them there, no history.
    void Driver::FillAoCars( float * out, bool with_last )
    {
        constexpr float CALM_SECONDS = 0.08f; // the flat sides of a wheel pass 10 (walking pace) to 200 times a second
        constexpr float REACH = 30.0f;
        const std::array<AoCar, 3> last = m_AoCars;
        m_AoCars = {};
        LARGE_INTEGER now = {}, frequency = {};
        ::QueryPerformanceCounter( &now );
        ::QueryPerformanceFrequency( &frequency );
        const float seconds = static_cast<float>(static_cast<double>(now.QuadPart - m_AoCarsTime) / static_cast<double>(frequency.QuadPart));
        m_AoCarsTime = now.QuadPart;
        if (!m_ReflWorldFresh || m_ReflViewport[2] == 0.0f)
            return;

        std::array<std::pair<float, std::uintptr_t>, 3> nearest;
        nearest.fill( { REACH, 0 } );
        for (std::uint32_t i = 0; i < 64; ++i)
        {
            const std::uintptr_t car = RacerCar( i );
            float at[3] = {};
            if (car == 0 || !SafeCopy( reinterpret_cast<const void *>(car + 0x330), at, sizeof( at ) ))
                continue;
            std::pair<float, std::uintptr_t> one( std::hypot( at[0] - m_ReflWorldPosition[0], at[1] - m_ReflWorldPosition[1], at[2] - m_ReflWorldPosition[2] ), car );
            for (auto & place : nearest)
                if (one.first < place.first)
                    std::swap( one, place );
        }

        int filled = 0;
        for (std::size_t i = 0; i < nearest.size() && nearest[i].second != 0; ++i)
        {
            const std::uintptr_t car = nearest[i].second;
            float at[3] = {}, turn[9] = {}; // right, up, forward
            if (!SafeCopy( reinterpret_cast<const void *>(car + 0x330), at, sizeof( at ) ) || !SafeCopy( reinterpret_cast<const void *>(car + 0x364), turn, sizeof( turn ) ))
                continue;
            // Car -> view (right, up, -forward), row vectors.
            AoCar & keep = m_AoCars[i];
            keep.m_Car = car;
            float * m = keep.m_ViewOfCar;
            for (int c = 0; c < 3; ++c)
            {
                const float * axis = m_ReflWorldRows + c * 3;
                const float sign = c == 2 ? -1.0f : 1.0f;
                for (int r = 0; r < 3; ++r)
                    m[r * 4 + c] = sign * (turn[r * 3] * axis[0] + turn[r * 3 + 1] * axis[1] + turn[r * 3 + 2] * axis[2]);
                m[12 + c] = sign * ((at[0] - m_ReflWorldPosition[0]) * axis[0] + (at[1] - m_ReflWorldPosition[1]) * axis[1] + (at[2] - m_ReflWorldPosition[2]) * axis[2]);
            }
            m[15] = 1.0f;

            // Points of the four wheels on the ground, in the space of the car.
            float size[3] = {};
            bool ground = true;
            for (int wheel = 0; wheel < 4; ++wheel)
            {
                float point[3] = {};
                ground = ground && SafeCopy( reinterpret_cast<const void *>(car + 0x7F8 + static_cast<std::uintptr_t>(wheel) * 0xC4), point, sizeof( point ) );
                for (int r = 0; r < 3; ++r)
                {
                    const float local = (point[0] - at[0]) * turn[r * 3] + (point[1] - at[1]) * turn[r * 3 + 1] + (point[2] - at[2]) * turn[r * 3 + 2];
                    size[r] += (r == 1 ? local : std::abs( local )) * 0.25f;
                }
            }
            const auto before = std::find_if( last.begin(), last.end(), [car]( const AoCar & one ) { return one.m_Car == car; } );
            if (!with_last || before == last.end() || !ground || size[0] > 3.0f || size[2] > 6.0f || std::abs( size[1] ) > 3.0f)
                continue;
            float * o = out + filled++ * 36;
            for (int r = 0; r < 3; ++r)
            {
                for (int c = 0; c < 3; ++c)
                    o[r * 4 + c] = m[c * 4 + r];
                o[12 + r] = -(m[12] * m[r * 4] + m[13] * m[r * 4 + 1] + m[14] * m[r * 4 + 2]);
            }
            o[15] = 1.0f;
            for (int r = 0; r < 4; ++r)
                for (int c = 0; c < 4; ++c)
                    for (int k = 0; k < 4; ++k)
                        o[16 + r * 4 + c] += before->m_ViewOfCar[r * 4 + k] * m_AoPrevClipOfView[k * 4 + c];
            std::memcpy( o + 32, size, sizeof( size ) );
            o[35] = std::exp( -std::clamp( seconds, 0.0f, 0.5f ) / CALM_SECONDS );
        }
    }

    void Driver::DrawAmbientOcclusion()
    {
        FrameLog::Scope frame_section( m_FrameLog, kFrameAo );
        if (!m_AoPs || !m_AoFilterPs || !m_AoApplyPs || !m_AoConstants || !m_ReflCompositeVs || !m_ReflCameraValid || !m_FrameView ||
            m_RenderWidth <= 0 || m_RenderHeight <= 0)
            return;

        D3D11_TEXTURE2D_DESC have = {};
        if (m_AoRaw)
            m_AoRaw->GetDesc( &have );
        if (!m_AoRaw || !m_AoHistory || have.Width != static_cast<UINT>(m_RenderWidth) || have.Height != static_cast<UINT>(m_RenderHeight))
        {
            m_AoRawRtv.Reset();
            m_AoRawSrv.Reset();
            m_AoRaw.Reset();
            m_AoTempRtv.Reset();
            m_AoTempSrv.Reset();
            m_AoTemp.Reset();
            m_AoHistoryRtv.Reset();
            m_AoHistorySrv.Reset();
            m_AoHistory.Reset();
            m_AoPrevValid = false;
            D3D11_TEXTURE2D_DESC desc = {};
            desc.Width = static_cast<UINT>(m_RenderWidth);
            desc.Height = static_cast<UINT>(m_RenderHeight);
            desc.MipLevels = 1;
            desc.ArraySize = 1;
            desc.Format = DXGI_FORMAT_R16G16_FLOAT;
            desc.SampleDesc.Count = 1;
            desc.Usage = D3D11_USAGE_DEFAULT;
            desc.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
            const bool made = SUCCEEDED( m_Device->CreateTexture2D( &desc, nullptr, m_AoRaw.Put() ) ) &&
                SUCCEEDED( m_Device->CreateRenderTargetView( m_AoRaw.Get(), nullptr, m_AoRawRtv.Put() ) ) &&
                SUCCEEDED( m_Device->CreateShaderResourceView( m_AoRaw.Get(), nullptr, m_AoRawSrv.Put() ) ) &&
                SUCCEEDED( m_Device->CreateTexture2D( &desc, nullptr, m_AoTemp.Put() ) ) &&
                SUCCEEDED( m_Device->CreateRenderTargetView( m_AoTemp.Get(), nullptr, m_AoTempRtv.Put() ) ) &&
                SUCCEEDED( m_Device->CreateShaderResourceView( m_AoTemp.Get(), nullptr, m_AoTempSrv.Put() ) ) &&
                SUCCEEDED( m_Device->CreateTexture2D( &desc, nullptr, m_AoHistory.Put() ) ) &&
                SUCCEEDED( m_Device->CreateRenderTargetView( m_AoHistory.Get(), nullptr, m_AoHistoryRtv.Put() ) ) &&
                SUCCEEDED( m_Device->CreateShaderResourceView( m_AoHistory.Get(), nullptr, m_AoHistorySrv.Put() ) );
            Log( "Ambient occlusion: targets %dx%d %s", m_RenderWidth, m_RenderHeight, made ? "created" : "FAILED" );
            if (!made)
            {
                m_AoRaw.Reset();
                m_AoTemp.Reset();
                m_AoHistory.Reset();
                return;
            }
            const float open[4] = { 1.0f, 0.0f, 0.0f, 0.0f };
            GpuContext()->ClearRenderTargetView( m_AoRawRtv.Get(), open );
            GpuContext()->ClearRenderTargetView( m_AoTempRtv.Get(), open );
            GpuContext()->ClearRenderTargetView( m_AoHistoryRtv.Get(), open );
        }

        // Pyramid of the linear depth ('DepthMips'): half ... 1/16 of the render size.
        const int half_width = std::max( m_RenderWidth >> 1, 1 );
        const int half_height = std::max( m_RenderHeight >> 1, 1 );
        bool mips = m_ConfigAoDepthMips != 0 && m_AoDepthHalfPs && m_AoDepthMipPs;
        if (mips)
        {
            D3D11_TEXTURE2D_DESC levels = {};
            if (m_AoDepthMips)
                m_AoDepthMips->GetDesc( &levels );
            if (!m_AoDepthMips || levels.Width != static_cast<UINT>(half_width) || levels.Height != static_cast<UINT>(half_height))
            {
                for (int level = 0; level < AO_DEPTH_LEVELS; ++level)
                {
                    m_AoDepthLevelSrv[level].Reset();
                    m_AoDepthLevelRtv[level].Reset();
                }
                m_AoDepthMipsSrv.Reset();
                m_AoDepthMips.Reset();
                D3D11_TEXTURE2D_DESC desc = {};
                desc.Width = static_cast<UINT>(half_width);
                desc.Height = static_cast<UINT>(half_height);
                desc.MipLevels = AO_DEPTH_LEVELS;
                desc.ArraySize = 1;
                desc.Format = DXGI_FORMAT_R32_FLOAT;
                desc.SampleDesc.Count = 1;
                desc.Usage = D3D11_USAGE_DEFAULT;
                desc.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
                bool made = SUCCEEDED( m_Device->CreateTexture2D( &desc, nullptr, m_AoDepthMips.Put() ) ) &&
                    SUCCEEDED( m_Device->CreateShaderResourceView( m_AoDepthMips.Get(), nullptr, m_AoDepthMipsSrv.Put() ) );
                for (int level = 0; made && level < AO_DEPTH_LEVELS; ++level)
                {
                    D3D11_RENDER_TARGET_VIEW_DESC rtv = {};
                    rtv.Format = desc.Format;
                    rtv.ViewDimension = D3D11_RTV_DIMENSION_TEXTURE2D;
                    rtv.Texture2D.MipSlice = static_cast<UINT>(level);
                    D3D11_SHADER_RESOURCE_VIEW_DESC srv = {};
                    srv.Format = desc.Format;
                    srv.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D;
                    srv.Texture2D.MostDetailedMip = static_cast<UINT>(level);
                    srv.Texture2D.MipLevels = 1;
                    made = SUCCEEDED( m_Device->CreateRenderTargetView( m_AoDepthMips.Get(), &rtv, m_AoDepthLevelRtv[level].Put() ) ) &&
                        SUCCEEDED( m_Device->CreateShaderResourceView( m_AoDepthMips.Get(), &srv, m_AoDepthLevelSrv[level].Put() ) );
                }
                Log( "Ambient occlusion: depth pyramid %dx%d, %d levels %s", half_width, half_height, AO_DEPTH_LEVELS, made ? "created" : "FAILED" );
                if (!made)
                {
                    for (int level = 0; level < AO_DEPTH_LEVELS; ++level)
                    {
                        m_AoDepthLevelSrv[level].Reset();
                        m_AoDepthLevelRtv[level].Reset();
                    }
                    m_AoDepthMipsSrv.Reset();
                    m_AoDepthMips.Reset();
                }
            }
            mips = m_AoDepthMips && m_AoDepthMipsSrv;
        }

        // 'HalfRes': target of the raw occlusion at half width and height.
        bool half_res = m_ConfigAoHalfRes != 0 && m_AoUpsamplePs;
        if (half_res)
        {
            D3D11_TEXTURE2D_DESC have_half = {};
            if (m_AoHalf)
                m_AoHalf->GetDesc( &have_half );
            if (!m_AoHalf || have_half.Width != static_cast<UINT>(half_width) || have_half.Height != static_cast<UINT>(half_height))
            {
                m_AoHalfRtv.Reset();
                m_AoHalfSrv.Reset();
                m_AoHalf.Reset();
                D3D11_TEXTURE2D_DESC desc = {};
                desc.Width = static_cast<UINT>(half_width);
                desc.Height = static_cast<UINT>(half_height);
                desc.MipLevels = 1;
                desc.ArraySize = 1;
                desc.Format = DXGI_FORMAT_R16G16_FLOAT;
                desc.SampleDesc.Count = 1;
                desc.Usage = D3D11_USAGE_DEFAULT;
                desc.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
                const bool made = SUCCEEDED( m_Device->CreateTexture2D( &desc, nullptr, m_AoHalf.Put() ) ) &&
                    SUCCEEDED( m_Device->CreateRenderTargetView( m_AoHalf.Get(), nullptr, m_AoHalfRtv.Put() ) ) &&
                    SUCCEEDED( m_Device->CreateShaderResourceView( m_AoHalf.Get(), nullptr, m_AoHalfSrv.Put() ) );
                Log( "Ambient occlusion: half size target %dx%d %s (HalfRes)", half_width, half_height, made ? "created" : "FAILED" );
                if (!made)
                {
                    m_AoHalfRtv.Reset();
                    m_AoHalfSrv.Reset();
                    m_AoHalf.Reset();
                }
            }
            half_res = m_AoHalfRtv && m_AoHalfSrv;
        }

        if (!m_AoMultiply)
        {
            // frame x factor
            D3D11_BLEND_DESC desc = {};
            auto & target = desc.RenderTarget[0];
            target.BlendEnable = TRUE;
            target.SrcBlend = D3D11_BLEND_ZERO;
            target.DestBlend = D3D11_BLEND_SRC_COLOR;
            target.BlendOp = D3D11_BLEND_OP_ADD;
            target.SrcBlendAlpha = D3D11_BLEND_ZERO;
            target.DestBlendAlpha = D3D11_BLEND_ONE;
            target.BlendOpAlpha = D3D11_BLEND_OP_ADD;
            target.RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL;
            m_Device->CreateBlendState( &desc, m_AoMultiply.Put() );
        }
        if (!m_AoRaster)
        {
            D3D11_RASTERIZER_DESC desc = {};
            desc.FillMode = D3D11_FILL_SOLID;
            desc.CullMode = D3D11_CULL_NONE;
            desc.DepthClipEnable = FALSE;
            m_Device->CreateRasterizerState( &desc, m_AoRaster.Put() );
        }

        // Depth of the frame (sample 0, single sampled) and the resolved colour for the factor.
        if (!PackStencil() || !m_ReflMaskDepthSrv || !CopyFrame() || !m_ReflFrameCopyView)
            return;

        // 'Temporal': view of this frame -> clip of the last one, from both world cameras. Only straight after the last AO
        // frame, with the world camera read in both, and not across a camera cut (more than 30 m between the frames).
        const bool temporal = m_ConfigAoTemporal != 0;
        bool reproject = false;
        float prev_clip[16] = {};
        if (temporal && m_AoPrevValid && m_ReflWorldFresh && m_AoPrevFlip + 1 == m_FlipCount)
        {
            const float * rows = m_ReflWorldRows;
            const float * last = m_AoPrevRows;
            const float move[3] = { m_ReflWorldPosition[0] - m_AoPrevPosition[0], m_ReflWorldPosition[1] - m_AoPrevPosition[1],
                m_ReflWorldPosition[2] - m_AoPrevPosition[2] };
            if (move[0] * move[0] + move[1] * move[1] + move[2] * move[2] < 900.0f)
            {
                // A world direction into the last view: dot with its rows, z negated (view = right, up, -forward).
                const auto to_last = [&]( const float world[3], float out[4] ) {
                    out[0] = world[0] * last[0] + world[1] * last[1] + world[2] * last[2];
                    out[1] = world[0] * last[3] + world[1] * last[4] + world[2] * last[5];
                    out[2] = -(world[0] * last[6] + world[1] * last[7] + world[2] * last[8]);
                    out[3] = 0.0f;
                };
                // Rows (row vectors): the images of the view axes x, y, z of this frame (world right, up, -forward), then the move.
                float basis[4][4] = {};
                const float minus_forward[3] = { -rows[6], -rows[7], -rows[8] };
                to_last( rows, basis[0] );
                to_last( rows + 3, basis[1] );
                to_last( minus_forward, basis[2] );
                to_last( move, basis[3] );
                basis[3][3] = 1.0f;
                for (int i = 0; i < 4; ++i)
                    for (int j = 0; j < 4; ++j)
                    {
                        float sum = 0.0f;
                        for (int k = 0; k < 4; ++k)
                            sum += basis[i][k] * m_AoPrevClipOfView[k * 4 + j];
                        prev_clip[i * 4 + j] = sum;
                    }
                reproject = true;
            }
        }
        const bool filter_pass = m_ConfigAoFilter >= 1 || temporal;
        const bool fog = m_ConfigAoFogFade != 0 && m_AoFogMode >= 0;

        // Slices x samples per side: low, medium, high.
        static const int presets[3][2] = { { 2, 4 }, { 2, 10 }, { 4, 14 } };
        m_ConfigAoQuality = std::clamp( m_ConfigAoQuality, 0, 2 );
        D3D11_MAPPED_SUBRESOURCE mapped = {};
        if (FAILED( m_Context->Map( m_AoConstants.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped ) ))
            return;
        {
            float constants[432] = {};
            std::memcpy( constants, m_ReflViewOfClip.data(), sizeof( float ) * 16 );
            std::memcpy( constants + 16, m_ReflViewport.data(), sizeof( float ) * 4 );
            constants[20] = static_cast<float>(m_RenderWidth);
            constants[21] = static_cast<float>(m_RenderHeight);
            constants[22] = m_ReflNear;
            constants[23] = static_cast<float>(++m_AoFrame & 0xFFFF);
            constants[24] = m_ConfigAoRadius;
            constants[25] = m_ConfigAoAmount;
            // 'FadeDistance' D metres -> the same point on the normalised depth d = z / (F - z (F - 1)), z = 1 - n / w:
            // d = (w - n) / (w + (F - 1) n) at w = D.
            if (m_ConfigAoFadeDistance > 0.0f)
            {
                const float n = m_ReflNear > 0.0f ? m_ReflNear : 0.5f;
                const float far_plane = m_ConfigAoFarPlane;
                constants[26] = std::clamp( (m_ConfigAoFadeDistance - n) / (m_ConfigAoFadeDistance + (far_plane - 1.0f) * n), 0.01f, 1.0f );
            }
            else
                constants[26] = m_ConfigAoFade;
            constants[27] = m_ConfigAoFarPlane;
            constants[28] = static_cast<float>(presets[m_ConfigAoQuality][0]);
            constants[29] = static_cast<float>(presets[m_ConfigAoQuality][1]);
            // 'HalfRes' and the checkerboard are not combined: the half size pass computes every one of its pixels.
            constants[30] = half_res ? 0.0f : static_cast<float>(m_ConfigAoShadingRate);
            constants[47] = half_res ? 1.0f : 0.0f;
            constants[31] = static_cast<float>(m_ConfigAoDebug);
            constants[32] = static_cast<float>(m_ConfigAoFilter);
            constants[33] = static_cast<float>(m_ConfigAoGrow);
            constants[34] = temporal ? m_ConfigAoTemporalBlend : 0.0f;
            constants[35] = mips ? static_cast<float>(AO_DEPTH_LEVELS) : 0.0f;
            constants[36] = static_cast<float>(m_ConfigAoMethod);
            constants[37] = m_ConfigAoThickness;
            constants[38] = reproject ? 1.0f : 0.0f;
            constants[39] = std::clamp( m_ConfigAoAngleBias, 0.0f, 30.0f ) * 3.14159265f / 180.0f;
            constants[40] = static_cast<float>(m_ConfigAoMultiBounce);
            constants[41] = std::clamp( m_ConfigAoFill, 0.0f, 1.0f );
            constants[42] = fog ? static_cast<float>(m_AoFogMode) : -1.0f;
            constants[43] = fog ? m_AoFogParams[3] : 0.0f;
            constants[44] = m_AoFogParams[0];
            constants[45] = m_AoFogParams[1];
            constants[46] = m_AoFogParams[2];
            std::memcpy( constants + 48, prev_clip, sizeof( prev_clip ) );
            std::memcpy( constants + 64, m_AoPrevViewport, sizeof( m_AoPrevViewport ) );
            for (int i = 0; i < 256; ++i)
                constants[68 + i] = static_cast<float>(m_AoFogTable[static_cast<std::size_t>(i)]) / 255.0f;
            FillAoCars( constants + 324, filter_pass && !half_res && m_AoPrevValid && m_AoPrevFlip + 1 == m_FlipCount );
            std::memcpy( mapped.pData, constants, sizeof( constants ) );
        }
        m_Context->Unmap( m_AoConstants.Get(), 0 );

        m_Context->RSSetState( m_AoRaster.Get() );
        m_Context->OMSetDepthStencilState( nullptr, 0 );
        m_Context->IASetInputLayout( nullptr );
        m_Context->IASetPrimitiveTopology( D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST );
        m_Context->VSSetShader( m_ReflCompositeVs.Get(), nullptr, 0 );
        ID3D11Buffer * constant_buffer = m_AoConstants.Get();
        m_Context->PSSetConstantBuffers( 0, 1, &constant_buffer );
        m_Context->OMSetBlendState( nullptr, nullptr, 0xFFFFFFFF );
        ID3D11ShaderResourceView * none[8] = {};
        ID3D11ShaderResourceView * depth = m_ReflMaskDepthSrv.Get();

        // 0: the depth pyramid ('DepthMips'), level 0 from the depth, each further one from the level above.
        if (mips)
        {
            for (int level = 0; level < AO_DEPTH_LEVELS; ++level)
            {
                const float width = static_cast<float>(std::max( m_RenderWidth >> (level + 1), 1 ));
                const float height = static_cast<float>(std::max( m_RenderHeight >> (level + 1), 1 ));
                const D3D11_VIEWPORT viewport = { 0, 0, width, height, 0, 1 };
                m_Context->RSSetViewports( 1, &viewport );
                ID3D11RenderTargetView * level_target = m_AoDepthLevelRtv[level].Get();
                m_Context->OMSetRenderTargets( 1, &level_target, nullptr );
                if (level == 0)
                {
                    m_Context->PSSetShaderResources( 0, 1, &depth );
                    m_Context->PSSetShader( m_AoDepthHalfPs.Get(), nullptr, 0 );
                }
                else
                {
                    ID3D11ShaderResourceView * source = m_AoDepthLevelSrv[level - 1].Get();
                    m_Context->PSSetShaderResources( 5, 1, &source );
                    m_Context->PSSetShader( m_AoDepthMipPs.Get(), nullptr, 0 );
                }
                GpuContext()->Draw( 3, 0 );
                m_Context->OMSetRenderTargets( 0, nullptr, nullptr );
                m_Context->PSSetShaderResources( 0, 6, none );
            }
        }

        const D3D11_VIEWPORT full = { 0, 0, static_cast<float>(m_RenderWidth), static_cast<float>(m_RenderHeight), 0, 1 };
        m_Context->RSSetViewports( 1, &full );

        // 1: raw occlusion (persistent: the skipped half of the checkerboard keeps last frame's value).
        ID3D11RenderTargetView * target = half_res ? m_AoHalfRtv.Get() : m_AoRawRtv.Get();
        if (half_res)
        {
            const D3D11_VIEWPORT half = { 0, 0, static_cast<float>(half_width), static_cast<float>(half_height), 0, 1 };
            m_Context->RSSetViewports( 1, &half );
        }
        m_Context->OMSetRenderTargets( 1, &target, nullptr );
        {
            ID3D11ShaderResourceView * views[4] = { depth, nullptr, nullptr, mips ? m_AoDepthMipsSrv.Get() : nullptr };
            m_Context->PSSetShaderResources( 0, 4, views );
        }
        m_Context->PSSetShader( m_AoPs.Get(), nullptr, 0 );
        GpuContext()->Draw( 3, 0 );
        m_Context->OMSetRenderTargets( 0, nullptr, nullptr );
        m_Context->PSSetShaderResources( 0, 6, none );
        // 'HalfRes': back to full size into the raw target, by depth (UpsamplePS); the filters read it as before.
        if (half_res)
        {
            m_Context->RSSetViewports( 1, &full );
            target = m_AoRawRtv.Get();
            m_Context->OMSetRenderTargets( 1, &target, nullptr );
            ID3D11ShaderResourceView * views[2] = { depth, m_AoHalfSrv.Get() };
            m_Context->PSSetShaderResources( 0, 2, views );
            m_Context->PSSetShader( m_AoUpsamplePs.Get(), nullptr, 0 );
            GpuContext()->Draw( 3, 0 );
            m_Context->OMSetRenderTargets( 0, nullptr, nullptr );
            m_Context->PSSetShaderResources( 0, 6, none );
        }

        // 2: first filter pass and the accumulation; its target alternates, the other one holds the last frame.
        ID3D11ShaderResourceView * occlusion = m_AoRawSrv.Get();
        if (filter_pass)
        {
            target = m_AoHistoryFlip ? m_AoHistoryRtv.Get() : m_AoTempRtv.Get();
            ID3D11ShaderResourceView * last = m_AoHistoryFlip ? m_AoTempSrv.Get() : m_AoHistorySrv.Get();
            m_Context->OMSetRenderTargets( 1, &target, nullptr );
            ID3D11ShaderResourceView * views[5] = { depth, occlusion, nullptr, nullptr, last };
            m_Context->PSSetShaderResources( 0, 5, views );
            m_Context->PSSetShader( m_AoFilterPs.Get(), nullptr, 0 );
            GpuContext()->Draw( 3, 0 );
            m_Context->OMSetRenderTargets( 0, nullptr, nullptr );
            m_Context->PSSetShaderResources( 0, 6, none );
            occlusion = m_AoHistoryFlip ? m_AoHistorySrv.Get() : m_AoTempSrv.Get();
            m_AoHistoryFlip = !m_AoHistoryFlip;
        }

        // 3: second filter and the factor over the frame ('Debug' 1: the occlusion itself).
        target = m_FrameView.Get();
        m_Context->OMSetRenderTargets( 1, &target, nullptr );
        const float factor[4] = {};
        m_Context->OMSetBlendState( m_ConfigAoDebug ? nullptr : m_AoMultiply.Get(), factor, 0xFFFFFFFF );
        ID3D11ShaderResourceView * corners = BakedCorners(); // '[BakedLight] Corners': dark in the light of the track already
        ID3D11ShaderResourceView * views[8] = { depth, occlusion, m_ReflFrameCopyView.Get(), nullptr, nullptr, nullptr, corners != nullptr ? m_TrackLight : nullptr, corners };
        m_Context->PSSetShaderResources( 0, 8, views );
        m_Context->PSSetShader( m_AoApplyPs.Get(), nullptr, 0 );
        GpuContext()->Draw( 3, 0 );
        m_Context->PSSetShaderResources( 0, 8, none );

        // The frame and its depth bound again, as after the water composite.
        m_Context->OMSetRenderTargets( 1, &target, m_DepthView.Get() );

        // This frame's camera for the next one.
        m_AoPrevValid = filter_pass && m_ReflWorldFresh;
        m_AoPrevFlip = m_FlipCount;
        if (m_AoPrevValid)
        {
            std::memcpy( m_AoPrevClipOfView, m_ReflClipOfView.data(), sizeof( m_AoPrevClipOfView ) );
            std::memcpy( m_AoPrevViewport, m_ReflViewport.data(), sizeof( m_AoPrevViewport ) );
            std::memcpy( m_AoPrevRows, m_ReflWorldRows, sizeof( m_AoPrevRows ) );
            std::memcpy( m_AoPrevPosition, m_ReflWorldPosition, sizeof( m_AoPrevPosition ) );
        }

        ++m_AoRuns;
        if (m_AoRuns == 1)
            Log( "Ambient occlusion (dx11z 9zd): run %llu, %dx%d, near %.3f, slices %d x %d samples per side, shading rate %d, filter %d, "
                 "method %d, depth mips %d, half res %d, temporal %d (reprojected %d), fog mode %d",
                static_cast<unsigned long long>(m_AoRuns), m_RenderWidth, m_RenderHeight, m_ReflNear, presets[m_ConfigAoQuality][0],
                presets[m_ConfigAoQuality][1], m_ConfigAoShadingRate, m_ConfigAoFilter, m_ConfigAoMethod, mips ? 1 : 0, half_res ? 1 : 0, temporal ? 1 : 0,
                reproject ? 1 : 0, fog ? m_AoFogMode : -1 );
    }
}
