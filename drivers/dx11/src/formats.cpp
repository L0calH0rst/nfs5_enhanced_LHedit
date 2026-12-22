#include "formats.h"

#include <emmintrin.h>

#include <algorithm>
#include <cstring>

namespace dx11z::formats
{
    namespace
    {
        [[nodiscard]] std::uint32_t Expand(
            std::uint32_t value,
            int bits
        )
        {
            const std::uint32_t max = (1u << bits) - 1u;
            return (value * 255u + max / 2u) / max;
        }


        [[nodiscard]] std::uint32_t Pack(
            std::uint32_t a,
            std::uint32_t r,
            std::uint32_t g,
            std::uint32_t b
        )
        {
            return (a << 24) | (r << 16) | (g << 8) | b;
        }


        // Eight channel values of 5, 6 or 4 bits to 0-255, the same as Expand for each value.
        [[nodiscard]] __m128i Expand8(
            __m128i value,
            int bits
        )
        {
            if (bits == 4)
                return _mm_mullo_epi16( value, _mm_set1_epi16( 17 ) );
            const short factor = bits == 5 ? 527 : 259;
            const short offset = bits == 5 ? 23 : 33;
            return _mm_srli_epi16( _mm_add_epi16( _mm_mullo_epi16( value, _mm_set1_epi16( factor ) ), _mm_set1_epi16( offset ) ), 6 );
        }


        // 16 bit texels, eight at a time; returns how many are done, the rest goes one by one.
        template<int Format>
        [[nodiscard]] std::size_t Convert16(
            const std::uint8_t * source,
            std::uint32_t * out,
            std::size_t count
        )
        {
            const auto field = [] ( __m128i v, int shift, int bits )
            {
                return Expand8( _mm_and_si128( _mm_srli_epi16( v, shift ), _mm_set1_epi16( static_cast<short>((1 << bits) - 1) ) ), bits );
            };
            std::size_t i = 0;
            for (; i + 8 <= count; i += 8)
            {
                const __m128i v = _mm_loadu_si128( reinterpret_cast<const __m128i *>(source + i * 2) );
                __m128i a, r, g, b;
                if constexpr (Format == ARGB1555)
                {
                    a = _mm_srli_epi16( _mm_srai_epi16( v, 15 ), 8 );
                    r = field( v, 10, 5 );
                    g = field( v, 5, 5 );
                    b = field( v, 0, 5 );
                }
                else if constexpr (Format == RGB565)
                {
                    a = _mm_set1_epi16( 255 );
                    r = field( v, 11, 5 );
                    g = field( v, 5, 6 );
                    b = field( v, 0, 5 );
                }
                else
                {
                    a = field( v, 12, 4 );
                    r = field( v, 8, 4 );
                    g = field( v, 4, 4 );
                    b = field( v, 0, 4 );
                }
                const __m128i low = _mm_or_si128( b, _mm_slli_epi16( g, 8 ) );
                const __m128i high = _mm_or_si128( r, _mm_slli_epi16( a, 8 ) );
                _mm_storeu_si128( reinterpret_cast<__m128i *>(out + i), _mm_unpacklo_epi16( low, high ) );
                _mm_storeu_si128( reinterpret_cast<__m128i *>(out + i + 4), _mm_unpackhi_epi16( low, high ) );
            }
            return i;
        }
    }


    AlphaStats MeasureAlpha(
        const std::uint32_t * texels,
        std::size_t count
    )
    {
        AlphaStats stats;
        const __m128i one = _mm_set1_epi8( 1 );
        const __m128i zero = _mm_setzero_si128();
        const auto between = [] ( __m128i a, int from, int to )
        {
            const __m128i held = _mm_min_epu8( _mm_max_epu8( a, _mm_set1_epi8( static_cast<char>(from) ) ), _mm_set1_epi8( static_cast<char>(to) ) );
            return _mm_cmpeq_epi8( held, a );
        };
        const auto add = [one, zero] ( __m128i & sum, __m128i mask )
        {
            sum = _mm_add_epi64( sum, _mm_sad_epu8( _mm_and_si128( mask, one ), zero ) );
        };
        __m128i lowest = _mm_set1_epi8( -1 );
        __m128i mid = zero, half = zero, clear = zero;
        std::size_t i = 0;
        for (; i + 16 <= count; i += 16)
        {
            const auto alpha = [texels, i] ( int k )
            {
                return _mm_srli_epi32( _mm_loadu_si128( reinterpret_cast<const __m128i *>(texels + i + k) ), 24 );
            };
            const __m128i a = _mm_packus_epi16( _mm_packs_epi32( alpha( 0 ), alpha( 4 ) ), _mm_packs_epi32( alpha( 8 ), alpha( 12 ) ) );
            lowest = _mm_min_epu8( lowest, a );
            add( mid, between( a, 32, 224 ) );
            add( half, between( a, 96, 176 ) );
            add( clear, _mm_cmpeq_epi8( a, zero ) );
        }
        const auto total = [] ( __m128i sum )
        {
            return static_cast<std::size_t>(_mm_cvtsi128_si32( sum )) + static_cast<std::size_t>(_mm_cvtsi128_si32( _mm_srli_si128( sum, 8 ) ));
        };
        stats.m_Mid = total( mid );
        stats.m_Half = total( half );
        stats.m_Clear = total( clear );
        alignas( 16 ) std::uint8_t least[16];
        _mm_store_si128( reinterpret_cast<__m128i *>(least), lowest );
        for (const std::uint8_t value : least)
            stats.m_Lowest = std::min<std::uint32_t>( stats.m_Lowest, value );
        for (; i < count; ++i)
        {
            const std::uint32_t a = texels[i] >> 24;
            stats.m_Lowest = std::min( stats.m_Lowest, a );
            stats.m_Mid += a >= 32 && a <= 224 ? 1u : 0u;
            stats.m_Half += a >= 96 && a <= 176 ? 1u : 0u;
            stats.m_Clear += a == 0 ? 1u : 0u;
        }
        return stats;
    }


    std::uint64_t ContentKey(
        const void * data,
        std::size_t size,
        std::uint64_t seed
    )
    {
        // Four lanes pairs of 64 bits: each adds the product of both halves of (data ^ secret) and the neighbour's data.
        static constexpr std::uint64_t secret[8] = { 0x9E3779B97F4A7C15ull, 0xC2B2AE3D27D4EB4Full, 0x165667B19E3779F9ull, 0x85EBCA77C2B2AE63ull,
            0x27D4EB2F165667C5ull, 0xFF51AFD7ED558CCDull, 0xC4CEB9FE1A85EC53ull, 0x2545F4914F6CDD1Dull };
        static constexpr std::uint64_t prime = 0x9E3779B97F4A7C15ull;
        const auto * bytes = static_cast<const std::uint8_t *>(data);
        __m128i lane[4];
        __m128i key[4];
        for (int k = 0; k < 4; ++k)
        {
            key[k] = _mm_loadu_si128( reinterpret_cast<const __m128i *>(secret + k * 2) );
            lane[k] = key[k];
        }
        const auto stripe = [&lane, &key] ( const std::uint8_t * from )
        {
            for (int k = 0; k < 4; ++k)
            {
                const __m128i value = _mm_loadu_si128( reinterpret_cast<const __m128i *>(from + k * 16) );
                const __m128i mixed = _mm_xor_si128( value, key[k] );
                lane[k] = _mm_add_epi64( lane[k], _mm_shuffle_epi32( value, _MM_SHUFFLE( 1, 0, 3, 2 ) ) );
                lane[k] = _mm_add_epi64( lane[k], _mm_mul_epu32( mixed, _mm_srli_epi64( mixed, 32 ) ) );
            }
        };
        std::size_t at = 0;
        for (std::size_t round = 1; at + 64 <= size; at += 64, ++round)
        {
            stripe( bytes + at );
            if (round % 16 == 0)
                for (int k = 0; k < 4; ++k)
                {
                    // The order counts: without this two stripes could change places.
                    const __m128i v = _mm_xor_si128( _mm_xor_si128( lane[k], _mm_srli_epi64( lane[k], 47 ) ), key[k] );
                    const __m128i p = _mm_set1_epi64x( 0x9E3779B1 );
                    lane[k] = _mm_add_epi64( _mm_mul_epu32( v, p ), _mm_slli_epi64( _mm_mul_epu32( _mm_srli_epi64( v, 32 ), p ), 32 ) );
                }
            else
                for (int k = 0; k < 4; ++k)
                    key[k] = _mm_add_epi64( key[k], _mm_set1_epi64x( static_cast<long long>(0xC2B2AE3D27D4EB4Full) ) );
        }
        if (at < size)
        {
            std::uint8_t rest[64] = {};
            std::memcpy( rest, bytes + at, size - at );
            stripe( rest );
        }
        std::uint64_t result = seed ^ (static_cast<std::uint64_t>(size) * prime);
        std::uint64_t out[8];
        for (int k = 0; k < 4; ++k)
            _mm_storeu_si128( reinterpret_cast<__m128i *>(out + k * 2), lane[k] );
        for (const std::uint64_t value : out)
        {
            result ^= value ^ (value >> 33);
            result *= 0xFF51AFD7ED558CCDull;
            result ^= result >> 29;
        }
        return result;
    }


    bool IsBlockCompressed(
        int format
    )
    {
        return format == DXT1 || format == DXT3;
    }


    DXGI_FORMAT ToDxgi(
        int format
    )
    {
        if (format == DXT1)
        {
            return DXGI_FORMAT_BC1_UNORM;
        }

        if (format == DXT3)
        {
            return DXGI_FORMAT_BC2_UNORM;
        }

        return DXGI_FORMAT_B8G8R8A8_UNORM;
    }


    std::size_t LevelSize(
        int format,
        int width,
        int height
    )
    {
        const std::size_t w = static_cast<std::size_t>(std::max( width, 1 ));
        const std::size_t h = static_cast<std::size_t>(std::max( height, 1 ));

        switch (format)
        {
            case P4:
                return (w * h + 1) / 2;

            case P8:
                return w * h;

            case ARGB1555:
            case RGB565:
            case ARGB4444:
                return w * h * 2;

            case RGB888:
                return w * h * 3;

            case DXT1:
                return ((w + 3) / 4) * ((h + 3) / 4) * 8;

            case DXT3:
                return ((w + 3) / 4) * ((h + 3) / 4) * 16;

            default:
                return w * h * 4;
        }
    }


    std::size_t UploadPitch(
        int format,
        int width
    )
    {
        const std::size_t w = static_cast<std::size_t>(std::max( width, 1 ));

        if (format == DXT1)
        {
            return ((w + 3) / 4) * 8;
        }

        if (format == DXT3)
        {
            return ((w + 3) / 4) * 16;
        }

        return w * 4;
    }


    void ConvertLevel(
        int format,
        int width,
        int height,
        const std::uint8_t * source,
        const std::uint32_t * palette,
        std::uint8_t * destination
    )
    {
        const std::size_t count = static_cast<std::size_t>(std::max( width, 1 )) * static_cast<std::size_t>(std::max( height, 1 ));
        auto * out = reinterpret_cast<std::uint32_t *>(destination);

        switch (format)
        {
            case DXT1:
            case DXT3:
            case ARGB8888:
                std::memcpy( destination, source, LevelSize( format, width, height ) );
                return;

            case P4:
                // The dtexture layer swaps the nibbles before upload, the low nibble is the left pixel.
                for (std::size_t i = 0; i < count; ++i)
                {
                    const std::uint8_t packed = source[i / 2];
                    const std::uint32_t index = (i & 1) != 0 ? (packed >> 4) : (packed & 0x0F);
                    out[i] = palette != nullptr ? (palette[index] | 0xFF000000u) : Pack( 255, index * 17, index * 17, index * 17 );
                }
                return;

            case P8:
                for (std::size_t i = 0; i < count; ++i)
                {
                    const std::uint32_t index = source[i];
                    out[i] = palette != nullptr ? (palette[index] | 0xFF000000u) : Pack( 255, index, index, index );
                }
                return;

            case ARGB1555:
                for (std::size_t i = Convert16<ARGB1555>( source, out, count ); i < count; ++i)
                {
                    std::uint16_t v;
                    std::memcpy( &v, source + i * 2, 2 );
                    out[i] = Pack( (v & 0x8000) != 0 ? 255 : 0, Expand( (v >> 10) & 31, 5 ), Expand( (v >> 5) & 31, 5 ), Expand( v & 31, 5 ) );
                }
                return;

            case RGB565:
                for (std::size_t i = Convert16<RGB565>( source, out, count ); i < count; ++i)
                {
                    std::uint16_t v;
                    std::memcpy( &v, source + i * 2, 2 );
                    out[i] = Pack( 255, Expand( (v >> 11) & 31, 5 ), Expand( (v >> 5) & 63, 6 ), Expand( v & 31, 5 ) );
                }
                return;

            case ARGB4444:
                for (std::size_t i = Convert16<ARGB4444>( source, out, count ); i < count; ++i)
                {
                    std::uint16_t v;
                    std::memcpy( &v, source + i * 2, 2 );
                    out[i] = Pack( Expand( (v >> 12) & 15, 4 ), Expand( (v >> 8) & 15, 4 ), Expand( (v >> 4) & 15, 4 ), Expand( v & 15, 4 ) );
                }
                return;

            case RGB888:
                for (std::size_t i = 0; i < count; ++i)
                {
                    out[i] = Pack( 255, source[i * 3 + 2], source[i * 3 + 1], source[i * 3] );
                }
                return;

            default:
                std::memset( destination, 0xFF, count * 4 );
                return;
        }
    }
}