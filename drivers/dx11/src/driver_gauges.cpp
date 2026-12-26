// driver_gauges.cpp – Light of the instruments in the cockpit ('[Lights] InstrumentGlow'): with the light switch on, the scales and
// needles of the player's car shine. In all car models part 28 is the dials and part 30 the needles (doc/LICHT.md 16).
// Part of the Driver class (driver.h); shared helpers are in driver_internal.h.

#include "driver_internal.h"

namespace dx11z
{
    namespace
    {
        constexpr int PART_DIALS = 28, PART_NEEDLES = 30;
        constexpr std::size_t MOST_CORNERS = 600; // the most dials (935) have 66

        // The light switch of the car itself (LFSP kCarLampBits), so a broken headlight does not darken the instruments.
        bool SwitchOn( std::uintptr_t car )
        {
            std::uint8_t bits = 0;
            return SafeCopy( reinterpret_cast<const void *>(car + 0xD87), &bits, 1 ) && (bits & 1) != 0;
        }

        // Whether the layer that is drawn (R3DCarLOD) belongs to the model of the car.
        bool LayerOf( std::uintptr_t car, const void * layer )
        {
            std::uint32_t model = 0, list[2] = {}, layers[7] = {};
            if (!SafeCopy( reinterpret_cast<const void *>(car + 0x74C), &model, 4 ) || model == 0 ||
                !SafeCopy( reinterpret_cast<const void *>(model + 0xB0), list, 8 ) || list[1] <= list[0])
                return false;
            const std::size_t bytes = std::min<std::size_t>( list[1] - list[0], sizeof( layers ) );
            return SafeCopy( reinterpret_cast<const void *>(list[0]), layers, bytes ) &&
                std::find( layers, layers + bytes / 4, static_cast<std::uint32_t>(reinterpret_cast<std::uintptr_t>(layer)) ) != layers + bytes / 4;
        }
    }

    // At the start of each car: is it the player's, and how bright are its instruments now.
    void Driver::GaugeBegin( const void * layer )
    {
        m_GaugeCar = false;
        m_GaugeDraw = 0;
        if (m_ConfigInstrumentGlow <= 0.0f || layer == nullptr)
            return;
        const std::uintptr_t car = RacerCar( *reinterpret_cast<const std::uint32_t *>(0x0065741C) );
        if (car == 0 || !LayerOf( car, layer ))
            return;
        // The bulbs take a moment to come and go.
        const std::uint64_t now = ::GetTickCount64();
        const float seconds = std::min( static_cast<float>(now - m_GaugeTick) * 0.001f, 0.1f );
        m_GaugeTick = now;
        const bool on = SwitchOn( car );
        m_GaugeLevel = std::clamp( m_GaugeLevel + (on ? seconds : -seconds) / 0.25f, 0.0f, 1.0f );
        m_GaugeCar = m_GaugeLevel > 0.0f;
        if (on != m_GaugeOn)
        {
            m_GaugeOn = on;
            Log( "Instruments: light switch %s", on ? "on" : "off" );
        }
    }

    // Before a batch is drawn: dials and needles get their mark for ApplyPipeline. The second texture coordinates of a dial are
    // free, they take the middle and the size of its picture on the texture page: the shader needs them to tell scale, hub and rim.
    void Driver::GaugeBatch()
    {
        m_GaugeDraw = 0;
        const int part = m_CarDepthPart >= 0 ? m_CarDepthPart >> 8 : -1;
        if (!m_GaugeCar || !m_CarDepthDraw || (part != PART_DIALS && part != PART_NEEDLES) || m_BatchPrimitive != Primitive::TRIANGLES ||
            m_Bound[0] == nullptr || m_Bound[1] != nullptr || m_BatchVertices.size() > MOST_CORNERS)
            return;
        if (part == PART_NEEDLES)
        {
            m_GaugeDraw = 2;
            return;
        }

        // Triangles that meet at a corner are one dial.
        const std::size_t count = m_BatchVertices.size();
        std::array<std::uint16_t, MOST_CORNERS> up;
        for (std::size_t i = 0; i < count; ++i)
            up[i] = static_cast<std::uint16_t>(i);
        const auto root = [&up]( std::size_t i )
        {
            while (up[i] != i)
                i = up[i] = up[up[i]];
            return i;
        };
        for (std::size_t i = 0; i + 2 < m_BatchIndices.size(); i += 3)
        {
            up[root( m_BatchIndices[i + 1] )] = static_cast<std::uint16_t>(root( m_BatchIndices[i] ));
            up[root( m_BatchIndices[i + 2] )] = static_cast<std::uint16_t>(root( m_BatchIndices[i] ));
        }
        for (std::size_t i = 0; i < count; ++i)
            for (std::size_t j = 0; j < i; ++j)
            {
                const TlVertex & a = m_BatchVertices[i], & b = m_BatchVertices[j];
                if (a.m_X == b.m_X && a.m_Y == b.m_Y && a.m_U0 == b.m_U0 && a.m_V0 == b.m_V0)
                {
                    up[root( i )] = static_cast<std::uint16_t>(root( j ));
                    break;
                }
            }

        const std::uint32_t page = m_Bound[0]->m_Hash;
        for (std::size_t first = 0; first < count; ++first)
        {
            if (root( first ) != first)
                continue;
            GaugeDial dial = { page, { 1e9f, 1e9f }, { -1e9f, -1e9f } };
            for (std::size_t i = 0; i < count; ++i)
                if (root( i ) == first)
                {
                    const float at[2] = { m_BatchVertices[i].m_U0, m_BatchVertices[i].m_V0 };
                    for (int j = 0; j < 2; ++j)
                    {
                        dial.m_Low[j] = std::min( dial.m_Low[j], at[j] );
                        dial.m_High[j] = std::max( dial.m_High[j], at[j] );
                    }
                }
            // At the edge of the screen the game cuts a dial: the whole one, seen before, still counts.
            constexpr float CLOSE = 0.002f;
            bool known = false;
            for (GaugeDial & seen : m_GaugeDials)
            {
                if (seen.m_Page != page)
                    continue;
                const bool inside = dial.m_Low[0] > seen.m_Low[0] - CLOSE && dial.m_Low[1] > seen.m_Low[1] - CLOSE && dial.m_High[0] < seen.m_High[0] + CLOSE && dial.m_High[1] < seen.m_High[1] + CLOSE;
                const bool around = seen.m_Low[0] > dial.m_Low[0] - CLOSE && seen.m_Low[1] > dial.m_Low[1] - CLOSE && seen.m_High[0] < dial.m_High[0] + CLOSE && seen.m_High[1] < dial.m_High[1] + CLOSE;
                if (inside)
                    dial = seen;
                else if (around)
                    seen = dial;
                known = inside || around;
                if (known)
                    break;
            }
            if (!known)
            {
                if (m_GaugeDials.size() >= 64)
                    m_GaugeDials.clear();
                m_GaugeDials.push_back( dial );
            }

            // Round ones only have a hub and a rim; the wide clusters (928, 959) get the size 0.
            const float wide = dial.m_High[0] - dial.m_Low[0], high = dial.m_High[1] - dial.m_Low[1];
            const bool round = wide > 0.0f && high > 0.0f && std::abs( wide / high - 1.0f ) < 0.16f;
            const float size = round ? std::min( std::round( 0.25f * (wide + high) * 1024.0f ), 1023.0f ) : 0.0f;
            const float u = 1.0f + 0.5f * (dial.m_Low[0] + dial.m_High[0]) + 4.0f * size, v = 0.5f * (dial.m_Low[1] + dial.m_High[1]);
            for (std::size_t i = 0; i < count; ++i)
                if (root( i ) == first)
                {
                    m_BatchVertices[i].m_U1 = u;
                    m_BatchVertices[i].m_V1 = v;
                }
        }
        m_GaugeDraw = 1;
    }

    // Car draws have no wet road and no snow, the shader takes these places for the instruments (shaders_scene.h).
    void Driver::GaugeConstants( DrawConstants & constants ) const
    {
        constants.m_Wet[1] = -static_cast<float>(m_GaugeDraw);
        constants.m_Wet[3] = m_ConfigInstrumentGlow * m_GaugeLevel;
        for (int c = 0; c < 3; ++c)
            constants.m_Weather2[1 + c] = static_cast<float>((m_ConfigInstrumentGlowColour >> (16 - c * 8)) & 0xFF) / 255.0f;
    }
}
