// driver_particlelayer.cpp – Which particles go through the layer of particle_layer.h, and when it goes over the frame.
// lfsp.ini [Particles] FineMix. Order of the game: world and cars, all particle systems, late sky, rain, HUD, then the rear view
// mirror with its own clip rectangle. So the layer is open only while particle systems follow each other.
// [Particles] HalfRes: smoke, dust and spray go into a layer of half the width and height. Small sharp things (sparks, stones,
// flames) would get blurred in it, they are drawn into the frame as without the layer.

#include "driver_internal.h"

#include "particle_layer.h"

#include <algorithm>
#include <cmath>

namespace dx11z
{
    Driver::ParticleLayerPtr::ParticleLayerPtr() = default;
    Driver::ParticleLayerPtr::~ParticleLayerPtr() = default;

    void Driver::CreateParticleLayer( const std::function<bool( const char *, std::size_t, const char *, const char *, ComPtr<ID3DBlob> & )> & compile )
    {
        m_ParticleLayer.m_Layer = std::make_unique<ParticleLayer>();
        if (!m_ParticleLayer.m_Layer->Create( m_Device.Get(), compile, m_ReversedZ ))
        {
            m_ParticleLayer.m_Layer.reset();
            Log( "Particle layer (FineMix): shaders or states FAILED, particles are mixed in the frame" );
        }
    }

    void Driver::ReleaseParticleLayer()
    {
        m_LayerOpen = false;
        m_ParticleLayer.m_Layer.reset();
    }

    // Whether the draw uses nothing the SPRITE_PASS of shaders_scene.h leaves out. Keep both the same.
    bool Driver::OnlySprite( const DrawConstants & constants )
    {
        return constants.m_Wet[0] == 0.0f && constants.m_Wet[2] <= 0.5f && constants.m_AlphaRef[1] <= 0.0f && constants.m_AlphaRef[3] <= 0.0f &&
            constants.m_Debug[0] <= 0.0f && constants.m_Debug[1] == 0.0f && constants.m_Debug[3] <= 0.0f && constants.m_HeadHigh[3] == 0.0f &&
            constants.m_Rear[1] <= 0 && constants.m_Test[0] <= 0.0f && constants.m_Weather[0] <= 0.0f && constants.m_Weather[3] <= 0.5f;
    }

    bool Driver::ParticleLayerBatch()
    {
        const auto & render = m_D3D.m_Render;
        const std::uint32_t source = render[rs::SRCBLEND];
        const std::uint32_t destination = render[rs::DESTBLEND];
        // Normal blending or light on top; tested against the depth, not written to it. Everything else is drawn as before.
        const bool over = source == 12 || (source == 5 && destination == 6);
        const bool adds = (source == 5 || source == 2) && destination == 2;
        ParticleLayer * layer = m_ParticleLayer.m_Layer.get();
        const D3D11_RECT view = ScaledClip();
        const bool fits = m_ParticleDraw && m_ConfigFineMix != 0 && layer != nullptr && m_BatchPrimitive == Primitive::TRIANGLES &&
            render[rs::ALPHABLENDENABLE] != 0 && (over || adds) && render[rs::ZENABLE] != 0 && render[rs::ZWRITEENABLE] == 0 &&
            render[rs::STENCILENABLE] == 0 && m_PartShare >= 1.0f && view.right > view.left && view.bottom > view.top && (m_ConfigHalfRes == 0 || m_ParticleSoft);
        if (!fits || (m_LayerOpen && !::EqualRect( &m_LayerView, &view )))
            EndParticleLayer();
        if (!fits)
            return false;

        if (!m_LayerOpen)
        {
            if (!EnsureSoftDepth())
                return false;
            const bool made = layer->Begin( m_Device.Get(), GpuContext(), static_cast<UINT>(m_RenderWidth), static_cast<UINT>(m_RenderHeight),
                m_ReflMaskDepthSrv.Get(), view, m_FrameFormat == DXGI_FORMAT_R16G16B16A16_FLOAT, m_ConfigHalfRes != 0 );
            m_Context.Forget();
            InvalidatePipeline();
            if (!made)
            {
                Log( "Particle layer (FineMix): %d x %d FAILED, particles are mixed in the frame", m_RenderWidth, m_RenderHeight );
                ReleaseParticleLayer();
                return false;
            }
            m_LayerOpen = true;
            m_LayerView = view;
            m_LayerArea = { view.right, view.bottom, view.left, view.top };
            if (++m_LayerCount == 1)
                Log( "Particle layer (FineMix): on, %d x %d%s, %s", m_RenderWidth, m_RenderHeight, layer->Half() ? ", smoke at half of it" : "",
                    m_FrameFormat == DXGI_FORMAT_R16G16B16A16_FLOAT ? "16 bit float (HDR)" : "16 bit" );
        }

        // The rectangle around all particles, one pixel wider; at half size as far as one texel of the layer reaches.
        const float wider = layer->Half() ? 3.0f : 1.0f;
        float box[4] = { static_cast<float>(view.right), static_cast<float>(view.bottom), static_cast<float>(view.left), static_cast<float>(view.top) };
        bool whole = false;
        for (const TlVertex & v : m_BatchVertices)
        {
            whole = whole || !(v.m_Rhw > 0.0f) || !std::isfinite( v.m_X ) || !std::isfinite( v.m_Y );
            box[0] = std::min( box[0], v.m_X * m_ScaleX );
            box[1] = std::min( box[1], v.m_Y * m_ScaleY );
            box[2] = std::max( box[2], v.m_X * m_ScaleX );
            box[3] = std::max( box[3], v.m_Y * m_ScaleY );
        }
        if (whole)
            m_LayerArea = view;
        else
        {
            const auto inside = []( float value, LONG low, LONG high ) { return static_cast<LONG>(std::clamp( value, static_cast<float>(low), static_cast<float>(high) )); };
            m_LayerArea.left = std::min( m_LayerArea.left, inside( std::floor( box[0] ) - wider, view.left, view.right ) );
            m_LayerArea.top = std::min( m_LayerArea.top, inside( std::floor( box[1] ) - wider, view.top, view.bottom ) );
            m_LayerArea.right = std::max( m_LayerArea.right, inside( std::ceil( box[2] ) + wider, view.left, view.right ) );
            m_LayerArea.bottom = std::max( m_LayerArea.bottom, inside( std::ceil( box[3] ) + wider, view.top, view.bottom ) );
        }
        return true;
    }

    void Driver::EndParticleLayer()
    {
        m_LayerThisDraw = false;
        if (!m_LayerOpen)
            return;
        m_LayerOpen = false;
        FrameLog::Scope frame_section( m_FrameLog, kFrameParticles );
        if (!m_ParticleLayer.m_Layer || !m_FrameView)
            return;
        m_ParticleLayer.m_Layer->Draw( GpuContext(), m_ReflMaskDepthSrv.Get(), m_FrameView.Get(), m_DepthView.Get(), m_LayerArea, m_LayerView );
        m_Context.Forget();
        InvalidatePipeline();
    }
}
