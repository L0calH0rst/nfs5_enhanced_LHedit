// driver_bake.cpp – '[BakedLight]' (doc/LICHT.md 15): the driver's side of track_baker.h. Takes over the baked light of the track when
// it is ready, and gives the cars the light of the place they are at.
// Part of the Driver class (driver.h); shared helpers are in driver_internal.h.

#include "driver_internal.h"

#include "driver_bake.h"
#include "sun_shadow.h"

#include <algorithm>
#include <cmath>

namespace dx11z
{
    namespace
    {
        constexpr std::uintptr_t NIGHT = 0x00628A28;
        constexpr float FADE = 1500.0f; // ms
        constexpr std::uintptr_t CAR_PLACE = 0x330; // the place of a car in the car, as R3DCar::SetupLighting passes it on
        constexpr std::uintptr_t MODEL_OF_LAYER = 0x4, CAR_OF_MODEL = 0xF4;
        constexpr float LAMPS_INSIDE = 0.5f; // the roof keeps a part of the lamps out of the car
    }

    Driver::BakeStatePtr::BakeStatePtr() : m_State( std::make_unique<BakeState>() ) {}
    Driver::BakeStatePtr::~BakeStatePtr() = default;

    void Driver::ReleaseBake()
    {
        if (m_Bake.m_State->m_EyeMost > 1.0f || m_Bake.m_State->m_EyeLeast < 1.0f)
            Log( "Baked light: the eyes made the picture x %.2f to %.2f", m_Bake.m_State->m_EyeLeast, m_Bake.m_State->m_EyeMost );
        m_Bake.m_State = std::make_unique<BakeState>(); // the old one waits for its thread
    }

    std::string Driver::BakeFile( const std::string & track ) const
    {
        const std::size_t slash = m_LogPath.find_last_of( "\\/" );
        const std::string folder = (slash != std::string::npos ? m_LogPath.substr( 0, slash + 1 ) : std::string()) + "dx11z_light";
        ::CreateDirectoryA( folder.c_str(), nullptr );
        return folder + "\\" + track + ".light";
    }

    // 'at_once': the first picture of a race, nothing to fade over from.
    void Driver::UpdateBake( bool at_once )
    {
        BakeState & state = *m_Bake.m_State;
        TrackBaker::Result result;
        if (state.m_Baker.Take( result ))
        {
            const TrackBake & bake = result.m_Bake;
            if (result.m_Ok)
                Log( "Baked light: %s in %.1f s%s, %u x %u, %.2f m near the road, %zu places for the cars (x %.2f)", result.m_Read ? "read" : "worked out", result.m_Seconds,
                    result.m_Read ? "" : result.m_Saved ? ", saved" : ", NOT saved", bake.m_Width, bake.m_Height, bake.m_Report.m_Texel, bake.m_Probes.size(), bake.m_Report.m_ProbeScale );
            else
                Log( "Baked light: FAILED after %.1f s, the light of the corners stays", result.m_Seconds );
            if (result.m_Ok)
            {
                state.m_Light = std::move( result.m_Light );
                state.m_Cars = std::move( result.m_Bake );
                state.m_Since = ::GetTickCount64() - (at_once ? static_cast<std::uint64_t>(FADE) : 0u);
            }
        }
        if (state.m_Since == 0 || !BakeOn())
            state.m_Share = 0.0f;
        else
        {
            const float part = std::min( static_cast<float>(::GetTickCount64() - state.m_Since) / FADE, 1.0f );
            state.m_Share = part * part * (3.0f - 2.0f * part);
        }
    }

    // R3DCar::SetupLighting: 'colour' (a, r, g, b) is the baked light of the road under the car, the car takes it for all its sides.
    // In its place comes the light at the car itself, only while the track has the new light as well. Drawn in the same frame
    // or the next one, so the light of the track may be one frame old.
    void Driver::OnCarLight( const float place[3], float colour[4] )
    {
        BakeState & state = *m_Bake.m_State;
        if (m_ConfigBakeCars <= 0.0f || m_TrackLight == nullptr || m_FlipCount - m_TrackLightFlip > 2u)
            return;
        std::uint16_t dark = 0;
        SafeCopy( reinterpret_cast<const void *>(NIGHT), &dark, sizeof( dark ) );
        if (dark != 0)
        {
            KeepCarLamps( place, colour );
            return;
        }
        float light[3], lamps[3], night[3];
        if (state.m_Share <= 0.0f)
            return;
        const float share = state.m_Cars.LightAt( place, light, lamps, night ) * state.m_Share * m_ConfigBakeCars;
        if (share <= 0.0f)
            return;
        float want[3], most = 1.0f;
        for (int b = 0; b < 3; ++b)
        {
            want[b] = colour[1 + b] + share * m_ConfigSunNewLight * (light[b] + m_ConfigSunLampDay * lamps[b] - colour[1 + b]);
            most = std::max( most, want[b] );
        }
        for (int b = 0; b < 3; ++b)
            colour[1 + b] = want[b] / most;
        if (!state.m_CarLogged)
        {
            state.m_CarLogged = true;
            Log( "Baked light: cars take the light of their place, first %.2f %.2f %.2f", colour[1], colour[2], colour[3] );
        }
    }

    // At night the lamps shine on the dark world. In the colour of the car the night factor of the scene shader would darken them as
    // well, so they are kept for the draws of the car (SetCarLamps), as a share of this colour: the game multiplies all of its
    // shading with it. The light comes from the lamps themselves, between them it gets as dark as the road; the baked places for the
    // cars are means over some metres and only tell whether a wall stands between.
    void Driver::KeepCarLamps( const float place[3], const float colour[4] )
    {
        BakeState & state = *m_Bake.m_State;
        const float middle[3] = { place[0], place[1] + 0.5f, place[2] };
        float now[3], light[3], lamps[3], night[3];
        if (!m_NightLamps || !LampsAtCar( middle, now ))
            return;
        if (const float share = state.m_Share > 0.0f ? state.m_Cars.LightAt( place, light, lamps, night ) * state.m_Share : 0.0f; share > 0.0f)
        {
            constexpr float OVER_MEAN = 4.0f; // under a lamp the light is up to three times the mean
            const float bright = std::max( { now[0], now[1], now[2], 1e-3f } );
            const float limit = OVER_MEAN * m_ConfigSunLampNight * std::max( { night[0], night[1], night[2] } );
            const float seen = 1.0f + share * (std::min( limit / bright, 1.0f ) - 1.0f);
            for (float & b : now)
                b *= seen;
        }
        BakeState::CarLamps * to = &state.m_CarLamps[0];
        for (BakeState::CarLamps & one : state.m_CarLamps)
        {
            if (one.m_Place == place)
            {
                to = &one;
                break;
            }
            if (one.m_Flip < to->m_Flip)
                to = &one;
        }
        to->m_Place = place;
        to->m_Flip = m_FlipCount + 1; // 0 = empty
        for (int b = 0; b < 3; ++b)
            to->m_Add[b] = m_ConfigBakeCars * now[b] / std::max( colour[1 + b], 0.1f );
        if (!state.m_LampsLogged && std::max( { now[0], now[1], now[2] } ) > 0.3f)
        {
            state.m_LampsLogged = true;
            Log( "Baked light: lamps on a car at night, light %.2f %.2f %.2f, colour of the car %.2f %.2f %.2f, added to the night factor %.2f %.2f %.2f", now[0], now[1],
                now[2], colour[1], colour[2], colour[3], to->m_Add[0], to->m_Add[1], to->m_Add[2] );
        }
    }

    // How much of the sky a car sees, for the sheen of its paint: 1 in the open and in the shade of trees and rocks, 0 deep in a tunnel and
    // in the menu. From the light by day at the car, which the bake has at night as well. 'layer' = its R3DCarLOD.
    float Driver::CarSkyOpen( const void * layer )
    {
        if (layer == nullptr || m_TrackLight == nullptr || m_FlipCount - m_TrackLightFlip > 2u)
            return 0.0f;
        if (layer == m_CarSkyOpenLayer && m_CarSkyOpenFlip == m_FlipCount)
            return m_CarSkyOpen;
        m_CarSkyOpenLayer = layer;
        m_CarSkyOpenFlip = m_FlipCount;
        m_CarSkyOpen = 1.0f;
        std::uint32_t model = 0, car = 0;
        float place[3], light[3], lamps[3], night[3];
        const BakeState & state = *m_Bake.m_State;
        if (state.m_Share > 0.0f && SafeCopy( reinterpret_cast<const void *>(reinterpret_cast<std::uintptr_t>(layer) + MODEL_OF_LAYER), &model, sizeof( model ) ) && model != 0 &&
            SafeCopy( reinterpret_cast<const void *>(model + CAR_OF_MODEL), &car, sizeof( car ) ) && car != 0 &&
            SafeCopy( reinterpret_cast<const void *>(car + CAR_PLACE), place, sizeof( place ) ))
            if (const float share = state.m_Cars.LightAt( place, light, lamps, night ) * state.m_Share; share > 0.0f)
            {
                const float grey = 0.30f * light[0] + 0.59f * light[1] + 0.11f * light[2];
                m_CarSkyOpen = 1.0f + share * (std::clamp( (grey - 0.06f) / 0.16f, 0.0f, 1.0f ) - 1.0f);
            }
        return m_CarSkyOpen;
    }

    // The lamps of the track at night for the draws of one car from here on, 'layer' = its R3DCarLOD, null = no car.
    void Driver::SetCarLamps( const void * layer, bool inside )
    {
        float add[3] = {};
        if (layer != nullptr && m_NightLamps)
        {
            std::uint32_t model = 0, car = 0;
            const std::uintptr_t from = reinterpret_cast<std::uintptr_t>(layer);
            if (SafeCopy( reinterpret_cast<const void *>(from + MODEL_OF_LAYER), &model, sizeof( model ) ) && model != 0 &&
                SafeCopy( reinterpret_cast<const void *>(model + CAR_OF_MODEL), &car, sizeof( car ) ) && car != 0)
                for (const BakeState::CarLamps & one : m_Bake.m_State->m_CarLamps)
                    if (reinterpret_cast<std::uintptr_t>(one.m_Place) == car + CAR_PLACE && one.m_Flip != 0 && m_FlipCount + 1 - one.m_Flip <= 1)
                        for (int b = 0; b < 3; ++b)
                            add[b] = one.m_Add[b] * (inside ? LAMPS_INSIDE : 1.0f);
        }
        if (std::equal( add, add + 3, m_CarLamps ))
            return;
        Flush(); // the batch so far has the light of before
        InvalidatePipeline();
        std::copy_n( add, 3, m_CarLamps );
    }

    // 'EyeAdaptation': the light at the camera against the light the eyes are used to, as one factor over the world, before the HUD.
    // The light comes from the places for the cars, so nothing is read back from the graphics card, and without a change of light
    // nothing is drawn at all.
    void Driver::DrawEyes()
    {
        BakeState & state = *m_Bake.m_State;
        if (m_ConfigBakeEyes <= 0.0f || state.m_Share <= 0.0f || m_NightLamps || m_TrackLight == nullptr || m_TrackLightFlip != m_FlipCount || !m_ReflWorldFresh || !m_FrameView ||
            !m_ClearVs || !m_ClearPs || !m_ClearConstants)
        {
            state.m_Eyes = 0.0f;
            return;
        }
        LARGE_INTEGER now = {}, frequency = {};
        ::QueryPerformanceCounter( &now );
        ::QueryPerformanceFrequency( &frequency );
        const float seconds = static_cast<float>(static_cast<double>(now.QuadPart - state.m_EyeTime) / static_cast<double>(frequency.QuadPart));
        const float * eye = m_ReflWorldPosition;
        const float moved = std::hypot( eye[0] - state.m_EyePlace[0], eye[1] - state.m_EyePlace[1], eye[2] - state.m_EyePlace[2] );
        state.m_EyeTime = now.QuadPart;
        std::copy_n( eye, 3, state.m_EyePlace );

        float light[3], lamps[3], night[3];
        const float there = state.m_Cars.LightAt( eye, light, lamps, night );
        if (there <= 0.0f)
        {
            state.m_Eyes = 0.0f; // too far from the road
            return;
        }
        constexpr float GREY[3] = { 0.30f, 0.59f, 0.11f };
        float bright = 0.0f;
        for (int b = 0; b < 3; ++b)
            bright += GREY[b] * (light[b] + m_ConfigSunLampDay * lamps[b]);
        bright = std::clamp( bright, 0.12f, 1.2f );
        if (state.m_Eyes <= 0.0f || seconds > 0.5f || moved > 30.0f)
            state.m_Eyes = bright; // start of the race, pause, another camera
        // Faster to the light than to the dark.
        state.m_Eyes += (bright - state.m_Eyes) * (1.0f - std::exp( -seconds / (bright > state.m_Eyes ? 0.7f : 1.2f) ));
        // The shade of single trees and houses does not count, or the picture would flicker along an avenue.
        const float ends = std::clamp( std::pow( bright / state.m_Eyes, 0.4f ), 0.7f, 1.6f ) - 1.0f;
        const float strong = std::copysign( std::max( std::abs( ends ) - 0.05f, 0.0f ), ends );
        const float factor = 1.0f + strong * m_ConfigBakeEyes * state.m_Share * there;
        state.m_EyeLeast = std::min( state.m_EyeLeast, factor );
        state.m_EyeMost = std::max( state.m_EyeMost, factor );
        if (std::abs( factor - 1.0f ) < 0.004f)
            return; // less than a step of the picture

        if (!state.m_EyeBlend)
        {
            // frame x 2 x colour, so up to twice as bright
            D3D11_BLEND_DESC desc = {};
            auto & target = desc.RenderTarget[0];
            target.BlendEnable = TRUE;
            target.SrcBlend = D3D11_BLEND_DEST_COLOR;
            target.DestBlend = D3D11_BLEND_SRC_COLOR;
            target.BlendOp = D3D11_BLEND_OP_ADD;
            target.SrcBlendAlpha = D3D11_BLEND_ZERO;
            target.DestBlendAlpha = D3D11_BLEND_ONE;
            target.BlendOpAlpha = D3D11_BLEND_OP_ADD;
            target.RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL;
            if (FAILED( m_Device->CreateBlendState( &desc, state.m_EyeBlend.Put() ) ))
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
        constants.m_Target[2] = 0.5f;
        std::fill_n( constants.m_Color, 4, factor * 0.5f );
        D3D11_MAPPED_SUBRESOURCE mapped = {};
        if (FAILED( m_Context->Map( m_ClearConstants.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped ) ))
            return;
        std::memcpy( mapped.pData, &constants, sizeof( constants ) );
        m_Context->Unmap( m_ClearConstants.Get(), 0 );

        ID3D11RenderTargetView * target = m_FrameView.Get();
        m_Context->OMSetRenderTargets( 1, &target, nullptr );
        const D3D11_VIEWPORT viewport = { 0, 0, static_cast<float>(m_RenderWidth), static_cast<float>(m_RenderHeight), 0, 1 };
        m_Context->RSSetViewports( 1, &viewport );
        m_Context->RSSetState( m_PlainRaster.Get() );
        InvalidatePipeline();
        const float blend[4] = {};
        m_Context->OMSetBlendState( state.m_EyeBlend.Get(), blend, 0xFFFFFFFF );
        m_Context->OMSetDepthStencilState( nullptr, 0 );
        m_Context->IASetInputLayout( nullptr );
        m_Context->IASetPrimitiveTopology( D3D11_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP );
        m_Context->VSSetShader( m_ClearVs.Get(), nullptr, 0 );
        m_Context->PSSetShader( m_ClearPs.Get(), nullptr, 0 );
        ID3D11Buffer * buffer = m_ClearConstants.Get();
        m_Context->VSSetConstantBuffers( 0, 1, &buffer );
        m_Context->PSSetConstantBuffers( 0, 1, &buffer );
        GpuContext()->Draw( 4, 0 );
        m_Context->OMSetRenderTargets( 1, &target, m_DepthView.Get() );
    }

    ID3D11ShaderResourceView * Driver::BakedCorners() const
    {
        return m_Bake.m_State->m_Share > 0.0f && m_ConfigBakeCorners > 0.0f && (!m_NightLamps || m_NightWhole) && m_TrackLight != nullptr && m_TrackLightFlip == m_FlipCount ? SunCorners() : nullptr;
    }
}
