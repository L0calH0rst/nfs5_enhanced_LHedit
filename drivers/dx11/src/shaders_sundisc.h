// shaders_sundisc.h – The sun in the sky ('[SunShadows] VisibleSun', driver_sundisc.cpp).
#pragma once

namespace dx11z::shaders
{
    inline constexpr char SUN_DISC[] = R"hlsl(
cbuffer SunDiscConstants : register( b0 )
{
    float4 g_Viewport; // fx, fy, cx, cy of the game
    row_major float4x4 g_ViewOfClip;
    float4 g_Scale; // xy game pixels per render pixel, z radius of the disc, w reach of the glow (radians)
    float4 g_WorldX; // view -> world x
    float4 g_WorldY; // view -> world y (up)
    float4 g_WorldZ; // view -> world z
    float4 g_Sun; // xyz direction of the sun in the world, w brightness 0..1
    float4 g_Colour; // rgb of its light, brightest channel 1
};

float4 DiscVS( uint id : SV_VertexID ) : SV_Position
{
    float2 corner = float2( ( id << 1 ) & 2, id & 2 );
    return float4( corner.x * 2.0 - 1.0, 1.0 - corner.y * 2.0, 0.0, 1.0 );
}

// Premultiplied: the disc covers the sky, the glow is added to it.
float4 DiscPS( float4 position : SV_Position ) : SV_Target
{
    float2 game = position.xy * g_Scale.xy;
    float3 ray = mul( float4( ( game.x - g_Viewport.z ) / g_Viewport.x, ( game.y - g_Viewport.w ) / g_Viewport.y, 1.0, 0.0 ), g_ViewOfClip ).xyz;
    float3 dir = normalize( float3( dot( g_WorldX.xyz, ray ), dot( g_WorldY.xyz, ray ), dot( g_WorldZ.xyz, ray ) ) );
    float angle = 2.0 * asin( min( 0.5 * length( dir - g_Sun.xyz ), 1.0 ) );
    float edge = max( fwidth( angle ), g_Scale.z * 0.08 );
    float disc = 1.0 - smoothstep( g_Scale.z - edge, g_Scale.z + edge, angle );
    float away = max( angle - g_Scale.z, 0.0 );
    float gone = saturate( 1.0 - angle / g_Scale.w );
    float glow = ( 0.7 * exp( -away / ( g_Scale.z * 1.1 ) ) + 0.28 * exp( -away / ( g_Scale.w * 0.22 ) ) ) * gone * gone;
    // The disc is almost white and the brightest; the glow has the hue of the light and gets whiter towards the disc.
    float3 around = lerp( g_Colour.rgb, float3( 1.0, 1.0, 1.0 ), 0.45 + 0.35 * exp( -away / g_Scale.z ) );
    float3 colour = lerp( around * glow, lerp( g_Colour.rgb, float3( 1.0, 1.0, 1.0 ), 0.94 ), disc );
    // Half a step of noise against bands in the glow.
    float noise = frac( 52.9829189 * frac( dot( position.xy, float2( 0.06711056, 0.00583715 ) ) ) ) - 0.5;
    return float4( max( colour * g_Sun.w + noise / 255.0 * step( 0.002, glow + disc ), 0.0 ), max( disc, glow * 0.88 ) * g_Sun.w );
}
)hlsl";
}
