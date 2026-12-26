#pragma once

// HLSL sources, compiled at start up (Driver::CreateShaders). Car reflections: sky panorama, the reflecting car parts, the half size frame copy and the blur chain.

namespace dx11z::shaders
{
    // Car reflections (PLAN.md 9.12b, doc/LICHT.md 12): the body of a car drawn once more, the frame in the reflected
    // direction over it. Position and normal per vertex in the camera space of the game come from the driver (normals
    // averaged over the triangles of the draw), the direction is projected to the screen as a point at infinity.
    // B36: the horizon band of the sky drawn into a panorama: x = direction around the horizon, y = height of the direction.
    inline constexpr char CAR_SKY_PANO[] = R"hlsl(
Texture2D g_Band : register( t0 );
SamplerState g_BandSampler : register( s0 );

struct VertexIn
{
    float2 m_Position : POSITION;
    float2 m_Uv : TEXCOORD0;
    float4 m_Colour : COLOR0;
};

struct PixelIn
{
    float4 m_Position : SV_Position;
    float2 m_Uv : TEXCOORD0;
    float4 m_Colour : COLOR0;
};

PixelIn MainVS( VertexIn input )
{
    PixelIn output;
    output.m_Position = float4( input.m_Position, 0.0, 1.0 );
    output.m_Uv = input.m_Uv;
    output.m_Colour = input.m_Colour;
    return output;
}

float4 MainPS( PixelIn input ) : SV_Target
{
    return g_Band.Sample( g_BandSampler, input.m_Uv ) * input.m_Colour;
}
)hlsl";

    inline constexpr char CAR_REFLECT[] = R"hlsl(
cbuffer CarReflectConstants : register( b0 )
{
    float4 g_Target; // vertex offset in game pixels (x, y), 1 / width, 1 / height of the game
    float4 g_Viewport; // fx, fy, cx, cy of the game projection
    row_major float4x4 g_ViewOfClip;
    row_major float4x4 g_ClipOfView;
    float4 g_Params; // strength, reflectance head on, blur level of the frame, debug
    float4 g_Forward; // xyz: view direction of the camera in its space, w: alpha reference of the texture (< 0: no test)
    float4 g_Glass; // x: alpha below which a blended pixel is glass (< 0: not blended), y: 1 = reflect glass too
    float4 g_Up; // xyz: up of the car in view space (0: unknown), w: strength of reflections below the horizon
    float4 g_SkyColour; // rgb: sky where the frame has nothing (the fog colour), w: 1 = use it, 1 ... 2 share of the sky image
    float4 g_Shape; // x: exponent of the Fresnel term (5 = Schlick, smaller = softer change), y: mip levels the frame copy is smaller by,
                    // z: 1 = blur from the shared chain (9.16a, '[CarReflections] BlurChain'), w: its top level
    float4 g_CarWeather; // weather on the car (LFSP LfspWeatherCar, PLAN.md 15.3): x snow 0..1, y light of the snow, z rain drops 0..1, w time s
    float4 g_CarWeather2; // x drop cells per metre on the car (w3: in the space of the part), yzw snow colour
    float4 g_CarWeather3; // x sign of g_Up against the world up (B50, drops run to the part's -y), y test view ('[Weather] SnowDebug' 3 up-ness,
                          // 4 beads and film, 5 lens, glints, far share), z shine of the drops ('[Weather] CarDropShine', w7), w evenness of the snow ('CarSnowSoft', w9)
    float4 g_CarFlow; // w5: xyz distance the drops of this car have crept (space of the part, m, wrapped), w speed of the car m/s
    float4 g_CarFlowDir; // xyz direction of travel in the space of the part, w brightness of the snow ('[Weather] CarSnowBright', w8)
    float4 g_CarFlowView; // xyz direction of travel in view space
    float4 g_Highlight; // 9.15b: x boost of bright reflections ('[CarReflections] HighlightBoost', 0 = off), y brightness from which, w scale of the depth over rhw (SceneDepth)
                        // z glass only: 'GlassSkyBoost' (0 = paint), below 0 = glass of the cockpit pass, the older highlight rule
    float4 g_Coat; // 9.15b clearcoat: x 1 = on, y strength of the base coat, z its extra blur levels, w how much it takes the paint colour
    float4 g_EnvX; // B36 sky by direction: view -> world x, w 1 = t3 is the sky panorama
    float4 g_EnvY; // view -> world y (height), w offset of the depth over rhw (SceneDepth)
    float4 g_EnvZ; // view -> world z
    float4 g_CarFront; // xyz front of the car in view space (-z of the part), w snow on faces pointing forward ('[Weather] CarSnowFront')
    float4 g_CarDrop; // x Paket B: 2 = a glass part, + 1 = beads on glass refract ('[Weather] CarDropGlass'; was 15.3k 'CarDropMinPixels'),
                      // B47: yzw factor of the sky panorama (night 'SkyDarken', storm; 1 by day)
    float4 g_CarDropFar; // x beads too small to draw darken and soften the mirror ('[Weather] CarDropFar', Paket B V2; 0 = off),
                         // y glints ('CarDropGlints', 15.3m), z water film ('CarDropFilm', V4), w dark rim of a bead ('CarDropEdge', V1)
    float4 g_SnowUp; // B50: xyz up of the world in view space (the part's up when not known), for snow and drop density
                     // w strength of the clear coat where it mirrors the sky ('[CarReflections] SkyStrength'), 0 = as everywhere
    float4 g_CarDrop2; // Paket B2: x shine of beads on paint against glass ('[Weather] CarDropPaintShine'), y contrast after the
                       // brightness of paint and surroundings ('CarDropContrast'), z dark specks far away ('CarDropSpecks'),
                       // w warp of the bead grid ('CarDropRandom'); g_CarDrop.x + 4 = glass seen from inside the car (cockpit)
};

// '[CarReflections] TrackLamps': the lamps of the track around the camera. The frame copy only has those that are in the picture.
cbuffer CarLamps : register( b1 )
{
    float4 g_CarLampInfo; // x number, y strength of their mirror image, z strength of their light on the paint
    float4 g_CarLamps[24]; // two each: place in view space, 1 / reach squared; colour
};

// Weather on the car: a hash per cell of the position in the space of the part (w3; stable on the car, not mirrored like
// the UV of the car textures, no texture needed).
float CarHash( float2 p )
{
    p -= floor( p * ( 1.0 / 289.0 ) ) * 289.0; // small arguments for sin (fine snow has up to 240 cells per metre)
    return frac( sin( dot( p, float2( 12.9898, 78.233 ) ) ) * 43758.5453 );
}

float CarNoise( float2 p )
{
    float2 i = floor( p );
    float2 f = frac( p );
    f = f * f * ( 3.0 - 2.0 * f );
    return lerp( lerp( CarHash( i ), CarHash( i + float2( 1, 0 ) ), f.x ), lerp( CarHash( i + float2( 0, 1 ) ), CarHash( i + float2( 1, 1 ) ), f.x ), f.y );
}

// Paket B2: integer hash of a cell for the beads (CarHash takes sin of the cell, wrapped every 289 cells: on a hood of 1.3 m
// the small beads repeated; sin of large arguments also gives weak, striped numbers). No period on the car.
uint DropMix( uint h )
{
    h ^= h >> 16;
    h *= 0x7FEB352Du;
    h ^= h >> 15;
    h *= 0x846CA68Bu;
    h ^= h >> 16;
    return h;
}

uint DropCell( float2 cell, uint salt )
{
    int2 c = int2( cell );
    return DropMix( asuint( c.x ) * 0x9E3779B1u + asuint( c.y ) * 0x85EBCA77u + salt );
}

float DropUnit( uint h )
{
    return float( h >> 8 ) * ( 1.0 / 16777216.0 );
}

// Next number from a mixed one: a step of a linear congruential generator, its top bits are taken (cheap, enough for the
// few numbers of one bead).
uint DropNext( uint h )
{
    return h * 747796405u + 2891336453u;
}

// One layer of rain beads (Paket B, 15.3q): at most one bead per cell of q. Each cell lives through beads one after the
// other (w6: a new place, size and chance every 5 to 12 s, so they renew while standing too). Radius rMin ... rMax cells,
// most near rMin (V3: many small, few large). rel = offset from the centre in radii (along q), px = radius in pixels.
// On steep faces (slide > 0) the bead runs down during its life; with speed it is drawn out along the flow (w9).
float DropLayer( float2 q, float aaCell, float chance, float slide, float down, float2 along, float stretch, uint salt,
                 float rMin, float rMax, out float2 rel, out float px )
{
    float2 cell = floor( q );
    uint hcU = DropCell( cell, salt );
    float hc = DropUnit( hcU );
    float pace = 0.08 + 0.12 * DropUnit( DropNext( hcU ) );
    float phase = g_CarWeather.w * pace + hc;
    float cycle = floor( phase );
    float life = phase - cycle;
    uint hd = DropMix( hcU ^ ( uint( cycle ) * 0x27D4EB2Fu + 0x165667B1u ) );
    uint hd2 = DropNext( hd );
    uint hd3 = DropNext( hd2 );
    uint hd4 = DropNext( hd3 );
    float h = DropUnit( hd );
    float h2 = DropUnit( hd2 );
    float h3 = DropUnit( hd3 );
    float2 hp = float2( DropUnit( hd4 ), DropUnit( DropNext( hd4 ) ) );
    // Streaks (w9): not every drop is drawn out the same, streaking drops are fewer.
    float own = stretch * ( h3 < 0.3 ? 0.0 : ( h3 - 0.3 ) * ( h3 - 0.3 ) * 4.0 );
    // Drying (2026-12-24): no hard threshold. When the density sinks (rain stops, tunnel) each bead shrinks to 55 % and
    // fades around its own threshold, so they go one after the other in a random order; they grow in the same way. The
    // band lies evenly around the old threshold, the number of beads in steady rain stays about the same. Over its life a
    // bead grows in over the first 10 % (0.5 to 1.2 s) and shrinks and fades over the last 25 % (was 4 % and 15 %).
    float limit = chance * ( 1.0 - 0.4 * saturate( own / 3.0 ) );
    float keep = saturate( ( limit * 1.2 - h ) / max( limit * 0.4, 1e-4 ) );
    float present = keep * smoothstep( 0.0, 0.1, life ) * ( 1.0 - smoothstep( 0.75, 1.0, life ) );
    float radius = ( rMin + ( rMax - rMin ) * h2 * h2 ) * ( 1.0 - 0.3 * slide ) / ( 1.0 + 0.3 * own );
    // Anywhere the bead fits into its cell (w11 kept the centre in the middle half: a grid to be seen with dense beads).
    float2 extent = float2( radius, radius * ( 1.0 + 0.7 * slide ) );
    float2 centre = extent + ( 1.0 - 2.0 * extent ) * hp;
    centre.y = clamp( centre.y + down * slide * ( life - 0.5 ) * 0.3, extent.y, 1.0 - extent.y );
    // The place comes from the full radius (a shrinking bead stays where it is), the drawn size shrinks with present.
    radius *= lerp( 0.55, 1.0, present );
    rel = ( frac( q ) - centre ) / radius;
    rel.y /= 1.0 + slide * 0.7;
    float ra = dot( rel, along );
    float2 side = float2( -along.y, along.x );
    rel += along * ( ra / ( 1.0 + own ) - ra );
    rel += side * sin( ra * 0.8 + h2 * 6.28 ) * 0.25 * saturate( own );
    // V2 LOD, B2: every bead has its own threshold of 0.4 ... 0.6 px radius (about one pixel across) and fades out below it,
    // gone at half of it (Paket B: 0.7 ... 1.2 px, at 7.8 m no bead was left). No common edge (w11: a border on the roof).
    // A bead under 0.75 px radius is drawn as a soft spot of 0.75 px with the darkness and light of its own area: a spot
    // smaller than a pixel would be hit or missed by the pixel centres as it moves and flicker. The share of the area of
    // the faded beads works on in the far part of the shader (dark specks, glints).
    px = radius / max( aaCell, 1e-6 );
    float threshold = 0.4 + 0.2 * frac( h * 13.7 + h2 * 5.3 );
    float lod = smoothstep( 0.5 * threshold, threshold, px );
    float pxDraw = max( px, 0.75 );
    rel *= px / pxDraw;
    float aa = clamp( 1.0 / pxDraw, 0.02, 0.8 );
    return ( 1.0 - smoothstep( 1.0 - aa, 1.0 + aa, length( rel ) ) ) * present * lod * ( px * px ) / ( pxDraw * pxDraw );
}

Texture2D g_Scene : register( t0 );
Texture2D g_Texture : register( t1 );
Texture2D g_Chain : register( t2 ); // shared blur chain: level 0 half the frame, each further level half as large and softer
Texture2D g_SkyImage : register( t3 ); // sky image of the water reflection, previous frame (9.15a, g_SkyColour.w = 2)
SamplerState g_SceneSampler : register( s0 );
SamplerState g_TextureSampler : register( s1 );
SamplerState g_EnvSampler : register( s2 ); // B36: the sky panorama, wraps around the horizon

struct VertexIn
{
    float4 m_Position : POSITION;
    float3 m_View : TEXCOORD0;
    float3 m_Normal : TEXCOORD1;
    float3 m_Uv : TEXCOORD2; // u, v, alpha of the vertex colour
    float3 m_Object : TEXCOORD3; // position in the space of the part (m)
};

struct PixelIn
{
    float4 m_Position : SV_Position;
    float3 m_View : TEXCOORD0;
    float3 m_Normal : TEXCOORD1;
    float3 m_Uv : TEXCOORD2;
    float3 m_Object : TEXCOORD3;
};

PixelIn MainVS( VertexIn input )
{
    PixelIn output;
    float rhw = input.m_Position.w;
    float w = ( rhw > 0.0 && rhw < 1e30 ) ? 1.0 / rhw : 1.0;

    // As the scene shader, so the depth is the same and the body passes the test equal.
    float2 ndc;
    ndc.x = ( input.m_Position.x + g_Target.x ) * g_Target.z * 2.0 - 1.0;
    ndc.y = 1.0 - ( input.m_Position.y + g_Target.y ) * g_Target.w * 2.0;
    output.m_Position = float4( ndc * w, SceneDepth( input.m_Position.z, rhw, float2( g_Highlight.w, g_EnvY.w ), 0.0 ) * w, w );
    output.m_View = input.m_View;
    output.m_Normal = input.m_Normal;
    output.m_Uv = input.m_Uv;
    output.m_Object = input.m_Object;
    return output;
}

float4 MainPS( PixelIn input ) : SV_Target
{
    // Weather on the car (w3): the position in the space of the part, projected onto the main plane of the face (the axis
    // of the face normal left out; y = up of the car). Before any clip: the derivatives need all pixels of the quad.
    float3 o = input.m_Object;
    float3 faceO = abs( cross( ddx( o ), ddy( o ) ) );
    bool top = faceO.y >= faceO.x && faceO.y >= faceO.z;
    float2 q = top ? o.xz : ( faceO.x >= faceO.z ? o.zy : o.xy );
    // Drops: the same plane, shifted by the distance they have crept with the speed of the car (w5).
    float3 od = o + g_CarFlow.xyz;
    float2 dropQ = ( top ? od.xz : ( faceO.x >= faceO.z ? od.zy : od.xy ) ) * g_CarWeather2.x;
    float2 dq1 = ddx( dropQ );
    float2 dq2 = ddy( dropQ );
    float dropAa = max( max( abs( dq1.x ) + abs( dq2.x ), abs( dq1.y ) + abs( dq2.y ) ), 1e-6 );
    float3 dp1 = ddx( input.m_View );
    float3 dp2 = ddy( input.m_View );

    // Cut out parts (grilles) keep their holes; the game blends the whole body, glass is what is not opaque.
    float4 paint = g_Texture.Sample( g_TextureSampler, input.m_Uv.xy );
    float alpha = paint.a * input.m_Uv.z;
    // B2 (cockpit): g_CarDrop.x + 4 = a glass part seen from inside the car with beads on it. Its texels below the alpha
    // reference (the clear middle of the windscreen, ◐ cut by the game's alpha test) are kept for the beads only.
    bool dropInside = g_CarDrop.x > 3.5;
    float dropFlags = dropInside ? g_CarDrop.x - 4.0 : g_CarDrop.x;
    bool insideClear = dropInside && g_Forward.w >= 0.0 && alpha < g_Forward.w;
    if ( g_Forward.w >= 0.0 && !dropInside )
        clip( alpha - g_Forward.w );
    // B34: g_Glass.z above 0 = the car's glass texture on a body part (windows of most cars): its see-through texels reflect
    // as glass (g_Glass.z strength, g_Glass.w share head on, g_Shape.x exponent), its opaque frame not at all. On any other texture the half
    // transparent texels stay cut: there they are only the soft rims of door handles, lamps and decals.
    bool glass_pixel = false;
    if ( g_Glass.x >= 0.0 && g_Glass.y == 0.0 )
    {
        if ( g_Glass.z > 0.0 )
        {
            clip( g_Glass.x - alpha );
            glass_pixel = true;
        }
        else
            clip( alpha - g_Glass.x );
    }

    float3 v = normalize( input.m_View );
    float3 n = normalize( input.m_Normal );
    if ( dot( n, v ) > 0.0 )
        n = -n;
    float facing = saturate( -dot( n, v ) );
    float3 r = reflect( v, n );
    const float3 r_true = r; // B36: the real direction, before it is folded to the front for the frame lookup
    float3 sky_seen = g_SkyColour.rgb; // what the sky above the frame looks like, and how much of it this direction takes
    float sky_amount = 0.0;

    // Upwards or downwards in the world: the ground is near and dark, the frame shows it sharp and too strong.
    bool has_up = dot( g_Up.xyz, g_Up.xyz ) > 0.5;
    bool has_snow_up = dot( g_SnowUp.xyz, g_SnowUp.xyz ) > 0.5;
    float upward = has_up ? dot( r, g_Up.xyz ) : 0.0;

    // The frame only shows what lies ahead; a direction behind the camera is mirrored to the front.
    float along = dot( r, g_Forward.xyz );
    r += g_Forward.xyz * ( max( abs( along ), 0.2 ) - along );

    // Point at infinity in that direction: x = xc / wc * fx + cx. Outside the frame, towards its middle onto the edge.
    float3 c = mul( float4( r, 0.0 ), g_ClipOfView ).xyz;
    float2 screen = c.xy / c.z * g_Viewport.xy + g_Viewport.zw;
    float2 p = ( screen + g_Target.xy ) * g_Target.zw * 2.0 - 1.0;
    float edge = max( abs( p.x ), abs( p.y ) );
    float outside = saturate( ( edge - 1.0 ) / 0.3 );
    // B36: with the sky by direction, what points behind the camera no longer needs the mirrored frame.
    if ( g_EnvX.w > 0.5 )
        outside = max( outside, saturate( -along * 5.0 ) );
    p /= max( 1.0, edge / 0.99 );
    // Towards and beyond the edge blurrier and then the mean of the frame, the last row of pixels would become streaks.
    // Levels of the full size frame; a smaller copy ('[CarReflections] SourceScale') starts g_Shape.y levels further down.
    float level = lerp( g_Params.z, max( g_Params.z, 6.0 ), saturate( ( edge - 0.8 ) / 0.4 ) );
    float blur = max( level - g_Shape.y, 0.0 );
    float3 colour;
    // The chain starts at half size: level n of the frame is level n - 1 there, filtered between its levels.
    if ( g_Shape.z > 0.5 )
        colour = g_Chain.SampleLevel( g_SceneSampler, p * 0.5 + 0.5, clamp( level - 1.0, 0.0, g_Shape.w ) ).rgb;
    else
        colour = g_Scene.SampleLevel( g_SceneSampler, p * 0.5 + 0.5, blur ).rgb;
    colour = lerp( colour, g_Scene.SampleLevel( g_SceneSampler, float2( 0.5, 0.5 ), 12.0 ).rgb, saturate( ( edge - 1.0 ) / 0.6 ) );

    // Up out of the frame there is sky, not the stretched edge of the frame. Behind the camera the mirrored frame
    // stays: the plain fog colour there made the back of the car look as if it reflected nothing.
    float strength = glass_pixel ? g_Glass.z : g_Params.x;
    if ( has_up )
    {
        float sky = outside * saturate( upward * 4.0 + 0.5 ) * saturate( g_SkyColour.w );
        float3 sky_colour = g_SkyColour.rgb;
        // '[CarReflections] Sky' (9.15a): the sky itself, sky colour and clouds. Above the frame its top row (the direction
        // is pulled onto the edge like the frame lookup), softened by five taps.
        if ( g_EnvX.w > 0.5 )
        {
            // B36: the sky by its direction in the world, so it stays put when the camera moves.
            float3 d = normalize( float3( dot( g_EnvX.xyz, r_true ), dot( g_EnvY.xyz, r_true ), dot( g_EnvZ.xyz, r_true ) ) );
            float2 env_uv = float2( atan2( d.x, d.z ) / 6.2831853 + 0.5, 1.0 - saturate( ( d.y + 0.35 ) / 1.35 ) );
            // B47: the panorama is built from the raw band of the game, the night and storm factor of the sky comes here.
            sky_colour = g_SkyImage.SampleLevel( g_EnvSampler, env_uv, 1.5 ).rgb * g_CarDrop.yzw;
        }
        else if ( g_SkyColour.w > 1.001 )
        {
            float2 sky_uv = float2( saturate( p.x * 0.5 + 0.5 ), clamp( p.y * 0.5 + 0.5, 0.02, 0.98 ) );
            float3 sky_image = g_SkyImage.SampleLevel( g_SceneSampler, sky_uv, 0 ).rgb * 0.4 +
                ( g_SkyImage.SampleLevel( g_SceneSampler, sky_uv + float2( 0.02, 0.0 ), 0 ).rgb +
                  g_SkyImage.SampleLevel( g_SceneSampler, sky_uv - float2( 0.02, 0.0 ), 0 ).rgb +
                  g_SkyImage.SampleLevel( g_SceneSampler, sky_uv + float2( 0.0, 0.015 ), 0 ).rgb +
                  g_SkyImage.SampleLevel( g_SceneSampler, sky_uv + float2( 0.0, 0.03 ), 0 ).rgb ) * 0.15;
            // B36: fades between the sky image and the fog colour (water off screen, 'SkyHold').
            sky_colour = lerp( sky_colour, sky_image, saturate( g_SkyColour.w - 1.0 ) );
        }
        colour = lerp( colour, sky_colour, sky );
        sky_seen = sky_colour;
        sky_amount = sky;
        strength *= lerp( g_Up.w, 1.0, saturate( upward * 4.0 + 1.0 ) );
    }

    float fresnel = glass_pixel ? g_Glass.w + ( 1.0 - g_Glass.w ) * pow( 1.0 - facing, g_Shape.x )
                                : g_Params.y + ( 1.0 - g_Params.y ) * pow( 1.0 - facing, g_Shape.x );

    if ( g_Params.w == 1.0 )
        return float4( n * 0.5 + 0.5, 1.0 );
    if ( g_Params.w == 2.0 )
        return float4( colour, 1.0 );
    if ( g_Params.w == 3.0 )
        return float4( fresnel.xxx, 1.0 );

    // Highlights (9.15b, '[CarReflections] HighlightBoost'/'HighlightThreshold'): what is brighter than the threshold (lamps,
    // bright sky, the sun) is boosted and covers more of the paint; the dark ground stays as it was.
    float luma = dot( colour, float3( 0.2126, 0.7152, 0.0722 ) );
    // Glass (2026-12-25): only what is brighter than the sky in that direction is a highlight (lamps, the sun). The day sky
    // seen in the frame is above the threshold itself; boosted, a window showed it as bright as the sky beside it.
    float highlight_from = g_Highlight.y;
    if ( g_Highlight.z > 0.0 )
        highlight_from = max( highlight_from, dot( sky_seen, float3( 0.2126, 0.7152, 0.0722 ) ) );
    float highlight = max( luma - highlight_from, 0.0 ) * g_Highlight.x;
    // B34: on glass the sky has its own boost below; both together turned a bright sky into a fully covered, white window.
    if ( g_Highlight.z != 0.0 )
        highlight *= 1.0 - sky_amount;
    float3 plain_colour = colour; // without the boost
    colour += highlight * colour;

    float a = saturate( strength * fresnel );
    // Clearcoat (9.15b, '[CarReflections] ClearCoat'): car paint is a coloured base under a clear lacquer. The lacquer mirrors
    // sharp like glass (4 % head on, all of it at a flat angle, Schlick); the base mirrors soft and in the colour of the paint
    // (taken from the hue of the texture), with what the lacquer lets through. Both laid over the paint in one pass.
    if ( g_Coat.x > 0.5 && !glass_pixel )
    {
        float lacquer = 0.04 + 0.96 * pow( 1.0 - facing, 5.0 );
        float base_level = level + g_Coat.z;
        float3 base_colour;
        if ( g_Shape.z > 0.5 )
            base_colour = g_Chain.SampleLevel( g_SceneSampler, p * 0.5 + 0.5, clamp( base_level - 1.0, 0.0, g_Shape.w ) ).rgb;
        else
            base_colour = g_Scene.SampleLevel( g_SceneSampler, p * 0.5 + 0.5, max( base_level - g_Shape.y, 0.0 ) ).rgb;
        base_colour = lerp( base_colour, sky_seen, sky_amount );
        float hue_scale = max( max( paint.r, paint.g ), max( paint.b, 0.05 ) );
        base_colour *= lerp( float3( 1.0, 1.0, 1.0 ), paint.rgb / hue_scale, g_Coat.w );
        // The sky is far brighter than a picture can show it, so the coat mirrors it stronger than the ground. Only where the body
        // bends down (shoulders of the wings, edges of the roof, mirrors): level faces like bonnet and deck would turn pale as a
        // whole, most of all for the low camera behind the car. The highlight boost does not count for this sheen.
        float level_face = has_up ? dot( n, g_Up.xyz ) : 1.0;
        float bend = ( 1.0 - smoothstep( 0.80, 0.97, level_face ) ) * saturate( level_face * 3.0 );
        float sheen = has_up ? g_SnowUp.w * saturate( upward * 3.0 ) * lerp( 0.35, 1.0, bend ) : 0.0;
        float mirror_part = saturate( strength * lacquer );
        float lacquer_part = max( mirror_part, min( sheen * lacquer, lerp( 0.08, 0.4, bend ) ) );
        colour = lerp( plain_colour, colour, mirror_part / max( lacquer_part, 1e-4 ) );
        float base_part = saturate( g_Coat.y * ( strength / max( g_Params.x, 1e-4 ) ) ) * ( 1.0 - lacquer_part );
        float coat_a = saturate( lacquer_part + base_part );
        colour = ( colour * lacquer_part + base_colour * base_part ) / max( coat_a, 1e-4 );
        a = coat_a;
    }
    // On glass at most 0.5: 'GlassStrength' is the cover at a flat angle there, the lamps in the windows stay as they were.
    a = saturate( a + saturate( highlight ) * ( g_Highlight.z > 0.0 ? min( strength, 0.5 ) : strength ) );
    // B34: g_Highlight.z = 'GlassSkyBoost' on glass: above 1 the sky counts brighter than it is; what does not fit into the
    // colour goes into the cover, so the light still reaches the screen. Was 2 while the game's own shine layer lay on the
    // windows as well ('GlassGameShine'); at 1 a window shows its share of the sky and no more.
    if ( g_Highlight.z != 0.0 )
    {
        colour *= lerp( 1.0, abs( g_Highlight.z ), sky_amount );
        float peak = max( colour.r, max( colour.g, colour.b ) );
        if ( peak > 1.0 )
        {
            colour /= peak;
            a = saturate( a * peak );
        }
    }

    // Lamps of the track: a sharp image of the lamp in the clear coat, a soft one in the base coat, and their light on the paint from the
    // side they are on. Laid on top like the glint of a drop, so it only brightens.
    [branch] if ( g_CarLampInfo.x > 0.5 && !insideClear )
    {
        float3 sharp = 0.0, soft = 0.0, shone = 0.0;
        int lampCount = int( g_CarLampInfo.x );
        [loop] for ( int l = 0; l < lampCount; ++l )
        {
            float3 to = g_CarLamps[l * 2].xyz - input.m_View;
            float square = max( dot( to, to ), 0.25 );
            float3 toLamp = to * rsqrt( square );
            float3 colourL = g_CarLamps[l * 2 + 1].rgb;
            // A lamp of about 0.3 m. Its image stays as bright far away until it is smaller than the paint is sharp.
            float size = 0.045 / square, wide = 0.0012 + size;
            float off = max( 1.0 - dot( toLamp, r_true ), 0.0 ); // half the square of the angle
            sharp += colourL * ( exp( -off / wide ) * min( 4.0 * size / wide, 1.0 ) );
            soft += colourL * ( exp( -off / 0.04 ) / ( 1.0 + square / 80.0 ) );
            float farPart = min( square * g_CarLamps[l * 2].w, 1.0 );
            shone += colourL * ( saturate( dot( toLamp, n ) ) * ( 1.0 - farPart ) * ( 1.0 - farPart ) / ( 1.0 + 4.0 * farPart ) );
        }
        float lacquerL = 0.04 + 0.96 * pow( 1.0 - facing, 5.0 );
        bool glassL = glass_pixel || dropFlags > 1.5;
        float3 hueL = paint.rgb / max( max( paint.r, paint.g ), max( paint.b, 0.05 ) );
        // The middle of the image is as bright as the lamp itself: nearly white.
        sharp += sharp.r * sharp.r * float3( 0.0, 0.25, 0.35 );
        float3 added = sharp * ( g_CarLampInfo.y * saturate( glassL ? lacquerL * 8.0 : 0.4 + lacquerL * 10.0 ) );
        if ( !glassL )
            added += soft * lerp( float3( 1.0, 1.0, 1.0 ), hueL, g_Coat.w * 0.5 ) * ( 0.3 * g_CarLampInfo.y ) + shone * paint.rgb * g_CarLampInfo.z;
        float cover = saturate( max( added.r, max( added.g, added.b ) ) );
        float lampA = 1.0 - ( 1.0 - a ) * ( 1.0 - cover );
        colour = ( colour * a * ( 1.0 - cover ) + min( added, 1.0 ) ) / max( lampA, 1e-4 );
        a = lampA;
    }

    // Rain on the car (LFSP CarDrops; Paket B, 15.3q, own work). The wet paint gets a little glossier and darker (V4: a
    // faint water film, darker and deeper in colour, its gloss unsteady in patches, '[Weather] CarDropFilm'). Beads of two
    // kinds (V3: many of 0.5 ... 1.5 mm radius, few of 3 ... 5 mm at 'CarDropCells' 100), denser on level faces and in
    // patches of about 20 cm. Each bead is a small lens (V1): dark rim ('CarDropEdge'), slightly brighter middle, its own
    // mirror over the bent cap (a little fish eye: sky above, ground below), a glint on the side of the light. On glass
    // (V5, 'CarDropGlass') it shows what lies behind, turned over, instead of the paint. Beads below 0.7 ... 1.2 px fade out
    // one by one (V2); the share of the area they cover darkens and roughens the paint a little ('CarDropFar', the mirror
    // only softened, not brightened: B48), and now and then one glints ('CarDropGlints', 15.3o). Bent lookups are clamped,
    // every normalisation is guarded (w11: a zero vector gave black pixels).
    // B2: inside the car the glass keeps its reflection where the game draws it; the clear middle gets the beads only.
    if ( insideClear )
        a = 0.0;
    if ( g_CarWeather.z > 0.0 )
    {
        const float3 lum = float3( 0.2126, 0.7152, 0.0722 );
        float shine = g_CarWeather3.z;
        float worldLight = g_CarWeather.y;
        float edgeK = 0.3 * g_CarDropFar.w; // V1: darkening at the rim of a bead ('CarDropEdge' 1 = 30 %)
        bool onGlass = glass_pixel || dropFlags > 1.5;
        bool refractOn = onGlass && frac( dropFlags * 0.5 ) > 0.25;
        // B2: from inside the beads sit on the far side of the glass: up and the wind are seen with the outer normal.
        float3 nOut = dropInside ? -n : n;
        float upness = has_snow_up ? saturate( dot( nOut, g_SnowUp.xyz ) ) : 0.5;
        float levelness = smoothstep( 0.15, 0.9, upness );
        float slide = top ? 0.0 : saturate( 1.0 - upness * 1.5 );
        float down = -g_CarWeather3.x; // q.y is the car's y on the side planes
        float speed = g_CarFlow.w;
        float2 along = top ? g_CarFlowDir.xz : ( faceO.x >= faceO.z ? g_CarFlowDir.zy : g_CarFlowDir.xy );
        float alongLength = length( along );
        along = alongLength > 1e-3 ? along / alongLength : float2( 0.0, 1.0 );
        float stretch = saturate( ( speed - 12.0 ) / 18.0 ) * 1.5 * saturate( alongLength * 1.5 - 0.3 );
        float front = saturate( dot( nOut, g_CarFlowView.xyz ) * 2.0 );
        float blown = saturate( ( speed - 36.0 ) / 15.0 ) * front;
        // V3: patches of about 20 cm on the face (metres of the part, fixed to the car, not to the creeping drops).
        // B2 ('CarDropRandom'): a second, finer octave (about 7 cm), so the density is less even.
        float randomK = g_CarDrop2.w;
        float patch = CarNoise( q * 5.0 + 0.7 );
        if ( randomK > 0.0 )
            patch = lerp( patch, patch * 0.65 + CarNoise( q * 14.0 + 3.1 ) * 0.35, saturate( randomK ) );
        float density = g_CarWeather.z * lerp( 0.3, 1.0, levelness ) * lerp( 0.3, 1.5, saturate( patch * 1.8 - 0.4 ) ) *
                        ( 1.0 - blown );

        // V4 water film, never brighter than the paint (B48): the film takes up to 30 % of the paint below and gives a
        // third of it back in a deeper colour (lit paint taken as texture x world light). Its gloss varies with the patches
        // of the beads (more water, more gloss); without the film the wet gloss is even as before (w11).
        float film = onGlass ? 0.0 : g_CarDropFar.z * g_CarWeather.z;
        float gloss = 0.5 * g_CarWeather.z * lerp( 1.0, 0.3 + 1.4 * patch, saturate( film ) );
        float glossA = saturate( a * ( 1.0 + gloss ) );
        float filmDark = min( film * ( 0.05 + 0.1 * patch ), 0.3 );
        float3 deep = saturate( lerp( dot( paint.rgb, lum ).xxx, paint.rgb, 1.35 ) ) * worldLight;
        // B2: from inside no wet gloss and no darker glass (the water is on the outside).
        if ( !dropInside )
        {
            float wetAll = 1.0 - 0.03 * g_CarWeather.z - filmDark;
            float wetA = 1.0 - ( 1.0 - glossA ) * wetAll;
            colour = ( colour * glossA + deep * ( filmDark * 0.35 ) ) / max( wetA, 1e-4 );
            a = wetA;
        }

        // B2: beads on paint (not on glass, Paket B stays there). A bead on paint refracts the darker surroundings and the
        // ground and shows the paint below deeper: dark rim and a darker cap, little white. The contrast follows the
        // paint against its surroundings ('CarDropContrast'): paint brighter than what it reflects (yellow in the dark) gets
        // more dark, paint darker than it (dark paint under a bright sky) more shine. Lit paint taken as texture x world
        // light (◐ as in Paket B), the surroundings as the paint's own reflection.
        float3 lit = saturate( lerp( dot( paint.rgb, lum ).xxx, paint.rgb, 1.2 ) ) * worldLight;
        float paintL = dot( lit, lum );
        float envL = dot( colour, lum );
        float contrast = g_CarDrop2.y;
        float paintOver = saturate( ( paintL - 0.5 * envL ) / 0.35 );
        float bright = paintOver * contrast;
        float rimDark = min( edgeK * 1.5 * ( 1.0 + bright ), 0.85 );
        float capDark = min( edgeK * 0.4 * ( 1.0 + bright ), 0.5 );
        float paintShine = g_CarDrop2.x * ( 1.0 + 0.8 * contrast * ( 1.0 - paintOver ) );
        // Glass from inside: the cap reflects the dark car, the glint comes through the bead weaker.
        float glassShine = dropInside ? 0.25 : 1.0;

        // V3: small beads on a grid of half the cell, large ones on twice the cell turned by 37 degrees (the grids do not
        // line up); fewer large ones on steep faces (they run off). Pixel footprint in drop cells: |ddx| + |ddy| is 1 to
        // 1.4 times of it.
        float aaPx = 0.8 * dropAa;
        float chanceS = min( density * 0.9, 0.85 );
        float chanceL = min( density * lerp( 0.06, 0.25, levelness ), 0.3 );
        // B2 ('CarDropRandom'): the drop space is bent slowly (up to half a cell each way over about 9 cells, turned for the
        // large grid), so the rows and columns of the cells do not line up across a face. Shapes stay round within 17 %.
        float2 dropQs = dropQ;
        float2 dropQl = dropQ;
        if ( randomK > 0.0 )
        {
            float2 wq = dropQ * ( 1.0 / 9.0 );
            float2 bend = float2( CarNoise( wq ), CarNoise( wq + float2( 17.3, 5.1 ) ) ) - 0.5;
            dropQs += bend * randomK;
            dropQl += float2( bend.y, -bend.x ) * randomK;
        }
        float2 relS, relL;
        float pxS, pxL;
        float mS = DropLayer( dropQs * 2.0, aaPx * 2.0, chanceS, slide, down, along, stretch, 0x3C6EF372u, 0.10, 0.30, relS, pxS );
        const float2 turn = float2( 0.7986, 0.6018 );
        float2 qL = dropQl * 0.5;
        qL = float2( qL.x * turn.x - qL.y * turn.y, qL.x * turn.y + qL.y * turn.x );
        float2 alongL = float2( along.x * turn.x - along.y * turn.y, along.x * turn.y + along.y * turn.x );
        float mL = DropLayer( qL, aaPx * 0.5, chanceL, slide, down, alongL, stretch, 0xA54FF53Au, 0.15, 0.25, relL, pxL );
        relL = float2( relL.x * turn.x + relL.y * turn.y, -relL.x * turn.y + relL.y * turn.x );
        bool large = mL >= mS;
        float m = max( mS, mL );
        float2 rel = large ? relL : relS;
        float px = large ? pxL : pxS;

        // V2: the share of the paint under beads too small to draw. Mean radius of each kind in pixels (r = rMin +
        // (rMax - rMin) h^2, mean of h^2 = 1/3), faded as the beads themselves on average; area per cell pi (a^2 + 2ab/3 +
        // b^2/5) = 0.098 small, 0.108 large.
        float pxMS = ( 0.10 + 0.20 / 3.0 ) / ( aaPx * 2.0 );
        float pxML = ( 0.15 + 0.10 / 3.0 ) / ( aaPx * 0.5 );
        float hidS = 1.0 - smoothstep( 0.2, 0.6, pxMS );
        float hidL = 1.0 - smoothstep( 0.2, 0.6, pxML );
        float cover = chanceS * 0.098 * hidS + chanceL * 0.108 * hidL;

        // Test view '[Weather] SnowDebug = 4': red small beads, green large beads, blue the water film (0.3 darker = full).
        if ( g_CarWeather3.y > 3.5 && g_CarWeather3.y < 4.5 )
            return float4( mS, mL, saturate( filmDark / 0.3 ), 1.0 );
        float dbgDark = 0.0, dbgGlint = 0.0; // test view 'SnowDebug = 5'
        if ( m > 0.0 )
        {
            // Bead of a pixel or two: only its mean counts (rim, middle, glint), from 3 px radius the full lens.
            float detail = saturate( ( px - 1.0 ) * 0.5 );
            // Directions of +q in view space (cotangent frame from the screen derivatives), guarded against zero vectors.
            float3 cg = cross( dp1, dp2 );
            float3 ng = cg * rsqrt( max( dot( cg, cg ), 1e-30 ) );
            float3 dp2perp = cross( dp2, ng );
            float3 dp1perp = cross( ng, dp1 );
            float3 tq = dp2perp * dq1.x + dp1perp * dq2.x;
            float3 bq = dp2perp * dq1.y + dp1perp * dq2.y;
            float scale = rsqrt( max( max( dot( tq, tq ), dot( bq, bq ) ), 1e-30 ) );
            tq *= scale;
            bq *= scale;
            float s2 = saturate( dot( rel, rel ) );
            float s = sqrt( s2 );
            // V1: a cap of water, its normal tilted up to about 74 degrees at the rim.
            float3 nbRaw = n * sqrt( 1.0 - 0.92 * s2 ) + tq * rel.x + bq * rel.y;
            float3 nb = nbRaw * rsqrt( max( dot( nbRaw, nbRaw ), 1e-12 ) );
            if ( dot( nb, v ) > 0.0 )
                nb = n;
            float fb = min( 0.02 + 0.98 * pow( 1.0 - saturate( -dot( nb, v ) ), 5.0 ), 0.5 ); // water, Schlick
            float3 rb = reflect( v, nb );
            const float3 rbTrue = rb;
            float alongB = dot( rb, g_Forward.xyz );
            rb += g_Forward.xyz * ( max( abs( alongB ), 0.2 ) - alongB );
            float3 cb = mul( float4( rb, 0.0 ), g_ClipOfView ).xyz;
            float2 pb = ( cb.xy / ( abs( cb.z ) > 1e-4 ? cb.z : 1e-4 ) * g_Viewport.xy + g_Viewport.zw + g_Target.xy ) * g_Target.zw * 2.0 - 1.0;
            float edgeB = max( abs( pb.x ), abs( pb.y ) );
            pb /= max( 1.0, edgeB / 0.99 );
            float3 reflB = saturate( g_Scene.SampleLevel( g_SceneSampler, pb * 0.5 + 0.5, max( g_Params.z - 1.0 - g_Shape.y, 0.0 ) ).rgb );
            if ( has_up )
            {
                // The fish eye: out of the frame (and behind the camera with the panorama) the sky above, as the paint sees
                // it (its own panorama lookup would cost about 45 slots); below the horizon the ground, weakened like the
                // paint's mirror ('[CarReflections] Ground'). At night the frame and the sky are dark already.
                float upB = dot( rbTrue, g_Up.xyz );
                float outB = saturate( ( edgeB - 1.0 ) / 0.3 );
                if ( g_EnvX.w > 0.5 )
                    outB = max( outB, saturate( -alongB * 5.0 ) );
                reflB = lerp( reflB, sky_seen, outB * saturate( upB * 4.0 + 0.5 ) );
                reflB *= lerp( g_Up.w, 1.0, saturate( upB * 4.0 + 1.0 ) );
            }
            // V1: under the rim the paint is seen darker (light leaves the cap there), the middle bundles light a little.
            float ring = lerp( 0.45, smoothstep( 0.5, 0.95, s ), detail );
            float middle = lerp( 0.25, 1.0 - smoothstep( 0.0, 0.7, s ), detail );
            float T = 1.0 - m * edgeK * ring;
            float3 add = reflB * ( fb * shine * glassShine ) + lit * ( middle * 0.4 * edgeK );
            float glintK = glassShine < 0.5 ? 0.6 : 1.0;
            if ( !onGlass )
            {
                // B2 paint: darker cap and rim, the cap gives back a third of its darkness in the deeper colour of the paint
                // (as the water film), the mirror and the glint 'CarDropPaintShine' of the glass, no brighter middle.
                T = 1.0 - m * lerp( capDark, rimDark, ring );
                add = reflB * ( fb * shine * paintShine ) + deep * ( capDark * 0.35 );
                glintK = paintShine;
            }
            if ( refractOn )
            {
                // V5: on glass the cap is a lens: into the water through the bent cap, out of the flat glass, turned over
                // and shrunk. The frame copy is the world without the cars; the car's inside is stood in for by darkening
                // it (0.5) and the tint of the glass. Dark rim where the light is reflected inside the cap.
                float3 t1 = refract( v, nb, 0.75 );
                float3 t2 = refract( t1, n, 1.333 );
                float3 tb = dot( t2, t2 ) > 0.5 ? t2 : v;
                float3 ct = mul( float4( tb, 0.0 ), g_ClipOfView ).xyz;
                float2 pt = ( ct.xy / ( abs( ct.z ) > 1e-4 ? ct.z : 1e-4 ) * g_Viewport.xy + g_Viewport.zw + g_Target.xy ) * g_Target.zw * 2.0 - 1.0;
                pt = clamp( pt, -0.99, 0.99 );
                float3 behind = g_Scene.SampleLevel( g_SceneSampler, pt * 0.5 + 0.5, max( 1.0 - g_Shape.y, 0.0 ) ).rgb;
                float3 tint = lerp( float3( 1.0, 1.0, 1.0 ), paint.rgb / max( max( paint.r, max( paint.g, paint.b ) ), 0.05 ), 0.5 );
                T = 1.0 - m * 0.85;
                // B2: from inside, what lies behind is the world seen through the glass itself, no car to stand in for.
                add = behind * tint * ( ( dropInside ? 0.75 : 0.5 ) * ( 1.0 - fb ) * ( 1.0 - 0.6 * ring ) ) + reflB * ( fb * shine * glassShine );
            }
            float outA = 1.0 - ( 1.0 - a ) * T;
            colour = ( colour * a * T + add * m ) / max( outA, 1e-4 );
            a = outA;
            dbgDark = 1.0 - T;
            // Glint: where the cap's normal meets the half vector to the light (above, a little towards the camera),
            // solved on the cap (tan of the tilt = rel / sqrt(1 - 0.92 s^2)), a spot of 0.15 radii, at least about a
            // pixel; on smaller beads as wide but as faint (same light), so far beads do not turn into white dots.
            float3 lightRaw = has_snow_up ? g_SnowUp.xyz - v * 0.6 : -v;
            float3 toLight = lightRaw * rsqrt( max( dot( lightRaw, lightRaw ), 1e-12 ) );
            float3 hRaw = toLight - v;
            float3 hv = hRaw * rsqrt( max( dot( hRaw, hRaw ), 1e-12 ) );
            float hn = dot( hv, n );
            float2 u = float2( dot( hv, tq ), dot( hv, bq ) ) / max( hn, 0.05 );
            float2 relH = u * rsqrt( 1.0 + 0.92 * dot( u, u ) );
            relH *= min( 1.0, 0.8 * rsqrt( max( dot( relH, relH ), 1e-6 ) ) );
            float sigma = max( 0.15, 0.8 / max( px, 0.1 ) );
            float2 dg = rel - relH;
            float glint = exp( -dot( dg, dg ) / ( sigma * sigma ) ) * min( 0.0225 / ( sigma * sigma ), 1.0 ) *
                          saturate( hn * 10.0 ) * 1.5 * shine * glintK;
            // The glint on top: white of the world's light over everything below, so it only brightens.
            float g = saturate( glint * m * worldLight );
            float glintA = 1.0 - ( 1.0 - a ) * ( 1.0 - g );
            colour = ( colour * a * ( 1.0 - g ) + worldLight * g ) / max( glintA, 1e-4 );
            a = glintA;
            dbgGlint = g;
        }
        // V2 (replaces the roughening of 15.3m, which mixed up to 60 % of a soft frame with at least 30 % sky and laid it
        // brighter over the paint, B48): beads too small to draw take their share of the sharp mirror and give it back
        // softer (2.5 levels), and their rims darken a little of the paint under them.
        float farK = saturate( cover * g_CarDropFar.x );
        if ( farK > 0.0 )
        {
            float soft = max( g_Params.z, 0.0 ) + 2.5;
            float3 blurColour;
            if ( g_Shape.z > 0.5 )
                blurColour = g_Chain.SampleLevel( g_SceneSampler, p * 0.5 + 0.5, clamp( soft - 1.0, 0.0, g_Shape.w ) ).rgb;
            else
                blurColour = g_Scene.SampleLevel( g_SceneSampler, p * 0.5 + 0.5, max( soft - g_Shape.y, 0.0 ) ).rgb;
            blurColour = lerp( blurColour, sky_seen, sky_amount );
            colour = lerp( colour, blurColour, farK );
            float Tf = 1.0 - farK * ( onGlass ? edgeK * 0.45 : lerp( capDark, rimDark, 0.45 ) );
            float outA = 1.0 - ( 1.0 - a ) * Tf;
            colour = colour * a * Tf / max( outA, 1e-4 );
            a = outA;
        }
        // 15.3m/o: now and then a faded bead catches a bright light ('[Weather] CarDropGlints'): a point of about one
        // pixel, fixed to the drops, only where the reflection in its tilted direction is bright for the light of the
        // world (sky, sun, lamps; at night the threshold drops with the world light, so lamps still glint), in the colour
        // of what it reflects. B2: the far pattern. Where the beads are too small to draw, the other cells of the same
        // grid hold dark specks ('[Weather] CarDropSpecks'): a few beads together, a soft dark point of about one pixel,
        // so a wet car still looks beaded at 10 to 20 m. Glints and specks fade in and out with their cell (no pop) and
        // the two levels blend with the distance (no flicker while driving); their strength follows the large beads on
        // the screen (Paket B: the small ones, far away nothing was left).
        float specksK = g_CarDrop2.z;
        float hidFar = max( hidS, hidL );
        if ( ( g_CarDropFar.y > 0.0 || specksK > 0.0 ) && hidFar > 0.0 )
        {
            // A grid of the drop space whose cell is 2 to 8 pixels (two neighbouring levels blended); one cell holds
            // 4^level drop cells, so its chance of a glint grows with it. Renewed with the drops (every 5 to 12 s).
            // B2 fix 2: a spot is drawn in screen pixels (the inverse of the drop derivatives), a soft dot of about one
            // pixel, so it stays that small on faces seen at a slant too, where the drop space is squeezed on one axis.
            float gLevel = clamp( log2( 4.0 * dropAa ), 0.0, 8.0 );
            float dropDet = dq1.x * dq2.y - dq2.x * dq1.y;
            dropDet = abs( dropDet ) > 1e-10 ? dropDet : 1e-10;
            float gI = floor( gLevel );
            float gF = gLevel - gI;
            float sparkle = 0.0;
            float speck = 0.0;
            float3 glintColour = float3( 0.0, 0.0, 0.0 );
            float threshold = 0.45 * max( worldLight, 0.1 );
            for ( int i = 0; i < 2; ++i )
            {
                float lv = gI + i;
                float2 qg = dropQ * exp2( -lv );
                float2 gc = floor( qg );
                uint hg = DropCell( gc, 0x51ED270Bu + uint( lv ) * 0x01000193u );
                float phaseG = g_CarWeather.w * 0.12 + DropUnit( hg );
                float lifeG = frac( phaseG );
                uint hs = DropMix( hg ^ ( uint( phaseG ) * 0x27D4EB2Fu ) );
                uint hs2 = DropNext( hs );
                uint hs3 = DropNext( hs2 );
                uint hs4 = DropNext( hs3 );
                float weight = ( i == 0 ? 1.0 - gF : gF ) * smoothstep( 0.0, 0.08, lifeG ) * ( 1.0 - smoothstep( 0.88, 1.0, lifeG ) );
                float roll = DropUnit( hs );
                float area = exp2( 2.0 * lv );
                float chanceG = min( density * area * 0.002 * g_CarDropFar.y, 0.5 );
                // Large beads in this cell: a quarter of the drop cells each hold one with chanceL; about one in 33 as a
                // speck, at most one cell in eight (fine sprinkles, not patches).
                float chanceD = min( chanceL * area * 0.03, 0.12 ) * step( 1e-3, specksK );
                float2 at = float2( DropUnit( hs2 ), DropUnit( hs3 ) ) * 0.5 + 0.25;
                float2 dOff = ( frac( qg ) - at ) * exp2( lv );
                float2 pOff = float2( dq2.y * dOff.x - dq2.x * dOff.y, dq1.x * dOff.y - dq1.y * dOff.x ) / dropDet;
                // Gaussian of 0.45 px: its sum over the pixels hardly depends on where it falls between them (no flicker).
                float spot = exp( -2.5 * dot( pOff, pOff ) ) * weight;
                if ( roll < chanceG )
                {
                    // The bead's cap reflects a tilted direction: a random shift of the lookup on the frame.
                    float2 tilt = float2( DropUnit( hs4 ), DropUnit( DropNext( hs4 ) ) ) - 0.5;
                    float2 pg = clamp( p + tilt * 0.5, -0.99, 0.99 );
                    float3 seen = g_Scene.SampleLevel( g_SceneSampler, pg * 0.5 + 0.5, max( g_Params.z + 1.0 - g_Shape.y, 0.0 ) ).rgb;
                    seen = lerp( seen, sky_seen, has_up && tilt.y > 0.0 ? sky_amount : 0.0 );
                    float brightG = saturate( ( dot( seen, lum ) - threshold ) / threshold * 1.2 );
                    float one = spot * brightG;
                    sparkle += one;
                    glintColour += one * seen / max( max( seen.r, max( seen.g, seen.b ) ), 1e-3 );
                }
                else if ( roll < chanceG + chanceD )
                    speck += spot;
            }
            // Dark specks: as a bead of the kind, without the contrast of the paint and at most 25 % (glass 30 %).
            float speckDark = saturate( speck * hidL * specksK ) * ( onGlass ? 0.3 : min( edgeK * 1.06, 0.25 ) );
            if ( speckDark > 0.0 )
            {
                float Ts = 1.0 - speckDark;
                float outA = 1.0 - ( 1.0 - a ) * Ts;
                colour = colour * a * Ts / max( outA, 1e-4 );
                a = outA;
                dbgDark = max( dbgDark, speckDark );
            }
            glintColour /= max( sparkle, 1e-4 );
            float glintFar = onGlass ? glassShine : lerp( 1.0, paintShine, 0.5 );
            float g = saturate( sparkle * hidFar * shine * 0.35 * glintFar * saturate( pxML * 2.5 ) );
            dbgGlint = max( dbgGlint, g );
            float glintA = 1.0 - ( 1.0 - a ) * ( 1.0 - g );
            colour = ( colour * a * ( 1.0 - g ) + glintColour * g ) / max( glintA, 1e-4 );
            a = glintA;
        }
        // Test view '[Weather] SnowDebug = 5': red darkening by the lens (0.3 = full), green glints (beads and far ones),
        // blue share of the paint under beads too small to draw (x 5).
        if ( g_CarWeather3.y > 4.5 )
            return float4( saturate( dbgDark / 0.3 ), dbgGlint, saturate( farK * 5.0 ), 1.0 );
    }

    // Test view '[Weather] SnowDebug = 3': red = face points up (gets snow), blue = points down, black = up unknown.
    if ( g_CarWeather3.y > 2.5 && g_CarWeather3.y < 3.5 )
    {
        float facingUp = has_snow_up ? dot( n, g_SnowUp.xyz ) : 0.0;
        return float4( saturate( facingUp ), 0.0, saturate( -facingUp ), 1.0 );
    }

    // Snow on the car (LFSP CarSnow, w9): an even thin layer of powder that grows over every face pointing up, only gently
    // varied by large low waves (no threshold, no blots). The noise runs on the position in the space of the part in three
    // planes at once, so it does not jump at triangle edges (the main plane of a face does). The amount follows the
    // interpolated normal: much on top, gently less down the sides, none below. '[Weather] CarSnowSoft' = how even (1 =
    // even, smaller = more varied), '[Weather] CarSnowBright' = brightness; neutral grey-white, lit like the world.
    // B42: no snow on glass (texels of the glass texture here; glass parts get no snow amount from the driver): a car
    // window keeps clear, and a window face the game leaves out showed as a clear wedge next to white glass.
    // B50: up = the world's up (g_SnowUp), so the snow lies on top of the car as it lies, also when it is on its side or roof.
    if ( g_CarWeather.x > 0.0 && has_snow_up && !glass_pixel )
    {
        float upDot = dot( n, g_SnowUp.xyz );
        float slope = smoothstep( 0.15, 0.95, upDot );
        // B43: snow driven onto the front (bumper, nose, lamps): faces pointing forward get it too, not only those pointing up.
        float frontDot = dot( n, g_CarFront.xyz ); // B50: -z of the part as checked in B43 (sign +1), no vote any more
        slope = max( slope, smoothstep( 0.2, 0.85, frontDot ) * saturate( 1.0 + upDot * 2.0 ) * g_CarFront.w );
        if ( slope > 0.0 )
        {
            float fp = dropAa / max( g_CarWeather2.x, 1.0 ); // metres per pixel on the face
            float3 oS = o * 2.5;
            float wave = ( CarNoise( oS.xy ) + CarNoise( oS.yz + 3.7 ) + CarNoise( oS.zx + 8.1 ) ) / 3.0;
            float3 oS2 = o * 7.0;
            wave = wave * 0.65 + ( CarNoise( oS2.xy + 1.3 ) + CarNoise( oS2.yz + 5.9 ) + CarNoise( oS2.zx + 2.2 ) ) / 3.0 * 0.35 *
                   saturate( 1.6 - 7.0 * fp * 2.2 );
            float vary = clamp( 0.5 / max( g_CarWeather3.w, 0.1 ), 0.1, 1.5 );
            float cover = saturate( g_CarWeather.x * 1.6 ) * slope;
            float k = cover * saturate( 1.0 + vary * ( wave - 0.5 ) * 2.0 ) * 0.9;
            if ( k > 0.0 )
            {
                float3 oG = o * 90.0;
                float grain = ( CarNoise( oG.xy ) + CarNoise( oG.yz + 4.4 ) ) * 0.5 - 0.5;
                grain *= saturate( 1.6 - 90.0 * fp * 2.2 );
                float3 snow = g_CarWeather2.yzw * float3( 0.97, 0.97, 0.96 ) * ( 1.0 + grain * 0.12 ) * ( 0.88 + 0.12 * saturate( upDot ) );
                snow *= g_CarFlowDir.w * g_CarWeather.y;
                float outA = 1.0 - ( 1.0 - a ) * ( 1.0 - k );
                colour = ( colour * a * ( 1.0 - k ) + snow * k ) / max( outA, 1e-4 );
                a = outA;
            }
        }
    }
    return float4( colour, a );
}
)hlsl";

    // Car reflections, '[CarReflections] SourceScale' 0.5 (REFLEXION-WETTER.md 9.13d): the resolved frame drawn into the half
    // size copy. One bilinear lookup in the middle of each 2 x 2 block is its mean. Fullscreen triangle of REFLECT's MainVS.
    inline constexpr char CAR_DOWN[] = R"hlsl(
Texture2D g_Source : register( t0 );
SamplerState g_Sampler : register( s0 );

float4 MainPS( float4 position : SV_Position ) : SV_Target
{
    float2 size;
    g_Source.GetDimensions( size.x, size.y );
    // Pixel centre x + 0.5 of the half target lies on the corner 2x + 1 of the full source.
    return g_Source.SampleLevel( g_Sampler, position.xy * 2.0 / size, 0 );
}
)hlsl";

    // Shared blur chain (REFLEXION-WETTER.md 9.16a): the scene copy filtered down into 5 levels from half size on (dual Kawase).
    // BLUR_DOWN: target half the source; centre (the mean of the middle 2 x 2) and four diagonal lookups one source texel out,
    // each the mean of a 2 x 2 block. BLUR_UP: a level drawn into the next larger size with a tent of 8 lookups, so the small
    // levels are soft instead of blocky. The source view holds one level; its size comes from GetDimensions.
    // Fullscreen triangle of REFLECT's MainVS.
    inline constexpr char BLUR[] = R"hlsl(
Texture2D g_Source : register( t0 );
SamplerState g_Sampler : register( s0 );

float4 DownPS( float4 position : SV_Position ) : SV_Target
{
    float2 size;
    g_Source.GetDimensions( size.x, size.y );
    float2 texel = 1.0 / size;
    float2 uv = position.xy * 2.0 * texel;
    float4 sum = g_Source.SampleLevel( g_Sampler, uv, 0 ) * 4.0;
    sum += g_Source.SampleLevel( g_Sampler, uv + float2( -texel.x, -texel.y ), 0 );
    sum += g_Source.SampleLevel( g_Sampler, uv + float2( texel.x, -texel.y ), 0 );
    sum += g_Source.SampleLevel( g_Sampler, uv + float2( -texel.x, texel.y ), 0 );
    sum += g_Source.SampleLevel( g_Sampler, uv + float2( texel.x, texel.y ), 0 );
    return sum / 8.0;
}

float4 UpPS( float4 position : SV_Position ) : SV_Target
{
    float2 size;
    g_Source.GetDimensions( size.x, size.y );
    float2 texel = 1.0 / size;
    // Pixel centre of the target, twice the source size, in source texture coordinates.
    float2 uv = position.xy * 0.5 * texel;
    float4 sum = g_Source.SampleLevel( g_Sampler, uv + float2( -texel.x, 0.0 ), 0 );
    sum += g_Source.SampleLevel( g_Sampler, uv + float2( texel.x, 0.0 ), 0 );
    sum += g_Source.SampleLevel( g_Sampler, uv + float2( 0.0, -texel.y ), 0 );
    sum += g_Source.SampleLevel( g_Sampler, uv + float2( 0.0, texel.y ), 0 );
    sum += g_Source.SampleLevel( g_Sampler, uv + float2( -0.5 * texel.x, -0.5 * texel.y ), 0 ) * 2.0;
    sum += g_Source.SampleLevel( g_Sampler, uv + float2( 0.5 * texel.x, -0.5 * texel.y ), 0 ) * 2.0;
    sum += g_Source.SampleLevel( g_Sampler, uv + float2( -0.5 * texel.x, 0.5 * texel.y ), 0 ) * 2.0;
    sum += g_Source.SampleLevel( g_Sampler, uv + float2( 0.5 * texel.x, 0.5 * texel.y ), 0 ) * 2.0;
    return sum / 12.0;
}
)hlsl";
}
