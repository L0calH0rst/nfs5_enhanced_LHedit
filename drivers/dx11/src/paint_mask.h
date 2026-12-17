#pragma once

// B42: the game's own paint mask of the car texture pages (doc/BUGS.md §34, Befund 2026-12-16).
//
// R3DObject::LoadMirror 0x443F60 builds each page of a car from the shapes of its exterior file with Car_BlitShape 0x444130.
// With tinting on, the alpha of every source texel picks a colour of the car, i = ((a + 1) * 20) >> 8: i = 0, 10, 20 stay as
// they are (cloth, rubber, chrome, lamps), every other i is a slot of the car's colour table (paint, stripes). The page then
// only keeps alpha 0 or 255, so the mask is gone once the texture reaches the driver. Here it is taken at the blit, kept per
// page window, and handed over with the window: after R_TexSlot_Bind 0x447920 (R3DObject::LoadTexPages) or
// R_TexSlot_Upload 0x4479F0 (R3DObject::ReloadTexPages) the page's texture object holds the pool pixels the game later
// passes to THRASH_tupdate (slot + 0x18 -> texture + 8 -> + 0x18), which is how the driver finds the mask again.

#include <cstdint>
#include <memory>
#include <vector>

namespace dx11z::paint_mask
{
    // Share of tinted (paint) texels per cell of the page, 0..255; cells without any opaque texel are 0.
    struct Mask
    {
        int m_Width = 0; // cells
        int m_Height = 0;
        int m_PageWidth = 0; // texels of the page window
        int m_PageHeight = 0;
        std::uint32_t m_Paint = 0; // tinted texels of the page
        std::uint32_t m_Plain = 0; // opaque texels left as they are
        std::vector<std::uint8_t> m_Share;

        // Paint share at a texture coordinate (wrapped), 0..1.
        float At(
            float u,
            float v
        ) const;
    };

    using LogFunction = void (*)( const char * line );

    // Addresses of the hooks for the driver's call patcher.
    constexpr std::uintptr_t CAR_BLIT_SHAPE = 0x00444130;
    constexpr std::uintptr_t BLIT_CALLS[] = { 0x0044407E, 0x004440BA }; // R3DObject::LoadMirror, plain and mirrored
    constexpr std::uintptr_t TEX_SLOT_BIND = 0x00447920;
    constexpr std::uintptr_t BIND_CALL = 0x00442CBF; // R3DObject::LoadTexPages
    constexpr std::uintptr_t TEX_SLOT_UPLOAD = 0x004479F0;
    constexpr std::uintptr_t UPLOAD_CALL = 0x0044301D; // R3DObject::ReloadTexPages (menu restyle)

    const void * BlitHook();
    const void * BindHook();
    const void * UploadHook();

    void SetLog(
        LogFunction log
    );

    // The mask of the page whose pool pixels these are, or none.
    std::shared_ptr<const Mask> Find(
        const void * pixels
    );

    struct Stats
    {
        std::uint32_t m_Blits = 0; // blits seen
        std::uint32_t m_TintedBlits = 0; // of them with tinting
        std::uint32_t m_Skipped = 0; // shapes of an unknown depth or unreadable
        std::uint32_t m_Pages = 0; // masks handed over to a page texture
        std::uint32_t m_Lost = 0; // windows handed over without a readable texture
    };

    Stats GetStats();
}
