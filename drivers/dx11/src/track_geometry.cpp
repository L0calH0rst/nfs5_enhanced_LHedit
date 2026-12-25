#include "track_crowns.h"
#include "track_geometry.h"

#include "track_bake.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstring>
#include <map>
#include <new>
#include <thread>

#include <windows.h>

namespace dx11z
{
    namespace
    {
        struct Entry
        {
            std::uint32_t m_Tag;
            std::uint32_t m_Info;
            std::uint32_t m_Count;
            std::uint32_t m_Offset;
        };
        static_assert( sizeof( Entry ) == 16 );

        constexpr std::uint32_t TAG_TRAK = 0x5472616B, TAG_ARTI = 0x41727469, TAG_CAR = 0x43617220;

        class Reader
        {
        public:
            explicit Reader( const std::uint8_t * file ) : m_File( file ) {}

            const std::uint8_t * Data( const Entry * entry, std::size_t unit = 1 ) const
            {
                const auto offset = static_cast<std::int32_t>(entry->m_Offset);
                if ((entry->m_Info & 2) != 0)
                    return reinterpret_cast<const std::uint8_t *>(entry) + static_cast<std::ptrdiff_t>(offset) * static_cast<std::ptrdiff_t>(unit);
                if (m_File != nullptr)
                    return m_File + entry->m_Offset * unit;
                return reinterpret_cast<const std::uint8_t *>(static_cast<std::uintptr_t>(entry->m_Offset));
            }

            const Entry * Children( const Entry * node ) const
            {
                return reinterpret_cast<const Entry *>(Data( node, 16 )) + (node->m_Info >> 5);
            }

        private:
            const std::uint8_t * m_File;
        };

        // Two letter leaves (vt, uv, df, pr, mt) keep level and number in the lower half of the tag.
        bool IsLeaf( const Entry & entry, char a, char b )
        {
            return (entry.m_Tag >> 16) == (static_cast<std::uint32_t>(a) << 8 | static_cast<std::uint32_t>(b));
        }

        struct Stream
        {
            std::int32_t m_Id;
            std::uint32_t m_Offset;
            std::uint16_t m_Size;
            std::uint16_t m_Slot; // 0 position, 2 texture, 3 colour
            std::int16_t m_Unused;
            std::int16_t m_Index; // index list, -1: one after the other
        };
        static_assert( sizeof( Stream ) == 16 );

        struct Kind
        {
            bool m_Use = false;
            bool m_Opaque = false;
            bool m_Glow = false; // self lit: a window, a lantern
            char m_Image[5] = {};
        };

        // Self lit triangles close to each other: one lamp.
        struct Glow
        {
            std::uint32_t m_Name = 0;
            float m_Area = 0.0f;
            float m_Middle[3] = {}; // times area, as the normal
            float m_Normal[3] = {};
            float m_High = -1e9f;
        };
        void AddGlow( const std::vector<TrackVertex> & corners, const char * image, std::vector<Glow> & glows )
        {
            const std::uint32_t name = static_cast<std::uint32_t>(static_cast<std::uint8_t>(image[0])) << 24 | static_cast<std::uint32_t>(static_cast<std::uint8_t>(image[1])) << 16 |
                static_cast<std::uint32_t>(static_cast<std::uint8_t>(image[2])) << 8 | static_cast<std::uint8_t>(image[3]);
            for (std::size_t i = 0; i + 2 < corners.size(); i += 3)
            {
                const TrackVertex * v = &corners[i];
                float middle[3], e[2][3];
                for (int j = 0; j < 3; ++j)
                {
                    middle[j] = (v[0].m_Position[j] + v[1].m_Position[j] + v[2].m_Position[j]) / 3.0f;
                    e[0][j] = v[1].m_Position[j] - v[0].m_Position[j];
                    e[1][j] = v[2].m_Position[j] - v[0].m_Position[j];
                }
                const float area = 0.5f * std::hypot( e[0][1] * e[1][2] - e[0][2] * e[1][1], e[0][2] * e[1][0] - e[0][0] * e[1][2], e[0][0] * e[1][1] - e[0][1] * e[1][0] );
                Glow * own = nullptr;
                for (Glow & glow : glows)
                    if (glow.m_Name == name && std::hypot( glow.m_Middle[0] / glow.m_Area - middle[0], glow.m_Middle[1] / glow.m_Area - middle[1], glow.m_Middle[2] / glow.m_Area - middle[2] ) < 4.0f)
                    {
                        own = &glow;
                        break;
                    }
                if (own == nullptr)
                {
                    own = &glows.emplace_back();
                    own->m_Name = name;
                }
                own->m_Area += area;
                for (int j = 0; j < 3; ++j)
                {
                    own->m_Middle[j] += area * middle[j];
                    own->m_Normal[j] += area * v[0].m_Normal[j] / 127.0f;
                    own->m_High = std::max( own->m_High, v[j].m_Position[1] );
                }
            }
        }

        // Triangles of one 'pr' entry (streams, index lists, strip, fan of quads or list) from the 'vt', 'uv' and 'df' data.
        struct Streams
        {
            const std::uint8_t * m_At[3] = {};
            std::uint32_t m_Size[3] = {};
        };

        std::uint32_t MaterialOf( const std::uint8_t * data )
        {
            std::uint32_t material = 0;
            std::memcpy( &material, data + 4, 4 );
            return material & 0xFFFF;
        }

        void ReadPrimitive( const std::uint8_t * data, std::uint32_t corners, const Streams & from, std::vector<TrackVertex> & to )
        {
            const auto & at = from.m_At;
            const auto & size = from.m_Size;
            std::uint16_t shape = 0;
            std::uint32_t counts[2] = {};
            std::memcpy( &shape, data, 2 );
            std::memcpy( counts, data + 0x28, 8 );
            if (counts[0] > 8 || counts[1] > 8 || corners > 65536)
                return;
            const auto * streams = reinterpret_cast<const Stream *>(data + 0x30);
            const std::uint8_t * table = data + 0x30 + counts[0] * 16;
            const std::uint8_t * lists = table + counts[1] * 8;

            // Element of a stream at a corner, or false.
            static constexpr std::uint32_t stride[3] = { 16, 8, 4 };
            const Stream * used[3] = {};
            for (std::uint32_t s = 0; s < counts[0]; ++s)
                for (int n = 0; n < 3; ++n)
                    if (streams[s].m_Slot == (n == 0 ? 0 : n + 1))
                        used[n] = &streams[s];
            if (used[0] == nullptr)
                return;
            const auto element = [&]( int n, std::uint32_t corner ) -> const std::uint8_t *
            {
                if (used[n] == nullptr || at[n] == nullptr)
                    return nullptr;
                std::uint32_t index = corner;
                if (used[n]->m_Index >= 0)
                {
                    if (static_cast<std::uint32_t>(used[n]->m_Index) >= counts[1])
                        return nullptr;
                    std::uint32_t offset = 0;
                    std::memcpy( &offset, table + used[n]->m_Index * 8 + 4, 4 );
                    index = lists[offset + corner];
                }
                const std::uint32_t byte = used[n]->m_Offset + index * stride[n];
                return byte + stride[n] <= size[n] ? at[n] + byte : nullptr;
            };

            const auto add = [&]( std::uint32_t a, std::uint32_t b, std::uint32_t c )
            {
                TrackVertex v[3] = {};
                const std::uint32_t corner[3] = { a, b, c };
                for (int n = 0; n < 3; ++n)
                {
                    const std::uint8_t * p = element( 0, corner[n] );
                    const std::uint8_t * t = element( 1, corner[n] );
                    const std::uint8_t * d = element( 2, corner[n] );
                    if (p == nullptr)
                        return;
                    std::memcpy( v[n].m_Position, p, 12 );
                    if (t != nullptr)
                        std::memcpy( v[n].m_Uv, t, 8 );
                    if (d != nullptr)
                        std::memcpy( &v[n].m_Colour, d, 4 );
                }
                float e[2][3], normal[3];
                for (int j = 0; j < 3; ++j)
                {
                    e[0][j] = v[1].m_Position[j] - v[0].m_Position[j];
                    e[1][j] = v[2].m_Position[j] - v[0].m_Position[j];
                }
                // The outside of the track's faces lies opposite to the cross product (roads point up).
                for (int j = 0; j < 3; ++j)
                    normal[j] = e[0][(j + 2) % 3] * e[1][(j + 1) % 3] - e[0][(j + 1) % 3] * e[1][(j + 2) % 3];
                const float length = std::sqrt( normal[0] * normal[0] + normal[1] * normal[1] + normal[2] * normal[2] );
                if (!(length > 1e-6f))
                    return;
                for (TrackVertex & one : v)
                {
                    for (int j = 0; j < 3; ++j)
                        one.m_Normal[j] = static_cast<std::int8_t>(std::lround( normal[j] / length * 127.0f ));
                    one.m_Normal[3] = 127;
                    to.push_back( one );
                }
            };
            if (shape == 1)
            {
                for (std::uint32_t c = 0; c + 2 < corners; ++c)
                    (c & 1) == 0 ? add( c, c + 1, c + 2 ) : add( c + 1, c, c + 2 );
            }
            else if (shape == 4)
            {
                for (std::uint32_t c = 0; c + 3 < corners; c += 4)
                {
                    add( c, c + 1, c + 2 );
                    add( c, c + 2, c + 3 );
                }
            }
            else if (shape == 3)
            {
                for (std::uint32_t c = 0; c + 2 < corners; c += 3)
                    add( c, c + 1, c + 2 );
            }
        }
    }

    // Lights of the track and their colour at night: the light sprites as flare.dat of the game has them (the larger of the two
    // pictures of each), and things with a self lit texture (lit windows, lanterns, neon signs), the colour from the texture.
    struct LampKind
    {
        char m_Name[5];
        float m_Colour[3];
        float m_Reach; // metres, 0 = by its height over the ground
        bool m_Glow; // a texture, not a sprite
    };
    static constexpr LampKind LAMP_KINDS[] =
    {
        { "bldy", { 1.00f, 0.76f, 0.30f }, 0.0f, false }, { "cant", { 1.00f, 0.66f, 0.32f }, 0.0f, false }, { "fred", { 1.00f, 0.05f, 0.02f }, 12.0f, false },
        { "helf", { 1.00f, 0.05f, 0.02f }, 12.0f, false }, { "helr", { 1.00f, 0.05f, 0.02f }, 12.0f, false }, { "helw", { 0.55f, 0.72f, 1.00f }, 0.0f, false },
        { "lmpy", { 1.00f, 0.62f, 0.28f }, 0.0f, false }, { "stry", { 1.00f, 0.64f, 0.30f }, 0.0f, false }, { "swht", { 0.65f, 0.84f, 1.00f }, 0.0f, false },
        { "tunb", { 0.15f, 0.60f, 1.00f }, 0.0f, false }, { "tuno", { 1.00f, 0.50f, 0.08f }, 0.0f, false }, { "tuny", { 1.00f, 0.72f, 0.20f }, 0.0f, false },
        { "arwa", { 1.00f, 0.55f, 0.08f }, 10.0f, false }, { "arwb", { 1.00f, 0.55f, 0.08f }, 10.0f, false }, { "arwc", { 1.00f, 0.55f, 0.08f }, 10.0f, false },
        { "arwd", { 1.00f, 0.55f, 0.08f }, 10.0f, false }, { "arwe", { 1.00f, 0.55f, 0.08f }, 10.0f, false },
        { "ywin", { 0.60f, 0.42f, 0.14f }, 10.0f, true }, { "lamp", { 1.00f, 0.92f, 0.66f }, 0.0f, true }, { "lite", { 1.00f, 0.66f, 0.30f }, 0.0f, true },
        { "lor1", { 0.85f, 0.92f, 1.00f }, 0.0f, true }, { "trl4", { 0.85f, 0.92f, 1.00f }, 0.0f, true }, { "lyte", { 1.00f, 0.80f, 0.45f }, 0.0f, true },
        { "lita", { 1.00f, 0.92f, 0.62f }, 0.0f, true }, { "litb", { 1.00f, 0.92f, 0.62f }, 0.0f, true }, { "litc", { 0.80f, 0.12f, 0.14f }, 9.0f, true },
        { "ns08", { 0.10f, 0.85f, 1.00f }, 10.0f, true }, { "ns09", { 1.00f, 0.10f, 0.08f }, 10.0f, true },
    };
    static const LampKind * KindOfLamp( std::uint32_t name, bool glow )
    {
        // The name of a sprite is stored back to front, that of a texture as it reads.
        const char text[4] = { static_cast<char>(name >> 24), static_cast<char>(name >> 16), static_cast<char>(name >> 8), static_cast<char>(name) };
        for (const LampKind & kind : LAMP_KINDS)
            if (kind.m_Glow == glow && std::memcmp( kind.m_Name, text, 4 ) == 0)
                return &kind;
        return nullptr;
    }

    bool IsNightGlow( std::uint32_t image )
    {
        return KindOfLamp( (image & 0xFFu) << 24 | (image & 0xFF00u) << 8 | (image >> 8 & 0xFF00u) | image >> 24, true ) != nullptr;
    }

    bool ReadTrackGeometry( const std::uint8_t * container, const std::uint8_t * file, TrackGeometry & out )
    {
        out = {};
        const Reader reader( file );
        const auto * root = reinterpret_cast<const Entry *>(container);
        if (root->m_Tag != TAG_TRAK)
            return false;

        // Materials: solid ('Opaque') or with holes ('Normal', 'NormMatState', 'FakeSort'). Left out: water (moving
        // texture), lamps (full light), the painted shadows of the track (S_Normal).
        std::map<std::uint32_t, Kind> kinds;
        const Entry * child = reader.Children( root );
        for (std::uint32_t i = 0; i < root->m_Count; ++i)
        {
            if (!IsLeaf( child[i], 'm', 't' ) || (child[i].m_Info >> 8) < 0x2C)
                continue;
            const std::uint8_t * data = reader.Data( &child[i] );
            char shader[17] = {};
            std::memcpy( shader, data + 0x10, 16 );
            Kind & kind = kinds[child[i].m_Tag & 0xFFFF];
            const bool opaque = std::strcmp( shader, "Opaque" ) == 0;
            kind.m_Use = opaque || std::strcmp( shader, "Normal" ) == 0 || std::strcmp( shader, "NormMatState" ) == 0 ||
                std::strcmp( shader, "FakeSort" ) == 0;
            std::memcpy( kind.m_Image, data + 0x28, 4 );
            kind.m_Opaque = opaque && !IsLeafWall( kind.m_Image );
            std::uint32_t image = 0;
            std::memcpy( &image, data + 0x28, 4 );
            kind.m_Glow = std::memcmp( shader, "FullAmb", 7 ) == 0 && IsNightGlow( image );
        }
        std::vector<Glow> glows;
        std::vector<TrackVertex> shining;

        std::map<std::uint32_t, std::vector<TrackVertex>> parts;
        const Entry * object = reinterpret_cast<const Entry *>(reader.Data( root, 16 ));
        for (std::uint32_t i = 0; i < (root->m_Info >> 5); ++i)
        {
            if (object[i].m_Tag != TAG_ARTI)
                continue;
            const Entry * leaf = reader.Children( &object[i] );
            const Entry * position = nullptr;
            const Entry * texture = nullptr;
            const Entry * colour = nullptr;
            bool placed = false;
            for (std::uint32_t k = 0; k < object[i].m_Count; ++k)
            {
                placed = placed || IsLeaf( leaf[k], 't', 'r' );
                if ((leaf[k].m_Info & 0x98) != 0) // coarser level or a frame of an animation
                    continue;
                if (IsLeaf( leaf[k], 'v', 't' ))
                    position = &leaf[k];
                else if (IsLeaf( leaf[k], 'u', 'v' ))
                    texture = &leaf[k];
                else if (IsLeaf( leaf[k], 'd', 'f' ))
                    colour = &leaf[k];
            }
            for (std::uint32_t k = 0; k < object[i].m_Count && !placed; ++k)
            {
                if (!IsLeaf( leaf[k], 'e', 'f' ) || (leaf[k].m_Info >> 8) < 0x28)
                    continue;
                const std::uint8_t * data = reader.Data( &leaf[k] );
                std::uint32_t kind = 0;
                std::memcpy( &kind, data, 4 );
                if (kind != 2)
                    continue;
                TrackLamp lamp;
                std::memcpy( lamp.m_Position, data + 8, 12 );
                std::memcpy( &lamp.m_Kind, data + 0x24, 4 );
                out.m_Lamps.push_back( lamp );
            }
            if (placed || position == nullptr || colour == nullptr)
                continue;
            const Streams streams = { { reader.Data( position ), texture != nullptr ? reader.Data( texture ) : nullptr, reader.Data( colour ) },
                { position->m_Info >> 8, texture != nullptr ? texture->m_Info >> 8 : 0, colour->m_Info >> 8 } };

            for (std::uint32_t k = 0; k < object[i].m_Count; ++k)
            {
                if (!IsLeaf( leaf[k], 'p', 'r' ) || (leaf[k].m_Info & 0x98) != 0)
                    continue;
                const std::uint8_t * data = reader.Data( &leaf[k] );
                const auto kind = kinds.find( MaterialOf( data ) );
                if (kind != kinds.end() && kind->second.m_Use)
                    ReadPrimitive( data, leaf[k].m_Count, streams, parts[kind->first] );
                else if (kind != kinds.end() && kind->second.m_Glow)
                {
                    shining.clear();
                    ReadPrimitive( data, leaf[k].m_Count, streams, shining );
                    AddGlow( shining, kind->second.m_Image, glows );
                }
            }
        }
        // A light sprite at the same place is the lamp itself.
        const std::size_t sprites = out.m_Lamps.size();
        for (const Glow & glow : glows)
        {
            TrackLamp lamp;
            lamp.m_Kind = glow.m_Name;
            lamp.m_Glow = true;
            float away = 1e9f;
            for (int j = 0; j < 3; ++j)
                lamp.m_Position[j] = glow.m_Middle[j] / glow.m_Area + 0.5f * glow.m_Normal[j] / glow.m_Area;
            if (glow.m_High - lamp.m_Position[1] > 1.5f) // a lantern on a post
                lamp.m_Position[1] = glow.m_High - 0.6f;
            for (std::size_t i = 0; i < sprites; ++i)
            {
                const float * at = out.m_Lamps[i].m_Position;
                away = std::min( away, std::hypot( at[0] - lamp.m_Position[0], at[1] - lamp.m_Position[1], at[2] - lamp.m_Position[2] ) );
            }
            if (away > 3.0f)
                out.m_Lamps.push_back( lamp );
        }

        for (const bool opaque : { true, false })
        {
            for (const auto & part : parts)
            {
                const Kind & kind = kinds[part.first];
                if (kind.m_Opaque != opaque || part.second.empty())
                    continue;
                TrackMaterial material;
                material.m_Id = part.first;
                material.m_First = static_cast<std::uint32_t>(out.m_Vertices.size());
                material.m_Count = static_cast<std::uint32_t>(part.second.size());
                material.m_Opaque = opaque;
                std::memcpy( material.m_Image, kind.m_Image, 5 );
                out.m_Materials.push_back( material );
                out.m_Vertices.insert( out.m_Vertices.end(), part.second.begin(), part.second.end() );
            }
            if (opaque)
                out.m_SolidVertices = static_cast<std::uint32_t>(out.m_Vertices.size());
        }
        return !out.m_Vertices.empty();
    }

    void ReadCarWindows( const std::uint8_t * container, const std::uint8_t * file, std::vector<std::uint32_t> & windows )
    {
        windows.clear();
        const Reader reader( file );
        const auto * root = reinterpret_cast<const Entry *>(container);
        if (root->m_Tag != TAG_CAR)
            return;
        const Entry * child = reader.Children( root );
        for (std::uint32_t i = 0; i < root->m_Count; ++i)
            if (IsLeaf( child[i], 'm', 't' ) && (child[i].m_Info >> 8) >= 0x2C &&
                std::memcmp( reader.Data( &child[i] ) + 0x10, "CarWindow", 10 ) == 0)
                windows.push_back( child[i].m_Tag & 0xFFFF );
    }

    void ReadCarPart( const CarPartSource & part, const std::uint8_t * file, const std::vector<std::uint32_t> & windows, std::vector<TrackVertex> & out )
    {
        const Reader reader( file );
        const auto * node = reinterpret_cast<const Entry *>(part.m_Entry);
        std::uint16_t first = 0, last = 0, level = 0;
        std::memcpy( &first, part.m_Level + 4, 2 );
        std::memcpy( &last, part.m_Level + 6, 2 );
        std::memcpy( &level, part.m_Level + 8, 2 );
        const Entry * leaf = reader.Children( node );
        Streams streams;
        const std::uint8_t * matrix = nullptr;
        for (std::uint32_t k = 0; k < node->m_Count; ++k)
        {
            if ((leaf[k].m_Tag & 0xFFFF) != level)
                continue;
            if (IsLeaf( leaf[k], 'v', 't' ))
            {
                streams.m_At[0] = part.m_Positions != nullptr ? part.m_Positions : reader.Data( &leaf[k] );
                streams.m_Size[0] = leaf[k].m_Count * 16;
            }
            else if (IsLeaf( leaf[k], 't', 'r' ))
                matrix = reader.Data( &leaf[k] );
        }
        if (streams.m_At[0] == nullptr)
            return;

        const std::size_t from = out.size();
        for (std::uint32_t k = 0; k < node->m_Count; ++k)
        {
            const std::uint32_t number = leaf[k].m_Tag & 0xFFFF;
            if (!IsLeaf( leaf[k], 'p', 'r' ) || number < first || number >= last)
                continue;
            const std::uint8_t * data = reader.Data( &leaf[k] );
            if (std::find( windows.begin(), windows.end(), MaterialOf( data ) ) == windows.end())
                ReadPrimitive( data, leaf[k].m_Count, streams, out );
        }
        if (matrix == nullptr)
            return;
        float m[16];
        std::memcpy( m, matrix, sizeof( m ) );
        for (std::size_t i = from; i < out.size(); ++i)
        {
            float p[3];
            for (int j = 0; j < 3; ++j)
                p[j] = out[i].m_Position[j] + part.m_Shift[j];
            for (int j = 0; j < 3; ++j)
                out[i].m_Position[j] = p[0] * m[j] + p[1] * m[4 + j] + p[2] * m[8 + j] + m[12 + j];
        }
    }

    // Normals over the triangles that meet at a corner, up to 50 degrees apart: the light of the track was baked with round hills.
    // w: how much the one of these triangles that is turned away most still faces the sun.
    static void RoundNormals( TrackGeometry & track, const float sun[3], std::size_t start, std::size_t count )
    {
        const auto key = [&]( std::size_t i )
        {
            std::array<int, 3> at = {};
            for (std::size_t j = 0; j < 3; ++j)
                at[j] = static_cast<int>(std::lround( track.m_Vertices[start + i].m_Position[j] * 50.0f ));
            return at;
        };
        std::vector<std::pair<std::array<int, 3>, std::uint32_t>> order( count );
        for (std::size_t i = 0; i < count; ++i)
            order[i] = { key( i ), static_cast<std::uint32_t>(start + i) };
        std::sort( order.begin(), order.end() );
        // The sun stands so far away that its direction is the same everywhere.
        const float far_away = std::max( std::sqrt( sun[0] * sun[0] + sun[1] * sun[1] + sun[2] * sun[2] ), 1.0f );
        const float to_sun[3] = { sun[0] / far_away, sun[1] / far_away, sun[2] / far_away };
        for (std::size_t first = 0; first < count;)
        {
            std::size_t last = first + 1;
            while (last < count && order[last].first == order[first].first)
                ++last;
            for (std::size_t a = first; a < last; ++a)
            {
                TrackVertex & own = track.m_Vertices[order[a].second];
                float sum[3] = {}, least = 127.0f;
                for (std::size_t b = first; b < last; ++b)
                {
                    const std::int8_t * other = track.m_Vertices[order[b].second].m_Normal;
                    if (own.m_Normal[0] * other[0] + own.m_Normal[1] * other[1] + own.m_Normal[2] * other[2] > 0.64f * 127.0f * 127.0f)
                    {
                        for (int j = 0; j < 3; ++j)
                            sum[j] += other[j];
                        least = std::min( least, other[0] * to_sun[0] + other[1] * to_sun[1] + other[2] * to_sun[2] );
                    }
                }
                const float length = std::max( std::sqrt( sum[0] * sum[0] + sum[1] * sum[1] + sum[2] * sum[2] ), 1.0f );
                for (int j = 0; j < 3; ++j)
                    own.m_Round[j] = static_cast<std::int8_t>(std::lround( sum[j] / length * 127.0f ));
                own.m_Round[3] = static_cast<std::int8_t>(std::lround( std::clamp( least, -127.0f, 127.0f ) ));
            }
            first = last;
        }
    }

    bool FitSunLight( TrackGeometry & track, const float sun[3], float cell, SunLight & light )
    {
        RoundNormals( track, sun, 0, track.m_SolidVertices );
        light = {};
        std::memcpy( light.m_Position, sun, sizeof( light.m_Position ) );
        const std::size_t count = track.m_SolidVertices;
        // Leaves count as solid here: measured on all tracks, the baked light has their shadows (forest: fit 0.11 without, 0.35 with).
        const std::size_t casters = track.m_Vertices.size();
        if (count == 0)
            return false;
        double level = 0.0;
        float top = -1e9f;
        for (std::size_t i = 0; i < count; ++i)
        {
            level += track.m_Vertices[i].m_Position[1];
            top = std::max( top, track.m_Vertices[i].m_Position[1] );
        }
        // Metres the sun stands over the ground, the grid lies at this level.
        const float over = sun[1] - static_cast<float>(level / static_cast<double>(count));
        if (sun[1] < top + 20.0f)
            return false;
        // Along the ray down to the level of the grid; 1 / depth stays straight over a triangle, larger = nearer to the sun.
        const auto place = [&]( const float p[3], float q[3] )
        {
            q[2] = over / std::max( sun[1] - p[1], 1.0f );
            q[0] = (p[0] - sun[0]) * q[2] / cell;
            q[1] = (p[2] - sun[2]) * q[2] / cell;
        };

        float low[2] = { 1e9f, 1e9f }, high[2] = { -1e9f, -1e9f };
        for (std::size_t i = 0; i < casters; ++i)
        {
            float q[3];
            place( track.m_Vertices[i].m_Position, q );
            for (int j = 0; j < 2; ++j)
            {
                low[j] = std::min( low[j], q[j] );
                high[j] = std::max( high[j], q[j] );
            }
        }
        const int width = static_cast<int>(high[0] - low[0]) + 4;
        const int height = static_cast<int>(high[1] - low[1]) + 4;
        if (width > 20000 || height > 20000 || static_cast<double>(width) * height > 6e7)
            return false;
        std::vector<float> nearest( static_cast<std::size_t>(width) * static_cast<std::size_t>(height), -1e9f );
        for (std::size_t i = 0; i + 2 < casters; i += 3)
        {
            float q[3][3];
            for (int k = 0; k < 3; ++k)
            {
                place( track.m_Vertices[i + static_cast<std::size_t>(k)].m_Position, q[k] );
                q[k][0] -= low[0] - 1.0f;
                q[k][1] -= low[1] - 1.0f;
            }
            const float area = (q[1][1] - q[2][1]) * (q[0][0] - q[2][0]) + (q[2][0] - q[1][0]) * (q[0][1] - q[2][1]);
            if (std::abs( area ) < 1e-6f)
                continue;
            const int x0 = static_cast<int>(std::min( { q[0][0], q[1][0], q[2][0] } ));
            const int x1 = std::min( static_cast<int>(std::max( { q[0][0], q[1][0], q[2][0] } )) + 1, width - 1 );
            const int y0 = static_cast<int>(std::min( { q[0][1], q[1][1], q[2][1] } ));
            const int y1 = std::min( static_cast<int>(std::max( { q[0][1], q[1][1], q[2][1] } )) + 1, height - 1 );
            for (int y = y0; y <= y1; ++y)
            {
                for (int x = x0; x <= x1; ++x)
                {
                    const float fx = static_cast<float>(x), fy = static_cast<float>(y);
                    const float a = ((q[1][1] - q[2][1]) * (fx - q[2][0]) + (q[2][0] - q[1][0]) * (fy - q[2][1])) / area;
                    const float b = ((q[2][1] - q[0][1]) * (fx - q[2][0]) + (q[0][0] - q[2][0]) * (fy - q[2][1])) / area;
                    if (a < 0.0f || b < 0.0f || a + b > 1.0f)
                        continue;
                    float & at = nearest[static_cast<std::size_t>(y) * static_cast<std::size_t>(width) + static_cast<std::size_t>(x)];
                    at = std::max( at, a * q[0][2] + b * q[1][2] + (1.0f - a - b) * q[2][2] );
                }
            }
        }

        // Corners: how much of the sun they see, and what the fit needs of them.
        struct Sample
        {
            float m_X[3]; // 1, sun x visible, up
            float m_Colour[3];
            float m_Weight;
        };
        std::vector<Sample> samples( count );
        for (std::size_t i = 0; i + 2 < count; i += 3)
        {
            TrackVertex * corner = &track.m_Vertices[i];
            float middle[3];
            for (int j = 0; j < 3; ++j)
                middle[j] = (corner[0].m_Position[j] + corner[1].m_Position[j] + corner[2].m_Position[j]) / 3.0f;
            float e[2][3];
            for (int j = 0; j < 3; ++j)
            {
                e[0][j] = corner[1].m_Position[j] - corner[0].m_Position[j];
                e[1][j] = corner[2].m_Position[j] - corner[0].m_Position[j];
            }
            const float cross[3] = { e[0][1] * e[1][2] - e[0][2] * e[1][1], e[0][2] * e[1][0] - e[0][0] * e[1][2], e[0][0] * e[1][1] - e[0][1] * e[1][0] };
            const double weight = std::min( 0.5 * std::sqrt( static_cast<double>(cross[0] * cross[0] + cross[1] * cross[1] + cross[2] * cross[2]) ), 60.0 );
            for (int k = 0; k < 3; ++k)
            {
                // A little inside the triangle: the corner itself lies on its neighbours.
                float p[3], q[3];
                for (int j = 0; j < 3; ++j)
                    p[j] = corner[k].m_Position[j] + (middle[j] - corner[k].m_Position[j]) * 0.1f;
                place( p, q );
                float s[3];
                for (int j = 0; j < 3; ++j)
                    s[j] = sun[j] - p[j];
                const float range = std::sqrt( s[0] * s[0] + s[1] * s[1] + s[2] * s[2] );
                for (float & one : s)
                    one /= range;
                const float fx = q[0] - low[0] + 1.0f, fy = q[1] - low[1] + 1.0f;
                int seen = 0;
                for (int o = 0; o < 4; ++o)
                {
                    const int x = std::clamp( static_cast<int>(fx) + (o & 1), 0, width - 1 );
                    const int y = std::clamp( static_cast<int>(fy) + (o >> 1), 0, height - 1 );
                    // Metres between the two along the ray.
                    const float at = nearest[static_cast<std::size_t>(y) * static_cast<std::size_t>(width) + static_cast<std::size_t>(x)];
                    seen += at < 0.0f || (1.0f / q[2] - 1.0f / at) * over / std::max( s[1], 0.05f ) <= cell * 0.75f ? 1 : 0;
                }
                corner[k].m_Normal[3] = static_cast<std::int8_t>(seen * 127 / 4);
                const double facing = std::max( 0.0f, (corner[k].m_Round[0] * s[0] + corner[k].m_Round[1] * s[1] + corner[k].m_Round[2] * s[2]) / 127.0f );
                Sample & sample = samples[i + static_cast<std::size_t>(k)];
                sample = { { 1.0f, static_cast<float>(facing * seen / 4.0), corner[k].m_Normal[1] / 127.0f },
                    { (corner[k].m_Colour >> 16 & 255) / 255.0f, (corner[k].m_Colour >> 8 & 255) / 255.0f, (corner[k].m_Colour & 255) / 255.0f },
                    static_cast<float>(weight) };
            }
        }

        // Lamps in tunnels colour corners as well (autobahn): fit, leave out what is far off, fit again.
        double k[3][3] = {}, spread = 1e9;
        for (int round = 0; round < 5; ++round)
        {
            // Least squares per channel over 1, sun x visible, up.
            double m[3][6] = {}, right[3][3] = {}, total[3] = {}, mean[3] = {}, weights = 0.0, errors = 0.0;
            const auto error = [&]( const Sample & sample )
            {
                double sum = 0.0;
                for (int b = 0; b < 3; ++b)
                {
                    const double off = sample.m_Colour[b] - k[b][0] * sample.m_X[0] - k[b][1] * sample.m_X[1] - k[b][2] * sample.m_X[2];
                    sum += off * off;
                }
                return sum;
            };
            const double limit = 4.0 * spread; // two standard deviations
            for (const Sample & sample : samples)
            {
                if (round > 0 && error( sample ) > limit)
                    continue;
                weights += sample.m_Weight;
                for (int a = 0; a < 3; ++a)
                {
                    mean[a] += sample.m_Weight * sample.m_Colour[a];
                    total[a] += sample.m_Weight * sample.m_Colour[a] * sample.m_Colour[a];
                    for (int b = 0; b < 3; ++b)
                    {
                        m[a][b] += sample.m_Weight * sample.m_X[a] * sample.m_X[b];
                        right[a][b] += sample.m_Weight * sample.m_X[a] * sample.m_Colour[b];
                    }
                }
            }
            if (weights <= 0.0)
                return false;
            for (int a = 0; a < 3; ++a)
            {
                m[a][a] += 1e-9;
                for (int b = 0; b < 3; ++b)
                    m[a][3 + b] = right[a][b];
            }
            for (int c = 0; c < 3; ++c)
            {
                int pivot = c;
                for (int r = c + 1; r < 3; ++r)
                    if (std::abs( m[r][c] ) > std::abs( m[pivot][c] ))
                        pivot = r;
                std::swap( m[c], m[pivot] );
                for (int r = 0; r < 3; ++r)
                    if (r != c)
                    {
                        const double f = m[r][c] / m[c][c];
                        for (int j = c; j < 6; ++j)
                            m[r][j] -= f * m[c][j];
                    }
            }
            double explained = 0.0, all = 0.0;
            for (int b = 0; b < 3; ++b)
            {
                for (int a = 0; a < 3; ++a)
                {
                    k[b][a] = m[a][3 + b] / m[a][a];
                    explained += k[b][a] * right[a][b];
                }
                light.m_Shade[b] = static_cast<float>(k[b][0] + 0.5 * k[b][2]);
                light.m_Sun[b] = static_cast<float>(k[b][1]);
                explained -= mean[b] * mean[b] / weights;
                all += total[b] - mean[b] * mean[b] / weights;
            }
            light.m_Fit = static_cast<float>(explained / std::max( all, 1e-9 ));
            for (const Sample & sample : samples)
                if (const double off = error( sample ); round == 0 || off <= limit)
                    errors += sample.m_Weight * off;
            spread = errors / weights;
        }

        // Lamps only count below a roof (tunnels, bridges): the highest solid surface over each cell of 4 metres.
        constexpr float ROOF_CELL = 4.0f;
        float edge[2] = { 1e9f, 1e9f }, end[2] = { -1e9f, -1e9f };
        for (std::size_t i = 0; i < count; ++i)
            for (int j = 0; j < 2; ++j)
            {
                edge[j] = std::min( edge[j], track.m_Vertices[i].m_Position[j * 2] );
                end[j] = std::max( end[j], track.m_Vertices[i].m_Position[j * 2] );
            }
        const int roof_width = std::clamp( static_cast<int>((end[0] - edge[0]) / ROOF_CELL) + 2, 1, 8000 );
        const int roof_height = std::clamp( static_cast<int>((end[1] - edge[1]) / ROOF_CELL) + 2, 1, 8000 );
        std::vector<float> roof( static_cast<std::size_t>(roof_width) * static_cast<std::size_t>(roof_height), -1e9f );
        for (std::size_t i = 0; i + 2 < count; i += 3)
        {
            float q[3][3];
            for (std::size_t c = 0; c < 3; ++c)
            {
                const float * p = track.m_Vertices[i + c].m_Position;
                q[c][0] = (p[0] - edge[0]) / ROOF_CELL;
                q[c][1] = (p[2] - edge[1]) / ROOF_CELL;
                q[c][2] = p[1];
            }
            const float area = (q[1][1] - q[2][1]) * (q[0][0] - q[2][0]) + (q[2][0] - q[1][0]) * (q[0][1] - q[2][1]);
            if (std::abs( area ) < 1e-6f)
                continue;
            for (int y = static_cast<int>(std::min( { q[0][1], q[1][1], q[2][1] } )); y <= std::min( static_cast<int>(std::max( { q[0][1], q[1][1], q[2][1] } )) + 1, roof_height - 1 ); ++y)
                for (int x = static_cast<int>(std::min( { q[0][0], q[1][0], q[2][0] } )); x <= std::min( static_cast<int>(std::max( { q[0][0], q[1][0], q[2][0] } )) + 1, roof_width - 1 ); ++x)
                {
                    const float fx = static_cast<float>(x), fy = static_cast<float>(y);
                    const float a = ((q[1][1] - q[2][1]) * (fx - q[2][0]) + (q[2][0] - q[1][0]) * (fy - q[2][1])) / area;
                    const float b = ((q[2][1] - q[0][1]) * (fx - q[2][0]) + (q[0][0] - q[2][0]) * (fy - q[2][1])) / area;
                    if (a < 0.0f || b < 0.0f || a + b > 1.0f)
                        continue;
                    float & at = roof[static_cast<std::size_t>(y) * static_cast<std::size_t>(roof_width) + static_cast<std::size_t>(x)];
                    at = std::max( at, a * q[0][2] + b * q[1][2] + (1.0f - a - b) * q[2][2] );
                }
        }

        // Share of the sun and the sky in the light of a corner (alpha of the colour): all of it in the open, below a roof
        // from its tint.
        std::vector<std::size_t> ground;
        for (std::size_t i = 0; i < count; ++i)
        {
            const float * place_of = track.m_Vertices[i].m_Position;
            const int cx = static_cast<int>((place_of[0] - edge[0]) / ROOF_CELL), cy = static_cast<int>((place_of[2] - edge[1]) / ROOF_CELL);
            bool covered = true;
            for (int o = 0; o < 4 && covered; ++o)
            {
                const int x = std::clamp( cx + (o & 1), 0, roof_width - 1 ), y = std::clamp( cy + (o >> 1), 0, roof_height - 1 );
                covered = roof[static_cast<std::size_t>(y) * static_cast<std::size_t>(roof_width) + static_cast<std::size_t>(x)] > place_of[1] + 3.0f;
            }
            if (!covered)
            {
                track.m_Vertices[i].m_Colour |= 0xFF000000u;
                if (track.m_Vertices[i].m_Normal[1] > 80)
                    ground.push_back( i );
                continue;
            }
            const float * colour = samples[i].m_Colour;
            const float sum = std::max( colour[0] + colour[1] + colour[2], 0.01f );
            float best = 1.0f;
            for (int step = 0; step <= 8; ++step)
            {
                float mix[3], whole = 0.0f, off = 0.0f;
                for (int b = 0; b < 3; ++b)
                {
                    mix[b] = std::max( light.m_Shade[b] + light.m_Sun[b] * static_cast<float>(step) / 6.0f, 0.0f );
                    whole += mix[b];
                }
                for (int b = 0; b < 3; ++b)
                    off = std::max( off, std::abs( mix[b] / std::max( whole, 0.01f ) - colour[b] / sum ) );
                best = std::min( best, off );
            }
            const float natural = std::clamp( (0.13f - best) / 0.06f, 0.0f, 1.0f );
            track.m_Vertices[i].m_Colour = (track.m_Vertices[i].m_Colour & 0xFFFFFFu) | static_cast<std::uint32_t>(natural * 255.0f) << 24;
        }
        // Level ground: the mean of its baked light over some 50 metres, against what the fit has there on average. Keeps the
        // mood of every place (dusk, snow, warm stretches) but none of the baked shadows.
        constexpr int WIDER = 2; // cells of the roof grid per cell
        constexpr int REACH = 4; // cells to each side, three times
        const int width_of = roof_width / WIDER + 1, height_of = roof_height / WIDER + 1;
        std::vector<std::array<float, 5>> mean_of( static_cast<std::size_t>(width_of) * static_cast<std::size_t>(height_of), std::array<float, 5>{} );
        const auto cell_of = [&]( std::size_t i ) -> std::array<float, 5> &
        {
            const float * p = track.m_Vertices[i].m_Position;
            const int x = std::clamp( static_cast<int>((p[0] - edge[0]) / (ROOF_CELL * WIDER)), 0, width_of - 1 );
            const int y = std::clamp( static_cast<int>((p[2] - edge[1]) / (ROOF_CELL * WIDER)), 0, height_of - 1 );
            return mean_of[static_cast<std::size_t>(y) * static_cast<std::size_t>(width_of) + static_cast<std::size_t>(x)];
        };
        for (const std::size_t i : ground)
        {
            auto & cell_at = cell_of( i );
            const Sample & sample = samples[i];
            for (std::size_t b = 0; b < 3; ++b)
                cell_at[b] += sample.m_Weight * sample.m_Colour[b];
            cell_at[3] += sample.m_Weight * sample.m_X[1];
            cell_at[4] += sample.m_Weight;
        }
        std::vector<std::array<float, 5>> row;
        const auto blur = [&]( std::size_t start, std::size_t step, int length )
        {
            row.assign( static_cast<std::size_t>(length), {} );
            std::array<float, 5> sum = {};
            const auto add = [&]( int at, float sign )
            {
                if (at >= 0 && at < length)
                    for (std::size_t b = 0; b < 5; ++b)
                        sum[b] += sign * mean_of[start + static_cast<std::size_t>(at) * step][b];
            };
            for (int at = 0; at < REACH; ++at)
                add( at, 1.0f );
            for (int at = 0; at < length; ++at)
            {
                add( at + REACH, 1.0f );
                add( at - REACH - 1, -1.0f );
                row[static_cast<std::size_t>(at)] = sum;
            }
            for (int at = 0; at < length; ++at)
                mean_of[start + static_cast<std::size_t>(at) * step] = row[static_cast<std::size_t>(at)];
        };
        for (int round = 0; round < 3; ++round)
        {
            for (int y = 0; y < height_of; ++y)
                blur( static_cast<std::size_t>(y) * static_cast<std::size_t>(width_of), 1, width_of );
            for (int x = 0; x < width_of; ++x)
                blur( static_cast<std::size_t>(x), static_cast<std::size_t>(width_of), height_of );
        }
        for (const std::size_t i : ground)
        {
            const auto & cell_at = cell_of( i );
            if (cell_at[4] < 1.0f)
                continue;
            for (int b = 0; b < 3; ++b)
            {
                const float fitted = std::max( light.m_Shade[b] + light.m_Sun[b] * cell_at[3] / cell_at[4], 0.02f );
                track.m_Vertices[i].m_Tint[b] = static_cast<std::uint8_t>(std::clamp( cell_at[static_cast<std::size_t>(b)] / cell_at[4] / fitted * 100.0f + 0.5f, 0.0f, 255.0f ));
            }
            track.m_Vertices[i].m_Tint[3] = 255;
        }
        return light.m_Sun[0] + light.m_Sun[1] + light.m_Sun[2] > 0.05f;
    }

    // The light of the track anew, nothing of the baked one in it but its mean: a sky over the shape of the track (rays to
    // all sides from every corner), the sun, what the faces throw back of both, and below roofs the lamps (doc/LICHT.md 13).
    bool FitSkyLight( TrackGeometry & track, SunLight & light, TrackSources * sources, const QuietFit * quiet )
    {
        const auto stopped = [quiet] { return quiet != nullptr && quiet->m_Stop.load( std::memory_order_relaxed ); };
        // 'count': corners of the track itself, the copies of what has holes come after them.
        const std::size_t count = track.m_Vertices.size(), solid = track.m_SolidVertices;
        if (solid == 0 || track.m_AsSolid != 0)
            return false;
        const std::size_t all = count + (count - solid);
        track.m_Vertices.resize( all );
        std::copy( track.m_Vertices.begin() + static_cast<std::ptrdiff_t>(solid), track.m_Vertices.begin() + static_cast<std::ptrdiff_t>(count),
            track.m_Vertices.begin() + static_cast<std::ptrdiff_t>(count) );
        track.m_AsSolid = static_cast<std::uint32_t>(count);
        RoundNormals( track, light.m_Position, count, all - count );
        const auto is_leaf = [solid, count]( std::size_t i ) { return i >= solid && i < count; };

        // Triangles by columns of 8 metres.
        constexpr float CELL = 8.0f, REACH = 90.0f;
        constexpr float SCREEN = TrackSources::SCREEN;
        constexpr int LAMP_BOUNCES = 4;
        constexpr float BASE = 0.035f; // below roofs it never gets quite dark: share of the brightness of the sky in the open
        constexpr int BOUNCES = 8; // times the light goes on from face to face: far into a tunnel
        float low[2] = { 1e9f, 1e9f }, high[2] = { -1e9f, -1e9f };
        for (const TrackVertex & v : track.m_Vertices)
            for (int j = 0; j < 2; ++j)
            {
                low[j] = std::min( low[j], v.m_Position[j * 2] );
                high[j] = std::max( high[j], v.m_Position[j * 2] );
            }
        const int width = static_cast<int>((high[0] - low[0]) / CELL) + 1, height = static_cast<int>((high[1] - low[1]) / CELL) + 1;
        if (width > 4000 || height > 4000)
            return false;
        const std::size_t cells = static_cast<std::size_t>(width) * static_cast<std::size_t>(height);
        std::vector<std::uint32_t> first( cells + 1, 0 );
        std::vector<float> top( cells, -1e9f );
        const auto each_cell = [&]( std::size_t i, const auto & what )
        {
            const TrackVertex * v = &track.m_Vertices[i];
            int from[2], to[2];
            for (int j = 0; j < 2; ++j)
            {
                const float a = v[0].m_Position[j * 2], b = v[1].m_Position[j * 2], c = v[2].m_Position[j * 2];
                from[j] = static_cast<int>((std::min( { a, b, c } ) - low[j]) / CELL);
                to[j] = static_cast<int>((std::max( { a, b, c } ) - low[j]) / CELL);
            }
            for (int y = from[1]; y <= to[1]; ++y)
                for (int x = from[0]; x <= to[0]; ++x)
                    what( static_cast<std::size_t>(y) * static_cast<std::size_t>(width) + static_cast<std::size_t>(x) );
        };
        for (std::size_t i = 0; i + 2 < count; i += 3)
        {
            const TrackVertex * v = &track.m_Vertices[i];
            const float highest = std::max( { v[0].m_Position[1], v[1].m_Position[1], v[2].m_Position[1] } );
            each_cell( i, [&]( std::size_t cell ) { ++first[cell + 1]; top[cell] = std::max( top[cell], highest ); } );
        }
        for (std::size_t i = 0; i < cells; ++i)
            first[i + 1] += first[i];
        std::vector<std::uint32_t> list( first[cells] ), next( first.begin(), first.end() - 1 );
        for (std::size_t i = 0; i + 2 < count; i += 3)
            each_cell( i, [&]( std::size_t cell ) { list[next[cell]++] = static_cast<std::uint32_t>(i); } );

        // Trees and bushes among what has holes.
        FindCrowns( track );
        std::vector<char> plant( (count - solid) / 3 );
        for (const TrackMaterial & material : track.m_Materials)
            if (IsPlant( material ))
                std::fill_n( plant.begin() + static_cast<std::ptrdiff_t>((material.m_First - solid) / 3), material.m_Count / 3, char{ 1 } );

        // Along a ray: the first solid face, and the share of the light that gets there through the leaves before it.
        struct Hit
        {
            float m_Share = 1.0f;
            float m_Away = 0.0f;
            float m_Across[2] = {}; // where on the triangle
            std::uint32_t m_Triangle = 0xFFFFFFFF; // its first corner, all ones: none
        };
        const auto trace = [&]( const float o[3], const float d[3], float reach )
        {
            Hit found;
            if (stopped()) // the rest is worth nothing any more, but quickly done
                return found;
            float t = 0.0f;
            int cell[2], step[2];
            float next_t[2], per_cell[2];
            for (int j = 0; j < 2; ++j)
            {
                const float at = (o[j * 2] - low[j]) / CELL, along = d[j * 2] / CELL;
                cell[j] = static_cast<int>(std::floor( at ));
                step[j] = along >= 0.0f ? 1 : -1;
                per_cell[j] = std::abs( along ) > 1e-7f ? 1.0f / std::abs( along ) : 1e9f;
                next_t[j] = (along >= 0.0f ? static_cast<float>(cell[j]) + 1.0f - at : at - static_cast<float>(cell[j])) * per_cell[j];
            }
            while (t < reach && cell[0] >= 0 && cell[1] >= 0 && cell[0] < width && cell[1] < height)
            {
                const std::size_t here = static_cast<std::size_t>(cell[1]) * static_cast<std::size_t>(width) + static_cast<std::size_t>(cell[0]);
                const float leave = std::min( { next_t[0], next_t[1], reach } );
                float nearest = leave, leaves[8], lets_through[8];
                int cards = 0;
                if (o[1] + std::min( d[1] * t, d[1] * leave ) < top[here])
                    for (std::uint32_t k = first[here]; k < first[here + 1]; ++k)
                    {
                        const std::uint32_t i = list[k];
                        const float * a = track.m_Vertices[i].m_Position;
                        const float * b = track.m_Vertices[i + 1].m_Position;
                        const float * c = track.m_Vertices[i + 2].m_Position;
                        const float e[3] = { b[0] - a[0], b[1] - a[1], b[2] - a[2] }, f[3] = { c[0] - a[0], c[1] - a[1], c[2] - a[2] };
                        const float p[3] = { d[1] * f[2] - d[2] * f[1], d[2] * f[0] - d[0] * f[2], d[0] * f[1] - d[1] * f[0] };
                        const float det = e[0] * p[0] + e[1] * p[1] + e[2] * p[2];
                        if (std::abs( det ) < 1e-7f)
                            continue;
                        const float s[3] = { o[0] - a[0], o[1] - a[1], o[2] - a[2] };
                        const float u = (s[0] * p[0] + s[1] * p[1] + s[2] * p[2]) / det;
                        if (u < 0.0f || u > 1.0f)
                            continue;
                        const float q[3] = { s[1] * e[2] - s[2] * e[1], s[2] * e[0] - s[0] * e[2], s[0] * e[1] - s[1] * e[0] };
                        const float v = (d[0] * q[0] + d[1] * q[1] + d[2] * q[2]) / det;
                        if (v < 0.0f || u + v > 1.0f)
                            continue;
                        const float hit = (f[0] * q[0] + f[1] * q[1] + f[2] * q[2]) / det;
                        if (hit < 0.25f || hit < t || hit >= nearest) // each hit counts in one column only
                            continue;
                        if (i >= solid)
                        {
                            if (cards < 8)
                            {
                                leaves[cards] = hit;
                                lets_through[cards++] = plant[(i - solid) / 3] != 0 ? THROUGH_CROWN : THROUGH_FENCE;
                            }
                            continue;
                        }
                        nearest = hit;
                        found.m_Triangle = i;
                        found.m_Away = hit;
                        found.m_Across[0] = u;
                        found.m_Across[1] = v;
                    }
                for (int k = 0; k < cards; ++k)
                    if (leaves[k] < nearest)
                        found.m_Share *= lets_through[k]; // its holes are not looked up
                if (found.m_Triangle != 0xFFFFFFFF)
                    return found;
                t = leave;
                const int j = next_t[0] < next_t[1] ? 0 : 1;
                cell[j] += step[j];
                next_t[j] += per_cell[j];
                if (found.m_Share < 0.05f)
                {
                    found.m_Share = 0.0f;
                    return found;
                }
            }
            return found;
        };
        // Share of the light that comes through from a direction: 0 behind something solid, less behind each layer of leaves.
        const auto through = [&trace]( const float o[3], const float d[3], float reach )
        {
            const Hit hit = trace( o, d, reach );
            return hit.m_Triangle != 0xFFFFFFFF ? 0.0f : hit.m_Share;
        };

        // Rays: one up, eight half way, eight low. The weight is the part of the sky each stands for.
        struct Ray
        {
            float m_To[3];
            float m_Weight;
        };
        std::array<Ray, 17> rays = {};
        rays[0] = { { 0.0f, 1.0f, 0.0f }, 0.10f };
        for (int i = 0; i < 16; ++i)
        {
            const bool lower = i >= 8;
            const float rise = lower ? 0.27f : 0.86f, turn = (static_cast<float>(i & 7) + (lower ? 0.5f : 0.0f)) * 0.7853982f;
            rays[static_cast<std::size_t>(i) + 1] = { { std::cos( rise ) * std::sin( turn ), std::sin( rise ), std::cos( rise ) * std::cos( turn ) },
                (lower ? 0.50f : 0.40f) / 8.0f };
        }
        float flat = 0.0f;
        for (const Ray & ray : rays)
            flat += ray.m_Weight * ray.m_To[1];
        // Below roofs the sky is a small spot at the end of the tunnel: many rays, spread evenly over all directions.
        std::vector<Ray> fine( 320 );
        for (std::size_t i = 0; i < fine.size(); ++i)
        {
            const float rise = 1.0f - (2.0f * static_cast<float>(i) + 1.0f) / static_cast<float>(fine.size()), round = std::sqrt( 1.0f - rise * rise );
            const float turn = static_cast<float>(i) * 2.39996323f;
            fine[i] = { { round * std::sin( turn ), rise, round * std::cos( turn ) }, 1.0f };
        }

        // Corners at one place with one normal share their rays.
        struct Place
        {
            std::uint64_t m_Key;
            std::uint32_t m_Corner;
        };
        std::vector<Place> places( all );
        for (std::size_t i = 0; i < all; ++i)
        {
            const TrackVertex & v = track.m_Vertices[i];
            std::uint64_t key = i < solid ? 1u : i < count ? 0u : 2u;
            const auto mix = [&key]( std::int64_t value ) { key = (key ^ static_cast<std::uint64_t>(value)) * 1099511628211ull; key ^= key >> 29; };
            for (const float p : v.m_Position)
                mix( std::lround( p * 50.0f ) );
            if (!is_leaf( i ))
                for (int j = 0; j < 3; ++j)
                    mix( std::lround( v.m_Round[j] / 12.0f ) );
            places[i] = { key, static_cast<std::uint32_t>(i) };
        }
        std::sort( places.begin(), places.end(), []( const Place & a, const Place & b ) { return a.m_Key != b.m_Key ? a.m_Key < b.m_Key : a.m_Corner < b.m_Corner; } );
        std::vector<std::uint32_t> groups;
        for (std::size_t i = 0; i < all; ++i)
            if (i == 0 || places[i].m_Key != places[i - 1].m_Key)
                groups.push_back( static_cast<std::uint32_t>(i) );
        const std::size_t unique = groups.size();
        std::vector<std::uint32_t> group_of( all );
        for (std::size_t g = 0; g < unique; ++g)
            for (std::size_t i = groups[g]; i < (g + 1 < unique ? groups[g + 1] : all); ++i)
                group_of[places[i].m_Corner] = static_cast<std::uint32_t>(g);
        groups.push_back( static_cast<std::uint32_t>(all) );

        struct Seen
        {
            float m_Sky = 0.0f; // light of the whole sky on this corner, 1 on open level ground
            float m_Open = 0.0f; // share of the directions before it that are free
        };
        std::vector<Seen> seen( all );
        // What a corner gets from the faces around it: links to corners there. 'All ones' as the corner is ground far away.
        struct Link
        {
            std::uint32_t m_From;
            float m_Weight;
        };
        constexpr std::uint32_t FAR_GROUND = 0xFFFFFFFF;
        struct Links
        {
            std::size_t m_First = 0;
            std::vector<std::uint32_t> m_Ends;
            std::vector<Link> m_All;
        };
        const std::size_t workers = quiet != nullptr ? static_cast<std::size_t>(std::clamp( quiet->m_Threads, 1, 10 )) : std::clamp<std::size_t>( std::thread::hardware_concurrency() / 2, 1, 10 );
        const auto on_threads = [&]( std::size_t number, const auto & what )
        {
            // Out of memory on one of the threads: an exception that leaves a thread ends the game, so it is passed on from here.
            std::atomic<bool> failed = false;
            const auto part = [&]( std::size_t i )
            {
                if (quiet != nullptr)
                    ::SetThreadPriority( ::GetCurrentThread(), THREAD_PRIORITY_LOWEST );
                try
                {
                    what( i, number * i / workers, number * (i + 1) / workers );
                }
                catch (const std::exception &)
                {
                    failed = true;
                }
            };
            std::vector<std::thread> threads;
            std::size_t started = 1;
            try
            {
                for (; started < workers; ++started)
                    threads.emplace_back( part, started );
            }
            catch (const std::exception &) // no room for more threads: their parts are done here
            {
            }
            part( 0 );
            for (std::size_t i = started; i < workers; ++i)
                part( i );
            for (std::thread & one : threads)
                one.join();
            if (failed)
                throw std::bad_alloc();
        };
        // Where the rays of a corner start, a little off its face, and the direction it looks to.
        const auto eye_of = [&]( std::size_t corner, float o[3], float normal[3] )
        {
            const TrackVertex & v = track.m_Vertices[corner];
            const TrackVertex * triangle = &track.m_Vertices[corner / 3 * 3];
            const bool leaf = is_leaf( corner );
            for (int j = 0; j < 3; ++j)
            {
                normal[j] = leaf ? (j == 1 ? 1.0f : 0.0f) : v.m_Round[j] / 127.0f;
                const float middle = (triangle[0].m_Position[j] + triangle[1].m_Position[j] + triangle[2].m_Position[j]) / 3.0f;
                o[j] = v.m_Position[j] + (middle - v.m_Position[j]) * 0.08f + (leaf ? 0.0f : 0.12f * v.m_Normal[j] / 127.0f + 0.08f * normal[j]);
            }
        };
        // One of the three corners around a hit, by chance: on the mean that is the light at that place.
        const auto corner_at = [&]( const Hit & hit, std::uint32_t chance )
        {
            const float pick = static_cast<float>((chance * 2654435761u) >> 8) / 16777216.0f;
            return hit.m_Triangle + (pick < hit.m_Across[0] ? 1u : pick < hit.m_Across[0] + hit.m_Across[1] ? 2u : 0u);
        };
        std::vector<Links> links( workers );
        std::vector<float> direct( unique ); // light of the sky, 1 = under the whole of it
        const auto look = [&]( std::size_t worker, std::size_t from, std::size_t to )
        {
            Links & mine = links[worker];
            mine.m_First = from;
            mine.m_Ends.reserve( to - from );
            mine.m_All.reserve( (to - from) * 14 );
            for (std::size_t g = from; g < to; ++g)
            {
                const std::size_t corner = places[groups[g]].m_Corner;
                TrackVertex & v = track.m_Vertices[corner];
                const bool leaf = is_leaf( corner );
                float normal[3], o[3];
                eye_of( corner, o, normal );
                Seen one;
                float whole = 0.0f, facing_all = 0.0f, sky_part = 0.0f;
                const std::size_t start = mine.m_All.size();
                const auto shoot = [&]( const float to_sky[3], float weight, float reach, std::uint32_t number )
                {
                    const float facing = normal[0] * to_sky[0] + normal[1] * to_sky[1] + normal[2] * to_sky[2];
                    if (facing <= 0.02f)
                        return 0.0f;
                    const Hit hit = trace( o, to_sky, reach );
                    const float part = weight * facing;
                    facing_all += part;
                    if (hit.m_Triangle == 0xFFFFFFFF)
                    {
                        if (to_sky[1] > 0.0f)
                            sky_part += part * hit.m_Share;
                        else
                            mine.m_All.push_back( { FAR_GROUND, part * hit.m_Share } );
                        return hit.m_Share;
                    }
                    const std::int8_t * face = track.m_Vertices[hit.m_Triangle].m_Normal;
                    if (face[0] * to_sky[0] + face[1] * to_sky[1] + face[2] * to_sky[2] < 0.0f && hit.m_Share > 0.05f) // not the back of a face
                        mine.m_All.push_back( { group_of[corner_at( hit, number + static_cast<std::uint32_t>(g) * 37u )], part * hit.m_Share } );
                    return 0.0f;
                };
                std::uint32_t number = 0;
                for (const Ray & ray : rays)
                {
                    const float facing = normal[0] * ray.m_To[0] + normal[1] * ray.m_To[1] + normal[2] * ray.m_To[2];
                    const float share = ray.m_Weight * shoot( ray.m_To, ray.m_Weight, REACH, number++ );
                    if (facing <= 0.02f)
                        continue;
                    one.m_Sky += share * facing;
                    one.m_Open += share;
                    whole += ray.m_Weight;
                }
                one.m_Sky /= flat;
                one.m_Open /= std::max( whole, 1e-3f );
                if (one.m_Open < 0.35f && corner < solid)
                {
                    mine.m_All.resize( start );
                    facing_all = sky_part = 0.0f;
                    for (const Ray & ray : fine)
                        shoot( ray.m_To, 1.0f, 300.0f, number++ );
                }
                else if (!leaf)
                    for (const Ray & ray : rays)
                    {
                        const float down[3] = { ray.m_To[0], -ray.m_To[1], ray.m_To[2] };
                        shoot( down, ray.m_Weight, REACH, number++ );
                    }
                facing_all = std::max( facing_all, 1e-3f );
                direct[g] = sky_part / facing_all;
                for (std::size_t i = start; i < mine.m_All.size(); ++i)
                    mine.m_All[i].m_Weight /= facing_all;
                mine.m_Ends.push_back( static_cast<std::uint32_t>(mine.m_All.size()) );

                std::int8_t sun_seen = 127;
                if (corner >= solid)
                {
                    // Where the maps end the shadow of hills on trees comes from here.
                    float to_sun[3], length = 0.0f;
                    for (int j = 0; j < 3; ++j)
                    {
                        to_sun[j] = light.m_Position[j] - v.m_Position[j];
                        length += to_sun[j] * to_sun[j];
                    }
                    for (float & x : to_sun)
                        x /= std::sqrt( length );
                    sun_seen = static_cast<std::int8_t>(127.0f * through( o, to_sun, 250.0f ));
                }
                for (std::size_t i = groups[g]; i < groups[g + 1]; ++i)
                {
                    seen[places[i].m_Corner] = one;
                    if (corner >= solid)
                        track.m_Vertices[places[i].m_Corner].m_Normal[3] = sun_seen;
                }
            }
        };
        on_threads( unique, look );

        // How much of the light on it a corner throws back, per channel.
        std::vector<std::array<float, 3>> albedo( unique );
        for (const TrackMaterial & material : track.m_Materials)
            for (std::size_t i = material.m_First; i < static_cast<std::size_t>(material.m_First) + material.m_Count; ++i)
                albedo[group_of[i]] = { material.m_Albedo[0], material.m_Albedo[1], material.m_Albedo[2] };
        // Light goes round: 'light_of' starts as what comes straight from a source and gets what the faces around throw back.
        using Light3 = std::array<float, 3>;
        const auto throw_back = [&]( const std::vector<Light3> & source, const Light3 & far_ground, int times )
        {
            std::vector<Light3> now = source, next_light( unique );
            for (int round = 0; round < times; ++round)
            {
                on_threads( workers, [&]( std::size_t, std::size_t from, std::size_t to )
                {
                    for (std::size_t w = from; w < to; ++w)
                    {
                        std::size_t at = 0;
                        for (std::size_t k = 0; k < links[w].m_Ends.size(); ++k)
                        {
                            const std::size_t g = links[w].m_First + k;
                            Light3 sum = source[g];
                            for (; at < links[w].m_Ends[k]; ++at)
                            {
                                const Link & link = links[w].m_All[at];
                                for (std::size_t b = 0; b < 3; ++b)
                                    sum[b] += link.m_Weight * (link.m_From == FAR_GROUND ? far_ground[b] : albedo[link.m_From][b] * now[link.m_From][b]);
                            }
                            next_light[g] = sum;
                        }
                    }
                } );
                now.swap( next_light );
            }
            return now;
        };

        // The sun on a corner, straight.
        const auto sun_on = [&]( std::size_t i )
        {
            const TrackVertex & v = track.m_Vertices[i];
            float to_sun[3], length = 0.0f, facing = 0.0f;
            for (int j = 0; j < 3; ++j)
            {
                to_sun[j] = light.m_Position[j] - v.m_Position[j];
                length += to_sun[j] * to_sun[j];
                facing += to_sun[j] * v.m_Round[j] / 127.0f;
            }
            return std::max( facing / std::sqrt( length ), 0.0f ) * v.m_Normal[3] / 127.0f;
        };
        // What sky and sun give a corner by way of the faces around it; each for a source of 1.
        const Light3 no_light = {};
        std::vector<Light3> from_sky( unique ), from_sun( unique );
        for (std::size_t g = 0; g < unique; ++g)
        {
            const std::size_t corner = places[groups[g]].m_Corner;
            from_sky[g].fill( direct[g] );
            from_sun[g].fill( is_leaf( corner ) ? 0.3f * track.m_Vertices[corner].m_Normal[3] / 127.0f : sun_on( corner ) );
        }
        const float high_sun = light.m_Position[1] / std::hypot( light.m_Position[0], light.m_Position[1], light.m_Position[2] );
        from_sky = throw_back( from_sky, { 0.35f, 0.35f, 0.35f }, BOUNCES );
        {
            const std::vector<Light3> straight = from_sun;
            from_sun = throw_back( straight, { 0.35f * high_sun, 0.35f * high_sun, 0.35f * high_sun }, BOUNCES );
            for (std::size_t g = 0; g < unique; ++g)
                for (std::size_t b = 0; b < 3; ++b)
                    from_sun[g][b] = std::max( from_sun[g][b] - straight[g][b], 0.0f );
        }
        // What the sky gives a corner, and the sun straight and by way of the faces around.
        const auto parts = [&]( std::size_t i, float sky[3], float sun[3] )
        {
            const std::uint32_t g = group_of[i];
            // Leaves as LightPS has them: from all sides.
            const float straight = is_leaf( i ) ? 0.75f * (0.3f + 0.7f * track.m_Vertices[i].m_Normal[3] / 127.0f) : sun_on( i );
            for (std::size_t b = 0; b < 3; ++b)
            {
                // The game multiplies colours made for the screen: there half the light is not half as bright.
                sky[b] = std::pow( from_sky[g][b], SCREEN );
                sun[b] = straight + from_sun[g][b];
            }
        };

        // How bright both are. The sun as FitSunLight found it: a fit of sun and sky together makes the sun too weak, its baked
        // shadows never lie quite where the shape of the track puts them. The sky then so that the mean brightness of all solid
        // faces in the open stays that of the baked light, per channel; level ground counts three times, one looks at the road.
        double sums[2][3] = {}, colours[3] = {};
        for (std::size_t i = 0; i < solid; ++i)
        {
            const TrackVertex & v = track.m_Vertices[i];
            if (seen[i].m_Open < 0.4f || (v.m_Colour >> 24) < 200)
                continue;
            const TrackVertex * t = &track.m_Vertices[i / 3 * 3];
            float e[2][3];
            for (int j = 0; j < 3; ++j)
            {
                e[0][j] = t[1].m_Position[j] - t[0].m_Position[j];
                e[1][j] = t[2].m_Position[j] - t[0].m_Position[j];
            }
            const float cross[3] = { e[0][1] * e[1][2] - e[0][2] * e[1][1], e[0][2] * e[1][0] - e[0][0] * e[1][2], e[0][0] * e[1][1] - e[0][1] * e[1][0] };
            const double weight = std::min( 0.5f * std::sqrt( cross[0] * cross[0] + cross[1] * cross[1] + cross[2] * cross[2] ), 60.0f ) * (v.m_Normal[1] > 90 ? 3.0f : 1.0f);
            float sky[3], sun[3];
            parts( i, sky, sun );
            for (int b = 0; b < 3; ++b)
            {
                sums[0][b] += weight * sky[b];
                sums[1][b] += weight * sun[b];
                colours[b] += weight * (v.m_Colour >> (16 - 8 * b) & 255) / 255.0;
            }
        }
        if (sums[0][0] <= 0.0)
            return false;
        for (int b = 0; b < 3; ++b)
        {
            light.m_NewSun[b] = std::max( light.m_Sun[b], 0.0f );
            light.m_NewSky[b] = static_cast<float>(std::max( (colours[b] - light.m_NewSun[b] * sums[1][b]) / std::max( sums[0][b], 1e-6 ), 0.1 ));
        }

        // Below a roof: hardly anything free before it, and most of what is around as well. An overhang or a crease of a rock in the
        // open sees little too, but it is no tunnel.
        const auto shut_in = [&]( std::size_t i ) { return std::clamp( 1.0f - seen[i].m_Open / 0.35f, 0.0f, 1.0f ); };
        std::vector<float> roofed( cells );
        const auto roof_cell = [&]( std::size_t i, int j ) { return std::clamp( static_cast<int>((track.m_Vertices[i].m_Position[j * 2] - low[j]) / CELL), 0, (j == 0 ? width : height) - 1 ); };
        {
            std::vector<std::array<float, 2>> shut( cells ); // corners that see little, all corners
            for (std::size_t g = 0; g < unique; ++g)
                if (const std::size_t corner = places[groups[g]].m_Corner; corner < solid)
                {
                    auto & cell = shut[static_cast<std::size_t>(roof_cell( corner, 1 )) * static_cast<std::size_t>(width) + static_cast<std::size_t>(roof_cell( corner, 0 ))];
                    cell[0] += shut_in( corner );
                    cell[1] += 1.0f;
                }
            for (int y = 0; y < height; ++y)
                for (int x = 0; x < width; ++x)
                {
                    float sum[2] = {};
                    for (int v = std::max( y - 2, 0 ); v <= std::min( y + 2, height - 1 ); ++v)
                        for (int u = std::max( x - 2, 0 ); u <= std::min( x + 2, width - 1 ); ++u)
                            for (std::size_t n = 0; n < 2; ++n)
                                sum[n] += shut[static_cast<std::size_t>(v) * static_cast<std::size_t>(width) + static_cast<std::size_t>(u)][n];
                    roofed[static_cast<std::size_t>(y) * static_cast<std::size_t>(width) + static_cast<std::size_t>(x)] = std::clamp( (sum[0] / std::max( sum[1], 6.0f ) - 0.15f) / 0.2f, 0.0f, 1.0f );
                }
        }
        const auto lamp_share = [&]( std::size_t i )
        {
            return shut_in( i ) * roofed[static_cast<std::size_t>(roof_cell( i, 1 )) * static_cast<std::size_t>(width) + static_cast<std::size_t>(roof_cell( i, 0 ))];
        };
        // Lamps. Only those below roofs: outside they are not lit by day.
        // Two at one place (one sprite for each direction) are one.
        std::vector<std::uint32_t> lit;
        {
            std::vector<std::array<float, 2>> roof( track.m_Lamps.size() );
            for (std::size_t g = 0; g < unique; ++g)
            {
                const std::size_t corner = places[groups[g]].m_Corner;
                if (corner >= solid)
                    continue;
                const float * p = track.m_Vertices[corner].m_Position;
                for (std::size_t l = 0; l < track.m_Lamps.size(); ++l)
                {
                    const float * at = track.m_Lamps[l].m_Position;
                    const float d[3] = { at[0] - p[0], at[1] - p[1], at[2] - p[2] };
                    if (d[0] * d[0] + d[1] * d[1] + d[2] * d[2] < 144.0f)
                    {
                        roof[l][0] += lamp_share( corner );
                        roof[l][1] += 1.0f;
                    }
                }
            }
            // The corners around are not enough: those of a hill over a wide tunnel lie in the open. So the lamp looks up as well, slanting
            // and from a metre below, past its own housing.
            const auto covered = [&]( const float * at )
            {
                constexpr int RAYS = 32;
                const float from[3] = { at[0], at[1] - 1.0f, at[2] };
                int stopped = 0;
                for (int k = 0; k < RAYS; ++k)
                {
                    const float turn = static_cast<float>(k) * 2.39996323f, up = 0.30f + 0.45f * static_cast<float>(k) / static_cast<float>(RAYS), flat = std::sqrt( 1.0f - up * up );
                    const float to[3] = { flat * std::cos( turn ), up, flat * std::sin( turn ) };
                    stopped += trace( from, to, 45.0f ).m_Triangle != 0xFFFFFFFF ? 1 : 0;
                }
                return stopped >= RAYS * 7 / 8;
            };
            for (std::size_t l = 0; l < track.m_Lamps.size() && l < 2048; ++l)
            {
                const float * at = track.m_Lamps[l].m_Position;
                const bool twice = std::any_of( lit.begin(), lit.end(), [&]( std::uint32_t other )
                {
                    const float * p = track.m_Lamps[other].m_Position;
                    return std::hypot( at[0] - p[0], at[1] - p[1], at[2] - p[2] ) < 1.0f;
                } );
                if (!track.m_Lamps[l].m_Glow && !twice && ((roof[l][1] >= 6.0f && roof[l][0] > 0.6f * roof[l][1]) || covered( at )))
                    lit.push_back( static_cast<std::uint32_t>(l) );
            }
        }
        // High lamps are made for the whole road below.
        const auto by_height = [&]( TrackLamp & lamp, float least )
        {
            const float down[3] = { 0.02f, -1.0f, 0.01f };
            const Hit ground = trace( lamp.m_Position, down, 20.0f );
            lamp.m_Reach = std::clamp( 2.8f * (ground.m_Triangle != 0xFFFFFFFF ? ground.m_Away : 10.0f), least, 45.0f );
            return std::clamp( lamp.m_Reach / 20.0f, 1.0f, 2.2f );
        };
        for (const std::uint32_t l : lit)
        {
            constexpr float STRONG = 1.1f, UNKNOWN[3] = { 1.00f, 0.80f, 0.55f };
            TrackLamp & lamp = track.m_Lamps[l];
            const LampKind * kind = KindOfLamp( lamp.m_Kind, false );
            const float strong = STRONG * (kind == nullptr || kind->m_Reach <= 0.0f ? by_height( lamp, lamp.m_Reach ) : 1.0f);
            for (int b = 0; b < 3; ++b)
                lamp.m_Colour[b] = lamp.m_Night[b] = strong * (kind != nullptr ? kind->m_Colour[b] : UNKNOWN[b]);
        }
        // At night all of them shine: the ones below roofs as by day, those outside in the colour of their kind too. A
        // street lamp reaches further than a lantern on a wall.
        std::vector<std::uint32_t> shining = lit;
        for (std::size_t l = 0; l < track.m_Lamps.size() && l < 2048; ++l)
        {
            TrackLamp & lamp = track.m_Lamps[l];
            const LampKind * kind = KindOfLamp( lamp.m_Kind, lamp.m_Glow );
            if (kind == nullptr || std::any_of( shining.begin(), shining.end(), [&]( std::uint32_t other )
                {
                    const float * p = track.m_Lamps[other].m_Position;
                    return std::hypot( lamp.m_Position[0] - p[0], lamp.m_Position[1] - p[1], lamp.m_Position[2] - p[2] ) < (lamp.m_Glow ? 2.0f : 1.0f);
                } ))
                continue;
            std::copy_n( kind->m_Colour, 3, lamp.m_Night );
            lamp.m_Reach = kind->m_Reach;
            if (kind->m_Reach <= 0.0f)
            {
                const float strong = by_height( lamp, 14.0f );
                for (float & b : lamp.m_Night)
                    b *= strong;
            }
            shining.push_back( static_cast<std::uint32_t>(l) );
        }
        // Light of a lamp of 1 at a place, without what stands between: as LampLight in shaders_sun.h.
        const auto lamp_fall = [&]( std::uint32_t lamp, const float p[3], const float normal[3] )
        {
            const float * at = track.m_Lamps[lamp].m_Position;
            const float d[3] = { at[0] - p[0], at[1] - p[1], at[2] - p[2] };
            const float reach = track.m_Lamps[lamp].m_Reach;
            const float square = d[0] * d[0] + d[1] * d[1] + d[2] * d[2], far_part = square / (reach * reach), edge = 1.0f - far_part;
            if (edge <= 0.0f)
                return 0.0f;
            const float facing = (d[0] * normal[0] + d[1] * normal[1] + d[2] * normal[2]) / std::sqrt( std::max( square, 1e-4f ) );
            return std::max( (facing + 0.2f) / 1.2f, 0.0f ) * edge * edge / (1.0f + 4.0f * far_part);
        };

        // Many lamps close together below a roof are weak ones, a few far apart strong ones: the road below gets about the same of them.
        {
            constexpr float ENOUGH = 0.6f, WEAKEST = 0.3f;
            std::vector<float> weaker( lit.size(), 1.0f );
            for (std::size_t n = 0; n < lit.size(); ++n)
            {
                const float * at = track.m_Lamps[lit[n]].m_Position;
                const float down[3] = { 0.02f, -1.0f, 0.01f }, up[3] = { 0.0f, 1.0f, 0.0f };
                const Hit ground = trace( at, down, 20.0f );
                const float below[3] = { at[0], at[1] - (ground.m_Triangle != 0xFFFFFFFF ? ground.m_Away : 6.0f) + 0.3f, at[2] };
                float sum = 0.0f;
                for (const std::uint32_t other : lit)
                {
                    const TrackLamp & lamp = track.m_Lamps[other];
                    const float fall = lamp_fall( other, below, up );
                    if (fall <= 0.0f)
                        continue;
                    const float to[3] = { lamp.m_Position[0] - below[0], lamp.m_Position[1] - below[1], lamp.m_Position[2] - below[2] };
                    const float away = std::sqrt( to[0] * to[0] + to[1] * to[1] + to[2] * to[2] ), way[3] = { to[0] / away, to[1] / away, to[2] / away };
                    if (trace( below, way, away - 0.5f ).m_Triangle == 0xFFFFFFFF)
                        sum += fall * std::max( { lamp.m_Colour[0], lamp.m_Colour[1], lamp.m_Colour[2] } );
                }
                weaker[n] = std::clamp( ENOUGH / std::max( sum, 1e-3f ), WEAKEST, 1.0f );
            }
            for (std::size_t n = 0; n < lit.size(); ++n)
                for (int b = 0; b < 3; ++b)
                    track.m_Lamps[lit[n]].m_Colour[b] = track.m_Lamps[lit[n]].m_Night[b] *= weaker[n];
        }

        // The lamps in reach of each triangle, and how much of them its corners see.
        struct Pair
        {
            std::uint32_t m_Group, m_Lamp;
            float m_Seen;
        };
        std::vector<Pair> pairs;
        std::vector<std::array<std::uint32_t, 2>> reached; // triangle, lamp
        for (std::size_t i = 0; i + 2 < all && !shining.empty(); i += 3)
        {
            const TrackVertex * v = &track.m_Vertices[i];
            float middle[3], round = 0.0f;
            for (int j = 0; j < 3; ++j)
                middle[j] = (v[0].m_Position[j] + v[1].m_Position[j] + v[2].m_Position[j]) / 3.0f;
            for (int k = 0; k < 3; ++k)
                round = std::max( round, std::hypot( v[k].m_Position[0] - middle[0], v[k].m_Position[1] - middle[1], v[k].m_Position[2] - middle[2] ) );
            for (const std::uint32_t l : shining)
            {
                const float * at = track.m_Lamps[l].m_Position;
                const float d[3] = { at[0] - middle[0], at[1] - middle[1], at[2] - middle[2] }, reach = track.m_Lamps[l].m_Reach + round;
                if (d[0] * d[0] + d[1] * d[1] + d[2] * d[2] > reach * reach)
                    continue;
                // Nothing for a face that is turned away at all its corners.
                bool faces = is_leaf( i );
                for (int k = 0; k < 3 && !faces; ++k)
                {
                    const float e[3] = { at[0] - v[k].m_Position[0], at[1] - v[k].m_Position[1], at[2] - v[k].m_Position[2] };
                    faces = (e[0] * v[k].m_Round[0] + e[1] * v[k].m_Round[1] + e[2] * v[k].m_Round[2]) / 127.0f > -0.2f * std::hypot( e[0], e[1], e[2] );
                }
                if (!faces)
                    continue;
                reached.push_back( { static_cast<std::uint32_t>(i), l } );
                for (std::size_t k = 0; k < 3; ++k)
                    pairs.push_back( { group_of[i + k], l, 0.0f } );
            }
        }
        const auto before = []( const Pair & a, const Pair & b ) { return a.m_Group != b.m_Group ? a.m_Group < b.m_Group : a.m_Lamp < b.m_Lamp; };
        std::sort( pairs.begin(), pairs.end(), before );
        pairs.erase( std::unique( pairs.begin(), pairs.end(), []( const Pair & a, const Pair & b ) { return a.m_Group == b.m_Group && a.m_Lamp == b.m_Lamp; } ), pairs.end() );
        on_threads( pairs.size(), [&]( std::size_t, std::size_t from, std::size_t to )
        {
            for (std::size_t n = from; n < to; ++n)
            {
                float o[3], normal[3], d[3];
                eye_of( places[groups[pairs[n].m_Group]].m_Corner, o, normal );
                for (int j = 0; j < 3; ++j)
                    d[j] = track.m_Lamps[pairs[n].m_Lamp].m_Position[j] - o[j];
                const float away = std::max( std::hypot( d[0], d[1], d[2] ), 1e-3f );
                for (float & x : d)
                    x /= away;
                pairs[n].m_Seen = away < 1.0f ? 1.0f : through( o, d, away - 0.7f ); // the lamp itself may be in the scenery
            }
        } );
        const auto seen_by = [&]( std::uint32_t group, std::uint32_t lamp )
        {
            const auto at = std::lower_bound( pairs.begin(), pairs.end(), Pair{ group, lamp, 0.0f }, before );
            return at != pairs.end() && at->m_Group == group && at->m_Lamp == lamp ? at->m_Seen : 0.0f;
        };

        // The lamps straight, by day and at night, and what the walls throw back of them.
        const auto of_the_lamps = [&]( float (TrackLamp::*colour)[3] )
        {
            std::vector<Light3> straight( unique );
            for (const Pair & pair : pairs)
            {
                if (pair.m_Seen <= 0.0f)
                    continue;
                const TrackVertex & v = track.m_Vertices[places[groups[pair.m_Group]].m_Corner];
                const float normal[3] = { v.m_Round[0] / 127.0f, v.m_Round[1] / 127.0f, v.m_Round[2] / 127.0f };
                const float fall = lamp_fall( pair.m_Lamp, v.m_Position, normal ) * pair.m_Seen;
                for (std::size_t b = 0; b < 3; ++b)
                    straight[pair.m_Group][b] += fall * (track.m_Lamps[pair.m_Lamp].*colour)[b];
            }
            return straight;
        };
        const std::vector<Light3> day_lamps = of_the_lamps( &TrackLamp::m_Colour ), day_all = throw_back( day_lamps, no_light, LAMP_BOUNCES );

        // The lists for the shader: for each triangle the lamps that reach it, 'night' = those of the night.
        const auto lists = [&]( bool night, const auto & put )
        {
            std::vector<std::pair<float, std::uint32_t>> found;
            for (std::size_t n = 0; n < reached.size();)
            {
                const std::uint32_t triangle = reached[n][0];
                found.clear();
                for (; n < reached.size() && reached[n][0] == triangle; ++n)
                {
                    const TrackLamp & lamp = track.m_Lamps[reached[n][1]];
                    const float * colour = night ? lamp.m_Night : lamp.m_Colour;
                    if (std::max( { colour[0], colour[1], colour[2] } ) <= 0.01f)
                        continue;
                    std::uint32_t entry = reached[n][1] << 21, any = 0;
                    float nearest = 1e9f, side = 0.0f; // the longest side is longer than any way from the nearest corner to a place on the triangle
                    for (std::uint32_t k = 0; k < 3; ++k)
                    {
                        const auto part = static_cast<std::uint32_t>(seen_by( group_of[triangle + k], reached[n][1] ) * 127.0f + 0.5f);
                        entry |= part << (7 * k);
                        any |= part;
                        const float * p = track.m_Vertices[triangle + k].m_Position;
                        const float * q = track.m_Vertices[triangle + (k + 1) % 3].m_Position;
                        nearest = std::min( nearest, std::hypot( p[0] - lamp.m_Position[0], p[1] - lamp.m_Position[1], p[2] - lamp.m_Position[2] ) );
                        side = std::max( side, std::hypot( p[0] - q[0], p[1] - q[1], p[2] - q[2] ) );
                    }
                    if (any != 0 && nearest < lamp.m_Reach + side)
                        found.emplace_back( nearest / lamp.m_Reach, entry );
                }
                std::sort( found.begin(), found.end() );
                found.resize( std::min<std::size_t>( found.size(), LAMPS_PER_TRIANGLE ) );
                if (found.empty())
                    continue;
                put( triangle, static_cast<std::uint32_t>(track.m_LampList.size() << 5 | found.size()) );
                for (const auto & one : found)
                    track.m_LampList.push_back( one.second );
            }
        };
        lists( false, [&]( std::uint32_t triangle, std::uint32_t slice )
        {
            for (std::uint32_t k = 0; k < 3; ++k)
                track.m_Vertices[triangle + k].m_Lamps = slice;
        } );

        if (sources != nullptr)
        {
            sources->m_CornerOf = group_of;
            sources->m_Corners.assign( unique, {} );
        }

        track.m_Around.resize( all );
        track.m_NightAround.resize( all );
        const float base = BASE * (0.30f * light.m_NewSky[0] + 0.59f * light.m_NewSky[1] + 0.11f * light.m_NewSky[2]);
        for (std::size_t g = 0; g < unique; ++g)
        {
            const std::size_t corner = places[groups[g]].m_Corner;
            TrackVertex & own = track.m_Vertices[corner];
            if (is_leaf( corner ))
            {
                own.m_Round[1] = own.m_Round[3] = 127;
                own.m_Round[0] = own.m_Round[2] = 0;
            }
            const float roof = lamp_share( corner );
            if (sources != nullptr)
            {
                TrackSources::Corner & source = sources->m_Corners[g];
                source.m_SunStraight = is_leaf( corner ) ? 0.3f * own.m_Normal[3] / 127.0f : sun_on( corner );
                source.m_Roof = roof;
                source.m_Rest = roof * base;
                for (std::size_t b = 0; b < 3; ++b)
                {
                    source.m_Sky[b] = from_sky[g][b];
                    source.m_SunBack[b] = from_sun[g][b];
                    source.m_Lamps[b] = day_all[g][b];
                    source.m_Albedo[b] = albedo[g][b];
                }
            }
            std::uint8_t packed[4];
            Light3 around;
            for (std::size_t b = 0; b < 3; ++b)
            {
                const float all_of_it = TrackSources::Together( light.m_NewSky[b], from_sky[g][b], light.m_NewSun[b], from_sun[g][b], roof ) + day_all[g][b] - day_lamps[g][b] + roof * base;
                around[b] = all_of_it + day_lamps[g][b];
                packed[b] = static_cast<std::uint8_t>(std::clamp( all_of_it * 200.0f + 0.5f, 0.0f, 255.0f ));
            }
            packed[3] = static_cast<std::uint8_t>(std::clamp( direct[g] * 255.0f, 0.0f, 255.0f ));
            for (std::size_t i = groups[g]; i < groups[g + 1]; ++i)
            {
                TrackVertex & v = track.m_Vertices[places[i].m_Corner];
                std::memcpy( v.m_Sky, packed, 4 );
                track.m_Around[places[i].m_Corner] = around;
                if (is_leaf( corner ))
                    std::memcpy( v.m_Round, own.m_Round, 4 );
            }
        }

        // The night: only the lamps, and what the faces around throw back of them.
        const std::vector<Light3> night_light = of_the_lamps( &TrackLamp::m_Night ), night_all = throw_back( night_light, no_light, LAMP_BOUNCES );
        std::vector<std::array<std::uint8_t, 4>> night_sky( unique );
        for (std::size_t g = 0; g < unique; ++g)
        {
            night_sky[g][3] = static_cast<std::uint8_t>(std::clamp( direct[g] * 255.0f, 0.0f, 255.0f ));
            for (std::size_t b = 0; b < 3; ++b)
            {
                night_sky[g][b] = static_cast<std::uint8_t>(std::clamp( std::max( night_all[g][b] - night_light[g][b], 0.0f ) * 200.0f + 0.5f, 0.0f, 255.0f ));
                if (sources != nullptr)
                    sources->m_Corners[g].m_Night[b] = night_all[g][b];
            }
        }
        for (std::size_t i = 0; i < all; ++i)
            track.m_NightAround[i] = night_all[group_of[i]];
        std::vector<std::uint32_t> night_lamps( all / 3 );
        lists( true, [&]( std::uint32_t triangle, std::uint32_t slice ) { night_lamps[triangle / 3] = slice; } );
        const auto add_night = [&]( std::size_t from, std::size_t to )
        {
            const auto start = static_cast<std::uint32_t>(track.m_Night.size());
            for (std::size_t i = from; i + 2 < to; i += 3)
            {
                bool some = night_lamps[i / 3] != 0;
                for (std::size_t k = 0; k < 3; ++k)
                    for (std::size_t b = 0; b < 3; ++b)
                        some = some || night_sky[group_of[i + k]][b] > 3;
                for (std::size_t k = 0; k < 3 && some; ++k)
                {
                    TrackVertex v = track.m_Vertices[i + k];
                    std::memcpy( v.m_Sky, night_sky[group_of[i + k]].data(), 4 );
                    v.m_Lamps = night_lamps[i / 3];
                    track.m_Night.push_back( v );
                }
                if (some)
                    track.m_NightFrom.push_back( static_cast<std::uint32_t>(i) );
            }
            return std::array<std::uint32_t, 2>{ start, static_cast<std::uint32_t>(track.m_Night.size()) - start };
        };
        track.m_NightSolid = add_night( 0, solid )[1];
        for (const TrackMaterial & material : track.m_Materials)
        {
            if (material.m_Opaque)
                continue;
            const auto leaves = add_night( material.m_First, static_cast<std::size_t>(material.m_First) + material.m_Count );
            const std::size_t copy = count + material.m_First - solid;
            const auto walls = add_night( copy, copy + material.m_Count );
            if (leaves[1] + walls[1] > 0)
                track.m_NightParts.push_back( { material.m_Id, leaves[0], leaves[1], walls[0], walls[1] } );
        }
        return !stopped();
    }
}
