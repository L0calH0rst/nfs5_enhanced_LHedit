// loose_light.h – New light for what is not part of the fixed track: signs, crates, animals ('[SunShadows] NewLight'). They may be
// knocked over or walk about, so nothing is worked out for them alone: the scene shader takes the light their surroundings have
// (track_light.h, made of the new light) and the shadow maps of the sun (LooseLight in shaders_scene.h).

#pragma once

#include "sun_shadow.h"
#include "track_light.h"

namespace dx11z
{
    class LooseLight
    {
    public:
        // Slots of the scene shader.
        static constexpr UINT TEXTURES = 6; // the light around, the maps of the sun
        static constexpr UINT SAMPLER = 3;
        static constexpr UINT CONSTANTS = 2;

        // On a thread of its own, after FitSkyLight.
        struct Maps
        {
            TrackLight m_Around; // light in the shadow; its places count for all three
            TrackLight m_Night; // of the lamps at night
            TrackLight m_Ground; // with the sun, for smoke and spray
        };
        static bool Build( const TrackGeometry & track, const SunLight & light, Maps & out );

        bool SetMaps( ID3D11Device * device, const Maps & maps );
        // Once per frame, after the light of the track was drawn into a picture of width x height.
        bool Update( ID3D11DeviceContext * context, const SunShadow & sun, const SunShadow::View & view, bool night, UINT width, UINT height );

        [[nodiscard]] ID3D11ShaderResourceView * Around() const { return m_Around.Get(); }
        [[nodiscard]] ID3D11Buffer * Constants() const { return m_Constants.Get(); }
        [[nodiscard]] ID3D11ShaderResourceView * Ground() const { return m_Ground.Get(); }
        [[nodiscard]] const float * Origin() const { return m_Origin; }
        [[nodiscard]] float CellSize() const { return m_CellSize; }

    private:
        ComPtr<ID3D11ShaderResourceView> m_Around, m_Ground;
        ComPtr<ID3D11Buffer> m_Constants;
        float m_Origin[2] = {};
        float m_CellSize = 8.0f;
    };
}
