// driver_seawaves.cpp – The waves of the water reflection ('[Water] SeaWaves').
// Two sets of waves of many lengths and directions, each running as fast as deep water lets it, summed into one small texture
// per frame (slopes; swell in xy, ripples in zw). The composite (REFLECT with SEA_WAVES) reads it three times, turned and at
// other sizes, so it does not repeat to the eye. With its mips the waves smooth out by themselves where they get smaller than
// the pixels: no pattern far away, and what was smoothed out goes into the blur of the reflection.
// Part of the Driver class (driver.h); shared helpers are in driver_internal.h.

#include "driver_internal.h"

#include "shaders_reflect.h"

#include <random>

namespace dx11z
{
    namespace
    {
        constexpr int SEA_SIZE = 256; // of the swell, also in shaders::SEA_WAVES
        constexpr int SEA_NOISE_SIZE = 512; // of the ripples, also in shaders::SEA_NOISE
        constexpr int SEA_WAVES = 28; // per set
        constexpr float SEA_LONGEST = 5.0f; // of the longest wave of a set in its tile (tiles in driver_reflect.cpp)

        // 'SeaWaves' in shaders::SEA_WAVES.
        struct SeaConstants
        {
            float m_Waves[SEA_WAVES][4]; // x, y whole cycles per tile, z phase 0 ... 1, w slope
        };

        struct Wave
        {
            float m_X, m_Y, m_Phase, m_Slope;
        };

        // The wind blows along +x of the texture; the slopes of a set have a mean square of 1. Short waves spread more than long
        // ones. The same sea in every race.
        std::array<Wave, SEA_WAVES> MakeWaves( std::uint32_t seed, float shortest, float spread )
        {
            std::mt19937 random( seed );
            const auto unit = [&random]() { return static_cast<float>(random() >> 8) / 16777216.0f; };
            std::array<Wave, SEA_WAVES> waves = {};
            float sum = 0.0f;
            for (int i = 0; i < SEA_WAVES; ++i)
            {
                const float share = (static_cast<float>(i) + unit()) / SEA_WAVES;
                const float cycles = SEA_LONGEST * std::pow( shortest / SEA_LONGEST, share );
                // Two draws added: most waves run near the wind.
                const float angle = (unit() + unit() - 1.0f) * spread * (1.0f + 0.5f * share);
                Wave & wave = waves[static_cast<std::size_t>(i)];
                wave.m_X = std::round( cycles * std::cos( angle ) );
                wave.m_Y = std::round( cycles * std::sin( angle ) );
                if (wave.m_X == 0.0f && wave.m_Y == 0.0f)
                    wave.m_X = 1.0f;
                wave.m_Phase = unit();
                wave.m_Slope = (0.6f + 0.8f * unit()) * (1.0f - 0.75f * share);
                sum += wave.m_Slope * wave.m_Slope * 0.5f;
            }
            for (Wave & wave : waves)
                wave.m_Slope /= std::sqrt( sum );
            return waves;
        }
    }

    void Driver::CreateSeaWaves( const std::function<bool( const char *, std::size_t, const char *, const char *, ComPtr<ID3DBlob> & )> & compile )
    {
        ComPtr<ID3DBlob> ps;
        ComPtr<ID3DBlob> noise;
        if (!compile( shaders::SEA_WAVES, sizeof( shaders::SEA_WAVES ) - 1, "MainPS", "ps_4_0", ps ) ||
            !compile( shaders::SEA_NOISE, sizeof( shaders::SEA_NOISE ) - 1, "MainPS", "ps_4_0", noise ))
            return;
        D3D11_TEXTURE2D_DESC desc = {};
        desc.Width = desc.Height = SEA_SIZE;
        desc.MipLevels = 0;
        desc.ArraySize = 1;
        desc.Format = DXGI_FORMAT_R16G16B16A16_FLOAT;
        desc.SampleDesc.Count = 1;
        desc.Usage = D3D11_USAGE_DEFAULT;
        desc.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
        desc.MiscFlags = D3D11_RESOURCE_MISC_GENERATE_MIPS;
        D3D11_TEXTURE2D_DESC noise_desc = desc;
        noise_desc.Width = noise_desc.Height = SEA_NOISE_SIZE;
        D3D11_BUFFER_DESC buffer = {};
        buffer.ByteWidth = sizeof( SeaConstants );
        buffer.Usage = D3D11_USAGE_DYNAMIC;
        buffer.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
        buffer.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
        D3D11_SAMPLER_DESC sampler = {};
        sampler.Filter = D3D11_FILTER_ANISOTROPIC;
        sampler.MaxAnisotropy = 8;
        sampler.AddressU = sampler.AddressV = sampler.AddressW = D3D11_TEXTURE_ADDRESS_WRAP;
        sampler.MaxLOD = D3D11_FLOAT32_MAX;
        D3D11_SAMPLER_DESC mips = sampler;
        mips.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR;
        mips.MaxAnisotropy = 1;
        mips.AddressU = mips.AddressV = mips.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
        if (FAILED( m_Device->CreateTexture2D( &desc, nullptr, m_SeaWaves.Put() ) ) ||
            FAILED( m_Device->CreateRenderTargetView( m_SeaWaves.Get(), nullptr, m_SeaWavesRtv.Put() ) ) ||
            FAILED( m_Device->CreateShaderResourceView( m_SeaWaves.Get(), nullptr, m_SeaWavesView.Put() ) ) ||
            FAILED( m_Device->CreateTexture2D( &noise_desc, nullptr, m_SeaNoise.Put() ) ) ||
            FAILED( m_Device->CreateRenderTargetView( m_SeaNoise.Get(), nullptr, m_SeaNoiseRtv.Put() ) ) ||
            FAILED( m_Device->CreateShaderResourceView( m_SeaNoise.Get(), nullptr, m_SeaNoiseView.Put() ) ) ||
            FAILED( m_Device->CreatePixelShader( noise->GetBufferPointer(), noise->GetBufferSize(), nullptr, m_SeaNoisePs.Put() ) ) ||
            FAILED( m_Device->CreateBuffer( &buffer, nullptr, m_SeaWavesConstants.Put() ) ) ||
            FAILED( m_Device->CreateSamplerState( &sampler, m_SeaWavesSampler.Put() ) ) ||
            FAILED( m_Device->CreateSamplerState( &mips, m_ReflMipSampler.Put() ) ) ||
            FAILED( m_Device->CreatePixelShader( ps->GetBufferPointer(), ps->GetBufferSize(), nullptr, m_SeaWavesPs.Put() ) ))
        {
            Log( "Water: sea waves could not be created, the older waves are used" );
            ReleaseSeaWaves();
        }
    }

    void Driver::ReleaseSeaWaves()
    {
        m_ReflSeaPs.Reset();
        m_SeaWavesPs.Reset();
        m_SeaNoisePs.Reset();
        m_SeaNoise.Reset();
        m_SeaNoiseRtv.Reset();
        m_SeaNoiseView.Reset();
        m_SeaWaves.Reset();
        m_SeaWavesRtv.Reset();
        m_SeaWavesView.Reset();
        m_SeaWavesConstants.Reset();
        m_SeaWavesSampler.Reset();
        m_ReflMipSampler.Reset();
    }

    // The waves of this moment. Binds its own target; the caller sets target, viewport, scissor and states after it.
    bool Driver::DrawSeaWaves( double seconds )
    {
        if (!m_SeaWavesPs || !m_ReflSeaPs || !m_ReflCompositeVs)
            return false;
        static const std::array<Wave, SEA_WAVES> swell = MakeWaves( 11, 30.0f, 1.0f );
        D3D11_MAPPED_SUBRESOURCE mapped = {};
        if (FAILED( m_Context->Map( m_SeaWavesConstants.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped ) ))
            return false;
        auto * out = static_cast<SeaConstants *>(mapped.pData);
        const double tile = static_cast<double>(SEA_LONGEST) * m_ConfigSeaWaveLength;
        for (int i = 0; i < SEA_WAVES; ++i)
        {
            const Wave & wave = swell[static_cast<std::size_t>(i)];
            const double k = 6.283185307179586 * std::sqrt( static_cast<double>(wave.m_X) * wave.m_X + static_cast<double>(wave.m_Y) * wave.m_Y ) / tile;
            const double turns = std::sqrt( 9.81 * k ) * seconds / 6.283185307179586;
            float * w = out->m_Waves[i];
            w[0] = wave.m_X;
            w[1] = wave.m_Y;
            w[2] = static_cast<float>(wave.m_Phase - (turns - std::floor( turns )));
            w[3] = wave.m_Slope;
        }
        m_Context->Unmap( m_SeaWavesConstants.Get(), 0 );

        ID3D11ShaderResourceView * none[10] = {};
        m_Context->PSSetShaderResources( 0, 10, none );
        ID3D11RenderTargetView * target = m_SeaWavesRtv.Get();
        m_Context->OMSetRenderTargets( 1, &target, nullptr );
        const D3D11_VIEWPORT view = { 0.0f, 0.0f, static_cast<float>(SEA_SIZE), static_cast<float>(SEA_SIZE), 0.0f, 1.0f };
        m_Context->RSSetViewports( 1, &view );
        const D3D11_RECT scissor = { 0, 0, SEA_SIZE, SEA_SIZE };
        m_Context->RSSetScissorRects( 1, &scissor );
        const float one[4] = { 1.0f, 1.0f, 1.0f, 1.0f };
        m_Context->OMSetBlendState( nullptr, one, 0xFFFFFFFF );
        auto & depth = m_ReflDepthStates[0x300];
        if (!depth)
        {
            D3D11_DEPTH_STENCIL_DESC desc = {};
            desc.DepthFunc = D3D11_COMPARISON_ALWAYS;
            m_Device->CreateDepthStencilState( &desc, depth.Put() );
        }
        m_Context->OMSetDepthStencilState( depth.Get(), 0 );
        auto & raster = m_ReflRasters[0x300];
        if (!raster)
        {
            D3D11_RASTERIZER_DESC desc = {};
            desc.FillMode = D3D11_FILL_SOLID;
            desc.CullMode = D3D11_CULL_NONE;
            m_Device->CreateRasterizerState( &desc, raster.Put() );
        }
        m_Context->RSSetState( raster.Get() );
        m_Context->IASetInputLayout( nullptr );
        m_Context->IASetPrimitiveTopology( D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST );
        m_Context->VSSetShader( m_ReflCompositeVs.Get(), nullptr, 0 );
        m_Context->PSSetShader( m_SeaWavesPs.Get(), nullptr, 0 );
        ID3D11Buffer * constants = m_SeaWavesConstants.Get();
        m_Context->PSSetConstantBuffers( 0, 1, &constants );
        GpuContext()->Draw( 3, 0 );
        if (m_SeaNoisePs)
        {
            // The ripples: once, the picture stays.
            target = m_SeaNoiseRtv.Get();
            m_Context->OMSetRenderTargets( 1, &target, nullptr );
            const D3D11_VIEWPORT noise_view = { 0.0f, 0.0f, static_cast<float>(SEA_NOISE_SIZE), static_cast<float>(SEA_NOISE_SIZE), 0.0f, 1.0f };
            m_Context->RSSetViewports( 1, &noise_view );
            const D3D11_RECT noise_scissor = { 0, 0, SEA_NOISE_SIZE, SEA_NOISE_SIZE };
            m_Context->RSSetScissorRects( 1, &noise_scissor );
            m_Context->PSSetShader( m_SeaNoisePs.Get(), nullptr, 0 );
            GpuContext()->Draw( 3, 0 );
            m_Context->OMSetRenderTargets( 0, nullptr, nullptr );
            GpuContext()->GenerateMips( m_SeaNoiseView.Get() );
            m_SeaNoisePs.Reset();
        }
        ID3D11RenderTargetView * no_target = nullptr;
        m_Context->OMSetRenderTargets( 1, &no_target, nullptr );
        GpuContext()->GenerateMips( m_SeaWavesView.Get() );
        return true;
    }
}
