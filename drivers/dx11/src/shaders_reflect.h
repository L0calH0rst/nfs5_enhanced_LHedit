#pragma once

// HLSL sources, compiled at start up (Driver::CreateShaders). Water reflections and the sky edge fill.

namespace dx11z::shaders
{
    // Lays the reflection target over the water pixels (stencil test outside), with tint and strength.
    inline constexpr char REFLECT[] = R"hlsl(
cbuffer ReflectConstants : register( b0 )
{
    float4 g_Tint; // rgb tint, a strength
    float4 g_Plane; // water plane in view space, n.xyz, d
    float4 g_Viewport; // fx, fy, cx, cy of the game
    float4 g_Sky; // x: sky copy valid, y: time in seconds, z: wave amplitude, w: blur radius (pixels at 1080 lines)
    row_major float4x4 g_ViewOfClip;
    row_major float4x4 g_ClipOfView;
    float4 g_Fresnel; // x: share of the reflection looking straight down (1 = no Fresnel), y: weight target bound, z/w: water far fade start/end (w)
    float4 g_Edge; // x: edge fade radius (pixels at 1080 lines, 0 = off), y: 'ReflectionDebug' 3 or 4, z: frame, depth and stencil copies bound, w: strength looking along the water
    float4 g_Size; // xy: render size (the reflection target may be smaller), z: depth scale n of z = 1 - n / w
    float4 g_Light; // mirrored lights (9.14a): x boost, y streak step (pixels at 1080 lines, 0 = none), z: light target bound
    float4 g_WaveU; // waves fixed on the water (9.14b): xyz a world axis on the water in view space, w the camera along it (mod 32 m)
    float4 g_WaveV; // the second world axis on the water, w the camera along it (mod 32 m)
    float4 g_Sun; // xyz sun direction in view space, w glint strength (0 = off)
    float4 g_Wave; // x waves fixed on the water, y slope, z largest shift of the lookup (pixels at 1080 lines), w tile size (m)
    float4 g_WaveK0; // wave vectors 1 and 2 in whole cycles per tile (main direction and spread from the CPU)
    float4 g_WaveK1; // wave vectors 3 and 4
    float4 g_WaveWind; // xy main direction on the water (the chop drifts with it), z relief height of the waves (m, 0 = flat)
    // Any view ('[Water] ReflectionAnyAngle'): view -> world, one row per world axis.
    float4 g_PanoX; // w: 1 = the sky by direction is bound
    float4 g_PanoY; // w: light and shade of the waves on the water ('ReflectionWaveShade')
    float4 g_PanoZ; // w: 1 = the mirrored scene has faded where it ends, 2 = and the scenery of the track lies below it
    float4 g_PanoGrade; // rgb night and storm factor of the sky
#ifdef SEA_WAVES
    // '[Water] SeaWaves' (driver_seawaves.cpp): turn and size of the readings of the waves, whole numbers per tile.
    float4 g_Sea0; // xy swell, zw swell once more
    float4 g_Sea1; // xy ripples, zw small ripples
    float4 g_Sea2; // x blur, w height of the reflection target
    float4 g_Sea3; // x slope of the swell, y of the ripples, z share of smooth water, w how much darker the water is from above
    float4 g_Sea4; // cells of the grid of the ripples per tile: xy ripples, zw small ripples (across, half of the rows)
    float4 g_Sea5; // rgb colour of the sun
#endif
};

Texture2D g_Reflection : register( t0 );
Texture2D g_SkyFrame : register( t1 ); // the sky alone, drawn again from the sky phase
SamplerState g_SkySampler : register( s1 );
Texture2D<float> g_Weight : register( t2 ); // 1 water, 1 - alpha on the shore
// Stencil of the frame: bit 1 water, bit 2 solid draw of the render queue; 0 = only the sky drawn there.
// The frame before the composite and its depth (d = n / w, n in g_Size.z).
// Stencil and depth are sample 0 of the depth buffer, single sampled by REFLECT_PACK.
Texture2D g_Frame : register( t4 );
Texture2D<uint> g_Stencil : register( t3 );
Texture2D<float> g_Depth : register( t5 );
Texture2D g_Lights : register( t6 ); // mirrored additive lights (9.14a), the size of the reflection target
Texture2D g_SkyPano : register( t7 ); // the sky by direction (Driver::CarSkyBuildPanorama): u around, v height -0.35 ... 1
SamplerState g_PanoSampler : register( s2 );
#ifdef SEA_WAVES
Texture2D g_SeaWaves : register( t8 ); // swell with mips: xy slope, z square of the slope
Texture2D g_SeaNoise : register( t9 ); // ripples, the same
SamplerState g_SeaSampler : register( s3 );
SamplerState g_MipSampler : register( s4 );
#endif
uint StencilAt( int2 p ) { return g_Stencil.Load( int3( p, 0 ) ); }
float DepthAt( int2 p ) { return g_Depth.Load( int3( p, 0 ) ); }

// Value noise that repeats every 'cells' cells (x in tiles), smooth.
float TileHash( float2 c, float cells )
{
    c = c - cells * floor( c / cells );
    return frac( sin( dot( c, float2( 127.1, 311.7 ) ) ) * 43758.5453 );
}
float TileNoise( float2 x, float cells )
{
    float2 g = x * cells;
    float2 i = floor( g );
    float2 f = g - i;
    f = f * f * ( 3.0 - 2.0 * f );
    return lerp( lerp( TileHash( i, cells ), TileHash( i + float2( 1.0, 0.0 ), cells ), f.x ),
        lerp( TileHash( i + float2( 0.0, 1.0 ), cells ), TileHash( i + float2( 1.0, 1.0 ), cells ), f.x ), f.y );
}
// Slope of the noise (per tile) by central differences.
float2 TileNoiseSlope( float2 x, float cells )
{
    float h = 0.25 / cells;
    return float2( TileNoise( x + float2( h, 0.0 ), cells ) - TileNoise( x - float2( h, 0.0 ), cells ),
        TileNoise( x + float2( 0.0, h ), cells ) - TileNoise( x - float2( 0.0, h ), cells ) ) / ( 2.0 * h );
}

// Slope of the water on a square tile (everything repeats per tile, so the CPU wraps the camera position without a jump).
// Four long waves (wavelengths tile / 9.2, / 13.9, / 26.4, / 49; '[Water] ReflectionWaveSize' 3: tile 96 m, 10.5 ... 2 m, deep
// water speed) and an irregular chop of two drifting noise layers (cells of 4 and 2 m), all scaled by slowly drifting
// patches of calm and rough water (long waves and chop each their own), so it does not look even. Anything smaller than two pixels fades out (no flicker far away).
float2 WaveSlope( float2 x, float t, float footprint, float tile )
{
    // Wave vectors about one main direction, like the wave areas of GTA V (the CPU rounds them to whole cycles per tile).
    const float2 cycles[4] = { g_WaveK0.xy, g_WaveK0.zw, g_WaveK1.xy, g_WaveK1.zw };
    const float share[4] = { 0.25, 0.2, 0.12, 0.08 };
    float2 slope = float2( 0.0, 0.0 );
    [unroll] for ( int i = 0; i < 4; ++i )
    {
        float2 k = cycles[i] * ( 6.2831853 / tile );
        float kl = length( k );
        float fade = saturate( 6.2831853 / ( kl * footprint * 2.0 ) - 1.0 );
        slope += k / kl * share[i] * fade * cos( dot( k, x ) - sqrt( 9.81 * kl ) * t );
    }
    float2 u = x / tile;
    // Patches for the long waves: two coarse layers (cells of 32 and 14 m at size 3), drifting slowly; nearly calm down to
    // a tenth, rough up to twice.
    float patch = TileNoise( u + float2( 0.0011, 0.0007 ) * t, 3.0 ) * 0.6 + TileNoise( u - float2( 0.0005, 0.0013 ) * t, 7.0 ) * 0.4;
    slope *= lerp( 0.1, 2.0, smoothstep( 0.3, 0.7, patch ) );
    // Chop: noise height of about a quarter of its cell, so its slope is about 0.4.
    const float chop_cells[2] = { 24.0, 48.0 };
    // The chop drifts with the wind (main direction), the second layer a little faster and to the side.
    float2 wind = g_WaveWind.xy;
    float2 side = float2( -wind.y, wind.x );
    const float2 chop_drift[2] = { wind * 0.0035 + side * 0.0008, wind * 0.0050 - side * 0.0012 };
    [unroll] for ( int c = 0; c < 2; ++c )
    {
        float cell = tile / chop_cells[c];
        float fade = saturate( cell / ( footprint * 2.0 ) - 1.0 );
        // Gusts: patches of their own for the chop (cells of 19 and 8 m at size 3), so it does not follow the long waves.
        float gust = TileNoise( u + float2( -0.0019, 0.0009 ) * t, 5.0 ) * 0.5 + TileNoise( u + float2( 0.0008, 0.0021 ) * t, 12.0 ) * 0.5;
        slope += TileNoiseSlope( u + chop_drift[c] * t, chop_cells[c] ) * ( 0.27 / chop_cells[c] ) * fade * lerp( 0.0, 2.2, smoothstep( 0.3, 0.75, gust ) );
    }
    return slope;
}

#ifdef SEA_WAVES
#define SKY_FADE 0.6
// Slope of the swell at a point of the water (world axes of the waves), z: square of the slopes smaller than the pixel. dx, dy: the
// step of the point per pixel.
float3 SeaSwell( float2 x, float2 dx, float2 dy, float2 turn )
{
    float2 uv = float2( dot( turn, x ), turn.x * x.y - turn.y * x.x );
    float2 ux = float2( dot( turn, dx ), turn.x * dx.y - turn.y * dx.x );
    float2 uy = float2( dot( turn, dy ), turn.x * dy.y - turn.y * dy.x );
    float3 s = g_SeaWaves.SampleGrad( g_SeaSampler, uv, ux, uy ).xyz;
    return float3( float2( turn.x * s.x - turn.y * s.y, turn.y * s.x + turn.x * s.y ) / length( turn ), max( s.z - dot( s.xy, s.xy ), 0.0 ) );
}
uint SeaHash( uint x )
{
    x = ( x ^ ( x >> 16 ) ) * 0x45D9F3Bu;
    x = ( x ^ ( x >> 16 ) ) * 0x45D9F3Bu;
    return x ^ ( x >> 16 );
}
// The ripples, the same way: one small picture of noise laid out by chance (stochastic texturing). The water is a grid of
// triangles, each corner shows the picture from a place of its own and moves it its own way, and the three corners blend. So
// nothing repeats and the net of crests changes its shape. The blend is divided by the root of the squared weights: without it
// the ripples would be weaker in the middle of the triangles and the grid would show.
float3 SeaRipples( float2 x, float2 dx, float2 dy, float2 turn, float2 cells, float t, uint seed )
{
    float2 uv = float2( dot( turn, x ), turn.x * x.y - turn.y * x.x );
    float2 ux = float2( dot( turn, dx ), turn.x * dx.y - turn.y * dx.x );
    float2 uy = float2( dot( turn, dy ), turn.x * dy.y - turn.y * dy.x );
    float2 at = float2( cells.x * x.x - cells.y * x.y, 2.0 * cells.y * x.y );
    float2 base = floor( at );
    float2 f = at - base;
    float rest = 1.0 - f.x - f.y;
    float upper = rest > 0.0 ? 0.0 : 1.0;
    float3 share = rest > 0.0 ? float3( rest, f.x, f.y ) : float3( -rest, 1.0 - f.y, 1.0 - f.x );
    const float2 corner[3] = { float2( upper, upper ), float2( 1.0, 0.0 ), float2( 0.0, 1.0 ) };
    share = max( share * share * share - 0.004, 0.0 );
    share /= sqrt( dot( share, share ) );
    float3 sum = float3( 0.0, 0.0, 0.0 );
    [unroll] for ( int i = 0; i < 3; ++i )
    {
        [branch] if ( share[i] > 0.0 )
        {
        // The number of the corner, the same after the wrap of the tile.
        float2 c = base + corner[i];
        float wrap = floor( c.y / ( 2.0 * cells.y ) );
        c += wrap * float2( cells.y, -2.0 * cells.y );
        c.x -= cells.x * floor( c.x / cells.x );
        uint h = SeaHash( uint( c.x + 0.5 ) * 7919u + uint( c.y + 0.5 ) * 104729u + seed );
        float4 chance = float4( h & 255u, ( h >> 8 ) & 255u, ( h >> 16 ) & 255u, h >> 24 ) / 255.0;
        float3 s = g_SeaNoise.SampleGrad( g_SeaSampler, uv + chance.xy * 7.13 - frac( ( float2( 0.028, 0.0 ) + ( chance.zw - 0.5 ) * 0.05 ) * t ), ux, uy ).xyz;
        sum.xy += s.xy * share[i];
        sum.z += max( s.z - dot( s.xy, s.xy ), 0.0 ) * share[i] * share[i];
        }
    }
    return float3( float2( turn.x * sum.x - turn.y * sum.y, turn.y * sum.x + turn.x * sum.y ) / length( turn ), sum.z );
}
// Where the ray of a pixel meets the water (world axes of the waves).
float2 WaterPoint( float2 p, float2 size )
{
    float2 game = p * ( 2.0 * g_Viewport.zw ) / size;
    float3 ray = mul( float4( ( game.x - g_Viewport.z ) / g_Viewport.x, ( game.y - g_Viewport.w ) / g_Viewport.y, 1.0, 0.0 ), g_ViewOfClip ).xyz;
    float s = g_Plane.w / max( -dot( ray, g_Plane.xyz ), 1e-4 );
    return float2( g_WaveU.w, g_WaveV.w ) + s * float2( dot( ray, g_WaveU.xyz ), dot( ray, g_WaveV.xyz ) );
}
#else
#define SKY_FADE 0.25
#endif

// The sky in a direction of the view space, wherever the camera looks.
float3 SkyByDirection( float3 ray, float blur )
{
    float3 d = normalize( float3( dot( g_PanoX.xyz, ray ), dot( g_PanoY.xyz, ray ), dot( g_PanoZ.xyz, ray ) ) );
    float2 uv = float2( atan2( d.x, d.z + 1e-6 ) / 6.2831853 + 0.5, 1.0 - saturate( ( d.y + 0.35 ) / 1.35 ) );
    return g_SkyPano.SampleLevel( g_PanoSampler, uv, blur ).rgb * g_PanoGrade.rgb;
}

// The sky is far away: its reflection only depends on the direction. The view ray of the pixel, mirrored at the
// water plane, projected back onto the screen; above the top edge the top row of the sky copy is used.
float3 ReflectedSky( float2 pixel, float2 size, float3 bent, float blur, out float found, out float sky_v )
{
    found = 0.0;
    sky_v = -1.0;
    float2 game = pixel * ( 2.0 * g_Viewport.zw ) / size;
    float3 ray = mul( float4( ( game.x - g_Viewport.z ) / g_Viewport.x, ( game.y - g_Viewport.w ) / g_Viewport.y, 1.0, 0.0 ), g_ViewOfClip ).xyz;
    float facing = dot( ray, g_Plane.xyz );
    if ( facing >= 0.0 )
        return float3( 0.0, 0.0, 0.0 );
    float3 mirrored = ray - 2.0 * facing * g_Plane.xyz;
#ifdef SEA_WAVES
    mirrored = bent; // the frame and the panorama show the same direction
#endif
    float3 c = mul( float4( mirrored, 0.0 ), g_ClipOfView ).xyz;
    float2 uv;
    if ( c.z > 1e-4 )
        uv = float2( c.x / c.z * g_Viewport.x + g_Viewport.z, c.y / c.z * g_Viewport.y + g_Viewport.w ) / ( 2.0 * g_Viewport.zw );
    else
        uv = float2( 0.5, -1.0 ); // straight up or behind: the top of the sky
    // Across for the band above the top edge by the angle of the direction, the same as uv.x in the middle;
    // c.x / c.z jumps where the ray turns past the side of the camera (a line moving over the water).
    float band_x = 0.5 + atan2( c.x, c.z ) * g_Viewport.x / ( 2.0 * g_Viewport.z );
    found = 1.0;
    sky_v = uv.y;
    // Any view: outside of the frame the sky by its direction, towards the edges of the frame the picture of it fades into that.
    float inside = 1.0;
    float3 around = float3( 0.0, 0.0, 0.0 );
    if ( g_PanoX.w > 0.5 )
    {
        inside = c.z > 1e-4 ? smoothstep( 0.0, SKY_FADE, uv.y ) * smoothstep( 0.0, 0.1, uv.x ) * smoothstep( 0.0, 0.1, 1.0 - uv.x ) : 0.0;
#ifdef SEA_WAVES
        inside *= saturate( 1.0 - blur / 3.0 ); // the picture of the frame has no mips
#endif
        if ( inside < 1.0 )
#ifdef SEA_WAVES
            around = SkyByDirection( bent, blur );
#else
            around = SkyByDirection( mirrored, 0.0 );
#endif
        if ( inside <= 0.0 )
            return around;
    }
    // Above the top edge nothing was drawn: instead of repeating the top row, fade into a blurred band of the
    // upper sky (a few rows down, the very top may be empty).
    float3 near = g_SkyFrame.SampleLevel( g_SkySampler, saturate( uv ), 0 ).rgb;
    // What the frame shows there, if it is far (over 12 times the height of the camera above the water): mirrored
    // it lies close to where the sky lies, like the rock behind a hole of the mirrored scene. Near things (flags
    // on the promenade) would land in the wrong place, there the sky alone.
    // Not needed with the scenery of the track in the mirrored scene.
    if ( g_Edge.z > 0.5 && g_PanoZ.w < 1.5 && uv.y >= 0.0 && uv.y <= 1.0 && uv.x >= 0.0 && uv.x <= 1.0 )
    {
        int2 q = clamp( int2( uv * size ), int2( 0, 0 ), int2( size ) - 1 );
        // Only solid things: where the depth is still cleared it is sky, a flag laid over it without depth stays out.
        float d = DepthAt( q );
        float w = g_Size.z / max( d, 1e-6 );
        float distant = d > 1e-5 ? saturate( ( w / max( g_Plane.w, 0.1 ) - 12.0 ) / 12.0 ) : 0.0;
        // Out towards the edges of the frame, so the switch to the sky alone beyond them leaves no line.
        distant *= saturate( uv.y * 10.0 ) * saturate( ( 1.0 - uv.y ) * 10.0 ) * saturate( uv.x * 10.0 ) * saturate( ( 1.0 - uv.x ) * 10.0 );
        near = lerp( near, g_Frame.Load( int3( q, 0 ) ).rgb, distant );
    }
    if ( g_PanoX.w > 0.5 )
        return lerp( around, near, inside );
    // The band only counts near the top edge (uv.y below 0.2), most of the water mirrors sky further down:
    // its 18 lookups only where they count.
    if ( uv.y >= 0.2 )
        return near;
    float3 band = float3( 0.0, 0.0, 0.0 );
    [unroll] for ( int k = 0; k < 6; ++k )
    {
        [unroll] for ( int j = 0; j < 3; ++j )
            band += g_SkyFrame.SampleLevel( g_SkySampler, saturate( float2( band_x + ( k - 2.5 ) * 0.025, 0.02 + j * 0.04 ) ), 0 ).rgb;
    }
    band /= 18.0;
    return lerp( near, band, saturate( ( 0.2 - uv.y ) / 0.4 ) );
}

float4 MainVS( uint id : SV_VertexID ) : SV_Position
{
    float2 corner = float2( ( id << 1 ) & 2, id & 2 );
    return float4( corner.x * 2.0 - 1.0, 1.0 - corner.y * 2.0, 0.0, 1.0 );
}


// Height of the long waves for the relief ('[Water] ReflectionWaveHeight'): the same four waves as WaveSlope, amplitude of
// each as its share over its wave number, normalised to -1 ... 1; waves shorter than two steps of the march fade out.
// grad: the slope of that normalised height (per metre).
float WaveHeight( float2 x, float t, float step, float tile, out float2 grad )
{
    const float2 cycles[4] = { g_WaveK0.xy, g_WaveK0.zw, g_WaveK1.xy, g_WaveK1.zw };
    const float share[4] = { 0.25, 0.2, 0.12, 0.08 };
    float height = 0.0;
    float total = 0.0;
    grad = float2( 0.0, 0.0 );
    [unroll] for ( int i = 0; i < 4; ++i )
    {
        float2 k = cycles[i] * ( 6.2831853 / tile );
        float kl = length( k );
        float amplitude = share[i] / kl;
        total += amplitude;
        amplitude *= saturate( 6.2831853 / ( kl * step * 2.0 ) - 1.0 );
        float phase = dot( k, x ) - sqrt( 9.81 * kl ) * t;
        height += amplitude * sin( phase );
        grad += amplitude * k * cos( phase );
    }
    grad /= total;
    return height / total;
}

float4 MainPS( float4 position : SV_Position ) : SV_Target
{
    float2 size = g_Size.xy;
    float scale = size.y / 1080.0;

    float2 p = position.xy;

    // Not water, but seen through the water plane (deeper than where the ray meets it): a hole in the water
    // geometry or the end of it under the water, gets the reflection too. The fitted plane is off by some
    // tenths of a metre near and more far away: only from 1 m plus 2 % of the distance under it, fading in
    // over as much again.
    float hole = 0.0;
    uint here = g_Edge.z > 0.5 ? StencilAt( int2( p ) ) : 1u;
    if ( ( here & 1 ) == 0 )
    {
        // Drawn without depth (B21): the depth is of what lies behind it.
        if ( ( here & 4 ) != 0 )
            discard;
        float2 at = p * ( 2.0 * g_Viewport.zw ) / size;
        float3 ray_at = mul( float4( ( at.x - g_Viewport.z ) / g_Viewport.x, ( at.y - g_Viewport.w ) / g_Viewport.y, 1.0, 0.0 ), g_ViewOfClip ).xyz;
        float down_at = -dot( ray_at, g_Plane.xyz );
        float d = DepthAt( int2( p ) );
        if ( down_at <= 1e-5 || d <= 1e-5 )
            discard;
        float w = g_Size.z / max( d, 1e-6 );
        float margin = 1.0 + 0.02 * w;
        hole = saturate( ( ( w - g_Plane.w / down_at ) * down_at - margin ) / margin );
        if ( hole <= 0.0 )
            discard;
        if ( g_Edge.y > 3.5 )
            return float4( 1.0, 0.0, 0.0, hole );
    }

    // The view ray of the pixel and where it meets the water plane (depth w of the water point).
    float t = g_Sky.y;
    float2 game = p * ( 2.0 * g_Viewport.zw ) / size;
    float3 ray_w = mul( float4( ( game.x - g_Viewport.z ) / g_Viewport.x, ( game.y - g_Viewport.w ) / g_Viewport.y, 1.0, 0.0 ), g_ViewOfClip ).xyz;
    float3 ray = normalize( ray_w );
    float down = -dot( ray_w, g_Plane.xyz );
    float water_w = down > 1e-5 ? g_Plane.w / down : 1e9;
    float3 normal = g_Plane.xyz;
    // Shore weight, averaged over the water pixels around (three rings up to 24 pixels at 1080 lines): the weight jumps where
    // the water geometry meets a shore texture, and that edge stood out in the strength of the reflection and the waves.
    float weight = 1.0;
    if ( g_Fresnel.y > 0.5 )
    {
        weight = g_Weight.Load( int3( position.xy, 0 ) );
        if ( g_Edge.z > 0.5 )
        {
            float sum = weight;
            float count = 1.0;
            [unroll] for ( int ring = 1; ring <= 3; ++ring )
            {
                [unroll] for ( int k = 0; k < 8; ++k )
                {
                    float angle = ( k + ( ring & 1 ) * 0.5 ) * 0.7853982;
                    int2 q = clamp( int2( p + float2( cos( angle ), sin( angle ) ) * ring * 8.0 * scale ), int2( 0, 0 ), int2( size ) - 1 );
                    if ( ( StencilAt( q ) & 1 ) != 0 )
                    {
                        sum += g_Weight.Load( int3( q, 0 ) );
                        count += 1.0;
                    }
                }
            }
            weight = sum / count;
        }
    }
    float2 wave;
    float shade = 0.0; // light and shade of the waves on the water itself
    float3 bent_ray = reflect( ray, g_Plane.xyz );
    float sky_blur = 0.0;
#ifdef SEA_WAVES
    // '[Water] SeaWaves': the slope at the water point bends the normal, the waves smaller than the pixels blur.
    wave = float2( 0.0, 0.0 );
    float rough = 0.0; // slope of the waves too small to see
    float2 pixel_slope = float2( 0.0, 0.0 );
    float smear = 0.0; // half length of the blur of the mirrored scene, upright (pixels)
    {
        float tile = max( g_Wave.w, 1.0 );
        float2 x = WaterPoint( p, size );
        float2 dx = WaterPoint( p + float2( 1.0, 0.0 ), size ) - x;
        float2 dy = WaterPoint( p + float2( 0.0, 1.0 ), size ) - x;
        float2 u = x / tile;
        dx /= tile;
        dy /= tile;
        // The wind does not reach the water everywhere: large smooth areas beside rippled ones, longer along the wind.
        float2 wind = float2( dot( u, g_WaveWind.xy ), dot( u, float2( -g_WaveWind.y, g_WaveWind.x ) ) );
        float2 drift = float2( 0.0007, 0.0004 ) * t;
        float puff = TileNoise( u + drift, 7.0 ) * 0.45 + TileNoise( u.yx - drift * 1.7, 17.0 ) * 0.33 + TileNoise( u + drift.yx * 2.3, 41.0 ) * 0.22;
        puff = lerp( 1.0, smoothstep( 0.3, 0.75, puff ) * 1.6, g_Sea3.z );
        float ripple = g_Sea3.y * puff * weight;
        float swell = g_Sea3.x * lerp( 1.0, 0.6 + 0.4 * puff, g_Sea3.z ) * weight;
        // A little wider than the pixel: calm water has no hard dots.
        float2 fx = dx * 1.25;
        float2 fy = dy * 1.25;
        float3 sea = SeaSwell( u, fx, fy, g_Sea0.xy ) * float3( 0.8, 0.8, 0.64 ) + SeaSwell( u, fx, fy, g_Sea0.zw ) * float3( 0.6, 0.6, 0.36 );
        sea *= float3( swell, swell, swell * swell );
        [branch] if ( ripple > 0.0 )
        {
            float3 net = SeaRipples( u, fx, fy, g_Sea1.xy, g_Sea4.xy, t, 1u ) * float3( 0.8, 0.8, 0.64 );
            // Far away the small ones are smaller than the pixels, only their roughness counts.
            float footprint = max( length( dx ), length( dy ) ) * length( g_Sea1.zw );
            float near = saturate( 2.0 - footprint * 6.0 );
            [branch] if ( near > 0.0 )
                net += SeaRipples( u, fx, fy, g_Sea1.zw, g_Sea4.zw, t * 1.3, 77u ) * float3( 0.6, 0.6, 0.36 ) * float3( near, near, near * near );
            net.z += 0.36 * ( 1.0 - near * near );
            sea += net * float3( ripple, ripple, ripple * ripple );
        }
        float2 slope = sea.xy;
        pixel_slope = slope;
        rough = sqrt( sea.z ); // of the waves smaller than the pixels
        // Along the water one sees the sides of the waves that face the camera: they mirror higher sky than flat water.
        float3 facing = normalize( g_Plane.xyz - slope.x * g_WaveU.xyz - slope.y * g_WaveV.xyz );
        float along = 1.0 - saturate( -dot( ray, g_Plane.xyz ) * 3.0 );
        normal = normalize( facing - ( ray + g_Plane.xyz * -dot( ray, g_Plane.xyz ) ) * rough * 0.8 * along );
        bent_ray = reflect( ray, normal );
        // A ray bent below the water meets the next wave: up again, without a kink.
        float up = dot( bent_ray, g_Plane.xyz );
        float raised = 0.5 * ( up + sqrt( up * up + 0.0016 ) );
        bent_ray = normalize( bent_ray + g_Plane.xyz * ( raised - up ) );
        sky_blur = clamp( log2( max( rough * g_Sea2.x, 0.004 ) * 160.0 ), 0.0, 5.0 );
        // The mirrored scene is near: it shifts by a part of what the sky does, and never far (no torn off patches).
        float3 c = mul( float4( reflect( bent_ray, g_Plane.xyz ), 0.0 ), g_ClipOfView ).xyz;
        if ( c.z > 1e-4 )
        {
            float2 shift = ( ( c.xy / c.z * g_Viewport.xy + g_Viewport.zw ) * size / ( 2.0 * g_Viewport.zw ) - p ) * 0.55;
            float limit = 46.0 * scale;
            wave = shift * limit / sqrt( limit * limit + dot( shift, shift ) );
        }
        // Steeper down the mirror image is nearer: softer there.
        smear = ( 6.0 + 22.0 * smoothstep( 0.05, 0.6, -dot( ray, g_Plane.xyz ) ) + min( rough * 700.0, 45.0 ) ) * g_Sea2.x * scale;
    }
#else
    if ( g_Wave.x > 0.5 && down > 1e-5 )
    {
        // Waves fixed on the water ('[Water] ReflectionWorldWaves', 9.14b): the slope at the world point bends the normal; the
        // bent reflection, mirrored back at the flat plane, is the camera ray whose pixel of the mirrored scene shows there.
        float tile = max( g_Wave.w, 1.0 );
        float len = length( ray_w );
        float2 world_at = float2( g_WaveU.w, g_WaveV.w );                              // world point of the ray at s = 0
        float2 world_dir = float2( dot( ray_w, g_WaveU.xyz ), dot( ray_w, g_WaveV.xyz ) ); // its change per s
        // Patches of calm and rough long waves at the flat water point (they change over 50 m, one lookup is enough).
        float2 u_flat = ( world_at + world_dir * water_w ) / tile;
        float patch = TileNoise( u_flat + float2( 0.0011, 0.0007 ) * t, 3.0 ) * 0.6 + TileNoise( u_flat - float2( 0.0005, 0.0013 ) * t, 7.0 ) * 0.4;
        float patch_factor = lerp( 0.1, 2.0, smoothstep( 0.3, 0.7, patch ) );
        // Relief ('[Water] ReflectionWaveHeight', 9.14b): the view ray marched over the wave heights (half the height x the
        // patches, so at most the height above and below the plane); the first crest it meets is what the pixel shows. Crests
        // hide the troughs behind them, far waves crowd together: the flat water seems to rise. Calm at the shore.
        float relief = g_WaveWind.z * weight;
        float s_hit = water_w;
        float lift = 0.0; // height of the hit point above the plane (m)
        float2 relief_grad = float2( 0.0, 0.0 );
        if ( relief > 0.01 )
        {
            float scale_h = 0.5 * relief * patch_factor;
            float s0 = max( ( g_Plane.w - relief ) / down, 0.02 * water_w );
            float s1 = ( g_Plane.w + relief ) / down;
            float step = ( s1 - s0 ) * len / 12.0;
            float2 grad;
            float prev_s = s0;
            float prev_diff = ( g_Plane.w - down * s0 ) - scale_h * WaveHeight( world_at + world_dir * s0, t, step, tile, grad );
            s_hit = s1;
            [loop] for ( int i = 1; i <= 12; ++i )
            {
                float s = s0 + ( s1 - s0 ) * ( i / 12.0 );
                float diff = ( g_Plane.w - down * s ) - scale_h * WaveHeight( world_at + world_dir * s, t, step, tile, grad );
                if ( diff <= 0.0 )
                {
                    s_hit = prev_s + ( s - prev_s ) * prev_diff / max( prev_diff - diff, 1e-5 );
                    break;
                }
                prev_s = s;
                prev_diff = diff;
            }
            lift = g_Plane.w - down * s_hit;
            WaveHeight( world_at + world_dir * s_hit, t, step, tile, grad );
            // Only a third of the tilt of the relief goes into the reflection: at full tilt (about 25 degrees at 1.5 m) the
            // lookup moved up to 100 pixels and the water turned into abstract smears; the crests still hide the troughs.
            relief_grad = grad * scale_h * 0.35;
            water_w = s_hit;
        }
        float3 at = ray_w * s_hit;
        float2 world = world_at + world_dir * s_hit;
        // Metres per pixel, stretched along the view at a flat angle; only by the square root (fully stretched, all waves
        // faded out when looking flat over wide water).
        float footprint = s_hit * 2.0 * g_Viewport.w / ( abs( g_Viewport.y ) * size.y ) / max( sqrt( saturate( -dot( ray, g_Plane.xyz ) ) ), 0.2 );
        // Towards the shore the waves calm down with the shore weight: the reflection there is weaker anyway, without this
        // the edge of the water geometry stood out against the moving water next to it.
        float2 slope = WaveSlope( world, t, footprint, tile ) * g_Wave.y * weight + relief_grad;
        normal = normalize( g_Plane.xyz - slope.x * g_WaveU.xyz - slope.y * g_WaveV.xyz );
        // Looking down, the reflection is weak and the sky above has one colour: the waves would be gone. Water shows them by
        // its own light then, the side towards the wind bright, the one behind the crest dark.
        float from_above = smoothstep( 0.1, 0.5, -dot( ray, g_Plane.xyz ) ) * g_PanoY.w;
        [branch] if ( from_above > 0.0 )
        {
            float tilt = dot( slope, g_WaveWind.xy ) * 10.0;
            shade = tilt / sqrt( 1.0 + tilt * tilt ) * from_above;
        }
        float3 bent = reflect( reflect( ray, normal ), g_Plane.xyz );
        // Flat: only the direction counts (mirrored scene far away). Relief: the reflection leaves the crest at its height,
        // so the mirror image lies 2 x lift lower; for the distance of the mirrored things take twice that of the water point.
        float3 c = relief > 0.01 ? mul( float4( at - 2.0 * lift * g_Plane.xyz + bent * ( 2.0 * s_hit * len ), 1.0 ), g_ClipOfView ).xyz
                                 : mul( float4( bent, 0.0 ), g_ClipOfView ).xyz;
        wave = float2( 0.0, 0.0 );
        if ( c.z > 1e-4 )
        {
            float2 game_bent = c.xy / c.z * g_Viewport.xy + g_Viewport.zw;
            float limit = g_Wave.z * scale * ( relief > 0.01 ? 1.5 : 1.0 );
            wave = clamp( game_bent * size / ( 2.0 * g_Viewport.zw ) - p, -limit, limit );
        }
    }
    else
    {
        // Small waves on the screen: the lookup swings a little sideways and up and down, slowly moving.
        wave = float2( sin( p.y * 0.09 / scale + t * 0.8 ) + 0.5 * sin( p.y * 0.23 / scale + p.x * 0.01 / scale - t * 1.1 ),
            0.6 * sin( p.x * 0.05 / scale + p.y * 0.04 / scale + t * 0.6 ) ) * g_Sky.z * scale;
    }
#endif
    float2 uv = ( p + wave ) / size;

    // Soft blur, five taps (the colour is premultiplied by the coverage, so it averages right).
#ifdef SEA_WAVES
    // The blur of the waves: longer upright than across, as on real water, from the mips of the mirrored scene.
    float4 colour = float4( 0.0, 0.0, 0.0, 0.0 );
    {
        const float share[7] = { 0.06, 0.12, 0.2, 0.24, 0.2, 0.12, 0.06 };
        float lod = max( log2( max( smear / 3.0, 1.0 ) * g_Sea2.w / size.y ), 0.0 );
        float total = 0.0;
        [unroll] for ( int k = 0; k < 7; ++k )
        {
            // Beyond the waterline there is nothing to mirror (the object itself stands there): such a sample does not count, so
            // the mirror image reaches up to the object, and all its other edges stay soft.
            float step_y = ( k - 3 ) * smear / 3.0;
            float count = share[k];
            if ( g_Edge.z > 0.5 && step_y < 0.0 )
            {
                int2 at = clamp( int2( p + float2( 0.0, step_y + min( wave.y, 0.0 ) ) ), int2( 0, 0 ), int2( size ) - 1 );
                count *= ( StencilAt( at ) & 1u ) != 0u ? 1.0 : 0.02;
            }
            colour += g_Reflection.SampleLevel( g_MipSampler, uv + float2( 0.0, step_y / size.y ), lod ) * count;
            total += count;
        }
        colour /= total;
        // From above water shows its own colour and only a hint of what stands around it.
        colour *= lerp( 1.0, 0.4, smoothstep( 0.25, 0.9, -dot( ray, g_Plane.xyz ) ) );
    }
#else
    float2 r = g_Sky.w * scale / size;
    float4 colour = g_Reflection.SampleLevel( g_SkySampler, uv, 0 ) * 0.4 +
        ( g_Reflection.SampleLevel( g_SkySampler, uv + float2( r.x, 0.0 ), 0 ) + g_Reflection.SampleLevel( g_SkySampler, uv - float2( r.x, 0.0 ), 0 ) +
          g_Reflection.SampleLevel( g_SkySampler, uv + float2( 0.0, r.y ), 0 ) + g_Reflection.SampleLevel( g_SkySampler, uv - float2( 0.0, r.y ), 0 ) ) * 0.15;
#endif
#ifndef SEA_WAVES
    // At the waterline the waves and the blur leave a gap of a few pixels between the object and its mirror
    // image: the mirror image reaches up to it (looked up below, where the mirrored object continues).
    if ( colour.a < 0.999 )
    {
        [unroll] for ( int k = 1; k <= 3; ++k )
        {
            float4 below = g_Reflection.SampleLevel( g_SkySampler, uv + float2( 0.0, k * 1.5 * scale / size.y ), 0 );
            colour += below * ( 1.0 - saturate( colour.a ) );
        }
    }
#endif
    // Blended draws were laid over black, so the colour carries their coverage.
    float3 rgb = colour.a > 0.001 ? colour.rgb / colour.a : float3( 0.0, 0.0, 0.0 );
    float scene_cover = saturate( colour.a ); // the mirrored scene in front of the sky: no sun glint there
    // Not covered by the mirrored scene (it was never drawn): the reflected sky fills the rest.
    bool sky_filled = false;
    if ( g_Sky.x > 0.5 )
    {
        float found;
        float sky_v;
        float3 sky = ReflectedSky( p + wave, size, bent_ray, sky_blur, found, sky_v );
        if ( found > 0.5 )
        {
            // The game draws only what is in the frame: the mirrored scene ends at the mirror image of the top
            // edge (a line moving over the water). It fades into the sky before it gets there.
            // Any view: it has faded already, by the place of the original in the frame (MirrorVS); by the direction, looking
            // down, everything was gone, the rock in the middle of the frame as well.
            float a = saturate( colour.a ) * ( g_PanoZ.w > 0.5 ? 1.0 : saturate( sky_v / 0.12 ) );
            rgb = saturate( rgb ) * a + sky * ( 1.0 - a );
            sky_filled = a < 0.999;
            colour.a = 1.0;
        }
    }
    // '[Water] ReflectionDebug' (strength sent negative): water mask without reflection in magenta,
    // filled with the reflected sky in cyan.
    if ( g_Tint.a < 0.0 && sky_filled )
        return float4( 0.0, 1.0, 1.0, 1.0 );
    if ( g_Tint.a < 0.0 )
        return colour.a > 0.001 ? float4( saturate( rgb ), 1.0 ) : float4( 1.0, 0.0, 1.0, 1.0 );
    // Fresnel: water looked at from above mirrors little, at a flat angle a lot. Also hides that the sky
    // straight above (mirrored when looking steeply down) was never drawn.
    float steep = saturate( -dot( ray, normal ) ); // with the bent normal of the waves (9.14b)
#ifdef SEA_WAVES
    // The sides of the waves turned away from the camera mirror the bright low sky, the ones towards it show the dark water.
    float level = saturate( -dot( ray, g_Plane.xyz ) );
    steep = saturate( level + ( steep - level ) * 2.0 ); // twice, as the contrast of a picture is less than that of the real light
    float fresnel = lerp( g_Fresnel.x * 0.35, 1.0, pow( 1.0 - steep, 3.0 ) );
#else
    float fresnel = lerp( g_Fresnel.x, 1.0, pow( 1.0 - steep, 3.0 ) );
#endif
    // Same far fade as the water itself: the depth w of the water point is where the ray meets the plane.
    if ( g_Fresnel.w > g_Fresnel.z && g_Fresnel.w > 0.0 )
        fresnel *= saturate( ( g_Fresnel.w - water_w ) / ( g_Fresnel.w - g_Fresnel.z ) );
    float3 mirrored = saturate( rgb ) * g_Tint.rgb;
    float alpha = saturate( colour.a ) * g_Tint.a * fresnel * weight;
    // Looking along the water it mirrors almost everything ('[Water] ReflectionGrazing'): far water takes the
    // colour of the reflected sky, like the far sea of the game next to it.
    alpha = lerp( alpha, saturate( colour.a ) * max( g_Tint.a, g_Edge.w ) * weight, pow( 1.0 - steep, 8.0 ) );
    // Mirrored lights (9.14a, '[Water] ReflectionLights'): their own target, so only lights are boosted and streaked, never a
    // bright wall by day. Six lookups above the pixel draw the streak down the water towards the camera, fading out.
    if ( g_Light.z > 0.5 )
    {
        float3 lights = g_Lights.SampleLevel( g_SkySampler, uv, 0 ).rgb;
        if ( g_Light.y > 0.0 )
        {
            [unroll] for ( int s = 1; s <= 6; ++s )
                lights += g_Lights.SampleLevel( g_SkySampler, uv - float2( 0.0, s * g_Light.y * scale / size.y ), 0 ).rgb * ( 1.0 - s / 7.0 ) * 0.5;
        }
        lights *= g_Light.x * weight;
        // Added to the reflection; the blend over the frame takes the larger coverage, so a light on clear water shows.
        float added = saturate( max( lights.r, max( lights.g, lights.b ) ) );
        float3 total = mirrored * alpha + lights;
        alpha = max( alpha, added );
        mirrored = saturate( total / max( alpha, 1e-4 ) );
    }
    // Sun glint ('[Water] ReflectionSunGlint', 9.14b): sharp highlight where the bent reflection points at the sun, only with
    // the sun above the water and where the mirrored scene does not cover the sky.
    if ( g_Sun.w > 0.0 && dot( g_Sun.xyz, g_Plane.xyz ) > 0.0 )
    {
#ifdef SEA_WAVES
        // The path of the sun: the share of the water in the pixel that is tilted just right to show it. Near these are single
        // sides of waves, far away many small ones make a soft band.
        float3 half_way = normalize( g_Sun.xyz - ray );
        float upright = max( dot( half_way, g_Plane.xyz ), 1e-3 );
        float2 miss = -float2( dot( half_way, g_WaveU.xyz ), dot( half_way, g_WaveV.xyz ) ) / upright - pixel_slope;
        float spread = rough * rough * 0.5 + 0.0012;
        float share_of = exp( -dot( miss, miss ) / ( 2.0 * spread ) ) / ( 6.2831853 * spread );
        float mirror = 0.02 + 0.98 * pow( 1.0 - saturate( dot( half_way, g_Sun.xyz ) ), 5.0 );
        float glint = share_of * mirror * 0.02 / max( -dot( ray, g_Plane.xyz ), 0.05 ) * g_Sun.w;
        glint = ( 1.0 - exp( -glint ) ) * weight * ( 1.0 - scene_cover );
        float3 sun_light = g_Sea5.rgb * glint;
#else
        float glint = pow( saturate( dot( reflect( ray, normal ), g_Sun.xyz ) ), 500.0 ) * g_Sun.w * weight * ( 1.0 - scene_cover );
        float3 sun_light = float3( 1.0, 0.96, 0.88 ) * glint;
#endif
        float3 total = mirrored * alpha + sun_light;
#ifdef SEA_WAVES
        // The light is added: the water below stays as far as the blend allows.
        alpha = max( alpha, saturate( max( total.r, max( total.g, total.b ) ) ) );
#else
        alpha = max( alpha, saturate( glint ) );
#endif
        mirrored = saturate( total / max( alpha, 1e-4 ) );
    }
    // Light and shade of the waves: the water of the frame before the composite, a little brighter or darker.
    if ( shade != 0.0 && g_Edge.z > 0.5 && hole <= 0.0 )
    {
        float3 change = g_Frame.Load( int3( p, 0 ) ).rgb * shade * ( 1.0 - alpha );
        mirrored = saturate( ( mirrored * alpha + change ) / max( alpha, 1e-4 ) );
    }
#ifdef SEA_WAVES
    // Little sky comes back from deep water: seen from above it is darker than the game paints it. Takes light from the frame below.
    if ( hole <= 0.0 )
    {
        float body = 1.0 - g_Sea3.w * weight * smoothstep( 0.0, 0.7, -dot( ray, g_Plane.xyz ) );
        float covered = 1.0 - body * ( 1.0 - alpha );
        mirrored *= alpha / max( covered, 1e-4 );
        alpha = covered;
    }
#endif
    // The hole shows ground, not the water: the water around it (frame before the composite) with the
    // reflection over it as on the water, laid over the hole.
    if ( hole > 0.0 )
    {
        float3 base = float3( 0.0, 0.0, 0.0 );
        float found_water = 0.0;
        [unroll] for ( int ring = 1; ring <= 4; ++ring )
        {
            [unroll] for ( int k = 0; k < 8; ++k )
            {
                float angle = ( k + ( ring & 1 ) * 0.5 ) * 0.7853982;
                int2 q = clamp( int2( p + float2( cos( angle ), sin( angle ) ) * ring * 8.0 * scale ), int2( 0, 0 ), int2( size ) - 1 );
                if ( ( StencilAt( q ) & 1 ) != 0 )
                {
                    base += g_Frame.Load( int3( q, 0 ) ).rgb;
                    found_water += 1.0;
                }
            }
        }
        if ( found_water > 0.0 )
        {
            mirrored = lerp( base / found_water, mirrored, alpha );
            alpha = hole;
        }
        else
        {
            alpha = max( alpha, 0.85 ) * hole;
        }
        return float4( mirrored, alpha );
    }

    // Where the water surface ends against open sky (map end, sea painted into the sky), the water with its
    // reflection fades into what lies behind it, the sky image at this pixel. Share of open sky in a disc
    // around the pixel: half at the edge.
    if ( g_Edge.x > 0.0 )
    {
        float radius = g_Edge.x * scale;
        int2 last = int2( size ) - 1;
        float open = 0.0;
        // Along a spiral: every sample at a height of its own. On rings many met the straight edge at once and left steps of
        // colour over the far water.
        // First the 16 outermost: most of the water has no sky near, the others are left out there.
        [unroll] for ( int far_k = 56; far_k < 72; ++far_k )
        {
            float angle = far_k * 2.3999632;
            int2 q = clamp( int2( p + float2( cos( angle ), sin( angle ) ) * radius * ( ( far_k + 0.5 ) / 72.0 ) ), int2( 0, 0 ), last );
            if ( ( StencilAt( q ) & 3 ) == 0 )
                open += 1.0;
        }
        [branch] if ( open > 0.0 )
        {
            [unroll] for ( int k = 0; k < 56; ++k )
            {
                float angle = k * 2.3999632;
                int2 q = clamp( int2( p + float2( cos( angle ), sin( angle ) ) * radius * ( ( k + 0.5 ) / 72.0 ) ), int2( 0, 0 ), last );
                if ( ( StencilAt( q ) & 3 ) == 0 )
                    open += 1.0;
            }
        }
        float edge = open > 0.0 ? smoothstep( 0.0, 1.0, saturate( open / 72.0 * 2.0 ) ) : 0.0;
        if ( g_Edge.y > 2.5 && g_Edge.y < 3.5 )
            return float4( edge, 0.0, 1.0 - edge, 1.0 );
        if ( edge > 0.0 )
        {
            // The sky image may be smaller than the render size ('[Water] ReflectionSkyScale').
            float3 beyond = g_SkyFrame.SampleLevel( g_SkySampler, p / size, 0 ).rgb;
            // frame * (1 - a) + mirrored * a, then towards the sky by edge: one blend with alpha a + edge - a * edge.
            float total = alpha + edge - alpha * edge;
            mirrored = ( mirrored * alpha * ( 1.0 - edge ) + beyond * edge ) / max( total, 1e-4 );
            alpha = total;
        }
    }
    return float4( mirrored, alpha );
}
)hlsl";

    // The scenery of the track mirrored in the water ('[Water] ReflectionTrack', driver_watertrack.cpp): texture x baked light, night
    // and storm factor, snow and fog as the scene shader. Drawn first, the mirrored draws of the game go over it.
    inline constexpr char WATER_TRACK[] = R"hlsl(
cbuffer WaterTrack : register( b0 )
{
    row_major float4x4 g_ClipOfWorld; // mirrored at the water
    float4 g_Water; // the water plane in the world, above it > 0
    float4 g_Grade; // rgb factor of the world, w far plane (0 = none)
    float4 g_FogColour; // w storm exponent
    float4 g_Fog; // start, end, density, mode (-1 none)
    float4 g_Depth; // x A n, y A - 1 of z = A - A n / w, z desaturation of the snow
    float4 g_Snow; // rgb, w amount
    float4 g_FogTable[64];
};

Texture2D g_Texture : register( t0 );
SamplerState g_Sampler : register( s0 );

struct TrackIn
{
    float3 m_Position : POSITION;
    float2 m_Uv : TEXCOORD0;
    float4 m_Colour : COLOR0;
};

struct TrackOut
{
    float4 m_Position : SV_Position;
    float2 m_Uv : TEXCOORD0;
    float3 m_Colour : COLOR0;
    float m_W : TEXCOORD1;
    float2 m_Clip : SV_ClipDistance0;
};

TrackOut MainVS( TrackIn input )
{
    TrackOut output;
    float4 world = float4( input.m_Position, 1.0 );
    output.m_Position = mul( world, g_ClipOfWorld );
    output.m_Uv = input.m_Uv;
    output.m_Colour = input.m_Colour.rgb;
    output.m_W = output.m_Position.w;
    // Level sheets just above the water are the water itself (Driver::SetWaterTrack).
    output.m_Clip = float2( dot( world, g_Water ) - ( input.m_Colour.a < 0.5 ? 1.0 : 0.0 ), g_Grade.w > 0.0 ? g_Grade.w - output.m_Position.w : 1.0 );
    return output;
}

float4 Light( TrackOut input, float3 colour )
{
    const float3 grey = float3( 0.299, 0.587, 0.114 );
    colour *= input.m_Colour * g_Grade.rgb;
    if ( g_Snow.w > 0.0 )
    {
        colour = lerp( colour, dot( colour, grey ).xxx, g_Depth.z );
        colour = lerp( colour, g_Snow.rgb * saturate( dot( input.m_Colour, grey ) * 1.2 + 0.2 ), g_Snow.w );
    }
    float w = max( input.m_W, 1e-3 );
    float z = 1.0 - ( g_Depth.x / w - g_Depth.y );
    float fog = 1.0;
    if ( g_Fog.w > -0.5 && g_Fog.w < 0.5 )
    {
        uint k = (uint)( saturate( z ) * 255.0 + 0.5 );
        fog = g_FogTable[k >> 2][k & 3u];
    }
    else if ( g_Fog.w > 2.5 )
        fog = ( g_Fog.y - z ) / max( g_Fog.y - g_Fog.x, 1e-6 );
    else if ( g_Fog.w > 1.5 )
        fog = exp( -( g_Fog.z * w ) * ( g_Fog.z * w ) );
    else if ( g_Fog.w > 0.5 )
        fog = exp( -g_Fog.z * w );
    fog = saturate( fog );
    if ( g_FogColour.w > 1.0 )
        fog = pow( fog, g_FogColour.w );
    return float4( lerp( g_FogColour.rgb, saturate( colour ), fog ), 1.0 );
}

float4 MainPS( TrackOut input ) : SV_Target
{
    return Light( input, g_Texture.Sample( g_Sampler, input.m_Uv ).rgb );
}

float4 HolesPS( TrackOut input ) : SV_Target
{
    float4 texel = g_Texture.Sample( g_Sampler, input.m_Uv );
    clip( texel.a - 0.5 );
    return Light( input, texel.rgb );
}
)hlsl";

    // The swell of '[Water] SeaWaves' (driver_seawaves.cpp) on a tile that repeats: xy slope, z its square (for the mips).
    inline constexpr char SEA_WAVES[] = R"hlsl(
cbuffer SeaWaves : register( b0 )
{
    float4 g_Waves[28]; // xy whole cycles per tile, z phase, w slope
};

float4 MainPS( float4 position : SV_Position ) : SV_Target
{
    float2 uv = position.xy / 256.0;
    // Each point of real water runs in a circle: the crests become sharp and the troughs wide. First where the point comes from.
    float2 from = uv;
    [unroll] for ( int i = 0; i < 28; ++i )
    {
        float4 a = g_Waves[i];
        from += a.xy * ( sin( 6.2831853 * ( dot( a.xy, uv ) + a.z ) ) * a.w * 0.055 / dot( a.xy, a.xy ) );
    }
    float2 slope = float2( 0.0, 0.0 );
    [unroll] for ( int k = 0; k < 28; ++k )
    {
        float4 a = g_Waves[k];
        slope -= normalize( a.xy ) * ( sin( 6.2831853 * ( dot( a.xy, from ) + a.z ) ) * a.w );
    }
    return float4( slope, dot( slope, slope ), 1.0 );
}
)hlsl";

    // The ripples of '[Water] SeaWaves', drawn once: noise with sharp crests that branch and break off, and smooth water of all
    // sizes between them. No direction of its own, repeats at the edges. xy slope (mean square 1), z its square.
    inline constexpr char SEA_NOISE[] = R"hlsl(
uint Hash( uint x )
{
    x = ( x ^ ( x >> 16 ) ) * 0x45D9F3Bu;
    x = ( x ^ ( x >> 16 ) ) * 0x45D9F3Bu;
    return x ^ ( x >> 16 );
}
// Smooth noise around 0, 'cells' cells per tile.
float Noise( float2 x, uint cells, uint seed )
{
    x *= cells;
    float2 i = floor( x );
    float2 f = x - i;
    float2 w = f * f * f * ( f * ( f * 6.0 - 15.0 ) + 10.0 );
    float v[4];
    [unroll] for ( uint k = 0; k < 4; ++k )
    {
        uint2 o = uint2( k & 1u, k >> 1 );
        uint2 c = ( uint2( int2( i ) + int2( cells, cells ) * 4 ) + o ) % cells;
        float angle = Hash( c.x + c.y * 512u + seed * 262144u ) * ( 6.2831853 / 4294967296.0 );
        v[k] = dot( float2( cos( angle ), sin( angle ) ), f - float2( o ) );
    }
    return lerp( lerp( v[0], v[1], w.x ), lerp( v[2], v[3], w.x ), w.y );
}
float Height( float2 uv )
{
    const uint cells[5] = { 6, 11, 20, 37, 68 };
    uv += float2( Noise( uv, 5, 91 ), Noise( uv, 5, 92 ) ) * 0.05 + float2( Noise( uv, 13, 93 ), Noise( uv, 13, 94 ) ) * 0.014;
    float height = 0.0;
    float size = 1.0;
    float carry = 1.0;
    [unroll] for ( uint i = 0; i < 5; ++i )
    {
        float n = Noise( uv, cells[i], i + 1 ) * 1.5;
        float crest = 1.0 - sqrt( n * n + 0.002 );
        crest *= crest;
        height += crest * size * carry;
        carry = lerp( 0.45, 1.0, saturate( crest * 1.3 ) ); // the small ones ride on the crests, the troughs stay smooth
        size *= 0.47;
    }
    return height;
}
float4 MainPS( float4 position : SV_Position ) : SV_Target
{
    float2 uv = position.xy / 512.0;
    float e = 0.75 / 512.0;
    float2 slope = float2( Height( uv + float2( e, 0.0 ) ) - Height( uv - float2( e, 0.0 ) ),
        Height( uv + float2( 0.0, e ) ) - Height( uv - float2( 0.0, e ) ) ) / ( 2.0 * e ) / 19.0;
    return float4( slope, dot( slope, slope ), 1.0 );
}
)hlsl";

    // Water reflections (B15): stencil and depth of the frame, sample 0, into two single sampled targets for the
    // composite (REFLECT). Fullscreen triangle of REFLECT's MainVS.
    inline constexpr char REFLECT_PACK[] = R"hlsl(
#ifdef STENCIL_MS
Texture2DMS<uint2> g_Stencil : register( t0 );
Texture2DMS<float> g_Depth : register( t1 );
uint StencilAt( int2 p ) { return g_Stencil.Load( p, 0 ).g; }
float DepthAt( int2 p ) { return g_Depth.Load( p, 0 ); }
#else
Texture2D<uint2> g_Stencil : register( t0 );
Texture2D<float> g_Depth : register( t1 );
uint StencilAt( int2 p ) { return g_Stencil.Load( int3( p, 0 ) ).g; }
float DepthAt( int2 p ) { return g_Depth.Load( int3( p, 0 ) ); }
#endif

struct PackOut
{
    uint m_Stencil : SV_Target0;
    float m_Depth : SV_Target1;
};

PackOut MainPS( float4 position : SV_Position )
{
    PackOut output;
    int2 p = int2( position.xy );
    output.m_Stencil = StencilAt( p );
    // Every reader gets n / w (1 near plane, 0 far away and sky), whatever way the depth buffer runs.
#ifdef REVERSED_Z
    output.m_Depth = DepthAt( p );
#else
    output.m_Depth = 1.0 - DepthAt( p );
#endif
    return output;
}
)hlsl";

    // Sky edge (BUGS.md B32, '[Dx11] SkyEdgeFill'). g_Frame: copy of the frame right after the sky, alpha = share of the clear
    // colour g_Clear left in the pixel. ColumnPS (target: render width x 2): row 0 the sky colour and row of the first fully
    // covered pixel from the top, row 1 the same from the bottom, row -1 without sky in the column. FillPS: the clear colour
    // left in a pixel becomes the edge colour of its column (between two edges a blend of both). Fullscreen triangle of
    // REFLECT's MainVS.
    inline constexpr char SKY_EDGE[] = R"hlsl(
Texture2D g_Frame : register( t0 );
Texture2D<float4> g_Table : register( t1 );

cbuffer SkyEdge : register( b0 )
{
    float4 g_Clear;
    float4 g_Size; // render width, height, smoothing radius, seam outside the band
    float4 g_Seam; // seam inside the band
};

// The clear colour as it is in the frame for column x on one side of the band: the top (upper) or bottom pixel when only
// clear colour is left there (it may be a flat sky plane instead of the clear, or graded by the night settings), else the
// colour of the clear. Per side: the flat plane often covers only the upper part, below the band is the real clear colour
// (B32, 2026-11-19: the top pixel taken for the bottom turned the fill there dark blue).
float3 ClearOf( int x, bool upper )
{
    float4 edge = g_Frame.Load( int3( x, upper ? 0 : (int)g_Size.y - 1, 0 ) );
    return edge.a > 0.98 ? edge.rgb : g_Clear.rgb;
}

float4 ColumnPS( float4 position : SV_Position ) : SV_Target
{
    int x = (int)position.x;
    int height = (int)g_Size.y;
    bool top = position.y < 1.0;
    float3 clear = ClearOf( x, top );
    int y = top ? 0 : height - 1;
    int step = top ? 1 : -1;
    [loop]
    for (int i = 0; i < height; ++i)
    {
        if (g_Frame.Load( int3( x, y, 0 ) ).a < 0.02)
        {
            // Mean of 8 rows from 2 pixels further in: clear of the soft (multisampled) edge and of single bright texels.
            float3 sum = 0.0;
            [unroll]
            for (int k = 2; k < 10; ++k)
            {
                float4 inner = g_Frame.Load( int3( x, clamp( y + step * k, 0, height - 1 ), 0 ) );
                sum += saturate( inner.rgb - clear * inner.a );
            }
            return float4( sum / 8.0, (float)y );
        }
        y += step;
    }
    return float4( 0.0, 0.0, 0.0, -1.0 );
}

// The edge colours of the columns around (g_Size.z columns to each side) averaged, the edge row stays that of the column.
// A column without any sky pixel (the dome left the screen there, e.g. a high camera looking down) takes colour and row of
// the nearest columns with sky to the left and right, blended by distance, so its clear colour is filled too.
float4 SmoothPS( float4 position : SV_Position ) : SV_Target
{
    int2 p = int2( position.xy );
    int width = (int)g_Size.x;
    int radius = (int)g_Size.z;
    float4 own = g_Table.Load( int3( p, 0 ) );
    if (own.w < 0.0)
    {
        float4 left = float4( 0.0, 0.0, 0.0, -1.0 );
        float4 right = left;
        int dl = 0;
        int dr = 0;
        [loop]
        for (int d = 1; d < width && ( left.w < 0.0 || right.w < 0.0 ); ++d)
        {
            if (left.w < 0.0 && p.x - d >= 0)
            {
                left = g_Table.Load( int3( p.x - d, p.y, 0 ) );
                dl = d;
            }
            if (right.w < 0.0 && p.x + d < width)
            {
                right = g_Table.Load( int3( p.x + d, p.y, 0 ) );
                dr = d;
            }
            if (p.x - d < 0 && p.x + d >= width)
                break;
        }
        if (left.w < 0.0)
            return right;
        if (right.w < 0.0)
            return left;
        return lerp( left, right, (float)dl / (float)( dl + dr ) );
    }
    float3 sum = 0.0;
    float count = 0.0;
    [loop]
    for (int k = -radius; k <= radius; ++k)
    {
        float4 other = g_Table.Load( int3( clamp( p.x + k, 0, width - 1 ), p.y, 0 ) );
        if (other.w >= 0.0)
        {
            sum += other.rgb;
            count += 1.0;
        }
    }
    return float4( sum / max( count, 1.0 ), own.w );
}

float4 FillPS( float4 position : SV_Position ) : SV_Target
{
    int2 p = int2( position.xy );
    float4 frame = g_Frame.Load( int3( p, 0 ) );
    float4 upper = g_Table.Load( int3( p.x, 0, 0 ) );
    float4 lower = g_Table.Load( int3( p.x, 1, 0 ) );
    if (upper.w < 0.0)
        discard;
    float y = position.y;
    // Soft seam: g_Size.w pixels to both sides of the nearer edge blend into the edge colour, so the fringe of the
    // sky texture (bright filtered texels at its alpha border) and mixed edge samples leave no line.
    float edge = y < 0.5 * ( upper.w + lower.w ) ? upper.w : lower.w;
    // Positive inside the band (below the upper edge, above the lower one).
    float inside = edge == upper.w ? y - edge : edge - y;
    float seam = inside >= 0.0 ? ( g_Seam.x > 0.0 ? saturate( 1.0 - inside / g_Seam.x ) : 0.0 ) : saturate( 1.0 + inside / g_Size.w );
    seam = seam * seam * ( 3.0 - 2.0 * seam );
    if (frame.a < 1.0 / 512.0 && seam <= 0.0)
        discard;
    float3 fill = y <= upper.w ? upper.rgb : y >= lower.w ? lower.rgb :
        lerp( upper.rgb, lower.rgb, saturate( ( y - upper.w ) / max( lower.w - upper.w, 1.0 ) ) );
    // Base under the sky: a pixel with only clear colour left is its own base, else the clear colour of its side.
    float3 base = frame.a > 0.98 ? frame.rgb : ClearOf( p.x, y < 0.5 * ( upper.w + lower.w ) );
    float3 colour = saturate( frame.rgb + ( fill - base ) * frame.a );
    return float4( lerp( colour, fill, seam ), 1.0 );
}
)hlsl";
}
