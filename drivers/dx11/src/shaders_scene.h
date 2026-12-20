#pragma once

// HLSL sources, compiled at start up (Driver::CreateShaders). The scene shader (D3D7 fixed function pipeline of the game for pre transformed vertices: two texture
// stages, specular add, alpha test and fog), present, movie and clear.

namespace dx11z::shaders
{
    inline constexpr char SCENE[] = R"hlsl(
cbuffer DrawConstants : register( b0 )
{
    float4 g_Target; // vertex offset in game pixels (x, y), 1 / width, 1 / height of the game
    int4 g_ColorOp[2]; // op, arg1, arg2, unused
    int4 g_AlphaOp[2];
    float4 g_Factor;
    float4 g_FogColor;
    float4 g_FogParams; // start, end, density, table mode
    int4 g_Flags; // fog enable, specular enable, alpha func, texture mask
    float4 g_AlphaRef; // x: reference 0 to 1, y: shore fade ('[Water] ShoreFade', alpha below it transparent), z/w: water far fade start/end (w)
    float4 g_Debug; // x: tint for '[Dx11] Measure = 2', y: edge pass, z: edge reference, w: '[Dx11] AlphaMipScale'
    float4 g_Head; // '[Dx11] Headlights': x on, y scale x, z scale z, w scale y
    float4 g_HeadColour;
    float4 g_HeadProjection; // fx, fy, cx, cy of the game projection
    row_major float4x4 g_ViewToLight;
    int4 g_Extra; // x: number of other racers' headlights (PLAN.md 9.11)
    float4 g_HeadHigh; // high beam of the player's light: factors on the z, x and y scales (PLAN.md 9.10)
    int4 g_Rear; // x: number of tail light glows (PLAN.md 11.5), y: 1 = lighthouse beam with a soft edge ('[Weather] BeamSoftEdge')
    float4 g_RearShape; // rear offset, reach, lamp x, lamp spread
    float4 g_Test; // test switches (BUGS.md B21): x '[Dx11] TestVertexAlpha', y '[Weather] NightEdgeLight'
    float4 g_Clip; // clip rectangle of the game in game pixels: left, top, right, bottom
    float4 g_Night; // rgb: factor, w: 0 off, 1 world, 2 sky, 3 light sprites (LFSP LfspNightGradeEx)
    float4 g_Weather; // x snow white amount (0 off), y desaturation, z slope (0 uniform, 1 only faces up), w test view (LFSP LfspWeatherFx)
    float4 g_Weather2; // x fog exponent (storm, 1 = as the game), yzw snow colour
    row_major float4x4 g_SnowToWorld; // screen side (xc, yc, wc, 1) to track space, for the slope of the snow
    float4 g_Wet; // 16.2a wet surfaces: x darkening (1 - factor, 0 = none), y class (1 road, 2 rough, 3 other track), z test view, w wet amount
    // The light arrays come last (the driver uploads only the used entries of each).
    float4 g_ExtraColour[16];
    row_major float4x4 g_ExtraViewToLight[16];
    float4 g_RearLeft[16]; // w: offset of this glow, 0 = g_RearShape.x (front glow of the turn signals, 11.5d)
    float4 g_RearRight[16];
    row_major float4x4 g_RearViewToLight[16];
};

Texture2D g_Texture0 : register( t0 );
Texture2D g_Texture1 : register( t1 );
SamplerState g_Sampler0 : register( s0 );
SamplerState g_Sampler1 : register( s1 );
Texture2D g_HeadMap : register( t2 );
SamplerState g_HeadSampler : register( s2 );
// Soft particles (PLAN.md 11.14a): z of the scene, sample 0, single sampled (PackStencil), on particle draws only.
Texture2D<float> g_SoftDepth : register( t3 );

struct VertexIn
{
    float4 m_Position : POSITION;
    float4 m_Diffuse : COLOR0;
    float4 m_Specular : COLOR1;
    float2 m_Uv0 : TEXCOORD0;
    float2 m_Uv1 : TEXCOORD1;
};

struct PixelIn
{
    float4 m_Position : SV_Position;
    float4 m_Diffuse : COLOR0;
    float4 m_Specular : COLOR1;
    float4 m_Uv : TEXCOORD0;
    float m_Depth : TEXCOORD1;
    float3 m_Light : TEXCOORD2;
    float3 m_View : TEXCOORD3;
    float m_EyeDepth : TEXCOORD4; // view depth w for the exponential fog
};

PixelIn MainVS( VertexIn input )
{
    PixelIn output;
    float rhw = input.m_Position.w;
    float w = ( rhw > 0.0 && rhw < 1e30 ) ? 1.0 / rhw : 1.0;

    // Game pixels to the render target; the offset (g_Target.xy) keeps clip edges on render pixel edges.
    // The game clips polygons a pixel inside its clip rectangle, the frame clears all of it: a sub view (rear view
    // mirror) kept a line of its clear colour at the edges. Corners that close to an edge go onto it.
    float2 at = input.m_Position.xy;
    if ( g_Clip.z > g_Clip.x + 4.0 && g_Clip.w > g_Clip.y + 4.0 )
    {
        at.x = at.x < g_Clip.x + 1.01 && at.x > g_Clip.x - 0.01 ? g_Clip.x : at.x;
        at.x = at.x > g_Clip.z - 1.01 && at.x < g_Clip.z + 0.01 ? g_Clip.z : at.x;
        at.y = at.y < g_Clip.y + 1.01 && at.y > g_Clip.y - 0.01 ? g_Clip.y : at.y;
        at.y = at.y > g_Clip.w - 1.01 && at.y < g_Clip.w + 0.01 ? g_Clip.w : at.y;
    }
    float2 ndc;
    ndc.x = ( at.x + g_Target.x ) * g_Target.z * 2.0 - 1.0;
    ndc.y = 1.0 - ( at.y + g_Target.y ) * g_Target.w * 2.0;

    output.m_Position = float4( ndc * w, saturate( input.m_Position.z ) * w, w );
    output.m_Diffuse = input.m_Diffuse.zyxw;
    output.m_Specular = input.m_Specular.zyxw;
    output.m_Uv = float4( input.m_Uv0, input.m_Uv1 );
    output.m_Depth = input.m_Position.z;
    output.m_EyeDepth = w;

    // Headlight space of the vertex: undo the game projection (x = xv * fx / zv + cx), then the
    // camera and headlight matrices. Affine in the view, so the interpolation is exact per pixel.
    output.m_Light = float3( 0.0, 0.0, -1.0 );
    output.m_View = float3( 0.0, 0.0, 0.0 );
    if ( g_Head.x > 0.0 && rhw > 0.0 && rhw < 1e30 )
    {
        float4 view = float4( ( input.m_Position.x - g_HeadProjection.z ) * w / g_HeadProjection.x,
            ( input.m_Position.y - g_HeadProjection.w ) * w / g_HeadProjection.y, w, 1.0 );
        output.m_Light = mul( view, g_ViewToLight ).xyz;
        output.m_View = view.xyz;
    }

    return output;
}

// Water reflections (doc/BUGS.md B15, way E): the vertex is taken back to the camera space of the game
// (screen -> clip xc, yc, wc -> view), mirrored at the water plane and projected again. The part of the
// original below the water is clipped, the depth is an own one of the reflection target (1 - near / w).
cbuffer MirrorConstants : register( b1 )
{
    float4 g_MirrorPlane; // n.xyz, d in view space, above the water > 0
    float4 g_MirrorViewport; // fx, fy, cx, cy
    row_major float4x4 g_ViewOfClip;
    row_major float4x4 g_ClipOfView;
};

struct MirrorOut
{
    float4 m_Position : SV_Position;
    float4 m_Diffuse : COLOR0;
    float4 m_Specular : COLOR1;
    float4 m_Uv : TEXCOORD0;
    float m_Depth : TEXCOORD1;
    float3 m_Light : TEXCOORD2;
    float3 m_View : TEXCOORD3;
    float m_EyeDepth : TEXCOORD4;
    float m_Clip : SV_ClipDistance0;
};

MirrorOut MirrorVS( VertexIn input )
{
    MirrorOut output;
    float rhw = input.m_Position.w;
    float w = ( rhw > 0.0 && rhw < 1e30 ) ? 1.0 / rhw : 1.0;

    float4 clip = float4( ( input.m_Position.x - g_MirrorViewport.z ) * w / g_MirrorViewport.x,
        ( input.m_Position.y - g_MirrorViewport.w ) * w / g_MirrorViewport.y, w, 1.0 );
    float3 view = mul( clip, g_ViewOfClip ).xyz;
    float above = dot( g_MirrorPlane.xyz, view ) + g_MirrorPlane.w;
    float3 mirrored = view - 2.0 * above * g_MirrorPlane.xyz;
    float3 c = mul( float4( mirrored, 1.0 ), g_ClipOfView ).xyz;

    // Screen x = xc / wc * fx + cx, as homogeneous coordinates so the hardware clips at the camera.
    float sx = c.x * g_MirrorViewport.x + ( g_MirrorViewport.z + g_Target.x ) * c.z;
    float sy = c.y * g_MirrorViewport.y + ( g_MirrorViewport.w + g_Target.y ) * c.z;
    output.m_Position = float4( sx * g_Target.z * 2.0 - c.z, c.z - sy * g_Target.w * 2.0, c.z - 0.05, c.z );
    output.m_Diffuse = input.m_Diffuse.zyxw;
    output.m_Specular = input.m_Specular.zyxw;
    output.m_Uv = float4( input.m_Uv0, input.m_Uv1 );
    output.m_Depth = input.m_Position.z;
    output.m_Light = float3( 0.0, 0.0, -1.0 );
    output.m_View = float3( 0.0, 0.0, 0.0 );
    output.m_EyeDepth = c.z; // the fog of the reflected point
    output.m_Clip = above;
    return output;
}

float4 Argument( int arg, float4 current, float4 diffuse, float4 specular, float4 tex )
{
    float4 value;

    int source = arg & 0x0F;
    if ( source == 0 )
        value = diffuse;
    else if ( source == 1 )
        value = current;
    else if ( source == 2 )
        value = tex;
    else if ( source == 3 )
        value = g_Factor;
    else
        value = specular;

    if ( ( arg & 0x10 ) != 0 )
        value = 1.0 - value;
    if ( ( arg & 0x20 ) != 0 )
        value = value.aaaa;

    return value;
}

float4 Combine( int op, float4 a1, float4 a2, float4 current, float4 diffuse, float4 tex )
{
    switch ( op )
    {
    case 2:
        return a1;
    case 3:
        return a2;
    case 4:
        return a1 * a2;
    case 5:
        return a1 * a2 * 2.0;
    case 6:
        return a1 * a2 * 4.0;
    case 7:
        return a1 + a2;
    case 8:
        return a1 + a2 - 0.5;
    case 9:
        return ( a1 + a2 - 0.5 ) * 2.0;
    case 10:
        return a1 - a2;
    case 11:
        return a1 + a2 - a1 * a2;
    case 12:
        return lerp( a2, a1, diffuse.a );
    case 13:
        return lerp( a2, a1, tex.a );
    case 14:
        return lerp( a2, a1, g_Factor.a );
    case 15:
        return a1 + a2 * ( 1.0 - tex.a );
    case 16:
        return lerp( a2, a1, current.a );
    default:
        return current;
    }
}

float4 RunStage( int stage, float4 current, float4 diffuse, float4 specular, float4 tex )
{
    int4 color = g_ColorOp[stage];
    int4 alpha = g_AlphaOp[stage];

    float4 c1 = Argument( color.y, current, diffuse, specular, tex );
    float4 c2 = Argument( color.z, current, diffuse, specular, tex );
    float3 rgb = Combine( color.x, c1, c2, current, diffuse, tex ).rgb;

    float a = current.a;

    if ( alpha.x > 1 )
    {
        float4 a1 = Argument( alpha.y, current, diffuse, specular, tex );
        float4 a2 = Argument( alpha.z, current, diffuse, specular, tex );
        a = Combine( alpha.x, a1, a2, current, diffuse, tex ).a;
    }

    return saturate( float4( rgb, a ) );
}

bool AlphaPasses( float a )
{
    int func = g_Flags.z;
    float ref = g_AlphaRef.x;

    switch ( func )
    {
    case 1:
        return false;
    case 2:
        return a < ref;
    case 3:
        return a == ref;
    case 4:
        return a <= ref;
    case 5:
        return a > ref;
    case 6:
        return a != ref;
    case 7:
        return a >= ref;
    default:
        return true;
    }
}

float4 Pipeline( float4 diffuse, float4 specular, float4 tex0, float4 tex1 )
{
    float4 current = diffuse;
    if ( g_ColorOp[0].x > 1 )
    {
        current = RunStage( 0, current, diffuse, specular, tex0 );
        if ( g_ColorOp[1].x > 1 )
            current = RunStage( 1, current, diffuse, specular, tex1 );
    }
    if ( g_Flags.y != 0 )
        current.rgb = saturate( current.rgb + specular.rgb );
    return current;
}

#ifdef EARLYZ
[earlydepthstencil]
#endif
float4 MainPS( PixelIn input ) : SV_Target
{
    float4 diffuse = input.m_Diffuse;
    if ( g_Test.x > 0 )
        diffuse.a = 1.0;
    float4 specular = input.m_Specular;
    bool nightWorld = g_Night.w > 0.5 && g_Night.w < 1.5;
    float3 nightMul = nightWorld ? g_Night.rgb : float3( 1.0, 1.0, 1.0 );
    float4 diffuseBase = diffuse; // without headlights: the night factor only darkens this part

    float4 tex0 = ( g_Flags.w & 1 ) ? g_Texture0.Sample( g_Sampler0, input.m_Uv.xy ) : float4( 1, 1, 1, 1 );
    float4 tex1 = ( g_Flags.w & 2 ) ? g_Texture1.Sample( g_Sampler1, input.m_Uv.zw ) : float4( 1, 1, 1, 1 );

    // Lighthouse beam: four faces, texture u 0.02 at the lamp to 0.98 at the far end, v 0.98 on the middle line of the beam to
    // 0.02 at the outer edges. The game's texture is nowhere clear (alpha 12 of 255 outside the light, 26 at the far end), so
    // the faces showed as a box. Here a cone of light instead: brightest on the middle line, wider and weaker with the
    // distance, zero at every edge of the faces but the one at the lamp. Widths and brightness fitted to the texture.
    if ( g_Rear.y > 0 )
    {
        float along = saturate( ( input.m_Uv.x - 0.02 ) / 0.96 );
        float side = saturate( ( 0.98 - input.m_Uv.y ) / 0.96 );
        float width = 0.12 + 0.46 * along;
        float across = exp( -0.693 * side * side / ( width * width ) ) * ( 1.0 - smoothstep( 0.55, 1.0, side ) );
        float reach = pow( saturate( 1.0 - along * along ), 1.5 ) * smoothstep( -0.02, 0.05, along );
        tex0 = float4( 1.0, 1.0, 1.0, 0.46 * across * reach );
    }

    // Snow white (LFSP SnowWhite, g_Weather.x > 0, track draws only): the vertices carry no normals, the face normal comes
    // from the screen derivatives of the position in track space. Facing the camera, y = up. Before any discard: the
    // derivatives need all pixels of the quad.
    float snowUp = 1.0;
    float3 snowNormal = float3( 0.0, 1.0, 0.0 );
#ifndef MIRROR_PASS
    if ( g_Weather.x > 0.0 && ( g_Weather.z > 0.0 || g_Weather.w > 0.5 ) && g_Head.x > 0.0 && g_SnowToWorld[3].w > 0.5 )
    {
        float3 p = mul( float4( input.m_View, 1.0 ), g_SnowToWorld ).xyz;
        float3 n = cross( ddx( p ), ddy( p ) );
        float len = length( n );
        if ( len > 1e-12 )
        {
            n /= len;
            if ( dot( n, g_SnowToWorld[3].xyz - p ) < 0.0 )
                n = -n;
            snowNormal = n;
            snowUp = smoothstep( 0.35, 0.85, n.y );
        }
    }
#endif

    // Shore textures fade out towards the water: the lower alpha range becomes transparent, the rest ramps up.
    if ( g_AlphaRef.y > 0.0 )
    {
        tex0.a = saturate( ( tex0.a - g_AlphaRef.y ) / ( 1.0 - g_AlphaRef.y ) );
        // B33 ('[Water] ShoreWaterLight'): the see-through part takes the light colour of the water, the opaque ground keeps
        // its own; at dusk the shore is lit warm and bright, the water cool and dark, and the edge between them stood out.
        if ( g_Test.w > 0.0 )
        {
            uint packed = (uint)( g_Test.z + 0.5 );
            float3 water = float3( ( packed >> 16 ) & 255, ( packed >> 8 ) & 255, packed & 255 ) / 255.0;
            diffuseBase.rgb = lerp( diffuseBase.rgb, water, g_Test.w * ( 1.0 - tex0.a ) );
        }
    }

    // '[Dx11] AlphaMipScale' (BUGS.md B21): alpha-tested textures lose coverage in the smaller mip levels, so thin
    // cut-out edges open up in the distance and close again up close. Scale alpha with the mip level of texture 0.
    if ( g_Debug.w > 0 && g_Flags.z != 8 && ( g_Flags.w & 1 ) )
    {
        float2 size;
        g_Texture0.GetDimensions( size.x, size.y );
        float2 texel_dx = ddx( input.m_Uv.xy * size );
        float2 texel_dy = ddy( input.m_Uv.xy * size );
        float lod = max( 0.5 * log2( max( dot( texel_dx, texel_dx ), dot( texel_dy, texel_dy ) ) ), 0.0 );
        tex0.a *= 1.0 + lod * g_Debug.w;
    }

    // The world without any light: its alpha (no light changes the alpha) decides every discard, so the lights below run
    // only for pixels that stay. The edge passes of '[Dx11] AlphaEdgeFix' and the alpha test throw most pixels of a leaf away.
    float4 baseColour = Pipeline( diffuseBase, specular, tex0, tex1 );
    float alpha = baseColour.a;

    // Water fades out towards the far end of its surface ('[Water] FarFade'), the sea of the sky shows through.
    if ( g_AlphaRef.w > g_AlphaRef.z && g_AlphaRef.w > 0.0 )
        alpha *= saturate( ( g_AlphaRef.w - input.m_Position.w ) / ( g_AlphaRef.w - g_AlphaRef.z ) );

    if ( g_Rear.y > 0 )
    {
        // Light beam: no alpha test, its limit would be seen as an edge again.
        if ( alpha < 0.002 )
            discard;
    }
    else if ( g_Debug.y == 3 )
    {
        // Alpha to coverage (AlphaEdgeFix = 3): the alpha is the coverage of the samples, only what is almost clear goes.
        if ( alpha < 0.02 )
            discard;
    }
    else
    {
        if ( !AlphaPasses( alpha ) )
            discard;

        // '[Dx11] AlphaEdgeFix', pass 1 keeps the opaque part, pass 2 the faint edge.
        if ( g_Debug.y == 1 && alpha < g_Debug.z )
            discard;
        if ( g_Debug.y == 2 && alpha >= g_Debug.z )
            discard;
    }

    float4 current = baseColour;
    float3 nightLight = float3( 0.0, 0.0, 0.0 ); // night: the light of the lights on the darkened world

    // MIRROR_PASS ('[Water] ReflectionSimpleShader'): the mirrored scene of the water has no light loops.
#ifndef MIRROR_PASS
    // The game's headlight model per pixel (doc/LICHT.md 7.2): light map lookup in the ground
    // plane of the headlight, minus height, added to the vertex colour before the texture.
    if ( g_Head.x > 0.0 )
    {
        float3 lightAdd = float3( 0.0, 0.0, 0.0 );
        float iz = input.m_Light.z * g_Head.z * g_HeadHigh.x;
        float ix = input.m_Light.x * g_Head.y * g_HeadHigh.y;
        if ( iz > 0.5 && iz < 126.5 && abs( ix ) < 62.5 )
        {
            float map = g_HeadMap.SampleLevel( g_HeadSampler, float2( ( ix + 64.5 ) / 128.0, ( iz + 0.5 ) / 128.0 ), 0 ).r * 255.0;
            float factor = max( map - abs( input.m_Light.y * g_Head.w * g_HeadHigh.z ), 0.0 ) / 256.0;
            // Not clamped before the texture (PLAN.md 9.9b): with a coloured ambient (orange street light) a
            // channel near 1 would cap and the spot would turn to the headlight colour. RunStage clamps after
            // the texture, so it is texture x (ambient + headlight).
            lightAdd += g_HeadColour.rgb * factor;
        }

        // The other racers' headlights, same map and scales, each with its own matrix and colour.
        for ( int i = 0; i < g_Extra.x; ++i )
        {
            float3 light = mul( float4( input.m_View, 1.0 ), g_ExtraViewToLight[i] ).xyz;
            float jz = light.z * g_Head.z;
            float jx = light.x * g_Head.y;
            if ( jz > 0.5 && jz < 126.5 && abs( jx ) < 62.5 )
            {
                float map = g_HeadMap.SampleLevel( g_HeadSampler, float2( ( jx + 64.5 ) / 128.0, ( jz + 0.5 ) / 128.0 ), 0 ).r * 255.0;
                float factor = max( map - abs( light.y * g_Head.w ), 0.0 ) / 256.0;
                lightAdd += g_ExtraColour[i].rgb * factor;
            }
        }

        // Tail light glow: soft red light on the ground and walls just behind each car, per side (PLAN.md 11.5).
        for ( int r = 0; r < g_Rear.x; ++r )
        {
            float3 rear = mul( float4( input.m_View, 1.0 ), g_RearViewToLight[r] ).xyz;
            float d = rear.z - ( g_RearLeft[r].w > 0.0 ? g_RearLeft[r].w : g_RearShape.x );
            if ( d > -0.3 && d < g_RearShape.y * 6.0 )
            {
                float along = exp( -max( d, 0.0 ) / g_RearShape.y ) * saturate( ( d + 0.3 ) / 0.3 );
                float up = exp( -abs( rear.y ) / 1.2 );
                float spread = g_RearShape.w * ( 1.0 + max( d, 0.0 ) * 0.5 );
                float left = exp( -( rear.x - g_RearShape.z ) * ( rear.x - g_RearShape.z ) / ( spread * spread ) );
                float right = exp( -( rear.x + g_RearShape.z ) * ( rear.x + g_RearShape.z ) / ( spread * spread ) );
                lightAdd += ( g_RearLeft[r].rgb * left + g_RearRight[r].rgb * right ) * along * up;
            }
        }

        // Night (PLAN.md 9.14a test): the light goes onto the vertex colour already darkened by the night factor. On the
        // day colour a white texture (road markings) was at 1 before any light, the clamp ate the light part.
        if ( nightWorld )
        {
            float4 dark = float4( diffuseBase.rgb * nightMul, diffuseBase.a );
            nightLight = Pipeline( float4( dark.rgb + lightAdd, dark.a ), specular, tex0, tex1 ).rgb - Pipeline( dark, specular, tex0, tex1 ).rgb;
        }
        else
            current = Pipeline( float4( diffuse.rgb + lightAdd, diffuse.a ), specular, tex0, tex1 );
    }
#endif

    // Night over a day track (LFSP NightGrade): result = night factor x (world without lights) + the light of the lights.
    // Dividing the lights by the factor before the texture clipped them, so the base pass and the lit pass run apart.
    // '[Weather] NightEdgeLight' (g_Test.y): on alpha tested textures the faint edge (alpha below the edge reference) keeps
    // the colour of its padding, bright texels; lit by the headlights they showed a yellow rim around leaves. The light
    // part fades out with the alpha there.
#ifdef MIRROR_PASS
    bool edgeLight = false;
#else
    bool edgeLight = g_Test.y > 0.0 && g_Head.x > 0.0 && g_Flags.z != 8;
#endif
    if ( nightWorld || edgeLight )
    {
        float3 lightPart = nightWorld ? nightLight : current.rgb - baseColour.rgb;
        if ( edgeLight )
            lightPart *= saturate( baseColour.a / max( g_Debug.z, 0.004 ) );
        current.rgb = baseColour.rgb * nightMul + lightPart;
    }
    current.a = alpha;

    // Wet surfaces darker (16.2a, '[Wet] WetDarken'): road and rough ground of the track by the wetness, set per draw by the
    // driver (factor lerp( 1, WetDarken, smoothstep( 0, 0.4, wetness ) ), dry under a roof over the camera). Before the snow
    // and the fog: it is the surface that is darker, not the air in front of it.
    current.rgb *= 1.0 - g_Wet.x;
    // '[Wet] WetDebug': road green, rough yellow, other track draws red (2).
    if ( g_Wet.z > 0.5 && g_Wet.y > 0.5 )
        current.rgb = lerp( current.rgb, g_Wet.y < 1.5 ? float3( 0.1, 0.9, 0.1 ) : g_Wet.y < 2.5 ? float3( 0.95, 0.85, 0.1 ) : float3( 0.9, 0.1, 0.1 ), 0.6 );

    // Snow white: a little desaturated, then mixed towards the snow colour (shaded by the vertex colour of the game, and
    // by the night or storm factor of the world). With the slope (g_Weather.z) mostly on faces that point up.
    if ( g_Weather.x > 0.0 )
    {
        const float3 lumWeights = float3( 0.299, 0.587, 0.114 );
        current.rgb = lerp( current.rgb, dot( current.rgb, lumWeights ).xxx, g_Weather.y );
        float shade = saturate( dot( diffuseBase.rgb, lumWeights ) * 1.2 + 0.2 );
        float amount = g_Weather.x * lerp( 1.0, snowUp, saturate( g_Weather.z ) );
        current.rgb = lerp( current.rgb, g_Weather2.yzw * shade * nightMul, amount );
    }

    if ( g_Flags.x != 0 )
    {
        float fog;
        int mode = (int)g_FogParams.w;
        float depth = saturate( input.m_Depth );
        float eyeDepth = max( input.m_EyeDepth, 0.0 );

        if ( mode == 1 )
            fog = exp( -g_FogParams.z * eyeDepth );
        else if ( mode == 2 )
            fog = exp( -( g_FogParams.z * eyeDepth ) * ( g_FogParams.z * eyeDepth ) );
        else if ( mode == 3 )
            fog = ( g_FogParams.y - depth ) / max( g_FogParams.y - g_FogParams.x, 1e-6 );
        else
            fog = specular.a;
        // Storm (LFSP StormFog): the share seen through the fog to a power, thicker fog at the same start.
        if ( g_Weather2.x > 1.0 )
            fog = pow( saturate( fog ), g_Weather2.x );
        current.rgb = lerp( g_FogColor.rgb * nightMul, current.rgb, saturate( fog ) );
    }

    // Night, sky (2) and light sprites (3): the factor of the draw.
    if ( g_Night.w > 1.5 )
        current.rgb *= g_Night.rgb;

    // '[Weather] SnowDebug': 1 = snow share as grey (white = full snow), 2 = face normal in track space as colour.
    if ( g_Weather.w > 1.5 )
        current.rgb = snowNormal * 0.5 + 0.5;
    else if ( g_Weather.w > 0.5 )
        current.rgb = ( g_Weather.x > 0.0 ? lerp( 1.0, snowUp, saturate( g_Weather.z ) ) : 0.0 ).xxx;

    // Soft particles (PLAN.md 11.14a, g_Extra.y = fade distance in mm): a sprite fades where it comes close to what lies
    // behind it, instead of a hard line where it cuts the road or the car. View depth w from z = 1 - n / w: the near plane
    // n = (1 - z) * w of this pixel of the sprite, the scene w = n / (1 - z) at the same pixel.
    if ( g_Extra.y > 0 )
    {
        float sceneZ = g_SoftDepth.Load( int3( input.m_Position.xy, 0 ) );
        float nearPlane = ( 1.0 - input.m_Depth ) * input.m_EyeDepth;
        float sceneW = sceneZ < 1.0 ? nearPlane / max( 1.0 - sceneZ, 1e-7 ) : 1e9;
        float soft = saturate( ( sceneW - input.m_EyeDepth ) / ( g_Extra.y * 0.001 ) );
        current.a *= soft;
        if ( g_Extra.z != 0 )
            current.rgb *= soft; // additive sprites (source ONE): the colour is what adds up
    }

    if ( g_Debug.x > 0 )
        current.rgb = lerp( current.rgb, float3( 1, 0, 1 ), 0.7 );

    return current;
}
)hlsl";

    // Copies a rectangle of one texture into a rectangle of a target, used for present,
    // for scaling the frame to the game resolution on lock and back on write.
    inline constexpr char PRESENT[] = R"hlsl(
cbuffer PresentConstants : register( b0 )
{
    float4 g_Rect; // destination x, y, width, height in target pixels
    float4 g_Params; // brightness, target width, target height, unused
    float4 g_Source; // source u, v, width, height in texture coordinates
};

Texture2D g_Texture : register( t0 );
SamplerState g_Sampler : register( s0 );

struct PixelIn
{
    float4 m_Position : SV_Position;
    float2 m_Uv : TEXCOORD0;
};

PixelIn MainVS( uint id : SV_VertexID )
{
    float2 corner = float2( ( id << 1 ) & 2, id & 2 ) * 0.5;
    float2 pixel = g_Rect.xy + corner * g_Rect.zw;
    PixelIn output;
    output.m_Position = float4( pixel.x / g_Params.y * 2.0 - 1.0, 1.0 - pixel.y / g_Params.z * 2.0, 0.0, 1.0 );
    output.m_Uv = g_Source.xy + corner * g_Source.zw;
    return output;
}

float4 MainPS( PixelIn input ) : SV_Target
{
    float4 color = g_Texture.Sample( g_Sampler, input.m_Uv );
    // THRASH state 2E scales the display gamma ramp.
    color.rgb = saturate( color.rgb * g_Params.x );
    return color;
}
)hlsl";

    // Same vertex stage as PRESENT. The pixel stage enlarges a small movie frame with a bicubic
    // filter from the Mitchell Netravali family, B = 1 - 2 C, so C = 0.5 is Catmull Rom, 1/3 is
    // Mitchell and 0 is the soft B spline. 'g_Params.w' is C.
    inline constexpr char MOVIE[] = R"hlsl(
cbuffer PresentConstants : register( b0 )
{
    float4 g_Rect;
    float4 g_Params; // brightness, target width, target height, bicubic C
    float4 g_Source; // source u, v, width, height in texture coordinates
};

Texture2D g_Texture : register( t0 );

struct PixelIn
{
    float4 m_Position : SV_Position;
    float2 m_Uv : TEXCOORD0;
};

float4 Weights( float t, float c )
{
    const float b = 1.0 - 2.0 * c;
    const float t2 = t * t;
    const float t3 = t2 * t;
    const float4 w = float4(
        ( -b / 6.0 - c ) * t3 + ( b / 2.0 + 2.0 * c ) * t2 + ( -b / 2.0 - c ) * t + b / 6.0,
        ( 2.0 - 1.5 * b - c ) * t3 + ( -3.0 + 2.0 * b + c ) * t2 + ( 1.0 - b / 3.0 ),
        ( -2.0 + 1.5 * b + c ) * t3 + ( 3.0 - 2.5 * b - 2.0 * c ) * t2 + ( b / 2.0 + c ) * t + b / 6.0,
        ( b / 6.0 + c ) * t3 - c * t2 );
    return w;
}

float4 MainPS( PixelIn input ) : SV_Target
{
    uint width, height;
    g_Texture.GetDimensions( width, height );
    const float2 size = float2( width, height );
    const float2 position = input.m_Uv * size - 0.5;
    const float2 base = floor( position );
    const float2 fraction = position - base;
    const float4 wx = Weights( fraction.x, g_Params.w );
    const float4 wy = Weights( fraction.y, g_Params.w );
    // Rows outside the visible part [black bars cut by the driver] are not sampled.
    const int2 low = int2( 0, (int)round( g_Source.y * (float)height ) );
    const int2 high = int2( (int)width - 1, (int)round( ( g_Source.y + g_Source.w ) * (float)height ) - 1 );
    float3 color = 0.0;

    [unroll]
    for (int j = 0; j < 4; ++j)
    {
        [unroll]
        for (int i = 0; i < 4; ++i)
        {
            const int2 texel = clamp( int2( base ) + int2( i - 1, j - 1 ), low, high );
            color += g_Texture.Load( int3( texel, 0 ) ).rgb * ( wx[i] * wy[j] );
        }
    }

    return float4( saturate( color * g_Params.x ), 1.0 );
}
)hlsl";

    inline constexpr char CLEAR[] = R"hlsl(
cbuffer ClearConstants : register( b0 )
{
    float4 g_Rect; // x, y, width, height in target pixels
    float4 g_Target; // target width, height, depth value, unused
    float4 g_Color;
};

struct PixelIn
{
    float4 m_Position : SV_Position;
};

PixelIn MainVS( uint id : SV_VertexID )
{
    float2 corner = float2( ( id << 1 ) & 2, id & 2 ) * 0.5;
    float2 pixel = g_Rect.xy + corner * g_Rect.zw;
    PixelIn output;
    output.m_Position = float4( pixel.x / g_Target.x * 2.0 - 1.0, 1.0 - pixel.y / g_Target.y * 2.0, g_Target.z, 1.0 );
    return output;
}

float4 MainPS( PixelIn input ) : SV_Target
{
    return g_Color;
}
)hlsl";
}
