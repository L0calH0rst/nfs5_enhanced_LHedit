#include "driver_internal.h"

#include <dxgi1_6.h>

// HDR output ('[Hdr]' in lfsp.ini) and the direction of the depth buffer ('[Dx11] ReversedZ').

namespace dx11z
{
    // Four half floats (R16G16B16A16_FLOAT) as the BGRA bytes the game reads.
    void HalfToBgra(
        const std::uint8_t * source,
        std::uint8_t * out
    )
    {
        const auto byte = [source]( int channel )
        {
            std::uint16_t half = 0;
            std::memcpy( &half, source + channel * 2, sizeof( half ) );
            const int exponent = (half >> 10) & 31;
            const float mantissa = static_cast<float>(half & 1023) / 1024.0f;
            if ((half & 0x8000) != 0)
                return static_cast<std::uint8_t>(0);
            const float value = exponent == 0 ? std::ldexp( mantissa, -14 ) : std::ldexp( 1.0f + mantissa, exponent - 15 );
            return static_cast<std::uint8_t>(std::min( value, 1.0f ) * 255.0f + 0.5f);
        };
        out[0] = byte( 2 );
        out[1] = byte( 1 );
        out[2] = byte( 0 );
        out[3] = byte( 3 );
    }

    D3D11_COMPARISON_FUNC Driver::BufferCompare(
        D3D11_COMPARISON_FUNC func
    ) const
    {
        if (!m_ReversedZ)
            return func;
        switch (func)
        {
            case D3D11_COMPARISON_LESS:
                return D3D11_COMPARISON_GREATER;

            case D3D11_COMPARISON_LESS_EQUAL:
                return D3D11_COMPARISON_GREATER_EQUAL;

            case D3D11_COMPARISON_GREATER:
                return D3D11_COMPARISON_LESS;

            case D3D11_COMPARISON_GREATER_EQUAL:
                return D3D11_COMPARISON_LESS_EQUAL;

            default:
                return func;
        }
    }

    // Before the shaders and the swap chain: HDR only when it is asked for and Windows runs the display of the window in
    // HDR; a HDR10 picture on a display in SDR mode would look washed out.
    void Driver::DecideHdr()
    {
        m_HdrActive = false;
        m_HdrDisplayPeak = 0.0f;
        m_FrameFormat = m_SwapFormat = DXGI_FORMAT_B8G8R8A8_UNORM;
        if (m_ConfigHdr == 0)
            return;

        const HMONITOR monitor = ::MonitorFromWindow( m_Window, MONITOR_DEFAULTTOPRIMARY );
        ComPtr<IDXGIFactory1> factory;
        if (FAILED( ::CreateDXGIFactory1( __uuidof(IDXGIFactory1), reinterpret_cast<void **>(factory.Put()) ) ))
            return;
        bool found = false;
        for (UINT a = 0; !found; ++a)
        {
            ComPtr<IDXGIAdapter1> adapter;
            if (FAILED( factory->EnumAdapters1( a, adapter.Put() ) ))
                break;
            for (UINT o = 0; !found; ++o)
            {
                ComPtr<IDXGIOutput> output;
                if (FAILED( adapter->EnumOutputs( o, output.Put() ) ))
                    break;
                ComPtr<IDXGIOutput6> output6;
                DXGI_OUTPUT_DESC1 desc = {};
                if (FAILED( output->QueryInterface( __uuidof(IDXGIOutput6), reinterpret_cast<void **>(output6.Put()) ) ) ||
                    FAILED( output6->GetDesc1( &desc ) ) || desc.Monitor != monitor)
                    continue;
                found = true;
                m_HdrActive = desc.ColorSpace == DXGI_COLOR_SPACE_RGB_FULL_G2084_NONE_P2020;
                m_HdrDisplayPeak = desc.MaxLuminance;
                Log( "HDR: display with colour space %d, %u bits, peak %.0f nits, full screen %.0f nits", static_cast<int>(desc.ColorSpace),
                    desc.BitsPerColor, desc.MaxLuminance, desc.MaxFullFrameLuminance );
            }
        }
        if (!m_HdrActive)
        {
            Log( "HDR: off, %s", found ? "HDR is not switched on for this display in Windows" : "the display cannot be asked" );
            return;
        }
        m_FrameFormat = DXGI_FORMAT_R16G16B16A16_FLOAT;
        m_SwapFormat = DXGI_FORMAT_R10G10B10A2_UNORM;
        Log( "HDR: on, paper white %.0f nits, peak %.0f nits", m_ConfigHdrPaperWhite, HdrPeak() );
    }

    bool Driver::SetHdrColourSpace()
    {
        constexpr DXGI_COLOR_SPACE_TYPE HDR10 = DXGI_COLOR_SPACE_RGB_FULL_G2084_NONE_P2020;
        ComPtr<IDXGISwapChain3> chain;
        UINT support = 0;
        const bool set = SUCCEEDED( m_SwapChain->QueryInterface( __uuidof(IDXGISwapChain3), reinterpret_cast<void **>(chain.Put()) ) ) &&
            SUCCEEDED( chain->CheckColorSpaceSupport( HDR10, &support ) ) && (support & DXGI_SWAP_CHAIN_COLOR_SPACE_SUPPORT_FLAG_PRESENT) != 0 &&
            SUCCEEDED( chain->SetColorSpace1( HDR10 ) );
        Log( "HDR: swap chain %s", set ? "HDR10" : "refuses HDR10, normal picture" );
        return set;
    }

    // Peak in nits: the setting, else what the display says (some say nothing), never below paper white.
    float Driver::HdrPeak() const
    {
        const float peak = m_ConfigHdrPeak > 0.0f ? m_ConfigHdrPeak : m_HdrDisplayPeak >= 250.0f ? m_HdrDisplayPeak : 1000.0f;
        return std::max( peak, m_ConfigHdrPaperWhite );
    }

    std::array<float, 4> Driver::DisplayColour(
        const float * colour
    ) const
    {
        std::array<float, 4> out = { colour[0], colour[1], colour[2], colour[3] };
        if (!m_HdrActive)
            return out;
        // As ToDisplay in shaders_scene.h, for colours up to white.
        float nits[3];
        for (int j = 0; j < 3; ++j)
            nits[j] = std::pow( std::clamp( colour[j], 0.0f, 1.0f ), 2.2f ) * m_ConfigHdrPaperWhite;
        constexpr float WIDE[3][3] = { { 0.627404f, 0.329283f, 0.043313f }, { 0.069097f, 0.919540f, 0.011362f }, { 0.016391f, 0.088013f, 0.895595f } };
        for (int j = 0; j < 3; ++j)
        {
            const float light = WIDE[j][0] * nits[0] + WIDE[j][1] * nits[1] + WIDE[j][2] * nits[2];
            const float p = std::pow( light / 10000.0f, 0.1593017578125f );
            out[static_cast<std::size_t>(j)] = std::pow( (0.8359375f + 18.8515625f * p) / (1.0f + 18.6875f * p), 78.84375f );
        }
        return out;
    }
}
