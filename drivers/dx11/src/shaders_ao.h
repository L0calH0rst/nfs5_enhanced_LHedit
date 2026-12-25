#pragma once

// HLSL sources, compiled at start up (Driver::CreateShaders). Screen space ambient occlusion.

namespace dx11z::shaders
{
    // Ambient occlusion ('[AmbientOcclusion]'). Horizon based occlusion with a visibility bitmask (Therrien et al. 2023): per slice 32 sectors of the hemisphere
    // around the normal, each sample covers the sectors between its front and its back face (objects get a thickness), cosine
    // weighted. Depth z = 1 - n / w of the game (single sampled copy of PackStencil), view space as REFLECT. Fade over the normalised
    // depth d = z / (F - z (F - 1)) (F = 1000; the driver turns 'FadeDistance' in metres into d). Passes, fullscreen triangle of
    // REFLECT's MainVS: DepthHalfPS / DepthMipPS the pyramid of the linear depth ('DepthMips' 1), MainPS raw occlusion
    // (checkerboard per frame with 'ShadingRate' 1), FilterPS first edge aware regression filter and the accumulation over the
    // frames ('Temporal' 1), ApplyPS second filter and the factor for the frame (multiplicative blend, so MSAA edges stay).
    // 'Method' 1 (GT-VBAO, Salm 2024; GTAO, Jimenez et al. 2016): the sectors are equal shares of the cosine weighted solid
    // angle of the slice (with the |sin| of the slices about the view direction, which 'Method' 0 leaves out: there the road
    // seen at a flat angle came out too dark and faces towards the camera too bright), the back face of a sample lies along
    // its own view ray.
    inline constexpr char AO[] = R"hlsl(
// A car near the camera, for the calm shade at its wheels (CalmWheels).
struct NearCar
{
    row_major float4x4 m_CarOfView; // view of this frame -> car (right, up, forward)
    row_major float4x4 m_PrevClipOfCar; // car -> clip (x, y, w, 1) of the last frame
    float4 m_Size; // half width, height of the ground, half length between the wheel points, w share of the history (0 = no car)
};

cbuffer AoConstants : register( b0 )
{
    row_major float4x4 g_ViewOfClip;
    float4 g_Viewport; // fx, fy, cx, cy of the game
    float4 g_Size; // render width, height, near plane n of z = 1 - n / w, frame number
    float4 g_Params; // x radius ('SampleRadius'), y amount, z fade point on d, w far plane F of the normalised depth d
    float4 g_Quality; // x slices, y samples per side, z shading rate (0 all, 1 checkerboard), w debug (1 = show the raw occlusion)
    float4 g_Filter; // x filter passes (0, 1, 2), y 1 = radius grows with the distance (share of the width), 0 = radius in metres,
                     // z share of the history ('Temporal', 0 = off), w levels of the depth pyramid ('DepthMips', 0 = off)
    float4 g_Method; // x 'Method' (0 standard, 1 exact), y 'Thickness' scale, z 1 = the last frame can be reprojected, w 'AngleBias' (radians)
    float4 g_Apply; // x 'MultiBounce', y 'Fill' (thicker near occluders, 'Method' 1), z fog mode (-1 none, 0 table over z, 1 exp, 2 exp2, 3 linear over z), w fog exponent
    float4 g_Fog; // fog start, end, density (game render states), w 1 = MainPS at half size ('HalfRes'), UpsamplePS back
    row_major float4x4 g_PrevClipOfView; // view of this frame -> clip (x, y, w, 1) of the last frame
    float4 g_PrevViewport; // fx, fy, cx, cy of the last frame
    float4 g_FogTable[64]; // visibility through the fog over z of the game table (index z x 255), four per register
    NearCar g_Cars[3];
};

Texture2D<float> g_Depth : register( t0 ); // r = n / w (PackStencil): 1 at the near plane, 0 = sky
Texture2D<float2> g_Ao : register( t1 ); // x occlusion (1 = open), y normalised depth d, negative where the normal is unsure
Texture2D g_Frame : register( t2 ); // the resolved frame (ApplyPS)
Texture2D<float> g_DepthMips : register( t3 ); // linear depth w, level 0 = half size (MainPS)
Texture2D<float2> g_History : register( t4 ); // FilterPS's result of the last frame (FilterPS)
Texture2D<float> g_DepthSource : register( t5 ); // one level of the pyramid (DepthMipPS)
Texture2D g_TrackLight : register( t6 ); // light of the track ('NewLight'), a = distance along the view (ApplyPS)
Texture2D<float> g_BakedCorners : register( t7 ); // how much darker it is through the baked shade in corners (ApplyPS)

static const float PI = 3.14159265;

// acos by polynomial (Abramowitz & Stegun 4.4.45, error below 1e-4 rad, far under the 1/32 of a sector). The native acos is
// several times slower and runs twice per sample. The argument has to be within -1 ... 1.
float2 FastAcos( float2 x )
{
    float2 a = abs( x );
    float2 r = ( ( -0.0187293 * a + 0.0742610 ) * a - 0.2121144 ) * a + 1.5707288;
    r *= sqrt( 1.0 - a );
    return x >= 0.0 ? r : PI - r;
}

float FastAcos( float x )
{
    return FastAcos( x.xx ).x;
}

float2 GameOf( float2 pixel )
{
    return pixel * ( 2.0 * g_Viewport.zw ) / g_Size.xy;
}

float3 RayAt( float2 pixel )
{
    float2 game = GameOf( pixel );
    return mul( float4( ( game.x - g_Viewport.z ) / g_Viewport.x, ( game.y - g_Viewport.w ) / g_Viewport.y, 1.0, 0.0 ), g_ViewOfClip ).xyz;
}

float DepthW( float r )
{
    return g_Size.z / max( r, 1e-6 );
}

float3 ViewAt( int2 pixel )
{
    float r = g_Depth.Load( int3( clamp( pixel, int2( 0, 0 ), int2( g_Size.xy ) - 1 ), 0 ) );
    return RayAt( pixel + 0.5 ) * DepthW( r );
}

// Normalised depth d = z / (F - z (F - 1)) with z = 1 - r, for the fade and the depth tests of the filters; and back to w.
float NormDepth( float r )
{
    return ( 1.0 - r ) / ( 1.0 + r * ( g_Params.w - 1.0 ) );
}

float WOfNorm( float d )
{
    return DepthW( ( 1.0 - d ) / ( 1.0 + d * ( g_Params.w - 1.0 ) ) );
}

float FadeOf( float d )
{
    float fade = saturate( 1.0 - d * d );
    float x = d / max( g_Params.z, 1e-4 );
    return fade * saturate( exp2( -x * x ) );
}

// Share seen through the fog of the game at r = n / w, z = 1 - r, as the scene shader computes it (vertex table over z, exp / exp2 over w,
// linear over z, storm exponent). 1 without fog or with 'FogFade' 0.
float FogVisibility( float r )
{
    float mode = g_Apply.z;
    if ( mode < -0.5 )
        return 1.0;
    float fog;
    if ( mode < 0.5 )
    {
        uint k = uint( clamp( round( ( 1.0 - r ) * 255.0 ), 0.0, 255.0 ) );
        float4 four = g_FogTable[k >> 2];
        uint part = k & 3u;
        fog = part == 0u ? four.x : ( part == 1u ? four.y : ( part == 2u ? four.z : four.w ) );
    }
    else if ( mode < 1.5 )
        fog = exp( -g_Fog.z * DepthW( r ) );
    else if ( mode < 2.5 )
        fog = exp( -( g_Fog.z * DepthW( r ) ) * ( g_Fog.z * DepthW( r ) ) );
    else
        fog = ( g_Fog.y - ( 1.0 - r ) ) / max( g_Fog.y - g_Fog.x, 1e-6 );
    fog = saturate( fog );
    if ( g_Apply.w > 1.0 )
        fog = pow( fog, g_Apply.w );
    return fog;
}

// Normal from the four neighbours: each of the four corner normals weighted by how little the depth jumps on its two sides.
// 'step' = distance of the neighbours in pixels.
float3 NormalAt( int2 pixel, float3 centre, out float sure, int step )
{
    float3 l = ViewAt( pixel + int2( -step, 0 ) ) - centre;
    float3 r = ViewAt( pixel + int2( step, 0 ) ) - centre;
    float3 t = ViewAt( pixel + int2( 0, -step ) ) - centre;
    float3 b = ViewAt( pixel + int2( 0, step ) ) - centre;
    float scale = max( length( centre ), 1e-3 );
    float4 jump = abs( float4( dot( l, centre ), dot( r, centre ), dot( t, centre ), dot( b, centre ) ) ) / ( scale * scale );
    float4 weight = 1.0 / ( 1e-4 + ( jump.xzyw + jump.zywx ) * ( jump.xzyw + jump.zywx ) * 1e3 );
    sure = saturate( dot( weight, 1.0 ) * 1e-4 );
    float3 n = cross( t, l ) * weight.x * rsqrt( max( dot( cross( t, l ), cross( t, l ) ), 1e-20 ) ) +
               cross( r, t ) * weight.y * rsqrt( max( dot( cross( r, t ), cross( r, t ) ), 1e-20 ) ) +
               cross( b, r ) * weight.z * rsqrt( max( dot( cross( b, r ), cross( b, r ) ), 1e-20 ) ) +
               cross( l, b ) * weight.w * rsqrt( max( dot( cross( l, b ), cross( l, b ) ), 1e-20 ) );
    n *= rsqrt( max( dot( n, n ), 1e-20 ) );
    // Towards the camera, whatever the handedness of the view space.
    return dot( n, -centre ) < 0.0 ? -n : n;
}

// Depth pyramid ('DepthMips' 1, after XeGTAO): w of 2 x 2 pixels, the nearest of them and those within 5 % behind it averaged
// (a thin object in front stays, the background behind its edge does not pull it back).
float Reduce( float4 w )
{
    float nearest = min( min( w.x, w.y ), min( w.z, w.w ) );
    float4 weight = saturate( 1.0 - ( w - nearest ) / ( nearest * 0.05 + 1e-3 ) );
    return dot( weight, w ) / max( dot( weight, 1.0 ), 1e-6 );
}

float DepthHalfPS( float4 position : SV_Position ) : SV_Target
{
    int2 q = int2( position.xy ) * 2;
    int2 last = int2( g_Size.xy ) - 1;
    float4 r = float4( g_Depth.Load( int3( min( q, last ), 0 ) ), g_Depth.Load( int3( min( q + int2( 1, 0 ), last ), 0 ) ),
                       g_Depth.Load( int3( min( q + int2( 0, 1 ), last ), 0 ) ), g_Depth.Load( int3( min( q + int2( 1, 1 ), last ), 0 ) ) );
    return Reduce( g_Size.z / max( r, 1e-6 ) );
}

float DepthMipPS( float4 position : SV_Position ) : SV_Target
{
    int2 q = int2( position.xy ) * 2;
    return Reduce( float4( g_DepthSource.Load( int3( q, 0 ) ), g_DepthSource.Load( int3( q + int2( 1, 0 ), 0 ) ),
                           g_DepthSource.Load( int3( q + int2( 0, 1 ), 0 ) ), g_DepthSource.Load( int3( q + int2( 1, 1 ), 0 ) ) ) );
}

// GTAO slice integral of cos(t - g) |sin t| from 0 to t (t signed from the view direction, g the angle of the projected
// normal): rises monotonically over the hemisphere g - pi/2 ... g + pi/2, from there to there it is cos g + g sin g.
float2 SliceCdf( float2 t, float g )
{
    return sign( t ) * 0.25 * ( cos( g ) - cos( 2.0 * t - g ) + 2.0 * t * sin( g ) );
}

float2 MainPS( float4 position : SV_Position ) : SV_Target
{
    // 'HalfRes' (g_Fog.w 1): the target is half as wide and high, each of its pixels computes the full size pixel 2x, 2y (a
    // quarter of the pixels). Radius, samples and normals stay in full size pixels, so the look keeps its scale; UpsamplePS
    // brings it back. The jitter follows the half size pixel, so the 4 x 4 pattern keeps all 16 values.
    int2 cell = int2( position.xy );
    bool half_size = g_Fog.w > 0.5;
    int2 pixel = half_size ? cell * 2 : cell;
    float2 centre_at = float2( pixel ) + 0.5;
    // 'ShadingRate' 1: half the pixels each frame in a checkerboard, the others keep the last value (not with 'HalfRes').
    if ( !half_size && g_Quality.z > 0.5 && ( ( uint( pixel.x + pixel.y ) & 1u ) != ( uint( g_Size.w ) & 1u ) ) )
        discard;

    float r = g_Depth.Load( int3( pixel, 0 ) );
    float d = NormDepth( r );
    float fade = r <= 1e-5 ? 0.0 : FadeOf( d ) * FogVisibility( r );
    if ( fade < 0.001 )
        return float2( 1.0, d );

    float w_centre = DepthW( r );
    float3 ray_centre = RayAt( pixel + 0.5 );
    float3 p = ray_centre * w_centre;
    float3 p_exact = p;
    // The ray is linear in the pixel: one step in x or y adds these (instead of a matrix per sample).
    float3 ray_dx = g_ViewOfClip[0].xyz * ( 2.0 * g_Viewport.z / ( g_Size.x * g_Viewport.x ) );
    float3 ray_dy = g_ViewOfClip[1].xyz * ( 2.0 * g_Viewport.w / ( g_Size.y * g_Viewport.y ) );
    // B35: the depth is 24 bit; on sloped faces further away it falls into small steps (a step in w is w^2 / n x 2^-24, at
    // 300 units several centimetres). The normal of the direct neighbours followed the steps and the near samples counted
    // every step edge as occlusion: thin dark dashes along the face. The normal also from neighbours two pixels away (across
    // the steps), and the samples are taken from a point lifted along the normal by three steps.
    float sure;
    float sure_wide;
    float3 n1 = NormalAt( pixel, p, sure, 1 );
    float3 n2 = NormalAt( pixel, p, sure_wide, 2 );
    float3 n = normalize( n1 + n2 );
    if ( dot( n, -p ) < 0.0 )
        n = -n;
    sure = min( sure, sure_wide );
    // With the reversed float depth the step is a share of w itself, 2^-23 at most.
#ifdef REVERSED_Z
    float quantum = w_centre * exp2( -23.0 );
#else
    float quantum = w_centre * w_centre / max( g_Size.z, 1e-6 ) * exp2( -24.0 );
#endif
    float3 lift = n * ( 3.0 * quantum );
    p *= 0.996;
    float3 v = normalize( -p );
    bool exact = g_Method.x > 0.5;

    // Radius: a share of the width on the screen ('IncreaseRadiusWithDistance' 1, then it grows in the world with the distance)
    // or metres in the world. Its size in the world at this depth gives the thickness of the objects.
    // The pixel size follows the depth along the view axis, not the distance along the ray: with the ray
    // length the radius shrank towards the screen edges (wide field of view) although the plane at that depth is flat.
    float metres_per_pixel = w_centre * ( 2.0 * g_Viewport.z / g_Size.x ) / abs( g_Viewport.x );
    // Screen radius 0.03 x 'SampleRadius' of the width, or 'SampleRadius' / 2 metres in the world.
    float radius_pixels = g_Filter.y > 0.5 ? g_Params.x * 0.03 * g_Size.x : g_Params.x * 0.5 / max( metres_per_pixel, 1e-6 );
    radius_pixels = min( radius_pixels, g_Size.x * 0.25 );
    float radius_world = radius_pixels * metres_per_pixel;
    float thickness = log( 1.0 + radius_world ) / 3.0 * g_Method.y;

    // Interleaved 4 x 4 jitter. The slice angle and the sample offsets get two different permutations of the 16 values (not
    // one value for both): the 4 x 4 block of the filter then holds 16 different pairs of angle and offset spread over
    // the plane, not 16 pairs on the diagonal where a small angle always came with a near offset (less noise after the filter).
    // With 'Temporal' both move on each frame (R2 sequence), so the accumulation sees new directions and offsets.
    uint index = ( uint( cell.x ) & 3u ) + ( uint( cell.y ) & 3u ) * 4u;
    float jitter = ( float( ( index * 11u ) % 16u ) + 0.5 ) / 16.0;
    float jitter_offset = ( float( reversebits( index ) >> 28 ) + 0.5 ) / 16.0;
    if ( g_Filter.z > 0.0 )
    {
        float frame = float( uint( g_Size.w ) & 255u );
        jitter = frac( jitter + frame * 0.7548777 );
        jitter_offset = frac( jitter_offset + frame * 0.5698403 );
    }

    int slices = int( g_Quality.x );
    int samples = int( g_Quality.y );
    int levels = int( g_Filter.w );
    float visibility = 0.0;
    float weight_sum = 0.0;
    [loop] for ( int slice = 0; slice < slices; ++slice )
    {
        float angle = ( slice + jitter ) * PI / slices;
        float2 dir = float2( cos( angle ), sin( angle ) );
        // The slice plane through the view direction and this screen direction, from the ray one pixel further at the same depth.
        float3 ray_next = ray_centre + ray_dx * dir.x + ray_dy * dir.y;
        float3 axis = ray_next * ( length( p_exact ) * rsqrt( max( dot( ray_next, ray_next ), 1e-12 ) ) ) - p_exact;
        axis -= v * dot( axis, v );
        axis *= rsqrt( max( dot( axis, axis ), 1e-20 ) );
        float3 plane_normal = cross( axis, v );
        float3 projected = n - plane_normal * dot( n, plane_normal );
        float projected_length = length( projected );
        if ( projected_length < 1e-4 )
            continue;
        projected /= projected_length;
        float normal_angle = FastAcos( clamp( dot( projected, v ), -1.0, 1.0 ) ) *( dot( projected, axis ) < 0.0 ? -1.0 : 1.0 );
        // 'Method' 1: the hemisphere of the slice as a share of its weighted solid angle (total cos g + g sin g).
        float2 hemisphere = float2( normal_angle - 0.5 * PI, normal_angle + 0.5 * PI );
        float2 cdf_ends = SliceCdf( hemisphere, normal_angle );
        float slice_total = max( cdf_ends.y - cdf_ends.x, 1e-6 );

        uint open = 0xFFFFFFFFu;
        [unroll] for ( int side = 0; side < 2; ++side )
        {
            float sign_side = side == 0 ? 1.0 : -1.0;
            [loop] for ( int i = 0; i < samples; ++i )
            {
                float s = ( i + jitter_offset ) / samples;
                float2 offset = dir * sign_side * max( s * s * radius_pixels, 1.0 + i );
                float2 at = centre_at + offset;
                if ( any( at < 0.0 ) || any( at >= g_Size.xy ) )
                    break;
                int2 tap = int2( at );
                float2 step_pixels = float2( tap - pixel );
                float3 ray_sample = ray_centre + ray_dx * step_pixels.x + ray_dy * step_pixels.y;
                // 'DepthMips': far samples from the pyramid (level from log2 of the distance, as XeGTAO's offset 3.3).
                int level = levels > 0 ? clamp( int( log2( length( offset ) ) - 3.3 ), 0, levels ) : 0;
                float w_sample;
                if ( level > 0 )
                    w_sample = g_DepthMips.Load( int3( min( tap >> level, ( int2( g_Size.xy ) >> level ) - 1 ), level - 1 ) );
                else
                    w_sample = DepthW( g_Depth.Load( int3( tap, 0 ) ) );
                float3 delta = ray_sample * w_sample - ( p + lift );
                // 'Fill' (B35, 'Method' 1): occluders near the centre count as thicker (up to 1 + 4 x Fill), so the light no
                // longer slips flat under a car between its floor and the road; from half the radius on the normal thickness
                // (an object far in front of the background gets no dark halo).
                float near_fill = 1.0 + 4.0 * g_Apply.y * saturate( 1.0 - length( delta ) / max( 0.5 * radius_world, 1e-4 ) );
                float sample_thickness = exact ? thickness * near_fill : thickness;
                // Back face: 'Method' 0 behind the centre along its view ray, 'Method' 1 behind the sample along its own.
                float3 back = exact ? delta + ray_sample * ( sample_thickness * rsqrt( max( dot( ray_sample, ray_sample ), 1e-12 ) ) )
                                    : delta - v * thickness;
                // Angles from the view direction towards the axis side, front face and back face of the sample.
                float2 cosines = float2( dot( delta, v ), dot( back, v ) ) * rsqrt( max( float2( dot( delta, delta ), dot( back, back ) ), 1e-12 ) );
                float2 horizon = FastAcos( clamp( cosines, -1.0, 1.0 ) );
                horizon *= sign_side;
                // B35 ('AngleBias', as HBAO's angle bias): the roads are flat triangles a few degrees apart. With the radius
                // over several of them each triangle saw its neighbours slightly above its own plane and got its own grey value,
                // with a hard step at every edge. The horizon is moved towards the face by the bias: rises below it occlude
                // nothing, steeper ones (cars, walls, kerbs) lose only that angle.
                horizon += sign_side * g_Method.w;
                float2 sector;
                if ( exact )
                {
                    float2 t = clamp( horizon, hemisphere.x, hemisphere.y );
                    sector = saturate( ( SliceCdf( t, normal_angle ) - cdf_ends.x ) / slice_total );
                }
                else
                {
                    // Into 0 ... 1 over the hemisphere around the normal, cosine weighted (smoothstep).
                    sector = saturate( ( horizon - normal_angle ) / PI + 0.5 );
                    sector = sector * sector * ( 3.0 - 2.0 * sector );
                }
                float2 range = float2( min( sector.x, sector.y ), max( sector.x, sector.y ) );
                uint first = uint( range.x * 32.0 );
                uint count = uint( range.y * 32.0 ) - first;
                uint bits = count >= 32u ? 0xFFFFFFFFu : ( ( ( 1u << count ) - 1u ) << first );
                open &= ~bits;
            }
        }
        float slice_weight = exact ? projected_length * slice_total : projected_length;
        visibility += countbits( open ) / 32.0 * slice_weight;
        weight_sum += slice_weight;
    }
    float ao = weight_sum > 0.0 ? saturate( visibility / weight_sum ) : 1.0;

    // 'Amount': up to 1 the share of the occlusion, above that a power.
    ao = lerp( 1.0, ao, saturate( g_Params.y ) );
    if ( g_Params.y > 1.0 )
        ao = lerp( ao, ao * ao, saturate( g_Params.y - 1.0 ) );
    ao = lerp( 1.0, ao, fade );
    // Unsure normal (edge): depth negative, the filter takes more of the neighbours there.
    return float2( ao, sure < 0.5 ? -d : d );
}

// 'HalfRes': the half size occlusion (g_Ao, texel k = full size pixel 2k) back to full size. Each full size pixel takes the
// half size texels within two pixels (tent over the distance to 2k), weighted by how close their depth is to its own, so the
// occlusion of the car does not bleed onto the road behind it and back. The depth written is this pixel's own; it is unsure
// (negative) when the best matching texel was. Without any texel of about its depth, that best one alone.
float2 UpsamplePS( float4 position : SV_Position ) : SV_Target
{
    int2 pixel = int2( position.xy );
    float r = g_Depth.Load( int3( pixel, 0 ) );
    float d = NormDepth( r );
    if ( r <= 1e-5 )
        return float2( 1.0, d );
    int2 half_size = max( int2( g_Size.xy ) >> 1, int2( 1, 1 ) );
    int2 base = pixel >> 1;
    float tolerance = d * 0.02 + 1e-5;
    float sum = 0.0;
    float weight = 0.0;
    float best_gap = 1e30;
    float2 best = float2( 1.0, d );
    [unroll] for ( int y = -1; y <= 1; ++y )
    {
        [unroll] for ( int x = -1; x <= 1; ++x )
        {
            int2 k = clamp( base + int2( x, y ), int2( 0, 0 ), half_size - 1 );
            float2 tap = g_Ao.Load( int3( k, 0 ) );
            float2 apart = abs( float2( k * 2 - pixel ) );
            float spatial = saturate( 1.0 - apart.x * 0.5 ) * saturate( 1.0 - apart.y * 0.5 );
            float gap = abs( abs( tap.y ) - d );
            float w = spatial * saturate( 1.0 - gap / tolerance );
            sum += tap.x * w;
            weight += w;
            if ( gap < best_gap )
            {
                best_gap = gap;
                best = tap;
            }
        }
    }
    float ao = weight > 1e-4 ? sum / weight : best.x;
    return float2( ao, best.y < 0.0 ? -d : d );
}

// Edge aware regression: occlusion as a linear function of depth over a 4 x 4 block (shifted the other way in the second pass).
// B35: in the first pass with the checkerboard ('ShadingRate' 1) only the half computed this frame: the other half keeps the
// occlusion and depth of the last frame, not reprojected, and dragged streaks along while moving. The variance has a floor
// relative to the depth (1 % of it): on flat ground far away the depth hardly changes within the block, the slope blew the
// noise up into wavy bands along the depth lines. The result stays within the taps used (no bright halos from extrapolation).
// 'depth' is the depth of this frame at the pixel (for a skipped pixel of the checkerboard the stored one is the last frame's).
float FilterAt( int2 pixel, float flip, float depth_here, out float lowest, out float highest )
{
    float4 moments = 0.0; // depth, depth^2, occlusion, occlusion x depth
    float count = 0.0;
    lowest = 1.0;
    highest = 0.0;
    bool fresh_only = flip < 0.5 && g_Quality.z > 0.5;
    uint parity = uint( g_Size.w ) & 1u;
    int2 start = flip > 0.5 ? int2( -2, -2 ) : int2( -1, -1 );
    [unroll] for ( int y = 0; y < 4; ++y )
    {
        [unroll] for ( int x = 0; x < 4; ++x )
        {
            int2 q = clamp( pixel + start + int2( x, y ), int2( 0, 0 ), int2( g_Size.xy ) - 1 );
            float w = ( !fresh_only || ( ( uint( q.x + q.y ) & 1u ) == parity ) ) ? 1.0 : 0.0;
            float2 tap = g_Ao.Load( int3( q, 0 ) );
            float depth = abs( tap.y );
            moments += w * float4( depth, depth * depth, tap.x, tap.x * depth );
            count += w;
            if ( w > 0.0 )
            {
                lowest = min( lowest, tap.x );
                highest = max( highest, tap.x );
            }
        }
    }
    moments /= max( count, 1.0 );
    float variance = moments.y - moments.x * moments.x;
    float floor_variance = max( moments.x * moments.x * 1e-4, depth_here < 0.0 ? exp2( -12.0 ) : exp2( -30.0 ) );
    float slope = ( moments.w - moments.x * moments.z ) / max( variance, floor_variance );
    return clamp( slope * abs( depth_here ) + moments.z - slope * moments.x, lowest, highest );
}

// 'Temporal': the result of the last frame at the place this pixel had there (world camera of both frames, depth of this one),
// bilinear over the taps whose depth matches (1.5 %), clamped to the range of this frame's taps around it, mixed in.
float Accumulate( int2 pixel, float r, float current, float lowest, float highest )
{
    if ( g_Method.z < 0.5 || r <= 1e-5 )
        return current;
    float3 p = RayAt( pixel + 0.5 ) * DepthW( r );
    float4 q = mul( float4( p, 1.0 ), g_PrevClipOfView );
    if ( q.z <= g_Size.z * 0.5 )
        return current;
    float2 game = float2( q.x / q.z * g_PrevViewport.x + g_PrevViewport.z, q.y / q.z * g_PrevViewport.y + g_PrevViewport.w );
    float2 at = game * g_Size.xy / ( 2.0 * g_PrevViewport.zw ) - 0.5;
    int2 base = int2( floor( at ) );
    float2 f = at - base;
    float sum = 0.0;
    float weight = 0.0;
    [unroll] for ( int i = 0; i < 4; ++i )
    {
        int2 o = int2( i & 1, i >> 1 );
        int2 t = base + o;
        if ( any( t < 0 ) || any( t >= int2( g_Size.xy ) ) )
            continue;
        float2 tap = g_History.Load( int3( t, 0 ) );
        float bilinear = ( o.x ? f.x : 1.0 - f.x ) * ( o.y ? f.y : 1.0 - f.y );
        float w_tap = WOfNorm( abs( tap.y ) );
        float match = abs( w_tap - q.z ) < 0.015 * q.z + 0.02 ? 1.0 : 0.0;
        sum += bilinear * match * tap.x;
        weight += bilinear * match;
    }
    if ( weight < 0.3 )
        return current;
    float history = clamp( sum / weight, lowest - 0.05, highest + 0.05 );
    return lerp( current, history, g_Filter.z * saturate( weight ) );
}

// The wheels are polygons of 8 to 16 corners: while they roll, the gap to the road opens and closes at every flat side, and the
// contact shade flickered with it (measured: up to 80 % from frame to frame, with the checkerboard still 29 % on a round
// wheel). On the ground around the wheels the shade is averaged over some frames; it moves along with the car, so nothing smears.
float CalmWheels( int2 pixel, float r, float current )
{
    if ( r <= 1e-5 || g_Cars[0].m_Size.w <= 0.0 )
        return current;
    float3 p = RayAt( pixel + 0.5 ) * DepthW( r );
    [loop] for ( int i = 0; i < 3; ++i )
    {
        float4 size = g_Cars[i].m_Size;
        if ( size.w <= 0.0 )
            break;
        float3 local = mul( float4( p, 1.0 ), g_Cars[i].m_CarOfView ).xyz;
        float2 out_by = float2( abs( local.x ) - size.x, max( abs( local.z ) - size.z, size.z * 0.25 - abs( local.z ) ) );
        float zone = saturate( 2.0 - 4.0 * max( out_by.x, out_by.y ) ) * saturate( 3.0 - 10.0 * abs( local.y - size.y ) );
        if ( zone <= 0.0 )
            continue;
        float3 q = mul( float4( local, 1.0 ), g_Cars[i].m_PrevClipOfCar ).xyz;
        if ( q.z <= g_Size.z * 0.5 )
            return current;
        float2 game = q.xy / q.z * g_PrevViewport.xy + g_PrevViewport.zw;
        float2 at = game * g_Size.xy / ( 2.0 * g_PrevViewport.zw ) - 0.5;
        int2 base = int2( floor( at ) );
        float2 f = at - base;
        float sum = 0.0;
        float weight = 0.0;
        [unroll] for ( int k = 0; k < 4; ++k )
        {
            int2 o = int2( k & 1, k >> 1 );
            int2 t = base + o;
            if ( any( t < 0 ) || any( t >= int2( g_Size.xy ) ) )
                continue;
            float2 tap = g_History.Load( int3( t, 0 ) );
            float bilinear = ( o.x ? f.x : 1.0 - f.x ) * ( o.y ? f.y : 1.0 - f.y );
            float match = abs( WOfNorm( abs( tap.y ) ) - q.z ) < 0.01 * q.z + 0.03 ? 1.0 : 0.0;
            sum += bilinear * match * tap.x;
            weight += bilinear * match;
        }
        return weight < 0.3 ? current : lerp( current, sum / weight, size.w * zone * saturate( weight ) );
    }
    return current;
}

float2 FilterPS( float4 position : SV_Position ) : SV_Target
{
    int2 pixel = int2( position.xy );
    float2 centre = g_Ao.Load( int3( pixel, 0 ) );
    // Depth of this frame (a skipped pixel of the checkerboard still holds the last frame's); the sign (unsure normal) stays.
    float r = g_Depth.Load( int3( pixel, 0 ) );
    float depth = NormDepth( r ) * ( centre.y < 0.0 ? -1.0 : 1.0 );
    float lowest = centre.x;
    float highest = centre.x;
    float ao = centre.x;
    // With 'Temporal' the filter also gives the range for the history; with the checkerboard its result is needed in any case.
    if ( g_Filter.x > 0.5 || g_Filter.z > 0.0 )
    {
        float filtered = FilterAt( pixel, 0.0, depth, lowest, highest );
        if ( g_Filter.x > 0.5 || g_Quality.z > 0.5 )
            ao = filtered;
    }
    if ( g_Filter.z > 0.0 )
        ao = Accumulate( pixel, r, ao, lowest, highest );
    ao = CalmWheels( pixel, r, ao );
    return float2( ao, depth );
}

// 'MultiBounce' (Jimenez et al. 2016): light the near surroundings throw back, from the occlusion and the albedo (here the
// colour of the frame as a stand in): bright surfaces lose less, colours stay.
float3 MultiBounce( float v, float3 albedo )
{
    float3 a = 2.0404 * albedo - 0.3324;
    float3 b = -4.7951 * albedo + 0.6417;
    float3 c = 2.7552 * albedo + 0.6903;
    return max( v, ( ( v * a + b ) * v + c ) * v );
}

// The factor for the frame: the colour taken into a soft HDR range (c^2 / (1.1 - c^2)), darkened there, mapped back. So bright
// parts lose little, dark corners get darker. Written as factor = new / old and blended multiplicatively over the MSAA frame.
float4 ApplyPS( float4 position : SV_Position ) : SV_Target
{
    int2 pixel = int2( position.xy );
    float ao;
    if ( g_Filter.x > 1.5 )
    {
        float lowest;
        float highest;
        ao = FilterAt( pixel, 1.0, g_Ao.Load( int3( pixel, 0 ) ).y, lowest, highest );
    }
    else
        ao = g_Ao.Load( int3( pixel, 0 ) ).x;
    // The baked shade in corners is in the frame already: only what this one has more than that. Not on cars and other things before
    // the track. Without a picture the distance is 0 and never fits.
    float distance_there = g_TrackLight.Load( int3( pixel, 0 ) ).a;
    float distance_here = DepthW( g_Depth.Load( int3( pixel, 0 ) ) );
    if ( abs( distance_there - distance_here ) < 0.02 * distance_here )
        ao = min( 1.0, ao / max( g_BakedCorners.Load( int3( pixel, 0 ) ), 0.05 ) );
    if ( g_Quality.w > 0.5 )
        return float4( ao.xxx, 1.0 );
    float3 colour = saturate( g_Frame.Load( int3( pixel, 0 ) ).rgb );
    float3 hdr = colour * colour;
    float3 occlusion = g_Apply.x > 0.5 ? MultiBounce( ao, hdr ) : ao.xxx;
    hdr = hdr / ( 1.1 - hdr );
    hdr *= occlusion;
    float3 result = sqrt( 1.1 * hdr / ( hdr + 1.0 ) );
    float3 factor = colour > 1e-3 ? saturate( result / colour ) : occlusion;
    return float4( factor, 1.0 );
}
)hlsl";
}
