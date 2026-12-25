// particle_layer.h – Smoke, dust and spray mixed in a picture of their own ('[Particles] FineMix'). Apart from the driver so
// that a test tool can run it.
// The frame has 8 bits per colour. A thin layer of smoke moves a colour by (difference x opacity), and what is below half a
// step is rounded away: with a hundred thin layers a bright rock or a road marking stops that far (0.5 / opacity steps) from
// the colour of the smoke, each colour channel for itself. Here the layers are mixed with 16 bits, and the result goes
// over the frame once, rounded once.
// With '[Particles] HalfRes' the picture has half the width and height: a quarter of the pixels to fill, dense smoke is cheap.

#pragma once

#include "driver.h"

#include <functional>

namespace dx11z
{
    class ParticleLayer
    {
    public:
        using CompileFn = std::function<bool( const char * source, std::size_t length, const char * entry, const char * profile, ComPtr<ID3DBlob> & blob )>;

        bool Create( ID3D11Device * device, const CompileFn & compile, bool reversed_z );
        void Release();
        [[nodiscard]] bool Ready() const { return m_FarPs && m_NearPs && m_DepthPs && m_HalfDepthPs && m_Vs && m_Constants; }

        // The empty layer: no light, all of the picture stays; its depth buffer gets the scene depth. 'depth' = n / w of the scene
        // (PackStencil), 'view' the clip rectangle of the view, 'light': the frame holds light above white (HDR).
        // 'half': the layer has half the width and height; its draws take HalfViewport, HalfRect and HalfScene.
        // Leaves its own states and targets bound. False when the picture cannot be made.
        bool Begin( ID3D11Device * device, ID3D11DeviceContext * context, UINT width, UINT height, ID3D11ShaderResourceView * depth, const D3D11_RECT & view, bool light, bool half );
        [[nodiscard]] bool Half() const { return m_Half; }
        [[nodiscard]] D3D11_VIEWPORT Viewport() const; // for the draws into the layer
        [[nodiscard]] D3D11_RECT Rect( const D3D11_RECT & full ) const; // a clip rectangle of the frame in pixels of the layer
        // n / w of the scene for each pixel of the layer; nullptr at full size, there the one given to Begin fits.
        [[nodiscard]] ID3D11ShaderResourceView * HalfScene() const { return m_Half ? m_HalfView.Get() : nullptr; }
        [[nodiscard]] ID3D11RenderTargetView * Target() const { return m_Target.Get(); }
        [[nodiscard]] ID3D11DepthStencilView * DepthTarget() const { return m_DepthTarget.Get(); }

        // How a particle goes into the layer: the colour as into the frame, the alpha keeps the share that stays.
        // 'adds': light on top (destination factor one), it covers nothing.
        static void LayerAlpha( D3D11_RENDER_TARGET_BLEND_DESC & blend, bool adds );

        // The layer over the frame, inside 'area'. 'depth' = n / w of the scene (PackStencil), 'view' the clip rectangle of the
        // view the depth belongs to. Leaves its own states bound, 'target' and 'depth_target' last.
        void Draw( ID3D11DeviceContext * context, ID3D11ShaderResourceView * depth, ID3D11RenderTargetView * target, ID3D11DepthStencilView * depth_target,
            const D3D11_RECT & area, const D3D11_RECT & view );

    private:
        // Fullscreen triangle inside 'area' with 'scene' at t1 and the constants for 'view'.
        bool Prepare( ID3D11DeviceContext * context, ID3D11ShaderResourceView * scene, const D3D11_VIEWPORT & viewport, const D3D11_RECT & area, const D3D11_RECT & view );

        ComPtr<ID3D11VertexShader> m_Vs;
        ComPtr<ID3D11PixelShader> m_FarPs, m_NearPs, m_DepthPs, m_HalfDepthPs;
        ComPtr<ID3D11Buffer> m_Constants;
        ComPtr<ID3D11BlendState> m_Blend;
        ComPtr<ID3D11DepthStencilState> m_FarDepth, m_NearDepth, m_FillDepth;
        ComPtr<ID3D11RasterizerState> m_Raster;
        ComPtr<ID3D11Texture2D> m_Texture, m_DepthTexture, m_HalfTexture;
        ComPtr<ID3D11DepthStencilView> m_DepthTarget;
        ComPtr<ID3D11RenderTargetView> m_Target, m_HalfTarget;
        ComPtr<ID3D11ShaderResourceView> m_View, m_HalfView;
        UINT m_Width = 0, m_Height = 0;
        bool m_Light = false;
        bool m_Half = false;
        bool m_ReversedZ = false;
    };
}
