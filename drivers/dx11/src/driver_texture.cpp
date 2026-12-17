// driver_texture.cpp – Textures: allocate, update, free, bind.
// Part of the Driver class (driver.h); shared helpers are in driver_internal.h.

#include "driver_internal.h"

namespace dx11z
{
    // Textures.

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

        D3D11_TEXTURE2D_DESC desc = {};
        desc.Width = static_cast<UINT>(width);
        desc.Height = static_cast<UINT>(height);
        desc.MipLevels = static_cast<UINT>(texture->m_Levels);
        desc.ArraySize = 1;
        desc.Format = formats::ToDxgi( texture->m_Format );
        desc.SampleDesc.Count = 1;
        desc.Usage = D3D11_USAGE_DEFAULT;
        desc.BindFlags = D3D11_BIND_SHADER_RESOURCE;

        if (FAILED( m_Device->CreateTexture2D( &desc, nullptr, texture->m_Texture.Put() ) ))
        {
            Log( "talloc %dx%d format %d failed", width, height, format );
            return nullptr;
        }

        m_Device->CreateShaderResourceView( texture->m_Texture.Get(), nullptr, texture->m_View.Put() );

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

        if (texture == nullptr || pixels == nullptr || !texture->m_Texture)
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

        std::vector<std::uint8_t> converted;
        int width = texture->m_Width;
        int height = texture->m_Height;

        for (int level = 0; level < texture->m_Levels; ++level)
        {
            const std::size_t pitch = formats::UploadPitch( texture->m_Format, width );
            const std::size_t rows = formats::IsBlockCompressed( texture->m_Format ) ? static_cast<std::size_t>( (std::max( height, 1 ) + 3) / 4 )
                : static_cast<std::size_t>( std::max( height, 1 ) );
            converted.resize( pitch * rows );
            formats::ConvertLevel( texture->m_Format, width, height, source, palette, converted.data() );

            if (level == 0)
            {
                std::uint32_t hash = 2166136261u;

                for (std::size_t i = 0; i < converted.size(); ++i)
                {
                    hash = (hash ^ converted[i]) * 16777619u;
                }

                texture->m_Hash = hash;

                // B42: the paint mask of a car page, found by the pool pixels the game passes (paint_mask.h).
                if (m_ConfigCarReflPaintMask != 0)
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

                if (formats::IsBlockCompressed( texture->m_Format ))
                {
                    // DXT1 may punch through and DXT3 carries alpha, not worth decoding here.
                    texture->m_Translucent = true;
                    texture->m_AlphaMid = 0.0f;
                    texture->m_AlphaMin = 0;
                    if (texture->m_Format == formats::DXT3)
                    {
                        // 16 blocks of 4 bit alpha ahead of the colour of each 16 byte block.
                        std::size_t mid = 0;
                        const std::size_t blocks = converted.size() / 16;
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

                    texture->m_Translucent = std::any_of( texels, texels + count, [] ( std::uint32_t texel )
                    {
                        return (texel >> 24) != 0xFF;
                    } );
                    const std::size_t mid = static_cast<std::size_t>(std::count_if( texels, texels + count, [] ( std::uint32_t texel )
                    {
                        const std::uint32_t alpha = texel >> 24;
                        return alpha >= 32 && alpha <= 224;
                    } ));
                    texture->m_AlphaMid = count > 0 ? static_cast<float>(mid) / static_cast<float>(count) : 0.0f;
                    std::uint32_t lowest = 255;
                    for (std::size_t i = 0; i < count; ++i)
                        lowest = std::min( lowest, texels[i] >> 24 );
                    texture->m_AlphaMin = static_cast<std::uint8_t>(lowest);
                    std::size_t half = 0, clear = 0;
                    for (std::size_t i = 0; i < count; ++i)
                    {
                        const std::uint32_t alpha = texels[i] >> 24;
                        half += alpha >= 96 && alpha <= 176 ? 1u : 0u;
                        clear += alpha == 0 ? 1u : 0u;
                    }
                    texture->m_GlassPage = count > 0 && half * 100 >= count * 45 && clear * 100 < count * 2;
                }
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

    int Driver::TextureReset()
    {
        Flush();

        m_Bound.fill( nullptr );

        for (auto & entry : m_Textures)
        {
            entry.second->m_Magic = 0;
        }

        m_Textures.clear();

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
