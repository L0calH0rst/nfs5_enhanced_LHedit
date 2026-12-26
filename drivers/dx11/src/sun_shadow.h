// sun_shadow.h – Shadows of the sun on the track (Direct3D part, apart from the driver so that a test tool can run it).
// The track of the game has its light in the corners, one every six metres: its shadows are wide smears. Here the shadow is
// drawn into a map from the sun, and the track once more over the finished frame, multiplied by (light with the sharp
// shadow) / (light as baked). Cars go into a map of their own every frame.

#pragma once

#include "baked_light.h"
#include "driver.h"
#include "track_geometry.h"

#include <functional>
#include <map>
#include <set>
#include <vector>

namespace dx11z
{
    class SunShadow
    {
    public:
        struct View
        {
            float m_ClipOfWorld[16] = {}; // row vectors; x, y as SV_Position, w = distance along the view
            float m_Eye[3] = {};
            float m_Forward[3] = {};
            float m_DepthScale = 0.5f, m_DepthOffset = 0.0f; // 1 - z = scale / w - offset
            float m_Fog[4] = { 0.0f, 0.0f, 0.0f, -1.0f }; // start, end, density, mode (-1 none)
            float m_FogPower = 1.0f;
            const std::uint8_t * m_FogTable = nullptr; // 256
            float m_Weather = 1.0f; // 1 clear ... 0 rain clouds: no shadows, the baked sun fades
            bool m_ReversedZ = true; // as REVERSED_Z of the shaders, for the depth of DrawLight
            float m_Night[3] = {}; // DrawNight: colour of the night on the world ('[Weather] NightLight' with the weather)
            bool m_TwoSided = false; // the scene has the backs of solid faces too ('[Dx11] ForceTwoSided')
        };

        struct Settings
        {
            float m_Strength = 1.0f;
            float m_NearSpan = 150.0f; // metres the maps are wide
            float m_FarSpan = 700.0f; // the shadows end at 0.7 of it
            float m_CarSpan = 60.0f; // cars near the camera: a map of their own with finer texels
            float m_FarCarSpan = 320.0f; // and the ones further away
            float m_CarEdge = 0.6f; // size of the sun for the shadows of leaves and fences against m_SunSize: a little sharper
            float m_CarSoftness = 1.2f; // the same for the shadows of cars: sharp at the car, soft far from it
            float m_CarContact = 1.0f; // strength of the dark on the ground below and beside the cars, 0 = none
            float m_Softness = 1.6f; // sharpest edge, texels
            float m_SunSize = 8.0f; // degrees from the middle to the rim
            float m_WidestEdge = 6.0f; // metres
            float m_LeastEdge = 1.2f; // metres, sharpest edge of what the track casts (cars: m_Softness)
            float m_Relight = 0.35f; // share of the baked shadows on level ground that goes
            float m_NewLight = 0.0f; // DrawLight: share of the new light (sky and sun from the shape of the track), the rest is the baked one
            float m_LampColour = 1.25f; // 'NewLight': colour power of the lamps, 1 = as in the baked light
            float m_LampDay = 1.2f; // strength of the lamps below roofs by day, 1 = as in the baked light
            float m_LampNight = 1.5f; // and of all lamps at night (DrawNight)
            float m_BakeShare = 0.0f; // DrawLight: share of the baked light (SetBake) against that of the corners
            float m_BakeCorners = 0.0f; // strength of its shade in corners, 1 = as worked out
            float m_Night = 0.0f; // DrawNight: share of the light worked out for the whole track (SetBake), 0 = only the lamps
            float m_Moon = 0.5f; // and the share of the moon in it; it stands where the sun of the day does
            int m_MapSize = 2048;
            bool m_Debug = false;
        };

        // A caster besides the track: 'mesh' from AddMesh, its place as row vectors (4 x 4).
        struct Caster
        {
            int m_Mesh = -1;
            float m_World[16] = {};
        };

        using CompileFn = std::function<bool( const char * source, std::size_t length, const char * entry, const char * profile, ComPtr<ID3DBlob> & blob )>;

        bool Create( ID3D11Device * device, const CompileFn & compile );
        void Release();
        bool SetTrack( ID3D11Device * device, const TrackGeometry & track, const SunLight & light, const Settings & settings );
        void ClearTrack();
        [[nodiscard]] bool Ready() const { return m_TrackBuffer && m_MapView; }

        // The texture of a material with holes; casters without one yet are left out.
        // 'whole': the texture has no holes, for 'NewLight' it is a wall or ground and no leaves.
        void SetImage( std::uint32_t material, ID3D11ShaderResourceView * view, bool whole );
        // A new mesh, or other corners for the mesh 'replace'. -1 on failure.
        int AddMesh( ID3D11Device * device, const std::vector<TrackVertex> & vertices, int replace = -1 );

        // The light of BakeTrack for the track of SetTrack; ClearTrack drops it.
        void SetBake( BakedLight && bake ) { m_Baked = std::move( bake ); }
        [[nodiscard]] bool HasBake() const { return m_Baked.Ready(); }
        // With the last DrawLight, same size: how much darker its light is through the shade in corners. nullptr without a bake.
        [[nodiscard]] ID3D11ShaderResourceView * CornerView() const { return m_Baked.Ready() ? m_CornerView.Get() : nullptr; }

        // For values that need nothing new: strength, softness, spans, test view.
        void SetSettings( const Settings & settings );

        // Leaves its own targets and states bound, 'target' and 'depth' last.
        void Draw( ID3D11DeviceContext * context, const View & view, const std::vector<Caster> & casters, ID3D11RenderTargetView * target,
            ID3D11DepthStencilView * depth, const D3D11_VIEWPORT & viewport, const D3D11_RECT & scissor );

        // 'NewLight', before the world is drawn: the light of the track as seen from 'view', a picture of width x height for the
        // scene shader (shaders::TRACK_SUN). Takes the place of Draw. Leaves its own targets and states bound. nullptr on failure.
        ID3D11ShaderResourceView * DrawLight( ID3D11DeviceContext * context, const View & view, const std::vector<Caster> & casters, UINT width, UINT height );

        // At night in place of DrawLight: only what the lamps of the track add, for the scene shader as well. Only the triangles near lamps
        // are drawn, elsewhere the picture stays 0. nullptr when the track has no lamps or on failure.
        // With NightWhole: the whole light of the whole track at night, for the scene shader in place of the darkened colours.
        ID3D11ShaderResourceView * DrawNight( ID3D11DeviceContext * context, const View & view, const std::vector<Caster> & casters, UINT width, UINT height );
        [[nodiscard]] bool NightWhole() const { return Ready() && m_NightWorldPs[0] && m_Baked.Ready() && m_Settings.m_Night > 0.0f; }
        [[nodiscard]] float NightShare() const { return m_Settings.m_Night; }
        void DropNight() { m_Settings.m_Night = 0.0f; } // until the next SetSettings: only the lamps
        // The same lamps at a car, as strong as DrawNight has them on the road: the roof and the sides together, as one colour.
        // What stands between is not looked at.
        void LampsAt( const float place[3], float light[3] ) const;
        // The lamps that shine by day or at night nearest to a place, nearest first: place, 1 / reach squared, colour with the brightest
        // channel at most 1, spare. How many there are within 'within' metres, at most 'most'.
        std::size_t NearLamps( const float place[3], bool night, float within, std::array<float, 8> * out, std::size_t most ) const;
        [[nodiscard]] bool HasNight() const { return m_NightVs && m_NightBuffer && m_NightLampView && m_LampListView; }

        [[nodiscard]] const SunLight & Light() const { return m_Light; }
        // For LooseLight: the maps of the track near (0) and far (1) as DrawLight or DrawNight left them.
        [[nodiscard]] const Settings & Set() const { return m_Settings; }
        [[nodiscard]] const float * MapOfWorld( int map ) const { return m_MapOfWorld[map]; }
        [[nodiscard]] ID3D11ShaderResourceView * Maps() const { return m_MapView.Get(); }
        [[nodiscard]] ID3D11SamplerState * Compare() const { return m_Compare.Get(); }
        [[nodiscard]] unsigned StaticDraws() const { return m_StaticDraws; }

    private:
        void Flat( const float point[3], float flat[2] ) const;
        void MapMatrix( const float centre[2], float span, float matrix[16] ) const;
        bool Upload( ID3D11DeviceContext * context, ID3D11Buffer * buffer, const void * data, std::size_t size ) const;
        void BindCasters( ID3D11DeviceContext * context, int map );
        void DrawMaps( ID3D11DeviceContext * context, const View & view, const std::vector<Caster> & casters );
        bool UploadConstants( ID3D11DeviceContext * context, const View & view, const std::vector<Caster> & casters, bool night = false );
        bool CreateLightTarget( ID3D11Device * device, UINT width, UINT height );
        void DrawLeaves( ID3D11DeviceContext * context, ID3D11RasterizerState * fronts );
        [[nodiscard]] bool LitAsWall( std::uint32_t material ) const { return m_Whole.find( material ) != m_Whole.end() || m_Hard.find( material ) != m_Hard.end(); }
        void DrawTrackDepth( ID3D11DeviceContext * context, const View & view, UINT width, UINT height );
        void DrawTrackFaces( ID3D11DeviceContext * context, ID3D11RasterizerState * fronts, ID3D11PixelShader * solid, ID3D11PixelShader * leaves );
        bool DrawNightWorld( ID3D11DeviceContext * context, const View & view, const std::vector<Caster> & casters, UINT width, UINT height );
        void DrawNightLamps( ID3D11DeviceContext * context, ID3D11RasterizerState * fronts, ID3D11PixelShader * solid, ID3D11PixelShader * leaves );
        ID3D11RasterizerState * Fronts( const View & view ) const;

        static constexpr int MAP_PLACES = 4; // near, far, cars near, cars far: the leaves of near and far lie at the same places
        static constexpr int MAPS = 6; // near, far, cars near, cars far, leaves near, leaves far
        struct Mesh
        {
            ComPtr<ID3D11Buffer> m_Buffer;
            UINT m_Count = 0;
            float m_Floor[4] = {}; // for the contact shadow: middle across and along, half width and half length of the lower half
            float m_Height = 0.0f;
        };

        ComPtr<ID3D11VertexShader> m_CasterVs, m_ReceiverVs;
        ComPtr<ID3D11PixelShader> m_LeavesPs, m_ReceiverPs;
        ComPtr<ID3D11InputLayout> m_Layout;
        ComPtr<ID3D11Buffer> m_Constants, m_CasterConstants, m_TrackBuffer;
        ComPtr<ID3D11Texture2D> m_Map;
        ComPtr<ID3D11ShaderResourceView> m_MapView;
        ComPtr<ID3D11DepthStencilView> m_MapDepth[MAPS];
        ComPtr<ID3D11DepthStencilState> m_CasterDepth, m_ReceiverDepth;
        ComPtr<ID3D11RasterizerState> m_CasterRaster, m_ReceiverRaster;
        std::array<ComPtr<ID3D11RasterizerState>, 2> m_LightRaster; // DrawLight, solid faces: without the backs, [1] in a mirrored view
        ComPtr<ID3D11BlendState> m_Multiply;
        ComPtr<ID3D11SamplerState> m_Compare, m_Wrap;
        // 'NewLight'
        ComPtr<ID3D11VertexShader> m_LightVs;
        ComPtr<ID3D11PixelShader> m_LightHolesPs, m_LightPs, m_LightLeavesPs;
        ComPtr<ID3D11Texture2D> m_LightTexture;
        ComPtr<ID3D11RenderTargetView> m_LightTarget;
        ComPtr<ID3D11ShaderResourceView> m_LightView;
        ComPtr<ID3D11DepthStencilView> m_LightDepth;
        ComPtr<ID3D11DepthStencilState> m_LightFirst[2], m_LightSecond; // by reversed z; the second pass takes what is equal
        ComPtr<ID3D11ShaderResourceView> m_LampView, m_LampListView; // lamps in tunnels, and which of them reach a triangle
        // The night
        ComPtr<ID3D11VertexShader> m_NightVs;
        ComPtr<ID3D11PixelShader> m_NightPs, m_NightLeavesPs;
        ComPtr<ID3D11PixelShader> m_NightWorldPs[4]; // the whole track: solid, leaves, with lamps solid, leaves. All or none
        ComPtr<ID3D11Buffer> m_NightBuffer;
        ComPtr<ID3D11ShaderResourceView> m_NightLampView;
        std::vector<TrackGeometry::NightPart> m_NightParts;
        std::vector<std::array<float, 8>> m_NightLampList; // place, 1 / reach squared, colour, spare; those that shine
        std::vector<std::array<float, 8>> m_DayLampList;
        UINT m_NightSolid = 0;
        BakedLight m_Baked;
        ComPtr<ID3D11RenderTargetView> m_CornerTarget;
        ComPtr<ID3D11ShaderResourceView> m_CornerView;
        std::vector<Mesh> m_Meshes;
        std::vector<TrackMaterial> m_Materials;
        std::map<std::uint32_t, ComPtr<ID3D11ShaderResourceView>> m_Images;
        std::set<std::uint32_t> m_Whole; // materials whose texture has no holes
        std::set<std::uint32_t> m_Hard; // with holes, but no leaves (IsHard)
        UINT m_AsSolid = 0; // first corner of TrackGeometry::m_AsSolid
        UINT m_SolidVertices = 0;
        SunLight m_Light;
        Settings m_Settings;
        float m_Low = 0.0f, m_High = 0.0f; // height of the track
        float m_Centre[2][2] = {};
        float m_MapOfWorld[MAP_PLACES][16] = {};
        bool m_Drawn[2] = {};
        unsigned m_StaticDraws = 0;
    };
}
