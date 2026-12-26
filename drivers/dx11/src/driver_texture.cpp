// driver_texture.cpp – Textures: allocate, update, free, bind.
// Part of the Driver class (driver.h); shared helpers are in driver_internal.h.

#include "driver_internal.h"

namespace dx11z
{
    // Textures.

    namespace
    {
        // Key of the top level as the game passes it, with the palette, format and size: the same key as for the texture cache
        // (texture_cache.h), so large pages pay it once. The game builds the lower levels from the top one.
        std::uint64_t TopKey(
            const Texture & texture,
            const std::uint8_t * source,
            const std::uint32_t * palette
        )
        {
            const std::uint64_t seed = static_cast<std::uint64_t>(texture.m_Format) << 48 ^ static_cast<std::uint64_t>(texture.m_Width) << 24 ^
                static_cast<std::uint64_t>(texture.m_Height);
            std::uint64_t key = formats::ContentKey( source, formats::LevelSize( texture.m_Format, texture.m_Width, texture.m_Height ), seed );
            const std::size_t colours = texture.m_Format == formats::P8 ? 256 : texture.m_Format == formats::P4 ? 16 : 0;
            if (palette != nullptr && colours > 0)
                key = formats::ContentKey( palette, colours * sizeof( *palette ), key );
            return key;
        }

        // KeepTextures: the top key with the number of levels and the stage.
        std::uint64_t KeepKey(
            const Texture & texture,
            std::uint64_t top
        )
        {
            const std::uint64_t key = top ^ (static_cast<std::uint64_t>(texture.m_Levels) << 8 | static_cast<std::uint64_t>(texture.m_Stage)) * 0x9E3779B97F4A7C15ull;
            return key != 0 ? key : 1;
        }
    }

    bool Driver::CreateTextureGpu(
        Texture * texture
    )
    {
        D3D11_TEXTURE2D_DESC desc = {};
        desc.Width = static_cast<UINT>(texture->m_Width);
        desc.Height = static_cast<UINT>(texture->m_Height);
        desc.MipLevels = static_cast<UINT>(texture->m_Levels);
        desc.ArraySize = 1;
        desc.Format = formats::ToDxgi( texture->m_Format );
        desc.SampleDesc.Count = 1;
        desc.Usage = D3D11_USAGE_DEFAULT;
        desc.BindFlags = D3D11_BIND_SHADER_RESOURCE;

        if (FAILED( m_Device->CreateTexture2D( &desc, nullptr, texture->m_Texture.Put() ) ))
        {
            Log( "talloc %dx%d format %d failed", texture->m_Width, texture->m_Height, texture->m_Format );
            return false;
        }

        m_Device->CreateShaderResourceView( texture->m_Texture.Get(), nullptr, texture->m_View.Put() );
        return true;
    }

    // A texture uploaded after a reset takes a kept one with the same key and shape over: its GPU texture and what was measured.
    bool Driver::TakeKeptTexture(
        Texture * texture,
        std::uint64_t key
    )
    {
        const auto range = m_KeptTextures.equal_range( key );
        for (auto it = range.first; it != range.second; ++it)
        {
            const Texture & kept = *it->second;
            if (kept.m_Width != texture->m_Width || kept.m_Height != texture->m_Height || kept.m_Format != texture->m_Format ||
                kept.m_Levels != texture->m_Levels || kept.m_Stage != texture->m_Stage || !kept.m_Texture)
                continue;
            texture->m_Texture = kept.m_Texture;
            texture->m_View = kept.m_View;
            texture->m_Translucent = kept.m_Translucent;
            texture->m_AlphaMid = kept.m_AlphaMid;
            texture->m_AlphaMin = kept.m_AlphaMin;
            texture->m_GlassPage = kept.m_GlassPage;
            texture->m_Hash = kept.m_Hash;
            texture->m_Repaints = kept.m_Repaints;
            texture->m_PaintMask = kept.m_PaintMask;
            texture->m_ContentKey = key;
            ++m_KeptTaken;
            m_KeptTakenBytes += kept.m_Bytes;
            m_KeptTextures.erase( it );
            return true;
        }
        return false;
    }

    void Driver::ReleaseKeptTextures(
        const char * why
    )
    {
        if (m_KeptCount > 0 || !m_KeptTextures.empty())
            Log( "Textures over the reset: %u kept (%.1f MB), %u taken over (%.1f MB), %u uploaded anew, %u freed (%s)", m_KeptCount,
                static_cast<double>(m_KeptBytes) / 1048576.0, m_KeptTaken, static_cast<double>(m_KeptTakenBytes) / 1048576.0, m_KeptNew,
                static_cast<unsigned>(m_KeptTextures.size()), why );
        m_KeptTextures.clear();
        m_KeptUsed = false;
        m_KeptCount = 0;
        m_KeptTaken = 0;
        m_KeptNew = 0;
        m_KeptBytes = 0;
        m_KeptTakenBytes = 0;
    }

    Texture * Driver::TextureAlloc(
        int width,
        int height,
        int format,
        int,
        int mips
    )
    {
        if (!m_Device || width <= 0 || height <= 0)
            return nullptr;

        auto texture = std::make_unique<Texture>();
        texture->m_Width = width;
        texture->m_Height = height;
        texture->m_Format = format & 0xFF;
        texture->m_Stage = mips > 0 && (static_cast<std::uint32_t>(mips) & 0xFFFF0000u) == 0x10000u ? 1 : 0;
        texture->m_Levels = mips > 0 ? static_cast<int>(static_cast<std::uint32_t>(mips) & 0xFFFFu) + 1 : 1;

        // Never more levels than the size allows.
        int max_levels = 1;
        for (int size = std::max( width, height ); size > 1; size >>= 1)
        {
            ++max_levels;
        }

        texture->m_Levels = std::clamp( texture->m_Levels, 1, max_levels );

        // While textures are kept over a reset, the GPU texture comes with the first upload: a kept one may be taken over.
        if (m_KeptTextures.empty() && !CreateTextureGpu( texture.get() ))
            return nullptr;

        for (int level = 0, w = width, h = height; level < texture->m_Levels; ++level, w = std::max( w / 2, 1 ), h = std::max( h / 2, 1 ))
        {
            const std::size_t rows = formats::IsBlockCompressed( texture->m_Format ) ? static_cast<std::size_t>((h + 3) / 4) : static_cast<std::size_t>(h);
            texture->m_Bytes += formats::UploadPitch( texture->m_Format, w ) * rows;
        }

        Texture * raw = texture.get();
        m_Textures.emplace( raw, std::move( texture ) );
        return raw;
    }

    bool Driver::IsTextureHandle(
        std::uintptr_t handle
    ) const
    {
        return handle >= 0x10000 && m_Textures.find( reinterpret_cast<Texture *>(handle) ) != m_Textures.end();
    }

    int Driver::TextureUpdate(
        Texture * texture,
        const void * pixels,
        const std::uint32_t * palette
    )
    {
        if (texture != nullptr && !IsTextureHandle( reinterpret_cast<std::uintptr_t>(texture) ))
        {
            return 0;
        }

        if (texture == nullptr || pixels == nullptr)
        {
            return texture != nullptr;
        }

        if (m_Bound[0] == texture || m_Bound[1] == texture)
        {
            Flush();
        }

        // Compressed images carry an 8 byte header ahead of the blocks, dx7z skips it too.
        const auto * source = static_cast<const std::uint8_t *>(pixels);

        if (formats::IsBlockCompressed( texture->m_Format ))
        {
            source += 8;
        }

        // Large pages always need the top key (texture cache); small ones only for KeepTextures, where it is cheap.
        const bool large = formats::LevelSize( texture->m_Format, texture->m_Width, texture->m_Height ) >= 64 * 1024 ||
            formats::UploadPitch( texture->m_Format, texture->m_Width ) *
                    static_cast<std::size_t>(formats::IsBlockCompressed( texture->m_Format ) ? (texture->m_Height + 3) / 4 : texture->m_Height) >= 64 * 1024;
        const std::uint64_t top_key = large || m_ConfigKeepTextures ? TopKey( *texture, source, palette ) : 0;
        const std::uint64_t keep_key = m_ConfigKeepTextures ? KeepKey( *texture, top_key ) : 0;
        if (!texture->m_Texture)
        {
            if (!m_KeptTextures.empty())
            {
                m_KeptUsed = true;
                if (keep_key != 0 && TakeKeptTexture( texture, keep_key ))
                {
                    // B42: the paint mask goes with the pool pixels, which may have moved.
                    if (m_ConfigCarReflPaintMask != 0)
                        if (std::shared_ptr<const paint_mask::Mask> paint = paint_mask::Find( pixels ))
                            texture->m_PaintMask = std::move( paint );
                    return 1;
                }
                ++m_KeptNew;
            }
            if (!CreateTextureGpu( texture ))
                return 0;
        }
        texture->m_ContentKey = keep_key;

        FrameLog::Timer upload_timer( m_FrameLog, kTimerUpload );
        ++m_FrameLog.Counts().m_Uploads;

        // Kept between the calls and never made smaller: filling a new one with zeros takes 0.6 ms for 1024x1024.
        std::vector<std::uint8_t> & converted = m_UploadBuffer;
        // Damage paints into a page of a car: same texture, same paint mask. It keeps its name (m_Hash), a new one takes 0.2 ms
        // for 256x256 and makes the car reflections work out the whole car again in the frame of the impact.
        const bool repainted = texture->m_Hash != 0 && texture->m_PaintMask && !formats::IsBlockCompressed( texture->m_Format ) &&
            paint_mask::Find( pixels ) == texture->m_PaintMask;
        if (repainted)
            ++texture->m_Repaints;
        int width = texture->m_Width;
        int height = texture->m_Height;

        for (int level = 0; level < texture->m_Levels; ++level)
        {
            const std::size_t pitch = formats::UploadPitch( texture->m_Format, width );
            const std::size_t rows = formats::IsBlockCompressed( texture->m_Format ) ? static_cast<std::size_t>( (std::max( height, 1 ) + 3) / 4 )
                : static_cast<std::size_t>( std::max( height, 1 ) );
            const std::size_t bytes = pitch * rows;
            if (converted.size() < bytes)
                converted.resize( bytes );
            formats::ConvertLevel( texture->m_Format, width, height, source, palette, converted.data() );

            if (level == 0)
            {
                // The game hands the same car pages over again and again. The FNV hash goes byte by byte (3.3 ms for 1024x1024), so
                // the results of large pages are kept by a quick key of the content.
                std::uint64_t key = 0;
                const TextureContent * known = nullptr;
                if (bytes >= 64 * 1024 && !repainted)
                {
                    key = top_key;
                    known = m_TextureContents.Find( key );
                }

                std::uint32_t hash = 2166136261u;
                if (known != nullptr)
                    hash = known->m_Hash;
                else if (repainted)
                    hash = texture->m_Hash;
                else
                    for (std::size_t i = 0; i < bytes; ++i)
                        hash = (hash ^ converted[i]) * 16777619u;

                texture->m_Hash = hash;

                // B42: the paint mask of a car page, found by the pool pixels the game passes (paint_mask.h).
                if (m_ConfigCarReflPaintMask != 0 && !repainted)
                {
                    std::shared_ptr<const paint_mask::Mask> paint = paint_mask::Find( pixels );
                    if (paint && paint != texture->m_PaintMask)
                    {
                        texture->m_PaintMask = std::move( paint );
                        if (m_PaintMaskLines < 200)
                        {
                            ++m_PaintMaskLines;
                            Log( "Paint mask (B42): texture %08X %dx%d takes the mask of a %dx%d page (paint %.1f %%)", hash,
                                texture->m_Width, texture->m_Height, texture->m_PaintMask->m_PageWidth, texture->m_PaintMask->m_PageHeight,
                                100.0 * texture->m_PaintMask->m_Paint /
                                    std::max( 1.0, static_cast<double>(texture->m_PaintMask->m_PageWidth) * texture->m_PaintMask->m_PageHeight ) );
                        }
                    }
                }

                if (known != nullptr)
                {
                    texture->m_Translucent = known->m_Translucent;
                    texture->m_AlphaMid = known->m_AlphaMid;
                    texture->m_AlphaMin = known->m_AlphaMin;
                    texture->m_GlassPage = known->m_GlassPage;
                }
                else if (formats::IsBlockCompressed( texture->m_Format ))
                {
                    // DXT1 may punch through and DXT3 carries alpha, not worth decoding here.
                    texture->m_Translucent = true;
                    texture->m_AlphaMid = 0.0f;
                    texture->m_AlphaMin = 0;
                    if (texture->m_Format == formats::DXT3)
                    {
                        // 16 blocks of 4 bit alpha ahead of the colour of each 16 byte block.
                        std::size_t mid = 0;
                        const std::size_t blocks = bytes / 16;
                        for (std::size_t block = 0; block < blocks; ++block)
                            for (std::size_t i = 0; i < 8; ++i)
                            {
                                const std::uint8_t pair = converted[block * 16 + i];
                                mid += ((pair & 0x0F) >= 2 && (pair & 0x0F) <= 13 ? 1u : 0u) + ((pair >> 4) >= 2 && (pair >> 4) <= 13 ? 1u : 0u);
                            }
                        texture->m_AlphaMid = blocks > 0 ? static_cast<float>(mid) / static_cast<float>(blocks * 16) : 0.0f;
                        std::uint8_t lowest = 15;
                        for (std::size_t block = 0; block < blocks; ++block)
                            for (std::size_t i = 0; i < 8; ++i)
                                lowest = std::min<std::uint8_t>( lowest, std::min<std::uint8_t>( converted[block * 16 + i] & 0x0F, converted[block * 16 + i] >> 4 ) );
                        texture->m_AlphaMin = static_cast<std::uint8_t>(lowest * 17);
                        std::size_t half = 0, clear = 0;
                        for (std::size_t block = 0; block < blocks; ++block)
                            for (std::size_t i = 0; i < 8; ++i)
                                for (const int a : { converted[block * 16 + i] & 0x0F, converted[block * 16 + i] >> 4 })
                                {
                                    half += a >= 6 && a <= 10 ? 1u : 0u;
                                    clear += a == 0 ? 1u : 0u;
                                }
                        texture->m_GlassPage = blocks > 0 && half * 100 >= blocks * 16 * 45 && clear * 100 < blocks * 16 * 2;
                    }
                }
                else
                {
                    const auto * texels = reinterpret_cast<const std::uint32_t *>(converted.data());
                    const std::size_t count = static_cast<std::size_t>(width) * static_cast<std::size_t>(std::max( height, 1 ));

                    const formats::AlphaStats alpha = formats::MeasureAlpha( texels, count );
                    texture->m_Translucent = alpha.m_Lowest != 0xFF;
                    texture->m_AlphaMid = count > 0 ? static_cast<float>(alpha.m_Mid) / static_cast<float>(count) : 0.0f;
                    texture->m_AlphaMin = static_cast<std::uint8_t>(alpha.m_Lowest);
                    texture->m_GlassPage = count > 0 && alpha.m_Half * 100 >= count * 45 && alpha.m_Clear * 100 < count * 2;
                }
                if (known == nullptr && bytes >= 64 * 1024 && !repainted)
                    m_TextureContents.Add( key, TextureContent{ texture->m_Hash, texture->m_AlphaMid, texture->m_AlphaMin, texture->m_Translucent,
                        texture->m_GlassPage } );
            }
            GpuContext()->UpdateSubresource( texture->m_Texture.Get(), static_cast<UINT>( level ), nullptr, converted.data(), static_cast<UINT>( pitch ), 0 );

            source += formats::LevelSize( texture->m_Format, width, height );
            width = std::max( width / 2, 1 );
            height = std::max( height / 2, 1 );
        }
        return 1;
    }

    int Driver::TextureFree(
        Texture * texture
    )
    {
        const auto it = m_Textures.find( texture );

        if (it == m_Textures.end())
            return 0;

        Flush();

        for (auto & bound : m_Bound)
        {
            if (bound == texture)
            {
                bound = nullptr;
            }
        }

        it->second->m_Magic = 0;
        m_Textures.erase( it );
        return 1;
    }

    int Driver::TextureReset(
        bool keep
    )
    {
        Flush();

        m_Bound.fill( nullptr );

        // The handles end for the game as before; uploaded textures wait for a new one with the same content (KeepTextures).
        const bool park = keep && m_ConfigKeepTextures && m_Device;
        std::uint32_t parked = 0;
        for (auto & entry : m_Textures)
        {
            entry.second->m_Magic = 0;
            if (park && entry.second->m_Texture && entry.second->m_ContentKey != 0)
            {
                ++parked;
                m_KeptBytes += entry.second->m_Bytes;
                const std::uint64_t key = entry.second->m_ContentKey;
                m_KeptTextures.emplace( key, std::move( entry.second ) );
            }
        }

        m_Textures.clear();
        if (parked > 0)
        {
            m_KeptCount += parked;
            m_KeptUsed = false;
            m_KeptSince = ::GetTickCount64();
        }
        else if (!keep)
            ReleaseKeptTextures( "device released" );

        // dx7z counts resets in state 37 and unbinds stage 0.
        StoreState( 0x37, static_cast<std::uint32_t>(GetState( 0x37 ) + 1) );
        SetTexture( 0 );
        return 1;
    }

    int Driver::SetTexture(
        std::uintptr_t handle
    )
    {
        if (handle < 16)
        {
            Flush();

            if (handle == 0)
            {
                m_Bound.fill( nullptr );
            }
            else if (handle == 1)
            {
                m_Bound[0] = nullptr;
            }
            else if (handle == 2)
            {
                m_Bound[1] = nullptr;
            }

            StoreState( 1, static_cast<std::uint32_t>(handle) );
            return 1;
        }

        if (!IsTextureHandle( handle ))
            return 0;

        auto * texture = reinterpret_cast<Texture *>(handle);

        if (m_Bound[static_cast<std::size_t>(texture->m_Stage)] != texture)
        {
            Flush();
            m_Bound[static_cast<std::size_t>(texture->m_Stage)] = texture;
        }

        StoreState( 1, static_cast<std::uint32_t>(handle) );
        return 1;
    }
}
