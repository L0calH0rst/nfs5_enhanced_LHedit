// driver_lamps.cpp – Lamp glows: which glow sprites stay visible (occlusion test).
// Part of the Driver class (driver.h); shared helpers are in driver_internal.h.

#include "driver_internal.h"

namespace dx11z
{
    void Driver::BeginLampGlow(
        std::uint32_t lod,
        std::uint32_t entry,
        std::uint32_t site,
        const float * lamp,
        float strength
    )
    {
        ++m_GlowWindowGlows;
        m_GlowCurrent = -1;
        if (m_GlowProbes.size() >= 1024)
            return;

        LampGlowProbe probe;
        probe.m_Site = site;
        probe.m_Entry = entry;
        probe.m_Mirror = site == LAMP_GLOW_CALLS[1];
        SafeCopy( reinterpret_cast<const void *>(lod + 4), &probe.m_Model, 4 );
        probe.m_Key = (static_cast<std::uint64_t>(probe.m_Model) << 32) | (entry | (probe.m_Mirror ? 1u : 0u));
        probe.m_Strength = strength;

        // Lamp data (LICHT.md 9.6): position +0, head +0x44 (lamp number at +0xC), flags +0x48, glow type +0x4C,
        // number of the mirrored half +0x4E. Read from the entry (ebp; the game copies 0x50 bytes of it for the mirrored
        // half, 0x43DAD6); the mirrored half has x of the position negated.
        std::uint8_t data[0x50] = {};
        const void * source = entry != 0 ? reinterpret_cast<const void *>(entry) : static_cast<const void *>(lamp);
        if (source != nullptr && SafeCopy( source, data, sizeof( data ) ))
        {
            std::memcpy( probe.m_Position, data, sizeof( probe.m_Position ) );
            if (probe.m_Mirror)
                probe.m_Position[0] = -probe.m_Position[0];
            probe.m_Flags = data[0x48];
            probe.m_Type = data[0x4C];
            if (probe.m_Mirror)
                probe.m_Lamp = data[0x4E];
            else
            {
                std::uint32_t head = 0;
                std::uint8_t number = 0;
                std::memcpy( &head, data + 0x44, 4 );
                if (head != 0 && SafeCopy( reinterpret_cast<const void *>(head + 0xC), &number, 1 ))
                    probe.m_Lamp = number;
            }
        }
        probe.m_List = m_QueueList;
        const auto & render = m_D3D.m_Render;
        probe.m_Src = render[rs::SRCBLEND];
        probe.m_Dst = render[rs::DESTBLEND];
        probe.m_ZWrite = render[rs::ZWRITEENABLE];
        probe.m_ZFunc = render[rs::ZFUNC];
        m_GlowProbes.push_back( probe );
        m_GlowCurrent = static_cast<int>(m_GlowProbes.size()) - 1;
    }

    void Driver::NoteLampGlowVertex(
        const TlVertex & vertex
    )
    {
        LampGlowProbe & probe = m_GlowProbes[static_cast<std::size_t>(m_GlowCurrent)];
        if (probe.m_Count == 0 && probe.m_Other == 0)
        {
            probe.m_Z = vertex.m_Z;
            probe.m_Rhw = vertex.m_Rhw;
            probe.m_Bias = m_DepthBias;
            // Blend of the sprite itself (set by the glow, not the state before it).
            const auto & render = m_D3D.m_Render;
            probe.m_Src = render[rs::SRCBLEND];
            probe.m_Dst = render[rs::DESTBLEND];
            probe.m_ZWrite = render[rs::ZWRITEENABLE];
            probe.m_ZFunc = render[rs::ZFUNC];
        }
        if (std::fabs( vertex.m_Z - probe.m_Z ) <= 1e-6f && std::fabs( vertex.m_Rhw - probe.m_Rhw ) <= 1e-6f * std::max( 1.0f, probe.m_Rhw ))
        {
            probe.m_SumX += vertex.m_X;
            probe.m_SumY += vertex.m_Y;
            ++probe.m_Count;
        }
        else
            ++probe.m_Other;
    }

    namespace
    {
        // Height of the road under a lamp. The game gives the mean height under the wheels (car + 0x41C) for all lamps of a car:
        // on a slope or a banked road one reflection floats, the other lies in the ground. Here the plane under the car: its
        // normal at car + 0x39C in the axes of the car (right +0x364, up +0x370, ahead +0x37C), doc/re/05-SIMULATION.md 3.4.
        float RoadUnderLamp(
            const float * place,
            float ground
        )
        {
            for (std::uint32_t i = 0;; ++i)
            {
                const std::uintptr_t car = RacerCar( i );
                if (car == 0)
                    return ground;
                float height = 0.0f;
                float position[3] = {};
                float normal[3] = {};
                float axes[9] = {};
                if (!SafeCopy( reinterpret_cast<const void *>(car + 0x41C), &height, 4 ) || height != ground ||
                    !SafeCopy( reinterpret_cast<const void *>(car + 0x330), position, sizeof( position ) ))
                    continue;
                const float dx = place[0] - position[0];
                const float dz = place[2] - position[2];
                if (dx * dx + dz * dz > 25.0f)
                    continue; // another car at the same height
                if (!SafeCopy( reinterpret_cast<const void *>(car + 0x39C), normal, sizeof( normal ) ) ||
                    !SafeCopy( reinterpret_cast<const void *>(car + 0x364), axes, sizeof( axes ) ))
                    return ground;
                float n[3] = {};
                for (int c = 0; c < 3; ++c)
                    n[c] = normal[0] * axes[c] + normal[1] * axes[3 + c] + normal[2] * axes[6 + c];
                if (!(n[1] > 0.7f))
                    return ground; // not filled yet, or the car lies on its side
                return ground - std::clamp( (n[0] * dx + n[2] * dz) / n[1], -1.5f, 1.5f );
            }
        }
    }

    float Driver::BeginLampStreak(
        const float * lamp,
        float ground
    )
    {
        // In a batch of its own, the batch before is not lifted.
        Flush();
        m_LampStreakDraw = true;
        m_LampStreakVertices = 0;
        m_LampStreakDepth = 0.0f;
        // Camera of the view drawn: view axis at +0x100, place at +0x10C (as the game reads them in Car_DrawLampGlow).
        std::uint32_t context = 0;
        std::uint32_t view = 0;
        float camera[6] = {};
        float place[3] = {};
        if (!SafeCopy( lamp, place, sizeof( place ) ))
            return ground;
        const float road = m_ConfigLampStreakLift > 0.0f ? RoadUnderLamp( place, ground ) : ground;
        m_LampStreakShift = road - ground;
        ground = road;
        if (!SafeCopy( reinterpret_cast<const void *>(0x00628130), &context, 4 ) || context == 0 ||
            !SafeCopy( reinterpret_cast<const void *>(context + 0x10), &view, 4 ) || view == 0 ||
            !SafeCopy( reinterpret_cast<const void *>(view + 0x100), camera, sizeof( camera ) ))
            return ground;
        m_LampStreakDepth = std::fabs( (place[0] - camera[3]) * camera[0] + (place[1] - camera[4]) * camera[1] + (place[2] - camera[5]) * camera[2] );
        // The quad runs from the road at the car to the road under the camera (0x61BCBC). From a road far below the car the height
        // above the car's road was negative and gave the largest pull, a third of the distance (B55).
        float camera_road = 0.0f;
        const float above_car = camera[4] - ground;
        const float above_own = SafeCopy( reinterpret_cast<const void *>(0x0061BCBC), &camera_road, 4 ) && std::isfinite( camera_road ) ? camera[4] - camera_road : above_car;
        m_LampStreakHeight = std::max( { 0.5f, above_car, above_own } );
        return ground;
    }

    // The light cone of a lamp (Car_DrawLampFlare), in a batch of its own for its blend.
    void Driver::BeginLightCone()
    {
        Flush();
        m_LightConeDraw = true;
    }

    // The game draws the cone with a level axis; as it widens ahead, its upper edge rises. Head lights shine a little down: the far
    // ring goes down so that the upper edge falls by '[World] LightConeTilt' degrees against the axis (world y is up).
    void Driver::TiltLightCone(
        float * positions,
        int count
    )
    {
        if (m_ConfigLightConeTilt < 0.0f || positions == nullptr || count != 18)
            return;
        // Centres over the 8 ring points, the 9th closes the ring.
        float near_centre[3] = {}, far_centre[3] = {};
        for (int point = 0; point < 8; ++point)
            for (int axis = 0; axis < 3; ++axis)
            {
                near_centre[axis] += positions[point * 8 + axis] / 8.0f;
                far_centre[axis] += positions[point * 8 + 4 + axis] / 8.0f;
            }
        const float along[3] = { far_centre[0] - near_centre[0], far_centre[1] - near_centre[1], far_centre[2] - near_centre[2] };
        const float length = std::sqrt( along[0] * along[0] + along[1] * along[1] + along[2] * along[2] );
        // Not the expected shape (8 m along a mostly level axis): left as it is.
        if (!(length > 2.0f && length < 30.0f) || std::fabs( along[1] ) > 0.5f * length)
            return;
        float near_top = 0.0f, far_top = 0.0f;
        for (int point = 0; point < 8; ++point)
        {
            near_top = std::max( near_top, positions[point * 8 + 1] - near_centre[1] );
            far_top = std::max( far_top, positions[point * 8 + 5] - far_centre[1] );
        }
        const float drop = std::max( 0.0f, far_top - near_top ) + length * std::tan( m_ConfigLightConeTilt * 3.14159265f / 180.0f );
        for (int point = 0; point < 9; ++point)
            positions[point * 8 + 5] -= drop;
        if (!m_LightConeTiltLogged)
        {
            m_LightConeTiltLogged = true;
            Log( "Light cone of a lamp: %.1f m long, radius at the lamp %.2f m, at the end %.2f m, end lowered %.2f m (upper edge %.1f degrees down)",
                length, near_top, far_top, drop, m_ConfigLightConeTilt );
        }
    }

    void Driver::EndLightCone()
    {
        Flush();
        m_LightConeDraw = false;
    }

    void Driver::EndLampStreak()
    {
        Flush();
        m_LampStreakDraw = false;
        if (std::fabs( m_LampStreakShift ) > std::fabs( m_LampStreakShiftMax ) + 0.05f)
        {
            m_LampStreakShiftMax = m_LampStreakShift;
            Log( "Lamp reflections on the road: road under the lamp %+.2f m from the height at the car (largest so far)", m_LampStreakShift );
        }
        if (!m_LampStreakLogged && m_LampStreakVertices > 0)
        {
            m_LampStreakLogged = true;
            Log( "Lamp reflections on the road: first one with %u vertices, lamp at %.1f m, camera %.2f m above the road (lift %.2f m%s), blend %u source %u destination %u",
                m_LampStreakVertices, m_LampStreakDepth, m_LampStreakHeight, m_ConfigLampStreakLift, m_ConfigLampStreakTest ? ", test: no depth test" : "",
                m_LampStreakBlend >> 16, m_LampStreakBlend & 0xFF, (m_LampStreakBlend >> 8) & 0xFF );
        }
    }

    // Pulls the reflection towards the camera as if it lay 'LampStreakLift' metres higher: seen from 'height' above the road a
    // share lift / height of the distance. Nothing at the lamp (the car stands on the road there, the streak must not cover the
    // bumper), all of it from 2 m in front of the lamp on.
    void Driver::LiftLampStreakVertex(
        TlVertex & vertex
    )
    {
        ++m_LampStreakVertices;
        if (m_ConfigLampStreakTest)
        {
            vertex.m_Z = 0.0f;
            return;
        }
        if (m_ConfigLampStreakLift <= 0.0f || m_LampStreakDepth <= 0.0f || !(vertex.m_Rhw > 0.0f && vertex.m_Rhw < 1e30f))
            return;
        const float before = m_LampStreakDepth - 1.0f / vertex.m_Rhw; // metres in front of the lamp
        const float share = std::min( m_ConfigLampStreakLift / m_LampStreakHeight, 0.3f ) * std::clamp( before / 2.0f, 0.0f, 1.0f );
        // z = 1 - n / w with w made smaller by the share; only the depth changes, not the place in the picture.
        vertex.m_Z = std::max( 0.0f, 1.0f - (1.0f - vertex.m_Z) / (1.0f - share) );
    }

    void Driver::TestLampGlows()
    {
        FrameLog::Scope frame_section( m_FrameLog, kFrameLights );
        if (!m_ConfigLampGlowMeasure)
            return;
        PollLampGlows();
        std::vector<LampGlowProbe> probes;
        probes.swap( m_GlowProbes );
        m_GlowCurrent = -1;
        if (probes.empty() || !m_FrameView || !m_DepthView || !m_ClearVs || !m_ClearPs || !m_ClearConstants || !m_ClearDepthOnlyBlend)
            return;
        Flush();

        if (!m_GlowTestDepth)
        {
            D3D11_DEPTH_STENCIL_DESC desc = {};
            desc.DepthEnable = TRUE;
            desc.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ZERO;
            desc.DepthFunc = BufferCompare( D3D11_COMPARISON_LESS_EQUAL );
            if (FAILED( m_Device->CreateDepthStencilState( &desc, m_GlowTestDepth.Put() ) ))
                return;
        }

        UINT samples = 1;
        if (m_Frame)
        {
            D3D11_TEXTURE2D_DESC frame = {};
            m_Frame->GetDesc( &frame );
            samples = std::max<UINT>( 1, frame.SampleDesc.Count );
        }

        ID3D11RenderTargetView * target = m_FrameView.Get();
        m_Context->OMSetRenderTargets( 1, &target, m_DepthView.Get() );
        D3D11_VIEWPORT viewport = { 0, 0, static_cast<float>(m_RenderWidth), static_cast<float>(m_RenderHeight), 0, 1 };
        m_Context->RSSetViewports( 1, &viewport );
        m_Context->RSSetState( m_PlainRaster.Get() );
        InvalidatePipeline();
        const float factor[4] = {};
        m_Context->OMSetBlendState( m_ClearDepthOnlyBlend.Get(), factor, 0xFFFFFFFF );
        m_Context->OMSetDepthStencilState( m_GlowTestDepth.Get(), 0 );
        m_Context->IASetInputLayout( nullptr );
        m_Context->IASetPrimitiveTopology( D3D11_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP );
        m_Context->VSSetShader( m_ClearVs.Get(), nullptr, 0 );
        m_Context->PSSetShader( m_ClearPs.Get(), nullptr, 0 );
        ID3D11Buffer * buffer = m_ClearConstants.Get();
        m_Context->VSSetConstantBuffers( 0, 1, &buffer );
        m_Context->PSSetConstantBuffers( 0, 1, &buffer );

        constexpr float half = 2.0f; // test quad 4 x 4 render pixels
        constexpr float tolerance[LAMP_GLOW_SLOTS] = { 0.0f, 0.0f, 0.05f, 0.15f, 0.40f };
        std::set<std::uint64_t> seen;
        for (const LampGlowProbe & probe : probes)
        {
            if (probe.m_Count == 0)
            {
                ++m_GlowWindowNoVertex;
                continue;
            }
            if (!seen.insert( probe.m_Key ).second)
                ++m_GlowWindowDupes;

            if (m_GlowStats.size() >= 4096 && m_GlowStats.find( probe.m_Key ) == m_GlowStats.end())
                continue;
            LampGlowStat & stat = m_GlowStats[probe.m_Key];
            if (stat.m_First.m_Key == 0)
                stat.m_First = probe;
            ++stat.m_Draws;
            const float w = probe.m_Rhw > 0.0f && probe.m_Rhw < 1e30f ? 1.0f / probe.m_Rhw : 0.0f;
            const float near_w = (1.0f - probe.m_Z) * w; // z = 1 - n / w
            if (w <= 0.0f || near_w <= 0.0f)
                continue;
            stat.m_DistMin = std::min( stat.m_DistMin, w );
            stat.m_DistMax = std::max( stat.m_DistMax, w );
            const float shift = std::fabs( probe.m_Bias ) * w / std::max( 1e-6f, 1.0f - probe.m_Z );
            stat.m_ShiftMin = std::min( stat.m_ShiftMin, shift );
            stat.m_ShiftMax = std::max( stat.m_ShiftMax, shift );
            if (m_ReflViewIsMain)
                ++stat.m_MainTests;

            const float x = static_cast<float>(probe.m_SumX / probe.m_Count) * m_ScaleX;
            const float y = static_cast<float>(probe.m_SumY / probe.m_Count) * m_ScaleY;
            if (x < half || y < half || x > static_cast<float>(m_RenderWidth) - half || y > static_cast<float>(m_RenderHeight) - half)
                continue;

            for (int slot = 0; slot < LAMP_GLOW_SLOTS; ++slot)
            {
                if (m_GlowPending.size() >= 4096)
                {
                    ++m_GlowWindowDropped;
                    break;
                }
                float depth = probe.m_Z;
                if (slot == 0)
                    depth = probe.m_Z + probe.m_Bias;
                else if (tolerance[slot] > 0.0f)
                    depth = w - tolerance[slot] > near_w ? 1.0f - near_w / (w - tolerance[slot]) : 0.0f;
                depth = std::clamp( depth, 0.0f, 1.0f );

                ComPtr<ID3D11Query> query;
                if (!m_GlowQueryFree.empty())
                {
                    query = m_GlowQueryFree.back();
                    m_GlowQueryFree.pop_back();
                }
                else
                {
                    D3D11_QUERY_DESC desc = { D3D11_QUERY_OCCLUSION, 0 };
                    if (FAILED( m_Device->CreateQuery( &desc, query.Put() ) ))
                        break;
                }

                ClearConstants constants = {};
                constants.m_Rect[0] = x - half;
                constants.m_Rect[1] = y - half;
                constants.m_Rect[2] = half * 2.0f;
                constants.m_Rect[3] = half * 2.0f;
                constants.m_Target[0] = static_cast<float>(m_RenderWidth);
                constants.m_Target[1] = static_cast<float>(m_RenderHeight);
                constants.m_Target[2] = BufferDepth( depth );
                D3D11_MAPPED_SUBRESOURCE mapped = {};
                if (FAILED( m_Context->Map( m_ClearConstants.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped ) ))
                    break;
                std::memcpy( mapped.pData, &constants, sizeof( constants ) );
                m_Context->Unmap( m_ClearConstants.Get(), 0 );

                m_Context->Begin( query.Get() );
                GpuContext()->Draw( 4, 0 );
                m_Context->End( query.Get() );

                LampGlowPending pending;
                pending.m_Query = query;
                pending.m_Key = probe.m_Key;
                pending.m_Slot = slot;
                pending.m_Samples = half * half * 4.0f * static_cast<float>(samples);
                m_GlowPending.push_back( pending );
            }
        }
        InvalidatePipeline();
    }

    void Driver::PollLampGlows()
    {
        std::size_t done = 0;
        while (done < m_GlowPending.size())
        {
            LampGlowPending & pending = m_GlowPending[done];
            UINT64 passed = 0;
            const HRESULT result = m_Context->GetData( pending.m_Query.Get(), &passed, sizeof( passed ), D3D11_ASYNC_GETDATA_DONOTFLUSH );
            if (result != S_OK)
                break; // in order: the later ones are not ready either
            auto found = m_GlowStats.find( pending.m_Key );
            if (found != m_GlowStats.end())
            {
                LampGlowStat & stat = found->second;
                ++stat.m_Tests[pending.m_Slot];
                if (passed > 0)
                    ++stat.m_Visible[pending.m_Slot];
                stat.m_Share[pending.m_Slot] += std::min( 1.0, static_cast<double>(passed) / pending.m_Samples );
            }
            m_GlowQueryFree.push_back( pending.m_Query );
            ++done;
        }
        if (done > 0)
            m_GlowPending.erase( m_GlowPending.begin(), m_GlowPending.begin() + static_cast<std::ptrdiff_t>(done) );
    }
}
