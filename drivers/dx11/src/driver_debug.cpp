// driver_debug.cpp – Debug and measuring code: trace, pixel probe, smoke panel, frame log key, measure logs.
// Part of the Driver class (driver.h); shared helpers are in driver_internal.h.

#include "driver_internal.h"

namespace dx11z
{
    void Driver::Trace(
        const char * format,
        ...
    )
    {
        if (m_TraceLines <= 0)
            return;

        --m_TraceLines;
        char buffer[512];
        va_list args;
        va_start( args, format );
        std::vsnprintf( buffer, sizeof( buffer ), format, args );
        va_end( args );
        Log( "[%u] %s", m_FlipCount, buffer );
    }

    void Driver::ProbeBatch()
    {
        const auto & render = m_D3D.m_Render;

        if (m_BatchPrimitive != Primitive::TRIANGLES || m_ProbeX < 0.0f)
            return;
        // Draws without depth test count in the list (B32: sky, overlays), not for the distance.
        const bool depth = render[rs::ZENABLE] != 0;

        const float px = m_ProbeX;
        const float py = m_ProbeY;

        for (std::size_t i = 0; i + 2 < m_BatchIndices.size(); i += 3)
        {
            const TlVertex & a = m_BatchVertices[m_BatchIndices[i]];
            const TlVertex & b = m_BatchVertices[m_BatchIndices[i + 1]];
            const TlVertex & c = m_BatchVertices[m_BatchIndices[i + 2]];

            if ((px < a.m_X && px < b.m_X && px < c.m_X) || (px > a.m_X && px > b.m_X && px > c.m_X) ||
                (py < a.m_Y && py < b.m_Y && py < c.m_Y) || (py > a.m_Y && py > b.m_Y && py > c.m_Y))
                continue;

            const float d = (b.m_Y - c.m_Y) * (a.m_X - c.m_X) + (c.m_X - b.m_X) * (a.m_Y - c.m_Y);
            if (std::fabs( d ) < 1e-6f)
                continue;

            const float l1 = ((b.m_Y - c.m_Y) * (px - c.m_X) + (c.m_X - b.m_X) * (py - c.m_Y)) / d;
            const float l2 = ((c.m_Y - a.m_Y) * (px - c.m_X) + (a.m_X - c.m_X) * (py - c.m_Y)) / d;
            const float l3 = 1.0f - l1 - l2;
            if (l1 < 0.0f || l2 < 0.0f || l3 < 0.0f)
                continue;

            // rhw is linear in screen space, the largest is the nearest surface.
            const float rhw = l1 * a.m_Rhw + l2 * b.m_Rhw + l3 * c.m_Rhw;
            if (depth && rhw > m_ProbeBest)
                m_ProbeBest = rhw;
            if (m_ProbeHits.size() < 160)
            {
                const auto mix = [&]( int shift, std::uint32_t ca, std::uint32_t cb, std::uint32_t cc )
                {
                    const float v = l1 * static_cast<float>((ca >> shift) & 0xFF) + l2 * static_cast<float>((cb >> shift) & 0xFF) +
                        l3 * static_cast<float>((cc >> shift) & 0xFF);
                    return static_cast<std::uint32_t>(std::clamp( v + 0.5f, 0.0f, 255.0f ));
                };
                ProbeHit hit;
                hit.m_Rhw = rhw;
                hit.m_Hash = m_Bound[0] != nullptr ? m_Bound[0]->m_Hash : 0;
                hit.m_AlphaMid = m_Bound[0] != nullptr && m_Bound[0]->m_Translucent ? m_Bound[0]->m_AlphaMid : 0.0f;
                hit.m_Blend = render[rs::ALPHABLENDENABLE] != 0 ? 1 : 0;
                hit.m_Source = static_cast<std::uint8_t>(render[rs::SRCBLEND]);
                hit.m_Destination = static_cast<std::uint8_t>(render[rs::DESTBLEND]);
                hit.m_DepthWrite = render[rs::ZWRITEENABLE] != 0 ? 1 : 0;
                hit.m_Water = IsWaterTexture() ? 1 : 0;
                hit.m_Shore = m_Bound[0] != nullptr &&
                    std::find( m_ConfigShoreTextures.begin(), m_ConfigShoreTextures.end(), m_Bound[0]->m_Hash ) != m_ConfigShoreTextures.end() ? 1 : 0;
                hit.m_Sky = BatchIsSky() ? 1 : 0;
                hit.m_ZEnable = depth ? 1 : 0;
                hit.m_ZFunc = static_cast<std::uint8_t>(render[rs::ZFUNC]);
                hit.m_Z = l1 * a.m_Z + l2 * b.m_Z + l3 * c.m_Z;
                hit.m_Diffuse = (mix( 24, a.m_Diffuse, b.m_Diffuse, c.m_Diffuse ) << 24) | (mix( 16, a.m_Diffuse, b.m_Diffuse, c.m_Diffuse ) << 16) |
                    (mix( 8, a.m_Diffuse, b.m_Diffuse, c.m_Diffuse ) << 8) | mix( 0, a.m_Diffuse, b.m_Diffuse, c.m_Diffuse );
                hit.m_Fog = render[rs::FOGENABLE] != 0 ? 1 : 0;
                hit.m_FogFactor = static_cast<std::uint8_t>(mix( 24, a.m_Specular, b.m_Specular, c.m_Specular ));
                hit.m_FogColour = static_cast<std::uint32_t>(render[rs::FOGCOLOR]) & 0xFFFFFFu;
                hit.m_SkyEdge = static_cast<std::uint8_t>(m_SkyEdgeState);
                hit.m_Vertices = static_cast<std::uint32_t>(m_BatchVertices.size());
                hit.m_CarMask = m_CarLodMask;
                hit.m_CarPart = m_CarPart;
                hit.m_AlphaMin = m_Bound[0] != nullptr ? m_Bound[0]->m_AlphaMin : 255;
                hit.m_Translucent = m_Bound[0] != nullptr && m_Bound[0]->m_Translucent ? 1 : 0;
                m_ProbeHits.push_back( hit );
            }
            break; // one hit per draw is enough
        }
    }

    void Driver::ProbeFlip()
    {
        if (m_ProbeKey != 0)
        {
            const bool down = ::GetForegroundWindow() == m_Window && (::GetAsyncKeyState( m_ProbeKey ) & 0x8000) != 0;
            if (down && !m_ProbeKeyDown)
            {
                m_ProbeOn = !m_ProbeOn;
                Log( "Distance probe %s", m_ProbeOn ? "on" : "off" );
            }
            m_ProbeKeyDown = down;
        }

        m_ProbeShown = m_ProbeBest;
        m_ProbeBest = 0.0f;
        // Once a second: the draws under the probe, in drawing order (shore textures for '[Water] ShoreTextures').
        if (m_ProbeOn && !m_ProbeHits.empty() && ::GetTickCount64() - m_ProbeLogTick >= 1000)
        {
            m_ProbeLogTick = ::GetTickCount64();
            Log( "Distance probe draws (%zu) at %.0f %.0f, in drawing order:", m_ProbeHits.size(), m_ProbeX, m_ProbeY );
            for (const ProbeHit & hit : m_ProbeHits)
            {
                Log( "  %08X d %.1f %s%s%sblend %u %u/%u zw %u alpha mid %.2f | z %.4f ztest %u func %u, ARGB %08X, fog %u factor %u "
                    "colour %06X, %u vertices, sky edge state %u",
                    hit.m_Hash, hit.m_Rhw > 0.0f ? 1.0f / hit.m_Rhw : 0.0f, hit.m_Sky ? "SKY " : "", hit.m_Water ? "water " : "",
                    hit.m_Shore ? "shore " : "", hit.m_Blend, hit.m_Source, hit.m_Destination, hit.m_DepthWrite, hit.m_AlphaMid, hit.m_Z,
                    hit.m_ZEnable, hit.m_ZFunc, hit.m_Diffuse, hit.m_Fog, hit.m_FogFactor, hit.m_FogColour, hit.m_Vertices, hit.m_SkyEdge );
                // B36: car draws, what the reflections made of them. The paint is cut where texel alpha x vertex alpha is
                // under the glass reference (0.95 for blended paint).
                if (hit.m_CarMask != 0)
                    Log( "    car pass %02X part %d/%d, texture alpha min %u%s: %s, glass ref %.2f", hit.m_CarMask,
                        hit.m_CarPart >= 0 ? hit.m_CarPart >> 8 : -1, hit.m_CarPart >= 0 ? hit.m_CarPart & 0xFF : -1, hit.m_AlphaMin,
                        hit.m_Translucent ? " translucent" : "", hit.m_CarOutcome != nullptr ? hit.m_CarOutcome : "not looked at",
                        hit.m_CarGlassRef );
                if (hit.m_CarMask != 0 && hit.m_CarDetail[0] != 0)
                    Log( "      %s", hit.m_CarDetail );
            }
        }
        m_ProbeHits.clear();
        m_ProbeX = -1.0f;
        m_ProbeY = -1.0f;

        if (!m_ProbeOn || m_RenderWidth <= 0 || m_RenderHeight <= 0)
            return;

        POINT cursor = {};
        if (!::GetCursorPos( &cursor ) || !::ScreenToClient( m_Window, &cursor ))
            return;

        // Same fit as PresentFront: the frame sits centred in the back buffer.
        const float scale = std::min( static_cast<float>(m_BackBufferWidth) / static_cast<float>(m_RenderWidth),
            static_cast<float>(m_BackBufferHeight) / static_cast<float>(m_RenderHeight) );
        const float width = std::round( static_cast<float>(m_RenderWidth) * scale );
        const float height = std::round( static_cast<float>(m_RenderHeight) * scale );
        const float left = std::floor( (static_cast<float>(m_BackBufferWidth) - width) * 0.5f );
        const float top = std::floor( (static_cast<float>(m_BackBufferHeight) - height) * 0.5f );

        m_ProbeCursorX = cursor.x;
        m_ProbeCursorY = cursor.y;
        m_ProbeX = (static_cast<float>(cursor.x) + 0.5f - left) / width * static_cast<float>(m_Width);
        m_ProbeY = (static_cast<float>(cursor.y) + 0.5f - top) / height * static_cast<float>(m_Height);
    }

    void Driver::DrawProbe()
    {
        ID3D11DeviceContext1 * context = nullptr;
        if (FAILED( m_Context->QueryInterface( __uuidof(ID3D11DeviceContext1), reinterpret_cast<void **>(&context) ) ) || !context)
            return;

        std::vector<D3D11_RECT> dark;
        std::vector<D3D11_RECT> light;
        const auto add = [&]( std::vector<D3D11_RECT> & list, int l, int t, int r, int b )
        {
            l = std::max( l, 0 );
            t = std::max( t, 0 );
            r = std::min( r, static_cast<int>(m_BackBufferWidth) );
            b = std::min( b, static_cast<int>(m_BackBufferHeight) );
            if (r > l && b > t)
                list.push_back( { l, t, r, b } );
        };

        const int unit = std::max( 2, static_cast<int>(m_BackBufferHeight) / 360 );
        const int x = m_ProbeCursorX;
        const int y = m_ProbeCursorY;

        // Cross, yellow with a dark rim.
        const int gap = 2 * unit;
        const int arm = 7 * unit;
        const int half = std::max( 1, unit / 2 );
        add( dark, x - arm - 1, y - half - 1, x - gap + 1, y + half + 1 );
        add( dark, x + gap - 1, y - half - 1, x + arm + 1, y + half + 1 );
        add( dark, x - half - 1, y - arm - 1, x + half + 1, y - gap + 1 );
        add( dark, x - half - 1, y + gap - 1, x + half + 1, y + arm + 1 );
        add( light, x - arm, y - half, x - gap, y + half );
        add( light, x + gap, y - half, x + arm, y + half );
        add( light, x - half, y - arm, x + half, y - gap );
        add( light, x - half, y + gap, x + half, y + arm );

        // Distance as seven segment digits beside the cross.
        char text[16] = "---";
        if (m_ProbeShown > 0.0f)
        {
            const float metres = 1.0f / m_ProbeShown;
            std::snprintf( text, sizeof( text ), metres < 100.0f ? "%.1f" : "%.0f", metres );
        }

        static const std::uint8_t segments[10] = { 0x3F, 0x06, 0x5B, 0x4F, 0x66, 0x6D, 0x7D, 0x07, 0x7F, 0x6F };
        const int t = unit;
        const int len = 4 * unit;
        const int digit_width = len + 2 * t;
        const int digit_height = 2 * len + 3 * t;
        const int step = digit_width + 2 * unit;
        const int text_x = x + arm + 2 * unit;
        const int text_y = y + gap;

        int width = 0;
        for (const char * c = text; *c; ++c)
            width += *c == '.' ? 2 * t + unit : step;
        add( dark, text_x - unit, text_y - unit, text_x + width + unit, text_y + digit_height + unit );

        int cx = text_x;
        for (const char * c = text; *c; ++c)
        {
            if (*c == '.')
            {
                add( light, cx, text_y + digit_height - t, cx + t, text_y + digit_height );
                cx += 2 * t + unit;
                continue;
            }

            const std::uint8_t mask = *c == '-' ? 0x40 : (*c >= '0' && *c <= '9' ? segments[*c - '0'] : 0);
            const int l = cx;
            const int top = text_y;
            if (mask & 0x01) add( light, l + t, top, l + t + len, top + t );
            if (mask & 0x02) add( light, l + t + len, top + t, l + 2 * t + len, top + t + len );
            if (mask & 0x04) add( light, l + t + len, top + 2 * t + len, l + 2 * t + len, top + 2 * t + 2 * len );
            if (mask & 0x08) add( light, l + t, top + 2 * t + 2 * len, l + t + len, top + 3 * t + 2 * len );
            if (mask & 0x10) add( light, l, top + 2 * t + len, l + t, top + 2 * t + 2 * len );
            if (mask & 0x20) add( light, l, top + t, l + t, top + t + len );
            if (mask & 0x40) add( light, l + t, top + t + len, l + t + len, top + 2 * t + len );
            cx += step;
        }

        const float black[4] = { 0.0f, 0.0f, 0.0f, 1.0f };
        const float yellow[4] = { 1.0f, 0.9f, 0.2f, 1.0f };
        if (!dark.empty())
            context->ClearView( m_BackBufferView.Get(), black, dark.data(), static_cast<UINT>(dark.size()) );
        if (!light.empty())
            context->ClearView( m_BackBufferView.Get(), yellow, light.data(), static_cast<UINT>(light.size()) );
        context->Release();
    }

    // Tyre smoke panel ('[Debug] SmokeInfoKey' in lfsp.ini, values from LfspSmokeInfo): per wheel of the player's car a
    // row per value with the number, the range and a bar from minimum to maximum; red marks at the thresholds. Drawn
    // with ClearView rectangles into the back buffer like the distance probe, letters from a 5x7 pixel font.
    void Driver::DrawSmokeInfo()
    {
        static LfspExport<LfspSmokeInfoFn> info_export( "LfspSmokeInfo" );
        LfspSmokeInfoFn info_fn = nullptr;
        info_export.Get( info_fn );
        LfspSmokeInfoData info = {};
        if (info_fn == nullptr || info_fn( &info ) == 0 || info.version != 1)
            return;

        ID3D11DeviceContext1 * context = nullptr;
        if (FAILED( m_Context->QueryInterface( __uuidof(ID3D11DeviceContext1), reinterpret_cast<void **>(&context) ) ) || !context)
            return;

        enum Colour { BACK, TRACK, TEXT, DIM, MARK, HEAT, CORE, POWER, AMOUNT, PARTS, SLIDE, COOL, COUNT };
        static const float colours[COUNT][4] = {
            { 0.06f, 0.06f, 0.07f, 1.0f }, { 0.22f, 0.22f, 0.24f, 1.0f }, { 0.95f, 0.95f, 0.95f, 1.0f },
            { 0.55f, 0.55f, 0.58f, 1.0f }, { 1.0f, 0.15f, 0.12f, 1.0f },  { 1.0f, 0.55f, 0.15f, 1.0f },
            { 0.75f, 0.35f, 0.15f, 1.0f }, { 0.35f, 0.85f, 0.3f, 1.0f },  { 0.9f, 0.9f, 0.9f, 1.0f },
            { 1.0f, 0.85f, 0.2f, 1.0f },   { 0.3f, 0.8f, 1.0f, 1.0f },    { 0.55f, 0.6f, 0.95f, 1.0f } };
        std::vector<D3D11_RECT> rects[COUNT];
        const auto add = [&]( Colour c, int l, int t, int r, int b )
        {
            l = std::max( l, 0 );
            t = std::max( t, 0 );
            r = std::min( r, static_cast<int>(m_BackBufferWidth) );
            b = std::min( b, static_cast<int>(m_BackBufferHeight) );
            if (r > l && b > t)
                rects[c].push_back( { l, t, r, b } );
        };

        // 5x7 glyphs, bit 4 = left column.
        struct Glyph { char c; std::uint8_t rows[7]; };
        static const Glyph font[] = {
            { '0', { 0x0E, 0x11, 0x13, 0x15, 0x19, 0x11, 0x0E } }, { '1', { 0x04, 0x0C, 0x04, 0x04, 0x04, 0x04, 0x0E } },
            { '2', { 0x0E, 0x11, 0x01, 0x02, 0x04, 0x08, 0x1F } }, { '3', { 0x1F, 0x02, 0x04, 0x02, 0x01, 0x11, 0x0E } },
            { '4', { 0x02, 0x06, 0x0A, 0x12, 0x1F, 0x02, 0x02 } }, { '5', { 0x1F, 0x10, 0x1E, 0x01, 0x01, 0x11, 0x0E } },
            { '6', { 0x06, 0x08, 0x10, 0x1E, 0x11, 0x11, 0x0E } }, { '7', { 0x1F, 0x01, 0x02, 0x04, 0x08, 0x08, 0x08 } },
            { '8', { 0x0E, 0x11, 0x11, 0x0E, 0x11, 0x11, 0x0E } }, { '9', { 0x0E, 0x11, 0x11, 0x0F, 0x01, 0x02, 0x0C } },
            { 'A', { 0x0E, 0x11, 0x11, 0x1F, 0x11, 0x11, 0x11 } }, { 'B', { 0x1E, 0x11, 0x11, 0x1E, 0x11, 0x11, 0x1E } },
            { 'C', { 0x0E, 0x11, 0x10, 0x10, 0x10, 0x11, 0x0E } }, { 'D', { 0x1C, 0x12, 0x11, 0x11, 0x11, 0x12, 0x1C } },
            { 'E', { 0x1F, 0x10, 0x10, 0x1E, 0x10, 0x10, 0x1F } }, { 'F', { 0x1F, 0x10, 0x10, 0x1E, 0x10, 0x10, 0x10 } },
            { 'G', { 0x0E, 0x11, 0x10, 0x17, 0x11, 0x11, 0x0F } }, { 'H', { 0x11, 0x11, 0x11, 0x1F, 0x11, 0x11, 0x11 } },
            { 'I', { 0x0E, 0x04, 0x04, 0x04, 0x04, 0x04, 0x0E } }, { 'J', { 0x07, 0x02, 0x02, 0x02, 0x02, 0x12, 0x0C } },
            { 'K', { 0x11, 0x12, 0x14, 0x18, 0x14, 0x12, 0x11 } }, { 'L', { 0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x1F } },
            { 'M', { 0x11, 0x1B, 0x15, 0x15, 0x11, 0x11, 0x11 } }, { 'N', { 0x11, 0x11, 0x19, 0x15, 0x13, 0x11, 0x11 } },
            { 'O', { 0x0E, 0x11, 0x11, 0x11, 0x11, 0x11, 0x0E } }, { 'P', { 0x1E, 0x11, 0x11, 0x1E, 0x10, 0x10, 0x10 } },
            { 'Q', { 0x0E, 0x11, 0x11, 0x11, 0x15, 0x12, 0x0D } }, { 'R', { 0x1E, 0x11, 0x11, 0x1E, 0x14, 0x12, 0x11 } },
            { 'S', { 0x0F, 0x10, 0x10, 0x0E, 0x01, 0x01, 0x1E } }, { 'T', { 0x1F, 0x04, 0x04, 0x04, 0x04, 0x04, 0x04 } },
            { 'U', { 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x0E } }, { 'V', { 0x11, 0x11, 0x11, 0x11, 0x11, 0x0A, 0x04 } },
            { 'W', { 0x11, 0x11, 0x11, 0x15, 0x15, 0x15, 0x0A } }, { 'X', { 0x11, 0x11, 0x0A, 0x04, 0x0A, 0x11, 0x11 } },
            { 'Y', { 0x11, 0x11, 0x11, 0x0A, 0x04, 0x04, 0x04 } }, { 'Z', { 0x1F, 0x01, 0x02, 0x04, 0x08, 0x10, 0x1F } },
            { '.', { 0x00, 0x00, 0x00, 0x00, 0x00, 0x0C, 0x0C } }, { '-', { 0x00, 0x00, 0x00, 0x1F, 0x00, 0x00, 0x00 } },
            { '/', { 0x00, 0x01, 0x02, 0x04, 0x08, 0x10, 0x00 } }, { ':', { 0x00, 0x0C, 0x0C, 0x00, 0x0C, 0x0C, 0x00 } },
            { '%', { 0x18, 0x19, 0x02, 0x04, 0x08, 0x13, 0x03 } } };

        const int u = std::max( 1, static_cast<int>(m_BackBufferHeight) / 720 ); // font pixel
        const int advance = 6 * u;
        const int line = 10 * u;
        // Text, one rectangle per run of set pixels in a glyph row.
        const auto text = [&]( Colour c, int x, int y, const char * s )
        {
            for (; *s; ++s, x += advance)
            {
                const char ch = static_cast<char>(std::toupper( static_cast<unsigned char>(*s) ));
                const Glyph * g = nullptr;
                for (const Glyph & f : font)
                    if (f.c == ch)
                        g = &f;
                if (g == nullptr)
                    continue;
                for (int row = 0; row < 7; ++row)
                {
                    int col = 0;
                    while (col < 5)
                    {
                        if (!(g->rows[row] & (0x10 >> col)))
                        {
                            ++col;
                            continue;
                        }
                        const int start = col;
                        while (col < 5 && (g->rows[row] & (0x10 >> col)))
                            ++col;
                        add( c, x + start * u, y + row * u, x + col * u, y + (row + 1) * u );
                    }
                }
            }
        };

        // Column layout of a wheel block: label, value, minimum, bar, maximum.
        const int label_w = 10 * advance;
        const int value_w = 9 * advance;
        const int min_w = 5 * advance;
        const int bar_w = 90 * u;
        const int max_w = 5 * advance;
        const int block_w = label_w + value_w + min_w + bar_w + max_w;
        const int rows_per_block = 9;
        const int block_h = rows_per_block * line;
        const int x0 = 8 * u;
        const int y0 = 8 * u;
        const int gap = 8 * u;

        add( BACK, x0 - 4 * u, y0 - 4 * u, x0 + 2 * block_w + gap + 4 * u, y0 + line + 2 * block_h + gap + 2 * u );
        char buffer[64];
        std::snprintf( buffer, sizeof( buffer ), "REIFENRAUCH  TROCKEN %.2f  ANLAUF %.1f S", info.dry, info.rampTime );
        text( TEXT, x0, y0, buffer );

        const auto format_range = []( char * out, std::size_t size, float v )
        {
            std::snprintf( out, size, std::fabs( v ) < 10.0f && v != std::floor( v ) ? "%.1f" : "%.0f", v );
        };
        static const char * names[4] = { "VORN LINKS", "VORN RECHTS", "HINTEN LINKS", "HINTEN RECHTS" };
        for (int i = 0; i < 4; ++i)
        {
            const LfspSmokeWheel & w = info.wheel[i];
            const int bx = x0 + (i & 1) * (block_w + gap);
            int y = y0 + line + (i >> 1) * (block_h + gap);
            text( TEXT, bx, y, names[i] );
            y += line;

            // value row: label, number, range, bar with fill and marks
            const auto row = [&]( const char * label, const char * value, float lo, float hi, float v, Colour c,
                                  float mark1, float mark2, float mark3 )
            {
                text( DIM, bx, y, label );
                text( TEXT, bx + label_w, y, value );
                char range[16];
                format_range( range, sizeof( range ), lo );
                text( DIM, bx + label_w + value_w, y, range );
                format_range( range, sizeof( range ), hi );
                const int bar_x = bx + label_w + value_w + min_w;
                text( DIM, bar_x + bar_w + 2 * u, y, range );
                add( TRACK, bar_x, y + u, bar_x + bar_w, y + 6 * u );
                const float f = hi > lo ? std::clamp( (v - lo) / (hi - lo), 0.0f, 1.0f ) : 0.0f;
                add( c, bar_x, y + u, bar_x + static_cast<int>(std::round( f * static_cast<float>(bar_w) )), y + 6 * u );
                for (const float m : { mark1, mark2, mark3 })
                {
                    if (m > lo && m < hi)
                    {
                        const int mx = bar_x + static_cast<int>(std::round( (m - lo) / (hi - lo) * static_cast<float>(bar_w) ));
                        add( MARK, mx - std::max( 1, u / 2 ), y, mx + std::max( 1, u / 2 ), y + 7 * u );
                    }
                }
                y += line;
            };
            const float none = -1.0e9f;
            std::snprintf( buffer, sizeof( buffer ), "%.0f C", w.heat );
            row( "OBERFL", buffer, 20.0f, 330.0f, w.heat, HEAT, info.smokeTemp, info.fullTemp, none );
            std::snprintf( buffer, sizeof( buffer ), "%.0f C", w.core );
            row( "KERN", buffer, 20.0f, 330.0f, w.core, CORE, info.smokeTemp, info.fullTemp, none );
            const float power_max = std::max( 50.0f, 5.0f * info.fullPower );
            std::snprintf( buffer, sizeof( buffer ), "%.0f W/KG", w.power );
            row( "LEISTUNG", buffer, 0.0f, power_max, w.power, POWER, info.fullPower, none, none );
            std::snprintf( buffer, sizeof( buffer ), "%.2f/%.2f", w.amount, w.target );
            row( "MENGE/ZIEL", buffer, 0.0f, 1.0f, w.amount, AMOUNT, w.target, none, none );
            std::snprintf( buffer, sizeof( buffer ), "%d", w.particles );
            row( "TEILCHEN", buffer, 0.0f, static_cast<float>(std::max( 1, w.maxParticles )), static_cast<float>(w.particles), PARTS,
                 none, none, none );
            std::snprintf( buffer, sizeof( buffer ), "%.1f M/S", w.slideQ );
            row( "SCHLUPF Q", buffer, 0.0f, 30.0f, w.slideQ, SLIDE, none, none, none );
            std::snprintf( buffer, sizeof( buffer ), "%.1f M/S", w.slideL );
            row( "SCHLUPF L", buffer, 0.0f, 30.0f, w.slideL, SLIDE, none, none, none );
            std::snprintf( buffer, sizeof( buffer ), "%.1f S", w.coolTau );
            row( "KUEHLT", buffer, 0.0f, 10.0f, w.coolTau, COOL, none, none, none );
        }

        for (int c = 0; c < COUNT; ++c)
        {
            if (!rects[c].empty())
                context->ClearView( m_BackBufferView.Get(), colours[c], rects[c].data(), static_cast<UINT>(rects[c].size()) );
        }
        context->Release();
    }

    // '[Debug] FrameLogKey': the key starts and stops the frame log, at the next Present.
    void Driver::PollFrameLog()
    {
        if (m_FrameLogKey != 0)
        {
            const bool down = ::GetForegroundWindow() == m_Window && (::GetAsyncKeyState( m_FrameLogKey ) & 0x8000) != 0;
            if (down && !m_FrameLogKeyDown)
                m_FrameLogToggle = true;
            m_FrameLogKeyDown = down;
        }
        if (m_FrameLog.Recording() && m_ConfigFrameLogSeconds > 0 && m_FrameLog.Seconds() >= static_cast<double>(m_ConfigFrameLogSeconds))
            m_FrameLogToggle = true;
    }

    void Driver::StartFrameLog()
    {
        const std::size_t slash = m_LogPath.find_last_of( "\\/" );
        const std::string folder = slash != std::string::npos ? m_LogPath.substr( 0, slash + 1 ) : std::string();
        if (!m_FrameLog.Start( m_Device.Get(), m_Context.Get(), folder ))
        {
            Log( "Frame log: could not start (%s)", m_FrameLog.Path().c_str() );
            return;
        }
        Log( "Frame log: recording to %s%s", m_FrameLog.Path().c_str(), m_ConfigFrameLogSeconds > 0 ? " (stops by itself)" : "" );
        m_LastForeign = 0xFFFFFFFFu;
        if (m_ConfigFrameLogProfile)
        {
            const std::string & csv = m_FrameLog.Path();
            const std::string path = csv.substr( 0, csv.find_last_of( '.' ) ) + ".profile.txt";
            if (!m_CpuProfile.Start( path, m_FrameLog.SectionAddress(), reinterpret_cast<const int *>(0x0065B928) ))
                Log( "CPU profile: could not start, error %lu", ::GetLastError() );
        }
    }

    void Driver::StopFrameLog()
    {
        LogLines( m_CpuProfile.Stop() );
        LogLines( m_FrameLog.Stop() );
    }

    // While the frame log records, at the end of ApplyPipeline. Draws of other passes since the last call have bound
    // their own state: then nothing counts as set already.
    void Driver::CountStateCalls(
        const BoundState & bound
    )
    {
        FrameCounts & counts = m_FrameLog.Counts();
        const std::uint32_t foreign = counts.m_GpuCommands - counts.m_SceneDraws;
        const bool known = foreign == m_LastForeign;
        std::uint32_t same = 0;
        if (known)
        {
            const BoundState & last = m_LastBound;
            const auto equal = [&]( std::initializer_list<int> objects )
            {
                return std::all_of( objects.begin(), objects.end(), [&]( int i ) { return bound.m_Objects[i] == last.m_Objects[i]; } );
            };
            same += equal( { 0 } );                                                  // blend
            same += equal( { 1 } ) && bound.m_StencilRef == last.m_StencilRef;       // depth
            same += equal( { 2 } );                                                  // rasterizer
            same += std::memcmp( bound.m_Viewport, last.m_Viewport, sizeof( bound.m_Viewport ) ) == 0;
            same += std::memcmp( &bound.m_Scissor, &last.m_Scissor, sizeof( bound.m_Scissor ) ) == 0;
            same += equal( { 3, 4 } );                                               // render target, depth view
            same += 1;                                                               // input layout, never changes
            same += equal( { 5 } ) + equal( { 6 } );                                 // vertex and index buffer
            same += 1;                                                               // vertex shader, never changes
            same += equal( { 7 } );                                                  // pixel shader
            same += 2 * equal( { 8 } );                                              // constant buffer of both shaders
            same += equal( { 9, 10 } ) + equal( { 11, 12 } );                        // textures, samplers
            same += equal( { 13 } ) + 1 + equal( { 14 } );                           // head light map, its sampler, soft depth
        }
        counts.m_Sets += 18;
        counts.m_SetsSame += same;
        m_LastBound = bound;
        m_LastForeign = foreign;
    }

    // B40 measurement: seams of tiled menu pictures. Each textured 2D quad of the menus once per texture and rectangle.
    void Driver::MenuSpriteMeasure()
    {
        constexpr std::uintptr_t FRONT_END = 0x0065B928; // src/game/addresses.h
        if (*reinterpret_cast<const std::uint32_t *>(FRONT_END) == 0 || m_BatchPrimitive != Primitive::TRIANGLES)
            return;
        const Texture * texture = m_Bound[0] != nullptr ? m_Bound[0] : m_Bound[1];
        if (texture == nullptr || m_MenuSpriteLines >= 6000)
            return;

        if (m_MenuSpriteLines == 0)
            Log( "MenuSprite: game %dx%d render %dx%d scale %.4f %.4f", m_Width, m_Height, m_RenderWidth, m_RenderHeight, m_ScaleX, m_ScaleY );

        const auto & stage = m_D3D.m_Stage[static_cast<std::size_t>(texture->m_Stage)];
        const auto & render = m_D3D.m_Render;
        const std::size_t count = m_BatchVertices.size();
        // The menu sends a picture as two triangles of three corners each (six per picture).
        const std::size_t group = count % 6 == 0 ? 6 : count % 4 == 0 ? 4 : 3;
        for (std::size_t first = 0; first + group <= count; first += group)
        {
            float x0 = 1e30f, x1 = -1e30f, y0 = 1e30f, y1 = -1e30f, u0 = 1e30f, u1 = -1e30f, v0 = 1e30f, v1 = -1e30f;
            float u_left = 0.0f, v_top = 0.0f;
            for (std::size_t i = first; i < first + group; ++i)
            {
                const TlVertex & p = m_BatchVertices[i];
                if (p.m_X < x0) { x0 = p.m_X; u_left = p.m_U0; }
                if (p.m_Y < y0) { y0 = p.m_Y; v_top = p.m_V0; }
                x1 = std::max( x1, p.m_X );
                y1 = std::max( y1, p.m_Y );
                u0 = std::min( u0, p.m_U0 );
                u1 = std::max( u1, p.m_U0 );
                v0 = std::min( v0, p.m_V0 );
                v1 = std::max( v1, p.m_V0 );
            }
            const auto q = []( float f ) { return static_cast<std::uint64_t>(static_cast<std::int64_t>(std::lround( f * 8.0f )) & 0xFFFF); };
            const std::uint64_t key = static_cast<std::uint64_t>(texture->m_Hash) << 32 ^ q( x0 ) << 48 ^ q( y0 ) << 32 ^ q( x1 ) << 16 ^ q( y1 ) ^
                q( u0 * 256.0f ) << 8 ^ q( v1 * 256.0f ) << 24;
            if (!m_MenuSpriteSeen.insert( key ).second)
                continue;
            const float w = static_cast<float>(texture->m_Width), h = static_cast<float>(texture->m_Height);
            Log( "MenuSprite tex %08X %dx%d fmt %d st %d | addr %u/%u filt %u/%u/%u | blend %u %u/%u test %u | x %.3f..%.3f y %.3f..%.3f | "
                "texel u %.3f..%.3f v %.3f..%.3f | u@left %.3f v@top %.3f | clip %ld %ld %ld %ld | n %u",
                texture->m_Hash, texture->m_Width, texture->m_Height, texture->m_Format, texture->m_Stage, stage[tss::ADDRESSU], stage[tss::ADDRESSV],
                stage[tss::MAGFILTER], stage[tss::MINFILTER], stage[tss::MIPFILTER], render[rs::ALPHABLENDENABLE], render[rs::SRCBLEND],
                render[rs::DESTBLEND], render[rs::ALPHATESTENABLE], x0, x1, y0, y1, u0 * w, u1 * w, v0 * h, v1 * h, u_left * w, v_top * h,
                m_Clip.left, m_Clip.top, m_Clip.right, m_Clip.bottom, static_cast<unsigned>(group) );
            ++m_MenuSpriteLines;
        }
        MenuSpriteDump( texture );
    }

    void Driver::MenuSpriteDump(
        const Texture * texture
    )
    {
        if (texture == nullptr || !texture->m_Texture || !m_MenuSpriteDumped.insert( texture->m_Hash ).second)
            return;
        D3D11_TEXTURE2D_DESC desc = {};
        texture->m_Texture->GetDesc( &desc );
        if (desc.Format != DXGI_FORMAT_B8G8R8A8_UNORM)
        {
            Log( "MenuSprite dump %08X: format %d not dumped", texture->m_Hash, static_cast<int>(desc.Format) );
            return;
        }
        desc.MipLevels = 1;
        desc.ArraySize = 1;
        desc.Usage = D3D11_USAGE_STAGING;
        desc.BindFlags = 0;
        desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
        desc.MiscFlags = 0;
        ComPtr<ID3D11Texture2D> staging;
        if (FAILED( m_Device->CreateTexture2D( &desc, nullptr, staging.Put() ) ))
            return;
        GpuContext()->CopySubresourceRegion( staging.Get(), 0, 0, 0, 0, texture->m_Texture.Get(), 0, nullptr );
        D3D11_MAPPED_SUBRESOURCE mapped = {};
        if (FAILED( m_Context->Map( staging.Get(), 0, D3D11_MAP_READ, 0, &mapped ) ))
            return;
        char name[96] = {};
        std::snprintf( name, sizeof( name ), "drivers\\menu_%08X_%ux%u.tga", texture->m_Hash, desc.Width, desc.Height );
        if (FILE * file = std::fopen( name, "wb" ))
        {
            // Uncompressed 32 bit TGA, top-down (descriptor bit 5), 8 alpha bits.
            const std::uint8_t header[18] = { 0, 0, 2, 0, 0, 0, 0, 0, 0, 0, 0, 0, static_cast<std::uint8_t>(desc.Width & 0xFF),
                static_cast<std::uint8_t>(desc.Width >> 8), static_cast<std::uint8_t>(desc.Height & 0xFF), static_cast<std::uint8_t>(desc.Height >> 8),
                32, 0x28 };
            std::fwrite( header, 1, sizeof( header ), file );
            for (UINT y = 0; y < desc.Height; ++y)
                std::fwrite( static_cast<const std::uint8_t *>(mapped.pData) + static_cast<std::size_t>(y) * mapped.RowPitch, 4, desc.Width, file );
            std::fclose( file );
            Log( "MenuSprite dump %s", name );
        }
        m_Context->Unmap( staging.Get(), 0 );
    }

    void Driver::LogLampGlows()
    {
        if (!m_ConfigLampGlowMeasure)
            return;
        ++m_GlowWindowFrames;
        PollLampGlows();
        const std::uint64_t now = ::GetTickCount64();
        if (m_GlowLogTick == 0)
            m_GlowLogTick = now;
        if (now - m_GlowLogTick < 10000 || m_GlowLogLines >= 3000)
            return;
        m_GlowLogTick = now;

        if (m_GlowWindowGlows > 0)
        {
            Log( "Lamp glow B41a: %d frames, %.1f glows per frame, %d without vertex, %d keys twice before one queue end, %d probes "
                "not tested, %u queries pending, %u lamps known", m_GlowWindowFrames,
                static_cast<double>(m_GlowWindowGlows) / std::max( 1, m_GlowWindowFrames ), m_GlowWindowNoVertex, m_GlowWindowDupes,
                m_GlowWindowDropped, static_cast<unsigned>(m_GlowPending.size()), static_cast<unsigned>(m_GlowStats.size()) );
            ++m_GlowLogLines;
        }
        m_GlowWindowFrames = 0;
        m_GlowWindowGlows = 0;
        m_GlowWindowNoVertex = 0;
        m_GlowWindowDupes = 0;
        m_GlowWindowDropped = 0;

        // Most often drawn first, so the budget goes to the lamps in view.
        std::vector<std::pair<int, std::uint64_t>> order;
        for (const auto & item : m_GlowStats)
            if (item.second.m_Draws > 0)
                order.emplace_back( -item.second.m_Draws, item.first );
        std::sort( order.begin(), order.end() );
        for (const auto & item : order)
        {
            LampGlowStat & stat = m_GlowStats[item.second];
            const LampGlowProbe & first = stat.m_First;
            if (m_GlowLogLines >= 3000)
                break;
            if (!stat.m_Logged)
            {
                stat.m_Logged = true;
                Log( "Lamp glow B41a new: model %08X entry %08X call %08X lamp %d%s type %d flags %02X at %.3f %.3f %.3f strength %.2f, "
                    "%d vertices at the lamp depth + %d other, blend %u/%u zwrite %u zfunc %u, queue list %d",
                    first.m_Model, first.m_Entry, first.m_Site, first.m_Lamp, first.m_Mirror ? " (mirrored)" : "", first.m_Type, first.m_Flags,
                    first.m_Position[0], first.m_Position[1], first.m_Position[2], first.m_Strength, first.m_Count, first.m_Other,
                    first.m_Src, first.m_Dst, first.m_ZWrite, first.m_ZFunc, first.m_List );
                ++m_GlowLogLines;
            }
            double percent[LAMP_GLOW_SLOTS] = {};
            double share[LAMP_GLOW_SLOTS] = {};
            for (int slot = 0; slot < LAMP_GLOW_SLOTS; ++slot)
            {
                percent[slot] = stat.m_Tests[slot] > 0 ? 100.0 * stat.m_Visible[slot] / stat.m_Tests[slot] : -1.0;
                share[slot] = stat.m_Tests[slot] > 0 ? stat.m_Share[slot] / stat.m_Tests[slot] : -1.0;
            }
            Log( "Lamp glow B41a: model %08X lamp %d%s type %d: %d draws (%d main view), %.1f-%.1f m, shift %.2f-%.2f m | visible: game %.0f%%, "
                "lamp %.0f%%, 5 cm %.0f%%, 15 cm %.0f%%, 40 cm %.0f%% (share %.2f %.2f %.2f %.2f %.2f, %d tests)",
                first.m_Model, first.m_Lamp, first.m_Mirror ? " (mirrored)" : "", first.m_Type, stat.m_Draws, stat.m_MainTests,
                stat.m_DistMin, stat.m_DistMax, stat.m_ShiftMin, stat.m_ShiftMax, percent[0], percent[1], percent[2], percent[3], percent[4],
                share[0], share[1], share[2], share[3], share[4], stat.m_Tests[1] );
            ++m_GlowLogLines;
            if (m_GlowLogLines >= 3000)
                Log( "Lamp glow B41a: log budget of 3000 lines used up" );
        }
        for (auto & item : m_GlowStats)
        {
            LampGlowStat & stat = item.second;
            const LampGlowProbe first = stat.m_First;
            const bool logged = stat.m_Logged;
            stat = LampGlowStat();
            stat.m_First = first;
            stat.m_Logged = logged;
        }
    }

    void Driver::PrecipMeasureBatch()
    {
        PrecipStats & s = m_PrecipStats[m_PrecipMark - 1];
        const auto & render = m_D3D.m_Render;
        ++s.m_Draws;
        s.m_Vertices += m_BatchVertices.size();
        s.m_Indices += m_BatchIndices.size();
        const std::uint32_t hash = m_Bound[0] != nullptr ? static_cast<std::uint32_t>(m_Bound[0]->m_Hash) : 0u;
        bool known = false;
        for (int h = 0; h < s.m_HashCount; ++h)
            known = known || s.m_Hashes[h] == hash;
        if (!known && s.m_HashCount < 4)
            s.m_Hashes[s.m_HashCount++] = hash;
        s.m_Blend = render[rs::ALPHABLENDENABLE];
        s.m_Src = render[rs::SRCBLEND];
        s.m_Dst = render[rs::DESTBLEND];
        s.m_ZEnable = render[rs::ZENABLE];
        s.m_ZWrite = render[rs::ZWRITEENABLE];
        s.m_ZFunc = render[rs::ZFUNC];
        s.m_Cull = render[rs::CULLMODE];
        s.m_Fog = render[rs::FOGENABLE];
        s.m_QueueList = m_QueueList;
        s.m_Primitive = static_cast<int>(m_BatchPrimitive);
        for (const TlVertex & v : m_BatchVertices)
        {
            s.m_Box[0] = std::min( s.m_Box[0], v.m_X );
            s.m_Box[1] = std::min( s.m_Box[1], v.m_Y );
            s.m_Box[2] = std::max( s.m_Box[2], v.m_X );
            s.m_Box[3] = std::max( s.m_Box[3], v.m_Y );
            s.m_Rhw[0] = std::min( s.m_Rhw[0], v.m_Rhw );
            s.m_Rhw[1] = std::max( s.m_Rhw[1], v.m_Rhw );
            s.m_Z[0] = std::min( s.m_Z[0], v.m_Z );
            s.m_Z[1] = std::max( s.m_Z[1], v.m_Z );
        }
        if (!m_BatchVertices.empty())
            s.m_Diffuse = m_BatchVertices[0].m_Diffuse;
    }

    // Measurement for the tail lights (PLAN.md 11.5, doc/LICHT.md 9): the lamp table at [model + 0x2D4] of the
    // player's car, model = [car + 0x74C]. The light layer of the car model (0x0043D8C4) asks FUN_00443660 with the
    // lamp number of each lamp part; bytes 0 and 1 are the headlights. Logged on every change, at most 400 lines.
    void Driver::LogLampTable()
    {
        if (m_LampLines >= 400 || (m_FlipCount & 1) != 0)
            return;

        const std::uint32_t player = *reinterpret_cast<const std::uint32_t *>(0x0065741C);
        const std::uintptr_t car = RacerCar( player );
        std::uintptr_t model = 0;
        std::uintptr_t table = 0;
        std::uint8_t lamps[16] = {};
        if (car == 0 || !SafeCopy( reinterpret_cast<const void *>(car + 0x74C), &model, 4 ) || model == 0 ||
            !SafeCopy( reinterpret_cast<const void *>(model + 0x2D4), &table, 4 ) || table == 0 ||
            !SafeCopy( reinterpret_cast<const void *>(table), lamps, sizeof( lamps ) ))
            return;

        if (car == m_LampCar && std::memcmp( lamps, m_LampBytes.data(), sizeof( lamps ) ) == 0)
            return;

        m_LampCar = car;
        std::memcpy( m_LampBytes.data(), lamps, sizeof( lamps ) );
        ++m_LampLines;
        Log( "Lamps: player car %08X model %08X table %08X: %02X %02X %02X %02X %02X %02X %02X %02X | %02X %02X %02X %02X %02X %02X %02X %02X "
            "(night flag %u, frame %u)", static_cast<unsigned>(car), static_cast<unsigned>(model), static_cast<unsigned>(table), lamps[0], lamps[1],
            lamps[2], lamps[3], lamps[4], lamps[5], lamps[6], lamps[7], lamps[8], lamps[9], lamps[10], lamps[11], lamps[12], lamps[13], lamps[14],
            lamps[15], static_cast<unsigned>(*reinterpret_cast<const std::uint16_t *>(0x00628A28)), m_FlipCount );
    }

    void Driver::CarReflReport()
    {
        const ULONGLONG now = ::GetTickCount64();
        if (now < m_CarReflNextReport)
            return;
        const bool first = m_CarReflNextReport == 0;
        m_CarReflNextReport = now + 10000;
        if (first || m_CarReflLodCalls == 0)
            return;

        Log( "Car reflections report: %llu frames with car parts, %llu part draws, %llu batches without camera, frame copy %s",
            static_cast<unsigned long long>(m_CarReflFrames), static_cast<unsigned long long>(m_CarReflLodCalls),
            static_cast<unsigned long long>(m_CarReflNoCamera), m_CarReflSourceValid ? "ok" : "missing" );
        Log( "  collected: %llu reflected batches in %llu draws; corner groups kept %llu, built anew %llu (%zu parts kept)",
            static_cast<unsigned long long>(m_CarReflPendingParts), static_cast<unsigned long long>(m_CarReflPendingDraws),
            static_cast<unsigned long long>(m_CarReflWeldHits), static_cast<unsigned long long>(m_CarReflWeldMisses), m_CarReflWeldCache.size() );
        if (m_ConfigCarReflObjectNormals != 0)
            Log( "  object normals (9.15e): %llu batches from the part cache, %llu built; oriented by culling %llu, by the centre %llu, "
                "mixed winding %llu (turned per face); drawn faces against the sign %llu of %llu; seam corners %llu",
                static_cast<unsigned long long>(m_CarReflObjCached), static_cast<unsigned long long>(m_CarReflObjBuilt),
                static_cast<unsigned long long>(m_CarReflOrientCull), static_cast<unsigned long long>(m_CarReflOrientCentre),
                static_cast<unsigned long long>(m_CarReflOrientMixed), static_cast<unsigned long long>(m_CarReflOrientAgainst),
                static_cast<unsigned long long>(m_CarReflOrientVisible), static_cast<unsigned long long>(m_CarReflSeamCorners) );
        Log( "  corner groups built anew because: no entry %llu, test corners failed %llu; old entries dropped %llu, cache emptied %llu times",
            static_cast<unsigned long long>(m_CarReflWeldNew), static_cast<unsigned long long>(m_CarReflWeldFailed),
            static_cast<unsigned long long>(m_CarReflWeldEvicted), static_cast<unsigned long long>(m_CarReflWeldClears) );
        m_CarReflWeldNew = m_CarReflWeldFailed = m_CarReflWeldClears = m_CarReflWeldEvicted = 0;
        m_CarReflObjCached = m_CarReflObjBuilt = 0;
        m_CarReflOrientCull = m_CarReflOrientCentre = m_CarReflOrientMixed = 0;
        m_CarReflOrientVisible = m_CarReflOrientAgainst = m_CarReflSeamCorners = 0;
        m_CarReflPendingParts = 0;
        m_CarReflPendingDraws = 0;
        m_CarReflWeldHits = 0;
        m_CarReflWeldMisses = 0;
        for (auto & [mask, stats] : m_CarReflStats)
        {
            Log( "  pass %02X: %llu reflected (%llu triangles), %llu blended left out, %llu skipped by texture, %llu matte parts, "
                "%llu matte triangles of paint textures", mask,
                static_cast<unsigned long long>(stats.m_Drawn), static_cast<unsigned long long>(stats.m_Triangles),
                static_cast<unsigned long long>(stats.m_Blended), static_cast<unsigned long long>(stats.m_Skipped),
                static_cast<unsigned long long>(stats.m_Matte), static_cast<unsigned long long>(stats.m_MatteTriangles) );
            stats = {};
        }
        m_CarReflFrames = 0;
        m_CarReflLodCalls = 0;
        m_CarReflNoCamera = 0;
    }
}
