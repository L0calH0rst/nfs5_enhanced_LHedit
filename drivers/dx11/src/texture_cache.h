// texture_cache.h – What TextureUpdate found out about the top level of large pages, kept in a file between the starts of the game.
// The FNV hash of a 1024x1024 page takes 3.3 ms, a car that shows up for the first time in a race brings three of them in one frame.
// The key is made from the content (formats::ContentKey), so a changed or new texture is a new entry and an old one never matches it.
// The file can be deleted at any time.

#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <unordered_map>

namespace dx11z
{
    struct TextureContent
    {
        std::uint32_t m_Hash;
        float m_AlphaMid;
        std::uint8_t m_AlphaMin;
        bool m_Translucent;
        bool m_GlassPage;
    };

    class TextureCache
    {
    public:

        // Raise it when formats::ContentKey, ConvertLevel, MeasureAlpha or the rules in TextureUpdate change: old files are ignored.
        static constexpr std::uint32_t kVersion = 1;
        static constexpr std::size_t kMaxEntries = 32768; // 768 KB, then it starts anew

        // Reads the file once. Returns false when there is none or it is damaged or of another version; the cache is empty then.
        bool Load( const std::string & path );
        // Writes the file when there is something new. The old one stays until the new one is complete.
        bool Save( const std::string & path );

        [[nodiscard]] const TextureContent * Find( std::uint64_t key ) const;
        void Add( std::uint64_t key, const TextureContent & content );
        [[nodiscard]] std::size_t Size() const { return m_Entries.size(); }

    private:

        std::unordered_map<std::uint64_t, TextureContent> m_Entries;
        bool m_Changed = false;
    };
}
