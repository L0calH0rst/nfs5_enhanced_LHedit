// state_cache_check.cpp – '[Debug] StateCache = 2': compares the memory of StateCache with what Direct3D has bound.
// Only for testing, every comparison asks the context.

#include "state_cache.h"

#include <cstdio>
#include <type_traits>

namespace dx11z
{
    namespace
    {
        // The getters add a reference. The address is all that is compared.
        template<typename T>
        T * Let( T * object )
        {
            if (object != nullptr)
                object->Release();
            return object;
        }
    }

    void StateCache::Check(
        Kind kind,
        UINT slot,
        UINT count
    )
    {
        static constexpr const char * NAMES[] = { "input layout", "topology", "vertex buffer", "index buffer", "vertex shader", "pixel shader",
            "vertex constants", "pixel constants", "pixel textures", "pixel samplers", "rasterizer", "viewport", "scissor", "blend", "depth",
            "render targets" };
        bool right = true;
        // Slot arrays: the getter fills 'bound' for the slots of the call.
        const auto slots = [&]( auto & known, auto get )
        {
            typename std::remove_reference_t<decltype( known )>::value_type bound[SLOTS] = {};
            get( bound );
            for (UINT i = 0; i < count; ++i)
                right = Let( bound[i] ) == known[slot + i] && right;
        };

        switch (kind)
        {
            case kLayout:
            {
                ID3D11InputLayout * bound = nullptr;
                m_Raw->IAGetInputLayout( &bound );
                right = Let( bound ) == m_Layout;
                break;
            }
            case kTopology:
            {
                D3D11_PRIMITIVE_TOPOLOGY bound = D3D11_PRIMITIVE_TOPOLOGY_UNDEFINED;
                m_Raw->IAGetPrimitiveTopology( &bound );
                right = bound == m_Topology;
                break;
            }
            case kVertexBuffer:
            {
                BufferRange bound = {};
                m_Raw->IAGetVertexBuffers( 0, 1, &bound.m_Buffer, &bound.m_Layout, &bound.m_Offset );
                Let( bound.m_Buffer );
                right = std::memcmp( &bound, &m_VertexBuffer, sizeof( bound ) ) == 0;
                break;
            }
            case kIndexBuffer:
            {
                ID3D11Buffer * buffer = nullptr;
                DXGI_FORMAT format = DXGI_FORMAT_UNKNOWN;
                UINT offset = 0;
                m_Raw->IAGetIndexBuffer( &buffer, &format, &offset );
                right = Let( buffer ) == m_IndexBuffer.m_Buffer && static_cast<UINT>(format) == m_IndexBuffer.m_Layout && offset == m_IndexBuffer.m_Offset;
                break;
            }
            case kVertexShader:
            {
                ID3D11VertexShader * bound = nullptr;
                m_Raw->VSGetShader( &bound, nullptr, nullptr );
                right = Let( bound ) == m_VertexShader;
                break;
            }
            case kPixelShader:
            {
                ID3D11PixelShader * bound = nullptr;
                m_Raw->PSGetShader( &bound, nullptr, nullptr );
                right = Let( bound ) == m_PixelShader;
                break;
            }
            case kVertexConstants:
                slots( m_VertexConstants, [&]( ID3D11Buffer ** bound ) { m_Raw->VSGetConstantBuffers( slot, count, bound ); } );
                break;
            case kPixelConstants:
                slots( m_PixelConstants, [&]( ID3D11Buffer ** bound ) { m_Raw->PSGetConstantBuffers( slot, count, bound ); } );
                break;
            case kPixelTextures:
                // Direct3D leaves a slot empty when the texture is the render target right now, and would do so again: the call
                // changes nothing there. So set it and look whether it stays empty.
                slots( m_PixelTextures, [&]( ID3D11ShaderResourceView ** bound )
                {
                    m_Raw->PSGetShaderResources( slot, count, bound );
                    for (UINT i = 0; i < count; ++i)
                    {
                        if (bound[i] != nullptr || m_PixelTextures[slot + i] == nullptr)
                            continue;
                        ID3D11ShaderResourceView * again = nullptr;
                        m_Raw->PSSetShaderResources( slot + i, 1, &m_PixelTextures[slot + i] );
                        m_Raw->PSGetShaderResources( slot + i, 1, &again );
                        if (Let( again ) == nullptr)
                        {
                            bound[i] = m_PixelTextures[slot + i];
                            bound[i]->AddRef();
                        }
                    }
                } );
                break;
            case kPixelSamplers:
                slots( m_PixelSamplers, [&]( ID3D11SamplerState ** bound ) { m_Raw->PSGetSamplers( slot, count, bound ); } );
                break;
            case kRaster:
            {
                ID3D11RasterizerState * bound = nullptr;
                m_Raw->RSGetState( &bound );
                right = Let( bound ) == m_Raster;
                break;
            }
            case kViewport:
            {
                UINT number = 1;
                D3D11_VIEWPORT bound = {};
                m_Raw->RSGetViewports( &number, &bound );
                right = std::memcmp( &bound, &m_Viewport, sizeof( bound ) ) == 0;
                break;
            }
            case kScissor:
            {
                UINT number = 1;
                D3D11_RECT bound = {};
                m_Raw->RSGetScissorRects( &number, &bound );
                right = std::memcmp( &bound, &m_Scissor, sizeof( bound ) ) == 0;
                break;
            }
            case kBlend:
            {
                Blend bound = {};
                m_Raw->OMGetBlendState( &bound.m_State, bound.m_Factor, &bound.m_Mask );
                Let( bound.m_State );
                right = std::memcmp( &bound, &m_Blend, sizeof( bound ) ) == 0;
                break;
            }
            case kDepth:
            {
                Depth bound = {};
                m_Raw->OMGetDepthStencilState( &bound.m_State, &bound.m_Reference );
                right = Let( bound.m_State ) == m_Depth.m_State && bound.m_Reference == m_Depth.m_Reference;
                break;
            }
            case kTargets:
            {
                ID3D11RenderTargetView * targets[std::size( m_Targets.m_Targets )] = {};
                ID3D11DepthStencilView * depth = nullptr;
                m_Raw->OMGetRenderTargets( static_cast<UINT>(std::size( targets )), targets, &depth );
                right = Let( depth ) == m_Targets.m_Depth;
                for (std::size_t i = 0; i < std::size( targets ); ++i)
                    right = Let( targets[i] ) == m_Targets.m_Targets[i] && right;
                break;
            }
        }

        if (!right && ++m_Errors <= 50)
        {
            char line[128] = {};
            std::snprintf( line, sizeof( line ), "State cache: the bound %s differ (slot %u, %u slots), error %u\n", NAMES[kind], slot, count, m_Errors );
            m_ErrorText += line;
        }
    }
}
