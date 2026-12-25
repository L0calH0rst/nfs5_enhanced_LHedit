// track_bake_file.cpp – The baked light on the disk: one file per track, good only for exactly what it was made from.

#include "track_bake.h"

#include <cstdio>
#include <cstring>
#include <memory>

#include <windows.h>

namespace dx11z
{
    namespace
    {
        constexpr std::uint32_t MAGIC = 0x4C425844; // DXBL
        constexpr std::uint32_t VERSION = BAKE_VERSION;

        struct Head
        {
            std::uint32_t m_Magic, m_Version;
            std::uint64_t m_Key, m_Sum, m_Stamp;
            std::uint32_t m_Width, m_Height, m_LampHeight, m_Places;
            float m_Texel;
            std::uint32_t m_Road, m_NightHeight, m_NightPlaces;
        };
        static_assert( sizeof( Head ) == 64 );

        using Hash = BakeHash;

        std::uint64_t SumOf( const TrackBake & bake )
        {
            Hash hash;
            hash.AddAll( bake.m_Places );
            hash.AddAll( bake.m_Light );
            hash.AddAll( bake.m_LampLight );
            hash.AddAll( bake.m_NightLight );
            hash.AddAll( bake.m_NightPlaces );
            hash.AddAll( bake.m_Shade );
            hash.AddAll( bake.m_Road );
            hash.AddAll( bake.m_Probes );
            return hash.Value();
        }

        void AddSettings( Hash & hash, const BakeSettings & settings )
        {
            const float values[] = { settings.m_Texel, settings.m_NearRoad, settings.m_CornerReach, static_cast<float>(settings.m_Rays), static_cast<float>(settings.m_MostTexels),
                settings.m_Refine ? 1.0f : 0.0f };
            hash.Add( values, sizeof( values ) );
        }

        struct FileCloser
        {
            void operator()( std::FILE * file ) const { std::fclose( file ); }
        };
        using File = std::unique_ptr<std::FILE, FileCloser>;
        File Open( const std::string & path, const char * mode )
        {
            std::FILE * file = nullptr;
            return File( fopen_s( &file, path.c_str(), mode ) == 0 ? file : nullptr );
        }
    }

    std::uint64_t BakeKey( const TrackGeometry & track, const SunLight & light, const TrackSources & sources, const std::vector<std::array<float, 3>> & road,
        const std::vector<std::uint32_t> & whole, const BakeSettings & settings )
    {
        Hash hash;
        for (const TrackVertex & v : track.m_Vertices)
        {
            hash.Add( v.m_Position, sizeof( v.m_Position ) );
            hash.Add( v.m_Normal, 3 );
            hash.Add( v.m_Round, 3 );
        }
        for (const TrackMaterial & material : track.m_Materials)
        {
            const std::uint32_t values[4] = { material.m_Id, material.m_First, material.m_Count, material.m_Opaque ? 1u : 0u };
            hash.Add( values, sizeof( values ) );
        }
        hash.Add( &light, sizeof( light ) );
        hash.AddAll( sources.m_CornerOf );
        hash.AddAll( sources.m_Corners );
        hash.AddAll( track.m_NightFrom );
        hash.AddAll( road );
        hash.AddAll( whole );
        AddSettings( hash, settings );
        return hash.Value();
    }

    std::uint64_t BakeStamp( const std::string & track, const float sun[3], const BakeSettings & settings )
    {
        Hash hash;
        for (const char * ending : { ".crp", ".fsh" })
        {
            WIN32_FILE_ATTRIBUTE_DATA data = {};
            ::GetFileAttributesExA( (track + ending).c_str(), GetFileExInfoStandard, &data );
            hash.Add( &data.ftLastWriteTime, sizeof( data.ftLastWriteTime ) );
            hash.Add( &data.nFileSizeLow, sizeof( data.nFileSizeLow ) );
        }
        hash.Add( sun, 3 * sizeof( float ) );
        AddSettings( hash, settings );
        return hash.Value() | 1; // 0 = none
    }

    bool HasBake( const std::string & path, std::uint64_t stamp )
    {
        const File file = Open( path, "rb" );
        Head head = {};
        return file && std::fread( &head, sizeof( head ), 1, file.get() ) == 1 && head.m_Magic == MAGIC && head.m_Version == VERSION && head.m_Stamp == stamp;
    }

    bool HasBakeKey( const std::string & path, std::uint64_t key )
    {
        const File file = Open( path, "rb" );
        Head head = {};
        return file && std::fread( &head, sizeof( head ), 1, file.get() ) == 1 && head.m_Magic == MAGIC && head.m_Version == VERSION && head.m_Key == key;
    }

    bool StampBake( const std::string & path, std::uint64_t key, std::uint64_t stamp )
    {
        const File file = Open( path, "r+b" );
        Head head = {};
        if (!file || std::fread( &head, sizeof( head ), 1, file.get() ) != 1 || head.m_Magic != MAGIC || head.m_Version != VERSION || head.m_Key != key)
            return false;
        head.m_Stamp = stamp;
        return std::fseek( file.get(), 0, SEEK_SET ) == 0 && std::fwrite( &head, sizeof( head ), 1, file.get() ) == 1 && std::fflush( file.get() ) == 0;
    }

    bool LoadBake( const std::string & path, std::uint64_t key, TrackBake & out )
    {
        out = {};
        const File file = Open( path, "rb" );
        Head head = {};
        if (!file || std::fread( &head, sizeof( head ), 1, file.get() ) != 1 || head.m_Magic != MAGIC || head.m_Version != VERSION || head.m_Key != key ||
            head.m_Width == 0 || head.m_Width > 8192 || head.m_Height > 8192 || head.m_LampHeight > head.m_Height || head.m_NightHeight > head.m_Height || head.m_NightPlaces > (8u << 20) || head.m_Places > (8u << 20) || head.m_Road > 65536)
            return false;
        const std::size_t texels = static_cast<std::size_t>(head.m_Width) * head.m_Height;
        out.m_Width = head.m_Width;
        out.m_Height = head.m_Height;
        out.m_LampHeight = head.m_LampHeight;
        out.m_NightHeight = head.m_NightHeight;
        out.m_Report.m_Texel = head.m_Texel;
        const auto read = [&file]( auto & values, std::size_t number )
        {
            values.resize( number );
            return number == 0 || std::fread( values.data(), sizeof( values[0] ), number, file.get() ) == number;
        };
        if (read( out.m_Places, head.m_Places ) && read( out.m_Light, texels ) && read( out.m_LampLight, static_cast<std::size_t>(head.m_Width) * head.m_LampHeight ) &&
            read( out.m_NightLight, static_cast<std::size_t>(head.m_Width) * head.m_NightHeight ) && read( out.m_NightPlaces, head.m_NightPlaces ) && read( out.m_Shade, texels ) && read( out.m_Road, head.m_Road ) && read( out.m_Probes, static_cast<std::size_t>(head.m_Road) * TrackBake::PROBES_ACROSS ) && SumOf( out ) == head.m_Sum)
        {
            out.PrepareRoad();
            return true;
        }
        out = {};
        return false;
    }

    // Written beside it first: a file that is there is whole.
    bool SaveBake( const std::string & path, std::uint64_t key, const TrackBake & bake, std::uint64_t stamp )
    {
        const std::string beside = path + ".new";
        bool ok = false;
        if (const File file = Open( beside, "wb" ); file)
        {
            const Head head = { MAGIC, VERSION, key, SumOf( bake ), stamp, bake.m_Width, bake.m_Height, bake.m_LampHeight, static_cast<std::uint32_t>(bake.m_Places.size()),
                bake.m_Report.m_Texel, static_cast<std::uint32_t>(bake.m_Road.size()), bake.m_NightHeight,
                static_cast<std::uint32_t>(bake.m_NightPlaces.size()) };
            const auto write = [&file]( const auto & values ) { return values.empty() || std::fwrite( values.data(), sizeof( values[0] ), values.size(), file.get() ) == values.size(); };
            ok = std::fwrite( &head, sizeof( head ), 1, file.get() ) == 1 && write( bake.m_Places ) && write( bake.m_Light ) && write( bake.m_LampLight ) &&
                write( bake.m_NightLight ) && write( bake.m_NightPlaces ) && write( bake.m_Shade ) && write( bake.m_Road ) && write( bake.m_Probes ) && std::fflush( file.get() ) == 0;
        }
        if (ok && ::MoveFileExA( beside.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING ) != 0)
            return true;
        ::DeleteFileA( beside.c_str() );
        return false;
    }
}
