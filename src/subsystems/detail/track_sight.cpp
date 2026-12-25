#include "track_sight.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <exception>
#include <string_view>
#include <utility>

#include "../../core/hook_util.h"
#include "../../core/log.h"
#include "../../game/addresses.h"

namespace nfs5
{
    namespace
    {
        // Entry of the track container, 16 bytes. Bit 1 of the info: the offset counts from the entry.
        // Nodes ['Trak', 'Arti']: offset in units of 16 bytes, a sorted list of 'info >> 5' entries, then 'count' children.
        // Leaves: offset in bytes, size 'info >> 8', level of detail in bits 3 and 4, bit 7 marks an animation frame.
        struct Entry
        {
            std::uint32_t m_Tag;
            std::uint32_t m_Info;
            std::uint32_t m_Count;
            std::uint32_t m_Offset;
        };
        static_assert( sizeof( Entry ) == 16 );

        // Corner stream of a primitive, slot 0 is the position.
        struct Stream
        {
            std::int32_t m_Id;
            std::uint32_t m_Offset;
            std::uint16_t m_Size;
            std::uint16_t m_Slot;
            std::int16_t m_Unused;
            std::int16_t m_Index;
        };
        static_assert( sizeof( Stream ) == 16 );

        constexpr std::uint32_t TAG_TRAK = 0x5472616B;
        constexpr std::uint32_t TAG_ARTI = 0x41727469;
        constexpr std::uint32_t TAG_BASE = 0x42617365;
        constexpr std::uint32_t TAG_SIMD = 0x53696D44;

        // Two letter leaves keep level and number in the lower half of the tag.
        constexpr std::uint32_t LEAF_MATERIAL = 0x6D74;
        constexpr std::uint32_t LEAF_POSITIONS = 0x7674;
        constexpr std::uint32_t LEAF_TEXTURE = 0x7576;
        constexpr std::uint32_t LEAF_PRIMITIVE = 0x7072;
        constexpr std::uint32_t LEAF_MATRIX = 0x7472;

        constexpr std::uint32_t LEAF_LEVEL_OR_FRAME = 0x98;

        // Models without a place of their own [cones, crates], the game copies them elsewhere.
        constexpr std::uint32_t BASE_TEMPLATE = 0x8000;

        // Culling passes so far, counted at the start of 'R_CullScene' 47FB40 [main view and mirror].
        constexpr game::GameAddr TRACK_VIEW_COUNTER = 0x00628C4C;

        // Entry of the culling grid, 0Ch bytes, 'EBP' in 'R_CullTrackObjects' 47F890: +4 bundle, +0Ah number in it.
        // The bundle keeps 8 bytes per object at +1Ch, the second half points to the 'Arti' entry in the container
        // [filled by the 'Collect' methods 482970, 4781A0, 4777F0, 47CCE0, 483690, null for skid marks].
        constexpr std::size_t CELL_ENTRY_BUNDLE = 0x04;
        constexpr std::size_t CELL_ENTRY_INDEX = 0x0A;
        constexpr std::size_t BUNDLE_LIST = 0x1C;

        constexpr std::size_t MAX_CONTAINER = 64u * 1024u * 1024u;
        constexpr std::uint32_t MAX_OBJECTS = 0xFFFE;

        // Way points lie about 6 m apart on the middle of the road.
        constexpr std::size_t WAYPOINT_SIZE = 80;
        constexpr float PLACE_SPACING = 12.0f;
        constexpr float PLACE_LOW = 1.5f;
        constexpr float PLACE_HIGH = 8.0f;

        // Below a roof [tunnel, bridge, gate] the high place moves down this far under it, or is left out.
        constexpr float ROOF_GAP = 1.0f;
        constexpr float PLACE_HIGH_LEAST = 3.0f;

        // A camera uses all places up to this much further away than the nearest one.
        constexpr float COLLECT_MARGIN = 13.0f;
        constexpr float COLLECT_LIMIT = 60.0f;

        // Standing on a computed replay camera its own place is enough.
        constexpr float CAMERA_EXACT = 0.5f;

        constexpr float NEAR_PLANE = 0.5f;

        // The nearest places of a view are looked up again after this distance.
        constexpr float VIEW_STEP = 0.5f;

        enum PlaceState : std::uint8_t
        {
            PLACE_OPEN = 0,
            PLACE_BUSY = 1,
            PLACE_DONE = 2
        };

        std::int64_t Microseconds()
        {
            LARGE_INTEGER frequency = {};
            LARGE_INTEGER now = {};
            ::QueryPerformanceFrequency( &frequency );
            ::QueryPerformanceCounter( &now );
            return static_cast<std::int64_t>(static_cast<double>(now.QuadPart) * 1.0e6 / static_cast<double>(frequency.QuadPart));
        }


        class Reader
        {
        private:
            const std::uint8_t * m_Data;
            std::size_t m_Size;

        public:

            Reader(
                const std::uint8_t * data,
                std::size_t size
            )
                : m_Data( data )
                , m_Size( size )
            {
            }

            template <typename T>
            bool Get(
                std::uint32_t position,
                T & value
            ) const
            {
                if (position > m_Size || sizeof( T ) > m_Size - position)
                    return false;

                std::memcpy( &value, m_Data + position, sizeof( T ) );
                return true;
            }

            // Null if any part lies outside.
            const std::uint8_t * Bytes(
                std::uint32_t position,
                std::size_t size
            ) const
            {
                return position <= m_Size && size <= m_Size - position ? m_Data + position : nullptr;
            }

            // Offsets may point backwards, the sum wraps like in the game.
            static std::uint32_t DataOf(
                const Entry & entry,
                std::uint32_t position,
                std::uint32_t unit
            )
            {
                return ((entry.m_Info & 2) != 0 ? position : 0u) + entry.m_Offset * unit;
            }

            static std::uint32_t ChildrenOf(
                const Entry & entry,
                std::uint32_t position
            )
            {
                return DataOf( entry, position, 16 ) + (entry.m_Info >> 5) * 16;
            }
        };


        struct Positions
        {
            const std::uint8_t * m_Data = nullptr;
            std::uint32_t m_Size = 0;
            const float * m_Matrix = nullptr;

            bool Get(
                std::uint32_t byte,
                float * to
            ) const
            {
                if (byte > m_Size || m_Size - byte < 12)
                    return false;

                float p[3];
                std::memcpy( p, m_Data + byte, sizeof( p ) );

                if (m_Matrix != nullptr)
                {
                    const float * m = m_Matrix;
                    for (int j = 0; j < 3; ++j)
                        to[j] = p[0] * m[j] + p[1] * m[4 + j] + p[2] * m[8 + j] + m[12 + j];
                }
                else
                {
                    std::memcpy( to, p, sizeof( p ) );
                }

                return std::isfinite( to[0] ) && std::isfinite( to[1] ) && std::isfinite( to[2] );
            }
        };


        struct TextureCoordinates
        {
            const std::uint8_t * m_Data = nullptr;
            std::uint32_t m_Size = 0;

            bool Get(
                std::uint32_t byte,
                float * to
            ) const
            {
                if (byte > m_Size || m_Size - byte < 8)
                    return false;

                std::memcpy( to, m_Data + byte, 8 );

                // Also false for NaN.
                return std::fabs( to[0] ) < 10000.0f && std::fabs( to[1] ) < 10000.0f;
            }
        };


        // One of the corner streams of a primitive, slot 0 positions, slot 2 texture coordinates.
        struct CornerStream
        {
            Stream m_Stream = {};
            const std::uint8_t * m_Indices = nullptr;

            // The caller checked that the header [30h bytes] is there.
            bool Find(
                const std::uint8_t * data,
                std::size_t size,
                std::uint32_t corners,
                std::uint16_t slot
            )
            {
                std::uint32_t counts[2] = {};
                std::memcpy( counts, data + 0x28, sizeof( counts ) );

                if (counts[0] > 8 || counts[1] > 8)
                    return false;

                const std::size_t table = 0x30 + counts[0] * 16;
                const std::size_t lists = table + counts[1] * 8;

                if (lists > size)
                    return false;

                bool found = false;

                for (std::uint32_t i = 0; i < counts[0] && !found; ++i)
                {
                    std::memcpy( &m_Stream, data + 0x30 + i * 16, sizeof( m_Stream ) );
                    found = m_Stream.m_Slot == slot;
                }

                if (!found || (m_Stream.m_Index >= 0 && static_cast<std::uint32_t>(m_Stream.m_Index) >= counts[1]))
                    return false;

                if (m_Stream.m_Index >= 0)
                {
                    std::uint32_t offset = 0;
                    std::memcpy( &offset, data + table + static_cast<std::size_t>(m_Stream.m_Index) * 8 + 4, sizeof( offset ) );

                    if (offset > size - lists || corners > size - lists - offset)
                        return false;

                    m_Indices = data + lists + offset;
                }

                return true;
            }

            std::uint32_t ByteOf(
                std::uint32_t corner,
                std::uint32_t stride
            ) const
            {
                return m_Stream.m_Offset + (m_Indices != nullptr ? m_Indices[corner] : corner) * stride;
            }
        };


        // Adds the triangles of one primitive: 1 strip, 3 list, 4 quads [2 are lines].
        void ReadPrimitive(
            const std::uint8_t * data,
            std::size_t size,
            std::uint32_t corners,
            const Positions & positions,
            const TextureCoordinates & coordinates,
            bool flip,
            std::int32_t mask,
            std::vector<float> & out,
            std::vector<SightHole> * holes
        )
        {
            if (size < 0x30 || corners > 0x10000)
                return;

            std::uint16_t shape = 0;
            std::memcpy( &shape, data, sizeof( shape ) );
            CornerStream position_stream;
            CornerStream texture_stream;

            if (!position_stream.Find( data, size, corners, 0 ))
                return;

            const bool textured = holes != nullptr && mask != SightHole::NO_MASK && texture_stream.Find( data, size, corners, 2 );

            const auto add = [&]( std::uint32_t a, std::uint32_t b, std::uint32_t c )
            {
                float corner[9];
                SightHole hole;
                hole.m_Mask = textured ? mask : SightHole::NO_MASK;
                const std::uint32_t numbers[3] = { a, flip ? c : b, flip ? b : c };

                for (int i = 0; i < 3; ++i)
                {
                    if (!positions.Get( position_stream.ByteOf( numbers[i], 16 ), corner + i * 3 ))
                        return;
                    if (textured && !coordinates.Get( texture_stream.ByteOf( numbers[i], 8 ), hole.m_Uv[i] ))
                        hole.m_Mask = SightHole::NO_MASK;
                }

                out.insert( out.end(), corner, corner + 9 );
                if (holes != nullptr)
                    holes->push_back( hole );
            };

            if (shape == 1)
            {
                for (std::uint32_t c = 0; c + 2 < corners; ++c)
                {
                    if ((c & 1) == 0)
                        add( c, c + 1, c + 2 );
                    else
                        add( c + 1, c, c + 2 );
                }
            }
            else if (shape == 3)
            {
                for (std::uint32_t c = 0; c + 2 < corners; c += 3)
                    add( c, c + 1, c + 2 );
            }
            else if (shape == 4)
            {
                for (std::uint32_t c = 0; c + 3 < corners; c += 4)
                {
                    add( c, c + 1, c + 2 );
                    add( c, c + 2, c + 3 );
                }
            }
        }


        void SetSphere(
            const std::vector<float> & corners,
            SightObject & object
        )
        {
            float low[3] = { 1.0e30f, 1.0e30f, 1.0e30f };
            float high[3] = { -1.0e30f, -1.0e30f, -1.0e30f };
            const std::size_t first = static_cast<std::size_t>(object.m_First) * 9;
            const std::size_t last = first + static_cast<std::size_t>(object.m_Count) * 9;

            for (std::size_t i = first; i < last; ++i)
            {
                low[(i - first) % 3] = std::min( low[(i - first) % 3], corners[i] );
                high[(i - first) % 3] = std::max( high[(i - first) % 3], corners[i] );
            }

            float squared = 0.0f;
            for (int j = 0; j < 3; ++j)
            {
                object.m_Sphere[j] = (low[j] + high[j]) * 0.5f;
                squared += (high[j] - low[j]) * (high[j] - low[j]) * 0.25f;
            }

            object.m_Sphere[3] = std::sqrt( squared );
        }


        std::uint64_t Mix(
            std::uint64_t hash,
            const void * data,
            std::size_t size
        )
        {
            const auto * bytes = static_cast<const std::uint8_t *>(data);

            for (std::size_t i = 0; i + 4 <= size; i += 4)
            {
                std::uint32_t word = 0;
                std::memcpy( &word, bytes + i, sizeof( word ) );
                hash = (hash ^ word) * 0x100000001B3ull;
            }

            return hash;
        }


        // Reads parts of a texture file, packed ones [RefPack, 10 FB] are unpacked as a whole.
        class ImageFile
        {
        private:

            // The packed size is stored in 24 bits.
            static constexpr DWORD MAX_PACKED = 20u * 1024u * 1024u;

            UniqueFileHandle m_File;
            std::vector<std::uint8_t> m_Unpacked;

            bool ReadRaw(
                std::uint32_t position,
                void * to,
                std::uint32_t size
            ) const
            {
                LARGE_INTEGER at = {};
                at.QuadPart = position;
                DWORD read = 0;
                return ::SetFilePointerEx( m_File.Get(), at, nullptr, FILE_BEGIN ) != FALSE &&
                    ::ReadFile( m_File.Get(), to, size, &read, nullptr ) != FALSE && read == size;
            }

            bool Unpack(
                const std::vector<std::uint8_t> & in
            )
            {
                std::size_t pos = (in[0] & 1) != 0 ? 5 : 2;

                if (in.size() < pos + 3)
                    return false;

                const std::size_t size = static_cast<std::size_t>(in[pos]) << 16 | static_cast<std::size_t>(in[pos + 1]) << 8 | in[pos + 2];
                pos += 3;
                m_Unpacked.resize( size );
                std::size_t at = 0;

                while (at < size && pos + 4 <= in.size() + 3)
                {
                    const std::uint32_t a = in[pos];
                    const std::uint32_t b = pos + 1 < in.size() ? in[pos + 1] : 0;
                    const std::uint32_t c = pos + 2 < in.size() ? in[pos + 2] : 0;
                    const std::uint32_t d = pos + 3 < in.size() ? in[pos + 3] : 0;
                    std::size_t literal = 0;
                    std::size_t count = 0;
                    std::size_t back = 0;

                    if (a < 0x80)
                    {
                        pos += 2;
                        literal = a & 3;
                        count = ((a >> 2) & 7) + 3;
                        back = ((a & 0x60) << 3) + b + 1;
                    }
                    else if (a < 0xC0)
                    {
                        pos += 3;
                        literal = b >> 6;
                        count = (a & 0x3F) + 4;
                        back = ((b & 0x3F) << 8) + c + 1;
                    }
                    else if (a < 0xE0)
                    {
                        pos += 4;
                        literal = a & 3;
                        count = ((a & 0x0C) << 6) + d + 5;
                        back = ((a & 0x10) << 12) + (b << 8) + c + 1;
                    }
                    else
                    {
                        pos += 1;
                        literal = a < 0xFC ? ((a & 0x1F) << 2) + 4 : a & 3;
                    }

                    if (pos > in.size() || literal > in.size() - pos || literal > size - at)
                        return false;

                    std::memcpy( m_Unpacked.data() + at, in.data() + pos, literal );
                    pos += literal;
                    at += literal;

                    if (a >= 0xFC)
                        break;
                    if (count > size - at || back > at)
                        return count == 0;

                    for (std::size_t i = 0; i < count; ++i, ++at)
                        m_Unpacked[at] = m_Unpacked[at - back];
                }

                return at == size;
            }

        public:

            bool Open(
                const std::string & path
            )
            {
                m_File.Reset( ::CreateFileA( path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING,
                    FILE_ATTRIBUTE_NORMAL, nullptr ) );

                std::uint8_t head[4] = {};

                if (!m_File.IsValid() || !ReadRaw( 0, head, sizeof( head ) ))
                    return false;
                if (head[1] != 0xFB)
                    return true;

                const DWORD size = ::GetFileSize( m_File.Get(), nullptr );

                if (size > MAX_PACKED)
                    return false;

                std::vector<std::uint8_t> packed( size );
                return ReadRaw( 0, packed.data(), size ) && Unpack( packed );
            }

            bool Read(
                std::uint32_t position,
                void * to,
                std::uint32_t size
            ) const
            {
                if (m_Unpacked.empty())
                    return ReadRaw( position, to, size );
                if (position > m_Unpacked.size() || size > m_Unpacked.size() - position)
                    return false;

                std::memcpy( to, m_Unpacked.data() + position, size );
                return true;
            }
        };


        // Alpha of one image as a mask, false if it has none or an unknown format.
        // Entry: +0 type [6Dh 4:4:4:4, 7Dh 8:8:8:8, 7Eh 1:5:5:5], +4 width, +6 height, +0Eh number of smaller levels in
        // the upper four bits, +10h pixels, largest level first.
        bool ReadMask(
            const ImageFile & file,
            std::uint32_t position,
            SightMask & mask
        )
        {
            std::uint8_t head[16] = {};

            if (!file.Read( position, head, sizeof( head ) ))
                return false;

            const std::uint8_t type = head[0];
            std::uint16_t size[2] = {};
            std::uint16_t levels = 0;
            std::memcpy( size, head + 4, sizeof( size ) );
            std::memcpy( &levels, head + 14, sizeof( levels ) );
            levels >>= 12;

            if ((type != 0x6D && type != 0x7D && type != 0x7E) || size[0] == 0 || size[1] == 0 || size[0] > 4096 || size[1] > 4096)
                return false;

            const std::uint32_t pixel = type == 0x7D ? 4 : 2;
            std::uint32_t width = size[0];
            std::uint32_t height = size[1];
            position += 16;

            // Twice the mask is fine enough, large textures are not read as a whole.
            for (; levels > 0 && std::max( width, height ) > 2 * SightMask::SIZE && std::min( width, height ) > 1; --levels)
            {
                position += width * height * pixel;
                width /= 2;
                height /= 2;
            }

            std::vector<std::uint8_t> data( static_cast<std::size_t>(width) * height * pixel );

            if (!file.Read( position, data.data(), static_cast<std::uint32_t>(data.size()) ))
                return false;

            const auto alpha = [&]( std::uint32_t x, std::uint32_t y ) -> std::uint32_t
            {
                const std::uint8_t * at = data.data() + (static_cast<std::size_t>(y) * width + x) * pixel;
                return type == 0x7D ? at[3] : type == 0x7E ? (at[1] >> 7) * 255u : (at[1] >> 4) * 17u;
            };

            for (std::uint32_t row = 0; row < SightMask::SIZE; ++row)
            {
                const std::uint32_t y0 = row * height / SightMask::SIZE;
                const std::uint32_t y1 = std::max( y0 + 1, (row + 1) * height / SightMask::SIZE );

                for (std::uint32_t column = 0; column < SightMask::SIZE; ++column)
                {
                    const std::uint32_t x0 = column * width / SightMask::SIZE;
                    const std::uint32_t x1 = std::max( x0 + 1, (column + 1) * width / SightMask::SIZE );
                    std::uint32_t sum = 0;

                    for (std::uint32_t y = y0; y < y1; ++y)
                        for (std::uint32_t x = x0; x < x1; ++x)
                            sum += alpha( x, y );

                    const std::uint32_t mean = sum / ((x1 - x0) * (y1 - y0));
                    mask.m_Cells[row * SightMask::SIZE + column] = mean >= 160 ? SightMask::CELL_SOLID : mean >= 40 ? SightMask::CELL_PARTLY : SightMask::CELL_EMPTY;
                }
            }

            return true;
        }


        // Sets 'm_Mask' of the materials with holes. What has no alpha channel stays closed.
        void ReadMasks(
            const std::string & path,
            std::vector<SightMaterial> & materials,
            std::vector<SightMask> & masks
        )
        {
            ImageFile file;
            char head[16] = {};

            if (path.empty() || !file.Open( path ) || !file.Read( 0, head, sizeof( head ) ) || std::memcmp( head, "SHPI", 4 ) != 0)
            {
                if (!path.empty())
                    LOG_WARN( "Track sight: '{}' could not be read, leaves and fences count as closed", path );
                return;
            }

            struct Image
            {
                std::array<char, 4> m_Name;
                std::uint32_t m_Position;
            };
            static_assert( sizeof( Image ) == 8 );

            std::uint32_t count = 0;
            std::memcpy( &count, head + 8, sizeof( count ) );
            std::vector<Image> images( std::min( count, 4096u ) );

            if (images.empty() || !file.Read( 16, images.data(), static_cast<std::uint32_t>(images.size() * sizeof( Image )) ))
                return;

            for (SightMaterial & material : materials)
            {
                if (material.m_Kind != SightMaterial::KIND_HOLES)
                    continue;

                // Several materials may share an image.
                const auto same = std::find_if( materials.data(), &material, [&]( const SightMaterial & other )
                {
                    return other.m_Kind == SightMaterial::KIND_HOLES && other.m_Image == material.m_Image;
                } );

                if (same != &material)
                {
                    material.m_Mask = same->m_Mask;
                    continue;
                }

                const auto image = std::find_if( images.begin(), images.end(), [&]( const Image & other ) { return other.m_Name == material.m_Image; } );
                SightMask mask;

                if (image != images.end() && ReadMask( file, image->m_Position, mask ))
                {
                    material.m_Mask = static_cast<std::int32_t>(masks.size());
                    masks.push_back( mask );
                }
            }
        }


        float DistanceSquared(
            const float * a,
            const float * b
        )
        {
            const float x = a[0] - b[0];
            const float y = a[1] - b[1];
            const float z = a[2] - b[2];
            return x * x + y * y + z * z;
        }
    }


    namespace
    {
        // Lowest solid surface above 'point' within 'reach', or 'reach'.
        float RoofHeight(
            const SightGeometry & geometry,
            const float * point,
            float reach
        )
        {
            for (const SightObject & object : geometry.m_Objects)
            {
                if (object.m_Solid == 0 || std::fabs( object.m_Sphere[0] - point[0] ) > object.m_Sphere[3] ||
                    std::fabs( object.m_Sphere[2] - point[2] ) > object.m_Sphere[3])
                    continue;

                const float * t = geometry.m_Corners.data() + static_cast<std::size_t>(object.m_First) * 9;

                for (std::uint32_t i = 0; i < object.m_Solid; ++i, t += 9)
                {
                    const float bx = t[3] - t[0];
                    const float bz = t[5] - t[2];
                    const float cx = t[6] - t[0];
                    const float cz = t[8] - t[2];
                    const float x = point[0] - t[0];
                    const float z = point[2] - t[2];
                    const float area = bx * cz - cx * bz;

                    if (std::fabs( area ) < 1.0e-6f)
                        continue;

                    const float u = (x * cz - cx * z) / area;
                    const float v = (bx * z - x * bz) / area;

                    if (u < 0.0f || v < 0.0f || u + v > 1.0f)
                        continue;

                    const float height = t[1] + (t[4] - t[1]) * u + (t[7] - t[1]) * v - point[1];

                    if (height > 0.0f)
                        reach = std::min( reach, height );
                }
            }

            return reach;
        }
    }


    bool ReadSightGeometry(
        const std::uint8_t * data,
        std::size_t size,
        const std::string & image_path,
        SightGeometry & geometry,
        std::vector<SightPlace> & places
    )
    {
        geometry = {};
        const Reader reader( data, size );
        Entry root = {};

        if (!reader.Get( 0, root ) || root.m_Tag != TAG_TRAK)
            return false;

        const std::uint32_t list = Reader::DataOf( root, 0, 16 );
        const std::uint32_t object_count = root.m_Info >> 5;
        const std::uint32_t children = Reader::ChildrenOf( root, 0 );

        if (object_count == 0 || object_count > MAX_OBJECTS || reader.Bytes( list, static_cast<std::size_t>(object_count) * 16 ) == nullptr)
            return false;

        // 'Opaque' materials hide what is behind them. Moving ones [water] and shadows on the ground hide nothing, all others
        // may have holes in their texture [leaves, fences].
        std::vector<SightMaterial> materials;
        const std::uint8_t * way_points = nullptr;
        std::size_t way_point_count = 0;

        for (std::uint32_t i = 0; i < root.m_Count; ++i)
        {
            Entry child = {};
            const std::uint32_t position = children + i * 16;

            if (!reader.Get( position, child ))
                return false;

            const std::uint32_t at = Reader::DataOf( child, position, 1 );
            const std::size_t bytes = child.m_Info >> 8;

            if (child.m_Tag == TAG_SIMD)
            {
                way_points = reader.Bytes( at, bytes );
                way_point_count = bytes / WAYPOINT_SIZE;
            }
            else if ((child.m_Tag >> 16) == LEAF_MATERIAL && bytes >= 0x2C)
            {
                const std::uint8_t * material = reader.Bytes( at, 0x2C );
                const std::uint32_t number = child.m_Tag & 0xFFFF;

                if (material == nullptr)
                    continue;
                if (materials.size() <= number)
                    materials.resize( number + 1 );

                // +10h name of the shader, +28h name of the image.
                const std::string_view shader( reinterpret_cast<const char *>(material) + 0x10,
                    ::strnlen( reinterpret_cast<const char *>(material) + 0x10, 16 ) );
                materials[number].m_Kind = shader == "Opaque" ? SightMaterial::KIND_SOLID :
                    shader.starts_with( "S_" ) || shader.find( "UVA" ) != std::string_view::npos ? SightMaterial::KIND_CLEAR : SightMaterial::KIND_HOLES;
                std::memcpy( materials[number].m_Image.data(), material + 0x28, 4 );
            }
        }

        ReadMasks( image_path, materials, geometry.m_Masks );
        geometry.m_FirstEntry = list;
        geometry.m_Objects.resize( object_count );
        std::vector<float> with_holes;

        for (std::uint32_t i = 0; i < object_count; ++i)
        {
            Entry node = {};
            const std::uint32_t position = list + i * 16;

            if (!reader.Get( position, node ) || node.m_Tag != TAG_ARTI)
                continue;

            const std::uint32_t leaves = Reader::ChildrenOf( node, position );

            if (node.m_Count > 0x10000 || reader.Bytes( leaves, static_cast<std::size_t>(node.m_Count) * 16 ) == nullptr)
                continue;

            SightObject & object = geometry.m_Objects[i];
            Positions positions;
            TextureCoordinates coordinates;
            float matrix[16];
            bool is_template = true;

            for (std::uint32_t k = 0; k < node.m_Count; ++k)
            {
                Entry leaf = {};
                const std::uint32_t leaf_position = leaves + k * 16;
                reader.Get( leaf_position, leaf );
                const std::uint32_t at = Reader::DataOf( leaf, leaf_position, 1 );
                const std::uint32_t bytes = leaf.m_Info >> 8;
                const std::uint32_t kind = leaf.m_Tag >> 16;

                if (leaf.m_Tag == TAG_BASE)
                {
                    // +0 flags, +0Ch number of levels, +6Eh range of each level [12 bytes apart].
                    std::uint32_t flags = 0;
                    std::uint32_t levels = 0;
                    std::uint16_t range = 0;

                    if (reader.Get( at, flags ) && reader.Get( at + 0x0C, levels ) && levels > 0 && levels < 8 &&
                        reader.Get( at + 0x6E + 12 * (levels - 1), range ))
                    {
                        is_template = (flags & BASE_TEMPLATE) != 0;
                        object.m_Range = range;
                    }
                }
                else if (kind == LEAF_POSITIONS && (leaf.m_Info & LEAF_LEVEL_OR_FRAME) == 0)
                {
                    positions.m_Data = reader.Bytes( at, bytes );
                    positions.m_Size = positions.m_Data != nullptr ? bytes : 0;
                }
                else if (kind == LEAF_TEXTURE && (leaf.m_Info & LEAF_LEVEL_OR_FRAME) == 0)
                {
                    coordinates.m_Data = reader.Bytes( at, bytes );
                    coordinates.m_Size = coordinates.m_Data != nullptr ? bytes : 0;
                }
                else if (kind == LEAF_MATRIX && reader.Get( at, matrix ))
                {
                    positions.m_Matrix = matrix;
                }
            }

            if (is_template || positions.m_Data == nullptr)
                continue;

            bool flip = false;

            if (positions.m_Matrix != nullptr)
            {
                const float * m = matrix;
                flip = m[0] * (m[5] * m[10] - m[6] * m[9]) - m[1] * (m[4] * m[10] - m[6] * m[8]) + m[2] * (m[4] * m[9] - m[5] * m[8]) < 0.0f;
            }

            object.m_First = static_cast<std::uint32_t>(geometry.m_Corners.size() / 9);
            object.m_FirstHole = static_cast<std::uint32_t>(geometry.m_Holes.size());
            with_holes.clear();

            for (std::uint32_t k = 0; k < node.m_Count; ++k)
            {
                Entry leaf = {};
                const std::uint32_t leaf_position = leaves + k * 16;
                reader.Get( leaf_position, leaf );

                if ((leaf.m_Tag >> 16) != LEAF_PRIMITIVE || (leaf.m_Info & LEAF_LEVEL_OR_FRAME) != 0)
                    continue;

                const std::size_t bytes = leaf.m_Info >> 8;
                const std::uint8_t * primitive = reader.Bytes( Reader::DataOf( leaf, leaf_position, 1 ), bytes );

                if (primitive == nullptr || bytes < 0x30)
                    continue;

                std::uint16_t number = 0;
                std::memcpy( &number, primitive + 4, sizeof( number ) );
                const SightMaterial material = number < materials.size() ? materials[number] : SightMaterial();
                const bool solid = material.m_Kind == SightMaterial::KIND_SOLID ||
                    (material.m_Kind == SightMaterial::KIND_HOLES && material.m_Mask == SightHole::NO_MASK);
                ReadPrimitive( primitive, bytes, leaf.m_Count, positions, coordinates, flip, material.m_Mask, solid ? geometry.m_Corners : with_holes,
                    solid ? nullptr : &geometry.m_Holes );
            }

            object.m_Solid = static_cast<std::uint32_t>(geometry.m_Corners.size() / 9) - object.m_First;
            geometry.m_Corners.insert( geometry.m_Corners.end(), with_holes.begin(), with_holes.end() );
            object.m_Count = static_cast<std::uint32_t>(geometry.m_Corners.size() / 9) - object.m_First;

            if (object.m_Count != 0)
                SetSphere( geometry.m_Corners, object );
        }

        // One place every 'PLACE_SPACING' along each section of the route.
        float last[3] = {};
        float before[3] = {};
        bool started = false;

        for (std::size_t i = 0; way_points != nullptr && i < way_point_count; ++i)
        {
            float point[3];
            std::memcpy( point, way_points + i * WAYPOINT_SIZE + 4, sizeof( point ) );

            if (!std::isfinite( point[0] ) || !std::isfinite( point[1] ) || !std::isfinite( point[2] ))
                continue;

            const bool jump = !started || DistanceSquared( point, before ) > 30.0f * 30.0f;
            std::memcpy( before, point, sizeof( before ) );

            if (!jump && DistanceSquared( point, last ) < (PLACE_SPACING - 1.0f) * (PLACE_SPACING - 1.0f))
                continue;

            started = true;
            std::memcpy( last, point, sizeof( last ) );

            point[1] += PLACE_LOW;
            places.push_back( { { point[0], point[1], point[2] }, false } );

            const float high = std::min( PLACE_HIGH, PLACE_LOW + RoofHeight( geometry, point, PLACE_HIGH ) - ROOF_GAP );

            if (high >= PLACE_HIGH_LEAST)
                places.push_back( { { point[0], point[1] - PLACE_LOW + high, point[2] }, false } );
        }

        return !geometry.m_Corners.empty();
    }


    void ReadSightCameras(
        const std::string & path,
        std::vector<SightPlace> & places
    )
    {
        const UniqueFileHandle file( ::CreateFileA( path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING,
            FILE_ATTRIBUTE_NORMAL, nullptr ) );

        if (!file.IsValid())
            return;

        const DWORD size = ::GetFileSize( file.Get(), nullptr );

        if (size == 0 || size > 4u * 1024u * 1024u)
            return;

        std::string text( size, '\0' );
        DWORD read = 0;

        if (::ReadFile( file.Get(), text.data(), size, &read, nullptr ) == FALSE)
            return;

        text.resize( read );
        constexpr std::string_view KEY = "CAMERA_ELEMENT";

        // The position is on the line after the key.
        for (std::size_t at = text.find( KEY ); at != std::string::npos; at = text.find( KEY, at + KEY.size() ))
        {
            const std::size_t line = text.find( '\n', at );
            SightPlace place;
            place.m_Camera = true;

            if (line == std::string::npos)
                break;

            const char * cursor = text.c_str() + line + 1;
            int numbers = 0;

            for (float & value : place.m_Position)
            {
                char * end = nullptr;
                value = std::strtof( cursor, &end );
                numbers += end != cursor && std::isfinite( value );
                cursor = end;
            }

            if (numbers == 3)
                places.push_back( place );
        }
    }


    void SightRenderer::DrawObject(
        const SightGeometry & geometry,
        std::uint32_t number,
        const float * eye,
        bool solid,
        bool hides,
        std::vector<std::uint8_t> & seen
    )
    {
        const SightObject & object = geometry.m_Objects[number];
        const float x = object.m_Sphere[0] - eye[0];
        const float z = object.m_Sphere[2] - eye[2];
        const float radius = object.m_Sphere[3];
        const float wide = radius * 1.41422f;

        // Forward and right axis of the four pictures.
        const float forward[4] = { x, z, -x, -z };
        const float right[4] = { z, -x, -z, x };
        bool use[4];
        bool any = false;

        for (int f = 0; f < 4; ++f)
        {
            use[f] = forward[f] > -radius && forward[f] + right[f] > -wide && forward[f] - right[f] > -wide;
            any = any || use[f];
        }

        if (!any)
            return;

        const std::uint32_t first = solid ? 0 : object.m_Solid;
        const std::uint32_t last = solid ? object.m_Solid : object.m_Count;
        const float * triangle = geometry.m_Corners.data() + (static_cast<std::size_t>(object.m_First) + first) * 9;
        const SightHole * hole = solid ? nullptr : geometry.m_Holes.data() + object.m_FirstHole;

        for (std::uint32_t t = first; t < last; ++t, triangle += 9)
        {
            const SightHole * texture = solid ? nullptr : hole + (t - first);
            const std::uint8_t * mask = texture != nullptr && texture->m_Mask != SightHole::NO_MASK ? geometry.m_Masks[texture->m_Mask].m_Cells.data() : nullptr;

            if (!solid && hides && mask == nullptr)
                continue;

            float p[3][3];

            for (int i = 0; i < 3; ++i)
                for (int j = 0; j < 3; ++j)
                    p[i][j] = triangle[i * 3 + j] - eye[j];

            // Leaves may be drawn from both sides, so they can be seen from both but only hide from the front.
            if (solid || hides)
            {
                // The game does not draw back faces. The outside of the track's faces lies opposite to the cross product.
                const float a[3] = { p[1][0] - p[0][0], p[1][1] - p[0][1], p[1][2] - p[0][2] };
                const float b[3] = { p[2][0] - p[0][0], p[2][1] - p[0][1], p[2][2] - p[0][2] };
                const float side = p[0][0] * (a[1] * b[2] - a[2] * b[1]) + p[0][1] * (a[2] * b[0] - a[0] * b[2]) +
                    p[0][2] * (a[0] * b[1] - a[1] * b[0]);

                if (side <= 0.0f)
                    continue;
            }

            for (int f = 0; f < 4; ++f)
            {
                if (!use[f])
                    continue;

                // Right, up, forward, texture.
                float v[3][5] = {};
                int behind = 0;
                int left_out = 0;
                int right_out = 0;

                for (int i = 0; i < 3; ++i)
                {
                    v[i][0] = f == 0 ? p[i][2] : f == 1 ? -p[i][0] : f == 2 ? -p[i][2] : p[i][0];
                    v[i][1] = p[i][1];
                    v[i][2] = f == 0 ? p[i][0] : f == 1 ? p[i][2] : f == 2 ? -p[i][0] : -p[i][2];
                    if (mask != nullptr)
                    {
                        v[i][3] = texture->m_Uv[i][0] * static_cast<float>(SightMask::SIZE);
                        v[i][4] = texture->m_Uv[i][1] * static_cast<float>(SightMask::SIZE);
                    }
                    behind += v[i][2] < NEAR_PLANE;
                    left_out += v[i][0] < -v[i][2];
                    right_out += v[i][0] > v[i][2];
                }

                if (behind == 3 || left_out == 3 || right_out == 3)
                    continue;

                float s[4][5];
                int count = 0;

                for (int i = 0; i < 3; ++i)
                {
                    const float * a = v[i];
                    const float * b = v[(i + 1) % 3];

                    if (a[2] >= NEAR_PLANE)
                    {
                        std::memcpy( s[count++], a, sizeof( s[0] ) );
                    }
                    if ((a[2] >= NEAR_PLANE) != (b[2] >= NEAR_PLANE))
                    {
                        const float cut = (NEAR_PLANE - a[2]) / (b[2] - a[2]);
                        for (int j = 0; j < 5; ++j)
                            s[count][j] = a[j] + (b[j] - a[j]) * cut;
                        ++count;
                    }
                }

                for (int i = 0; i < count; ++i)
                {
                    const float inverse = 1.0f / s[i][2];
                    s[i][0] = (s[i][0] * inverse * 0.5f + 0.5f) * static_cast<float>(WIDTH);
                    s[i][1] = static_cast<float>(HEIGHT) * 0.5f - s[i][1] * inverse * static_cast<float>(WIDTH) * 0.5f;
                    s[i][2] = inverse;
                    s[i][3] *= inverse;
                    s[i][4] *= inverse;
                }

                for (int i = 1; i + 1 < count; ++i)
                {
                    const float * a = s[0];
                    const float * b = s[i];
                    const float * c = s[i + 1];
                    const float top = std::min( { a[1], b[1], c[1] } );
                    const float bottom = std::max( { a[1], b[1], c[1] } );

                    if (bottom <= 0.0f || top >= static_cast<float>(HEIGHT))
                        continue;

                    const double area = (static_cast<double>(b[0]) - a[0]) * (static_cast<double>(c[1]) - a[1]) -
                        (static_cast<double>(c[0]) - a[0]) * (static_cast<double>(b[1]) - a[1]);

                    if (std::fabs( area ) < 1.0e-9)
                        continue;

                    // Depth and texture coordinates over depth are linear on the screen.
                    float slope_x[3] = {};
                    float slope_y[3] = {};

                    for (int k = 0; k < (mask != nullptr ? 3 : 1); ++k)
                    {
                        const double to_b = static_cast<double>(b[2 + k]) - a[2 + k];
                        const double to_c = static_cast<double>(c[2 + k]) - a[2 + k];
                        slope_x[k] = static_cast<float>((to_b * (static_cast<double>(c[1]) - a[1]) - to_c * (static_cast<double>(b[1]) - a[1])) / area);
                        slope_y[k] = static_cast<float>((to_c * (static_cast<double>(b[0]) - a[0]) - to_b * (static_cast<double>(c[0]) - a[0])) / area);
                    }

                    // Rows and columns whose centres lie inside.
                    const int first_row = static_cast<int>(std::ceil( std::max( top, 0.0f ) - 0.5f ));
                    const int last_row = static_cast<int>(std::ceil( std::min( bottom, static_cast<float>(HEIGHT) ) - 0.5f )) - 1;

                    for (int row = std::max( first_row, 0 ); row <= last_row; ++row)
                    {
                        const float at = static_cast<float>(row) + 0.5f;
                        float from = 1.0e30f;
                        float to = -1.0e30f;
                        const float * edge[4] = { a, b, c, a };

                        for (int e = 0; e < 3; ++e)
                        {
                            const float * u = edge[e];
                            const float * w = edge[e + 1];

                            if ((u[1] <= at) == (w[1] <= at))
                                continue;

                            const float cross = u[0] + (w[0] - u[0]) * ((at - u[1]) / (w[1] - u[1]));
                            from = std::min( from, cross );
                            to = std::max( to, cross );
                        }

                        from = std::max( from, 0.0f );
                        to = std::min( to, static_cast<float>(WIDTH) );

                        if (from >= to)
                            continue;

                        const int first_column = static_cast<int>(std::ceil( from - 0.5f ));
                        const int last_column = static_cast<int>(std::ceil( to - 0.5f )) - 1;
                        const std::size_t line = static_cast<std::size_t>(f * HEIGHT + row) * WIDTH;
                        float * depth = m_Depth.data() + line;
                        std::uint16_t * owner = m_Owner.data() + line;
                        const float start = a[2] + (at - a[1]) * slope_y[0] - a[0] * slope_x[0];
                        const float start_u = a[3] + (at - a[1]) * slope_y[1] - a[0] * slope_x[1];
                        const float start_v = a[4] + (at - a[1]) * slope_y[2] - a[0] * slope_x[2];

                        const auto cell = [&]( int column, float value ) -> std::uint8_t
                        {
                            const float x = static_cast<float>(column) + 0.5f;
                            const int u = static_cast<int>(std::floor( (start_u + x * slope_x[1]) / value ));
                            const int w = static_cast<int>(std::floor( (start_v + x * slope_x[2]) / value ));
                            return mask[(w & (SightMask::SIZE - 1)) * SightMask::SIZE + (u & (SightMask::SIZE - 1))];
                        };

                        if (hides)
                        {
                            for (int column = first_column; column <= last_column; ++column)
                            {
                                const float value = start + (static_cast<float>(column) + 0.5f) * slope_x[0];
                                if (value > depth[column] && (mask == nullptr || cell( column, value ) == SightMask::CELL_SOLID))
                                {
                                    depth[column] = value;
                                    owner[column] = static_cast<std::uint16_t>(number);
                                }
                            }
                        }
                        else
                        {
                            for (int column = first_column; column <= last_column; ++column)
                            {
                                const float value = start + (static_cast<float>(column) + 0.5f) * slope_x[0];
                                if (value > 0.0f && value >= depth[column] && (mask == nullptr || cell( column, value ) != SightMask::CELL_EMPTY))
                                {
                                    seen[number] = 1;
                                    return;
                                }
                            }
                        }
                    }
                }
            }
        }
    }


    void SightRenderer::Draw(
        const SightGeometry & geometry,
        const float * eye,
        std::vector<std::uint8_t> & seen
    )
    {
        const std::size_t pixels = static_cast<std::size_t>(4) * WIDTH * HEIGHT;
        const std::size_t objects = geometry.m_Objects.size();
        m_Depth.assign( pixels, 0.0f );
        m_Owner.assign( pixels, NOTHING );
        seen.assign( objects, 0 );
        m_Gap.resize( objects );
        m_Order.clear();

        for (std::uint32_t i = 0; i < objects; ++i)
        {
            const SightObject & object = geometry.m_Objects[i];
            if (object.m_Count == 0)
                continue;

            m_Gap[i] = std::sqrt( DistanceSquared( object.m_Sphere, eye ) ) - object.m_Sphere[3];
            m_Order.push_back( i );
        }

        // Near ones first, most of the far pixels are then already covered.
        std::sort( m_Order.begin(), m_Order.end(), [&]( std::uint32_t a, std::uint32_t b ) { return m_Gap[a] < m_Gap[b]; } );

        for (const std::uint32_t i : m_Order)
        {
            if (m_Gap[i] > geometry.m_Objects[i].m_Range)
                continue;

            DrawObject( geometry, i, eye, true, true, seen );
            DrawObject( geometry, i, eye, false, true, seen );
        }

        for (const std::uint16_t owner : m_Owner)
        {
            if (owner != NOTHING)
                seen[owner] = 1;
        }

        // What hides nothing is only tested against the finished depth.
        for (const std::uint32_t i : m_Order)
        {
            if (seen[i] == 0 && m_Gap[i] > geometry.m_Objects[i].m_Range)
                DrawObject( geometry, i, eye, true, false, seen );
            if (seen[i] == 0)
                DrawObject( geometry, i, eye, false, false, seen );
        }
    }


    struct SightTrack::ThreadStart
    {
        std::shared_ptr<SightTrack> m_Track;
        HMODULE m_Module = nullptr;
        bool m_First = false;
    };


    std::shared_ptr<SightTrack> SightTrack::Create(
        std::vector<std::uint8_t> copy,
        std::string path,
        const SightTrack * previous,
        const float * focus
    )
    {
        auto track = std::make_shared<SightTrack>();
        track->m_Copy = std::move( copy );
        track->m_Path = std::move( path );
        track->SetFocus( focus );
        track->m_StartTime = Microseconds();

        if (previous != nullptr && previous->IsReady())
            track->m_Previous = previous->m_Results;

        return track;
    }


    void SightTrack::SetFocus(
        const float * position
    )
    {
        for (std::size_t j = 0; j < m_Focus.size(); ++j)
            m_Focus[j].store( position[j], std::memory_order_relaxed );
    }


    bool SightTrack::StartThread(
        bool first
    )
    {
        auto start = std::make_unique<ThreadStart>();
        start->m_Track = shared_from_this();
        start->m_First = first;

        // The thread holds the module, so it can never be unloaded under it. Nobody waits for the threads.
        if (::GetModuleHandleExW( GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS, reinterpret_cast<const wchar_t *>(&SightTrack::ThreadProc),
            &start->m_Module ) == FALSE)
            return false;

        m_Threads.fetch_add( 1 );
        const UniqueHandle thread( ::CreateThread( nullptr, 256 * 1024, &ThreadProc, start.get(), CREATE_SUSPENDED | STACK_SIZE_PARAM_IS_A_RESERVATION,
            nullptr ) );

        if (!thread)
        {
            m_Threads.fetch_sub( 1 );
            ::FreeLibrary( start->m_Module );
            return false;
        }

        static_cast<void>(start.release());
        ::SetThreadPriority( thread.Get(), THREAD_PRIORITY_LOWEST );
        ::ResumeThread( thread.Get() );
        return true;
    }


    void SightTrack::Start()
    {
        if (!StartThread( true ))
            LOG_WARN( "Track sight: no background thread, error {}, the walls decide alone", ::GetLastError() );
    }


    unsigned long __stdcall SightTrack::ThreadProc(
        void * parameter
    )
    {
        HMODULE module = nullptr;

        {
            const std::unique_ptr<ThreadStart> start( static_cast<ThreadStart *>(parameter) );
            const std::shared_ptr<SightTrack> track = std::move( start->m_Track );
            module = start->m_Module;

            try
            {
                bool ok = true;

                if (start->m_First)
                {
                    ok = track->Prepare();

                    if (!ok && !track->m_Cancel.load())
                        LOG_WARN( "Track sight: the track could not be read, the walls decide alone" );

                    // A quarter of the processors, the game and the driver keep the rest.
                    const int more = std::clamp( static_cast<int>(::GetActiveProcessorCount( ALL_PROCESSOR_GROUPS )) / 4, 1, 4 ) - 1;
                    for (int i = 0; ok && i < more; ++i)
                        track->StartThread( false );
                }

                if (ok)
                    track->Work();
            }
            catch (const std::exception & error)
            {
                LOG_WARN( "Track sight: stopped, {}", error.what() );
            }

            // The last one cleans up, only the table stays.
            if (track->m_Threads.fetch_sub( 1 ) == 1)
            {
                track->m_Geometry = {};

                if (track->IsReady() && !track->m_Cancel.load())
                {
                    LOG_INFO( "Track sight: {} of {} places done after {:.1f} s, {:.1f} s of processor time", track->GetDone(),
                        track->GetPlaces().size(), static_cast<double>(Microseconds() - track->m_StartTime) * 1.0e-6, track->GetBusySeconds() );
                }
            }
        }

        ::FreeLibraryAndExitThread( module, 0 );
    }


    bool SightTrack::Prepare()
    {
        std::vector<SightPlace> places;
        const bool read = ReadSightGeometry( m_Copy.data(), m_Copy.size(), m_Path + ".fsh", m_Geometry, places );
        std::vector<std::uint8_t>().swap( m_Copy );

        if (!read || m_Cancel.load())
            return false;

        ReadSightCameras( m_Path + "_cameras.scn", places );

        if (places.empty())
            return false;

        std::uint64_t hash = 0xCBF29CE484222325ull;
        hash = Mix( hash, m_Geometry.m_Corners.data(), m_Geometry.m_Corners.size() * sizeof( float ) );

        hash = Mix( hash, m_Geometry.m_Masks.data(), m_Geometry.m_Masks.size() * sizeof( SightMask ) );

        for (const SightPlace & place : places)
            hash = Mix( hash, place.m_Position, sizeof( place.m_Position ) );

        if (m_Previous && m_Previous->m_Hash == hash && m_Previous->m_Objects == m_Geometry.m_Objects.size() &&
            m_Previous->m_FirstEntry == m_Geometry.m_FirstEntry)
        {
            m_Results = m_Previous;
        }
        else
        {
            auto results = std::make_shared<Results>();
            results->m_Hash = hash;
            results->m_FirstEntry = m_Geometry.m_FirstEntry;
            results->m_Objects = static_cast<std::uint32_t>(m_Geometry.m_Objects.size());
            results->m_Words = (results->m_Objects + 31) / 32;
            results->m_Bits.resize( places.size() * results->m_Words );
            results->m_State = std::make_unique<std::atomic<std::uint8_t>[]>( places.size() );
            results->m_Places = std::move( places );
            m_Results = std::move( results );
        }

        m_Previous.reset();
        LOG_INFO( "Track sight: {} objects, {} triangles, {} textures with holes, {} places, {} already done, read in {:.0f} ms", m_Results->m_Objects,
            m_Geometry.m_Corners.size() / 9, m_Geometry.m_Masks.size(), m_Results->m_Places.size(), m_Results->m_Done.load(),
            static_cast<double>(Microseconds() - m_StartTime) * 1.0e-3 );
        m_Ready.store( true, std::memory_order_release );
        return true;
    }


    int SightTrack::PickPlace()
    {
        const std::scoped_lock lock( m_PickLock );
        const float focus[3] = { m_Focus[0].load( std::memory_order_relaxed ), m_Focus[1].load( std::memory_order_relaxed ),
            m_Focus[2].load( std::memory_order_relaxed ) };

        for (;; )
        {
            int best = -1;
            float best_distance = 0.0f;

            for (std::size_t i = 0; i < m_Results->m_Places.size(); ++i)
            {
                if (m_Results->m_State[i].load( std::memory_order_relaxed ) != PLACE_OPEN)
                    continue;

                const float distance = DistanceSquared( m_Results->m_Places[i].m_Position, focus );

                if (best < 0 || distance < best_distance)
                {
                    best = static_cast<int>(i);
                    best_distance = distance;
                }
            }

            if (best < 0)
                return -1;

            // A thread of the previous load of this track may have taken it.
            std::uint8_t expected = PLACE_OPEN;
            if (m_Results->m_State[best].compare_exchange_strong( expected, PLACE_BUSY ))
                return best;
        }
    }


    void SightTrack::Work()
    {
        SightRenderer renderer;
        std::vector<std::uint8_t> seen;
        Results & results = *m_Results;

        // Reserved up front, so nothing can fail between taking a place and finishing it.
        seen.reserve( results.m_Objects );

        while (!m_Cancel.load( std::memory_order_relaxed ))
        {
            const int place = PickPlace();

            if (place < 0)
                break;

            const std::int64_t begin = Microseconds();

            try
            {
                renderer.Draw( m_Geometry, results.m_Places[place].m_Position, seen );
            }
            catch (...)
            {
                results.m_State[place].store( PLACE_OPEN );
                throw;
            }

            std::uint32_t * bits = results.m_Bits.data() + static_cast<std::size_t>(place) * results.m_Words;

            for (std::uint32_t i = 0; i < results.m_Objects; ++i)
            {
                if (seen[i] != 0)
                    bits[i / 32] |= 1u << (i % 32);
            }

            results.m_State[place].store( PLACE_DONE, std::memory_order_release );
            results.m_Done.fetch_add( 1, std::memory_order_release );
            results.m_BusyMicroseconds.fetch_add( Microseconds() - begin );
        }
    }


    bool SightTrack::ComputeAll(
        int threads
    )
    {
        if (!Prepare())
            return false;

        // The calling thread counts as well, the last one frees the geometry.
        m_Threads.fetch_add( 1 );

        for (int i = 0; i < threads; ++i)
            StartThread( false );

        Work();
        m_Threads.fetch_sub( 1 );

        while (m_Threads.load() != 0)
            ::Sleep( 1 );

        return true;
    }


    bool SightTrack::Collect(
        const float * position,
        std::vector<std::uint32_t> & bits
    ) const
    {
        const Results & results = *m_Results;
        const std::size_t count = results.m_Places.size();
        bits.assign( results.m_Words, 0 );

        const auto add = [&]( std::size_t place )
        {
            if (results.m_State[place].load( std::memory_order_acquire ) != PLACE_DONE)
                return;

            const std::uint32_t * from = results.m_Bits.data() + place * results.m_Words;
            for (std::uint32_t i = 0; i < results.m_Words; ++i)
                bits[i] |= from[i];
        };

        std::size_t nearest = 0;
        float squared = 1.0e30f;

        for (std::size_t i = 0; i < count; ++i)
        {
            const float distance = DistanceSquared( results.m_Places[i].m_Position, position );
            if (distance < squared)
            {
                squared = distance;
                nearest = i;
            }
        }

        if (squared > COLLECT_LIMIT * COLLECT_LIMIT)
            return false;

        if (results.m_Places[nearest].m_Camera && squared < CAMERA_EXACT * CAMERA_EXACT &&
            results.m_State[nearest].load( std::memory_order_acquire ) == PLACE_DONE)
        {
            add( nearest );
            return true;
        }

        const float reach = std::sqrt( squared ) + COLLECT_MARGIN;

        for (std::size_t i = 0; i < count; ++i)
        {
            if (DistanceSquared( results.m_Places[i].m_Position, position ) <= reach * reach)
                add( i );
        }

        return true;
    }


    TrackSight & TrackSight::GetInstance()
    {
        static TrackSight instance;
        return instance;
    }


    void TrackSight::Follow(
        const float * camera
    )
    {
        namespace site = game::detail;

        // 'Trk_World' at 628960: +0 path without extension, +4 container data, +8 file object with +8 size of the data.
        const auto * world = *hook::Ptr<const std::uint8_t *>( site::OCCLUSION_TRACK_MAP );
        const auto * path = *reinterpret_cast<const char * const *>(world);
        const auto * container = *reinterpret_cast<const std::uint8_t * const *>(world + 4);
        const auto * file = *reinterpret_cast<const std::uint8_t * const *>(world + 8);
        const std::uint32_t size = file != nullptr ? *reinterpret_cast<const std::uint32_t *>(file + 8) : 0;

        if (container == m_Container && size == m_Size && path != nullptr && m_Path == path)
            return;

        const std::shared_ptr<SightTrack> old = std::move( m_Track );
        m_Track.reset();

        for (View & view : m_Views)
            view.m_Valid = false;

        if (old)
            old->Cancel();

        m_Container = container;
        m_Size = size;
        m_Path = path != nullptr ? path : "";

        if (container == nullptr || path == nullptr || size < sizeof( Entry ) || size > MAX_CONTAINER)
        {
            LOG_WARN( "Track sight: no track data at {:08X} [{} bytes], the walls decide alone", reinterpret_cast<std::uintptr_t>(container), size );
            return;
        }

        try
        {
            const std::int64_t begin = Microseconds();
            std::vector<std::uint8_t> copy( size );
            SIZE_T read = 0;

            // Fails instead of crashing on memory that is not there. All offsets in the container are relative, the
            // copy is complete in itself and the game may free the track at any time.
            if (::ReadProcessMemory( ::GetCurrentProcess(), container, copy.data(), size, &read ) == FALSE || read != size)
            {
                LOG_WARN( "Track sight: the track data could not be copied, error {}, the walls decide alone", ::GetLastError() );
                return;
            }

            LOG_INFO( "Track sight: '{}' {:.1f} MB copied in {:.1f} ms", m_Path, static_cast<double>(size) / 1048576.0,
                static_cast<double>(Microseconds() - begin) * 1.0e-3 );
            m_Track = SightTrack::Create( std::move( copy ), m_Path, old.get(), camera );
            m_Track->Start();
        }
        catch (const std::exception & error)
        {
            m_Track.reset();
            LOG_WARN( "Track sight: {}, the walls decide alone", error.what() );
        }
    }


    void TrackSight::LogKept()
    {
        // About once a minute, also shows that the table is in use at all.
        constexpr std::uint64_t LOG_INTERVAL = 60000;
        const std::uint64_t now = ::GetTickCount64();

        m_KeptObjects += m_KeptNow;
        m_KeptMost = std::max( m_KeptMost, m_KeptNow );
        m_KeptNow = 0;
        ++m_ViewsSinceLog;

        if (m_LogTime == 0)
        {
            m_LogTime = now;
        }
        else if (now - m_LogTime >= LOG_INTERVAL)
        {
            LOG_INFO( "Track sight: {:.1f} objects kept per view, most {}, {} views", static_cast<double>(m_KeptObjects) / m_ViewsSinceLog, m_KeptMost,
                m_ViewsSinceLog );
            m_LogTime = now;
            m_KeptObjects = 0;
            m_KeptMost = 0;
            m_ViewsSinceLog = 0;
        }
    }


    void TrackSight::BeginView(
        const float * camera
    )
    {
        LogKept();
        m_Current = nullptr;
        Follow( camera );

        if (!m_Track || !m_Track->IsReady())
            return;

        const std::uint32_t done = m_Track->GetDone();
        View * found = nullptr;

        // The main view and the mirror take turns.
        for (View & view : m_Views)
        {
            if (view.m_Valid && DistanceSquared( view.m_Position, camera ) < VIEW_STEP * VIEW_STEP)
            {
                found = &view;
                break;
            }
        }

        if (found == nullptr)
        {
            found = &m_Views[m_NextView];
            m_NextView = (m_NextView + 1) % VIEW_COUNT;
            found->m_Valid = false;
        }

        if (!found->m_Valid || found->m_Done != done)
        {
            m_Track->SetFocus( camera );
            std::memcpy( found->m_Position, camera, sizeof( found->m_Position ) );
            found->m_Near = m_Track->Collect( camera, found->m_Bits );
            found->m_Done = done;
            found->m_Valid = true;
        }

        if (found->m_Near)
            m_Current = found;
    }


    bool TrackSight::IsVisible(
        const void * cell_entry,
        const float * camera
    )
    {
        // The game counts every culling pass, main view and mirror.
        const std::uint32_t number = hook::Ref<std::uint32_t>( TRACK_VIEW_COUNTER );

        if (!m_HasViewNumber || number != m_ViewNumber)
        {
            m_ViewNumber = number;
            m_HasViewNumber = true;
            BeginView( camera );
        }

        if (m_Current == nullptr)
            return false;

        const auto * entry = static_cast<const std::uint8_t *>(cell_entry);
        const auto * bundle = *reinterpret_cast<const std::uint8_t * const *>(entry + CELL_ENTRY_BUNDLE);
        const std::uint32_t index = *reinterpret_cast<const std::uint16_t *>(entry + CELL_ENTRY_INDEX);
        const auto * list = *reinterpret_cast<const std::uint32_t * const *>(bundle + BUNDLE_LIST);

        if (list == nullptr)
            return false;

        const std::uint32_t first = static_cast<std::uint32_t>(reinterpret_cast<std::uintptr_t>(m_Container)) + m_Track->GetFirstEntry();
        const std::uint32_t object = (list[index * 2 + 1] - first) / 16;

        if (object >= m_Track->GetObjectCount() || (m_Current->m_Bits[object / 32] >> (object % 32) & 1u) == 0)
            return false;

        ++m_KeptNow;
        return true;
    }


    void TrackSight::Stop()
    {
        if (m_Track)
            m_Track->Cancel();

        m_Track.reset();
        m_Current = nullptr;
        m_Container = nullptr;
        m_HasViewNumber = false;
    }
}
