#include "paint_mask.h"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <algorithm>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <map>
#include <mutex>

namespace dx11z::paint_mask
{
    namespace
    {
        // Codes of the texels of a page under construction.
        constexpr std::uint8_t NONE = 0; // nothing blitted there
        constexpr std::uint8_t PLAIN = 1; // opaque, left as it is (cloth, rubber, chrome, lamps)
        constexpr std::uint8_t CLEAR = 2; // alpha 0
        constexpr std::uint8_t PAINT = 3; // tinted with a colour of the car

        constexpr int MASK_CELLS = 256; // cells per side at most (4 texels of a 1024 page)
        constexpr std::size_t MAX_WINDOWS = 64; // pages under construction at a time (a car has about 11)

        struct Building
        {
            int m_Width = 0;
            int m_Height = 0;
            std::uint32_t m_Blits = 0;
            std::uint32_t m_Tinted = 0;
            std::vector<std::uint8_t> m_Texels;
        };

        std::mutex g_Lock;
        std::map<std::uintptr_t, Building> g_Windows;
        std::map<std::uintptr_t, std::shared_ptr<const Mask>> g_ByPixels;
        Stats g_Stats;
        LogFunction g_Log = nullptr;

        using BlitFunction = void (__cdecl *)( void *, void *, int, int, int, int, int );
        using BindFunction = void (__thiscall *)( void *, int, int );
        using UploadFunction = void (__thiscall *)( void *, int );
        using ShapeBppFunction = unsigned char (__cdecl *)( const void * );
        using ShapeClutFunction = const std::uint32_t * (__cdecl *)( const void * );

        constexpr std::uintptr_t TEX_SHAPE_BPP = 0x00537F90;
        constexpr std::uintptr_t TEX_SHAPE_CLUT = 0x00537FB0;

        bool ReadRaw(
            std::uintptr_t address,
            void * out,
            std::size_t size
        )
        {
            __try
            {
                std::memcpy( out, reinterpret_cast<const void *>(address), size );
                return true;
            }
            __except (EXCEPTION_EXECUTE_HANDLER)
            {
                return false;
            }
        }

        // The class of a texel as Car_BlitShape treats it: with tinting, i = ((a + 1) * 20) >> 8 of 0, 10 or 20 keeps the
        // texel (alpha 0 or 255 after), any other i takes a colour of the car; without tinting the texel is copied.
        std::uint8_t Classify(
            std::uint32_t alpha,
            bool tint
        )
        {
            if (alpha == 0)
                return CLEAR;
            if (!tint)
                return PLAIN;
            const std::uint32_t i = ((alpha + 1) * 20) >> 8;
            return i == 0 || i == 10 || i == 20 ? PLAIN : PAINT;
        }

        // Writes the classes of one shape into the page at its place (shape + 0xC: x in bits 0..11, y in bits 16..27, signed)
        // plus the offset of the call. Plain C, guarded: the shape lives in game memory.
        int PaintShape(
            std::uintptr_t shape,
            bool tint,
            int offset_x,
            int offset_y,
            std::uint8_t * page,
            int page_width,
            int page_height
        )
        {
            __try
            {
                const unsigned bpp = reinterpret_cast<ShapeBppFunction>(TEX_SHAPE_BPP)( reinterpret_cast<const void *>(shape) );
                const int width = *reinterpret_cast<const std::int16_t *>(shape + 4);
                const int height = *reinterpret_cast<const std::int16_t *>(shape + 6);
                const std::uint32_t place = *reinterpret_cast<const std::uint32_t *>(shape + 0xC);
                const int x0 = (static_cast<std::int32_t>(place << 20) >> 20) + offset_x;
                const int y0 = (static_cast<std::int32_t>(place << 4) >> 20) + offset_y;
                if (width <= 0 || height <= 0 || width > 4096 || height > 4096)
                    return 0;
                const std::uint32_t * clut = nullptr;
                if (bpp == 8)
                    clut = reinterpret_cast<ShapeClutFunction>(TEX_SHAPE_CLUT)( reinterpret_cast<const void *>(shape) );
                else if (bpp != 32)
                {
                    // Other depths are copied as they are (no tint table for them in Car_BlitShape): all plain.
                    for (int y = std::max( y0, 0 ); y < std::min( y0 + height, page_height ); ++y)
                        for (int x = std::max( x0, 0 ); x < std::min( x0 + width, page_width ); ++x)
                            page[static_cast<std::size_t>(y) * page_width + x] = PLAIN;
                    return 2;
                }
                if (bpp == 8 && clut == nullptr)
                    return 0;
                const auto * pixels8 = reinterpret_cast<const std::uint8_t *>(shape + 0x10);
                const auto * pixels32 = reinterpret_cast<const std::uint32_t *>(shape + 0x10);
                for (int y = 0; y < height; ++y)
                {
                    const int py = y0 + y;
                    if (py < 0 || py >= page_height)
                        continue;
                    for (int x = 0; x < width; ++x)
                    {
                        const int px = x0 + x;
                        if (px < 0 || px >= page_width)
                            continue;
                        const std::size_t at = static_cast<std::size_t>(y) * width + x;
                        std::uint32_t alpha = 0;
                        if (bpp == 8)
                        {
                            // The game builds the tint table for 255 entries; index 255 is left plain here.
                            const std::uint8_t index = pixels8[at];
                            alpha = clut[4 + index] >> 24;
                            if (index == 255 && tint)
                                alpha = 255;
                        }
                        else
                            alpha = pixels32[at] >> 24;
                        const std::uint8_t kind = Classify( alpha, tint );
                        // Without tinting a clear texel may leave what is below; with it the game writes it.
                        if (kind == CLEAR && !tint)
                            continue;
                        page[static_cast<std::size_t>(py) * page_width + px] = kind;
                    }
                }
                return 1;
            }
            __except (EXCEPTION_EXECUTE_HANDLER)
            {
                return 0;
            }
        }

        void Log(
            const char * format,
            ...
        )
        {
            if (g_Log == nullptr)
                return;
            char line[512];
            va_list arguments;
            va_start( arguments, format );
            std::vsnprintf( line, sizeof( line ), format, arguments );
            va_end( arguments );
            g_Log( line );
        }

        void Record(
            void * window,
            void * shape,
            int tint,
            int offset_x,
            int offset_y
        )
        {
            int size[2] = {};
            if (window == nullptr || shape == nullptr || !ReadRaw( reinterpret_cast<std::uintptr_t>(window) + 4, size, sizeof( size ) ) ||
                size[0] <= 0 || size[1] <= 0 || size[0] > 4096 || size[1] > 4096)
                return;

            std::lock_guard<std::mutex> lock( g_Lock );
            ++g_Stats.m_Blits;
            if ((tint & 0xFF) != 0)
                ++g_Stats.m_TintedBlits;
            if (g_Windows.size() >= MAX_WINDOWS && g_Windows.count( reinterpret_cast<std::uintptr_t>(window) ) == 0)
                g_Windows.clear(); // windows that never reached a texture (should not happen)
            Building & page = g_Windows[reinterpret_cast<std::uintptr_t>(window)];
            if (page.m_Width != size[0] || page.m_Height != size[1])
            {
                page = Building();
                page.m_Width = size[0];
                page.m_Height = size[1];
                page.m_Texels.assign( static_cast<std::size_t>(size[0]) * static_cast<std::size_t>(size[1]), NONE );
            }
            ++page.m_Blits;
            if ((tint & 0xFF) != 0)
                ++page.m_Tinted;
            if (PaintShape( reinterpret_cast<std::uintptr_t>(shape), (tint & 0xFF) != 0, offset_x, offset_y, page.m_Texels.data(),
                    page.m_Width, page.m_Height ) != 1)
                ++g_Stats.m_Skipped;
        }

        // After the page window went to its texture: the pool pixels of the texture (slot + 0x18 = texture object,
        // + 8 = its pool entry, + 0x18 = pixels, as Tex_GetInfo and Tex_SlotEvict -> THRASH_tupdate read them).
        void HandOver(
            void * slot,
            int window
        )
        {
            std::uintptr_t texture = 0, entry = 0, pixels = 0;
            const bool readable = slot != nullptr && ReadRaw( reinterpret_cast<std::uintptr_t>(slot) + 0x18, &texture, 4 ) && texture != 0 &&
                ReadRaw( texture + 8, &entry, 4 ) && entry != 0 && ReadRaw( entry + 0x18, &pixels, 4 ) && pixels != 0;

            std::lock_guard<std::mutex> lock( g_Lock );
            const auto found = g_Windows.find( static_cast<std::uintptr_t>(static_cast<std::uint32_t>(window)) );
            if (found == g_Windows.end())
                return;
            if (!readable)
            {
                ++g_Stats.m_Lost;
                g_Windows.erase( found );
                return;
            }
            const Building & page = found->second;
            auto mask = std::make_shared<Mask>();
            mask->m_PageWidth = page.m_Width;
            mask->m_PageHeight = page.m_Height;
            mask->m_Width = std::min( page.m_Width, MASK_CELLS );
            mask->m_Height = std::min( page.m_Height, MASK_CELLS );
            mask->m_Share.assign( static_cast<std::size_t>(mask->m_Width) * mask->m_Height, 0 );
            std::vector<std::uint32_t> paint( mask->m_Share.size(), 0 ), plain( mask->m_Share.size(), 0 );
            for (int y = 0; y < page.m_Height; ++y)
            {
                const std::size_t row = static_cast<std::size_t>(static_cast<long long>(y) * mask->m_Height / page.m_Height) * mask->m_Width;
                for (int x = 0; x < page.m_Width; ++x)
                {
                    const std::uint8_t kind = page.m_Texels[static_cast<std::size_t>(y) * page.m_Width + x];
                    const std::size_t cell = row + static_cast<std::size_t>(static_cast<long long>(x) * mask->m_Width / page.m_Width);
                    if (kind == PAINT)
                    {
                        ++paint[cell];
                        ++mask->m_Paint;
                    }
                    else if (kind == PLAIN)
                    {
                        ++plain[cell];
                        ++mask->m_Plain;
                    }
                }
            }
            for (std::size_t i = 0; i < mask->m_Share.size(); ++i)
                if (paint[i] + plain[i] != 0)
                    mask->m_Share[i] = static_cast<std::uint8_t>((paint[i] * 255 + (paint[i] + plain[i]) / 2) / (paint[i] + plain[i]));

            if (g_ByPixels.size() > 512)
                g_ByPixels.clear();
            g_ByPixels[pixels] = mask;
            ++g_Stats.m_Pages;
            const std::uint64_t total = static_cast<std::uint64_t>(page.m_Width) * page.m_Height;
            Log( "Paint mask (B42): page %dx%d to pool pixels %08X, %u blits (%u tinted): paint %.1f %%, plain %.1f %% of the page",
                page.m_Width, page.m_Height, static_cast<unsigned>(pixels), page.m_Blits, page.m_Tinted,
                100.0 * mask->m_Paint / static_cast<double>(total), 100.0 * mask->m_Plain / static_cast<double>(total) );
            g_Windows.erase( found );
        }

        void __cdecl BlitHookImpl(
            void * window,
            void * shape,
            int tint,
            int format,
            int colours,
            int offset_x,
            int offset_y
        )
        {
            reinterpret_cast<BlitFunction>(CAR_BLIT_SHAPE)( window, shape, tint, format, colours, offset_x, offset_y );
            Record( window, shape, tint, offset_x, offset_y );
        }

        void __fastcall BindHookImpl(
            void * slot,
            void *,
            int window,
            int damage
        )
        {
            reinterpret_cast<BindFunction>(TEX_SLOT_BIND)( slot, window, damage );
            HandOver( slot, window );
        }

        void __fastcall UploadHookImpl(
            void * slot,
            void *,
            int window
        )
        {
            reinterpret_cast<UploadFunction>(TEX_SLOT_UPLOAD)( slot, window );
            HandOver( slot, window );
        }
    }

    float Mask::At(
        float u,
        float v
    ) const
    {
        if (m_Width <= 0 || m_Height <= 0 || !std::isfinite( u ) || !std::isfinite( v ))
            return 0.0f;
        u -= std::floor( u );
        v -= std::floor( v );
        const int x = std::min( static_cast<int>(u * static_cast<float>(m_Width)), m_Width - 1 );
        const int y = std::min( static_cast<int>(v * static_cast<float>(m_Height)), m_Height - 1 );
        return static_cast<float>(m_Share[static_cast<std::size_t>(y) * m_Width + x]) / 255.0f;
    }

    const void * BlitHook()
    {
        return reinterpret_cast<const void *>(&BlitHookImpl);
    }

    const void * BindHook()
    {
        return reinterpret_cast<const void *>(&BindHookImpl);
    }

    const void * UploadHook()
    {
        return reinterpret_cast<const void *>(&UploadHookImpl);
    }

    void SetLog(
        LogFunction log
    )
    {
        g_Log = log;
    }

    std::shared_ptr<const Mask> Find(
        const void * pixels
    )
    {
        std::lock_guard<std::mutex> lock( g_Lock );
        const auto found = g_ByPixels.find( reinterpret_cast<std::uintptr_t>(pixels) );
        return found != g_ByPixels.end() ? found->second : nullptr;
    }

    Stats GetStats()
    {
        std::lock_guard<std::mutex> lock( g_Lock );
        return g_Stats;
    }
}
