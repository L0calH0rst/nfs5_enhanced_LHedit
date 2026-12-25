#pragma once

// HLSL source of particle_layer.cpp: the picture of the particles over the frame.

namespace dx11z::shaders
{
    // The particles were mixed in a picture of their own with one sample per pixel, tested against sample 0 of the scene depth.
    // The frame has up to eight samples per pixel. Where a car stands in front of the smoke, the pixels at its
    // edge hold both: some samples of the car, some of the road behind it. So a pixel with two depths far apart is drawn twice,
    // and the depth test of the frame sorts the samples: FarPS gives the samples behind 'split' the smoke of the neighbour pixel
    // that lies far away, NearPS gives the others the smoke of the near one. All other pixels are drawn once, by FarPS.
    // '[Particles] HalfRes': the layer has half the width and height, a quarter of the pixels to fill. Its depth takes from each 2 x 2
    // pixels the nearest one and the farthest one in turn, like a chess board. A pixel of the frame mixes the four texels
    // around it, those of its own depth count: the smoke behind a car does not run over its edge.
    inline constexpr char PARTICLE_LAYER[] = R"hlsl(
cbuffer LayerConstants : register( b0 )
{
    int4 g_Inside; // left, top, right, bottom of the view, the last two belong to it
    float4 g_Buffer; // x 1: the depth buffer is reversed (holds n / w), 0: 1 - n / w; y 1: the layer has half the size
};

Texture2D<float4> g_Layer : register( t0 ); // rgb light of the particles, a share of the picture behind them that stays
Texture2D<float> g_Scene : register( t1 ); // n / w of the scene, sample 0 (PackStencil): 1 at the near plane, 0 sky
Texture2D<float> g_Half : register( t2 ); // the same for the layer of half size

struct Out
{
    float4 m_Colour : SV_Target;
    float m_Depth : SV_Depth;
};

struct HalfOut
{
    float m_Near : SV_Target; // n / w
    float m_Depth : SV_Depth;
};

HalfOut HalfDepthPS( float4 position : SV_Position )
{
    int2 at = int2( position.xy );
    float4 d;
    [unroll] for ( int i = 0; i < 4; ++i )
        d[i] = g_Scene.Load( int3( clamp( at * 2 + int2( i & 1, i >> 1 ), g_Inside.xy, g_Inside.zw ), 0 ) );
    HalfOut output;
    output.m_Near = ( ( at.x + at.y ) & 1 ) != 0 ? max( max( d.x, d.y ), max( d.z, d.w ) ) : min( min( d.x, d.y ), min( d.z, d.w ) );
    output.m_Depth = g_Buffer.x > 0.5 ? output.m_Near : 1.0 - output.m_Near;
    return output;
}

float4 MainVS( uint id : SV_VertexID ) : SV_Position
{
    float2 corner = float2( ( id << 1 ) & 2, id & 2 );
    return float4( corner * float2( 2.0, -2.0 ) + float2( -1.0, 1.0 ), 0.5, 1.0 );
}

// The nearest and the farthest scene depth of the 3 x 3 pixels, and where they are. False: one surface, no edge.
bool Edge( int2 at, out float own, out float split, out int2 nearAt, out int2 farAt )
{
    own = g_Scene.Load( int3( at, 0 ) );
    float nearest = own;
    float farthest = own;
    nearAt = farAt = at;
    [unroll] for ( int i = 0; i < 9; ++i )
    {
        int2 place = clamp( at + int2( i % 3, i / 3 ) - 1, g_Inside.xy, g_Inside.zw );
        float d = g_Scene.Load( int3( place, 0 ) );
        if ( d > nearest )
        {
            nearest = d;
            nearAt = place;
        }
        if ( d < farthest )
        {
            farthest = d;
            farAt = place;
        }
    }
    split = 0.5 * ( nearest + farthest );
    return nearest - farthest > 0.02 * nearest;
}

// The mix of the four texels around a pixel, those of the depth 'own' count.
float4 HalfLayer( int2 at, float own )
{
    float2 place = ( float2( at ) + 0.5 ) * 0.5 - 0.5;
    int2 corner = int2( floor( place ) );
    float2 part = place - floor( place );
    float4 sum = 0.0;
    float weights = 0.0;
    [unroll] for ( int i = 0; i < 4; ++i )
    {
        int2 step = int2( i & 1, i >> 1 );
        int2 texel = clamp( corner + step, g_Inside.xy >> 1, g_Inside.zw >> 1 );
        float d = g_Half.Load( int3( texel, 0 ) );
        float off = abs( d - own ) / max( max( d, own ), 1e-7 ) / 0.05;
        float2 share = step == 1 ? part : 1.0 - part;
        float weight = share.x * share.y / ( 1.0 + off * off * off * off ) + 1e-6;
        sum += g_Layer.Load( int3( texel, 0 ) ) * weight;
        weights += weight;
    }
    return sum / weights;
}

// 'at' the pixel, 'from' the one with the depth that counts (itself or a neighbour).
float4 Layer( int2 at, int2 from )
{
    float4 colour = g_Layer.Load( int3( from, 0 ) );
    [branch] if ( g_Buffer.y > 0.5 )
        colour = HalfLayer( at, g_Scene.Load( int3( from, 0 ) ) );
    return colour;
}

Out Take( int2 at, int2 from, float split )
{
    Out output;
    output.m_Colour = Layer( at, from );
    if ( output.m_Colour.a >= 0.99999 && !any( output.m_Colour.rgb > 0.00001 ) )
        discard; // no particle here
    output.m_Depth = g_Buffer.x > 0.5 ? split : 1.0 - split;
    return output;
}

// The scene depth for the depth test of the layer: hidden particles cost nothing, as in the frame.
float DepthPS( float4 position : SV_Position ) : SV_Depth
{
    float d = g_Scene.Load( int3( int2( position.xy ), 0 ) );
    return g_Buffer.x > 0.5 ? d : 1.0 - d;
}

Out FarPS( float4 position : SV_Position )
{
    int2 at = int2( position.xy );
    float own, split;
    int2 nearAt, farAt;
    if ( !Edge( at, own, split, nearAt, farAt ) )
        return Take( at, at, 1.0 ); // in front of everything: all samples
    return Take( at, own < split ? at : farAt, split );
}

Out NearPS( float4 position : SV_Position )
{
    int2 at = int2( position.xy );
    float own, split;
    int2 nearAt, farAt;
    if ( !Edge( at, own, split, nearAt, farAt ) )
        discard;
    return Take( at, own >= split ? at : nearAt, split );
}
)hlsl";
}
