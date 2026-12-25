#include "track_images.h"
#include "track_crowns.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <map>
#include <memory>

namespace dx11z
{
    namespace
    {
        // Reads parts of a texture file; a packed one (RefPack, 10 FB) is unpacked as a whole.
        class ImageFile
        {
        public:
            bool Open( const std::string & path )
            {
                std::FILE * file = nullptr;
                if (fopen_s( &file, path.c_str(), "rb" ) != 0)
                    return false;
                m_File.reset( file );
                std::uint8_t head[4] = {};
                if (!Read( 0, head, 4 ))
                    return false;
                if (head[1] != 0xFB)
                    return true;
                constexpr long MOST = 20 << 20; // the packed size has 24 bits
                std::fseek( file, 0, SEEK_END );
                const long size = std::ftell( file );
                if (size < 8 || size > MOST)
                    return false;
                std::vector<std::uint8_t> packed( static_cast<std::size_t>(size) );
                return Read( 0, packed.data(), packed.size() ) && Unpack( packed );
            }

            bool Read( std::uint32_t position, void * to, std::size_t size )
            {
                if (m_Whole.empty())
                    return std::fseek( m_File.get(), static_cast<long>(position), SEEK_SET ) == 0 && std::fread( to, 1, size, m_File.get() ) == size;
                if (position > m_Whole.size() || size > m_Whole.size() - position)
                    return false;
                std::memcpy( to, m_Whole.data() + position, size );
                return true;
            }

            // The whole file; nothing can be read after it.
            bool Take( std::vector<std::uint8_t> & out )
            {
                if (m_Whole.empty())
                {
                    constexpr long MOST = 64 << 20;
                    std::fseek( m_File.get(), 0, SEEK_END );
                    const long size = std::ftell( m_File.get() );
                    if (size <= 0 || size > MOST)
                        return false;
                    std::vector<std::uint8_t> all( static_cast<std::size_t>(size) );
                    if (!Read( 0, all.data(), all.size() ))
                        return false;
                    m_Whole = std::move( all );
                }
                out = std::move( m_Whole );
                return true;
            }

        private:
            bool Unpack( const std::vector<std::uint8_t> & in )
            {
                std::size_t from = (in[0] & 1) != 0 ? 5 : 2;
                const std::size_t size = static_cast<std::size_t>(in[from]) << 16 | static_cast<std::size_t>(in[from + 1]) << 8 | in[from + 2];
                from += 3;
                std::vector<std::uint8_t> out( size );
                std::size_t at = 0;
                const auto byte = [&]( std::size_t i ) -> std::size_t { return i < in.size() ? in[i] : 0; };
                while (at < size && from < in.size())
                {
                    const std::size_t a = byte( from ), b = byte( from + 1 ), c = byte( from + 2 ), d = byte( from + 3 );
                    std::size_t plain = 0, count = 0, back = 0;
                    if (a < 0x80)
                    {
                        from += 2;
                        plain = a & 3;
                        count = ((a >> 2) & 7) + 3;
                        back = ((a & 0x60) << 3) + b + 1;
                    }
                    else if (a < 0xC0)
                    {
                        from += 3;
                        plain = b >> 6;
                        count = (a & 0x3F) + 4;
                        back = ((b & 0x3F) << 8) + c + 1;
                    }
                    else if (a < 0xE0)
                    {
                        from += 4;
                        plain = a & 3;
                        count = ((a & 0x0C) << 6) + d + 5;
                        back = ((a & 0x10) << 12) + (b << 8) + c + 1;
                    }
                    else
                    {
                        from += 1;
                        plain = a < 0xFC ? ((a & 0x1F) << 2) + 4 : a & 3;
                    }
                    if (from > in.size() || plain > in.size() - from || plain > size - at)
                        return false;
                    std::copy_n( in.data() + from, plain, out.data() + at );
                    from += plain;
                    at += plain;
                    if (count > size - at || back > at)
                        return false;
                    for (std::size_t i = 0; i < count; ++i, ++at)
                        out[at] = out[at - back];
                    if (a >= 0xFC)
                        break;
                }
                m_Whole = std::move( out );
                return at == size;
            }

            struct Closer
            {
                void operator()( std::FILE * file ) const { std::fclose( file ); }
            };
            std::unique_ptr<std::FILE, Closer> m_File;
            std::vector<std::uint8_t> m_Whole;
        };

        struct Look
        {
            bool m_Known = false, m_Whole = false; // without holes
            float m_Colour[3] = {};
        };

        // Entry: +0 type (6Dh 4:4:4:4, 7Dh 8:8:8:8, 7Eh 1:5:5:5), +4 width, +6 height, +0Eh number of smaller levels in the upper four
        // bits, +10h pixels, largest level first.
        Look LookAt( ImageFile & file, std::uint32_t position )
        {
            Look look;
            std::uint8_t head[16] = {};
            if (!file.Read( position, head, sizeof( head ) ))
                return look;
            std::uint16_t size[2] = {}, levels = 0;
            std::memcpy( size, head + 4, 4 );
            std::memcpy( &levels, head + 14, 2 );
            levels >>= 12;
            const std::uint8_t type = head[0];
            if ((type != 0x6D && type != 0x7D && type != 0x7E) || size[0] == 0 || size[1] == 0 || size[0] > 4096 || size[1] > 4096)
                return look;
            const std::uint32_t pixel = type == 0x7D ? 4 : 2;
            std::uint32_t width = size[0], height = size[1];
            position += 16;
            for (; levels > 0 && std::max( width, height ) > 256 && std::min( width, height ) > 1; --levels)
            {
                position += width * height * pixel;
                width /= 2;
                height /= 2;
            }
            std::vector<std::uint8_t> data( static_cast<std::size_t>(width) * height * pixel );
            if (!file.Read( position, data.data(), data.size() ))
                return look;
            double sum[4] = {}, plain[3] = {};
            bool solid = true;
            for (std::size_t i = 0; i < data.size(); i += pixel)
            {
                const std::uint8_t * at = &data[i];
                float rgba[4];
                if (type == 0x7D)
                    for (int b = 0; b < 4; ++b)
                        rgba[b] = static_cast<float>(at[b == 3 ? 3 : 2 - b]) / 255.0f;
                else
                {
                    const unsigned value = at[0] | at[1] << 8;
                    const unsigned bits = type == 0x7E ? 5 : 4, most = (1u << bits) - 1;
                    for (unsigned b = 0; b < 3; ++b)
                        rgba[b] = static_cast<float>(value >> (bits * (2 - b)) & most) / static_cast<float>(most);
                    rgba[3] = type == 0x7E ? static_cast<float>(value >> 15) : static_cast<float>(value >> 12) / 15.0f;
                }
                solid = solid && rgba[3] >= 1.0f;
                for (int b = 0; b < 3; ++b)
                {
                    sum[b] += rgba[b] * rgba[3];
                    plain[b] += rgba[b];
                }
                sum[3] += rgba[3];
            }
            // 16 bit textures whose alpha is 0 everywhere do not use it.
            const bool unused = sum[3] <= 0.0;
            look.m_Known = true;
            look.m_Whole = solid || unused;
            for (int b = 0; b < 3; ++b)
                look.m_Colour[b] = static_cast<float>(unused ? plain[b] / static_cast<double>(data.size() / pixel) : sum[b] / sum[3]);
            return look;
        }

        struct Entry
        {
            std::uint32_t m_Tag, m_Info, m_Count, m_Offset; // m_Info: bit 1 = offset from the entry itself, >> 5 own number
        };
        static_assert( sizeof( Entry ) == 16 );
        const std::uint8_t * DataOf( const Entry * entry, const std::uint8_t * file, int unit )
        {
            if ((entry->m_Info & 2) != 0)
                return reinterpret_cast<const std::uint8_t *>(entry) + static_cast<std::int32_t>(entry->m_Offset) * unit;
            // Loaded by the game: addresses already.
            return file != nullptr ? file + static_cast<std::size_t>(entry->m_Offset) * static_cast<std::size_t>(unit)
                                   : reinterpret_cast<const std::uint8_t *>(static_cast<std::uintptr_t>(entry->m_Offset));
        }
    }

    bool ReadWholeFile( const std::string & path, std::vector<std::uint8_t> & out )
    {
        ImageFile file;
        return file.Open( path ) && file.Take( out );
    }

    bool ReadTrackImages( const std::string & path, TrackGeometry & track, std::vector<std::uint32_t> & whole )
    {
        whole.clear();
        ImageFile file;
        char head[16] = {};
        if (!file.Open( path ) || !file.Read( 0, head, 16 ) || std::memcmp( head, "SHPI", 4 ) != 0)
            return false;
        std::uint32_t count = 0;
        std::memcpy( &count, head + 8, 4 );
        struct Name
        {
            char m_Name[4];
            std::uint32_t m_Position;
        };
        std::vector<Name> names( std::min( count, 4096u ) );
        if (names.empty() || !file.Read( 16, names.data(), names.size() * sizeof( Name ) ))
            return false;

        std::map<std::string, Look> looks; // several materials may share a texture
        double grey[2] = {};
        for (TrackMaterial & material : track.m_Materials)
        {
            const auto [found, first] = looks.try_emplace( material.m_Image );
            Look & look = found->second;
            if (first)
                for (const Name & name : names)
                    if (std::strncmp( name.m_Name, material.m_Image, 4 ) == 0)
                    {
                        look = LookAt( file, name.m_Position );
                        break;
                    }
            if (!look.m_Known)
                continue;
            if (look.m_Whole && !material.m_Opaque && !IsLeafWall( material.m_Image ))
                whole.push_back( material.m_Id );
            // By area, for the brightness of all together.
            double area = 0.0;
            for (std::uint32_t i = material.m_First; i + 2 < material.m_First + material.m_Count; i += 3)
            {
                const float * p[3] = { track.m_Vertices[i].m_Position, track.m_Vertices[i + 1].m_Position, track.m_Vertices[i + 2].m_Position };
                float u[3], v[3];
                for (int j = 0; j < 3; ++j)
                {
                    u[j] = p[1][j] - p[0][j];
                    v[j] = p[2][j] - p[0][j];
                }
                area += std::hypot( u[1] * v[2] - u[2] * v[1], u[2] * v[0] - u[0] * v[2], u[0] * v[1] - u[1] * v[0] );
            }
            grey[0] += area * (material.m_Albedo[0] + material.m_Albedo[1] + material.m_Albedo[2]);
            grey[1] += area * (look.m_Colour[0] + look.m_Colour[1] + look.m_Colour[2]);
        }
        if (grey[1] <= 0.0)
            return false;
        const float scale = static_cast<float>(grey[0] / grey[1]);
        for (TrackMaterial & material : track.m_Materials)
            if (const Look & look = looks[material.m_Image]; look.m_Known)
                for (int b = 0; b < 3; ++b)
                    material.m_Albedo[b] = std::clamp( look.m_Colour[b] * scale, 0.02f, 0.8f );
        return true;
    }

    void ReadTrackRoad( const std::uint8_t * container, const std::uint8_t * file, std::vector<std::array<float, 3>> & out )
    {
        out.clear();
        constexpr std::uint32_t TAG_ROAD = 0x53696D44; // 'SimD'
        const auto * root = reinterpret_cast<const Entry *>(container);
        const auto * child = reinterpret_cast<const Entry *>(DataOf( root, file, 16 )) + (root->m_Info >> 5);
        for (std::uint32_t i = 0; i < root->m_Count; ++i)
            if (child[i].m_Tag == TAG_ROAD)
            {
                const std::uint8_t * point = DataOf( &child[i], file, 1 ) + 4;
                for (std::uint32_t k = 0; k < std::min( child[i].m_Count, 65536u ); ++k, point += 0x50)
                {
                    std::array<float, 3> & place = out.emplace_back();
                    std::memcpy( place.data(), point, 12 );
                }
            }
    }
}
