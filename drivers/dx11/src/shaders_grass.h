#pragma once

// HLSL source, compiled at start up. What the wheels tear out of the grass ('[Grass]', grass_draw.h), after TRACK_SUN of shaders_scene.h
// with LOOSE and LITTER of shaders_leaves.h. A blade is a bent strip of four pieces, a tuft four short blades on one root, a lump of
// earth has eight uneven faces, dust is a soft ball. No textures.

namespace dx11z::shaders
{
    inline constexpr char GRASS[] = R"hlsl(
struct GrassIn
{
    float3 m_Place : PLACE0;
    float4 m_Turn : TURN0;
    float4 m_Light : LIGHT0; // baked light of the ground; a 1 = in the air
    float4 m_Look : LOOK0; // size, kind (0 blade, 0.25 tuft, 0.5 lump), chance, bend or how dense the dust is
    float4 m_Tint : TINT0;
    float m_Ground : GROUND0;
};

struct GrassOut
{
    float4 m_Position : SV_Position;
    float2 m_Uv : TEXCOORD0; // blade: across -1 ... 1, along 0 ... 1; dust: -1 ... 1
    float3 m_Normal : TEXCOORD1;
    float3 m_World : TEXCOORD2;
    float3 m_CarLight : TEXCOORD3;
    float m_W : TEXCOORD4;
    nointerpolation float4 m_Light : TEXCOORD5;
    nointerpolation float4 m_Look : TEXCOORD6;
    nointerpolation float4 m_Tint : TEXCOORD7; // w blade: share of a pixel it is wide; dust: height of the ground against the eye
};

float4 GrassPlace( float3 world, float nearer, out float w )
{
    float4 at = mul( float4( world, 1.0 ), g_ClipOfWorld );
    w = at.w;
    float near_z = g_DepthOfW.x * nearer - g_DepthOfW.y * at.w;
#ifdef REVERSED_Z
    return float4( at.xy, near_z, at.w );
#else
    return float4( at.xy, at.w - near_z, at.w );
#endif
}

float3 GrassCarLight( float3 world )
{
    if ( g_ViewEye.w < 0.5 )
        return 0.0;
    float3 d = world - g_ViewEye.xyz;
    return CarLight( float3( dot( d, g_ViewRight.xyz ), dot( d, g_ViewUp.xyz ), -dot( d, g_ViewForward.xyz ) ) );
}

static const float2 g_Corners[6] = { float2( 0, 0 ), float2( 1, 0 ), float2( 0, 1 ), float2( 0, 1 ), float2( 1, 0 ), float2( 1, 1 ) };

GrassOut GrassVS( GrassIn input, uint id : SV_VertexID )
{
    GrassOut o = (GrassOut)0;
    o.m_Position = float4( 0.0, 0.0, -1.0, 1.0 );
    float away = length( input.m_Place - g_ViewEye.xyz ), pixel = away / g_ViewForward.w;
    float ends = g_ViewUp.w * lerp( 0.4, 1.0, input.m_Look.z ), there = saturate( ( ends - away ) / ( 0.12 * ends ) );
    if ( input.m_Look.x <= 0.0 || there <= 0.0 )
        return o;
    float chance = input.m_Look.z;
    float3 p, n;
    if ( input.m_Look.y < 0.1 )
    {
        float2 at = g_Corners[id % 6u];
        at = float2( at.x * 2.0 - 1.0, ( at.y + id / 6u ) * 0.25 );
        float size = input.m_Look.x * 0.17 * g_ViewRight.w * there, bend = ( input.m_Look.w - 0.3 ) * 1.1;
        float wide = lerp( 0.005, 0.010, frac( chance * 7.0 ) ) * g_ViewRight.w * there, drawn = max( wide, 1.1 * pixel );
        o.m_Tint.w = clamp( wide / drawn, 0.3, 1.0 );
        p = float3( at.x * 0.5 * drawn * ( 1.0 - 0.85 * at.y * at.y ), bend * size * at.y * at.y, ( at.y - 0.5 ) * size );
        n = normalize( float3( at.x * 0.45, 1.0, -2.0 * bend * at.y ) );
        o.m_Uv = at;
    }
    else if ( input.m_Look.y < 0.4 )
    {
        uint blade = id / 6u;
        float2 at = g_Corners[id % 6u];
        at.x = at.x * 2.0 - 1.0;
        float own = frac( chance * 17.0 + blade * 0.37 ), turn = blade * 1.7 + chance * 5.0, lean = lerp( 0.25, 0.8, own );
        float size = input.m_Look.x * 0.17 * g_ViewRight.w * lerp( 0.6, 1.0, own ) * there;
        float wide = lerp( 0.005, 0.009, own ) * g_ViewRight.w * there, drawn = max( wide, 1.1 * pixel );
        o.m_Tint.w = clamp( wide / drawn, 0.3, 1.0 );
        float2 dir = float2( cos( turn ), sin( turn ) );
        p = float3( dir.x * lean, dir.y * lean, 1.0 ) * at.y * size + float3( -dir.y, dir.x, 0.0 ) * at.x * 0.5 * drawn * ( 1.0 - 0.8 * at.y );
        n = normalize( float3( dir, -lean ) + float3( -dir.y, dir.x, 0.0 ) * at.x * 0.4 );
        o.m_Uv = at;
    }
    else
    {
        // Eight faces: a corner on each of three axes. The corners stand out unevenly.
        uint face = id / 3u, axis = id % 3u;
        float3 side = float3( ( face & 1u ) != 0u ? 1.0 : -1.0, ( face & 2u ) != 0u ? 1.0 : -1.0, ( face & 4u ) != 0u ? 1.0 : -1.0 );
        float3 reach = lerp( 0.65, 1.25, frac( chance * float3( 13.0, 29.0, 41.0 ) + side * 0.21 + 0.5 ) );
        float size = max( input.m_Look.x * 0.045 * g_ViewRight.w, 0.6 * pixel ) * there;
        p = float3( axis == 0u ? side.x * reach.x : 0.12 * side.y, axis == 1u ? side.y * reach.y * 0.8 : 0.1 * side.z, axis == 2u ? side.z * reach.z : 0.12 * side.x ) * size;
        n = normalize( side / reach + 1.6 * p / max( size, 1e-5 ) );
        o.m_Tint.w = 1.0;
        o.m_Uv = p.xz / max( size, 1e-5 );
    }
    float3 world = input.m_Place + Turned( input.m_Turn, p );
    if ( input.m_Light.a < 0.5 )
        world.y = max( world.y, input.m_Place.y - 0.004 );
    o.m_Position = GrassPlace( world, input.m_Light.a < 0.5 ? 1.0015 : 1.0, o.m_W );
    o.m_Normal = Turned( input.m_Turn, n );
    o.m_World = world;
    o.m_Light = input.m_Light;
    o.m_Look = input.m_Look;
    o.m_Tint.rgb = input.m_Tint.rgb;
    o.m_CarLight = GrassCarLight( world );
    return o;
}

float4 GrassPS( GrassOut input ) : SV_Target
{
    float cover = input.m_Tint.w;
    if ( g_DepthOfW.w < 0.5 )
        cover = 1.0;
    float3 albedo = input.m_Tint.rgb, normal = normalize( input.m_Normal );
    float snow = g_LeafSnow.w;
    if ( input.m_Look.y < 0.4 )
    {
        // Pale where it grew out of the ground, the rib a little brighter.
        albedo *= lerp( 1.25, 0.9, saturate( input.m_Uv.y * 2.5 ) ) * lerp( 1.12, 0.94, saturate( abs( input.m_Uv.x ) * 1.5 ) );
        snow *= 0.25;
    }
    else
    {
        float grain = LeafNoise( input.m_Uv * 5.0 + input.m_Look.z * 71.0 );
        albedo *= lerp( 0.7, 1.35, grain );
        // Some still carry their turf.
        if ( input.m_Look.z > 0.55 && input.m_Uv.x + 0.6 * grain > 0.65 )
            albedo = float3( 0.42, 0.50, 0.21 ) * lerp( 0.7, 1.2, grain );
        snow *= 0.7;
    }
    albedo = lerp( albedo * lerp( 1.0, 0.65, g_DepthOfW.z ), g_LeafSnow.rgb, snow );
    float3 colour = albedo * ( LitterLight( input.m_Position.xy, input.m_W, input.m_World, normal, input.m_Light, 0.3, input.m_Look.y < 0.4 ) + input.m_CarLight );
    colour = lerp( g_LeafFogColour.rgb, colour, LeafFog( input.m_W ) );
#ifndef HDR_FRAME
    colour = saturate( colour );
#endif
    return float4( colour, cover );
}

GrassOut DustVS( GrassIn input, uint id : SV_VertexID )
{
    GrassOut o = (GrassOut)0;
    o.m_Position = float4( 0.0, 0.0, -1.0, 1.0 );
    float radius = input.m_Look.x * 2.0, away = length( input.m_Place - g_ViewEye.xyz );
    // Not a wall before the eye.
    float there = saturate( ( away - 0.6 ) / ( radius + 0.8 ) ) * saturate( ( g_ViewUp.w - away ) / ( 0.2 * g_ViewUp.w ) );
    if ( id >= 6u || there * input.m_Look.w <= 0.0 )
        return o;
    float2 at = g_Corners[id] * 2.0 - 1.0;
    float turn = input.m_Look.z * 6.2832, s = sin( turn ), c = cos( turn );
    float3 world = input.m_Place + ( g_ViewRight.xyz * at.x + g_ViewUp.xyz * at.y ) * radius;
    o.m_Position = GrassPlace( world, 1.0, o.m_W );
    o.m_Uv = at;
    o.m_World = world;
    o.m_Normal = float3( c, s, 0.0 );
    o.m_Light = input.m_Light;
    o.m_Look = float4( input.m_Look.xyz, input.m_Look.w * there );
    o.m_Tint = float4( input.m_Tint.rgb, input.m_Ground );
    o.m_CarLight = GrassCarLight( input.m_Place );
    return o;
}

float4 DustPS( GrassOut input ) : SV_Target
{
    float2 uv = input.m_Uv, turned = float2( uv.x * input.m_Normal.x - uv.y * input.m_Normal.y, uv.x * input.m_Normal.y + uv.y * input.m_Normal.x );
    float2 cell = turned * 1.7 + input.m_Look.z * 57.0;
    float noise = LeafNoise( cell ) * 0.6 + LeafNoise( cell * 2.3 + 9.0 ) * 0.4;
    float ball = saturate( 1.0 - dot( uv, uv ) ), dense = ball * ball * saturate( noise * 2.2 - 0.35 );
    // Soft where it meets the ground.
    float alpha = 0.75 * input.m_Look.w * dense * saturate( ( input.m_World.y - input.m_Tint.w ) / 0.22 );
    clip( alpha - 0.002 );
    float3 albedo = lerp( input.m_Tint.rgb, g_LeafSnow.rgb, g_LeafSnow.w );
    float3 colour = albedo * ( LitterLight( input.m_Position.xy, input.m_W, input.m_World, float3( 0.0, 1.0, 0.0 ), input.m_Light, 0.0, true ) + input.m_CarLight );
    colour = lerp( g_LeafFogColour.rgb, colour, LeafFog( input.m_W ) );
#ifndef HDR_FRAME
    colour = saturate( colour );
#endif
    return float4( colour * alpha, alpha );
}
)hlsl";
}
