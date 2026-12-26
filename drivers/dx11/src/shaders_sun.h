#pragma once

// HLSL sources, compiled at start up. Sun shadows (sun_shadow.h): the maps seen from the sun, and the light of the track once
// more over the frame, or ('[SunShadows] NewLight') as a picture of its own that the scene shader takes instead of the baked light.

namespace dx11z::shaders
{
    inline constexpr char SUN[] = R"hlsl(
#define MAPS 4 // near, far, cars near, cars far; 4 and 5 in the array are the leaves of near and far, with the same places

cbuffer SunConstants : register( b0 )
{
    row_major float4x4 g_ClipOfWorld;
    row_major float4x4 g_MapOfWorld[MAPS]; // over w: xy 0 ... 1 (down), z 0 ... 1 away from the sun; w = metres below it
    float4 g_Lamp; // place of the sun (far away), w strength
    float4 g_Shade; // colour of the track in the shadow, w visible share of the sun (weather, 0 = rain clouds)
    float4 g_Sun; // what the sun adds, w 1 = test view
    float4 g_Eye; // camera, w distance where the shadows end
    float4 g_Texel; // metres per texel of each map
    float4 g_Bias; // x depth of the maps: x / w^2 per metre of height, w softness in texels
    float4 g_Fog; // start, end, density, w mode (as shaders_ao.h)
    float4 g_FogMore; // x exponent of the storm, y share of the baked shadows that goes, z 1 = cars cast, w sharpest edge of the track's shadows in metres
    float4 g_Depth; // x scale, y offset of the depth over 1 / w, z size of the sun (width of the edge per metre), w widest edge in metres
    float4 g_NewSun; // 'NewLight': the sun on a face turned to it, w share of the new light
    float4 g_Size; // x 1 / size of the maps, y width of the edge per metre for shadows of cars, z colour power of the lamps, w their strength
    float4 g_Bake; // baked light (baked_light.h): x its share, y strength of the shade in corners, z height of the picture over its rows with lamps, w the same for the lamps at night
    float4 g_Night; // the light of the night sky on level ground in the open, w share of the light worked out for the night
    float4 g_Moon; // x its share of that light, y its light on level ground in the open, as a factor on 'facing', z from g_Night to the factor on the colours of the day
    float4 g_FogTable[64];
    float4 g_Contact; // x number of cars in g_ContactCars, y power of the dark below them (0 = off), z width of the edge per metre for shadows of cars, w how far to look for it in metres
    float4 g_ContactCars[96]; // four each: a place in the world -> across, up, along the car from the middle of its floor; half its width, half its length, height that shuts out the sky, clearance
};

cbuffer CasterConstants : register( b1 )
{
    row_major float4x4 g_MapOfCaster;
};

struct VertexIn
{
    float3 m_Position : POSITION;
    float2 m_Uv : TEXCOORD0;
    float4 m_Colour : COLOR0;
    float4 m_Normal : NORMAL0;
    float4 m_Tint : COLOR1;
    float4 m_Round : NORMAL1;
    float4 m_Sky : COLOR2; // new light: sky and lamps, a = share of the sky seen
    float4 m_Crown : NORMAL2; // plants: place in the crown, w = how round it is
    uint m_Lamps : LAMPS0; // new light: entries of g_LampList, first << 5 | number
    float2 m_Place : PLACE0; // baked light: place in its pictures, 1 = none
};

// ---- The maps ----

struct CasterOut
{
    float4 m_Position : SV_Position;
    float2 m_Uv : TEXCOORD0;
};

CasterOut CasterVS( VertexIn input )
{
    CasterOut output;
    float4 at = mul( float4( input.m_Position, 1.0 ), g_MapOfCaster );
    // Casters between the sun and the map lie flat on its near side.
    output.m_Position = float4( at.x * 2.0 - at.w, at.w - at.y * 2.0, max( at.z, 0.0 ), at.w );
    output.m_Uv = input.m_Uv;
    return output;
}

Texture2D g_Leaves : register( t0 );
SamplerState g_LeavesSampler : register( s0 );

void LeavesPS( CasterOut input )
{
    clip( g_Leaves.Sample( g_LeavesSampler, input.m_Uv ).a - 0.5 );
}

// ---- The light over the frame ----

struct ReceiverOut
{
    float4 m_Position : SV_Position;
    float3 m_World : TEXCOORD0;
    float4 m_Colour : TEXCOORD1; // a = share of sun and sky in the light (0 under lamps)
    float m_Baked : TEXCOORD2; // share of the sun the corners were baked with
    nointerpolation float3 m_Normal : TEXCOORD3;
    float m_Depth : TEXCOORD4;
    float4 m_Tint : TEXCOORD5; // light of level ground around here against the whole track, a = share of level ground in the open
    float3 m_Round : TEXCOORD6;
};

ReceiverOut ReceiverVS( VertexIn input )
{
    ReceiverOut output;
    float4 at = mul( float4( input.m_Position, 1.0 ), g_ClipOfWorld );
    // The depth of the game, 1 - z = scale / w - offset (SceneDepth), a little nearer than the frame drew it (0.08 % of the
    // distance): the same corners, but computed by the game on the CPU. Times w it stays linear, also behind the camera.
    float near_z = g_Depth.x * 1.0008 - g_Depth.y * at.w;
#ifdef REVERSED_Z
    output.m_Position = float4( at.xy, near_z, at.w );
#else
    output.m_Position = float4( at.xy, at.w - near_z, at.w );
#endif
    output.m_World = input.m_Position;
    output.m_Colour = input.m_Colour;
    output.m_Baked = input.m_Normal.w;
    output.m_Normal = input.m_Normal.xyz;
    output.m_Depth = at.w;
    output.m_Tint = input.m_Tint * float4( 2.55, 2.55, 2.55, 1.0 );
    output.m_Round = input.m_Round.xyz;
    return output;
}

Texture2DArray<float> g_Maps : register( t0 );
SamplerComparisonState g_Compare : register( s0 );

float FogVisibility( float w )
{
    float z = 1.0 - ( g_Depth.x / max( w, 1e-3 ) - g_Depth.y );
    float fog = 1.0;
    if (g_Fog.w > -0.5 && g_Fog.w < 0.5)
    {
        uint k = (uint)( saturate( z ) * 255.0 + 0.5 );
        fog = g_FogTable[k >> 2][k & 3u];
    }
    else if (g_Fog.w > 2.5)
        fog = ( g_Fog.y - z ) / max( g_Fog.y - g_Fog.x, 1e-6 );
    else if (g_Fog.w > 1.5)
        fog = exp( -( g_Fog.z * w ) * ( g_Fog.z * w ) );
    else if (g_Fog.w > 0.5)
        fog = exp( -g_Fog.z * w );
    fog = saturate( fog );
    return g_FogMore.x > 1.0 ? pow( fog, g_FogMore.x ) : fog;
}

// A place in a map: xy, z = depth, w = change of the depth per metre of height.
float4 MapPlace( uint map, float3 world, float3 normal, float3 to_sun, float facing )
{
    // Off the surface along its normal: no stripes on slopes the sun only grazes.
    float texel = g_Texel[map];
    float4 at = mul( float4( world + normal * texel * ( 1.0 + 2.0 * saturate( 1.0 - facing ) ), 1.0 ), g_MapOfWorld[map] );
    float per_metre = g_Bias.x / ( at.w * at.w );
    return float4( at.xy / at.w, at.z / at.w - texel * ( 1.0 + g_Bias.w ) * to_sun.y * per_metre, per_metre );
}

// Point i of n, spread evenly over a circle. 'turn': x angle, y 0 ... 1 between the rings of two points.
float2 Disk( int i, float n, float2 turn )
{
    float angle = i * 2.39996323 + turn.x;
    float2 at;
    sincos( angle, at.y, at.x );
    return at * sqrt( ( i + turn.y ) / n );
}

// The graphics card works out 2 x 2 pixels together. Each of the four looks at other points of the same circle (QuadTurn), and
// all four take the mean: four times the looks at the price of one. With an angle of its own for every pixel and no mean, the few
// looks hit a thin rope in one pixel and missed it in the next: the edge of the shadow was made of dots.
float2 QuadTurn( float2 pixel )
{
    float2 quad = floor( pixel * 0.5 ), side = floor( pixel ) - quad * 2.0;
    float number = side.x + 2.0 * side.y; // 0 ... 3
    // The four pictures of the circle lie a quarter turn apart. A little of the turn from quad to quad stays: no rings, no hard steps.
    float own = frac( 52.9829189 * frac( dot( quad, float2( 0.06711056, 0.00583715 ) ) ) );
    return float2( 1.5707963 * ( number + 0.25 * own ), ( number + 0.5 ) * 0.25 );
}

// Not inside of a branch. Only 'share' of the mean: 0 = the own value.
float4 QuadMean( float4 value, float2 pixel, float4 share )
{
    float2 side = 0.5 - 2.0 * frac( floor( pixel ) * 0.5 ); // to the middle: 0.5 left and above, -0.5 right and below
    float4 mean = value + side.x * ddx_fine( value );
    mean += side.y * ddy_fine( mean );
    return lerp( value, mean, share );
}

#define LEAVES_SLICE 4 // first slice of leaves and fences

// How far away (metres along the ray) the things are that stand before the sun around this place; x sum, y number of looks.
// 'plane': height of the surface itself per metre in the map, so it is not taken for a thing before it.
// Leaves and fences: sum of log2( metres + 0.25 ). One look at a tree or a mast far behind a rope else made the edge of the rope wide.
float2 Blockers( float4 at, uint map, uint slice, float2 plane, float reach, float2 turn, int looks, float up )
{
    float2 found = 0.0;
    float size = 1.0 / g_Size.x;
    [loop] for (int i = 0; i < looks; ++i)
    {
        float2 metres = Disk( i, looks, turn ) * reach;
        float2 uv = at.xy + metres * g_Size.x / g_Texel[map];
        if (all( uv == saturate( uv ) ))
        {
            float height = ( at.z - g_Maps.Load( int4( uv * size, slice, 0 ) ) ) / at.w - dot( plane, metres );
            if (height > g_Texel[map])
                found += float2( slice >= LEAVES_SLICE ? log2( height / up + 0.25 ) : height / up, 1.0 );
        }
    }
    return found;
}

float Looks( float4 at, uint map, uint slice, float2 plane, float radius, float2 turn, int looks )
{
    float seen = 0.0;
    [loop] for (int i = 0; i < looks; ++i)
    {
        float2 metres = Disk( i, looks, turn ) * radius;
        seen += g_Maps.SampleCmpLevelZero( g_Compare, float3( at.xy + metres * g_Size.x / g_Texel[map], slice ), at.z - dot( plane, metres ) * at.w );
    }
    return seen / looks;
}

// Looks into the near map: more for ropes and fences, they are only a texel wide.
int NearLooks( uint kind )
{
    return kind == 0 ? 8 : 16;
}

// Blockers for Soft, from both maps.
float2 TrackBlockers( float4 near_at, float4 far_at, uint kind, float use_near, float2 plane, float2 turn, float up )
{
    float2 found = Blockers( far_at, 1, 1 + kind, plane, g_Depth.w, turn, 8, up );
    [branch] if (use_near > 0.0)
        found += Blockers( near_at, 0, kind, plane, 0.15 * g_Depth.w, turn, NearLooks( kind ), up ) * use_near;
    return found;
}

bool AllBlocked( float2 found, uint kind, float use_near )
{
    return found.y >= 7.99 + NearLooks( kind ) * use_near;
}

// The sun as a large lamp: a shadow is sharp where it starts and gets wider with the distance to what casts it.
// x visible share, y distance to what casts the shadow, z half the width of its edge in metres. 'found': TrackBlockers, mean of the quad.
// 'grows': metres to what casts it over which 'least' comes in, 0 = everywhere. 'size': of the sun, width of the edge per metre.
float3 Soft( float2 found, float4 near_at, float4 far_at, uint kind, float use_near, float2 plane, float2 turn, float least, float grows, float size )
{
    if (found.y <= 0.0)
        return float3( 1.0, 0.0, g_Depth.w );
    float away = kind >= LEAVES_SLICE ? exp2( found.x / found.y ) - 0.25 : found.x / found.y;
    if (AllBlocked( found, kind, use_near )) // everything around is in the shadow
        return float3( 0.0, away, g_Depth.w );
    // The track has few corners: a sharp shadow would show them, so its edge never gets sharper than 'least' metres.
    float radius = min( least * saturate( away / max( grows, 1e-3 ) ) + away * size, g_Depth.w );
    // Wide edges come from the coarse map: few looks cover them there.
    float fine = use_near * saturate( 2.0 - radius / ( 3.0 * g_Texel.y ) );
    float seen = 0.0;
    [branch] if (fine > 0.0)
        seen = Looks( near_at, 0, kind, plane, max( radius, g_Bias.w * g_Texel.x ), turn, 16 ) * fine;
    [branch] if (fine < 1.0)
        seen += Looks( far_at, 1, 1 + kind, plane, max( radius, g_Bias.w * g_Texel.y ), turn, 24 ) * ( 1.0 - fine );
    return float3( seen, away, radius );
}

// The same for the cars of one of their maps.
float2 CarBlockers( float4 place, uint map, float2 plane, float2 turn, float up )
{
    if (any( place.xy != saturate( place.xy ) ))
        return 0.0;
    return Blockers( place, map, map, plane, max( g_Contact.w, 2.0 * g_Texel[map] ), turn, 8, up );
}

// x visible share of the sun, y half the width of the edge.
float2 CarShadow( float2 found, float4 place, uint map, float2 plane, float2 turn )
{
    float2 seen = float2( 1.0, 1.0 );
    [branch] if (found.y > 0.0)
    {
        seen.y = max( min( found.x / found.y * g_Contact.z, 1.0 ), g_Bias.w * g_Texel[map] );
        seen.x = Looks( place, map, map, plane, seen.y, turn, 32 );
    }
    return seen;
}

// Crash barriers and fences are among the leaves: thin, close to the ground, their shape is in the texture and not in few corners.
// Up to this distance (metres) from what casts it, the shadow gets sharper and darker than that of a tree.
static const float LOW_THINGS = 8.0;

// What stands before the sun: x rocks and houses, y how far away they are, z leaves, w cars. 'leaves_away': how far away the leaves are.
float4 Shadows( float3 world, float3 normal, float3 to_sun, float facing, float away, bool in_reach, float2 pixel, out float leaves_away )
{
    float4 near_at = mul( float4( world, 1.0 ), g_MapOfWorld[0] );
    float2 edge = abs( near_at.xy / near_at.w * 2.0 - 1.0 );
    float use_near = saturate( ( 1.0 - max( edge.x, edge.y ) ) / 0.15 - 0.05 );
    float2 turn = QuadTurn( pixel );
    float2 plane = -normal.xz * to_sun.y / max( facing, 0.15 );
    float4 near_place = MapPlace( 0, world, normal, to_sun, facing );
    float4 far_place = MapPlace( 1, world, normal, to_sun, facing );
    float4 car_place[2] = { MapPlace( 2, world, normal, to_sun, facing ), MapPlace( 3, world, normal, to_sun, facing ) };
    float4 cars_at = mul( float4( world, 1.0 ), g_MapOfWorld[2] );
    edge = abs( cars_at.xy / cars_at.w * 2.0 - 1.0 );
    float fine = saturate( ( 1.0 - max( edge.x, edge.y ) ) / 0.15 - 0.05 ); // the fine map around the camera, the wide one behind it
    bool cars = in_reach && g_FogMore.z > 0.5;

    // First what stands before the sun: rocks and houses (xy) apart from leaves (zw).
    float4 found = 0.0, cars_found = 0.0;
    [branch] if (in_reach)
    {
        found.xy = TrackBlockers( near_place, far_place, 0, use_near, plane, turn, to_sun.y );
        [branch] if (!AllBlocked( found.xy, 0, use_near ))
            found.zw = TrackBlockers( near_place, far_place, 4, use_near, plane, turn, to_sun.y );
        [branch] if (cars && fine > 0.0)
            cars_found.xy = CarBlockers( car_place[0], 2, plane, turn, to_sun.y );
        [branch] if (cars && fine < 1.0)
            cars_found.zw = CarBlockers( car_place[1], 3, plane, turn, to_sun.y );
    }
    found = QuadMean( found, pixel, 1.0 );
    cars_found = QuadMean( cars_found, pixel, 1.0 );

    // Then the shadows; x visible, y how far away they stand, z width of the edge.
    float3 solid = float3( 1.0, 0.0, g_Depth.w ), leaves = solid;
    float2 car = 1.0;
    [branch] if (in_reach)
    {
        solid = Soft( found.xy, near_place, far_place, 0, use_near, plane, turn, g_FogMore.w, 0.0, g_Depth.z );
        [branch] if (solid.x > 0.0)
            leaves = Soft( found.zw, near_place, far_place, 4, use_near, plane, turn, 0.5 * g_FogMore.w, LOW_THINGS, g_Size.y );
        [branch] if (cars)
            car = lerp( CarShadow( cars_found.zw, car_place[1], 3, plane, turn ), CarShadow( cars_found.xy, car_place[0], 2, plane, turn ), fine );
    }
    // Edges narrower than a few pixels stay as they are, the mean would make steps of 2 pixels in them.
    float wide = max( length( ddx_coarse( world ) ), length( ddy_coarse( world ) ) );
    float4 seen = QuadMean( float4( solid.x, leaves.x, car.x, 0.0 ), pixel, saturate( 0.5 * float4( solid.z, leaves.z, car.y, 0.0 ) / max( wide, 1e-4 ) - 0.5 ) );
    leaves_away = leaves.y;
    return float4( seen.x, solid.y, seen.y, seen.z );
}

// The light with the new shadow against the baked one, as the overlay has it before the fog.
float3 AgainstBaked( float3 colour, float baked, float4 tint, float round_facing, float4 shadows, float reach, float natural, float level )
{
    // The sun this pixel already has in its colour, from the brightness itself.
    float3 sun = g_Sun.rgb * round_facing;
    float shade_level = dot( g_Shade.rgb, 1.0 / 3.0 );
    float sun_level = max( dot( sun, 1.0 / 3.0 ), 1e-3 );
    float has = saturate( ( dot( colour, 1.0 / 3.0 ) - shade_level ) / sun_level );
    // Brighter than the shape of the track explains, under leaves (forest: the crowns are denser than the light under them):
    // the sun gets through here, the baked light wins. Not behind rocks and houses: the baked light has stripes of sun on
    // roads that lie in the shadow of a cliff (coastal), only the shape counts there.
    // What stands far away has wide shadows, and the corners of the track carry those already: there the baked light counts.
    float trust = smoothstep( 25.0, 80.0, shadows.y );
    float rocks = lerp( shadows.x, has, trust );
    float visible = rocks * saturate( shadows.z + max( has - baked, 0.0 ) ) * shadows.w;
    // Darker is safe: what is dark already gets no darker. Brighter only where the shape of the track says that the dark
    // comes from a shadow, not from a dark colour.
    float from = visible < has ? has : min( visible, max( has, baked ) );
    float3 ratio = ( g_Shade.rgb + sun * visible ) / ( g_Shade.rgb + sun * from );
    if (g_Sun.w > 0.5)
        return visible;
    // Under rain clouds no sun: most of the difference between baked sun and baked shadow goes, on the whole track.
    float3 clouds = ( g_Shade.rgb + sun * ( 0.2 + 0.25 * has ) ) / ( g_Shade.rgb + sun * has );
    ratio = 1.0 + ( ratio - 1.0 ) * reach + ( clouds - 1.0 ) * ( 1.0 - g_Shade.w );
    ratio = lerp( 1.0, ratio, natural );
    // Level ground: shade or sun in the mood of the place, nothing of the baked shadows. Far away, where the maps end, the shadow comes from the corners of the track.
    [branch] if (level > 0.0)
    {
        float near_share = g_Shade.w > 0.0 ? reach / g_Shade.w : 0.0;
        float lit = lerp( lerp( 0.3, baked, g_Shade.w ), visible, near_share * g_Shade.w );
        float3 want = ( g_Shade.rgb + sun * lit ) * tint.rgb / max( tint.a, 0.01 );
        ratio = lerp( ratio, want / max( colour, 0.05 ), level * g_FogMore.y * ( 1.0 - trust ) );
    }
    return ratio;
}

float Reach( float away )
{
    return saturate( ( g_Eye.w - away ) / ( 0.25 * g_Eye.w ) ) * g_Shade.w;
}

float4 ReceiverPS( ReceiverOut input ) : SV_Target
{
    float3 normal = normalize( input.m_Normal );
    float3 to_sun = normalize( g_Lamp.xyz - input.m_World );
    float facing = saturate( dot( normal, to_sun ) );
    // Faces that hardly see the sun have none in their colour.
    float3 round_normal = normalize( input.m_Round + normal * 1e-3 );
    float round_facing = saturate( dot( round_normal, to_sun ) );
    float grazing = smoothstep( 0.0, 0.1, facing ) * smoothstep( 0.05, 0.3, round_facing );
    float away = distance( input.m_World, g_Eye.xyz );
    float natural = grazing * input.m_Colour.a * g_Lamp.w;
    float reach = Reach( away );
    // Level ground gets its light anew: the baked one has soft shadows of several lights from different sides, and those
    // stay in the picture next to the sharp ones of the sun.
    float level = smoothstep( 0.75, 0.92, round_normal.y ) * input.m_Tint.a * g_Lamp.w;
    if (max( natural, level ) <= 0.0 || ( reach <= 0.0 && g_Shade.w >= 1.0 && level <= 0.0 ))
        discard;

    float leaves_away;
    float4 shadows = Shadows( input.m_World, normal, to_sun, facing, away, reach > 0.0, input.m_Position.xy, leaves_away );
    float3 ratio = AgainstBaked( input.m_Colour.rgb, input.m_Baked, input.m_Tint, round_facing, shadows, reach, natural, level );
    if (g_Sun.w > 0.5)
        return float4( ratio * 0.5, 1.0 );
    ratio = lerp( 1.0, ratio, FogVisibility( input.m_Depth ) );
    ratio *= min( 1.0, 2.0 / max( max( ratio.r, ratio.g ), max( ratio.b, 1e-3 ) ) ); // twice at most, in the same hue
    return float4( ratio * 0.5, 1.0 ); // the blend state doubles it
}

// ---- The light as a picture ('NewLight'), drawn before the world: rgb light, a = distance along the view ----

struct LightOut
{
    ReceiverOut m_Base;
    float3 m_Uv : TEXCOORD7; // z: how much the triangles around still face the sun, at least
    float4 m_Sky : TEXCOORD8;
    float4 m_Crown : TEXCOORD9;
    float3 m_Corner : TEXCOORD10; // share of each corner of the triangle
    nointerpolation uint m_Lamps : TEXCOORD11;
    float2 m_Place : TEXCOORD12; // in the pictures of the baked light, not above 0 = none
};

// The light worked out by BakeTrack, roots of it, 1 = 2 (TrackBake::LIGHT_RANGE).
Texture2D<float4> g_BakedLight : register( t3 ); // sky, sun thrown back; a: something solid close by stands before the sun
Texture2D<float3> g_BakedLamps : register( t4 ); // lamps thrown back, first rows only
Texture2D<float4> g_BakedShade : register( t5 ); // x what is left of them in corners, y share of the sky; for the night: z light of a sky of 1, w root of that of a sun of 1 thrown back
SamplerState g_BakedSampler : register( s1 );

struct LightPixel
{
    float4 m_Light : SV_Target0;
    float m_Corner : SV_Target1; // light with the shade in corners against that without, for the ambient occlusion of the frame
};

// Lamps in tunnels: place, colour. An entry of the list has the number of the lamp << 21 and how much of it is seen from the
// three corners of the triangle, 7 bits each (TrackGeometry::m_LampList).
struct Lamp
{
    float4 m_Place; // w = 1 / reach^2
    float4 m_Colour;
};
StructuredBuffer<Lamp> g_Lamps : register( t1 );
StructuredBuffer<uint> g_LampList : register( t2 );

float3 LampLight( uint slice, float3 corner, float3 world, float3 normal, bool leaf )
{
    float3 light = 0.0;
    uint first = slice >> 5, number = slice & 31u;
    [loop] for (uint i = 0; i < number; ++i)
    {
        uint entry = g_LampList[first + i];
        Lamp lamp = g_Lamps[entry >> 21];
        float3 to_lamp = lamp.m_Place.xyz - world;
        float square = dot( to_lamp, to_lamp );
        float far = square * lamp.m_Place.w, edge = saturate( 1.0 - far );
        float seen = dot( corner, float3( entry & 127u, ( entry >> 7 ) & 127u, ( entry >> 14 ) & 127u ) ) / 127.0;
        float facing = leaf ? 0.6 : dot( to_lamp, normal ) / sqrt( max( square, 1e-4 ) );
        light += lamp.m_Colour.rgb * ( saturate( ( facing + 0.2 ) / 1.2 ) * edge * edge / ( 1.0 + 4.0 * far ) * seen );
    }
    return light;
}

// In stronger or weaker colours: brightest channel and hue stay, the weakest channel goes down to 0 at most.
float3 MoreColour( float3 light, float power )
{
    float brightest = max( max( light.r, light.g ), max( light.b, 1e-3 ) ), least = min( light.r, min( light.g, light.b ) );
    return brightest - ( brightest - light ) * min( power, brightest / max( brightest - least, 1e-4 ) );
}

// Drawn without an index list: three corners after each other are a triangle.
LightOut LightVS( VertexIn input, uint number : SV_VertexID )
{
    LightOut output;
    output.m_Base = ReceiverVS( input );
    output.m_Uv = float3( input.m_Uv, input.m_Round.w );
    output.m_Sky = input.m_Sky * float4( 1.275, 1.275, 1.275, 1.0 );
    output.m_Crown = input.m_Crown;
    output.m_Corner = float3( number % 3u == 0u, number % 3u == 1u, number % 3u == 2u );
    output.m_Lamps = input.m_Lamps;
    output.m_Place = input.m_Place.x < 1.0 && g_Bake.x + g_Bake.y > 0.0 ? input.m_Place : -1.0;
    return output;
}

// Leaves, first pass: depth of what is not a hole.
void LightHolesPS( LightOut input )
{
    clip( g_Leaves.Sample( g_LeavesSampler, input.m_Uv.xy ).a - 0.5 );
}

// A tree is one or two flat cards. Lit as the round crown they stand for: bright where it faces the sun and the sky, dark on the far
// side and below. x light of the sun, y share of the light from all sides.
float2 CrownLight( float4 crown, float3 world, float3 to_sun )
{
    // The front of the crown, as the eye sees it: bulged out towards it in the middle.
    float3 normal = normalize( crown.xyz + normalize( g_Eye.xyz - world ) * sqrt( saturate( 1.0 - dot( crown.xyz, crown.xyz ) ) ) + float3( 0.0, 1e-3, 0.0 ) );
    float2 light = float2( 0.1 + 1.0 * saturate( ( dot( normal, to_sun ) + 0.35 ) / 1.35 ), lerp( 0.4, 1.05, saturate( normal.y * 0.6 + 0.5 ) ) );
    return lerp( float2( 0.75, 1.0 ), light, saturate( crown.w ) );
}

// Contact shadow: how much of the sky the ground still sees below the cars and in their shadow ('[SunShadows] CarContact'). A car is a
// box with round corners over a gap: below it only a strip of sky through the gap is left. Beside it the wall hides up to half of the
// sky, but that counts only by 'taken', the share of the sun this car takes away here: on ground in the sun it would be a dark halo
// around the whole car. 1 = all.
float CarOpen( float3 world, float3 normal, float taken )
{
    float open = 1.0;
    int number = int( g_Contact.x );
    [branch] if (g_Contact.y > 0.0 && normal.y > 0.2)
    {
        [loop] for (int i = 0; i < number; ++i)
        {
            float4 place = float4( world, 1.0 ), size = g_ContactCars[i * 4 + 3];
            float3 at = float3( dot( place, g_ContactCars[i * 4] ), dot( place, g_ContactCars[i * 4 + 1] ), dot( place, g_ContactCars[i * 4 + 2] ) );
            const float ROUND = 0.4, FAR = 3.0; // metres
            float2 beside = abs( at.xz ) - size.xy;
            [branch] if (max( beside.x, beside.y ) < FAR && abs( at.y ) < 3.0)
            {
                beside += ROUND;
                float off = length( max( beside, 0.0 ) ) + min( max( beside.x, beside.y ), 0.0 ) - ROUND; // below 0 = under the car
                float tall = off > 0.0 ? size.z : size.w;
                float shut = 0.5 - 0.5 * off / sqrt( off * off + tall * tall );
                shut = lerp( smoothstep( 0.0, 0.3, -off ), shut * saturate( FAR - off ), taken );
                // Weaker with the height of a jump, and not on what stands higher than the floor of the car.
                float lift = max( -at.y - 0.1, 0.0 ) * 2.0;
                shut *= saturate( 1.5 - 1.5 * at.y ) / ( 1.0 + lift * lift );
                open *= 1.0 - shut;
            }
        }
        open = lerp( 1.0, pow( max( open, 1e-3 ), g_Contact.y ), saturate( normal.y * 2.0 - 0.4 ) );
    }
    return open;
}

LightPixel LightPS( LightOut whole )
{
    LightPixel output;
    ReceiverOut input = whole.m_Base;
    float3 normal = normalize( input.m_Normal );
    float3 to_sun = normalize( g_Lamp.xyz - input.m_World );
    float away = distance( input.m_World, g_Eye.xyz );
    float reach = Reach( away );
#ifdef LEAVES
    float2 crown = CrownLight( whole.m_Crown, input.m_World, to_sun );
    normal = to_sun;
    float facing = 1.0;
    float round_facing = crown.x;
    float turned = 1.0;
#else
    float facing = saturate( dot( normal, to_sun ) );
    float round_facing = saturate( dot( normalize( input.m_Round + normal * 1e-3 ), to_sun ) );
    // A triangle turned away from the sun lies in its own shadow: the one next to it gets darker towards their edge, else the
    // light would end hard on it.
    float turned = smoothstep( -0.02, 0.14, whole.m_Uv.z );
#endif
    float leaves_away;
    float4 shadows = Shadows( input.m_World, normal, to_sun, facing, away, reach > 0.0 && round_facing > 0.0, input.m_Position.xy, leaves_away );
    // Where the maps end, the shadow comes from the corners (from the shape of the track, not from its colours).
    // Some sun always comes through leaves, not through a crash barrier.
    float through = 0.3 * saturate( leaves_away / LOW_THINGS );
    float visible = lerp( input.m_Baked, shadows.x * lerp( through, 1.0, shadows.z ) * shadows.w * turned, g_Shade.w > 0.0 ? reach / g_Shade.w : 0.0 );
    // The light from all sides: of the corners, or of the picture where there is one.
    float3 around = whole.m_Sky.rgb, lamps_back = 0.0;
    float sky_seen = whole.m_Sky.a, corner = 1.0;
#ifdef LEAVES
    around *= crown.y;
#else
    [branch] if (whole.m_Place.x > 0.0)
    {
        float4 baked = g_BakedLight.SampleLevel( g_BakedSampler, whole.m_Place, 0.0 );
        // At the foot of a wall the wide edge of the shadow would let the sun in from behind it.
        visible *= 1.0 - smoothstep( 0.2, 0.7, baked.a ) * g_Bake.x;
        float3 root = baked.rgb;
        float2 shade = g_BakedShade.SampleLevel( g_BakedSampler, whole.m_Place, 0.0 ).xy;
        around = lerp( around, root * root * 2.0, g_Bake.x );
        sky_seen = lerp( sky_seen, shade.y, g_Bake.x );
        corner = pow( max( shade.x, 0.01 ), g_Bake.y );
        float lamp_row = whole.m_Place.y * g_Bake.z;
        [branch] if (g_Bake.z > 0.0 && lamp_row < 1.0)
        {
            root = g_BakedLamps.SampleLevel( g_BakedSampler, float2( whole.m_Place.x, lamp_row ), 0.0 );
            lamps_back = root * root * 2.0 * g_Bake.x;
        }
    }
    float open = CarOpen( input.m_World, normal, shadows.x * shadows.z * ( 1.0 - shadows.w ) );
    corner *= open;
    sky_seen *= open;
#endif
    // Clouds spread a part of the sun over the whole sky, without its colour.
    float3 spread = dot( g_NewSun.rgb, 1.0 / 3.0 ) * 0.35 * sky_seen;
    float3 light = around * corner + lerp( spread, g_NewSun.rgb * round_facing * visible, g_Shade.w ) + lamps_back * corner;
    [branch] if (whole.m_Lamps != 0u)
#ifdef LEAVES
        light += g_Size.w * LampLight( whole.m_Lamps, whole.m_Corner, input.m_World, normal, true );
#else
        light += g_Size.w * open * LampLight( whole.m_Lamps, whole.m_Corner, input.m_World, normalize( input.m_Round + normal * 1e-3 ), false );
#endif
    // Only the light from all sides has the shade in corners: in the sun and close to a lamp it hardly shows.
    float lost = dot( ( around + lamps_back ) * ( 1.0 - corner ), float3( 0.30, 0.59, 0.11 ) );
    output.m_Corner = saturate( 1.0 - g_NewSun.w * lost / max( dot( light, float3( 0.30, 0.59, 0.11 ) ) + lost, 1e-3 ) );
    // Below roofs ('LampColour'), where no sky is seen.
    light = MoreColour( light, 1.0 + ( g_Size.z - 1.0 ) * saturate( 1.0 - whole.m_Sky.a * 5.0 ) );
    // The brightest spots run softly into white instead of being cut off.
    float brightest = max( max( light.r, light.g ), max( light.b, 1e-3 ) );
    if (brightest > 0.8)
        light *= ( 1.1 - 0.3 * exp( ( 0.8 - brightest ) / 0.3 ) ) / brightest;
    if (g_Sun.w > 0.5)
    {
        output.m_Light = float4( visible * round_facing.xxx, input.m_Depth );
        return output;
    }

    [branch] if (g_NewSun.w < 1.0)
    {
        float3 mixed = input.m_Colour.rgb;
#ifndef LEAVES
        float3 round_normal = normalize( input.m_Round + normal * 1e-3 );
        float grazing = smoothstep( 0.0, 0.1, facing ) * smoothstep( 0.05, 0.3, round_facing );
        float natural = grazing * input.m_Colour.a * g_Lamp.w;
        float level = smoothstep( 0.75, 0.92, round_normal.y ) * input.m_Tint.a * g_Lamp.w;
        if (max( natural, level ) > 0.0)
            mixed *= AgainstBaked( input.m_Colour.rgb, input.m_Baked, input.m_Tint, round_facing, shadows, reach, natural, level );
#endif
        light = lerp( mixed, light, g_NewSun.w );
    }
    output.m_Light = float4( light, input.m_Depth );
    return output;
}

// The night: only the light of the lamps, the scene shader adds it to the dark world. g_Size.w is their strength at night here.
float4 NightPS( LightOut whole ) : SV_Target
{
    ReceiverOut input = whole.m_Base;
    float3 normal = normalize( input.m_Normal );
    float3 light = whole.m_Sky.rgb;
    [branch] if (whole.m_Lamps != 0u)
#ifdef LEAVES
        light += LampLight( whole.m_Lamps, whole.m_Corner, input.m_World, normal, true );
#else
        light += LampLight( whole.m_Lamps, whole.m_Corner, input.m_World, normalize( input.m_Round + normal * 1e-3 ), false );
#endif
    light = MoreColour( light, g_Size.z ) * g_Size.w;
    float brightest = max( max( light.r, light.g ), max( light.b, 1e-3 ) );
    if (brightest > 0.8)
        light *= ( 1.1 - 0.3 * exp( ( 0.8 - brightest ) / 0.3 ) ) / brightest;
    return float4( light, input.m_Depth );
}

// '[BakedLight] Night': the whole light of the track at night in place of its darkened colours: the sky, straight and thrown back, the
// moon, where the sun of the day stands, and (LAMPS, drawn with the corners of the night) the lamps with what is thrown back of them.
LightPixel NightWorldPS( LightOut whole )
{
    LightPixel output;
    ReceiverOut input = whole.m_Base;
    float3 normal = normalize( input.m_Normal );
    float3 to_moon = normalize( g_Lamp.xyz - input.m_World );
    float away = distance( input.m_World, g_Eye.xyz );
    // Of the corners, or of the pictures where there are some.
    float sky = pow( whole.m_Sky.a, 0.6 ), moon_back = 0.15 * whole.m_Sky.a, corner = 1.0, sky_seen = whole.m_Sky.a, shut = 0.0;
#ifdef LAMPS
    float3 lamps_back = whole.m_Sky.rgb;
#endif
#ifndef LEAVES
    [branch] if (whole.m_Place.x > 0.0)
    {
        float4 shade = g_BakedShade.SampleLevel( g_BakedSampler, whole.m_Place, 0.0 );
        shut = smoothstep( 0.2, 0.7, g_BakedLight.SampleLevel( g_BakedSampler, whole.m_Place, 0.0 ).a );
        corner = pow( max( shade.x, 0.01 ), g_Bake.y );
        sky_seen += shade.y;
        sky = shade.z;
        moon_back = shade.w * shade.w;
#ifdef LAMPS
        float lamp_row = whole.m_Place.y * g_Bake.w;
        [branch] if (g_Bake.w > 0.0 && lamp_row < 1.0)
        {
            float3 root = g_BakedLamps.SampleLevel( g_BakedSampler, float2( whole.m_Place.x, lamp_row ), 0.0 );
            lamps_back = root * root * 2.0;
        }
#endif
    }
#endif
    // Deep in a tunnel no moon shines: nothing to look up there.
    bool moonlit = g_Moon.x > 0.0 && sky_seen + input.m_Baked > 0.003;
    float reach = moonlit ? Reach( away ) : 0.0;
#ifdef LEAVES
    // A card of leaves hides a part of its own sky.
    float2 crown = CrownLight( whole.m_Crown, input.m_World, to_moon );
    sky *= 0.65 * crown.y;
    normal = to_moon;
    float facing = 1.0, round_facing = 0.67 * crown.x, turned = 1.0;
#else
    float facing = saturate( dot( normal, to_moon ) );
    float round_facing = saturate( dot( normalize( input.m_Round + normal * 1e-3 ), to_moon ) );
    float turned = smoothstep( -0.02, 0.14, whole.m_Uv.z );
#endif
    float leaves_away;
    float4 shadows = Shadows( input.m_World, normal, to_moon, facing, away, reach > 0.0 && round_facing > 0.0, input.m_Position.xy, leaves_away );
    float through = 0.3 * saturate( leaves_away / LOW_THINGS );
    float visible = lerp( input.m_Baked, shadows.x * lerp( through, 1.0, shadows.z ) * shadows.w * turned, g_Shade.w > 0.0 ? reach / g_Shade.w : 0.0 ) * ( 1.0 - shut );
#ifndef LEAVES
    float under = CarOpen( input.m_World, normal, shadows.x * shadows.z * ( 1.0 - shadows.w ) );
    corner *= under;
#endif

    // The moon comes on top of the sky, which it takes some of its light; in rain clouds there is none. Nowhere quite black: the eyes
    // get used to the dark.
    float moon = g_Moon.x * g_Shade.w;
    float around = lerp( 0.22, 1.0, sky ) * ( 1.0 - 0.5 * moon ) + moon * moon_back * g_Moon.y;
    float open = around * corner + moon * round_facing * visible * g_Moon.y;
    float3 light = g_Night.rgb * open;
    float3 lost = g_Night.rgb * around * ( 1.0 - corner );
    float3 before = input.m_Colour.rgb * g_Night.rgb * g_Moon.z;
#ifdef LAMPS
    float3 lamps = lamps_back * corner, old = whole.m_Sky.rgb;
    [branch] if (whole.m_Lamps != 0u)
    {
#ifdef LEAVES
        float3 straight = LampLight( whole.m_Lamps, whole.m_Corner, input.m_World, normal, true );
#else
        float3 straight = under * LampLight( whole.m_Lamps, whole.m_Corner, input.m_World, normalize( input.m_Round + normal * 1e-3 ), false );
#endif
        lamps += straight;
        old += straight;
    }
    light += MoreColour( lamps, g_Size.z ) * g_Size.w;
    before += MoreColour( old, g_Size.z ) * g_Size.w;
    lost += lamps_back * ( 1.0 - corner ) * g_Size.w;
#endif
    float lost_grey = dot( lost, float3( 0.30, 0.59, 0.11 ) );
    output.m_Corner = saturate( 1.0 - g_Night.w * lost_grey / max( dot( light, float3( 0.30, 0.59, 0.11 ) ) + lost_grey, 1e-3 ) );
    light = lerp( before, light, g_Night.w );
    float brightest = max( max( light.r, light.g ), max( light.b, 1e-3 ) );
    if (brightest > 0.8)
        light *= ( 1.1 - 0.3 * exp( ( 0.8 - brightest ) / 0.3 ) ) / brightest;
    output.m_Light = float4( light, input.m_Depth );
    return output;
}
)hlsl";
}
