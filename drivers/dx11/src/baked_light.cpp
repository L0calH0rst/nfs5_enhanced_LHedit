#include "baked_light.h"

namespace dx11z
{
    bool BakedLight::Set( ID3D11Device * device, const TrackBake & bake )
    {
        Clear();
        const std::size_t texels = static_cast<std::size_t>(bake.m_Width) * bake.m_Height;
        if (texels == 0 || bake.m_Places.empty() || bake.m_Light.size() != texels || bake.m_Shade.size() != texels)
            return false;
        const auto picture = [device]( const void * texel, UINT width, UINT height, UINT size, DXGI_FORMAT format, ComPtr<ID3D11ShaderResourceView> & view )
        {
            D3D11_TEXTURE2D_DESC desc = {};
            desc.Width = width;
            desc.Height = height;
            desc.MipLevels = desc.ArraySize = 1;
            desc.Format = format;
            desc.SampleDesc.Count = 1;
            desc.Usage = D3D11_USAGE_IMMUTABLE;
            desc.BindFlags = D3D11_BIND_SHADER_RESOURCE;
            const D3D11_SUBRESOURCE_DATA data = { texel, width * size, 0 };
            ComPtr<ID3D11Texture2D> texture;
            return SUCCEEDED( device->CreateTexture2D( &desc, &data, texture.Put() ) ) &&
                SUCCEEDED( device->CreateShaderResourceView( texture.Get(), nullptr, view.Put() ) );
        };
        bool ok = picture( bake.m_Light.data(), bake.m_Width, bake.m_Height, 4, DXGI_FORMAT_R10G10B10A2_UNORM, m_Views[0] ) &&
            picture( bake.m_Shade.data(), bake.m_Width, bake.m_Height, 4, DXGI_FORMAT_R8G8B8A8_UNORM, m_Views[2] );
        if (ok && bake.m_LampHeight != 0 && picture( bake.m_LampLight.data(), bake.m_Width, bake.m_LampHeight, 4, DXGI_FORMAT_R10G10B10A2_UNORM, m_Views[1] ))
            m_LampRows = static_cast<float>(bake.m_Height) / static_cast<float>(bake.m_LampHeight);
        if (ok && bake.m_NightHeight != 0 && picture( bake.m_NightLight.data(), bake.m_Width, bake.m_NightHeight, 4, DXGI_FORMAT_R10G10B10A2_UNORM, m_Views[3] ))
            m_NightRows = static_cast<float>(bake.m_Height) / static_cast<float>(bake.m_NightHeight);

        D3D11_SAMPLER_DESC sampler = {};
        sampler.Filter = D3D11_FILTER_MIN_MAG_LINEAR_MIP_POINT;
        sampler.AddressU = sampler.AddressV = sampler.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
        sampler.ComparisonFunc = D3D11_COMPARISON_NEVER;
        sampler.MaxLOD = D3D11_FLOAT32_MAX;
        ok = ok && SUCCEEDED( device->CreateSamplerState( &sampler, m_Sampler.Put() ) );

        D3D11_BUFFER_DESC desc = {};
        desc.ByteWidth = static_cast<UINT>(bake.m_Places.size() * 4);
        desc.Usage = D3D11_USAGE_IMMUTABLE;
        desc.BindFlags = D3D11_BIND_VERTEX_BUFFER;
        const D3D11_SUBRESOURCE_DATA data = { bake.m_Places.data(), 0, 0 };
        ok = ok && SUCCEEDED( device->CreateBuffer( &desc, &data, m_Places.Put() ) );
        if (ok && !bake.m_NightPlaces.empty())
        {
            desc.ByteWidth = static_cast<UINT>(bake.m_NightPlaces.size() * 4);
            const D3D11_SUBRESOURCE_DATA night = { bake.m_NightPlaces.data(), 0, 0 };
            ok = SUCCEEDED( device->CreateBuffer( &desc, &night, m_NightPlaces.Put() ) );
        }
        if (!ok)
            Clear();
        return ok;
    }

    void BakedLight::Bind( ID3D11DeviceContext * context, bool night ) const
    {
        ID3D11Buffer * places = m_Places.Get();
        const UINT stride = 4, zero = 0;
        context->IASetVertexBuffers( 1, 1, &places, &stride, &zero );
        ID3D11ShaderResourceView * views[3] = { m_Views[0].Get(), m_Views[night ? 3 : 1].Get(), m_Views[2].Get() };
        context->PSSetShaderResources( 3, 3, views );
        ID3D11SamplerState * sampler = m_Sampler.Get();
        if (sampler != nullptr)
            context->PSSetSamplers( 1, 1, &sampler );
    }

    void BakedLight::BindNightPlaces( ID3D11DeviceContext * context ) const
    {
        ID3D11Buffer * places = m_NightPlaces.Get();
        const UINT stride = 4, zero = 0;
        context->IASetVertexBuffers( 1, 1, &places, &stride, &zero );
    }

    void BakedLight::Unbind( ID3D11DeviceContext * context )
    {
        ID3D11Buffer * none = nullptr;
        const UINT zero = 0;
        context->IASetVertexBuffers( 1, 1, &none, &zero, &zero );
        ID3D11ShaderResourceView * const nothing[3] = {};
        context->PSSetShaderResources( 3, 3, nothing );
    }
}
