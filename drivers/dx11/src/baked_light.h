// baked_light.h – The picture BakeTrack made (track_bake.h), on the graphics card, for the light of the track (sun_shadow.h).

#pragma once

#include "driver.h"
#include "track_bake.h"

namespace dx11z
{
    class BakedLight
    {
    public:
        bool Set( ID3D11Device * device, const TrackBake & bake );
        void Clear() { *this = BakedLight(); }
        [[nodiscard]] bool Ready() const { return static_cast<bool>(m_Places); }
        // Corners at vertex slot 1, pictures at t3 ... t5, sampler s1. Without a picture nothing is bound: all zero.
        // 'night': the light of the lamps is that of the night.
        void Bind( ID3D11DeviceContext * context, bool night = false ) const;
        void BindNightPlaces( ID3D11DeviceContext * context ) const; // for the corners of TrackGeometry::m_Night
        static void Unbind( ID3D11DeviceContext * context );
        // Height of the picture over that of its part with lamps, 0 = no lamps.
        [[nodiscard]] float LampRows() const { return m_LampRows; }
        [[nodiscard]] float NightRows() const { return m_NightRows; }

    private:
        ComPtr<ID3D11Buffer> m_Places, m_NightPlaces;
        ComPtr<ID3D11ShaderResourceView> m_Views[4]; // light, light of the lamps, shade in corners and sky, lamps at night
        ComPtr<ID3D11SamplerState> m_Sampler;
        float m_LampRows = 0.0f, m_NightRows = 0.0f;
    };
}
