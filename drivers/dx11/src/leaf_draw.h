// leaf_draw.h – Draws the leaves of leaf_litter.h (Direct3D part, apart from the driver so that a test tool can run it).

#pragma once

#include "driver.h"
#include "leaf_litter.h"

#include <functional>

namespace dx11z
{
    class LeafDraw
    {
    public:
        // LeafConstants of shaders_leaves.h.
        struct Constants
        {
            float m_ClipOfWorld[16] = {};
            float m_Right[4] = {}, m_Up[4] = {}, m_Forward[4] = {}, m_Eye[4] = {};
            float m_Depth[4] = {};
            float m_Grade[4] = { 1.0f, 1.0f, 1.0f, 0.0f };
            float m_Fog[4] = { 0.0f, 0.0f, 0.0f, -1.0f };
            float m_FogColour[4] = {};
            float m_Snow[4] = {};
            float m_FogTable[256] = {};
        };
        static_assert( sizeof( Constants ) == 64 + 9 * 16 + 1024 );

        using CompileFn = std::function<bool( const char * source, std::size_t length, const char * entry, const char * profile, ComPtr<ID3DBlob> & blob )>;

        bool Create( ID3D11Device * device, const CompileFn & compile, bool reversed_z );
        bool SetLeaves( ID3D11Device * device, const LeafLitter & litter, std::size_t most_flying );
        void Clear() { m_Lying.Reset(); }
        [[nodiscard]] bool Ready() const { return m_Lying && m_Flying; }

        // 'constants' complete but for m_Depth[3]; targets, viewport and the light (t5 to t7, s3, b2, b1, t1, s1) are bound by the caller.
        // Leaves its own shaders and states bound. Returns how many leaves were handed to the card.
        std::size_t Draw( ID3D11DeviceContext * context, LeafLitter & litter, Constants & constants, bool multisampled );

    private:
        ComPtr<ID3D11VertexShader> m_Vs;
        ComPtr<ID3D11PixelShader> m_Ps;
        ComPtr<ID3D11InputLayout> m_Layout;
        ComPtr<ID3D11Buffer> m_Constants, m_Lying, m_Flying;
        ComPtr<ID3D11BlendState> m_Blend[2]; // [1] alpha to coverage
        ComPtr<ID3D11DepthStencilState> m_Depth;
        ComPtr<ID3D11RasterizerState> m_Raster;
        std::size_t m_MostFlying = 0;
    };
}
