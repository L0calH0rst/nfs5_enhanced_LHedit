#pragma once

// HLSL source, compiled at start up. Parts that break off a car ('[Crash]', crash_parts.h), after GRASS of shaders_grass.h. Sheet metal
// and plastic are crumpled plates of six cells, glass is one cell, a screw a short tube with six sides, a strip has six pieces. No
// textures. What shines mirrors a plain sky and ground as bright as the light there, so nothing glows at night.

namespace dx11z::shaders
{
    inline constexpr char CRASH[] = R"hlsl(
static const float PLASTIC = 50.0 / 255.0, GLASS = 100.0 / 255.0, SCREW = 150.0 / 255.0, STRIP = 200.0 / 255.0;

bool IsPart( float look, float kind ) { return abs( look - kind ) < 0.05; }

float PartChance( float2 at, float seed ) { return frac( sin( dot( at, float2( 12.99, 78.23 ) ) + seed * 91.7 ) * 4373.5 ); }

// A corner of the part, 1 = its size. 'at' counts cells.
float3 PartCorner( float2 at, float kind, float chance, float bend )
{
    float a = PartChance( at, chance ), b = PartChance( at + 7.0, chance ), c = PartChance( at + 13.0, chance );
    if ( IsPart( kind, GLASS ) )
        return float3( at.x - 0.5 + ( a - 0.5 ) * 0.8, ( c - 0.5 ) * 0.12, at.y - 0.5 + ( b - 0.5 ) * 0.8 );
    if ( IsPart( kind, SCREW ) )
    {
        float turn = at.x * 1.04720, thick = lerp( 0.16, 0.42, frac( chance * 5.0 ) );
        return float3( cos( turn ) * thick * 0.5, sin( turn ) * thick * 0.5, at.y - 0.5 );
    }
    if ( IsPart( kind, STRIP ) )
    {
        float along = at.x / 6.0 - 0.5;
        return float3( ( at.y - 0.5 ) * 0.07 + sin( along * 5.0 + chance * 6.0 ) * 0.10 * bend, sin( along * 7.0 + bend * 6.0 ) * 0.035, along );
    }
    bool sheet = kind < 0.1;
    float2 p = float2( at.x / 3.0 - 0.5, at.y * 0.5 - 0.5 ) + ( float2( a, b ) - 0.5 ) * float2( 0.30, 0.45 );
    p.y *= lerp( 0.35, 0.9, frac( chance * 3.0 ) );
    return float3( p.x, ( c - 0.5 ) * ( sheet ? 0.20 : 0.05 ) + ( bend - 0.4 ) * ( sheet ? 0.55 : 0.35 ) * p.x * p.x, p.y );
}

GrassOut PartVS( GrassIn input, uint id : SV_VertexID )
{
    GrassOut o = (GrassOut)0;
    o.m_Position = float4( 0.0, 0.0, -1.0, 1.0 );
    float kind = input.m_Look.y, chance = input.m_Look.z, away = length( input.m_Place - g_ViewEye.xyz ), pixel = away / g_ViewForward.w;
    float there = saturate( ( g_ViewUp.w - away ) / ( 0.12 * g_ViewUp.w ) );
    if ( input.m_Look.x <= 0.0 || there <= 0.0 || ( IsPart( kind, GLASS ) && id >= 6u ) )
        return o;
    float size = input.m_Look.x * 0.5 * there, drawn = max( size, 1.3 * pixel );
    uint cell = id / 6u, first = id % 6u < 3u ? 0u : 3u;
    float2 from = kind < 0.3 ? float2( cell % 3u, cell / 3u ) : IsPart( kind, GLASS ) ? 0.0 : float2( cell, 0.0 );
    float3 a = PartCorner( from + g_Corners[first], kind, chance, input.m_Look.w ), b = PartCorner( from + g_Corners[first + 1u], kind, chance, input.m_Look.w );
    float3 c = PartCorner( from + g_Corners[first + 2u], kind, chance, input.m_Look.w ), p = PartCorner( from + g_Corners[id % 6u], kind, chance, input.m_Look.w );
    float3 n = cross( c - a, b - a );
    // Both triangles of a cell turn the same way; a strip and a tube bend smoothly.
    n = IsPart( kind, SCREW ) ? float3( p.xy, 0.0 ) + 1e-4 : n * ( n.y < 0.0 && kind < 0.5 ? -1.0 : 1.0 );
    float3 world = input.m_Place + Turned( input.m_Turn, p * drawn );
    if ( input.m_Light.a < 0.5 )
        world.y = max( world.y, input.m_Place.y - 0.02 * size - ( IsPart( kind, SCREW ) ? 1.0 : 0.0 ) );
    o.m_Position = GrassPlace( world, input.m_Light.a < 0.5 ? 1.0015 : 1.0, o.m_W );
    o.m_Uv = p.xz;
    o.m_Normal = Turned( input.m_Turn, normalize( n ) );
    o.m_World = world;
    o.m_Light = input.m_Light;
    o.m_Look = input.m_Look;
    o.m_Tint = float4( input.m_Tint.rgb, clamp( size * size / ( drawn * drawn ), 0.25, 1.0 ) );
    o.m_CarLight = GrassCarLight( world );
    return o;
}

float4 PartPS( GrassOut input ) : SV_Target
{
    float kind = input.m_Look.y, chance = input.m_Look.z, cover = input.m_Tint.w;
    float3 albedo = input.m_Tint.rgb, normal = normalize( input.m_Normal ), eye = normalize( g_ViewEye.xyz - input.m_World );
    bool behind = dot( normal, eye ) < 0.0;
    normal = behind ? -normal : normal;
    float grain = LeafNoise( input.m_Uv * 9.0 + chance * 71.0 );
    float metal = 0.0, shine = 0.05;
    if ( kind < 0.1 )
    {
        // Paint on one face, bare metal on the other and where it is scratched.
        bool bare = behind || grain > 0.80;
        albedo = bare ? float3( 0.62, 0.63, 0.66 ) * lerp( 0.7, 1.1, grain ) : albedo;
        metal = bare ? 0.55 : 0.0;
        shine = bare ? 0.45 : 0.06;
    }
    else if ( IsPart( kind, PLASTIC ) )
        albedo = behind ? 0.13 : albedo * lerp( 0.8, 1.2, grain );
    else if ( IsPart( kind, GLASS ) )
    {
        shine = 0.10;
        cover *= albedo.b > 0.5 ? 0.5 : 0.85;
    }
    else if ( IsPart( kind, SCREW ) || albedo.r > 0.4 )
    {
        metal = 0.6;
        shine = 0.6;
        albedo *= lerp( 0.7, 1.1, grain );
    }
    float snow = g_LeafSnow.w * 0.35 * saturate( normal.y );
    float3 light = LitterLight( input.m_Position.xy, input.m_W, input.m_World, normal, input.m_Light, 0.3 ) + input.m_CarLight;
    float3 mirrored = reflect( -eye, normal );
    float rim = pow( 1.0 - saturate( dot( normal, eye ) ), 5.0 ), sky = lerp( 0.45, 1.6, smoothstep( -0.35, 0.45, mirrored.y ) );
    if ( g_LooseTexel.x > 0.0 )
        sky += 5.0 * pow( saturate( dot( mirrored, normalize( g_LooseSun.xyz - input.m_World ) ) ), 50.0 );
    float3 colour = albedo * ( 1.0 - metal ) + ( shine + ( 1.0 - shine ) * rim * 0.6 ) * sky * lerp( 1.0, albedo * 1.4, metal );
    colour = lerp( colour, g_LeafSnow.rgb, snow ) * light;
    colour = lerp( g_LeafFogColour.rgb, colour, LeafFog( input.m_W ) );
#ifndef HDR_FRAME
    colour = saturate( colour );
#endif
    return float4( colour, g_DepthOfW.w < 0.5 ? 1.0 : cover );
}
)hlsl";
}
