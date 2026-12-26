// driver_state.cpp – D3D7 render states of the game and the state cache.
// Part of the Driver class (driver.h); shared helpers are in driver_internal.h.

#include "driver_internal.h"

namespace dx11z
{
    // States.

    void Driver::StoreState(
        std::uint32_t id,
        std::uint32_t value
    )
    {
        const std::uint32_t stage = (id >> 16) & 7;
        m_StateStore[id & 0xFFFF][stage] = value;
    }

    std::intptr_t Driver::GetState(
        std::uint32_t id
    )
    {
        const auto it = m_StateStore.find( id & 0xFFFF );

        if (it == m_StateStore.end())
            return 0;

        return static_cast<std::intptr_t>(it->second[(id >> 16) & 7]);
    }

    void Driver::SetTextureStageMode(
        int stage,
        std::uint32_t mode
    )
    {
        auto & s = m_D3D.m_Stage[static_cast<std::size_t>(stage)];
        const std::uint32_t current_or_diffuse = stage == 0 ? ta::DIFFUSE : ta::CURRENT;

        auto standard = [&] ( std::uint32_t color_op, std::uint32_t alpha_op )
        {
            s[tss::COLORARG1] = ta::TEXTURE;
            s[tss::COLORARG2] = ta::CURRENT;
            s[tss::COLOROP] = color_op;
            s[tss::ALPHAOP] = alpha_op;
            s[tss::ALPHAARG1] = ta::TEXTURE;
            s[tss::ALPHAARG2] = current_or_diffuse;
        };

        switch (mode)
        {
            case 0:
            case 8:
                if (stage == 0)
                {
                    s[tss::COLOROP] = top::MODULATE;
                    s[tss::COLORARG1] = ta::TEXTURE;
                    s[tss::COLORARG2] = ta::DIFFUSE;
                    s[tss::ALPHAOP] = top::MODULATE;
                    s[tss::ALPHAARG1] = ta::TEXTURE;
                    s[tss::ALPHAARG2] = ta::DIFFUSE;
                }
                else if (mode == 0)
                {
                    s[tss::COLOROP] = top::DISABLE;
                    s[tss::ALPHAOP] = top::DISABLE;
                }
                else
                {
                    s[tss::COLORARG1] = ta::TEXTURE;
                    s[tss::COLORARG2] = ta::CURRENT;
                    s[tss::ALPHAARG1] = ta::TEXTURE;
                    s[tss::ALPHAARG2] = ta::CURRENT;
                    s[tss::COLOROP] = top::BLENDTEXTUREALPHA;
                    s[tss::ALPHAOP] = top::DISABLE;
                }
                break;

            case 1:
                standard( top::ADD, top::ADD );
                break;

            case 2:
                standard( top::DISABLE, top::DISABLE );
                break;

            case 3:
                standard( top::MODULATE, top::MODULATE );
                break;

            case 4:
                standard( top::SUBTRACT, top::SELECTARG1 );
                break;

            case 5:
                standard( top::SELECTARG2, top::ADDSIGNED );
                s[tss::ALPHAARG1] = ta::TEXTURE | ta::COMPLEMENT;
                s[tss::ALPHAARG2] = ta::CURRENT;
                break;

            case 6:
                standard( top::MODULATE2X, top::MODULATE2X );
                break;

            case 7:
                standard( top::MODULATE4X, top::MODULATE4X );
                break;

            case 0x61:
                standard( top::ADDSIGNED, top::ADDSIGNED );
                break;

            case 0x62:
                standard( top::ADD, top::BLENDFACTORALPHA );
                s[tss::ALPHAARG2] = ta::TFACTOR;
                break;

            case 0x63:
                standard( top::BLENDFACTORALPHA, top::SELECTARG1 );
                break;

            default:
                break;
        }
    }

    std::intptr_t Driver::SetState(
        std::uint32_t id,
        std::uintptr_t value
    )
    {
        const std::uint32_t state = id & 0xFFFF;
        const int stage = std::min<int>( static_cast<int>((id >> 16) & 7), MAX_STAGES - 1 );
        const std::uint32_t v = static_cast<std::uint32_t>(value);

        auto & render = m_D3D.m_Render;
        auto & tex_stage = m_D3D.m_Stage[static_cast<std::size_t>(stage)];

        std::intptr_t result = 1;
        const bool cached = state < STATE_CACHE_STATES && IsCachedState( state );

        // Render states ignore the stage bits, texture stage states use the clamped stage, so two
        // ids that write the same value share one cache entry.
        const std::size_t cache_slot = static_cast<std::size_t>(state) * 8 + (IsStageState( state ) ? static_cast<std::size_t>(stage) : 0);

        // The game sets the same states again for every mesh. A value that is already in effect
        // changes nothing, so the batch goes on instead of ending in a separate draw.
        if (cached && m_StateCacheGeneration[cache_slot] == m_StateGeneration && m_StateCacheValue[cache_slot] == v)
        {
            return 1;
        }

        // State changes end the current batch, as dx7z does before every render state call.
        Flush();

        switch (state)
        {
            case 1:
                return SetTexture( value );

            case 2:
                if (v == 0)
                {
                    render[rs::CULLMODE] = 1;
                }
                else if (v == 2)
                {
                    render[rs::CULLMODE] = 2;
                }
                else if (v == 1)
                {
                    render[rs::CULLMODE] = 3;
                }
                else
                {
                    return 0;
                }
                break;

            case 3:
                m_BackgroundColor = v;
                break;

            case 4:
                if (v == 0)
                {
                    render[rs::ZWRITEENABLE] = 0;
                    render[rs::ZENABLE] = 0;
                    render[rs::ZFUNC] = 8;
                }
                else if (v == 1 || v == 2)
                {
                    render[rs::ZENABLE] = 1;
                    render[rs::ZWRITEENABLE] = 1;

                    const std::intptr_t stored = GetState( 0x28 );
                    render[rs::ZFUNC] = static_cast<std::uint32_t>(stored) + 1;
                }
                else
                {
                    return 0;
                }
                break;

            case 5:
                render[rs::DITHERENABLE] = v != 0;
                break;

            case 6:
                if (v == 0)
                {
                    render[rs::SHADEMODE] = 1;
                    render[rs::SPECULARENABLE] = 0;
                    m_WhiteDiffuse = true;
                }
                else if (v == 1 || v == 2)
                {
                    render[rs::SHADEMODE] = 2;
                    render[rs::SPECULARENABLE] = v == 2;
                    m_WhiteDiffuse = false;
                }
                else
                {
                    return 0;
                }
                break;

            case 7:
                if (v == 0)
                {
                    tex_stage[tss::MAGFILTER] = 1;
                    tex_stage[tss::MINFILTER] = 1;
                }
                else if (v == 1)
                {
                    tex_stage[tss::MAGFILTER] = 2;
                    tex_stage[tss::MINFILTER] = 2;
                }
                else if (v == 2)
                {
                    tex_stage[tss::MAGFILTER] = 5;
                    tex_stage[tss::MINFILTER] = 3;
                }
                else
                {
                    return 0;
                }
                break;

            case 8:
                tex_stage[tss::MIPMAPLODBIAS] = v;
                break;

            case 9:
                render[rs::ANTIALIAS] = v >= 2 ? 2 : 0;
                break;

            case 0x0A:
                if (v == 0)
                {
                    render[rs::ALPHABLENDENABLE] = 0;
                }
                else if (v == 2)
                {
                    render[rs::ALPHABLENDENABLE] = 1;
                }
                else
                {
                    return 0;
                }
                break;

            case 0x0B:
                if (v == 0)
                {
                    tex_stage[tss::MIPFILTER] = 1;
                }
                else if (v == 1)
                {
                    tex_stage[tss::MIPFILTER] = 2;
                }
                else if (v == 3)
                {
                    tex_stage[tss::MIPFILTER] = 3;
                }
                else
                {
                    return 0;
                }
                break;

            case 0x0C:
            case 0x10:
            case 0x11:
            case 0x31:
            case 0x32:
            case 0x33:
                return 0;

            case 0x0D:
            {
                const std::uint32_t address = v == 0 ? 3u : (v == 1 ? 1u : (v == 2 ? 2u : 0u));

                if (address == 0)
                {
                    return 0;
                }

                tex_stage[tss::ADDRESSU] = address;
                tex_stage[tss::ADDRESSV] = address;
                break;
            }

            case 0x0E:
                if (v == 0 || (v & 0xFFFFF000u) != 0)
                {
                    render[rs::FOGDENSITY] = v;
                }
                else
                {
                    render[rs::FOGDENSITY] = AsBits( 1.0f / static_cast<float>(v) );
                }
                break;

            case 0x0F:
                render[rs::FOGCOLOR] = v & 0xFFFFFF;
                break;

            case 0x12:
                m_Windowed = v != 0;
                break;

            case 0x13:
                if (value == 0)
                {
                    m_Callbacks.fill( 0 );
                }
                else
                {
                    std::memcpy( m_Callbacks.data(), reinterpret_cast<const void *>(value), sizeof( m_Callbacks ) );
                }
                break;

            case 0x14:
            case 0x69:
                if (value != 0)
                {
                    // Linear interpolation of the game table over z, stored inverted as in dx7z
                    const auto * table = reinterpret_cast<const std::uint8_t *>(value);

                    for (int i = 0; i < 256; ++i)
                    {
                        m_FogTable[static_cast<std::size_t>( i )] = static_cast<std::uint8_t>( 255 - table[i] );
                    }

                    render[rs::FOGTABLEMODE] = 0;
                    m_FogTableActive = true;
                }
                break;

            case 0x15:
                if (v == 4 || v == 8 || v == 2)
                {
                    m_FogTableActive = false;
                    render[rs::FOGTABLEMODE] = v == 4 ? 1u : (v == 8 ? 2u : 3u);
                    render[rs::FOGVERTEXMODE] = 0;

                    if (v == 2)
                    {
                        render[rs::FOGSTART] = AsBits( 0.0f );
                        render[rs::FOGEND] = AsBits( 1.0f );
                    }
                }
                else if (v == 0)
                {
                    render[rs::FOGENABLE] = 0;
                }
                else if (v == 1)
                {
                    render[rs::FOGENABLE] = 1;
                }
                else
                {
                    return 0;
                }
                break;

            case 0x16:
            case 0x17:
                break;

            case 0x18:
            case 0x66:
                if (m_LoggedDepthBias.size() < 64 && m_LoggedDepthBias.insert( static_cast<std::int32_t>(v) ).second)
                    Log( "Depth bias %d (state 0x%X) first used", static_cast<std::int32_t>(v), state );
                m_DepthBias = m_ConfigTestNoZBias ? 0.0f : static_cast<float>(static_cast<std::int32_t>(v)) * DEPTH_BIAS_UNIT;
                break;

            case 0x19:
                m_Window = reinterpret_cast<HWND>(value);
                break;

            case 0x23:
                result = 1;
                break;

            case 0x24:
                if (v == 0)
                {
                    render[rs::ALPHATESTENABLE] = 0;
                    render[rs::ALPHAFUNC] = 8;
                }
                else
                {
                    const std::intptr_t func = GetState( 0x40 );
                    render[rs::ALPHATESTENABLE] = 1;
                    render[rs::ALPHAFUNC] = m_StateStore.count( 0x40 ) != 0 ? static_cast<std::uint32_t>(func) + 1 : 5u;
                    render[rs::ALPHAREF] = v;
                }
                break;

            case 0x3F:
                // Guard band (FUN_00549220 reads floats at +4 and +0xC and wants both above 1.5 x the screen):
                // with it the game sends triangles across the screen edge whole instead of cutting them on the CPU,
                // D3D11 clips them. Needed for the water reflection (B15) of objects partly off screen.
                if (m_ConfigGuardBand && value != 0)
                {
                    float * guard = reinterpret_cast<float *>(value);
                    guard[0] = -32768.0f;
                    guard[1] = 32768.0f;
                    guard[2] = -32768.0f;
                    guard[3] = 32768.0f;
                    Log( "Guard band reported to the game" );
                    return 1;
                }
                return 0;

            case 0x25:
            case 0x26:
            case 0x193:
                // No callback timer, no DirectDraw object, no D3D7 caps.
                return 0;

            case 0x28:
                if (v > 7)
                {
                    return 1;
                }
                render[rs::ZFUNC] = v + 1;
                break;

            case 0x29:
                SetTextureStageMode( stage, v );
                break;

            case 0x2A:
                m_TwoUvSets = v != 0;
                break;

            case 0x2E:
            case 0x65:
            {
                float brightness = AsFloat( v );

                if (!(brightness > 0.0f))
                    brightness = 0.0f;

                m_Brightness = std::min( brightness, 4.0f );
                break;
            }

            case 0x2F:
                render[rs::STENCILENABLE] = v != 0;
                break;

            case 0x30:
                if (v > 7)
                    return 1;

                render[rs::STENCILFUNC] = v + 1;
                break;

            case 0x34:
            case 0x35:
            case 0x36:
                if (v > 8 || v == 6)
                    return 1;

                render[state == 0x34 ? rs::STENCILFAIL : (state == 0x35 ? rs::STENCILZFAIL : rs::STENCILPASS)] = v + 1;
                break;

            case 0x38:
            case 0x68:
                if (v == 0)
                {
                    render[rs::SRCBLEND] = 5;
                    render[rs::DESTBLEND] = 6;
                }
                else if (v == 1)
                {
                    render[rs::SRCBLEND] = 5;
                    render[rs::DESTBLEND] = 2;
                }
                else if (v == 2)
                {
                    render[rs::SRCBLEND] = 1;
                    render[rs::DESTBLEND] = 6;
                }
                else if (v == 3)
                {
                    render[rs::SRCBLEND] = 9;
                    render[rs::DESTBLEND] = 1;
                }
                else
                {
                    return 0;
                }
                break;

            case 0x39:
            case 0x6A:
                render[rs::ZWRITEENABLE] = v != 0;
                break;

            case 0x3B:
                m_SelectedWindow = static_cast<int>(v);
                break;

            case 0x3C:
            case 0x67:
                m_WaitVblank = v != 0;
                break;

            case 0x40:
                if (v > 7)
                {
                    return 1;
                }
                render[rs::ALPHAFUNC] = v + 1;
                break;

            case 0x41:
            case 0x42:
            {
                const std::uint32_t address = v == 0 ? 3u : (v == 1 ? 1u : (v == 2 ? 2u : 0u));

                if (address == 0)
                {
                    return 0;
                }
                tex_stage[state == 0x41 ? tss::ADDRESSU : tss::ADDRESSV] = address;
                break;
            }

            case 0x43:
                m_ClearDepthValue = std::clamp( AsFloat( v ), 0.0f, 1.0f );
                break;

            case 0x194:
            case 0x195:
            {
                static constexpr std::uint32_t BLENDS[10] = { 2, 1, 5, 6, 7, 8, 3, 9, 4, 10 };

                if (v < 10)
                {
                    render[state == 0x194 ? rs::SRCBLEND : rs::DESTBLEND] = BLENDS[v];
                }
                break;
            }

            case 0x19A:
                render[rs::TEXTUREFACTOR] = v;
                break;

            case 0x1B3:
                DrawRaw( reinterpret_cast<const std::uint32_t *>(value) );
                return 1;

            case 0x1C3:
                // Modulated texture alpha is supported.
                return 1;

            default:
                // Values only stored for 'getstate', like in dx7z [6000A430].
                break;
        }

        StoreState( id, v );

        // States that write the same values as this one no longer know what is in effect.
        ForgetRelatedStates( state );

        if (cached)
        {
            m_StateCacheValue[cache_slot] = v;
            m_StateCacheGeneration[cache_slot] = m_StateGeneration;
        }

        return result;
    }

    void Driver::ForgetRelatedStates(
        std::uint32_t state
    )
    {
        // Groups of states that write the same pipeline values.
        static constexpr std::uint32_t BLEND[] = { 0x38, 0x68, 0x194, 0x195 };
        static constexpr std::uint32_t DEPTH[] = { 0x04, 0x28, 0x39, 0x6A };
        static constexpr std::uint32_t BIAS[] = { 0x18, 0x66 };
        static constexpr std::uint32_t ADDRESS[] = { 0x0D, 0x41, 0x42 };
        static constexpr std::uint32_t ALPHA[] = { 0x24, 0x40 };
        static constexpr std::uint32_t FOG[] = { 0x14, 0x15, 0x69 };

        const auto forget = [&] ( const auto & group )
        {
            if (std::find( std::begin( group ), std::end( group ), state ) == std::end( group ))
                return;

            for (const std::uint32_t other : group)
            {
                if (other == state)
                    continue;

                for (std::size_t stage = 0; stage < 8; ++stage)
                {
                    m_StateCacheGeneration[static_cast<std::size_t>(other) * 8 + stage] = 0;
                }
            }
        };

        forget( BLEND );
        forget( DEPTH );
        forget( BIAS );
        forget( ADDRESS );
        forget( ALPHA );
        forget( FOG );
    }

    bool Driver::IsCachedState(
        std::uint32_t state
    )
    {
        // Only states that do nothing but set pipeline values from their own argument.
        switch (state)
        {
            case 0x02:
            case 0x04:
            case 0x05:
            case 0x06:
            case 0x07:
            case 0x08:
            case 0x09:
            case 0x0A:
            case 0x0B:
            case 0x0D:
            case 0x0E:
            case 0x0F:
            case 0x15:
            case 0x18:
            case 0x24:
            case 0x28:
            case 0x29:
            case 0x2A:
            case 0x2F:
            case 0x30:
            case 0x34:
            case 0x35:
            case 0x36:
            case 0x38:
            case 0x39:
            case 0x40:
            case 0x41:
            case 0x42:
            case 0x66:
            case 0x68:
            case 0x6A:
            case 0x194:
            case 0x195:
            case 0x19A:
                return true;

            default:
                return false;
        }
    }

    bool Driver::IsStageState(
        std::uint32_t state
    )
    {
        switch (state)
        {
            case 0x07:
            case 0x08:
            case 0x0B:
            case 0x0D:
            case 0x29:
            case 0x41:
            case 0x42:
                return true;

            default:
                return false;
        }
    }

    void Driver::ResetStateCache()
    {
        if (++m_StateGeneration == 0)
        {
            m_StateCacheGeneration.fill( 0 );
            m_StateGeneration = 1;
        }
    }

    void Driver::InvalidatePipeline()
    {
        m_SceneBound = false;
        m_ConstantsValid = false;
        m_BoundBlend = nullptr;
        m_BoundDepth = nullptr;
        m_BoundStencilRef = 0;
        m_BoundRaster = nullptr;
        m_ScissorValid = false;
        m_BoundTopology = D3D11_PRIMITIVE_TOPOLOGY_UNDEFINED;
        m_BoundViews.fill( nullptr );
        m_BoundSamplers.fill( nullptr );

        // The cached objects may have been released together with their maps.
        m_SamplerCache.fill( nullptr );
        m_BlendCache = nullptr;
        m_DepthCache = nullptr;
        m_RasterCache = nullptr;
    }
}
