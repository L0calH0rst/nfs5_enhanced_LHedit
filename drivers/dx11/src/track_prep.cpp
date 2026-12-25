#include "track_prep.h"

#include "track_images.h"

#include <cstdio>
#include <cstring>
#include <memory>

#include <windows.h>

namespace dx11z
{
    namespace
    {
        constexpr std::uint32_t MAGIC = 0x50425844; // DXBP

        struct Head
        {
            std::uint32_t m_Magic, m_Version;
            std::uint64_t m_Stamp, m_Shape, m_Key;
        };
        static_assert( sizeof( Head ) == 32 );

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

        std::string PrepFile( const std::string & light )
        {
            return light.substr( 0, light.find_last_of( '.' ) ) + ".prep";
        }

        // The track itself, before any light: a file made from another one does not count.
        std::uint64_t ShapeOf( const TrackGeometry & track )
        {
            BakeHash hash;
            for (const TrackVertex & v : track.m_Vertices)
                hash.Add( v.m_Position, sizeof( v.m_Position ) );
            for (const TrackMaterial & material : track.m_Materials)
            {
                const std::uint32_t values[4] = { material.m_Id, material.m_First, material.m_Count, material.m_Opaque ? 1u : 0u };
                hash.Add( values, sizeof( values ) );
            }
            return hash.Value();
        }

        class Writer
        {
        public:
            explicit Writer( std::FILE * file ) : m_File( file ) {}
            template <typename T>
            void One( const T & value ) { Bytes( &value, sizeof( value ) ); }
            template <typename T>
            void All( const std::vector<T> & values )
            {
                static_assert( std::is_trivially_copyable_v<T> );
                One( static_cast<std::uint32_t>(values.size()) );
                Bytes( values.data(), values.size() * sizeof( T ) );
            }
            bool Finish()
            {
                const std::uint64_t sum = m_Hash.Value();
                return m_Ok && std::fwrite( &sum, sizeof( sum ), 1, m_File ) == 1 && std::fflush( m_File ) == 0;
            }

        private:
            void Bytes( const void * data, std::size_t size )
            {
                m_Hash.Add( data, size );
                m_Ok = m_Ok && (size == 0 || std::fwrite( data, size, 1, m_File ) == 1);
            }
            std::FILE * m_File;
            BakeHash m_Hash;
            bool m_Ok = true;
        };

        class Loader
        {
        public:
            explicit Loader( std::FILE * file ) : m_File( file )
            {
                std::fseek( file, 0, SEEK_END );
                m_Left = static_cast<std::size_t>(std::max( std::ftell( file ), 0l ));
                std::fseek( file, 0, SEEK_SET );
            }
            template <typename T>
            void One( T & value ) { Bytes( &value, sizeof( value ) ); }
            template <typename T>
            void All( std::vector<T> & values )
            {
                static_assert( std::is_trivially_copyable_v<T> );
                std::uint32_t number = 0;
                One( number );
                m_Ok = m_Ok && number <= m_Left / sizeof( T ); // a damaged file must not ask for all the memory
                values.resize( m_Ok ? number : 0 );
                Bytes( values.data(), values.size() * sizeof( T ) );
            }
            [[nodiscard]] bool Ok() const { return m_Ok; }
            bool Finish()
            {
                std::uint64_t sum = 0;
                return m_Ok && std::fread( &sum, sizeof( sum ), 1, m_File ) == 1 && sum == m_Hash.Value();
            }

        private:
            void Bytes( void * data, std::size_t size )
            {
                m_Ok = m_Ok && size <= m_Left && (size == 0 || std::fread( data, size, 1, m_File ) == 1);
                if (!m_Ok)
                    return;
                m_Left -= size;
                m_Hash.Add( data, size );
            }
            std::FILE * m_File;
            std::size_t m_Left = 0;
            BakeHash m_Hash;
            bool m_Ok = true;
        };

        // Everything after the head, the same for writing and reading.
        template <typename Stream, typename Prep>
        void Body( Stream & stream, Prep & prep )
        {
            auto & track = prep.m_Track;
            stream.All( track.m_Vertices );
            stream.All( track.m_Materials );
            stream.One( track.m_SolidVertices );
            stream.One( track.m_AsSolid );
            stream.All( track.m_Lamps );
            stream.All( track.m_LampList );
            stream.All( track.m_Night );
            stream.All( track.m_NightFrom );
            stream.One( track.m_NightSolid );
            stream.All( track.m_NightParts );
            stream.One( prep.m_Light );
            stream.All( prep.m_Whole );
            stream.One( prep.m_LooseOk );
            for (auto * map : { &prep.m_Loose.m_Around, &prep.m_Loose.m_Night, &prep.m_Loose.m_Ground })
            {
                stream.One( map->m_Origin );
                stream.One( map->m_CellSize );
                stream.One( map->m_Width );
                stream.One( map->m_Height );
                stream.All( map->m_Cells );
            }
        }

        bool Load( const std::string & path, std::uint64_t stamp, std::uint64_t shape, TrackPrep & out )
        {
            const File file = Open( path, "rb" );
            if (!file)
                return false;
            Loader stream( file.get() );
            Head head = {};
            stream.One( head );
            if (!stream.Ok() || head.m_Magic != MAGIC || head.m_Version != BAKE_VERSION || head.m_Stamp != stamp || head.m_Shape != shape)
                return false;
            Body( stream, out );
            out.m_Key = head.m_Key;
            return stream.Finish();
        }

        // Written beside it first: a file that is there is whole.
        bool Save( const std::string & path, std::uint64_t stamp, std::uint64_t shape, const TrackPrep & prep )
        {
            const std::string beside = path + ".new";
            bool ok = false;
            if (const File file = Open( beside, "wb" ); file)
            {
                Writer stream( file.get() );
                stream.One( Head{ MAGIC, BAKE_VERSION, stamp, shape, prep.m_Key } );
                Body( stream, prep );
                ok = stream.Finish();
            }
            if (ok && ::MoveFileExA( beside.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING ) != 0)
                return true;
            ::DeleteFileA( beside.c_str() );
            return false;
        }
    }

    void MakePrep( const PrepOrder & order, TrackPrep & prep, const QuietFit * quiet )
    {
        const bool files = order.m_Bake && !order.m_File.empty();
        const std::string path = files ? PrepFile( order.m_File ) : std::string();
        const std::uint64_t shape = files ? ShapeOf( prep.m_Track ) : 0;
        if (files)
        {
            // Without the baked light the sources are needed, and they are not kept.
            TrackPrep kept;
            if (Load( path, order.m_Stamp, shape, kept ) && HasBakeKey( order.m_File, kept.m_Key ))
            {
                kept.m_Road = std::move( prep.m_Road );
                kept.m_Ok = kept.m_Sky = kept.m_Read = true;
                prep = std::move( kept );
                return;
            }
        }
        if (order.m_Bake)
            ReadTrackImages( order.m_Track + ".fsh", prep.m_Track, prep.m_Whole );
        prep.m_Ok = FitSunLight( prep.m_Track, order.m_Sun, 2.0f, prep.m_Light );
        prep.m_Sky = prep.m_Ok && order.m_Sky && FitSkyLight( prep.m_Track, prep.m_Light, order.m_Bake ? &prep.m_Sources : nullptr, quiet );
        prep.m_LooseOk = prep.m_Sky && LooseLight::Build( prep.m_Track, prep.m_Light, prep.m_Loose );
        prep.m_Track.m_Around = {}; // only for LooseLight
        prep.m_Track.m_NightAround = {};
        if (!prep.m_Sky || !files)
            return;
        prep.m_Key = BakeKey( prep.m_Track, prep.m_Light, prep.m_Sources, prep.m_Road, prep.m_Whole, order.m_Settings );
        Save( path, order.m_Stamp, shape, prep );
    }

    bool HasPrep( const std::string & light, std::uint64_t stamp )
    {
        const File file = Open( PrepFile( light ), "rb" );
        Head head = {};
        return file && std::fread( &head, sizeof( head ), 1, file.get() ) == 1 && head.m_Magic == MAGIC && head.m_Version == BAKE_VERSION && head.m_Stamp == stamp && HasBake( light, stamp );
    }
}
