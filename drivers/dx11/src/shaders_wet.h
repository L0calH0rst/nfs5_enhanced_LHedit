#pragma once

// HLSL sources, compiled at start up (Driver::CreateShaders). Reflection on the wet road.

namespace dx11z::shaders
{
    // Wet road (REFLEXION-WETTER.md 16.2b sky gloss, 16.2c screen space reflection). Fullscreen triangle of REFLECT's MainVS.
    // SourcePS (half size, with levels): the frame, only what is far away (premultiplied, alpha = share), the normals of flat ground.
    // TracePS (half size, with levels): road pixels; the normal averaged over some metres of the road (the mesh is coarse, its
    // edges would break the picture), mirrored ray marched through the depth; what it does not hit takes the far part of the
    // frame in the mirrored direction (sky, far hills).
    // MainPS: over the road pixels (stencil test outside), blurred like rough asphalt: more with the distance of the thing from
    // the road, more up and down than across; added to the road and broken up by its grain. Colour premultiplied (One, InvSrcAlpha).
    // 16.2d: puddles from a noise in world x/z (they stay in place): level water, a mirror with the fresnel of water, darker
    // under it. Bright lamps in the reflection are drawn out to long light streaks up and down the screen. Near the edge of
    // the road they shrink in their own shape (share of road in the level ground around), the pass ends at the asphalt.
    inline constexpr char WET_ROAD[] = R"hlsl(
cbuffer WetConstants : register( b0 )
{
    float4 g_Viewport; // fx, fy, cx, cy of the game
    row_major float4x4 g_ViewOfClip;
    row_major float4x4 g_ClipOfView;
    float4 g_Size; // xy render size, z near plane n of z = 1 - n / w, w pixels per 1080 lines
    float4 g_Up; // xyz up of the world in view space, w strength
    float4 g_Ssr; // x 1 = march the ray, y steps, z longest ray (m), w blur
    float4 g_Debug; // x test view (3 reflection alone, 4 hits green, sky blue, 5 puddles), y radius of the normal average (m, 0 = off), z darkness (0 = day, 1 = night)
    float4 g_CamRight; // xyz right of the camera in the world, w puddle cover (0 = none, 1 = nearly all)
    float4 g_CamUp; // xyz up of the camera in the world, w size of the puddles (m)
    float4 g_CamFwd; // xyz forward of the camera in the world, w strength of the light streaks
    float4 g_CamPos; // xyz place of the camera in the world (m)
};

Texture2D g_Frame : register( t0 ); // SourcePS: the frame; else half size with levels
Texture2D<float> g_Depth : register( t1 );
Texture2D g_Far : register( t2 ); // the far part, premultiplied
Texture2D<uint> g_Stencil : register( t3 ); // TracePS: value 8 = wet road
Texture2D g_Normal : register( t4 ); // normal of flat ground x share, share
Texture2D g_Reflection : register( t5 ); // MainPS: colour x share, share
Texture2D g_Info : register( t6 ); // MainPS: hit distance x hit share, hit share, fresnel, 1 = road
Texture2D g_Full : register( t7 ); // MainPS: the frame at full size
Texture2D g_Road : register( t8 ); // road x counted, counted: level ground only (cars and walls do not count)
SamplerState g_Sampler : register( s0 );

// Distance along the view axis; the cleared depth (sky) is very far.
float WAt( int2 p )
{
    float d = g_Depth.Load( int3( clamp( p, int2( 0, 0 ), int2( g_Size.xy ) - 1 ), 0 ) );
    return d <= 1e-5 ? 1e6 : g_Size.z / max( d, 1e-7 );
}

float3 ViewFrom( float2 pixel, float w )
{
    float2 game = pixel * ( 2.0 * g_Viewport.zw ) / g_Size.xy;
    return mul( float4( ( game - g_Viewport.zw ) / g_Viewport.xy * w, w, 1.0 ), g_ViewOfClip ).xyz;
}

float3 ViewAt( int2 p )
{
    return ViewFrom( p + 0.5, WAt( p ) );
}

// Value noise with smooth steps between the corners of a grid of 1.
float Hash( float2 p )
{
    float3 q = frac( p.xyx * 0.1031 );
    q += dot( q, q.yzx + 33.33 );
    return frac( ( q.x + q.y ) * q.z );
}

float ValueNoise( float2 p )
{
    float2 i = floor( p );
    float2 f = p - i;
    float2 u = f * f * ( 3.0 - 2.0 * f );
    return lerp( lerp( Hash( i ), Hash( i + float2( 1.0, 0.0 ) ), u.x ), lerp( Hash( i + float2( 0.0, 1.0 ) ), Hash( i + float2( 1.0, 1.0 ) ), u.x ), u.y );
}

// Share of water of a view position (0 = none, 1 = puddle). Fixed to the world: world = position + x right + y up - z forward.
// The finer noise fades with the distance, the puddles themselves from 120 to 220 m (they would only flicker there).
float Puddle( float3 view, float w, float road )
{
    if ( g_CamRight.w < 0.005 || w > 220.0 )
        return 0.0;
    float3 world = g_CamPos.xyz + view.x * g_CamRight.xyz + view.y * g_CamUp.xyz - view.z * g_CamFwd.xyz;
    float2 p = world.xz / g_CamUp.w;
    float detail = saturate( ( 90.0 - w ) / 60.0 );
    float n = 0.55 * ValueNoise( p ) + ( 0.3 * ValueNoise( p * 2.13 + 17.1 ) + 0.15 * detail * ValueNoise( p * 4.71 + 41.3 ) ) + 0.075 * ( 1.0 - detail );
    float threshold = 0.78 - 0.42 * g_CamRight.w + 0.45 * ( 1.0 - smoothstep( 0.55, 0.95, road ) );
    return smoothstep( threshold, threshold + 0.10, n ) * saturate( ( 220.0 - w ) / 100.0 );
}

// Share of road in the level ground within about a third of the puddle size around a pixel of the render size.
float Focal();
float RoadShare( float2 pixel, float w )
{
    float radius = 0.3 * g_CamUp.w * Focal() / max( w, 0.1 );
    float level = clamp( log2( max( radius * 0.5, 1.0 ) ) - 1.0, 0.0, 9.0 );
    float2 sum = float2( 0.0, 0.0 );
    [unroll] for ( int k = 0; k < 4; ++k )
    {
        float2 offset = float2( k & 1 ? 0.5 : -0.5, k & 2 ? 0.5 : -0.5 ) * radius;
        sum += g_Road.SampleLevel( g_Sampler, ( pixel + offset ) / g_Size.xy, level ).rg;
    }
    return sum.y > 1e-4 ? sum.x / sum.y : 1.0;
}

// Fresnel of a water film: a mirror along the road.
float WaterFresnel( float facing )
{
    return 0.02 + 0.98 * pow( saturate( 1.0 - facing ), 5.0 );
}

// Clip (x, y, w) of a view position to render pixels.
float2 PixelOf( float3 clip_at )
{
    return ( clip_at.xy / clip_at.z * g_Viewport.xy + g_Viewport.zw ) * g_Size.xy / ( 2.0 * g_Viewport.zw );
}

struct SourceOut
{
    float4 m_Frame : SV_Target0;
    float4 m_Far : SV_Target1;
    float4 m_Normal : SV_Target2;
    float4 m_Road : SV_Target3;
};

// Normal from the four neighbours at a distance of 'gap' pixels, the sides without a jump in the depth count.
float3 NormalAt( int2 pixel, float3 centre, int gap )
{
    float3 l = ViewAt( pixel + int2( -gap, 0 ) ) - centre;
    float3 r = ViewAt( pixel + int2( gap, 0 ) ) - centre;
    float3 t = ViewAt( pixel + int2( 0, -gap ) ) - centre;
    float3 b = ViewAt( pixel + int2( 0, gap ) ) - centre;
    float size = max( length( centre ), 1e-3 );
    float4 jump = abs( float4( dot( l, centre ), dot( r, centre ), dot( t, centre ), dot( b, centre ) ) ) / ( size * size );
    float4 side = jump.zxwy + jump.xwyz; // t l, l b, b r, r t
    float4 weight = 1.0 / ( 1e-4 + side * side * 1e3 );
    float3 c0 = cross( t, l );
    float3 c1 = cross( l, b );
    float3 c2 = cross( b, r );
    float3 c3 = cross( r, t );
    float3 n = c0 * ( weight.x * rsqrt( max( dot( c0, c0 ), 1e-20 ) ) ) + c1 * ( weight.y * rsqrt( max( dot( c1, c1 ), 1e-20 ) ) ) +
        c2 * ( weight.z * rsqrt( max( dot( c2, c2 ), 1e-20 ) ) ) + c3 * ( weight.w * rsqrt( max( dot( c3, c3 ), 1e-20 ) ) );
    n *= rsqrt( max( dot( n, n ), 1e-20 ) );
    return dot( n, g_Up.xyz ) < 0.0 ? -n : n;
}

SourceOut SourcePS( float4 position : SV_Position )
{
    SourceOut o;
    int2 p = int2( position.xy ) * 2;
    float3 colour = g_Frame.SampleLevel( g_Sampler, position.xy * 2.0 / g_Size.xy, 0 ).rgb;
    float w = WAt( p );
    float nearest = min( min( w, WAt( p + int2( 1, 0 ) ) ), min( WAt( p + int2( 0, 1 ) ), WAt( p + int2( 1, 1 ) ) ) );
    float share = smoothstep( 25.0, 60.0, nearest );
    o.m_Frame = float4( colour, 1.0 );
    o.m_Far = float4( colour * share, share );
    // Only what lies flat: posts, walls and leaves over the road keep its stencil mark when they are blended.
    o.m_Normal = float4( 0.0, 0.0, 0.0, 0.0 );
    o.m_Road = float4( 0.0, 0.0, 0.0, 0.0 );
    if ( w < 400.0 )
    {
        float3 origin = ViewAt( p );
        int gap = max( int( 2.0 * g_Size.w + 0.5 ), 1 );
        float3 normal = normalize( NormalAt( p, origin, gap ) + NormalAt( p, origin, gap * 3 ) );
        float level_share = smoothstep( 0.80, 0.93, dot( normal, g_Up.xyz ) );
        o.m_Normal = float4( normal * level_share, level_share );
        float road = ( g_Stencil.Load( int3( p, 0 ) ) & 8 ) != 0 ? 1.0 : 0.0;
        o.m_Road = float4( road * level_share, level_share, 0.0, 0.0 );
    }
    return o;
}

float Focal()
{
    return abs( g_Viewport.y ) * g_Size.y / ( 2.0 * g_Viewport.w );
}

// Normal of the road averaged over a disc of g_Debug.y metres on it: 24 lookups in three rings, only ground at the same height.
float3 SmoothNormal( float3 origin, float w, float3 normal )
{
    float radius = g_Debug.y;
    if ( radius < 0.1 )
        return normal;
    float3 across = normalize( float3( 1.0, 0.0, 0.0 ) - normal * normal.x );
    float3 along = cross( normal, across );
    // Lookup level: about the gap between two lookups, up and down on the screen, where the road is foreshortened.
    float facing = saturate( -dot( normalize( origin ), normal ) );
    float level = clamp( log2( max( radius * 0.35 * Focal() / w * facing * 0.5, 1.0 ) ), 0.0, 4.0 );
    float3 sum = normal * 0.15;
    const float ring_radius[3] = { 0.3, 0.62, 0.95 };
    const float ring_weight[3] = { 0.9, 0.55, 0.2 };
    [unroll] for ( int r = 0; r < 3; ++r )
    {
        [unroll] for ( int k = 0; k < 8; ++k )
        {
            float angle = ( k + r * 0.333 ) * 0.7853982;
            float far_out = ring_radius[r] * radius;
            float3 at = origin + ( across * cos( angle ) + along * sin( angle ) ) * far_out;
            float3 c = mul( float4( at, 1.0 ), g_ClipOfView ).xyz;
            if ( c.z > 0.4 )
            {
                float2 pixel = PixelOf( c );
                float height = abs( dot( ViewFrom( pixel, WAt( int2( pixel ) ) ) - origin, normal ) );
                float4 there = g_Normal.SampleLevel( g_Sampler, pixel / g_Size.xy, level );
                sum += there.xyz * ( ring_weight[r] * saturate( 2.0 - height / ( 0.1 + 0.08 * far_out ) ) );
            }
        }
    }
    return normalize( sum );
}

// The far part of the frame in a direction: a blurred lookup, wider ones where nearby things cover it. a = found.
float4 FarColour( float3 direction )
{
    float3 c = mul( float4( direction, 0.0 ), g_ClipOfView ).xyz;
    float2 uv = float2( 0.5, -1.0 );
    if ( c.z > 1e-4 )
        uv = PixelOf( c ) / g_Size.xy;
    float above = saturate( -uv.y ); // over the top edge the frame holds nothing: blurrier
    uv = clamp( uv, float2( 0.03, 0.03 ), float2( 0.97, 0.97 ) );
    float4 sum = float4( 0.0, 0.0, 0.0, 0.0 );
    [unroll] for ( int i = 0; i < 4; ++i )
        sum += ( 1.0 - sum.a ) * g_Far.SampleLevel( g_Sampler, uv, 3.0 + 2.0 * i + above * 2.0 );
    return float4( sum.rgb / max( sum.a, 1e-3 ), saturate( sum.a * 8.0 ) );
}

// The mirrored ray through the depth of the frame. Steps in screen space, growing; a hit is refined. xy pixel of the hit,
// z its distance from the road (m), w its share (0 = none), faded at the borders of the frame and at the end of the ray.
float4 Trace( float3 origin, float3 direction, float3 normal, float jitter )
{
    float4 result = float4( 0.0, 0.0, 0.0, 0.0 );
    float3 c0 = mul( float4( origin, 1.0 ), g_ClipOfView ).xyz;
    float3 c1 = mul( float4( origin + direction * g_Ssr.z, 1.0 ), g_ClipOfView ).xyz;
    if ( c1.z < 0.3 )
        c1 = lerp( c0, c1, saturate( ( c0.z - 0.3 ) / max( c0.z - c1.z, 1e-4 ) ) );
    float2 s0 = PixelOf( c0 );
    float2 delta = PixelOf( c1 ) - s0;
    float k0 = 1.0 / c0.z;
    float k1 = 1.0 / c1.z;
    // Only as far as the frame reaches.
    float2 room = ( delta > 0.0 ? g_Size.xy : float2( 0.0, 0.0 ) ) - s0;
    float2 safe = abs( delta ) > 1e-3 ? delta : float2( 1.0, 1.0 );
    float2 reach = abs( delta ) > 1e-3 ? room / safe : float2( 1.0, 1.0 );
    float t_max = saturate( min( reach.x, reach.y ) );
    if ( length( delta ) * t_max < 2.0 )
        return result;

    int steps = int( g_Ssr.y );
    float t_before = 0.0;
    float w_before = c0.z;
    [loop] for ( int i = 0; i < steps; ++i )
    {
        float t = t_max * pow( abs( ( i + jitter ) / g_Ssr.y ), 1.6 );
        float w = 1.0 / lerp( k0, k1, t );
        float scene = WAt( int2( s0 + delta * t ) );
        float thick = 0.6 + 0.05 * scene;
        if ( max( w, w_before ) > scene + 0.01 && min( w, w_before ) < scene + thick )
        {
            float low = t_before;
            float high = t;
            [loop] for ( int k = 0; k < 5; ++k )
            {
                float middle = 0.5 * ( low + high );
                if ( 1.0 / lerp( k0, k1, middle ) > WAt( int2( s0 + delta * middle ) ) + 0.01 )
                    high = middle;
                else
                    low = middle;
            }
            float2 at = s0 + delta * high;
            float there = WAt( int2( at ) );
            float3 way = ViewFrom( at, there ) - origin;
            float metres = length( way );
            // The ray really meets it there, and it is not the road itself: far away a pixel covers much of it.
            float pixel_size = there * 2.0 * g_Viewport.w / ( abs( g_Viewport.y ) * g_Size.y );
            if ( abs( 1.0 / lerp( k0, k1, high ) - there ) < thick && dot( way, normal ) > 0.02 + 0.01 * metres + 2.0 * pixel_size )
            {
                float2 uv = at / g_Size.xy;
                float2 edge = saturate( min( uv, 1.0 - uv ) * 16.0 );
                result = float4( at, metres, edge.x * edge.y * saturate( ( 1.0 - metres / g_Ssr.z ) * 4.0 ) );
                break;
            }
        }
        t_before = t;
        w_before = w;
    }
    return result;
}

float Peak( float3 colour )
{
    return max( colour.r, max( colour.g, colour.b ) );
}

// 1 = a lamp: nearly full and much brighter than the picture around it. A wall in the light is as bright, but so is what lies
// next to it: without this a bright orange house counted as a lamp and drew red streaks over the road.
float LampShare( float3 colour, float2 uv )
{
    float around = Peak( g_Frame.SampleLevel( g_Sampler, uv, 5.0 + log2( max( g_Size.w, 0.5 ) ) ).rgb );
    float peak = Peak( colour );
    return smoothstep( 0.6, 1.0, peak ) * smoothstep( 0.25, 0.5, peak - around );
}

// What of a premultiplied colour is brighter than 'limit', in the hue of the colour (cut off per channel, orange became red).
float3 Excess( float4 colour, float limit )
{
    float peak = Peak( colour.rgb );
    return colour.rgb * ( max( peak - limit * colour.a, 0.0 ) / max( peak, 1e-4 ) );
}

struct TraceOut
{
    float4 m_Reflection : SV_Target0;
    float4 m_Info : SV_Target1;
};

TraceOut TracePS( float4 position : SV_Position )
{
    TraceOut o;
    int2 p = int2( position.xy ) * 2;
    float w = WAt( p );
    float4 ground = g_Normal.Load( int3( int2( position.xy ), 0 ) );
    if ( ( g_Stencil.Load( int3( p, 0 ) ) & 8 ) == 0 || w > 400.0 || ground.a < 0.01 )
        discard;
    float3 origin = ViewAt( p );
    float3 normal = SmoothNormal( origin, w, normalize( ground.xyz ) );
    // Puddles lie level: their normal is the up of the world.
    float puddle = Puddle( origin, w, RoadShare( p + 1.0, w ) ) * ground.a;
    float3 eye = normalize( origin );
    // Schlick for a rough surface: it never gets as bright as a mirror along the road. Water is, MainPS adds that at full size.
    float fresnel = 0.04 + 0.51 * pow( saturate( 1.0 + dot( eye, normal ) ), 5.0 );
    normal = normalize( lerp( normal, g_Up.xyz, puddle ) );

    float3 direction = reflect( eye, normal );
    float4 reflection = FarColour( direction );
    float4 hit = float4( 0.0, 0.0, 0.0, 0.0 );
    if ( g_Ssr.x > 0.5 )
    {
        float jitter = 0.4 + 0.6 * frac( 52.9829189 * frac( dot( position.xy, float2( 0.06711056, 0.00583715 ) ) ) );
        hit = Trace( origin, direction, normal, jitter );
        if ( hit.w > 0.0 )
        {
            float3 colour = g_Frame.SampleLevel( g_Sampler, hit.xy / g_Size.xy, 1.0 ).rgb;
            // Lamps are brighter than the frame can hold: they count double, so they still show after the blur.
            colour *= 1.0 + LampShare( colour, hit.xy / g_Size.xy );
            // Nothing far found: the hit alone, with its own share.
            reflection = float4( lerp( reflection.rgb, colour, reflection.a > 0.0 ? hit.w : 1.0 ), max( reflection.a, hit.w ) );
        }
    }
    o.m_Reflection = float4( reflection.rgb * reflection.a, reflection.a );
    o.m_Info = float4( hit.z * hit.w, hit.w, fresnel, 1.0 );
    return o;
}

// The reflection blurred up and down; a = 1 where enough of it was found.
float4 Blurred( float2 place, float radius )
{
    float level = clamp( log2( radius * 0.5 ), 0.0, 5.0 );
    float4 sum = float4( 0.0, 0.0, 0.0, 0.0 );
    [unroll] for ( int i = 0; i < 9; ++i )
    {
        float at = ( i - 4 ) * 0.25;
        float weight = exp( -2.0 * at * at ) - 0.1;
        float2 side = float2( 0.5 * radius, 0.0 );
        float2 pixel = place + float2( 0.0, at * 3.0 * radius );
        sum += weight * g_Reflection.SampleLevel( g_Sampler, ( pixel + side ) / g_Size.xy, level );
        sum += weight * g_Reflection.SampleLevel( g_Sampler, ( pixel - side ) / g_Size.xy, level );
    }
    return float4( sum.rgb / max( sum.a, 1e-4 ), saturate( sum.a * 2.0 ) );
}

float4 MainPS( float4 position : SV_Position ) : SV_Target
{
    float w = WAt( int2( position.xy ) );
    float2 uv = position.xy / g_Size.xy;
    float4 info = g_Info.SampleLevel( g_Sampler, uv, 0 );
    if ( w > 400.0 || info.a < 0.02 )
        discard;
    float level_share = g_Normal.SampleLevel( g_Sampler, uv, 0 ).a;
    float3 origin = ViewAt( int2( position.xy ) );
    // The puddle again at full size: sharp edges, the fresnel of water inside.
    float puddle = Puddle( origin, w, RoadShare( position.xy, w ) ) * level_share;
    float facing = saturate( -dot( normalize( origin ), g_Up.xyz ) );
    float water_fresnel = WaterFresnel( facing );
    float rough_fresnel = info.b / info.a;
    float fade = level_share * saturate( ( 400.0 - w ) / 200.0 );

    // How far the things around are from the road: also just outside of their outline, so it softens on both sides.
    float4 around = g_Info.SampleLevel( g_Sampler, uv, 4.0 ) + 0.1 * g_Info.SampleLevel( g_Sampler, uv, 6.0 );
    float metres = ( around.r + 0.0003 ) / ( around.g + 0.0003 ); // without a hit around 1 m, no step in between
    float wide = g_Ssr.w * ( 0.02 + 0.045 * metres ) * Focal() / w;
    // Asphalt and water apart, blended at the end: with one picture for both, the edge of a puddle had the strength of water
    // with the wide blur of asphalt, and the sky around dark things made a pale rim.
    float4 rough = puddle < 0.99 ? Blurred( position.xy, clamp( wide, 1.0, 40.0 * g_Size.w ) ) : float4( 0.0, 0.0, 0.0, 0.0 );
    float4 water = puddle > 0.01 ? Blurred( position.xy, clamp( wide * 0.15, 1.0, 40.0 * g_Size.w ) ) : float4( 0.0, 0.0, 0.0, 0.0 );
    float3 reflection = lerp( rough.rgb, water.rgb, puddle );

    // The grain of the asphalt breaks the reflection: the pixel against its surroundings.
    const float3 luminance = float3( 0.299, 0.587, 0.114 );
    float here = dot( g_Full.Load( int3( int2( position.xy ), 0 ) ).rgb, luminance );
    float mean = dot( g_Frame.SampleLevel( g_Sampler, uv, 3.0 ).rgb, luminance );
    float gloss = g_Up.w * fade;
    float rough_strength = gloss * rough_fresnel * rough.a * clamp( ( here + 0.03 ) / ( mean + 0.03 ), 0.5, 1.4 );
    float water_strength = gloss * water_fresnel * water.a;
    float strength = lerp( rough_strength, water_strength, puddle );

    // Light streaks: only what is brighter than the frame can hold (lamps count double in TracePS), drawn out up and down
    // the screen, longer towards the camera. Short in puddles, they are a mirror. By day weaker and only from what counts
    // double: the daylight on the road outshines them, and white walls and clouds fill the frame without being lamps.
    float3 streak = float3( 0.0, 0.0, 0.0 );
    if ( g_CamFwd.w > 0.0 )
    {
        float step = 9.0 * g_Size.w * g_CamFwd.w;
        float limit = lerp( 1.0, 0.85, g_Debug.z );
        float total = 0.0;
        // One smooth slope through the lamp itself down to nothing at both ends, the lookups closer than the texels: six on each
        // side without the middle left a gap at the lamp, a step below it, cut ends and small lamps as rows of dots.
        const float GAP = 0.42;
        float level = log2( max( step * GAP * 0.8, 1.0 ) ); // the gap is 0.6 texels
        [unroll] for ( int k = -16; k <= 16; ++k )
        {
            float at = k * GAP;
            float ends = k / 17.0;
            float weight = exp( k > 0 ? -0.4 * at : 0.667 * at );
            float4 there = g_Reflection.SampleLevel( g_Sampler, ( position.xy + float2( 0.0, at * step ) ) / g_Size.xy, level );
            streak += weight * ( 1.0 - ends * ends ) * Excess( there, limit );
            total += 0.8 * weight; // as bright as before
        }
        streak *= lerp( 0.9, 2.5, g_Debug.z ) * g_CamFwd.w * g_Up.w * fade * ( 1.0 - 0.7 * puddle ) / total;
    }

    if ( g_Debug.x > 4.5 )
        return float4( lerp( float3( 0.25, 0.25, 0.25 ), float3( 0.0, 0.6, 1.0 ), puddle ), 1.0 );
    if ( g_Debug.x > 3.5 )
        return float4( lerp( float3( 0.1, 0.3, 1.0 ), float3( 0.1, 1.0, 0.1 ), saturate( info.g / info.a ) ) * ( 0.3 + 0.7 * strength ), 1.0 );
    if ( g_Debug.x > 2.5 )
        return float4( reflection, 1.0 );
    // Light on top of the road: the head lights on it keep their full strength, dark things take nothing away. Water in a
    // puddle covers the road below it a little, more where it mirrors much. Not more: at night the head lights are nearly
    // all the light on the road: 0.15 + 0.6 stood out too much, 0.03 + 0.2 was nearly invisible (tests 2026-12-20).
    float cover = puddle * ( 0.07 + 0.35 * saturate( water_strength ) );
    float3 light = lerp( rough.rgb * saturate( rough_strength ), water.rgb * saturate( water_strength ), puddle );
    return float4( light + streak, cover );
}
)hlsl";
}
