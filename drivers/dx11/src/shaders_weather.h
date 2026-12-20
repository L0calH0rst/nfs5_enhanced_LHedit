#pragma once

// HLSL sources, compiled at start up (Driver::CreateShaders). Rain and snow in the air, cloud layers.

namespace dx11z::shaders
{
    // Rain and snow in the air (PLAN.md 16.4 / 16.5, dx11z p2): replaces the game's precipitation (one triangle per particle,
    // at most 300). Thousands of thin streaks or soft flakes, drawn instanced without a vertex buffer: each instance hashes
    // its place in a box of the world around the camera that falls with the precipitation and wraps, so the particles stay
    // in the world. Streak = the path relative to the camera during a short exposure (fall + wind - camera motion), so they
    // stretch with speed. Depth tested against the scene (z = 1 - 0.5 / w like the game), not written.
    inline constexpr char PRECIP[] = R"hlsl(
cbuffer PrecipConstants : register( b0 )
{
    float4 g_Target; // 1 / width, 1 / height of the frame copy (rain), 1 / width, 1 / height of the game
    float4 g_Viewport; // fx, fy, cx, cy of the game projection
    row_major float4x4 g_ClipOfView;
    float4 g_CamPos; // xyz camera in the world, w size of the box (m)
    float4 g_Right; // xyz right of the camera in the world, w kind (1 rain, 2 snow)
    float4 g_Up; // xyz up, w intensity 0..1
    float4 g_Fwd; // xyz forward, w time s
    float4 g_Fall; // xyz fall and wind (m/s, world), w exposure s
    float4 g_CamVel; // xyz velocity of the camera (m/s, world), w width of a particle (m)
    float4 g_Colour; // rgb light of the particles, a opacity
    float4 g_Extra; // x lightning flash, y least width in pixels, z longest streak (m), w unused
    float4 g_Soft; // rain (16.4e): x blur near (pixels at 1/z - 1/focus = 1), y 1 / focus (1/m), z blur far (pixels from 15 m), w far fade exponent
    float4 g_Refract; // rain (16.4e): x 1 = colour from the frame copy, y lift of the background, z share of the light rgb of g_Colour, w unused
    // Cabin of the driver's car (B49, BUGS.md section 41), only in the cockpit view: in the space of the car (x right, y up,
    // z forward, from its centre). Origin xyz centre of the car in the world, w 0 off, 1 leave out, 2 test (red).
    float4 g_CabinOrigin;
    float4 g_CabinRight; // xyz right of the car, w half inner width (m)
    float4 g_CabinUp; // xyz up, w floor (m)
    float4 g_CabinFwd; // xyz forward, w rear end (m, seat back or wind shadow)
    float4 g_CabinShield; // windscreen: x z of the top edge, y height of the top edge, z rake (z per m down), w farthest z forward
    float4 g_CabinTop; // top: x at the windscreen, y rise per m back (wind shadow), z highest, w soft edge (m)
};

// Rain in the light of the cars (16.4f, REFLEXION-WETTER.md 16.4g): the headlight model of the scene shader (doc/LICHT.md 7.2,
// light map in the ground plane of the light, minus height) and the tail light glow (LICHT.md 9.5), here per vertex of a
// streak. The matrices take the metric view space of PrecipVS (ToView) to the light space of each light: rigid (rotation and
// translation), so row 3 is the eye in light space; the lamp sits at the origin of its light space.
cbuffer PrecipLights : register( b1 )
{
    float4 g_LShape; // x strength ('[Weather] PrecipHeadlights' x gain), y forward gain, z tail light share, w night minimum
    int4 g_LCount; // x car lights (0 = the player's when lit, then the others), y tail glows
    float4 g_LRearShape; // as g_RearShape of the scene: rear offset, reach, lamp x, lamp spread
    float4 g_LUnused;
    float4 g_LColour[17];
    float4 g_LScale[17]; // x scale x, y scale z, z scale y (the player's with the high beam factors)
    row_major float4x4 g_LViewToLight[17];
    float4 g_LRearLeft[16]; // w: offset of this glow, 0 = g_LRearShape.x
    float4 g_LRearRight[16];
    row_major float4x4 g_LRearViewToLight[16];
};

Texture2D g_Back : register( t0 ); // rain: the frame before the precipitation (16.4e)
SamplerState g_BackSampler : register( s0 );
Texture2D g_HeadMap : register( t1 ); // rain (16.4f): the light map of the scene (R8, 128 x 128)
SamplerState g_HeadSampler : register( s1 );

struct PrecipOut
{
    float4 m_Position : SV_Position;
    float2 m_Uv : TEXCOORD0; // along from the start of the capsule, across (pixels)
    nointerpolation float3 m_Seg : TEXCOORD1; // length, radius (pixels), opacity
    nointerpolation float m_Cabin : TEXCOORD2; // B49 test picture: > 0 = in the cabin (drawn red)
    float4 m_Light : TEXCOORD3; // rain (16.4f): rgb light of the cars at this end of the streak, a least brightness at night
};

// 16.4f: light of the cars at a point of the view space of PrecipVS. Car lights as the scene (map, height, colour) times a
// forward scattering: seen against the light (lamp -> drop -> eye in a line) brighter by up to 1 + g_LShape.y. Tail and brake
// lights as the glow of the scene, times g_LShape.z.
float3 PrecipCarLight( float3 v )
{
    float3 sum = float3( 0.0, 0.0, 0.0 );
    for ( int i = 0; i < g_LCount.x; ++i )
    {
        float3 l = mul( float4( v, 1.0 ), g_LViewToLight[i] ).xyz;
        float iz = l.z * g_LScale[i].y;
        float ix = l.x * g_LScale[i].x;
        if ( iz > 0.5 && iz < 126.5 && abs( ix ) < 62.5 )
        {
            float map = g_HeadMap.SampleLevel( g_HeadSampler, float2( ( ix + 64.5 ) / 128.0, ( iz + 0.5 ) / 128.0 ), 0 ).r * 255.0;
            float factor = max( map - abs( l.y * g_LScale[i].z ), 0.0 ) / 256.0;
            float3 toEye = g_LViewToLight[i][3].xyz - l;
            float c = dot( l, toEye ) * rsqrt( max( dot( l, l ) * dot( toEye, toEye ), 1e-6 ) );
            float f = saturate( 0.5 + 0.5 * c );
            f *= f;
            f *= f;
            sum += g_LColour[i].rgb * factor * ( 1.0 + g_LShape.y * f );
        }
    }
    for ( int r = 0; r < g_LCount.y; ++r )
    {
        float3 rear = mul( float4( v, 1.0 ), g_LRearViewToLight[r] ).xyz;
        float d = rear.z - ( g_LRearLeft[r].w > 0.0 ? g_LRearLeft[r].w : g_LRearShape.x );
        if ( d > -0.3 && d < g_LRearShape.y * 6.0 )
        {
            float along = exp( -max( d, 0.0 ) / g_LRearShape.y ) * saturate( ( d + 0.3 ) / 0.3 );
            float up = exp( -abs( rear.y ) / 1.2 );
            float spread = g_LRearShape.w * ( 1.0 + max( d, 0.0 ) * 0.5 );
            float left = exp( -( rear.x - g_LRearShape.z ) * ( rear.x - g_LRearShape.z ) / ( spread * spread ) );
            float right = exp( -( rear.x + g_LRearShape.z ) * ( rear.x + g_LRearShape.z ) / ( spread * spread ) );
            sum += ( g_LRearLeft[r].rgb * left + g_LRearRight[r].rgb * right ) * ( along * up * g_LShape.z );
        }
    }
    return sum * g_LShape.x;
}

uint PHash( uint x )
{
    x ^= x >> 16;
    x *= 0x7feb352du;
    x ^= x >> 15;
    x *= 0x846ca68bu;
    x ^= x >> 16;
    return x;
}

float3 PRand3( uint i )
{
    return float3( PHash( i * 3u + 1u ), PHash( i * 3u + 2u ), PHash( i * 3u + 3u ) ) * ( 1.0 / 4294967296.0 );
}

float3 ToView( float3 world )
{
    float3 d = world - g_CamPos.xyz;
    return float3( dot( d, g_Right.xyz ), dot( d, g_Up.xyz ), -dot( d, g_Fwd.xyz ) );
}

// B49: how deep a point of the world lies in the cabin, 0 outside ... 1 at least the soft edge inside. The cabin: between
// the doors, from the floor up to the top, from the rear end forward to the windscreen (raked: lower down it lies farther
// forward). Top: closed roof flat at the roof; open, at the top edge of the windscreen, rising behind it with the speed
// (air flows over the screen, the wind shadow reaches farther back and higher). driver_weather.cpp PrecipCabinCut is the same on
// the CPU (share for the log): change both.
float CabinCut( float3 world )
{
    float3 d = world - g_CabinOrigin.xyz;
    float3 q = float3( dot( d, g_CabinRight.xyz ), dot( d, g_CabinUp.xyz ), dot( d, g_CabinFwd.xyz ) );
    float top = min( g_CabinTop.x + g_CabinTop.y * max( g_CabinShield.x - q.z, 0.0 ), g_CabinTop.z );
    float front = min( g_CabinShield.x + max( g_CabinShield.y - q.y, 0.0 ) * g_CabinShield.z, g_CabinShield.w );
    float inside = min( min( g_CabinRight.w - abs( q.x ), q.y - g_CabinUp.w ), min( min( top - q.y, front - q.z ), q.z - g_CabinFwd.w ) );
    return saturate( inside / g_CabinTop.w );
}

PrecipOut PrecipVS( uint vid : SV_VertexID, uint iid : SV_InstanceID )
{
    PrecipOut o;
    o.m_Position = float4( 0.0, 0.0, -1.0, 1.0 );
    o.m_Uv = float2( 0.0, 0.0 );
    o.m_Seg = float3( 1.0, 1.0, 0.0 );
    o.m_Cabin = 0.0;
    o.m_Light = float4( 0.0, 0.0, 0.0, 0.0 );

    bool snow = g_Right.w > 1.5;
    float box = g_CamPos.w;
    float t = g_Fwd.w;
    float3 r = PRand3( iid );
    float3 r2 = PRand3( iid + 7919u );
    float3 fall = g_Fall.xyz * ( snow ? lerp( 0.6, 1.3, r2.x ) : lerp( 0.85, 1.15, r2.x ) );
    float3 centre = g_CamPos.xyz + g_Fwd.xyz * box * 0.3;
    float3 offset = ( frac( ( r * box + fall * t - centre ) / box ) - 0.5 ) * box;
    float3 p = centre + offset;
    if ( snow )
    {
        // Flakes tumble and swirl about their path.
        float phase = r2.y * 6.2832;
        p += float3( sin( t * ( 0.7 + r2.z ) + phase ), 0.3 * sin( t * 1.3 + phase * 2.0 ), cos( t * ( 0.5 + r2.y ) + phase * 1.3 ) ) * 0.3;
    }
    float edge = max( max( abs( offset.x ), abs( offset.y ) ), abs( offset.z ) ) / box;
    float fade = saturate( ( 0.5 - edge ) * 8.0 );

    // B49: in the cockpit view leave out what lies in the cabin, head or tail of the streak (fainter at the soft edge).
    float3 tailWorld = p - ( fall - g_CamVel.xyz ) * g_Fall.w;
    float cabin = 0.0;
    if ( g_CabinOrigin.w > 0.5 )
    {
        cabin = max( CabinCut( p ), CabinCut( tailWorld ) );
        if ( g_CabinOrigin.w < 1.5 )
        {
            if ( cabin >= 1.0 )
                return o;
            fade *= 1.0 - cabin;
        }
        else
            o.m_Cabin = cabin;
    }

    float3 head = ToView( p );
    float3 tail = ToView( tailWorld );
    float3 along = tail - head;
    float alongLength = length( along );
    if ( alongLength > g_Extra.z )
        tail = head + along * ( g_Extra.z / alongLength );
    float3 ch = mul( float4( head, 1.0 ), g_ClipOfView ).xyz;
    float3 ct = mul( float4( tail, 1.0 ), g_ClipOfView ).xyz;
    if ( ch.z < 0.6 || ct.z < 0.6 )
        return o;
    float2 sh = ch.xy / ch.z * g_Viewport.xy + g_Viewport.zw;
    float2 st = ct.xy / ct.z * g_Viewport.xy + g_Viewport.zw;
    float2 axis = st - sh;
    float axisLength = length( axis );
    float widthTrue = g_CamVel.w * g_Viewport.x / ch.z;
    float core = max( widthTrue, g_Extra.y );
    float width = core;
    float cover = saturate( widthTrue / g_Extra.y ); // thinner than the least width: fainter instead
    float spread = 1.0;
    if ( !snow )
    {
        // Rain catches the light: far streaks stay visible (16.4c, square root by default '[Weather] PrecipFarFade').
        cover = pow( cover, g_Soft.w );
        // Soft by distance (16.4e): out of focus near the camera (grows with 1/z - 1/focus), blurred far (from 3 m, full
        // at 15 m). The same water over the wider streak: fainter by core / width.
        float blur = g_Soft.x * max( 1.0 / ch.z - g_Soft.y, 0.0 ) + g_Soft.z * saturate( ( ch.z - 3.0 ) / 12.0 );
        width = core + blur;
        spread = core / width;
    }
    float2 dir = axisLength > 1e-3 ? axis / axisLength : float2( 0.0, 1.0 );
    float2 perp = float2( -dir.y, dir.x );

    // Two triangles: along 0 (head) .. 1 (tail), across -1 .. 1.
    const float2 corners[6] = { float2( 0, -1 ), float2( 1, -1 ), float2( 0, 1 ), float2( 0, 1 ), float2( 1, -1 ), float2( 1, 1 ) };
    float2 q = corners[vid];
    float2 a0 = sh - dir * width * 0.5;
    float2 a1 = st + dir * width * 0.5;
    float2 s = lerp( a0, a1, q.x ) + perp * q.y * width * 0.5;
    float w = lerp( ch.z, ct.z, q.x );
    o.m_Position = float4( ( s.x * g_Target.z * 2.0 - 1.0 ) * w, ( 1.0 - s.y * g_Target.w * 2.0 ) * w, w - 0.5, w );
    float total = axisLength + width;
    o.m_Uv = float2( q.x * total, q.y * width * 0.5 );
    // A long streak spreads the same water over more pixels: fainter.
    float energy = snow ? 1.0 : saturate( 2.0 * core / max( axisLength, core ) + 0.7 );
    o.m_Seg = float3( total, width * 0.5, g_Colour.a * fade * cover * spread * energy * lerp( 0.6, 1.0, r2.z ) );
    if ( !snow )
    {
        // 16.4f: the light of the cars at this end of the streak (head or tail), between them interpolated. At night a least
        // brightness, 0.6 of it from 15 m: the rain stays faintly visible without light. It is a colour under the opacity of
        // the streak (about 0.04 far, 0.3 near), so thin far streaks take more of it and strong near ones less.
        o.m_Light.rgb = PrecipCarLight( lerp( head, tail, q.x ) );
        o.m_Light.a = g_LShape.w * lerp( 1.0, 0.6, saturate( ( w - 3.0 ) / 12.0 ) ) * clamp( 0.12 / max( o.m_Seg.z, 1e-3 ), 0.4, 2.0 );
    }
    return o;
}

float4 PrecipPS( PrecipOut input ) : SV_Target
{
    float total = input.m_Seg.x;
    float radius = input.m_Seg.y;
    float dx = max( max( radius - input.m_Uv.x, input.m_Uv.x - ( total - radius ) ), 0.0 );
    float d = length( float2( dx, input.m_Uv.y ) ) / radius;
    if ( input.m_Cabin > 0.0 )
    {
        // B49 test picture ('[Weather] PrecipCabin = 2'): particles in the cabin red, clearly visible.
        float testA = ( 1.0 - smoothstep( 0.25, 1.0, d ) ) * max( input.m_Seg.z, 0.6 );
        clip( testA - 0.002 );
        return float4( 1.0, 0.1 + 0.4 * ( 1.0 - input.m_Cabin ), 0.1, testA );
    }
    if ( g_Right.w > 1.5 )
    {
        // Snow as before 16.4e.
        float snowA = ( 1.0 - smoothstep( 0.25, 1.0, d ) ) * input.m_Seg.z;
        clip( snowA - 0.002 );
        return float4( g_Colour.rgb * ( 1.0 + g_Extra.x ), snowA );
    }

    // Rain (16.4e): a Gaussian like cross section (exp(-3 d^2), lowered to 0 at the edge) instead of a drawn line.
    float a = saturate( ( exp( -3.0 * d * d ) - 0.0498 ) * ( 1.0 / 0.9502 ) ) * input.m_Seg.z;
    a *= lerp( 1.0, 0.6, saturate( input.m_Uv.x / total ) ); // the head is brightest
    clip( a - 0.002 );
    float3 colour = g_Colour.rgb;
    if ( g_Refract.x > 0.5 )
    {
        // A drop is a small lens: it shows the scene behind it, blurred and a little brighter, plus a little of the light
        // around (sky). Before a dark ground the streak is dark, before the sky bright. Five taps over a few pixels.
        float2 uv = input.m_Position.xy * g_Target.xy;
        float2 tap = ( radius + 3.0 ) * g_Target.zw;
        float3 back = g_Back.SampleLevel( g_BackSampler, uv, 0.0 ).rgb * 2.0;
        back += g_Back.SampleLevel( g_BackSampler, uv + float2( tap.x, 0.0 ), 0.0 ).rgb;
        back += g_Back.SampleLevel( g_BackSampler, uv - float2( tap.x, 0.0 ), 0.0 ).rgb;
        back += g_Back.SampleLevel( g_BackSampler, uv + float2( 0.0, tap.y ), 0.0 ).rgb;
        back += g_Back.SampleLevel( g_BackSampler, uv - float2( 0.0, tap.y ), 0.0 ).rgb;
        colour = back * ( ( 1.0 + g_Refract.y ) / 6.0 ) + g_Colour.rgb * g_Refract.z;
    }
    colour *= 1.0 + g_Extra.x;

    // 16.4f: the night least and the light of the cars on top of the colour from behind. The frame is 8 bit UNORM: a colour
    // above 1 would be cut before the blend; brighter than 1 the streak gets more opaque instead (about the same light added).
    colour = max( colour, input.m_Light.a * float3( 0.9, 0.95, 1.0 ) ) + input.m_Light.rgb;
    float peak = max( max( colour.r, colour.g ), colour.b );
    if ( peak > 1.0 )
    {
        a = min( a * peak, max( a, 0.9 ) );
        colour /= peak;
    }
    return float4( colour, a );
}
)hlsl";

    // Cloud layers in front of the sky dome (REFLEXION-WETTER.md 16.8, Paket F). Drawn once per view between the sky (and its
    // edge fill, B32) and the world (start of the first queue run), so the world covers them. Per pixel the ray of the view is
    // cut with a scud plane and three cloud slabs above the camera (three samples over the thickness of each); the density comes
    // from a tileable noise texture made at the start (RGBA: r, b, a three base patterns, g finer detail), moved by the wind.
    // The layers lie in the world with their own scales, so the near ones pass faster when driving (parallax).
    // Output premultiplied (One, InvSrcAlpha).
    inline constexpr char CLOUDS[] = R"hlsl(
cbuffer CloudConstants : register( b0 )
{
    float4 g_Viewport; // fx, fy, cx, cy of the game
    row_major float4x4 g_ViewOfClip;
    float4 g_Scale; // xy game pixels per render pixel, z test view ('[Weather] CloudDebug'), w lightning 0..1
    float4 g_WorldX; // view -> world x
    float4 g_WorldY; // view -> world y (up)
    float4 g_WorldZ; // view -> world z
    float4 g_Layer[4]; // 0 scud, 1..3 cloud layers: x height of the base above the camera (m), y cover 0..1, z 1 / tile size (1/m), w opacity (0 = off)
    float4 g_Offset[4]; // xy camera and wind drift in tiles (wrapped), z base pattern (0 r, 1 b, 2 a), w haze towards the horizon colour (far layers)
    float4 g_Sun; // xyz sun direction in the world, w 1 = a sun above the horizon
    float4 g_Lit; // rgb lit top of the clouds, w softness of their edge
    float4 g_Shade; // rgb underside of a thick cloud, w -
    float4 g_Horizon; // rgb horizon (fog colour of the world, graded), w how much the far clouds take of it (0 = no fog colour known)
    float4 g_Fade; // x sin elevation where the clouds are gone, y sin elevation of full opacity, z denser towards the horizon, w max distance (m)
    float4 g_Flash; // xyz direction of the lightning in the world, w its reach (1 - cos of the angle)
    float4 g_Volume; // x thickness of a layer (share of its height), y step towards the sun (tiles), z scud colour (share from the underside
                     // to the lit top), w softness of the edges ('[Weather] CloudSoftness', W1)
};

Texture2D g_Noise : register( t0 );
SamplerState g_NoiseSampler : register( s0 );

struct CloudOut
{
    float4 m_Position : SV_Position;
};

CloudOut CloudVS( uint id : SV_VertexID )
{
    CloudOut output;
    float2 corner = float2( ( id << 1 ) & 2, id & 2 );
    output.m_Position = float4( corner.x * 2.0 - 1.0, 1.0 - corner.y * 2.0, 0.0, 1.0 );
    return output;
}

float Pattern( float4 t, float which )
{
    return which < 0.5 ? t.r : ( which < 1.5 ? t.b : t.a );
}

float4 CloudPS( CloudOut input ) : SV_Target
{
    float2 game = input.m_Position.xy * g_Scale.xy;
    float3 ray = mul( float4( ( game.x - g_Viewport.z ) / g_Viewport.x, ( game.y - g_Viewport.w ) / g_Viewport.y, 1.0, 0.0 ), g_ViewOfClip ).xyz;
    float3 dir = normalize( float3( dot( g_WorldX.xyz, ray ), dot( g_WorldY.xyz, ray ), dot( g_WorldZ.xyz, ray ) ) );
    float up = dir.y;
    float safe_up = max( up, 1e-3 );
    // Gone towards the horizon (the dome keeps its painted horizon), no hard edge.
    float fade = smoothstep( g_Fade.x, g_Fade.y, up );
    // Below the clouds (mostly the lower half of the screen, the world covers it later): no work, except in the test view.
    if ( fade <= 0.0 && g_Scale.z < 0.5 )
        discard;
    float horizon = 1.0 - smoothstep( 0.0, 0.35, up );
    float2 sun_xz = g_Sun.xz / max( length( g_Sun.xz ), 1e-3 );
    float silver = g_Sun.w * pow( saturate( dot( dir, g_Sun.xyz ) ), 16.0 );
    float glow = g_Scale.w * ( 0.3 + 1.5 * saturate( 1.0 - ( 1.0 - dot( dir, g_Flash.xyz ) ) / max( g_Flash.w, 1e-3 ) ) );
    float3 flash_colour = float3( 0.85, 0.88, 1.0 );
    float haze_known = g_Horizon.w > 0.0 ? 1.0 : 0.0;

    float3 colour = float3( 0.0, 0.0, 0.0 );
    float alpha = 0.0;

    float soft = g_Volume.w;

    // Scud (rain, storm): low ragged fragments, one plane, the nearest of all. W1: soft frayed edges, between underside and top
    // in colour, rarer (higher threshold) and smaller (finer tile from the CPU).
    {
        float dist = min( g_Layer[0].x / safe_up, g_Fade.w );
        float2 uv = g_Offset[0].xy + dir.xz * ( dist * g_Layer[0].z );
        float fine = g_Noise.Sample( g_NoiseSampler, uv * 3.0 + float2( 0.5, 0.25 ) ).g;
        float n = g_Noise.Sample( g_NoiseSampler, uv ).a * 0.75 + fine * 0.25;
        float d = saturate( ( n - ( 0.78 - 0.12 * g_Layer[0].y ) ) / ( 0.06 + 0.27 * soft ) );
        d = d * d * ( 3.0 - 2.0 * d ) * g_Layer[0].w;
        float3 c = lerp( g_Shade.rgb, g_Lit.rgb, g_Volume.z ) + flash_colour * glow * 0.5;
        c = lerp( c, g_Horizon.rgb, g_Horizon.w * horizon * horizon );
        if ( g_Scale.z > 1.5 )
            c = float3( 1.0, 1.0, 0.0 );
        colour += ( 1.0 - alpha ) * d * c;
        alpha += ( 1.0 - alpha ) * d;
    }

    // Cloud layers, low to high (front to back). Each a slab of g_Volume.x times its height, sampled at three heights:
    // flat base, dense parts reach higher (column), below dark, on top and towards the sun lit. A slanted ray crosses the
    // slab over a long way, so the sides of the clouds show near the horizon.
    [unroll] for ( int i = 1; i < 4; ++i )
    {
        float h0 = g_Layer[i].x;
        float thick = h0 * g_Volume.x;
        float mid_dist = min( ( h0 + 0.5 * thick ) / safe_up, g_Fade.w );
        float2 uv_mid = g_Offset[i].xy + dir.xz * ( mid_dist * g_Layer[i].z );
        float detail = ( g_Noise.Sample( g_NoiseSampler, uv_mid * 4.0 + float2( 0.37, 0.61 ) * i ).g - 0.5 ) * 0.25;
        // W1 erosion: a finer noise eats into the edge only (feathery rim, dense inside).
        float erode = g_Noise.Sample( g_NoiseSampler, uv_mid * 13.0 + float2( 0.71, 0.13 ) * i ).g - 0.5;
        float n_mid = Pattern( g_Noise.Sample( g_NoiseSampler, uv_mid ), g_Offset[i].z ) + detail;
        // Self shadow: the density one step towards the sun; where it falls that way, the cloud is lit.
        float n_sun = Pattern( g_Noise.Sample( g_NoiseSampler, uv_mid + sun_xz * g_Volume.y ), g_Offset[i].z ) + detail;
        float toward = g_Sun.w * saturate( 0.5 + ( n_mid - n_sun ) * 4.0 );
        // Cover: share of the sky taken, more towards the horizon; above 0.8 a closed grey ground with structure.
        float cover = saturate( g_Layer[i].y + ( 1.0 - g_Layer[i].y ) * g_Fade.z * horizon );
        float threshold = 0.78 - 0.62 * cover;
        // W1: from cover 0.6 to 0.95 more and more a closed grey deck; the pattern then shades it (soft light and dark areas)
        // instead of cutting islands out of it.
        float deck = smoothstep( 0.6, 0.95, cover );
        float width = g_Lit.w * ( 1.0 + soft );
        float ramp = 4.0 / ( 1.0 + soft );
        float haze = saturate( g_Horizon.w * horizon * horizon + g_Offset[i].w * haze_known );
        [unroll] for ( int k = 0; k < 3; ++k )
        {
            float z = ( k + 0.5 ) / 3.0; // 0 base ... 1 top of the slab
            float n = n_mid;
            if ( k != 1 )
            {
                float dist = min( ( h0 + thick * z ) / safe_up, g_Fade.w );
                float2 uv = g_Offset[i].xy + dir.xz * ( dist * g_Layer[i].z );
                n = Pattern( g_Noise.Sample( g_NoiseSampler, uv ), g_Offset[i].z ) + detail;
            }
            // Soft edge across the threshold (W1: width and ramp from 'CloudSoftness'), denser inside, frayed at the rim.
            float base = saturate( ( n - threshold ) / width + 0.5 );
            float rim = base * ( 1.0 - base ) * 4.0;
            base = saturate( base + erode * rim * 1.2 * ( 0.5 + 0.5 * soft ) );
            base = base * base * ( 3.0 - 2.0 * base );
            float column = base * 1.15; // top of the cloud in the slab
            float occupied = saturate( ( column - z * 0.8 ) * ramp );
            // The deck: the base nearly closed, the upper samples keep the shape.
            if ( k == 0 )
                occupied = lerp( occupied, 0.8 + 0.2 * saturate( ( n - 0.3 ) * 2.0 ), deck );
            float a = occupied * 0.55 * g_Layer[i].w;
            float light = 0.15 + 0.55 * z + 0.3 * ( 1.0 - saturate( column ) ) + toward * 0.4;
            // Under the deck the pattern as soft brighter (thin) and darker (thick) areas.
            light += ( threshold + 0.1 - n ) * 0.9 * deck;
            float3 c = lerp( g_Shade.rgb, g_Lit.rgb, saturate( light ) );
            c += g_Lit.rgb * silver * ( 1.0 - saturate( column ) ) * 0.8;
            // Lightning from inside: the whole deck a little, around the flash much more.
            c += flash_colour * glow * occupied;
            // Far clouds and the higher layers into the haze of the horizon.
            c = lerp( c, g_Horizon.rgb, haze );
            if ( g_Scale.z > 1.5 )
                c = float3( i == 1, i == 2, i == 3 ) * ( 0.4 + 0.6 * z );
            colour += ( 1.0 - alpha ) * a * c;
            alpha += ( 1.0 - alpha ) * a;
        }
    }
    colour *= fade;
    alpha *= fade;
    // Test view: only the cloud layers, on black.
    if ( g_Scale.z > 0.5 )
        return float4( colour, 1.0 );
    return float4( colour, alpha );
}
)hlsl";
}
