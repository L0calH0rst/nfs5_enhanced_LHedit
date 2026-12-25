// driver_sundisc.cpp – The sun in the sky ('[SunShadows] VisibleSun'): a disc with a glow exactly where the shadows of
// driver_sunshadow.cpp come from. Most tracks of the game have no sun in their sky, and where there is one it stands somewhere
// else than the light of the track says; that one is turned to the same place.
// Part of the Driver class (driver.h); shared helpers are in driver_internal.h.

#include "driver_internal.h"

#include "shaders_sundisc.h"

namespace dx11z
{
    namespace
    {
        constexpr std::uintptr_t GAME_SUN = 0x00627E5C; // sun of the sky, see ReadSunDirection
        constexpr float GLOW_REACH = 0.42f; // radians, 24 degrees

        // 'SunDiscConstants' in shaders::SUN_DISC.
        struct SunDiscConstants
        {
            float m_Viewport[4];
            float m_ViewOfClip[16];
            float m_Scale[4];
            float m_World[12];
            float m_Sun[4];
            float m_Colour[4];
        };

        bool GuardedWrite( std::uintptr_t address, const float * values, std::size_t count )
        {
            __try
            {
                std::memcpy( reinterpret_cast<void *>(address), values, count * sizeof( float ) );
                return true;
            }
            __except (EXCEPTION_EXECUTE_HANDLER)
            {
                return false;
            }
        }
    }

    void Driver::CreateSunDisc( const std::function<bool( const char *, std::size_t, const char *, const char *, ComPtr<ID3DBlob> & )> & compile )
    {
        ComPtr<ID3DBlob> vs, ps;
        if (!compile( shaders::SUN_DISC, sizeof( shaders::SUN_DISC ) - 1, "DiscVS", "vs_4_0", vs ) ||
            !compile( shaders::SUN_DISC, sizeof( shaders::SUN_DISC ) - 1, "DiscPS", "ps_4_0", ps ))
            return;
        SunDisc & disc = m_SunDisc;
        m_Device->CreateVertexShader( vs->GetBufferPointer(), vs->GetBufferSize(), nullptr, disc.m_Vs.Put() );
        m_Device->CreatePixelShader( ps->GetBufferPointer(), ps->GetBufferSize(), nullptr, disc.m_Ps.Put() );
        D3D11_BUFFER_DESC buffer = {};
        buffer.ByteWidth = sizeof( SunDiscConstants );
        buffer.Usage = D3D11_USAGE_DYNAMIC;
        buffer.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
        buffer.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
        m_Device->CreateBuffer( &buffer, nullptr, disc.m_Constants.Put() );
        // Premultiplied over the sky; the alpha of the frame stays.
        D3D11_BLEND_DESC blend = {};
        auto & target = blend.RenderTarget[0];
        target.BlendEnable = TRUE;
        target.SrcBlend = D3D11_BLEND_ONE;
        target.DestBlend = D3D11_BLEND_INV_SRC_ALPHA;
        target.BlendOp = target.BlendOpAlpha = D3D11_BLEND_OP_ADD;
        target.SrcBlendAlpha = D3D11_BLEND_ZERO;
        target.DestBlendAlpha = D3D11_BLEND_ONE;
        target.RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL;
        m_Device->CreateBlendState( &blend, disc.m_Blend.Put() );
        // Only the sky is drawn before: no depth test, depth and stencil untouched.
        D3D11_DEPTH_STENCIL_DESC depth = {};
        depth.DepthFunc = D3D11_COMPARISON_ALWAYS;
        m_Device->CreateDepthStencilState( &depth, disc.m_Depth.Put() );
        D3D11_RASTERIZER_DESC raster = {};
        raster.FillMode = D3D11_FILL_SOLID;
        raster.CullMode = D3D11_CULL_NONE;
        raster.ScissorEnable = TRUE;
        m_Device->CreateRasterizerState( &raster, disc.m_Raster.Put() );
    }

    // The sun some tracks have in their sky already: turned to the sun of the shadows, and back when that one is off.
    void Driver::TurnGameSun( const float * direction )
    {
        SunDisc & disc = m_SunDisc;
        std::uint32_t sun = 0;
        std::uint8_t present = 0;
        float place[3] = {};
        if (!SafeCopy( reinterpret_cast<const void *>(GAME_SUN), &sun, 4 ) || sun == 0 ||
            !SafeCopy( reinterpret_cast<const void *>(static_cast<std::uintptr_t>(sun) + 0x140), &present, 1 ) || present == 0 ||
            !SafeCopy( reinterpret_cast<const void *>(static_cast<std::uintptr_t>(sun) + 0x11C), place, sizeof( place ) ))
            return;
        const bool same = std::memcmp( place, disc.m_Turned, sizeof( place ) ) == 0; // still as left here (each race makes a new sun)
        if (!same)
            std::memcpy( disc.m_GamePlace, place, sizeof( place ) );
        float wanted[3] = {};
        std::memcpy( wanted, disc.m_GamePlace, sizeof( wanted ) );
        if (direction != nullptr)
        {
            const float length = std::sqrt( wanted[0] * wanted[0] + wanted[1] * wanted[1] + wanted[2] * wanted[2] );
            if (!(length > 1e-3f))
                return;
            for (int i = 0; i < 3; ++i)
                wanted[i] = direction[i] * length;
        }
        if (std::memcmp( place, wanted, sizeof( place ) ) == 0 || !GuardedWrite( static_cast<std::uintptr_t>(sun) + 0x11C, wanted, 3 ))
            return;
        std::memcpy( disc.m_Turned, wanted, sizeof( wanted ) );
        Log( "Visible sun: sun of the game from %.0f %.0f %.0f to %.0f %.0f %.0f", place[0], place[1], place[2], wanted[0], wanted[1], wanted[2] );
    }

    // At the start of the first queue run of a view, as the clouds and below them: the sky is drawn, the world not yet, so the
    // world covers the sun. The main view and the rear view mirror once per frame each.
    void Driver::DrawSunDisc( bool main_view )
    {
        SunDisc & disc = m_SunDisc;
        if (disc.m_Flip != m_FlipCount)
        {
            disc.m_Flip = m_FlipCount;
            disc.m_Done = 0;
        }
        const unsigned bit = main_view ? 1u : 2u;
        if ((disc.m_Done & bit) != 0 || (!main_view && !(m_Clip.left > 0 || m_Clip.top > 0 || m_Clip.right < m_Width || m_Clip.bottom < m_Height)))
            return;
        disc.m_Done |= bit;

        float sun[3] = {}, colour[3] = {};
        const float strength = m_ConfigVisibleSun > 0.0f && SunOfTrack( sun, colour ) ? m_ConfigVisibleSun * SunWeather() : 0.0f;
        if (main_view && (strength > 0.0f || m_ConfigVisibleSun <= 0.0f))
            TurnGameSun( strength > 0.0f ? sun : nullptr );
        if (strength <= 0.0f || !disc.m_Vs || !disc.m_Ps || !disc.m_Constants || !disc.m_Blend || !disc.m_Depth || !disc.m_Raster || !m_FrameView ||
            !m_DepthView || !m_ReflWorldFresh)
            return;
        SunDiscConstants constants = {};
        float clip_of_view[16] = {};
        if (!ReadCamera( clip_of_view, constants.m_ViewOfClip, constants.m_Viewport ))
            return;

        // World -> view (right, up, -forward) -> pixel of the game: only the part of the screen around the sun is drawn.
        const float * rows = m_ReflWorldRows;
        float view[3] = {}, clip[3] = {};
        for (int i = 0; i < 3; ++i)
            view[i] = (rows[i * 3] * sun[0] + rows[i * 3 + 1] * sun[1] + rows[i * 3 + 2] * sun[2]) * (i == 2 ? -1.0f : 1.0f);
        for (int c = 0; c < 3; ++c)
            clip[c] = view[0] * clip_of_view[c] + view[1] * clip_of_view[4 + c] + view[2] * clip_of_view[8 + c];
        if (-view[2] < -0.35f)
            return; // behind the camera
        D3D11_RECT scissor = ScaledClip();
        if (clip[2] > 0.5f)
        {
            // The tangent of the reach, wider towards the edge of the screen.
            const float reach = 0.5f / (clip[2] * clip[2]);
            const float x = clip[0] / clip[2] * constants.m_Viewport[0] + constants.m_Viewport[2];
            const float y = clip[1] / clip[2] * constants.m_Viewport[1] + constants.m_Viewport[3];
            const float rx = std::abs( constants.m_Viewport[0] * clip_of_view[0] ) * reach, ry = std::abs( constants.m_Viewport[1] * clip_of_view[5] ) * reach;
            scissor.left = std::max( scissor.left, static_cast<LONG>(std::floor( (x - rx) * m_ScaleX )) );
            scissor.right = std::min( scissor.right, static_cast<LONG>(std::ceil( (x + rx) * m_ScaleX )) );
            scissor.top = std::max( scissor.top, static_cast<LONG>(std::floor( (y - ry) * m_ScaleY )) );
            scissor.bottom = std::min( scissor.bottom, static_cast<LONG>(std::ceil( (y + ry) * m_ScaleY )) );
        }
        if (scissor.left >= scissor.right || scissor.top >= scissor.bottom)
            return;

        FrameLog::Scope frame_section( m_FrameLog, kFrameSun );
        constants.m_Scale[0] = 1.0f / std::max( m_ScaleX, 1e-3f );
        constants.m_Scale[1] = 1.0f / std::max( m_ScaleY, 1e-3f );
        constants.m_Scale[2] = m_ConfigVisibleSunSize * 0.01745329f;
        constants.m_Scale[3] = GLOW_REACH;
        for (int i = 0; i < 3; ++i)
        {
            constants.m_World[i * 4] = rows[i];
            constants.m_World[i * 4 + 1] = rows[3 + i];
            constants.m_World[i * 4 + 2] = -rows[6 + i];
            constants.m_Sun[i] = sun[i];
            constants.m_Colour[i] = colour[i];
        }
        constants.m_Sun[3] = strength;
        D3D11_MAPPED_SUBRESOURCE mapped = {};
        if (FAILED( m_Context->Map( disc.m_Constants.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped ) ))
            return;
        std::memcpy( mapped.pData, &constants, sizeof( constants ) );
        m_Context->Unmap( disc.m_Constants.Get(), 0 );

        // '[Dx11] SkyEdgeFill' first, as in DrawClouds: it would smear the sun over the sky above the dome.
        if (m_SkyEdgeState == 2)
        {
            SkyEdgeFill();
            m_SkyEdgeState = 3;
        }

        const D3D11_VIEWPORT viewport = { 0, 0, static_cast<float>(m_RenderWidth), static_cast<float>(m_RenderHeight), 0, 1 };
        m_Context->RSSetViewports( 1, &viewport );
        m_Context->RSSetScissorRects( 1, &scissor );
        ID3D11RenderTargetView * target = m_FrameView.Get();
        m_Context->OMSetRenderTargets( 1, &target, m_DepthView.Get() );
        const float factor[4] = {};
        m_Context->OMSetBlendState( disc.m_Blend.Get(), factor, 0xFFFFFFFF );
        m_Context->OMSetDepthStencilState( disc.m_Depth.Get(), 0 );
        m_Context->RSSetState( disc.m_Raster.Get() );
        m_Context->IASetInputLayout( nullptr );
        m_Context->IASetPrimitiveTopology( D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST );
        m_Context->VSSetShader( disc.m_Vs.Get(), nullptr, 0 );
        m_Context->PSSetShader( disc.m_Ps.Get(), nullptr, 0 );
        ID3D11Buffer * buffer = disc.m_Constants.Get();
        m_Context->PSSetConstantBuffers( 0, 1, &buffer );
        GpuContext()->Draw( 3, 0 );

        // The game's pipeline back (as DrawClouds).
        m_Context->IASetInputLayout( m_SceneLayout.Get() );
        UINT stride = sizeof( TlVertex );
        UINT offset = 0;
        ID3D11Buffer * vertices = m_VertexBuffer.Get();
        m_Context->IASetVertexBuffers( 0, 1, &vertices, &stride, &offset );
        m_Context->IASetIndexBuffer( m_IndexBuffer.Get(), DXGI_FORMAT_R16_UINT, 0 );
        InvalidatePipeline();

        if (main_view && !disc.m_Logged)
        {
            disc.m_Logged = true;
            Log( "Visible sun: first drawn, direction %.2f %.2f %.2f (%.0f degrees high), strength %.2f, part of the screen %ld %ld %ld %ld", sun[0], sun[1], sun[2],
                std::asin( std::clamp( sun[1], -1.0f, 1.0f ) ) * 57.2957795f, strength, scissor.left, scissor.top, scissor.right, scissor.bottom );
        }
    }
}
