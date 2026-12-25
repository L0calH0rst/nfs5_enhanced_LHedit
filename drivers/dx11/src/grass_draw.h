// grass_draw.h – Draws the pieces of grass_throw.h and the parts of crash_parts.h (Direct3D part, apart from the driver so that a test tool can run it).

#pragma once

#include "crash_parts.h"
#include "grass_throw.h"
#include "leaf_draw.h"

namespace dx11z
{
    class GrassDraw
    {
    public:
        bool Create( ID3D11Device * device, const LeafDraw::CompileFn & compile, bool reversed_z );
        [[nodiscard]] bool Ready() const { return static_cast<bool>( m_Raster ); }

        // As LeafDraw::Draw: 'constants' complete but for m_Depth[3]; targets, viewport and the light are bound by the caller.
        // Leaves its own shaders and states bound.
        void Draw( ID3D11DeviceContext * context, GrassThrow & grass, const CrashParts & crash, LeafDraw::Constants & constants, bool multisampled );

    private:
        ComPtr<ID3D11VertexShader> m_Vs, m_DustVs, m_PartVs;
        ComPtr<ID3D11PixelShader> m_Ps, m_DustPs, m_PartPs;
        ComPtr<ID3D11InputLayout> m_Layout;
        ComPtr<ID3D11Buffer> m_Constants, m_Pieces;
        ComPtr<ID3D11BlendState> m_Blend[3]; // [1] alpha to coverage, [2] dust
        ComPtr<ID3D11DepthStencilState> m_Depth, m_DustDepth;
        ComPtr<ID3D11RasterizerState> m_Raster;
    };
}
