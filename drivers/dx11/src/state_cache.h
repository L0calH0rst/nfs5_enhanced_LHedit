// state_cache.h – The immediate context with a memory: state calls that set what is set already stay out.
// Nine of ten state calls of a race frame did that, each costs time in d3d11.dll and the display driver.

#pragma once

#include <d3d11.h>
#include <d3d11_1.h>

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstring>
#include <iterator>
#include <string>
#include <utility>

namespace dx11z
{
    // Stands where the context pointer was: 'm_Context->PSSetShader( ... )' goes through the memory, all else straight on. A
    // state call that is not in here does not compile; add it with its memory, never call it on Get().
    //
    // Three things change the bound state behind the memory:
    // - a resource bound as render target leaves the texture slots by itself: OMSetRenderTargets forgets all textures;
    // - Present takes the back buffer of a flip swap chain out of the render targets, overlays may draw in there: the driver
    //   calls Forget after it;
    // - ClearState.
    // A bound object is kept alive by Direct3D, so its address is not used again while the memory knows it.
    class StateCache
    {
    public:

        enum Mode : int
        {
            kOff,   // every call goes out, they are still counted
            kOn,
            kCheck  // asks Direct3D before leaving a call out, the differences go to the log (state_cache_check.cpp)
        };

        StateCache() = default;
        StateCache( const StateCache & ) = delete;
        StateCache & operator=( const StateCache & ) = delete;
        ~StateCache() { Reset(); }

        ID3D11DeviceContext * Get() const { return m_Raw; }
        ID3D11DeviceContext ** Put()
        {
            Reset();
            return &m_Raw;
        }
        void Reset()
        {
            Forget();
            if (m_Raw1 != nullptr)
                m_Raw1->Release();
            m_Raw1 = nullptr;
            if (m_Raw != nullptr)
                m_Raw->Release();
            m_Raw = nullptr;
        }
        StateCache * operator->() { return this; }
        explicit operator bool() const { return m_Raw != nullptr; }

        void SetMode( Mode mode )
        {
            m_Mode = mode;
            Forget();
        }
        // Nothing is known about the bound state any more.
        void Forget() { m_Known = {}; }
        // State calls since the last time, and how many of them stayed out (kOff: would have).
        void TakeCounts( std::uint32_t & calls, std::uint32_t & same )
        {
            calls = m_Calls;
            same = m_Same;
            m_Calls = 0;
            m_Same = 0;
        }
        // kCheck: the lines for the log since the last time.
        std::string TakeErrors() { return m_ErrorText.empty() ? std::string() : std::exchange( m_ErrorText, {} ); }
        std::uint32_t Errors() const { return m_Errors; }

        // Input assembler.

        void IASetInputLayout( ID3D11InputLayout * layout )
        {
            if (!Skip( kLayout, Change( m_Known.m_Layout, m_Layout, layout ) ))
                m_Raw->IASetInputLayout( layout );
        }
        void IASetPrimitiveTopology( D3D11_PRIMITIVE_TOPOLOGY topology )
        {
            if (!Skip( kTopology, Change( m_Known.m_Topology, m_Topology, topology ) ))
                m_Raw->IASetPrimitiveTopology( topology );
        }
        void IASetVertexBuffers( UINT slot, UINT count, ID3D11Buffer * const * buffers, const UINT * strides, const UINT * offsets )
        {
            bool same = false;
            if (slot == 0 && count == 1)
                same = Change( m_Known.m_VertexBuffer, m_VertexBuffer, BufferRange{ buffers[0], strides[0], offsets[0] } );
            else
                m_Known.m_VertexBuffer = false;
            if (!Skip( kVertexBuffer, same ))
                m_Raw->IASetVertexBuffers( slot, count, buffers, strides, offsets );
        }
        void IASetIndexBuffer( ID3D11Buffer * buffer, DXGI_FORMAT format, UINT offset )
        {
            if (!Skip( kIndexBuffer, Change( m_Known.m_IndexBuffer, m_IndexBuffer, BufferRange{ buffer, static_cast<UINT>(format), offset } ) ))
                m_Raw->IASetIndexBuffer( buffer, format, offset );
        }

        // Shaders.

        void VSSetShader( ID3D11VertexShader * shader, ID3D11ClassInstance * const * instances, UINT count )
        {
            if (!Skip( kVertexShader, Change( m_Known.m_VertexShader, m_VertexShader, shader ) && count == 0 ))
                m_Raw->VSSetShader( shader, instances, count );
        }
        void PSSetShader( ID3D11PixelShader * shader, ID3D11ClassInstance * const * instances, UINT count )
        {
            if (!Skip( kPixelShader, Change( m_Known.m_PixelShader, m_PixelShader, shader ) && count == 0 ))
                m_Raw->PSSetShader( shader, instances, count );
        }
        // Direct3D 11.1 there? SetConstantRange needs it.
        bool HasRanges()
        {
            if (m_Raw1 == nullptr && m_Raw != nullptr)
                m_Raw->QueryInterface( __uuidof(ID3D11DeviceContext1), reinterpret_cast<void **>(&m_Raw1) );
            return m_Raw1 != nullptr;
        }
        // A part of a constant buffer at slot 0 of both shader stages, in constants of 16 bytes (multiples of 16 of them).
        void SetConstantRange( ID3D11Buffer * buffer, UINT first, UINT count )
        {
            ++m_Calls;
            const Range range = { buffer, first, count };
            if (Change( m_Known.m_Range, m_Range, range ))
            {
                ++m_Same;
                if (m_Mode == kOn)
                    return;
            }
            m_Raw1->VSSetConstantBuffers1( 0, 1, &buffer, &first, &count );
            m_Raw1->PSSetConstantBuffers1( 0, 1, &buffer, &first, &count );
            m_Known.m_VertexConstants &= ~1u;
            m_Known.m_PixelConstants &= ~1u;
        }
        void VSSetConstantBuffers( UINT slot, UINT count, ID3D11Buffer * const * buffers )
        {
            if (slot == 0)
                m_Known.m_Range = false;
            if (!Skip( kVertexConstants, ChangeSlots( m_Known.m_VertexConstants, m_VertexConstants, slot, count, buffers ), slot, count ))
                m_Raw->VSSetConstantBuffers( slot, count, buffers );
        }
        void PSSetConstantBuffers( UINT slot, UINT count, ID3D11Buffer * const * buffers )
        {
            if (slot == 0)
                m_Known.m_Range = false;
            if (!Skip( kPixelConstants, ChangeSlots( m_Known.m_PixelConstants, m_PixelConstants, slot, count, buffers ), slot, count ))
                m_Raw->PSSetConstantBuffers( slot, count, buffers );
        }
        void PSSetShaderResources( UINT slot, UINT count, ID3D11ShaderResourceView * const * views )
        {
            if (!Skip( kPixelTextures, ChangeSlots( m_Known.m_PixelTextures, m_PixelTextures, slot, count, views ), slot, count ))
                m_Raw->PSSetShaderResources( slot, count, views );
        }
        void PSSetSamplers( UINT slot, UINT count, ID3D11SamplerState * const * samplers )
        {
            if (!Skip( kPixelSamplers, ChangeSlots( m_Known.m_PixelSamplers, m_PixelSamplers, slot, count, samplers ), slot, count ))
                m_Raw->PSSetSamplers( slot, count, samplers );
        }

        // Rasterizer.

        void RSSetState( ID3D11RasterizerState * state )
        {
            if (!Skip( kRaster, Change( m_Known.m_Raster, m_Raster, state ) ))
                m_Raw->RSSetState( state );
        }
        void RSSetViewports( UINT count, const D3D11_VIEWPORT * viewports )
        {
            const bool same = count == 1 && Change( m_Known.m_Viewport, m_Viewport, viewports[0] );
            if (count != 1)
                m_Known.m_Viewport = false;
            if (!Skip( kViewport, same ))
                m_Raw->RSSetViewports( count, viewports );
        }
        void RSSetScissorRects( UINT count, const D3D11_RECT * rects )
        {
            const bool same = count == 1 && Change( m_Known.m_Scissor, m_Scissor, rects[0] );
            if (count != 1)
                m_Known.m_Scissor = false;
            if (!Skip( kScissor, same ))
                m_Raw->RSSetScissorRects( count, rects );
        }

        // Output merger.

        void OMSetBlendState( ID3D11BlendState * state, const FLOAT * factor, UINT mask )
        {
            Blend blend = { state, { 1.0f, 1.0f, 1.0f, 1.0f }, mask };
            if (factor != nullptr)
                std::memcpy( blend.m_Factor, factor, sizeof( blend.m_Factor ) );
            if (!Skip( kBlend, Change( m_Known.m_Blend, m_Blend, blend ) ))
                m_Raw->OMSetBlendState( state, factor, mask );
        }
        void OMSetDepthStencilState( ID3D11DepthStencilState * state, UINT reference )
        {
            if (!Skip( kDepth, Change( m_Known.m_Depth, m_Depth, Depth{ state, reference } ) ))
                m_Raw->OMSetDepthStencilState( state, reference );
        }
        void OMSetRenderTargets( UINT count, ID3D11RenderTargetView * const * targets, ID3D11DepthStencilView * depth )
        {
            Targets bound = { count, {}, depth };
            bool same = false;
            if (count <= std::size( bound.m_Targets ))
            {
                if (count > 0 && targets != nullptr)
                    std::copy( targets, targets + count, bound.m_Targets );
                same = Change( m_Known.m_Targets, m_Targets, bound );
            }
            else
                m_Known.m_Targets = false;
            if (Skip( kTargets, same ))
                return;
            m_Raw->OMSetRenderTargets( count, targets, depth );
            m_Known.m_PixelTextures = {};
        }

        // Not state, or state used too rarely to remember.

        void VSSetShaderResources( UINT slot, UINT count, ID3D11ShaderResourceView * const * views ) { m_Raw->VSSetShaderResources( slot, count, views ); }
        void VSSetSamplers( UINT slot, UINT count, ID3D11SamplerState * const * samplers ) { m_Raw->VSSetSamplers( slot, count, samplers ); }
        void OMGetRenderTargets( UINT count, ID3D11RenderTargetView ** targets, ID3D11DepthStencilView ** depth ) { m_Raw->OMGetRenderTargets( count, targets, depth ); }
        HRESULT Map( ID3D11Resource * resource, UINT part, D3D11_MAP type, UINT flags, D3D11_MAPPED_SUBRESOURCE * mapped ) { return m_Raw->Map( resource, part, type, flags, mapped ); }
        void Unmap( ID3D11Resource * resource, UINT part ) { m_Raw->Unmap( resource, part ); }
        void Begin( ID3D11Asynchronous * query ) { m_Raw->Begin( query ); }
        void End( ID3D11Asynchronous * query ) { m_Raw->End( query ); }
        HRESULT GetData( ID3D11Asynchronous * query, void * data, UINT size, UINT flags ) { return m_Raw->GetData( query, data, size, flags ); }
        HRESULT QueryInterface( REFIID id, void ** object ) { return m_Raw->QueryInterface( id, object ); }
        void Flush() { m_Raw->Flush(); }
        void ClearState()
        {
            m_Raw->ClearState();
            Forget();
        }

    private:

        enum Kind : int
        {
            kLayout, kTopology, kVertexBuffer, kIndexBuffer, kVertexShader, kPixelShader, kVertexConstants, kPixelConstants, kPixelTextures,
            kPixelSamplers, kRaster, kViewport, kScissor, kBlend, kDepth, kTargets
        };
        static constexpr std::size_t SLOTS = 16;

        // Compared byte by byte: no padding in any of them.
        struct BufferRange
        {
            ID3D11Buffer * m_Buffer;
            UINT m_Layout; // vertex stride or index format
            UINT m_Offset;
        };
        struct Range
        {
            ID3D11Buffer * m_Buffer;
            UINT m_First;
            UINT m_Count;
        };
        struct Blend
        {
            ID3D11BlendState * m_State;
            FLOAT m_Factor[4];
            UINT m_Mask;
        };
        struct Depth
        {
            ID3D11DepthStencilState * m_State;
            UINT m_Reference;
        };
        struct Targets
        {
            UINT m_Count;
            ID3D11RenderTargetView * m_Targets[4];
            ID3D11DepthStencilView * m_Depth;
        };
        struct Known
        {
            bool m_Layout, m_Topology, m_VertexBuffer, m_IndexBuffer, m_VertexShader, m_PixelShader, m_Raster, m_Viewport, m_Scissor, m_Blend,
                m_Depth, m_Targets, m_Range;
            std::uint32_t m_VertexConstants, m_PixelConstants, m_PixelTextures, m_PixelSamplers; // one bit per slot
        };

        // Remembers the value, true when it was bound already.
        template<typename T>
        static bool Change( bool & known, T & bound, const T & value )
        {
            if (known && std::memcmp( &bound, &value, sizeof( T ) ) == 0)
                return true;
            bound = value;
            known = true;
            return false;
        }
        template<typename T>
        static bool ChangeSlots( std::uint32_t & known, std::array<T *, SLOTS> & bound, UINT slot, UINT count, T * const * values )
        {
            if (slot + count > SLOTS)
            {
                known = 0;
                return false;
            }
            bool same = true;
            for (UINT i = 0; i < count; ++i)
            {
                const std::uint32_t bit = 1u << (slot + i);
                same = same && (known & bit) != 0 && bound[slot + i] == values[i];
                bound[slot + i] = values[i];
                known |= bit;
            }
            return same;
        }

        bool Skip( Kind kind, bool same, UINT slot = 0, UINT count = 0 )
        {
            ++m_Calls;
            if (!same)
                return false;
            ++m_Same;
            if (m_Mode == kOn)
                return true;
            if (m_Mode == kCheck)
                Check( kind, slot, count );
            return false;
        }
        void Check( Kind kind, UINT slot, UINT count );

        ID3D11DeviceContext * m_Raw = nullptr;
        ID3D11DeviceContext1 * m_Raw1 = nullptr;
        Mode m_Mode = kOn;
        std::uint32_t m_Calls = 0;
        std::uint32_t m_Same = 0;
        std::uint32_t m_Errors = 0; // kCheck: calls that would have been left out wrongly

        std::string m_ErrorText;

        Known m_Known = {};
        ID3D11InputLayout * m_Layout = nullptr;
        D3D11_PRIMITIVE_TOPOLOGY m_Topology = D3D11_PRIMITIVE_TOPOLOGY_UNDEFINED;
        BufferRange m_VertexBuffer = {};
        BufferRange m_IndexBuffer = {};
        Range m_Range = {};
        ID3D11VertexShader * m_VertexShader = nullptr;
        ID3D11PixelShader * m_PixelShader = nullptr;
        std::array<ID3D11Buffer *, SLOTS> m_VertexConstants = {};
        std::array<ID3D11Buffer *, SLOTS> m_PixelConstants = {};
        std::array<ID3D11ShaderResourceView *, SLOTS> m_PixelTextures = {};
        std::array<ID3D11SamplerState *, SLOTS> m_PixelSamplers = {};
        ID3D11RasterizerState * m_Raster = nullptr;
        D3D11_VIEWPORT m_Viewport = {};
        D3D11_RECT m_Scissor = {};
        Blend m_Blend = {};
        Depth m_Depth = {};
        Targets m_Targets = {};
    };
}
