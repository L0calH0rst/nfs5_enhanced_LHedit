#pragma once

// HLSL sources, compiled at start up (Driver::CreateShaders). The scene shader (D3D7 fixed function pipeline of the game for pre transformed vertices: two texture
// stages, specular add, alpha test and fog), present, movie and clear.

namespace dx11z::shaders
{
    // In front of SCENE and CAR_REFLECT: both draw the same corners and must get the same depth, bit for bit.
    // The game hands over z = A - A n / w with A = f / (f - n) (EAGL::Camera::SetPerspective 0x5391B0) as a 32 bit float: near 1
    // it has steps of 2^-24, as coarse as a 24 bit depth buffer. rhw = 1 / w is exact at any distance, so with REVERSED_Z
    // ('[Dx11] ReversedZ') the same 1 - z comes from rhw: A n x rhw - (A - 1), 1 at the near plane, 0 at the far plane, where
    // a float has its finest steps. planes: x A n, y A - 1. Corners off that relation keep 1 - z: a shift of the game or the
    // driver (depth bias), HUD, sky. The limit lies above the noise of z (2^-23) and below the smallest shift (2^-17).
    inline constexpr char DEPTH_COMMON[] = R"hlsl(
float SceneDepth( float z, float rhw, float2 planes, float shift )
{
#ifdef REVERSED_Z
    precise float fromZ = 1.0 - z;
    precise float fromW = planes.x * rhw - planes.y;
    precise float gap = abs( fromZ - fromW );
    return saturate( ( planes.x > 0.0 && gap <= 5e-7 ? fromW : fromZ ) + shift );
#else
    return saturate( z );
#endif
}
)hlsl";

    // In front of PRESENT and MOVIE: from the picture of the game to the display.
    // HDR ('[Hdr]' in lfsp.ini): the picture is coded with gamma 2.2, 1 = white of the game = paper white. Light above 1 (added
    // up in the float frame) goes on up to the peak of the display, softly from 'knee' on, by the brightest channel so the
    // hue stays. Out goes HDR10: BT.2020 colours, PQ curve (SMPTE ST 2084).
    inline constexpr char DISPLAY_COMMON[] = R"hlsl(
float3 ToDisplay( float3 color, float4 hdr )
{
#ifdef TO_HDR10
    color = max( color, 0.0 );
    float3 light = pow( color, 2.2 );
    float top = max( max( light.r, light.g ), light.b );
    if ( top > 1.0 )
        light *= ( 1.0 + ( top - 1.0 ) * hdr.z ) / top;
    float3 nits = light * hdr.x;
    top = max( max( nits.r, nits.g ), nits.b );
    float knee = max( hdr.x, hdr.y * 0.6 );
    if ( top > knee )
        nits *= ( knee + ( hdr.y - knee ) * ( 1.0 - exp( -( top - knee ) / max( hdr.y - knee, 1.0 ) ) ) ) / top;
    float3 wide = float3( dot( nits, float3( 0.627404, 0.329283, 0.043313 ) ), dot( nits, float3( 0.069097, 0.919540, 0.011362 ) ),
        dot( nits, float3( 0.016391, 0.088013, 0.895595 ) ) );
    float3 p = pow( saturate( wide / 10000.0 ), 0.1593017578125 );
    return pow( ( 0.8359375 + 18.8515625 * p ) / ( 1.0 + 18.6875 * p ), 78.84375 );
#else
    return saturate( color );
#endif
}
)hlsl";

    // In front of SCENE ('[SunShadows] NewLight'): the new light of the track at a pixel, from the picture sun_shadow.h drew before the
    // world. That has one sample per pixel: at the edge of a face the right light may lie one pixel further, the distance tells.
    // a = 0: no part of the fixed track lies there (signs, crates), the caller keeps the colour of the game.
    inline constexpr char TRACK_SUN[] = R"hlsl(
Texture2D<float4> g_TrackSun : register( t5 ); // rgb light, a = distance along the view, 0 = nothing

// 'reach': how far apart in metres the two may lie at most. The picture of the night has only what the lamps reach, no rock in
// front of it: with a share of the distance alone, a tunnel shone through 20 m of rock from far away.
float4 TrackSun( float2 pixel, float w, float reach )
{
    // 1 / w runs straight over the screen.
    float rhw = 1.0 / max( w, 1e-3 );
    float2 slope = float2( ddx( rhw ), ddy( rhw ) );
    int2 here = int2( pixel );
    float4 own = g_TrackSun.Load( int3( here, 0 ) );
    if ( own.a > 0.0 && abs( own.a * rhw - 1.0 ) < min( 0.004, reach * rhw ) )
        return float4( own.rgb, 1.0 );
    float4 best = 0.0;
    float least = min( 0.03, reach * rhw );
    [loop] for ( uint i = 0; i < 9; ++i )
    {
        int2 step = int2( i % 3u, i / 3u ) - 1;
        float4 found = g_TrackSun.Load( int4( here + step, 0, 0 ).xyz );
        float off = abs( 1.0 - found.a * ( rhw + dot( slope, float2( step ) ) ) );
        if ( found.a > 0.0 && off < least )
        {
            least = off;
            best = float4( found.rgb, 1.0 );
        }
    }
    return best;
}

// Light for what is not part of the fixed track (loose_light.h): signs, crates, animals.
#ifdef LOOSE // shader model 5
cbuffer LooseConstants : register( b2 )
{
    row_major float4x4 g_WorldOfPixel; // (x w, y w, w, 1), x and y in pixels of the frame
    row_major float4x4 g_LooseMap[2]; // as g_MapOfWorld in shaders_sun.h: near, far
    float4 g_LooseCells; // x, z of the first cell, 1 / size of a cell, w 1 = night
    float4 g_LooseSun; // place, w what the clouds leave of it
    float4 g_LooseSunColour; // w share of the new light
    float4 g_LooseSky; // sky in the open; at night the colour of the night, w brightness of the sky by day
    float4 g_LooseNight; // x share of the moon, y its light, z strength of the lamps
    float4 g_LooseTexel; // metres per texel of the two maps, z texels along a side, w colour power of the lamps
};
Texture2DArray<float4> g_LooseAround : register( t6 ); // three layers by day, three at night; a = height / 3276.7 m
Texture2DArray<float> g_LooseShadow : register( t7 ); // 0 near, 1 far, 4 and 5 their leaves
SamplerComparisonState g_LooseCompare : register( s3 );

// The same lookup as SpriteLight, day and night together.
void LooseAround( float3 world, out float3 day, out float3 lamps )
{
    uint3 size;
    g_LooseAround.GetDimensions( size.x, size.y, size.z );
    float2 at = ( world.xz - g_LooseCells.xy ) * g_LooseCells.z - 0.5, corner = floor( at ), part = at - corner;
    float4 sum = 0.0;
    lamps = 0.0;
    [unroll] for ( int o = 0; o < 4; ++o )
    {
        int2 step = int2( o & 1, o >> 1 ), cell = clamp( int2( corner ) + step, 0, int2( size.xy ) - 1 );
        float4 found = g_LooseAround.Load( int4( cell, 0, 0 ) );
        int which = 0;
        [unroll] for ( int layer = 1; layer < 3; ++layer )
        {
            float4 above = g_LooseAround.Load( int4( cell, layer, 0 ) );
            if ( above.a > -0.99 && above.a * 3276.7 < world.y + 1.5 )
            {
                found = above;
                which = layer;
            }
        }
        float off = max( abs( world.y - found.a * 3276.7 ) - 3.0, 0.0 );
        float2 near_share = step == 1 ? part : 1.0 - part;
        float weight = ( near_share.x * near_share.y + 1e-3 ) / ( 1.0 + off * off );
        sum += float4( found.rgb, 1.0 ) * weight;
        lamps += g_LooseAround.Load( int4( cell, which + 3, 0 ) ).rgb * weight;
    }
    day = sum.rgb / sum.a;
    lamps /= sum.a;
}

// Share of the sun that gets here past the track.
float LooseVisible( float3 world, float3 normal )
{
    float share = 1.0;
    bool done = false;
    [unroll] for ( int map = 0; map < 2; ++map )
    {
        float4 at = mul( float4( world + normal * ( 0.05 + 1.5 * g_LooseTexel[map] ), 1.0 ), g_LooseMap[map] );
        at.xyz /= at.w;
        if ( !done && all( abs( at.xy - 0.5 ) < 0.49 ) )
        {
            float2 seen = 0.0; // solid, leaves
            float texel = 0.8 / max( g_LooseTexel.z, 1.0 );
            [unroll] for ( int i = 0; i < 4; ++i )
            {
                float2 uv = at.xy + ( float2( i & 1, i >> 1 ) * 2.0 - 1.0 ) * texel;
                seen.x += 0.25 * g_LooseShadow.SampleCmpLevelZero( g_LooseCompare, float3( uv, map ), at.z );
                seen.y += 0.25 * g_LooseShadow.SampleCmpLevelZero( g_LooseCompare, float3( uv, 4 + map ), at.z );
            }
            share = seen.x * lerp( 0.3, 1.0, seen.y );
            done = true;
        }
    }
    return share;
}

// As MoreColour in shaders_sun.h.
float3 LooseColour( float3 light, float power )
{
    float brightest = max( max( light.r, light.g ), max( light.b, 1e-3 ) ), least = min( light.r, min( light.g, light.b ) );
    return brightest - ( brightest - light ) * min( power, brightest / max( brightest - least, 1e-4 ) );
}

float3 LooseLightOn( float3 world, float3 normal, float3 old )
{
    float3 to_sun = normalize( g_LooseSun.xyz - world ), day, lamps;
    LooseAround( world, day, lamps );
    float facing = saturate( ( dot( normal, to_sun ) + 0.25 ) / 1.25 ), up = 0.8 + 0.2 * normal.y, visible = LooseVisible( world, normal );
    float3 grey = float3( 0.30, 0.59, 0.11 ), light;
    if ( g_LooseCells.w > 0.5 )
    {
        // As NightWorldPS.
        float moon = g_LooseNight.x * g_LooseSun.w, sky = saturate( dot( day, grey ) / g_LooseSky.w );
        light = g_LooseSky.rgb * ( lerp( 0.22, 1.0, sky ) * up * ( 1.0 - 0.5 * moon ) + moon * facing * visible * g_LooseNight.y ) + LooseColour( lamps, g_LooseTexel.w ) * g_LooseNight.z;
    }
    else // where lamps burn by day, their colour as LightPS has it
        light = LooseColour( day, lerp( 1.0, g_LooseTexel.w, saturate( 2.0 * dot( lamps, grey ) / max( dot( day, grey ), 1e-3 ) - 0.5 ) ) ) * up + lerp( dot( g_LooseSunColour.rgb, 1.0 / 3.0 ) * 0.35 * pow( saturate( dot( day, grey ) / g_LooseSky.w ), 1.6 ), g_LooseSunColour.rgb * facing * visible, g_LooseSun.w );
    float brightest = max( max( light.r, light.g ), max( light.b, 1e-3 ) );
    if ( brightest > 0.8 )
        light *= ( 1.1 - 0.3 * exp( ( 0.8 - brightest ) / 0.3 ) ) / brightest;
    return lerp( old, light, g_LooseSunColour.w );
}

float3 LooseLight( float2 pixel, float w, float3 old )
{
    float3 world = mul( float4( pixel * w, w, 1.0 ), g_WorldOfPixel ).xyz;
    // No normals in the corners: the face itself, seen from its front.
    float3 normal = cross( ddx( world ), ddy( world ) ), eye = g_WorldOfPixel[3].xyz;
    normal /= max( length( normal ), 1e-9 );
    return LooseLightOn( world, dot( normal, eye - world ) < 0.0 ? -normal : normal, old );
}
#else
static const float4 g_LooseTexel = 0.0;
float3 LooseLight( float2 pixel, float w, float3 old ) { return old; }
float3 LooseLightOn( float3 world, float3 normal, float3 old ) { return old; }
#endif
)hlsl";

    inline constexpr char SCENE[] = R"hlsl(
cbuffer DrawConstants : register( b0 )
{
    float4 g_Target; // vertex offset in game pixels (x, y), 1 / width, 1 / height of the game
    int4 g_ColorOp[2]; // op, arg1, arg2, unused
    int4 g_AlphaOp[2];
    float4 g_Factor;
    float4 g_FogColor;
    float4 g_FogParams; // start, end, density, table mode
    int4 g_Flags; // fog enable, specular enable, alpha func, texture mask (+ 4: skid marks, SoilMark)
    float4 g_AlphaRef; // x: reference 0 to 1, y: shore fade ('[Water] ShoreFade', alpha below it transparent), z/w: water far fade start/end (w)
    float4 g_Debug; // x: tint for '[Dx11] Measure = 2', y: edge pass, z: edge reference, w: '[Dx11] AlphaMipScale'
    float4 g_Head; // '[Dx11] Headlights': x on, y scale x, z scale z, w scale y
    float4 g_HeadColour;
    float4 g_HeadProjection; // fx, fy, cx, cy of the game projection
    row_major float4x4 g_ViewToLight;
    int4 g_Extra; // x: number of other racers' headlights (PLAN.md 9.11), y z soft particles, w scale of the depth over rhw (asfloat, SceneDepth)
    float4 g_HeadHigh; // high beam of the player's light: factors on the z, x and y scales (PLAN.md 9.10); w: 1 = take the new light of the track (TrackSun), 2 = add its lamps at night, 3 = the same picture has the whole light of the night, 4 = skid mark, takes the light of the ground (day or whole night), below 0: painted shadow, times 1 + w
    int4 g_Rear; // x: number of tail light glows (PLAN.md 11.5), y: 1 = lighthouse beam with a soft edge ('[Weather] BeamSoftEdge'), z depth shift, w offset of the depth over rhw (asfloat, SceneDepth)
    float4 g_RearShape; // rear offset, reach, lamp x, lamp spread
    float4 g_Test; // test switches (BUGS.md B21): x '[Dx11] TestVertexAlpha', y '[Weather] NightEdgeLight'
    float4 g_Clip; // clip rectangle of the game in game pixels: left, top, right, bottom
    float4 g_Night; // rgb: factor, w: 0 off, 1 world, 2 sky, 3 light sprites (LFSP LfspNightGradeEx)
    float4 g_Weather; // x snow white amount (0 off), y desaturation, z slope (0 uniform, 1 only faces up), w test view (LFSP LfspWeatherFx)
    float4 g_Weather2; // x fog exponent (storm, 1 = as the game), yzw snow colour
    // Particles in the light of the track ('[Particles] TrackLight') have no snow, they use its places (the block keeps its size):
    // g_Weather.x = -strength, y rain clouds (0 clear sky, or not known), z what the sun adds on level ground (RGB packed), w < 0 tire smoke;
    // g_Weather2.yzw light of the track in the shadow; g_SnowToWorld (screen x w, y w, w, 1) to cells of the map, metres of height.
    row_major float4x4 g_SnowToWorld; // screen side (xc, yc, wc, 1) to track space, for the slope of the snow
    float4 g_Wet; // 16.2a wet surfaces: x darkening (1 - factor, 0 = none), y class (1 road, 2 rough, 3 other track), z test view, w wet amount
    // Instruments of the player's car (driver_gauges.cpp) use places of snow and wet road, which a car does not have: g_Wet.y -1 dials,
    // -2 needles, g_Wet.w brightness, g_Weather2.yzw colour of the bulbs.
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
// Soft particles (PLAN.md 11.14a): n / w of the scene, sample 0, single sampled (PackStencil), on particle draws only.
Texture2D<float> g_SoftDepth : register( t3 );
// Light of the ground from above (track_light.h), one surface over the other: rgb light, a height / 3276.7 m. Vertex shader only.
Texture2DArray<float4> g_TrackLight : register( t4 );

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

// What the ground around a corner of a sprite is lit with, the same lookup as LightAt in track_light.cpp.
float3 SpriteLight( float2 screen, float w )
{
    float3 at = mul( float4( screen * w, w, 1.0 ), g_SnowToWorld ).xyz;
    uint3 size;
    g_TrackLight.GetDimensions( size.x, size.y, size.z );
    float2 corner = floor( at.xz - 0.5 );
    float2 part = at.xz - 0.5 - corner;
    float4 sum = 0.0;
    [unroll] for ( int o = 0; o < 4; ++o )
    {
        int2 step = int2( o & 1, o >> 1 );
        int2 cell = clamp( int2( corner ) + step, 0, int2( size.xy ) - 1 );
        // The highest surface below the sprite: the road in a tunnel, not the hill over it.
        float4 found = g_TrackLight.Load( int4( cell, 0, 0 ) );
        [unroll] for ( int layer = 1; layer < 3; ++layer )
        {
            float4 above = g_TrackLight.Load( int4( cell, layer, 0 ) );
            if ( above.a > -0.99 && above.a * 3276.7 < at.y + 1.5 )
                found = above;
        }
        float off = max( abs( at.y - found.a * 3276.7 ) - 3.0, 0.0 );
        float2 near_share = step == 1 ? part : 1.0 - part;
        sum += float4( found.rgb, 1.0 ) * ( near_share.x * near_share.y + 1e-3 ) / ( 1.0 + off * off );
    }
    if ( sum.r + sum.g + sum.b <= 0.0 )
        return 1.0; // no map bound
    float3 light = sum.rgb / sum.a;
    // Rain clouds: the sun of the baked light goes, as shaders_sun.h does it on the track.
    if ( g_Weather.y > 0.0 )
    {
        uint packed = (uint)( g_Weather.z + 0.5 );
        float3 sun = float3( ( packed >> 16 ) & 255, ( packed >> 8 ) & 255, packed & 255 ) / 255.0;
        float3 shade = g_Weather2.yzw;
        float has = saturate( dot( light - shade, 1.0 ) / max( dot( sun, 1.0 ), 1e-3 ) );
        float3 clouds = ( shade + sun * ( 0.2 + 0.25 * has ) ) / max( shade + sun * has, 0.01 );
        light *= lerp( 1.0, clouds, g_Weather.y );
    }
    // Tire smoke is white and thick: sun and sky come into it from all sides and light passes on inside, so it is brighter and
    // less coloured than the road next to it. In the dark it stays dark.
    if ( g_Weather.w < 0.0 )
    {
        light = 1.0 - pow( saturate( 1.0 - light ), 1.0 - g_Weather.w );
        light = lerp( light, dot( light, float3( 0.3, 0.59, 0.11 ) ), 0.3 );
    }
    return lerp( 1.0, light, -g_Weather.x );
}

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

    output.m_Position = float4( ndc * w, SceneDepth( input.m_Position.z, rhw, float2( asfloat( g_Extra.w ), asfloat( g_Rear.w ) ), asfloat( g_Rear.z ) ) * w, w );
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

    // The colour stays, the pixel shader needs both: its light travels in the place of the specular colour (sprites have none).
    [branch] if ( g_Weather.x < 0.0 )
    {
        output.m_Specular.rgb = SpriteLight( input.m_Position.xy, w );
        // Tire smoke right in front of the camera: no puff hangs inside the car or cuts the picture.
        if ( g_Weather.w < 0.0 )
            output.m_Diffuse.a *= saturate( ( w - 1.0 ) / 1.5 );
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
    float4 g_MirrorFade; // x: 1 = the mirrored scene fades where its draws end at the edges of the frame ('[Water] ReflectionAnyAngle')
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
    // Where the original lies in the frame (0 ... 1, times w: straight over the triangle), for the fade in MainPS.
    if ( g_MirrorFade.x > 0.0 )
        output.m_Light = float3( ( input.m_Position.xy - g_Clip.xy ) / max( g_Clip.zw - g_Clip.xy, 1.0 ) * w, w );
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

// HDR frame: the light of the lamps on a surface may exceed the white of the game (up to four times), only in the draws the
// driver adds it to; everything else is limited to 1 after each stage as Direct3D 7 does.
static bool g_Open = false;

float4 LimitStage( float4 value )
{
#ifdef HDR_FRAME
    if ( g_Open )
        return float4( clamp( value.rgb, 0.0, 4.0 ), saturate( value.a ) );
#endif
    return saturate( value );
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

    return LimitStage( float4( rgb, a ) );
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
        current = LimitStage( float4( current.rgb + specular.rgb, current.a ) );
    return current;
}

// SPRITE_PASS: smoke, dust and spray in the particle layer. What these draws never use is set to its off value, so the compiler
// leaves it out; the driver takes this one only when the constants of the draw say the same (OnlySprite).
#ifdef SPRITE_PASS
#define g_Wet float4( 0.0, 0.0, 0.0, 0.0 )
#define g_AlphaRef float4( g_AlphaRef.x, 0.0, 0.0, 0.0 )
#define g_Debug float4( 0.0, 0.0, g_Debug.z, 0.0 )
#define g_HeadHigh float4( g_HeadHigh.xyz, 0.0 )
#define g_Rear int4( g_Rear.x, 0, 0, 0 )
#define g_Test float4( 0.0, g_Test.y, 0.0, 0.0 )
#define NO_SNOW
#endif
#ifdef MIRROR_PASS
#define NO_SNOW_SLOPE
#endif
#ifdef NO_SNOW
#define NO_SNOW_SLOPE
#endif

#if !defined( MIRROR_PASS ) && !defined( SPRITE_PASS )
#define INSTRUMENTS
// Light of the instruments. A mark of the scale is brighter than what is around it, whatever the car: white, green or orange on
// black. Not the rim, bright all along the circle, and not the hub. White dials are lit through from behind, but weakly.
float3 DialTexel( float2 uv, float2 dx, float2 dy ) { return g_Texture0.SampleGrad( g_Sampler0, uv, dx, dy ).rgb; }
float Brightest( float3 c ) { return max( max( c.r, c.g ), c.b ); }

float3 InstrumentLight( float4 uv, float3 tex, float2 dx, float2 dy )
{
    float bright = Brightest( tex );
    float3 own = tex / max( bright, 0.25 ); // the colour at full light
    if ( g_Wet.y < -1.5 )
        return 0.8 * own * smoothstep( 0.08, 0.3, bright );

    // uv.zw: 1 + u of the middle + 4 x half the size in 1/1024, v of the middle (GaugeBatch).
    float size = floor( uv.z * 0.25 ) / 1024.0;
    float2 off = uv.xy - float2( uv.z - floor( uv.z * 0.25 ) * 4.0 - 1.0, uv.w );
    bool round_dial = size > 0.0;
    float r = round_dial ? length( off ) / size : 0.5;
    float reach = round_dial ? 0.17 * size : 0.02;
    float around = 0.0;
    float3 halo = 0.0;
    [unroll] for ( int i = 0; i < 8; ++i )
    {
        float2 way;
        sincos( ( i + 0.5 ) * 0.785398, way.y, way.x );
        float3 t = DialTexel( uv.xy + way * reach, dx, dy );
        float b = Brightest( t );
        around += b / 8.0;
        halo += t * smoothstep( 0.35, 0.7, b ) / 8.0;
    }
    float ring = 0.0;
    if ( round_dial )
    {
        ring = 1.0;
        static const float turns[4] = { 0.07, -0.06, 0.13, -0.145 };
        [unroll] for ( int k = 0; k < 4; ++k )
        {
            float s, c;
            sincos( turns[k], s, c );
            ring = min( ring, Brightest( DialTexel( uv.xy - off + float2( off.x * c - off.y * s, off.x * s + off.y * c ), dx, dy ) ) );
        }
    }
    // A white dial: most of a circle half way out is bright. Its marks are the dark ones, only coloured digits shine there.
    float white = 0.0;
    if ( round_dial )
    {
        float2 centre = uv.xy - off;
        [unroll] for ( int j = 0; j < 8; ++j )
        {
            float2 way;
            sincos( j * 0.785398 + 0.2, way.y, way.x );
            white += smoothstep( 0.55, 0.75, Brightest( DialTexel( centre + way * ( j & 1 ? 0.5 : 0.36 ) * size, dx, dy ) ) ) / 8.0;
        }
        white = smoothstep( 0.35, 0.6, white );
    }
    float coloured = smoothstep( 0.45, 0.7, ( bright - min( min( tex.r, tex.g ), tex.b ) ) / max( bright, 0.01 ) );
    float outside = 1.0 - smoothstep( 0.97, 1.02, r );
    float hub = smoothstep( 0.16, 0.26, r );
    float mark = smoothstep( 0.07, 0.28, bright - max( around, ring ) ) * outside * hub * ( 1.0 - white * ( 1.0 - coloured ) );
    float face = max( smoothstep( 0.42, 0.7, around ), white );
    return 0.85 * own * mark + 0.3 * halo * ( 1.0 - face ) * ( 1.0 - white ) * ( 1.0 - smoothstep( 0.78, 0.9, r ) ) * hub + 0.28 * tex * face * ( 1.0 - smoothstep( 0.86, 0.94, r ) );
}
#endif

#if !defined( MIRROR_PASS ) && !defined( SPRITE_PASS )
#define SOIL_MARKS
float SoilHash( float2 p )
{
    float3 q = frac( p.xyx * 0.1031 );
    q += dot( q, q.yzx + 33.33 );
    return frac( ( q.x + q.y ) * q.z );
}

float SoilNoise( float2 p )
{
    float2 i = floor( p ), f = p - i;
    f = f * f * ( 3.0 - 2.0 * f );
    return lerp( lerp( SoilHash( i ), SoilHash( i + float2( 1, 0 ) ), f.x ), lerp( SoilHash( i + float2( 0, 1 ) ), SoilHash( i + 1.0 ), f.x ), f.y );
}

// Torn up earth of a skid mark in grass or dirt: ragged at the sides, with clumps and gaps of grass. uv: across 0 ... 1, along one per
// step of the wheel. rgb factor on the colour of the earth, a how much of the grass it hides.
float4 SoilMark( float2 uv, float2 wide )
{
    // Far away the grains are smaller than a pixel: then their mean.
    float grain = saturate( 1.5 - max( wide.x * 22.0, wide.y * 53.0 ) ), clump = saturate( 1.5 - max( wide.x * 8.0, wide.y * 17.0 ) );
    float coarse = SoilNoise( uv * float2( 3.0, 4.0 ) + float2( 7.0, 0.0 ) );
    float middle = lerp( 0.5, SoilNoise( uv * float2( 8.0, 17.0 ) + float2( 0.0, 3.0 ) ), clump );
    float fine = lerp( 0.5, SoilNoise( uv * float2( 22.0, 53.0 ) ), grain );
    float side = abs( uv.x * 2.0 - 1.0 ) + ( coarse - 0.5 ) * 0.55 + ( middle - 0.5 ) * 0.45;
    float cover = ( 1.0 - smoothstep( 0.45, 0.95, side ) ) * ( 1.0 - smoothstep( 0.9, 1.0, abs( uv.x * 2.0 - 1.0 ) ) );
    cover *= 0.3 + 0.6 * smoothstep( 0.25, 0.65, coarse * 0.4 + middle * 0.35 + fine * 0.25 );
    float3 dry = lerp( 1.0, float3( 1.9, 1.75, 1.45 ), 0.7 * smoothstep( 0.55, 0.8, middle ) );
    return float4( dry * ( 0.55 + 0.9 * fine ), cover );
}
#endif

#ifdef EARLYZ
[earlydepthstencil]
#endif
float4 MainPS( PixelIn input ) : SV_Target
{
    float4 diffuse = input.m_Diffuse;
    if ( g_Test.x > 0 )
        diffuse.a = 1.0;
    float4 specular = input.m_Specular;
    // Particles in the light of the track: 'spriteLost' is what they lose to it, a head light gives it back (below).
    float3 spriteLost = float3( 0.0, 0.0, 0.0 );
    if ( g_Weather.x < 0.0 )
    {
        spriteLost = diffuse.rgb * ( 1.0 - specular.rgb );
        diffuse.rgb *= specular.rgb;
        specular.rgb = 0.0;
    }
    bool nightLit = false;
#ifndef MIRROR_PASS
    // '[SunShadows] NewLight': the light drawn for this pixel instead of the baked one, before lamps, night, snow, water and fog.
    // 2 = night: the picture holds only the lamps of the track, they shine on the dark world as the headlights do (below).
    // 3 = night as well, but the picture is all of the light: the colour of the pixel is not darkened again.
    float3 trackLamps = float3( 0.0, 0.0, 0.0 );
    bool loose = g_LooseTexel.x > 0.0; // nothing bound = 0
    if ( g_HeadHigh.w > 3.5 )
    {
        // Skid mark: it lies a little above the ground, so the pixel of the ground there and no look at the distance. On the
        // road it is black and stays that.
        float4 light = g_TrackSun.Load( int3( input.m_Position.xy, 0 ) );
        nightLit = g_Night.w > 0.5 && g_Night.w < 1.5;
        diffuse.rgb *= light.a > 0.0 ? light.rgb : nightLit ? g_Night.rgb : float3( 0.5, 0.5, 0.5 );
    }
    else if ( g_HeadHigh.w > 2.5 )
    {
        float4 light = TrackSun( input.m_Position.xy, input.m_EyeDepth, 1e6 );
        if ( light.a > 0.5 && g_Night.w > 0.5 && g_Night.w < 1.5 )
        {
            diffuse.rgb = light.rgb;
            specular.rgb *= g_Night.rgb;
            nightLit = true;
        }
        else if ( loose && g_Night.w > 0.5 && g_Night.w < 1.5 )
        {
            diffuse.rgb = LooseLight( input.m_Position.xy, input.m_EyeDepth, diffuse.rgb * g_Night.rgb );
            specular.rgb *= g_Night.rgb;
            nightLit = true;
        }
    }
    else if ( g_HeadHigh.w > 1.5 )
    {
        if ( g_Night.w > 0.5 && g_Night.w < 1.5 )
        {
            float4 light = TrackSun( input.m_Position.xy, input.m_EyeDepth, 1.5 );
            trackLamps = light.rgb * light.a;
        }
    }
    else if ( g_HeadHigh.w > 0.0 )
    {
        float4 light = TrackSun( input.m_Position.xy, input.m_EyeDepth, 1e6 );
        [branch] if ( light.a > 0.5 )
            diffuse.rgb = light.rgb;
        else if ( loose )
            diffuse.rgb = LooseLight( input.m_Position.xy, input.m_EyeDepth, diffuse.rgb );
    }
    else
        diffuse.a *= 1.0 + g_HeadHigh.w; // the painted shadows of the track are old light too
#endif
    bool nightWorld = g_Night.w > 0.5 && g_Night.w < 1.5;
    float3 nightAll = nightWorld ? g_Night.rgb : float3( 1.0, 1.0, 1.0 ); // for fog and snow
    float3 nightMul = nightLit ? float3( 1.0, 1.0, 1.0 ) : nightAll;
    float4 diffuseBase = diffuse; // without headlights: the night factor only darkens this part

    float4 tex0 = ( g_Flags.w & 1 ) ? g_Texture0.Sample( g_Sampler0, input.m_Uv.xy ) : float4( 1, 1, 1, 1 );
    float4 tex1 = ( g_Flags.w & 2 ) ? g_Texture1.Sample( g_Sampler1, input.m_Uv.zw ) : float4( 1, 1, 1, 1 );
#ifdef SOIL_MARKS
    float2 soilWide = fwidth( input.m_Uv.xy );
    [branch] if ( ( g_Flags.w & 4 ) && input.m_Diffuse.r > input.m_Diffuse.b + 0.03 )
        tex0 = SoilMark( input.m_Uv.xy, soilWide );
#endif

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
#ifndef NO_SNOW_SLOPE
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

#ifdef INSTRUMENTS
    float2 dialDx = ddx( input.m_Uv.xy ), dialDy = ddy( input.m_Uv.xy );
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
            if ( nightLit )
                water *= nightAll;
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
    [branch] if ( g_Head.x > 0.0 || any( trackLamps > 0.0 ) )
    {
        float3 lightAdd = trackLamps;
        if ( g_Head.x > 0.0 )
        {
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
        }

        // A particle in the middle of a beam looks as it did before it took the light of the track.
        if ( g_Weather.x < 0.0 )
        {
            float beam = saturate( 2.0 * max( max( lightAdd.r, lightAdd.g ), lightAdd.b ) );
            lightAdd += spriteLost * nightMul * beam * beam;
        }

        // Night (PLAN.md 9.14a test): the light goes onto the vertex colour already darkened by the night factor. On the
        // day colour a white texture (road markings) was at 1 before any light, the clamp ate the light part.
        if ( nightWorld )
        {
            float4 dark = float4( diffuseBase.rgb * nightMul, diffuseBase.a );
            float3 unlit = Pipeline( dark, specular, tex0, tex1 ).rgb;
            g_Open = true;
            nightLight = Pipeline( float4( dark.rgb + lightAdd, dark.a ), specular, tex0, tex1 ).rgb - unlit;
        }
        else
        {
            g_Open = any( lightAdd > 0.0 );
            current = Pipeline( float4( diffuse.rgb + lightAdd, diffuse.a ), specular, tex0, tex1 );
        }
        g_Open = false;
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
#ifndef NO_SNOW
    if ( g_Weather.x > 0.0 )
    {
        const float3 lumWeights = float3( 0.299, 0.587, 0.114 );
        current.rgb = lerp( current.rgb, dot( current.rgb, lumWeights ).xxx, g_Weather.y );
        float shade = saturate( dot( diffuseBase.rgb, lumWeights ) * 1.2 + 0.2 );
        float amount = g_Weather.x * lerp( 1.0, snowUp, saturate( g_Weather.z ) );
        float3 snowLight = nightLit ? saturate( diffuseBase.rgb * 1.2 + 0.2 * nightAll ) : shade * nightMul;
        current.rgb = lerp( current.rgb, g_Weather2.yzw * snowLight, amount );
    }
#endif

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
        current.rgb = lerp( g_FogColor.rgb * nightAll, current.rgb, saturate( fog ) );
    }

    // Night, sky (2) and light sprites (3): the factor of the draw.
    if ( g_Night.w > 1.5 )
        current.rgb *= g_Night.rgb;

#ifdef INSTRUMENTS
    // On top of night, storm and fog: the bulbs do not care. By day they hardly show.
    [branch] if ( g_Wet.y < -0.5 )
        current.rgb = lerp( current.rgb, 1.0, saturate( InstrumentLight( input.m_Uv, tex0.rgb, dialDx, dialDy ) * g_Weather2.yzw * g_Wet.w ) );
#endif

#ifndef NO_SNOW
    // '[Weather] SnowDebug': 1 = snow share as grey (white = full snow), 2 = face normal in track space as colour.
    if ( g_Weather.w > 1.5 )
        current.rgb = snowNormal * 0.5 + 0.5;
    else if ( g_Weather.w > 0.5 )
        current.rgb = ( g_Weather.x > 0.0 ? lerp( 1.0, snowUp, saturate( g_Weather.z ) ) : 0.0 ).xxx;
#endif

    // Soft particles (PLAN.md 11.14a, g_Extra.y = fade distance in mm): a sprite fades where it comes close to what lies
    // behind it, instead of a hard line where it cuts the road or the car. View depth w from z = 1 - n / w: the near plane
    // n = (1 - z) * w of this pixel of the sprite, the scene w = n / d at the same pixel (d = n / w of PackStencil).
    if ( g_Extra.y > 0 )
    {
        float sceneD = g_SoftDepth.Load( int3( input.m_Position.xy, 0 ) );
        float nearPlane = ( 1.0 - input.m_Depth ) * input.m_EyeDepth;
        float sceneW = sceneD > 0.0 ? nearPlane / max( sceneD, 1e-7 ) : 1e9;
        float soft = saturate( ( sceneW - input.m_EyeDepth ) / ( g_Extra.y * 0.001 ) );
        current.a *= soft;
        if ( g_Extra.z != 0 )
            current.rgb *= soft; // additive sprites (source ONE): the colour is what adds up
    }

    if ( g_Debug.x > 0 )
        current.rgb = lerp( current.rgb, float3( 1, 0, 1 ), 0.7 );

#ifdef MIRROR_PASS
    // Water, any view: the game cuts everything at the edges of the frame, so the mirrored scene ends there too. It fades out
    // by the place of the original in the frame, no line in the water. m_Light.z stays -1 without the fade.
    if ( input.m_Light.z > 0.0 )
    {
        float2 at = input.m_Light.xy / input.m_Light.z;
        // Not at the bottom edge: the mirror image lies below its original, out of the frame.
        float cover = saturate( min( at.x, 1.0 - at.x ) / 0.05 ) * saturate( at.y / 0.1 );
        cover = cover * cover * ( 3.0 - 2.0 * cover );
        if ( cover <= 0.0 )
            discard;
#ifdef MIRROR_SOLID
        current = float4( current.rgb * cover, cover );
#else
        current.a *= cover;
#endif
    }
#endif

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
    float4 g_Hdr; // paper white and peak in nits, strength of the light above white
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
    color.rgb = ToDisplay( color.rgb * g_Params.x, g_Hdr );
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
    float4 g_Hdr; // paper white and peak in nits, strength of the light above white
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

    return float4( ToDisplay( saturate( color * g_Params.x ), g_Hdr ), 1.0 );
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
