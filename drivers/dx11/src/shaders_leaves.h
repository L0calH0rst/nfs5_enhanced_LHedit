#pragma once

// HLSL source, compiled at start up. LITTER: what all small things on the ground share, after TRACK_SUN of shaders_scene.h with LOOSE.
// LEAVES after it: fallen leaves ('[Leaves]', leaf_draw.h). A leaf is a sheet of 2 x 2 faces, folded along its rib and curled; its
// outline and veins are worked out in the pixel shader, no texture.

namespace dx11z::shaders
{
    inline constexpr char LITTER[] = R"hlsl(
cbuffer LeafConstants : register( b0 )
{
    row_major float4x4 g_ClipOfWorld; // x, y as SV_Position, w = distance along the view
    float4 g_ViewRight; // axes of the view in the world; w scale of the size of the leaves
    float4 g_ViewUp; // w distance where the leaves end
    float4 g_ViewForward; // w height of a metre at distance 1 in pixels
    float4 g_ViewEye; // w 1 = the lights of the cars are bound
    float4 g_DepthOfW; // 1 - z = x / w - y; z wet 0 ... 1, w 1 = alpha to coverage
    float4 g_Grade; // night and weather on the world; w light: 0 baked colours, 1 new light by day, 2 baked and lamps, 3 new light of the night
    float4 g_LeafFog; // start, end, density, mode (-1 none)
    float4 g_LeafFogColour; // w exponent of the storm
    float4 g_LeafSnow; // w how much of it lies on them
    float4 g_LeafFogTable[64];
};

// The lights of the cars as the rain has them (PrecipLights in shaders_weather.h).
cbuffer PrecipLights : register( b1 )
{
    float4 g_LShape;
    int4 g_LCount;
    float4 g_LRearShape;
    float4 g_LUnused;
    float4 g_LColour[17];
    float4 g_LScale[17];
    row_major float4x4 g_LViewToLight[17];
    float4 g_LRearLeft[16];
    float4 g_LRearRight[16];
    row_major float4x4 g_LRearViewToLight[16];
};
Texture2D g_CarLightMap : register( t1 );
SamplerState g_CarLightSampler : register( s1 );

// As the scene has it on the road (MainPS), without the shine of the rain.
float3 CarLight( float3 v )
{
    float3 sum = 0.0;
    for ( int i = 0; i < g_LCount.x; ++i )
    {
        float3 l = mul( float4( v, 1.0 ), g_LViewToLight[i] ).xyz;
        float iz = l.z * g_LScale[i].y, ix = l.x * g_LScale[i].x;
        if ( iz > 0.5 && iz < 126.5 && abs( ix ) < 62.5 )
        {
            float map = g_CarLightMap.SampleLevel( g_CarLightSampler, float2( ( ix + 64.5 ) / 128.0, ( iz + 0.5 ) / 128.0 ), 0 ).r * 255.0;
            sum += g_LColour[i].rgb * ( max( map - abs( l.y * g_LScale[i].z ), 0.0 ) / 256.0 );
        }
    }
    for ( int r = 0; r < g_LCount.y; ++r )
    {
        float3 rear = mul( float4( v, 1.0 ), g_LRearViewToLight[r] ).xyz;
        float d = rear.z - ( g_LRearLeft[r].w > 0.0 ? g_LRearLeft[r].w : g_LRearShape.x );
        if ( d > -0.3 && d < g_LRearShape.y * 6.0 )
        {
            float along = exp( -max( d, 0.0 ) / g_LRearShape.y ) * saturate( ( d + 0.3 ) / 0.3 ), up = exp( -abs( rear.y ) / 1.2 );
            float spread = g_LRearShape.w * ( 1.0 + max( d, 0.0 ) * 0.5 ), a = rear.x - g_LRearShape.z, b = rear.x + g_LRearShape.z;
            sum += ( g_LRearLeft[r].rgb * exp( -a * a / ( spread * spread ) ) + g_LRearRight[r].rgb * exp( -b * b / ( spread * spread ) ) ) * ( along * up );
        }
    }
    return sum;
}

float3 Turned( float4 q, float3 v )
{
    return v + 2.0 * cross( q.xyz, cross( q.xyz, v ) + q.w * v );
}

float LeafFog( float w )
{
    float z = 1.0 - ( g_DepthOfW.x / max( w, 1e-3 ) - g_DepthOfW.y ), fog = 1.0;
    if ( g_LeafFog.w > -0.5 && g_LeafFog.w < 0.5 )
    {
        uint k = (uint)( saturate( z ) * 255.0 + 0.5 );
        fog = g_LeafFogTable[k >> 2][k & 3u];
    }
    else if ( g_LeafFog.w > 2.5 )
        fog = ( g_LeafFog.y - z ) / max( g_LeafFog.y - g_LeafFog.x, 1e-6 );
    else if ( g_LeafFog.w > 1.5 )
        fog = exp( -( g_LeafFog.z * w ) * ( g_LeafFog.z * w ) );
    else if ( g_LeafFog.w > 0.5 )
        fog = exp( -g_LeafFog.z * w );
    fog = saturate( fog );
    return g_LeafFogColour.w > 1.0 ? pow( fog, g_LeafFogColour.w ) : fog;
}

float LeafNoise( float2 p )
{
    float2 i = floor( p ), f = frac( p );
    f = f * f * ( 3.0 - 2.0 * f );
    float4 h = frac( sin( float4( dot( i, float2( 127.1, 311.7 ) ), dot( i + float2( 1, 0 ), float2( 127.1, 311.7 ) ),
        dot( i + float2( 0, 1 ), float2( 127.1, 311.7 ) ), dot( i + 1.0, float2( 127.1, 311.7 ) ) ) ) * 43758.5453 );
    return lerp( lerp( h.x, h.y, f.x ), lerp( h.z, h.w, f.x ), f.y );
}

// Light on a thing: that of the ground below when it lies on it (baked_light.a 0), else that of the place in the air. 'shape': how much its slope tells.
// 'thin': light comes through it, it is as bright from all sides.
float3 LitterLight( float2 pixel, float w, float3 world, float3 normal, float4 baked_light, float shape, bool thin = false )
{
    float mode = g_Grade.w;
    bool loose = g_LooseTexel.x > 0.0; // nothing bound = 0
    float3 baked = baked_light.rgb * ( mode > 0.5 && mode < 1.5 ? 1.0 : g_Grade.rgb );
    float3 around = baked;
    if ( loose && thin )
        around = LooseLightOn( world, normalize( normalize( g_LooseSun.xyz - world ) + float3( 0.0, 1.0, 0.0 ) ), baked );
    else if ( loose )
        around = LooseLight( pixel, w, baked );
    float relief = 1.0 - shape + shape * abs( normal.y );
    if ( loose )
        relief *= 0.86 + 0.28 * abs( dot( normal, normalize( g_LooseSun.xyz - world ) ) );
    float3 light = around;
    if ( mode > 0.5 )
    {
        float4 ground = g_TrackSun.Load( int3( pixel, 0 ) );
        float off = ground.a > 0.0 ? abs( ground.a / w - 1.0 ) : 1.0;
        float same = saturate( ( 0.06 - off ) / 0.03 ) * ( baked_light.a < 0.5 ? 1.0 : 0.0 );
        if ( mode > 1.5 && mode < 2.5 )
            light = baked + ground.rgb * saturate( ( 0.06 - off ) / 0.03 );
        else
            light = lerp( around, ground.rgb, same );
        if ( mode < 1.5 )
            light *= g_Grade.rgb;
    }
    return light * relief;
}
)hlsl";

    inline constexpr char LEAVES[] = R"hlsl(
struct LeafIn
{
    float3 m_Place : PLACE0;
    float4 m_Turn : TURN0;
    float4 m_Light : LIGHT0; // baked light of the ground; a 1 = in the air
    float4 m_Look : LOOK0; // length, colour, chance, curl
    float m_Ground : GROUND0;
};

struct LeafOut
{
    float4 m_Position : SV_Position;
    float2 m_Uv : TEXCOORD0; // across and along the leaf, -1 ... 1
    float3 m_Normal : TEXCOORD1;
    float3 m_World : TEXCOORD2;
    float3 m_CarLight : TEXCOORD3;
    float m_W : TEXCOORD4;
    nointerpolation float4 m_Light : TEXCOORD5;
    nointerpolation float4 m_Look : TEXCOORD6;
};

LeafOut LeafVS( LeafIn input, uint id : SV_VertexID )
{
    LeafOut o = (LeafOut)0;
    o.m_Position = float4( 0.0, 0.0, -1.0, 1.0 );
    float away = length( input.m_Place - g_ViewEye.xyz );
    // Far away fewer and fewer of them, each one shrinks before it goes.
    float ends = g_ViewUp.w * lerp( 0.35, 1.0, input.m_Look.z ), there = saturate( ( ends - away ) / ( 0.12 * ends ) );
    if ( input.m_Look.x <= 0.0 || there <= 0.0 )
        return o;
    // At least about a pixel and a half: thinner ones would only flicker.
    float size = max( input.m_Look.x * 0.2 * g_ViewRight.w, 1.5 * away / g_ViewForward.w ) * there;

    static const float2 corners[6] = { float2( 0, 0 ), float2( 1, 0 ), float2( 0, 1 ), float2( 0, 1 ), float2( 1, 0 ), float2( 1, 1 ) };
    uint face = id / 6u;
    float2 at = corners[id % 6u] + float2( face & 1u, face >> 1u ) - 1.0; // -1 ... 1
    float side = ( face & 1u ) != 0u ? 1.0 : -1.0;
    float wide = lerp( 0.62, 0.95, frac( input.m_Look.z * 7.0 ) );
    float fold = lerp( 0.08, 0.55, input.m_Look.w ), curl = ( frac( input.m_Look.w * 5.0 ) - 0.25 ) * 0.5;
    float3 p = float3( at.x * wide, fold * abs( at.x ) * wide + curl * at.y * at.y, at.y ) * 0.5 * size;
    float3 n = normalize( float3( -side * fold, 1.0, -2.0 * curl * at.y ) );
    float3 world = input.m_Place + Turned( input.m_Turn, p );
    if ( input.m_Light.a < 0.5 )
        world.y = max( world.y, input.m_Place.y - 0.004 );

    float4 clip_at = mul( float4( world, 1.0 ), g_ClipOfWorld );
    // The depth of the game, 1 - z = scale / w - offset, a little nearer for those on the ground: the road is computed on the CPU.
    float near_z = g_DepthOfW.x * ( input.m_Light.a < 0.5 ? 1.0015 : 1.0 ) - g_DepthOfW.y * clip_at.w;
#ifdef REVERSED_Z
    o.m_Position = float4( clip_at.xy, near_z, clip_at.w );
#else
    o.m_Position = float4( clip_at.xy, clip_at.w - near_z, clip_at.w );
#endif
    o.m_Uv = at;
    o.m_Normal = Turned( input.m_Turn, n );
    o.m_World = world;
    o.m_W = clip_at.w;
    o.m_Light = input.m_Light;
    o.m_Look = input.m_Look;
    if ( g_ViewEye.w > 0.5 )
    {
        float3 d = world - g_ViewEye.xyz;
        o.m_CarLight = CarLight( float3( dot( d, g_ViewRight.xyz ), dot( d, g_ViewUp.xyz ), -dot( d, g_ViewForward.xyz ) ) );
    }
    return o;
}

float4 LeafPS( LeafOut input, bool front : SV_IsFrontFace ) : SV_Target
{
    float2 uv = input.m_Uv;
    float chance = input.m_Look.z, t = saturate( uv.y * 0.5 + 0.5 ); // 0 at the stalk
    // Outline: a round leaf with a tip, or one with lobes like a maple or an oak.
    float blade = saturate( ( t - 0.12 ) / 0.88 );
    float edge = pow( saturate( sin( 3.14159 * pow( blade, 0.72 ) ) ), 0.8 ) * 0.92;
    float lobed = step( 0.55, frac( chance * 13.0 ) );
    edge *= 1.0 - lobed * 0.34 * ( 0.5 + 0.5 * cos( blade * 6.2832 * ( 2.0 + floor( frac( chance * 29.0 ) * 2.0 ) ) + 2.5 ) );
    edge = max( edge * step( 0.001, blade ), 0.035 * step( t, 0.4 ) ); // and the stalk
    float inside = edge - abs( uv.x ), soft = max( fwidth( inside ), 1e-4 );
    float cover = saturate( inside / soft + 0.5 ) * saturate( ( 1.0 - abs( uv.y ) ) / max( fwidth( uv.y ), 1e-4 ) + 0.5 );
    if ( g_DepthOfW.w < 0.5 )
        clip( cover - 0.5 );
    clip( cover - 0.03 );

    // Colour: green, yellow, orange, brown; each leaf browner at its edge and in spots.
    float2 cell = uv * float2( 2.2, 3.0 ) + chance * 61.0;
    float spots = LeafNoise( cell ) * 0.6 + LeafNoise( cell * 2.7 ) * 0.4, rim = 1.0 - saturate( inside * 3.5 );
    float hue = saturate( input.m_Look.y + ( spots - 0.5 ) * 0.35 + rim * 0.12 );
    static const float3 ramp[5] = { float3( 0.42, 0.50, 0.14 ), float3( 0.92, 0.76, 0.22 ), float3( 0.95, 0.56, 0.16 ), float3( 0.72, 0.36, 0.13 ), float3( 0.44, 0.27, 0.15 ) };
    float place = hue * 3.999;
    uint k = (uint)place;
    float3 albedo = lerp( ramp[k], ramp[min( k + 1u, 4u )], place - k ) * lerp( 0.75, 1.2, frac( chance * 3.0 ) ) * lerp( 0.8, 1.1, spots );
    // Rib and side veins, gone where they are smaller than a pixel.
    float vein = saturate( 1.0 - abs( uv.x ) / 0.045 );
    float across = abs( frac( ( t - abs( uv.x ) * 0.35 ) * 6.0 ) - 0.5 );
    vein = max( vein, 0.6 * saturate( 1.0 - ( 0.5 - across ) / 0.07 ) );
    albedo *= 1.0 + 0.35 * vein * saturate( 1.0 - fwidth( uv.x ) * 6.0 );
    float3 normal = normalize( input.m_Normal );
    bool upper = dot( normal, g_ViewEye.xyz - input.m_World ) > 0.0;
    if ( !upper )
        albedo = lerp( albedo, dot( albedo, 0.333 ), 0.25 ) * 1.1; // paler from below
    albedo *= lerp( 1.0, 0.62, g_DepthOfW.z );
    albedo = lerp( albedo, g_LeafSnow.rgb, g_LeafSnow.w * lerp( 0.35, 1.0, spots ) * saturate( abs( normal.y ) * 1.5 - 0.3 ) );

    float3 colour = albedo * ( LitterLight( input.m_Position.xy, input.m_W, input.m_World, normal, input.m_Light, 0.18 ) + input.m_CarLight );
    colour = lerp( g_LeafFogColour.rgb, colour, LeafFog( input.m_W ) );
#ifndef HDR_FRAME
    colour = saturate( colour );
#endif
    return float4( colour, cover );
}
)hlsl";
}
