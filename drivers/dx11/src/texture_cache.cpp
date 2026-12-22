#include "texture_cache.h"

#include <windows.h>

#include <cstdio>
#include <vector>

#include "formats.h"

namespace dx11z
{
    namespace
    {
        constexpr std::uint32_t kMagic = 0x43545844u; // "DXTC"

        struct Header
        {
            std::uint32_t m_Magic;
            std::uint32_t m_Version;
            std::uint32_t m_Count;
            std::uint32_t m_Unused;
            std::uint64_t m_Check; // ContentKey of the records
        };

        struct Record
        {
            std::uint64_t m_Key;
            std::uint32_t m_Hash;
            float m_AlphaMid;
            std::uint8_t m_AlphaMin;
            std::uint8_t m_Translucent;
            std::uint8_t m_GlassPage;
            std::uint8_t m_Unused[5];
        };

        static_assert( sizeof( Header ) == 24 && sizeof( Record ) == 24 );

        std::uint64_t Check( const std::vector<Record> & records )
        {
            return formats::ContentKey( records.data(), records.size() * sizeof( Record ), TextureCache::kVersion );
        }
    }

    bool TextureCache::Load(
        const std::string & path
    )
    {
        m_Entries.clear();
        m_Changed = false;
        FILE * file = std::fopen( path.c_str(), "rb" );
        if (!file)
            return false;
        Header header = {};
        std::vector<Record> records;
        bool good = std::fread( &header, sizeof( header ), 1, file ) == 1 && header.m_Magic == kMagic && header.m_Version == kVersion &&
            header.m_Count <= kMaxEntries;
        if (good)
        {
            records.resize( header.m_Count );
            good = std::fread( records.data(), sizeof( Record ), records.size(), file ) == records.size() && Check( records ) == header.m_Check;
        }
        std::fclose( file );
        if (!good)
            return false;
        m_Entries.reserve( records.size() );
        for (const Record & record : records)
            m_Entries.emplace( record.m_Key, TextureContent{ record.m_Hash, record.m_AlphaMid, record.m_AlphaMin, record.m_Translucent != 0,
                record.m_GlassPage != 0 } );
        return true;
    }

    bool TextureCache::Save(
        const std::string & path
    )
    {
        if (!m_Changed)
            return true;
        std::vector<Record> records;
        records.reserve( m_Entries.size() );
        for (const auto & [key, content] : m_Entries)
            records.push_back( { key, content.m_Hash, content.m_AlphaMid, content.m_AlphaMin, static_cast<std::uint8_t>(content.m_Translucent),
                static_cast<std::uint8_t>(content.m_GlassPage), {} } );
        const Header header = { kMagic, kVersion, static_cast<std::uint32_t>(records.size()), 0, Check( records ) };

        const std::string temporary = path + ".tmp";
        FILE * file = std::fopen( temporary.c_str(), "wb" );
        if (!file)
            return false;
        bool good = std::fwrite( &header, sizeof( header ), 1, file ) == 1 &&
            std::fwrite( records.data(), sizeof( Record ), records.size(), file ) == records.size();
        good = std::fclose( file ) == 0 && good;
        good = good && ::MoveFileExA( temporary.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING );
        if (good)
            m_Changed = false;
        else
            ::DeleteFileA( temporary.c_str() );
        return good;
    }

    const TextureContent * TextureCache::Find(
        std::uint64_t key
    ) const
    {
        const auto found = m_Entries.find( key );
        return found != m_Entries.end() ? &found->second : nullptr;
    }

    void TextureCache::Add(
        std::uint64_t key,
        const TextureContent & content
    )
    {
        if (m_Entries.size() >= kMaxEntries)
            m_Entries.clear();
        m_Entries.insert_or_assign( key, content );
        m_Changed = true;
    }
}
