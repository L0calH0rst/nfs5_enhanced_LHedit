// driver_carrefl.cpp – Car reflections: environment image, blur chain, car sky and the reflecting car parts.
// Part of the Driver class (driver.h); shared helpers are in driver_internal.h.

#include "driver_internal.h"

#include "shaders_carrefl.h"

namespace dx11z
{
    namespace
    {
        // Drying (2026-12-24): density of the drops on glass from LfspWeatherCar, out[4] (out[5] = 1 marks an LFSP that
        // gives it). Glass dries slower than paint ('CarDropGlassDry'); an older LFSP gives one density for both.
        float CarDropsGlassOf( const float * weather )
        {
            return weather[5] > 0.5f ? weather[4] : weather[1];
        }
    }

    bool Driver::CopyCarReflSource()
    {
        FrameLog::Scope frame_section( m_FrameLog, kFrameCarRefl );
        if (!m_Frame)
            return false;

        D3D11_TEXTURE2D_DESC desc = {};
        m_Frame->GetDesc( &desc );

        // '[CarReflections] SourceScale' 0.5 (9.13d): resolved at full size without levels, drawn into a half size copy.
        const bool half = m_ConfigCarReflSourceScale < 1.0f && m_CarReflDownPs && m_ReflCompositeVs;
        const UINT width = half ? std::max( 1u, (desc.Width + 1) / 2 ) : desc.Width;
        const UINT height = half ? std::max( 1u, (desc.Height + 1) / 2 ) : desc.Height;
        m_CarReflLevelOffset = half ? 1.0f : 0.0f;

        D3D11_TEXTURE2D_DESC have = {};
        if (m_CarReflSource)
            m_CarReflSource->GetDesc( &have );

        if (!m_CarReflSource || have.Width != width || have.Height != height || have.Format != desc.Format)
        {
            m_CarReflSourceView.Reset();
            m_CarReflSourceRtv.Reset();
            m_CarReflSource.Reset();

            // All mip levels: the paint is no perfect mirror, '[CarReflections] Blur' picks the level.
            D3D11_TEXTURE2D_DESC copy = desc;
            copy.Width = width;
            copy.Height = height;
            copy.MipLevels = 0;
            copy.ArraySize = 1;
            copy.SampleDesc.Count = 1;
            copy.SampleDesc.Quality = 0;
            copy.Usage = D3D11_USAGE_DEFAULT;
            copy.BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET;
            copy.CPUAccessFlags = 0;
            copy.MiscFlags = D3D11_RESOURCE_MISC_GENERATE_MIPS;
            if (FAILED( m_Device->CreateTexture2D( &copy, nullptr, m_CarReflSource.Put() ) ) ||
                FAILED( m_Device->CreateShaderResourceView( m_CarReflSource.Get(), nullptr, m_CarReflSourceView.Put() ) ))
            {
                m_CarReflSource.Reset();
                m_CarReflSourceView.Reset();
                if (m_CarReflLines < 300)
                {
                    ++m_CarReflLines;
                    Log( "Car reflections: frame copy %ux%u format %u failed", desc.Width, desc.Height, static_cast<unsigned>(desc.Format) );
                }
                return false;
            }
            m_CarReflSource->GetDesc( &copy );
            Log( "Car reflections: frame copy %ux%u with %u levels created", copy.Width, copy.Height, copy.MipLevels );
        }

        if (!half)
        {
            if (desc.SampleDesc.Count > 1)
                GpuContext()->ResolveSubresource( m_CarReflSource.Get(), 0, m_Frame.Get(), 0, desc.Format );
            else
                GpuContext()->CopySubresourceRegion( m_CarReflSource.Get(), 0, 0, 0, 0, m_Frame.Get(), 0, nullptr );
            GpuContext()->GenerateMips( m_CarReflSourceView.Get() );
            return true;
        }

        // Half size: the frame resolved (or copied) at full size, one level only.
        D3D11_TEXTURE2D_DESC resolved = {};
        if (m_CarReflResolve)
            m_CarReflResolve->GetDesc( &resolved );
        if (!m_CarReflResolve || resolved.Width != desc.Width || resolved.Height != desc.Height || resolved.Format != desc.Format)
        {
            m_CarReflResolveView.Reset();
            m_CarReflResolve.Reset();
            resolved = desc;
            resolved.MipLevels = 1;
            resolved.ArraySize = 1;
            resolved.SampleDesc.Count = 1;
            resolved.SampleDesc.Quality = 0;
            resolved.Usage = D3D11_USAGE_DEFAULT;
            resolved.BindFlags = D3D11_BIND_SHADER_RESOURCE;
            resolved.CPUAccessFlags = 0;
            resolved.MiscFlags = 0;
            if (FAILED( m_Device->CreateTexture2D( &resolved, nullptr, m_CarReflResolve.Put() ) ) ||
                FAILED( m_Device->CreateShaderResourceView( m_CarReflResolve.Get(), nullptr, m_CarReflResolveView.Put() ) ))
            {
                m_CarReflResolve.Reset();
                m_CarReflResolveView.Reset();
                return false;
            }
            Log( "Car reflections: resolve %ux%u for the half size copy created", desc.Width, desc.Height );
        }
        if (!m_CarReflSourceRtv && FAILED( m_Device->CreateRenderTargetView( m_CarReflSource.Get(), nullptr, m_CarReflSourceRtv.Put() ) ))
            return false;

        if (desc.SampleDesc.Count > 1)
            GpuContext()->ResolveSubresource( m_CarReflResolve.Get(), 0, m_Frame.Get(), 0, desc.Format );
        else
            GpuContext()->CopyResource( m_CarReflResolve.Get(), m_Frame.Get() );

        // Into level 0 of the copy: a fullscreen triangle, every 2 x 2 block of the frame one pixel (CAR_DOWN).
        auto & raster = m_ReflRasters[0x300];
        if (!raster)
        {
            D3D11_RASTERIZER_DESC raster_desc = {};
            raster_desc.FillMode = D3D11_FILL_SOLID;
            raster_desc.CullMode = D3D11_CULL_NONE;
            raster_desc.DepthClipEnable = FALSE;
            m_Device->CreateRasterizerState( &raster_desc, raster.Put() );
        }
        ID3D11RenderTargetView * target = m_CarReflSourceRtv.Get();
        m_Context->OMSetRenderTargets( 1, &target, nullptr );
        m_Context->OMSetBlendState( nullptr, nullptr, 0xFFFFFFFF );
        m_Context->OMSetDepthStencilState( nullptr, 0 );
        m_Context->RSSetState( raster.Get() );
        const D3D11_VIEWPORT view = { 0, 0, static_cast<float>(width), static_cast<float>(height), 0, 1 };
        m_Context->RSSetViewports( 1, &view );
        m_Context->IASetInputLayout( nullptr );
        m_Context->IASetPrimitiveTopology( D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST );
        m_Context->VSSetShader( m_ReflCompositeVs.Get(), nullptr, 0 );
        m_Context->PSSetShader( m_CarReflDownPs.Get(), nullptr, 0 );
        ID3D11ShaderResourceView * source = m_CarReflResolveView.Get();
        m_Context->PSSetShaderResources( 0, 1, &source );
        ID3D11SamplerState * sampler = m_PresentSampler.Get();
        m_Context->PSSetSamplers( 0, 1, &sampler );
        GpuContext()->Draw( 3, 0 );
        ID3D11ShaderResourceView * none = nullptr;
        m_Context->PSSetShaderResources( 0, 1, &none );
        // The frame target comes back with the next draw (ApplyPipeline binds target, viewport and shaders each time).
        ID3D11RenderTargetView * no_target = nullptr;
        m_Context->OMSetRenderTargets( 1, &no_target, nullptr );
        GpuContext()->GenerateMips( m_CarReflSourceView.Get() );
        InvalidatePipeline();
        return true;
    }

    bool Driver::BuildBlurChain(
        ID3D11ShaderResourceView * source
    )
    {
        FrameLog::Scope frame_section( m_FrameLog, kFrameCarRefl );
        if (source == nullptr || !m_Frame || !m_BlurDownPs || !m_BlurUpPs || !m_ReflCompositeVs)
            return false;

        D3D11_TEXTURE2D_DESC frame = {};
        m_Frame->GetDesc( &frame );
        const UINT width = std::max( 1u, frame.Width / 2 );
        const UINT height = std::max( 1u, frame.Height / 2 );

        D3D11_TEXTURE2D_DESC have = {};
        if (m_BlurDown)
            m_BlurDown->GetDesc( &have );
        if (!m_BlurDown || !m_BlurChain || have.Width != width || have.Height != height || have.Format != frame.Format)
        {
            m_BlurChainView.Reset();
            for (int k = 0; k < BLUR_DOWN_LEVELS; ++k)
            {
                m_BlurDownRtv[k].Reset();
                m_BlurDownSrv[k].Reset();
                m_BlurChainRtv[k].Reset();
            }
            m_BlurDown.Reset();
            m_BlurChain.Reset();

            // As many levels as stay at least 2 pixels on the short side, at most BLUR_DOWN_LEVELS.
            UINT levels = 1;
            while (levels < BLUR_DOWN_LEVELS && std::min( width, height ) >> levels >= 2)
                ++levels;
            if (levels < 2)
                return false;

            D3D11_TEXTURE2D_DESC desc = {};
            desc.Width = width;
            desc.Height = height;
            desc.MipLevels = levels;
            desc.ArraySize = 1;
            desc.Format = frame.Format;
            desc.SampleDesc.Count = 1;
            desc.Usage = D3D11_USAGE_DEFAULT;
            desc.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
            bool made = SUCCEEDED( m_Device->CreateTexture2D( &desc, nullptr, m_BlurDown.Put() ) );
            desc.MipLevels = levels - 1;
            made = made && SUCCEEDED( m_Device->CreateTexture2D( &desc, nullptr, m_BlurChain.Put() ) );
            for (UINT k = 0; made && k < levels; ++k)
            {
                D3D11_RENDER_TARGET_VIEW_DESC target = {};
                target.Format = frame.Format;
                target.ViewDimension = D3D11_RTV_DIMENSION_TEXTURE2D;
                target.Texture2D.MipSlice = k;
                D3D11_SHADER_RESOURCE_VIEW_DESC view = {};
                view.Format = frame.Format;
                view.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D;
                view.Texture2D.MostDetailedMip = k;
                view.Texture2D.MipLevels = 1;
                made = SUCCEEDED( m_Device->CreateRenderTargetView( m_BlurDown.Get(), &target, m_BlurDownRtv[k].Put() ) ) &&
                    SUCCEEDED( m_Device->CreateShaderResourceView( m_BlurDown.Get(), &view, m_BlurDownSrv[k].Put() ) );
                if (made && k + 1 < levels)
                    made = SUCCEEDED( m_Device->CreateRenderTargetView( m_BlurChain.Get(), &target, m_BlurChainRtv[k].Put() ) );
            }
            made = made && SUCCEEDED( m_Device->CreateShaderResourceView( m_BlurChain.Get(), nullptr, m_BlurChainView.Put() ) );
            Log( "Blur chain: %ux%u, %u levels down, %u levels in the chain %s", width, height, levels, levels - 1, made ? "created" : "FAILED" );
            if (!made)
            {
                m_BlurChainView.Reset();
                m_BlurDown.Reset();
                m_BlurChain.Reset();
                m_BlurDownLevels = 0;
                return false;
            }
            m_BlurDownLevels = levels;
        }

        auto & raster = m_ReflRasters[0x300];
        if (!raster)
        {
            D3D11_RASTERIZER_DESC raster_desc = {};
            raster_desc.FillMode = D3D11_FILL_SOLID;
            raster_desc.CullMode = D3D11_CULL_NONE;
            raster_desc.DepthClipEnable = FALSE;
            m_Device->CreateRasterizerState( &raster_desc, raster.Put() );
        }
        m_Context->OMSetBlendState( nullptr, nullptr, 0xFFFFFFFF );
        m_Context->OMSetDepthStencilState( nullptr, 0 );
        m_Context->RSSetState( raster.Get() );
        m_Context->IASetInputLayout( nullptr );
        m_Context->IASetPrimitiveTopology( D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST );
        m_Context->VSSetShader( m_ReflCompositeVs.Get(), nullptr, 0 );
        ID3D11SamplerState * sampler = m_PresentSampler.Get();
        m_Context->PSSetSamplers( 0, 1, &sampler );

        ID3D11ShaderResourceView * none = nullptr;
        const auto pass = [&]( ID3D11RenderTargetView * target, ID3D11ShaderResourceView * input, UINT level )
        {
            // The input of the last pass may be a level of this texture: unbound first, then the target, then the input.
            m_Context->PSSetShaderResources( 0, 1, &none );
            m_Context->OMSetRenderTargets( 1, &target, nullptr );
            const D3D11_VIEWPORT view = { 0, 0, static_cast<float>(std::max( 1u, width >> level )), static_cast<float>(std::max( 1u, height >> level )), 0, 1 };
            m_Context->RSSetViewports( 1, &view );
            m_Context->PSSetShaderResources( 0, 1, &input );
            GpuContext()->Draw( 3, 0 );
        };

        // Down: level 0 from the full size frame, each further level from the one before.
        m_Context->PSSetShader( m_BlurDownPs.Get(), nullptr, 0 );
        for (UINT k = 0; k < m_BlurDownLevels; ++k)
            pass( m_BlurDownRtv[k].Get(), k == 0 ? source : m_BlurDownSrv[k - 1].Get(), k );
        // Up: chain level k is down level k + 1 drawn with the tent at the size of level k.
        m_Context->PSSetShader( m_BlurUpPs.Get(), nullptr, 0 );
        for (UINT k = 0; k + 1 < m_BlurDownLevels; ++k)
            pass( m_BlurChainRtv[k].Get(), m_BlurDownSrv[k + 1].Get(), k );

        m_Context->PSSetShaderResources( 0, 1, &none );
        ID3D11RenderTargetView * no_target = nullptr;
        m_Context->OMSetRenderTargets( 1, &no_target, nullptr );
        InvalidatePipeline();
        return true;
    }

    // State of one car part between the steps of CarReflBatch.
    struct Driver::CarReflPart
    {
        std::uint32_t mask = 0;
        const Texture * texture = nullptr;
        std::uint32_t hash = 0;
        bool blended = false;
        std::uint32_t source = 0;
        std::uint32_t destination = 0;
        CarReflStats * stats = nullptr;
        bool glass_part = false;
        bool glass_page = false;
        std::size_t count = 0;
        std::uint64_t cells_key = 0;
        bool matte_paint = false;
        bool solid_split = false;
        float model_view[16] = {};
        double up[3] = {};
        double front[3] = {};
        double snow_up[3] = {};
        float up_sign = 1.0f;
        double object_of_view[9] = {};
        double object_rows[9] = {};
        double object_raw[9] = {};
        bool object_valid = false;
        int car_flow = -1;
        // Normal of every corner: kept in the space of the part, or (kept_normal null) built in this frame in view space.
        const std::array<float, 3> * kept_normal = nullptr;
        std::vector<std::array<double, 3>> * corner_normal = nullptr;
    };

    // Car reflections of one batch of a car part (called from Flush between BeginCarLodDraw and EndCarLodDraw).
    void Driver::CarReflBatch()
    {
        FrameLog::Scope frame_section( m_FrameLog, kFrameCarRefl );
        CarReflPart part;
        if (!CarReflSelect( part ))
            return;
        CarReflMarkCells( part );
        if (!CarReflSplitMatte( part ) || !CarReflReady( part ))
            return;
        CarReflPartSpace( part );
        CarReflNormals( part );
        CarReflQueue( part );
    }

    // Step 1: is this batch a car part that reflects (body pass, not skipped)? Glass parts and glass pages are told
    // apart here. false = not reflected, m_CarReflOutcome says why.
    bool Driver::CarReflSelect( CarReflPart & part )
    {
        const std::uint32_t mask = m_CarLodMask;
        const auto & render = m_D3D.m_Render;

        if (m_BatchPrimitive != Primitive::TRIANGLES || render[rs::ZENABLE] == 0 || m_BatchIndices.size() < 3)
        {
            m_CarReflOutcome = "no triangles or no depth test";
            return false;
        }

        const Texture * texture = m_Bound[0];
        const std::uint32_t hash = texture != nullptr ? texture->m_Hash : 0;
        const bool blended = render[rs::ALPHABLENDENABLE] != 0;
        const std::uint32_t source = render[rs::SRCBLEND];
        const std::uint32_t destination = render[rs::DESTBLEND];
        CarReflStats & stats = m_CarReflStats[mask];

        // Each texture of a pass once, to tell paint from tires, lights and glass.
        if (m_CarReflSeen.emplace( (static_cast<std::uint64_t>(mask) << 32) | hash, 1 ).second && m_CarReflLines < 300)
        {
            ++m_CarReflLines;
            Log( "Car reflections: pass %02X texture %08X %dx%d%s, blend %u (%u/%u), alpha test %u ref %u, z write %u, cull %u, %zu vertices "
                "%zu triangles", mask, hash, texture != nullptr ? texture->m_Width : 0, texture != nullptr ? texture->m_Height : 0,
                texture != nullptr && texture->m_Translucent ? " translucent" : "", blended ? 1u : 0u, source, destination,
                render[rs::ALPHATESTENABLE] != 0 ? 1u : 0u, render[rs::ALPHAREF] & 0xFF, render[rs::ZWRITEENABLE] != 0 ? 1u : 0u,
                render[rs::CULLMODE], m_BatchVertices.size(), m_BatchIndices.size() / 3 );
        }

        // Body passes only (0x50, in the car 0x10 and 0x40), no wheels (0x20) and no interior (0x30).
        if ((mask & 0x20) != 0 || (mask & 0x50) == 0)
        {
            m_CarReflOutcome = "pass is no body pass";
            return false;
        }

        if (std::find( m_ConfigCarReflSkip.begin(), m_ConfigCarReflSkip.end(), hash ) != m_ConfigCarReflSkip.end())
        {
            ++stats.m_Skipped;
            m_CarReflOutcome = "SkipTextures";
            return false;
        }
        // B34: door handle and lamps ('SkipParts'): small grey details, the paint reflection made them a bright ring.
        if (m_CarPart >= 0 && std::find( m_ConfigCarReflSkipParts.begin(), m_ConfigCarReflSkipParts.end(), m_CarPart >> 8 ) != m_ConfigCarReflSkipParts.end())
        {
            ++stats.m_Skipped;
            m_CarReflOutcome = "SkipParts";
            return false;
        }
        // B34: glass parts reflect as a whole as glass (own strength, no paint look); 'GlassStrength' 0 = none at all.
        const bool glass_part = m_CarPart >= 0 &&
            std::find( m_ConfigCarReflGlassParts.begin(), m_ConfigCarReflGlassParts.end(), m_CarPart >> 8 ) != m_ConfigCarReflGlassParts.end();
        if (glass_part)
        {
            if (m_CarReflGlassLogged.insert( static_cast<int>(reinterpret_cast<std::uintptr_t>(m_CarLodObject) * 31u) ^ m_CarPart ).second &&
                m_CarReflGlassLogged.size() <= 128 && m_CarReflLines < 400)
            {
                ++m_CarReflLines;
                Log( "Car reflections: car %p glass part %d/%d texture %08X reflected as glass (GlassParts, B34)", m_CarLodObject,
                    m_CarPart >> 8, m_CarPart & 0xFF, hash );
            }
            if (m_ConfigCarReflGlassStrength <= 0.0f)
            {
                ++stats.m_Skipped;
                m_CarReflOutcome = "glass part, GlassStrength 0";
                return false;
            }
        }
        // B34: the windows of most cars are the glass texture on a body part: they reflect as glass, only their see-through texels.
        const bool glass_page = !glass_part && blended && texture != nullptr && texture->m_GlassPage && m_ConfigCarReflGlassStrength > 0.0f;
        if (glass_page && m_CarReflAlphaSkipped.insert( hash ).second && m_CarReflAlphaSkipped.size() <= 64 && m_CarReflLines < 300)
        {
            ++m_CarReflLines;
            Log( "Car reflections: texture %08X %dx%d part %d/%d is a glass texture, reflected as glass (B34)", hash, texture->m_Width,
                texture->m_Height, m_CarPart >> 8, m_CarPart & 0xFF );
        }
        // B34: the game draws every window twice with the same corners (the glass, then a second layer). One reflection only.
        if ((glass_part || glass_page) && !m_BatchVertices.empty())
        {
            const TlVertex & first = m_BatchVertices[0];
            if (m_CarReflGlassCount == m_BatchVertices.size() && m_CarReflGlassFirst[0] == first.m_X &&
                m_CarReflGlassFirst[1] == first.m_Y && m_CarReflGlassFirst[2] == first.m_Z)
            {
                ++stats.m_Skipped;
                m_CarReflOutcome = "second layer of a window";
                return false;
            }
            m_CarReflGlassCount = m_BatchVertices.size();
            m_CarReflGlassQueued = false; // set by CarReflQueue
            m_CarReflGlassFirst[0] = first.m_X;
            m_CarReflGlassFirst[1] = first.m_Y;
            m_CarReflGlassFirst[2] = first.m_Z;
        }
        // B34: grilles and meshes, mostly half transparent texels.
        // Not on glass parts: glass is half transparent all over and reflects as glass (B34, the GT1 side window stayed bare).
        if (!glass_part && !glass_page && m_ConfigCarReflSkipAlphaMid > 0.0f && texture != nullptr && texture->m_Translucent &&
            texture->m_AlphaMid >= m_ConfigCarReflSkipAlphaMid)
        {
            ++stats.m_Skipped;
            if (m_CarReflAlphaSkipped.insert( hash ).second && m_CarReflAlphaSkipped.size() <= 64 && m_CarReflLines < 300)
            {
                ++m_CarReflLines;
                Log( "Car reflections: texture %08X %dx%d part %d/%d left out, %.0f%% half transparent (SkipAlphaMid %.2f, B34)", hash,
                    texture->m_Width, texture->m_Height, m_CarPart >> 8, m_CarPart & 0xFF, texture->m_AlphaMid * 100.0f, m_ConfigCarReflSkipAlphaMid );
            }
            m_CarReflOutcome = "SkipAlphaMid (grille)";
            return false;
        }

        part.mask = mask;
        part.texture = texture;
        part.hash = hash;
        part.blended = blended;
        part.source = source;
        part.destination = destination;
        part.stats = &stats;
        part.glass_part = glass_part;
        part.glass_page = glass_page;
        return true;
    }

    // Step 2: glossy parts mark the texture cells they cover; matte parts later keep only the paint on such cells.
    void Driver::CarReflMarkCells( CarReflPart & part )
    {
        const std::uint32_t mask = part.mask;
        const std::uint32_t hash = part.hash;

        // Cell of a texture coordinate, in 64 x 64 cells of the texture.
        const auto cell = []( float t ) { return std::clamp( static_cast<int>(std::floor( t * 64.0f )), 0, 63 ); };
        const std::size_t count = m_BatchVertices.size();
        const auto corners = [&]( std::size_t i ) -> std::array<std::uint16_t, 3>
        {
            const std::uint16_t ia = m_BatchIndices[i], ib = m_BatchIndices[i + 1], ic = m_BatchIndices[i + 2];
            return { ia, ib, ic };
        };

        if (m_CarPartBody && hash != 0 && m_CarReflBodyTextures.insert( hash ).second)
        {
            if (m_CarReflBodyTextures.size() > 256)
                m_CarReflBodyTextures = { hash };
            if (m_CarReflLines < 300)
            {
                ++m_CarReflLines;
                Log( "Car reflections: paint texture %08X (body)", hash );
            }
        }

        // Glossy parts mark the cells of their textures they cover: the cells of their corners and those whose centre is
        // inside.
        // The triangles of a part and level do not change from frame to frame: mark the cells once per (texture, part, pass, size).
        const std::uint64_t cells_key = (static_cast<std::uint64_t>(hash) << 32) ^ (static_cast<std::uint64_t>(m_CarPart & 0xFFFF) << 16) ^
            (static_cast<std::uint64_t>(mask & 0xFF) << 8) ^ (static_cast<std::uint64_t>(m_BatchIndices.size() / 3) * 0x9E3779B1ull);
        if (!m_CarPartMatte && hash != 0 && m_CarReflCellsDone.insert( cells_key ).second)
        {
            if (m_CarReflCellsDone.size() > 4096)
                m_CarReflCellsDone = { cells_key };
            auto found = m_CarReflPaintCells.find( hash );
            if (found == m_CarReflPaintCells.end())
            {
                if (m_CarReflPaintCells.size() > 256)
                {
                    m_CarReflPaintCells.clear();
                    m_CarReflCellsDone = { cells_key };
                }
                found = m_CarReflPaintCells.emplace( hash, std::array<std::uint64_t, 64>{} ).first;
            }
            auto & cells = found->second;
            for (std::size_t i = 0; i + 2 < m_BatchIndices.size(); i += 3)
            {
                const auto c = corners( i );
                if (c[0] >= count || c[1] >= count || c[2] >= count)
                    continue;
                float u[3], v[3];
                for (int j = 0; j < 3; ++j)
                {
                    u[j] = m_BatchVertices[c[j]].m_U0 * 64.0f;
                    v[j] = m_BatchVertices[c[j]].m_V0 * 64.0f;
                    cells[cell( v[j] / 64.0f )] |= 1ull << cell( u[j] / 64.0f );
                }
                const float area = (u[1] - u[0]) * (v[2] - v[0]) - (u[2] - u[0]) * (v[1] - v[0]);
                if (std::abs( area ) < 1e-9f)
                    continue;
                const int x0 = cell( std::min( { u[0], u[1], u[2] } ) / 64.0f ), x1 = cell( std::max( { u[0], u[1], u[2] } ) / 64.0f );
                const int y0 = cell( std::min( { v[0], v[1], v[2] } ) / 64.0f ), y1 = cell( std::max( { v[0], v[1], v[2] } ) / 64.0f );
                for (int y = y0; y <= y1; ++y)
                    for (int x = x0; x <= x1; ++x)
                    {
                        const float px = x + 0.5f, py = y + 0.5f;
                        const float a = ((u[1] - px) * (v[2] - py) - (u[2] - px) * (v[1] - py)) / area;
                        const float b = ((u[2] - px) * (v[0] - py) - (u[0] - px) * (v[2] - py)) / area;
                        if (a >= 0.0f && b >= 0.0f && a + b <= 1.0f)
                            cells[static_cast<std::size_t>(y)] |= 1ull << x;
                    }
            }
        }

        part.count = count;
        part.cells_key = cells_key;
    }

    namespace
    {
        // Interior of a car and its people: driver 9, interior 24, headliner 25, dashboard 26, instruments 28-30, arms 43, door
        // trim 44, seats 45, wheel 46, sun visors 49, hands 56, passenger 59.
        bool IsInteriorPart(
            int part
        )
        {
            return part == 9 || (part >= 24 && part <= 26) || (part >= 28 && part <= 30) || (part >= 43 && part <= 46) || part == 49 ||
                part == 56 || part == 59;
        }
    }

    // Step 3: matte parts (cloth tops, MatteParts, MatteSolid): find the triangles of paint in them (game paint mask,
    // colours, marked cells) into m_CarReflIndices. false = nothing of the part reflects.
    bool Driver::CarReflSplitMatte( CarReflPart & part )
    {
        const std::uint32_t mask = part.mask;
        const Texture * texture = part.texture;
        const std::uint32_t hash = part.hash;
        CarReflStats & stats = *part.stats;
        const std::size_t count = part.count;

        // Cell of a texture coordinate, in 64 x 64 cells of the texture.
        const auto cell = []( float t ) { return std::clamp( static_cast<int>(std::floor( t * 64.0f )), 0, 63 ); };
        const auto corners = [&]( std::size_t i ) -> std::array<std::uint16_t, 3>
        {
            const std::uint16_t ia = m_BatchIndices[i], ib = m_BatchIndices[i + 1], ic = m_BatchIndices[i + 2];
            return { ia, ib, ic };
        };

        // B34: a body part may use a corner of the interior texture, that does not make the interior paint. A texture on which
        // one pure interior part has many triangles is the interior page, all matte parts on it stay matte. Measured on 40 paint
        // textures: at most 20 triangles of such a part (small trim); on the interior page 123 to 257.
        constexpr std::size_t INTERIOR_PAGE_TRIANGLES = 60;
        static constexpr int INTERIOR_PARTS[] = { 9, 24, 25, 26, 28, 29, 30, 43, 45, 46, 49, 56, 59 };
        // One such batch used to be enough, for the rest of the session: the paint page of a 356 A got on the list and its painted
        // rear (part 41) stayed matte (BUGS.md 22.2). Now the body (part 1) votes against it: at least 132 of its triangles lie on
        // every paint page, at most 38 on any other page (all car models). A tie is paint (interior of the traffic cars eas2 and
        // eas8 on their paint page).
        constexpr std::size_t BODY_PAGE_TRIANGLES = 40;
        struct PageVotes { std::uint32_t m_Interior = 0; std::uint32_t m_Body = 0; };
        static thread_local std::unordered_map<std::uint32_t, PageVotes> page_votes;
        static thread_local int page_lines = 0; // own line limit, the shared 400 were used up when it happened
        const std::size_t page_triangles = m_BatchIndices.size() / 3;
        const bool interior_vote = m_CarPartMatte && m_CarPart >= 0 && page_triangles >= INTERIOR_PAGE_TRIANGLES &&
            std::find( std::begin( INTERIOR_PARTS ), std::end( INTERIOR_PARTS ), m_CarPart >> 8 ) != std::end( INTERIOR_PARTS );
        const bool body_vote = m_CarPartBody && page_triangles >= BODY_PAGE_TRIANGLES;
        if (hash != 0 && (interior_vote || body_vote))
        {
            if (page_votes.size() > 1024)
            {
                page_votes.clear();
                m_CarReflInteriorPages.clear();
            }
            PageVotes & votes = page_votes[hash];
            const bool first = interior_vote && votes.m_Interior == 0;
            ++(interior_vote ? votes.m_Interior : votes.m_Body);
            const bool is_interior = votes.m_Interior > votes.m_Body;
            const bool changed = is_interior ? m_CarReflInteriorPages.insert( hash ).second : m_CarReflInteriorPages.erase( hash ) != 0;
            if ((changed || first) && page_lines < 200)
            {
                ++page_lines;
                Log( "Car reflections: texture %08X is %s page (part %d/%d, %zu triangles; votes interior %u, body %u) (B34/B28)", hash,
                    is_interior ? "the interior" : "a paint", m_CarPart >> 8, m_CarPart & 0xFF, page_triangles, votes.m_Interior, votes.m_Body );
            }
        }
        const bool interior_page = m_CarPartMatte && m_CarReflInteriorPages.count( hash ) != 0;
        // '[CarReflections] InteriorMatte': the game tints seats, dashboard and trim with a colour as well, so its paint mask took
        // them for paint and the sky was mirrored in them. Interior parts (with door trim 44) and all matte parts on the interior
        // page hold no paint, whatever the mask says.
        const bool interior = m_CarPartMatte && m_ConfigCarReflInteriorMatte != 0 && (interior_page || IsInteriorPart( m_CarPart >= 0 ? m_CarPart >> 8 : -1 ));

        // B42: the game's paint mask of this page (tinted texels, paint_mask.h). With it a matte part is split by it alone; the
        // rules by cells and colours below (B28, B38, B42 MatteDarkDistance) stay for pages without a mask.
        const paint_mask::Mask * const game_mask = m_ConfigCarReflPaintMask != 0 && m_CarPartMatte && !interior && texture != nullptr &&
            texture->m_PaintMask ? texture->m_PaintMask.get() : nullptr;

        // Cloth tops and other parts from '[CarReflections] MatteParts', apart from the paint in them (split below).
        // B28: parts of '[CarReflections] MatteSolid' hold no paint, they stay matte all over.
        const bool matte_solid = game_mask == nullptr && m_CarPartMatte && !interior && m_CarPart >= 0 &&
            std::find( m_ConfigCarReflMatteSolid.begin(), m_ConfigCarReflMatteSolid.end(), m_CarPart >> 8 ) != m_ConfigCarReflMatteSolid.end();
        const auto paint_cells = game_mask == nullptr && m_CarPartMatte && !matte_solid && !interior_page && !interior && m_CarReflBodyTextures.count( hash ) != 0 ? m_CarReflPaintCells.find( hash )
            : m_CarReflPaintCells.end();
        const bool matte_paint = paint_cells != m_CarReflPaintCells.end();
        const auto log_matte = [&]( std::size_t kept )
        {
            // Once matte and once as paint (the first frame the paint cells are not known yet).
            const std::uint64_t key = static_cast<std::uint64_t>(mask) << 56 | (matte_paint ? 1ull << 55 : 0ull) |
                static_cast<std::uint64_t>(m_CarPart & 0xFFFFFF) << 32 | hash;
            if (!m_CarReflMatteSeen.insert( key ).second || m_CarReflLines >= 300)
                return;
            ++m_CarReflLines;
            Log( "Car reflections: pass %02X matte part %d/%d texture %08X %dx%d%s, %zu of %zu triangles reflected as paint", mask,
                m_CarPart >> 8, m_CarPart & 0xFF, hash, texture != nullptr ? texture->m_Width : 0, texture != nullptr ? texture->m_Height : 0,
                matte_paint ? " (paint)" : "", kept, m_BatchIndices.size() / 3 );
            if (!matte_paint || m_ConfigCarReflDebug == 0)
                return;

            // With '[CarReflections] Debug', next to the log: the cells glossy parts cover ('#') and the corners of the part's
            // triangles on the texture.
            const std::size_t slash = m_LogPath.find_last_of( "\\/" );
            char name[64];
            std::snprintf( name, sizeof( name ), "carrefl_uv_%d_%d_%08X.txt", m_CarPart >> 8, m_CarPart & 0xFF, hash );
            FILE * file = std::fopen( ((slash != std::string::npos ? m_LogPath.substr( 0, slash + 1 ) : std::string()) + name).c_str(), "w" );
            if (file == nullptr)
                return;
            for (std::size_t y = 0; y < 64; ++y)
            {
                for (int x = 0; x < 64; ++x)
                    std::fputc( (paint_cells->second[y] >> x & 1) != 0 ? '#' : '.', file );
                std::fputc( '\n', file );
            }
            for (std::size_t i = 0; i + 2 < m_BatchIndices.size(); i += 3)
            {
                const auto c = corners( i );
                if (c[0] < count && c[1] < count && c[2] < count)
                    std::fprintf( file, "%.4f %.4f %.4f %.4f %.4f %.4f\n", m_BatchVertices[c[0]].m_U0, m_BatchVertices[c[0]].m_V0,
                        m_BatchVertices[c[1]].m_U0, m_BatchVertices[c[1]].m_V0, m_BatchVertices[c[2]].m_U0, m_BatchVertices[c[2]].m_V0 );
            }
            std::fclose( file );
        };
        // B28 (rear deck of 41): in a MatteSolid part the triangles of clearly coloured texels stay paint (red rear lid of a
        // 356 hardtop), the grey, black or scratched cloth stays matte. Needs readable colours (not BC compressed).
        // B38: a light paint (white, ivory, beige 356 A) is no clear colour, its whole rear deck stayed matte. Texels close to
        // the light main colour of the paint (largest colour group of the cells glossy parts cover) count as paint as well;
        // black and grey cloth is far from it.
        // B42 Franky: a black 356 Speedster (variant 2 of part 41 = open with painted rear lid, main colour 313131) had a matte
        // lid, 0 of 9 triangles. On a dark car a triangle is paint when all four samples lie close to the dark main colour
        // ('MatteDarkDistance', default 20, far tighter than 48 for light paint): the lid has the paint of the body, tinted
        // and shaded the same. The cloth of 41 mostly comes on its own texture (cabrio.fsh, 6A3D8785, no glossy part covers
        // it, so no main colour there: stays matte). Cloth painted on the paint page (356 B, B28) is black or dark grey;
        // on a black car it may come within the distance, not measured (the log gives the distances).
        bool solid_split = false;
        const char * solid_outcome = nullptr;
        // B42: a triangle is paint when at least 3 of its 4 samples (centre and halfway to each corner) lie on cells that are
        // mostly tinted. Cloth, rubber, chrome and lamps on the same page are left as the game leaves them: matte.
        // The answer depends on nothing but the key, so it is kept.
        std::uint64_t mask_key = 0;
        const CarReflMaskKeep * mask_kept = nullptr;
        if (game_mask != nullptr)
        {
            mask_key = CarReflShape( m_BatchVertices.data(), count, m_BatchIndices.data(), m_BatchIndices.size(), true );
            mask_key = (mask_key ^ (static_cast<std::uint64_t>(m_CarPart & 0xFFFFFF) << 32 | hash)) * 0x9E3779B97F4A7C15ull;
            mask_key = (mask_key ^ mask_key >> 32 ^ reinterpret_cast<std::uintptr_t>(game_mask)) * 0xC2B2AE3D27D4EB4Full;
            const auto found = m_CarReflMaskKeep.find( mask_key );
            if (found != m_CarReflMaskKeep.end())
                mask_kept = &found->second;
        }
        if (mask_kept != nullptr)
        {
            m_CarReflIndices.assign( mask_kept->m_Indices.begin(), mask_kept->m_Indices.end() );
            solid_split = !m_CarReflIndices.empty();
            if (!solid_split)
                solid_outcome = "matte part, no paint in the game's paint mask (B42)";
        }
        else if (game_mask != nullptr)
        {
            m_CarReflIndices.clear();
            for (std::size_t i = 0; i + 2 < m_BatchIndices.size(); i += 3)
            {
                const auto c = corners( i );
                if (c[0] >= count || c[1] >= count || c[2] >= count)
                    continue;
                const TlVertex & a = m_BatchVertices[c[0]];
                const TlVertex & b = m_BatchVertices[c[1]];
                const TlVertex & d = m_BatchVertices[c[2]];
                const float u = (a.m_U0 + b.m_U0 + d.m_U0) / 3.0f;
                const float v = (a.m_V0 + b.m_V0 + d.m_V0) / 3.0f;
                int votes = game_mask->At( u, v ) >= 0.5f ? 1 : 0;
                for (const TlVertex * corner : { &a, &b, &d })
                    votes += game_mask->At( (u + corner->m_U0) * 0.5f, (v + corner->m_V0) * 0.5f ) >= 0.5f ? 1 : 0;
                if (votes >= 3)
                    m_CarReflIndices.insert( m_CarReflIndices.end(), { c[0], c[1], c[2] } );
            }
            if (m_CarReflMaskKeep.size() >= 2048) // clipped shapes near the camera come and go
                m_CarReflMaskKeep.clear();
            m_CarReflMaskKeep[mask_key] = { texture->m_PaintMask, m_CarReflIndices };
            const std::size_t kept = m_CarReflIndices.size() / 3;
            const std::uint64_t key = 1ull << 62 | static_cast<std::uint64_t>(m_CarPart & 0xFFFFFF) << 32 | hash;
            if (m_CarReflMatteSeen.insert( key ).second && m_CarReflSolidLines < 200)
            {
                ++m_CarReflSolidLines;
                Log( "Car reflections: matte part %d/%d texture %08X %dx%d: %zu of %zu triangles paint by the game's paint mask (B42)",
                    m_CarPart >> 8, m_CarPart & 0xFF, hash, texture->m_Width, texture->m_Height, kept, m_BatchIndices.size() / 3 );
            }
            solid_split = kept != 0;
            if (!solid_split)
                solid_outcome = "matte part, no paint in the game's paint mask (B42)";
        }
        if (matte_solid && texture != nullptr)
        {
            const std::vector<std::uint32_t> & colours = CarReflCellColours( texture );
            if (colours.empty())
                solid_outcome = "matte solid part, colours not readable";
            else
            {
                // The main colour of this page, kept while the covered cells stay the same.
                std::uint32_t main_colour = 0xFFFFFFFFu;
                const auto covered_cells = m_CarReflPaintCells.find( hash );
                if (covered_cells != m_CarReflPaintCells.end())
                {
                    std::uint64_t signature = 14695981039346656037ull ^ colours.size();
                    for (const std::uint64_t row : covered_cells->second)
                    {
                        signature ^= row;
                        signature *= 1099511628211ull;
                    }
                    if (m_CarReflMainColours.size() > 1024)
                        m_CarReflMainColours.clear();
                    CarReflMainColour & kept_main = m_CarReflMainColours[hash];
                    if (!kept_main.m_Valid || kept_main.m_Signature != signature)
                    {
                        kept_main.m_Valid = true;
                        kept_main.m_Signature = signature;
                        kept_main.m_Colour = 0xFFFFFFFFu;
                        std::map<std::uint32_t, std::array<std::uint32_t, 4>> bins; // count, sums of r, g, b
                        std::uint32_t covered = 0;
                        for (std::size_t y = 0; y < 64; ++y)
                            for (std::size_t x = 0; x < 64; ++x)
                                if ((covered_cells->second[y] >> x & 1) != 0 && colours[y * 64 + x] != 0xFFFFFFFFu)
                                {
                                    const std::uint32_t c = colours[y * 64 + x];
                                    const std::uint32_t r = c >> 16 & 0xFF, g = c >> 8 & 0xFF, b = c & 0xFF;
                                    auto & bin = bins[(r >> 4) << 8 | (g >> 4) << 4 | (b >> 4)];
                                    ++bin[0];
                                    bin[1] += r;
                                    bin[2] += g;
                                    bin[3] += b;
                                    ++covered;
                                }
                        const std::array<std::uint32_t, 4> * largest = nullptr;
                        for (const auto & entry : bins)
                            if (largest == nullptr || entry.second[0] > (*largest)[0])
                                largest = &entry.second;
                        // At least 32 covered cells, and the main group at least a tenth of them.
                        if (largest != nullptr && covered >= 32 && (*largest)[0] * 10 >= covered)
                            kept_main.m_Colour = ((*largest)[1] / (*largest)[0]) << 16 | ((*largest)[2] / (*largest)[0]) << 8 |
                                (*largest)[3] / (*largest)[0];
                    }
                    main_colour = kept_main.m_Colour;
                }
                const int main_r = static_cast<int>(main_colour >> 16 & 0xFF), main_g = static_cast<int>(main_colour >> 8 & 0xFF),
                    main_b = static_cast<int>(main_colour & 0xFF);
                const bool main_light = main_colour != 0xFFFFFFFFu && main_r * 2126 + main_g * 7152 + main_b * 722 >= 96 * 10000;
                const bool main_dark = main_colour != 0xFFFFFFFFu && !main_light;
                const int dark_limit = main_dark ? m_ConfigCarReflMatteDark : 0;
                std::size_t by_colour = 0, by_light = 0, by_dark = 0;
                int dark_nearest = 1 << 30, dark_farthest = -1; // B42: per triangle the largest distance of its samples
                const auto main_distance = [&]( float u, float v )
                {
                    const std::uint32_t c = colours[static_cast<std::size_t>(cell( v )) * 64 + static_cast<std::size_t>(cell( u ))];
                    if (c == 0xFFFFFFFFu)
                        return 1 << 30;
                    const int r = static_cast<int>(c >> 16 & 0xFF) - main_r, g = static_cast<int>(c >> 8 & 0xFF) - main_g,
                        b = static_cast<int>(c & 0xFF) - main_b;
                    return static_cast<int>(std::sqrt( static_cast<double>(r * r + g * g + b * b) ) + 0.5);
                };
                // 0 = cloth, 1 = clearly coloured, 2 = close to the light main colour.
                const auto paint_kind = [&]( float u, float v )
                {
                    const std::uint32_t c = colours[static_cast<std::size_t>(cell( v )) * 64 + static_cast<std::size_t>(cell( u ))];
                    if (c == 0xFFFFFFFFu)
                        return 0;
                    const int r = static_cast<int>(c >> 16 & 0xFF), g = static_cast<int>(c >> 8 & 0xFF), b = static_cast<int>(c & 0xFF);
                    if (std::max( { r, g, b } ) - std::min( { r, g, b } ) >= 48)
                        return 1;
                    if (main_light && (r - main_r) * (r - main_r) + (g - main_g) * (g - main_g) + (b - main_b) * (b - main_b) < 48 * 48)
                        return 2;
                    return 0;
                };
                m_CarReflIndices.clear();
                for (std::size_t i = 0; i + 2 < m_BatchIndices.size(); i += 3)
                {
                    const auto c = corners( i );
                    if (c[0] >= count || c[1] >= count || c[2] >= count)
                        continue;
                    const TlVertex & a = m_BatchVertices[c[0]];
                    const TlVertex & b = m_BatchVertices[c[1]];
                    const TlVertex & d = m_BatchVertices[c[2]];
                    const float u = (a.m_U0 + b.m_U0 + d.m_U0) / 3.0f;
                    const float v = (a.m_V0 + b.m_V0 + d.m_V0) / 3.0f;
                    int votes = 0, light_votes = 0;
                    const auto vote = [&]( int kind )
                    {
                        votes += kind != 0 ? 1 : 0;
                        light_votes += kind == 2 ? 1 : 0;
                    };
                    vote( paint_kind( u, v ) );
                    for (const TlVertex * corner : { &a, &b, &d })
                        vote( paint_kind( (u + corner->m_U0) * 0.5f, (v + corner->m_V0) * 0.5f ) );
                    // B42: on a dark car the farthest of the four samples from the main colour.
                    int dark_distance = 1 << 30;
                    if (main_dark)
                    {
                        dark_distance = main_distance( u, v );
                        for (const TlVertex * corner : { &a, &b, &d })
                            dark_distance = std::max( dark_distance, main_distance( (u + corner->m_U0) * 0.5f, (v + corner->m_V0) * 0.5f ) );
                        if (dark_distance < (1 << 30))
                        {
                            dark_nearest = std::min( dark_nearest, dark_distance );
                            dark_farthest = std::max( dark_farthest, dark_distance );
                        }
                    }
                    if (votes >= 3)
                    {
                        m_CarReflIndices.insert( m_CarReflIndices.end(), { c[0], c[1], c[2] } );
                        if (light_votes * 2 > votes)
                            ++by_light;
                        else
                            ++by_colour;
                    }
                    else if (dark_distance < dark_limit)
                    {
                        m_CarReflIndices.insert( m_CarReflIndices.end(), { c[0], c[1], c[2] } );
                        ++by_dark;
                    }
                }
                const std::size_t kept = m_CarReflIndices.size() / 3;
                const std::uint64_t key = 1ull << 63 | static_cast<std::uint64_t>(m_CarPart & 0xFFFFFF) << 32 | hash;
                if (m_CarReflMatteSeen.insert( key ).second && m_CarReflSolidLines < 200)
                {
                    ++m_CarReflSolidLines;
                    char main_text[40] = "none";
                    if (main_colour != 0xFFFFFFFFu)
                        std::snprintf( main_text, sizeof( main_text ), "%06X %s", main_colour, main_light ? "light" : "dark" );
                    // B42: on a dark car the distances of the triangles to the main colour (largest of the four samples),
                    // to set 'MatteDarkDistance' between the lid and the cloth.
                    char dark_text[80] = "";
                    if (main_dark && dark_farthest >= 0)
                        std::snprintf( dark_text, sizeof( dark_text ), ", distances to it %d..%d, limit %d", dark_nearest,
                            dark_farthest, dark_limit );
                    Log( "Car reflections: matte solid part %d/%d texture %08X %dx%d: %zu of %zu triangles reflected as paint "
                        "(%zu coloured, %zu like the light paint, %zu like the dark paint; main colour %s%s) (B28/B38/B42)",
                        m_CarPart >> 8, m_CarPart & 0xFF, hash, texture->m_Width, texture->m_Height, kept, m_BatchIndices.size() / 3,
                        by_colour, by_light, by_dark, main_text, dark_text );
                }
                solid_split = kept != 0;
                if (!solid_split)
                    solid_outcome = main_light ? "matte solid part, no coloured or light paint triangles"
                        : main_dark ? "matte solid part, no coloured or dark paint triangles"
                        : "matte solid part, no coloured triangles (main colour unknown)";
            }
        }
        if (m_CarPartMatte && !matte_paint && !solid_split)
        {
            log_matte( 0 );
            ++stats.m_Matte;
            m_CarReflOutcome = solid_outcome != nullptr ? solid_outcome : interior ? "interior, matte (InteriorMatte)" : "matte part (MatteParts)";
            return false;
        }

        // Paint in a matte part: only the triangles whose centre lies on cells a glossy part covers too (the rear
        // deck next to a cloth top on the same page). The body comes after the tops in R3DCarLOD::Draw: the first frame
        // the tops are matte all over.
        if (matte_paint)
        {
            const auto & cells = paint_cells->second;

            // Elsewhere the colour: the colours of the covered cells (each at least 2 % of them) are the paint with its stripes,
            // triangles of about these colours are paint too (cloth is dark, unless the car is).
            const std::vector<std::uint32_t> & colours = CarReflCellColours( texture );
            const auto channels = []( std::uint32_t c )
            {
                return std::array<int, 3>{ static_cast<int>(c >> 16 & 0xFF), static_cast<int>(c >> 8 & 0xFF), static_cast<int>(c & 0xFF) };
            };
            // 9.15e: kept per texture while the covered cells (and the grey setting) stay the same.
            std::uint64_t signature = 14695981039346656037ull ^ colours.size();
            for (const std::uint64_t row : cells)
            {
                signature ^= row;
                signature *= 1099511628211ull;
            }
            CarReflPalette & kept_palette = m_CarReflPalettes[hash];
            std::vector<std::array<int, 3>> & palette = kept_palette.m_Colours;
            const bool palette_fresh = kept_palette.m_Signature == signature && kept_palette.m_Grey == m_ConfigCarReflMatteGrey;
            if (!palette_fresh)
            {
                kept_palette.m_Signature = signature;
                kept_palette.m_Grey = m_ConfigCarReflMatteGrey;
                palette.clear();
            }
            if (!palette_fresh && !colours.empty())
            {
                std::map<std::uint32_t, std::array<std::uint32_t, 4>> bins; // count, sums of r, g, b
                std::uint32_t covered = 0;
                for (std::size_t y = 0; y < 64; ++y)
                    for (std::size_t x = 0; x < 64; ++x)
                        if ((cells[y] >> x & 1) != 0 && colours[y * 64 + x] != 0xFFFFFFFFu)
                        {
                            const auto rgb = channels( colours[y * 64 + x] );
                            auto & bin = bins[static_cast<std::uint32_t>((rgb[0] >> 4) << 8 | (rgb[1] >> 4) << 4 | (rgb[2] >> 4))];
                            ++bin[0];
                            ++covered;
                            for (std::size_t j = 0; j < 3; ++j)
                                bin[j + 1] += static_cast<std::uint32_t>(rgb[j]);
                        }
                // The main colour: the largest bin (B28).
                std::uint32_t largest = 0;
                for (const auto & entry : bins)
                    largest = std::max( largest, entry.second[0] );
                std::string listed;
                for (const auto & entry : bins)
                    if (entry.second[0] * 50 >= covered)
                    {
                        const std::array<int, 3> rgb = { static_cast<int>(entry.second[1] / entry.second[0]),
                            static_cast<int>(entry.second[2] / entry.second[0]), static_cast<int>(entry.second[3] / entry.second[0]) };
                        // Grey (spread of the channels below 32) only as the main colour: trim and shading of a coloured car
                        // are no paint, and the dark cloth of the 356 is close to them.
                        const int spread = std::max( { rgb[0], rgb[1], rgb[2] } ) - std::min( { rgb[0], rgb[1], rgb[2] } );
                        const bool grey = spread < 32 && entry.second[0] != largest;
                        char text[48];
                        std::snprintf( text, sizeof( text ), " %02X%02X%02X %u%%%s", rgb[0], rgb[1], rgb[2],
                            entry.second[0] * 100 / std::max( covered, 1u ), grey ? " grey" : "" );
                        listed += text;
                        if (!grey || m_ConfigCarReflMatteGrey > 0)
                            palette.push_back( rgb );
                    }
                if (m_CarReflPaletteLogged.insert( hash ).second && m_CarReflPaletteLogged.size() <= 64 && m_CarReflLines < 300)
                {
                    ++m_CarReflLines;
                    Log( "Car reflections: paint colours of texture %08X:%s%s", hash, listed.c_str(),
                        m_ConfigCarReflMatteGrey > 0 ? " (grey kept)" : "" );
                }
            }
            const auto like_paint = [&]( float u, float v )
            {
                const std::uint32_t colour = colours[static_cast<std::size_t>(cell( v )) * 64 + static_cast<std::size_t>(cell( u ))];
                if (colour == 0xFFFFFFFFu)
                    return false;
                const auto rgb = channels( colour );
                for (const auto & paint : palette)
                {
                    int distance = 0;
                    for (std::size_t j = 0; j < 3; ++j)
                        distance += (rgb[j] - paint[j]) * (rgb[j] - paint[j]);
                    if (distance < 40 * 40)
                        return true;
                }
                return false;
            };

            // B28: the decision of the first time this car drew this part with this geometry, if there is one.
            const std::size_t triangles = m_BatchIndices.size() / 3;
            std::uint64_t geometry = 14695981039346656037ull;
            const auto mix = [&geometry]( std::uint64_t value )
            {
                for (int shift = 0; shift < 64; shift += 8)
                {
                    geometry ^= value >> shift & 0xFF;
                    geometry *= 1099511628211ull;
                }
            };
            CarReflMatteKeep * kept_before = nullptr;
            if (m_ConfigCarReflMatteKeep > 0)
            {
                mix( reinterpret_cast<std::uintptr_t>(m_CarLodObject) );
                mix( static_cast<std::uint32_t>(m_CarPart) );
                mix( triangles );
                for (std::size_t i = 0; i < m_BatchIndices.size(); ++i)
                {
                    const std::uint16_t index = m_BatchIndices[i];
                    if (index >= count)
                        continue;
                    const std::uint32_t qu = static_cast<std::uint32_t>(std::lround( m_BatchVertices[index].m_U0 * 4096.0f ));
                    const std::uint32_t qv = static_cast<std::uint32_t>(std::lround( m_BatchVertices[index].m_V0 * 4096.0f ));
                    mix( static_cast<std::uint64_t>(qu) << 32 | qv );
                }
                const auto found = m_CarReflMatteKeep.find( geometry );
                if (found != m_CarReflMatteKeep.end() && found->second.m_Keep.size() == triangles)
                    kept_before = &found->second;
            }

            m_CarReflIndices.clear();
            // 9.15e: with a decision kept, the triangles are judged again only for the one comparison after a page change
            // (damage, logged once); otherwise the kept decision is used as it is.
            const bool judge = kept_before == nullptr || (kept_before->m_Hash != hash && !kept_before->m_Logged);
            static thread_local std::vector<std::uint8_t> decision;
            decision.assign( kept_before == nullptr ? triangles : 0, 0 );
            std::size_t changed = 0;
            for (std::size_t i = 0; i + 2 < m_BatchIndices.size(); i += 3)
            {
                const auto c = corners( i );
                if (c[0] >= count || c[1] >= count || c[2] >= count)
                    continue;
                bool keep = false;
                if (judge)
                {
                    const TlVertex & a = m_BatchVertices[c[0]];
                    const TlVertex & b = m_BatchVertices[c[1]];
                    const TlVertex & d = m_BatchVertices[c[2]];
                    const float u = (a.m_U0 + b.m_U0 + d.m_U0) / 3.0f;
                    const float v = (a.m_V0 + b.m_V0 + d.m_V0) / 3.0f;
                    keep = (cells[static_cast<std::size_t>(cell( v ))] >> cell( u ) & 1) != 0;
                    if (!keep && !palette.empty())
                    {
                        // The centre and halfway to each corner, most of them like the paint.
                        int votes = like_paint( u, v ) ? 1 : 0;
                        for (const TlVertex * corner : { &a, &b, &d })
                            votes += like_paint( (u + corner->m_U0) * 0.5f, (v + corner->m_V0) * 0.5f ) ? 1 : 0;
                        keep = votes >= 3;
                    }
                }
                if (kept_before != nullptr)
                {
                    const bool before = kept_before->m_Keep[i / 3] != 0;
                    changed += judge && before != keep ? 1 : 0;
                    keep = before;
                }
                else
                    decision[i / 3] = keep ? 1 : 0;
                if (keep)
                    m_CarReflIndices.insert( m_CarReflIndices.end(), { c[0], c[1], c[2] } );
            }
            if (m_ConfigCarReflMatteKeep > 0)
            {
                if (kept_before == nullptr)
                {
                    if (m_CarReflMatteKeep.size() >= 4096)
                        m_CarReflMatteKeep.clear();
                    m_CarReflMatteKeep[geometry] = { hash, false, std::move( decision ) };
                }
                else if (judge)
                {
                    // Compared once after the page changed (9.15e: also when nothing changed, so it is not judged again).
                    kept_before->m_Logged = true;
                    if (changed != 0 && m_CarReflLines < 300)
                    {
                        // Once per part and car: the new page (damage) would have reflected other triangles.
                        ++m_CarReflLines;
                        Log( "Car reflections: matte part %d/%d texture %08X (was %08X): %zu of %zu triangles kept as decided first (B28)",
                            m_CarPart >> 8, m_CarPart & 0xFF, hash, kept_before->m_Hash, changed, triangles );
                    }
                }
            }
            const std::size_t kept = m_CarReflIndices.size() / 3;
            log_matte( kept );
            stats.m_MatteTriangles += m_BatchIndices.size() / 3 - kept;
            if (kept == 0)
            {
                ++stats.m_Matte;
                m_CarReflOutcome = "matte part, no paint triangles";
                return false;
            }
        }

        part.matte_paint = matte_paint;
        part.solid_split = solid_split;
        return true;
    }

    // Step 4: blend, camera, resources and size allow the reflection. false = not drawn, m_CarReflOutcome says why.
    bool Driver::CarReflReady( CarReflPart & part )
    {
        const bool blended = part.blended;
        const std::uint32_t source = part.source;
        const std::uint32_t destination = part.destination;
        CarReflStats & stats = *part.stats;
        const std::size_t count = part.count;

        // The game blends the whole body (SrcAlpha/InvSrcAlpha), opaque paint and glass are told apart per pixel by alpha
        // (shaders::CAR_REFLECT); other blends (additive lights) are left out.
        if (blended && !(source == 5 && destination == 6))
        {
            ++stats.m_Blended;
            m_CarReflOutcome = "other blend";
            return false;
        }

        if (!m_CarReflCamera)
        {
            ++m_CarReflNoCamera;
            m_CarReflOutcome = "no camera";
            return false;
        }

        if (!m_CarReflSourceValid || !m_CarReflVs || !m_CarReflPs || !m_CarReflLayout || !m_CarReflConstants ||
            !m_CarReflVertexBuffer || !m_CarReflIndexBuffer || count > CAR_REFL_VERTICES || m_BatchIndices.size() > CAR_REFL_INDICES)
        {
            m_CarReflOutcome = "not ready or too big";
            return false;
        }

        // Small and far parts: a reflection a few pixels wide is not seen ('[CarReflections] MinSize', in pixels of 1440 lines).
        if (m_ConfigCarReflMinSize > 0.0f)
        {
            float low_x = 1e30f, high_x = -1e30f, low_y = 1e30f, high_y = -1e30f;
            for (const TlVertex & v : m_BatchVertices)
            {
                low_x = std::min( low_x, v.m_X );
                high_x = std::max( high_x, v.m_X );
                low_y = std::min( low_y, v.m_Y );
                high_y = std::max( high_y, v.m_Y );
            }
            if (std::max( high_x - low_x, high_y - low_y ) * 1440.0f / static_cast<float>(std::max( m_Height, 1 )) < m_ConfigCarReflMinSize)
            {
                ++stats.m_Skipped;
                m_CarReflOutcome = "MinSize";
                return false;
            }
        }

        return true;
    }

    // Step 5: space of the part: object x view of the game camera, up and front of the part, the up of the world for
    // snow, the inverse for the weather on the car and the track of the drops.
    void Driver::CarReflPartSpace( CarReflPart & part )
    {
        // Up of the car: row 1 of object x view (camera + 0x188, row vectors, as PrepareHeadMesh) of the part drawn last.
        const std::uintptr_t renderer = *reinterpret_cast<const std::uintptr_t *>(0x0069E0D4);
        std::uintptr_t camera = 0;
        float model_view[16] = {};
        double up[3] = {};
        double front[3] = {}; // B43: -z of the part in view space (model z+ = back)
        if (renderer != 0 && SafeCopy( reinterpret_cast<const void *>(renderer), &camera, 4 ) && camera != 0 &&
            SafeCopy( reinterpret_cast<const void *>(camera + 0x188), model_view, sizeof( model_view ) ))
        {
            const double up_length = std::sqrt( static_cast<double>(model_view[4]) * model_view[4] +
                static_cast<double>(model_view[5]) * model_view[5] + static_cast<double>(model_view[6]) * model_view[6] );
            if (up_length > 1e-6 && up_length < 1e6)
                for (int j = 0; j < 3; ++j)
                    up[j] = model_view[4 + j] / up_length;
            const double front_length = std::sqrt( static_cast<double>(model_view[8]) * model_view[8] +
                static_cast<double>(model_view[9]) * model_view[9] + static_cast<double>(model_view[10]) * model_view[10] );
            if (front_length > 1e-6 && front_length < 1e6)
                for (int j = 0; j < 3; ++j)
                    front[j] = -model_view[8 + j] / front_length;
        }
        // B50: snow and the density of the drops follow the up of the world (read in BeginCarLodDraw), not the up of the part:
        // a car on its side or roof gets snow from above too. Before, one smoothed vote of all cars (the side of the camera)
        // chose the sign of the part's up; with heavy damage it turned (log 'sign -1') and the snow lay under every car.
        // The sign of the part's up against the world up stays for the drops (they run to the part's -y on the side faces).
        double snow_up[3] = { up[0], up[1], up[2] };
        float up_sign = 1.0f;
        if (m_CarWorldUpValid && m_CarWorldUpFlip == m_FlipCount)
        {
            const double along = up[0] * m_CarWorldUp[0] + up[1] * m_CarWorldUp[1] + up[2] * m_CarWorldUp[2];
            up_sign = along < 0.0 ? -1.0f : 1.0f;
            ++m_CarUpParts[along < 0.0 ? 1 : 0];
            for (int j = 0; j < 3; ++j)
                snow_up[j] = m_CarWorldUp[j];
        }
        else
            ++m_CarUpParts[2];
        // Weather on the car (w3): view -> space of the part, the inverse of object x view (row vectors: view = object x R + t).
        // Drops and snow hash this position, the UV of the car textures are mirrored left and right.
        double object_of_view[9] = {};
        // 9.15e: R (rows of object x view) and its inverse as it is, the mirror of w4 not taken out.
        double object_rows[9] = {};
        double object_raw[9] = {};
        bool object_valid = false;
        {
            const double r[9] = { model_view[0], model_view[1], model_view[2], model_view[4], model_view[5], model_view[6],
                                  model_view[8], model_view[9], model_view[10] };
            const double det = r[0] * (r[4] * r[8] - r[5] * r[7]) - r[1] * (r[3] * r[8] - r[5] * r[6]) + r[2] * (r[3] * r[7] - r[4] * r[6]);
            if (std::abs( det ) > 1e-9 && std::abs( det ) < 1e9)
            {
                const double inv = 1.0 / det;
                object_of_view[0] = (r[4] * r[8] - r[5] * r[7]) * inv;
                object_of_view[1] = (r[2] * r[7] - r[1] * r[8]) * inv;
                object_of_view[2] = (r[1] * r[5] - r[2] * r[4]) * inv;
                object_of_view[3] = (r[5] * r[6] - r[3] * r[8]) * inv;
                object_of_view[4] = (r[0] * r[8] - r[2] * r[6]) * inv;
                object_of_view[5] = (r[2] * r[3] - r[0] * r[5]) * inv;
                object_of_view[6] = (r[3] * r[7] - r[4] * r[6]) * inv;
                object_of_view[7] = (r[1] * r[6] - r[0] * r[7]) * inv;
                object_of_view[8] = (r[0] * r[4] - r[1] * r[3]) * inv;
                object_valid = true;
                std::memcpy( object_rows, r, sizeof( object_rows ) );
                std::memcpy( object_raw, object_of_view, sizeof( object_raw ) );
                // w4: a negative determinant is a mirrored draw (one half of the body drawn twice, flipped left/right): the
                // same object x on both sides. With y up and z along the car kept, the flipped axis is x.
                if (det < 0.0)
                {
                    for (int j = 0; j < 3; ++j)
                        object_of_view[j * 3] = -object_of_view[j * 3];
                    ++m_CarMirrorParts[1];
                }
                else
                    ++m_CarMirrorParts[0];
            }
        }
        // Drops flowing with the speed of the car (w5): only when there are drops.
        int car_flow = -1;
        if (object_valid && m_CarWeatherOn && (m_CarWeather[1] > 0.0f || CarDropsGlassOf( m_CarWeather ) > 0.0f))
        {
            const double r[9] = { model_view[0], model_view[1], model_view[2], model_view[4], model_view[5], model_view[6],
                                  model_view[8], model_view[9], model_view[10] };
            const double det = r[0] * (r[4] * r[8] - r[5] * r[7]) - r[1] * (r[3] * r[8] - r[5] * r[6]) + r[2] * (r[3] * r[7] - r[4] * r[6]);
            car_flow = CarFlowTrackFor( model_view, det < 0.0, m_CarLodObject );
            ++m_CarFlowStats[car_flow >= 0 ? 0 : 1];
        }

        std::memcpy( part.model_view, model_view, sizeof( model_view ) );
        std::memcpy( part.up, up, sizeof( up ) );
        std::memcpy( part.front, front, sizeof( front ) );
        std::memcpy( part.snow_up, snow_up, sizeof( snow_up ) );
        part.up_sign = up_sign;
        std::memcpy( part.object_of_view, object_of_view, sizeof( object_of_view ) );
        std::memcpy( part.object_rows, object_rows, sizeof( object_rows ) );
        std::memcpy( part.object_raw, object_raw, sizeof( object_raw ) );
        part.object_valid = object_valid;
        part.car_flow = car_flow;
    }

    // Step 6: view position of every corner, corners at the same point welded (cached per part), and the normal of
    // every corner (from the part space, with creases and seams).
    void Driver::CarReflNormals( CarReflPart & part )
    {
        const auto & render = m_D3D.m_Render;
        const bool blended = part.blended;
        const std::size_t count = part.count;
        const std::uint64_t cells_key = part.cells_key;
        const float (&model_view)[16] = part.model_view;
        const double (&object_rows)[9] = part.object_rows;
        const double (&object_raw)[9] = part.object_raw;
        const bool object_valid = part.object_valid;

        const float * viewport = m_CarReflViewport.data();
        const float * view_of_clip = m_CarReflViewOfClip.data();
        const auto valid = []( const TlVertex & v ) { return CarReflUsable( v ); };

        // Corners at the same point are one vertex for the normals (the driver gets the triangles one by one).
        // The groups of a part are kept (m_CarReflWeldCache) and checked on a few corners; sorted anew only when they fail.
        const auto same_point = [&]( std::uint32_t a, std::uint32_t b )
        {
            const TlVertex & p = m_BatchVertices[a];
            const TlVertex & q = m_BatchVertices[b];
            return std::memcmp( &p.m_X, &q.m_X, 4 ) == 0 && std::memcmp( &p.m_Y, &q.m_Y, 4 ) == 0 && std::memcmp( &p.m_Rhw, &q.m_Rhw, 4 ) == 0;
        };
        // 9.15e: texture, part, pass and sizes alone were not enough. Two meshes with the same counts (left and right half
        // modelled apart, the same part of two cars) shared one entry and threw each other out every frame (17 % rebuilt
        // in the garage, 29 % in a race). A fingerprint of the index list and the texture coordinates tells them apart.
        const std::uint64_t shape = CarReflShape( m_BatchVertices.data(), count, m_BatchIndices.data(), m_BatchIndices.size(), false );
        // The texture itself too: two cars of the same model and colour have the same pages, but not the same dents.
        const std::uint32_t repaints = m_Bound[0] != nullptr ? m_Bound[0]->m_Repaints : 0;
        const std::uint64_t weld_key = cells_key ^ (static_cast<std::uint64_t>(count) * 0xC2B2AE3D27D4EB4Full) ^
            (static_cast<std::uint64_t>(blended ? 1 : 0) << 63) ^ (shape * 0x9E3779B97F4A7C15ull) ^
            (static_cast<std::uint64_t>(reinterpret_cast<std::uintptr_t>(m_Bound[0])) * 0x165667B19E3779F9ull);
        CarReflWeld * weld_entry = nullptr;
        bool weld_known = false;
        {
            const auto found = m_CarReflWeldCache.find( weld_key );
            if (found != m_CarReflWeldCache.end() && found->second.m_Group.size() == count)
            {
                weld_known = true;
                CarReflWeld & entry = found->second;
                bool still = true;
                for (int k = 0; still && k < entry.m_SameCount; ++k)
                    still = same_point( entry.m_Same[2 * k], entry.m_Same[2 * k + 1] );
                for (int k = 0; still && k < entry.m_ApartCount; ++k)
                    still = !same_point( entry.m_Apart[2 * k], entry.m_Apart[2 * k + 1] );
                if (still)
                    weld_entry = &entry;
            }
        }
        if (weld_entry != nullptr)
        {
            ++m_CarReflWeldHits;
            weld_entry->m_LastUse = m_FlipCount;
        }
        else
        {
            ++m_CarReflWeldMisses;
            ++(weld_known ? m_CarReflWeldFailed : m_CarReflWeldNew);
            // The keys once, then sorted with the index: the same groups as comparing the vertices over and over.
            struct WeldKey
            {
                std::uint32_t m_Key[3];
                std::uint32_t m_Index;
            };
            static thread_local std::vector<WeldKey> weld;
            weld.resize( count );
            for (std::size_t i = 0; i < count; ++i)
            {
                const TlVertex & v = m_BatchVertices[i];
                std::memcpy( &weld[i].m_Key[0], &v.m_X, 4 );
                std::memcpy( &weld[i].m_Key[1], &v.m_Y, 4 );
                std::memcpy( &weld[i].m_Key[2], &v.m_Rhw, 4 );
                weld[i].m_Index = static_cast<std::uint32_t>(i);
            }
            std::sort( weld.begin(), weld.end(), []( const WeldKey & a, const WeldKey & b )
            {
                return std::lexicographical_compare( a.m_Key, a.m_Key + 3, b.m_Key, b.m_Key + 3 );
            } );
            // Full: first the entries not used for 60 frames (variants of cars far behind, clipped shapes of an earlier
            // view); only when that does not free a quarter, all of it as before.
            if (m_CarReflWeldCache.size() >= 4096)
            {
                for (auto it = m_CarReflWeldCache.begin(); it != m_CarReflWeldCache.end();)
                {
                    if (m_FlipCount - it->second.m_LastUse > 60 && it->first != weld_key)
                    {
                        it = m_CarReflWeldCache.erase( it );
                        ++m_CarReflWeldEvicted;
                    }
                    else
                        ++it;
                }
                if (m_CarReflWeldCache.size() >= 3072)
                {
                    m_CarReflWeldCache.clear();
                    ++m_CarReflWeldClears;
                }
            }
            CarReflWeld & entry = m_CarReflWeldCache[weld_key];
            entry.m_LastUse = m_FlipCount;
            entry.m_ObjNormal.clear(); // 9.15e: new groups, the kept normals no longer fit
            entry.m_Group.resize( count );
            std::uint32_t groups = 0;
            for (std::size_t k = 0; k < count; ++k)
            {
                if (k > 0 && std::memcmp( weld[k].m_Key, weld[k - 1].m_Key, 12 ) != 0)
                    ++groups;
                entry.m_Group[weld[k].m_Index] = groups;
            }
            entry.m_Groups = groups;

            // Test pairs spread over the part: the first corner of a group with a later one of it, and neighbouring corners
            // of different groups.
            static thread_local std::vector<std::uint32_t> first;
            first.assign( static_cast<std::size_t>(groups) + 1, 0xFFFFFFFFu );
            for (std::size_t i = 0; i < count; ++i)
            {
                auto & f = first[entry.m_Group[i]];
                if (f == 0xFFFFFFFFu)
                    f = static_cast<std::uint32_t>(i);
            }
            entry.m_SameCount = 0;
            entry.m_ApartCount = 0;
            for (std::size_t k = 0; k < 8; ++k)
            {
                const std::size_t start = k * count / 8;
                for (std::size_t i = start; i < count && entry.m_SameCount <= static_cast<int>(k); ++i)
                {
                    const std::uint32_t f = first[entry.m_Group[i]];
                    if (f != i && entry.m_SameCount < 8)
                    {
                        entry.m_Same[2 * entry.m_SameCount] = f;
                        entry.m_Same[2 * entry.m_SameCount + 1] = static_cast<std::uint32_t>(i);
                        ++entry.m_SameCount;
                    }
                }
                if (start + 1 < count && entry.m_Group[start] != entry.m_Group[start + 1] && entry.m_ApartCount < 8)
                {
                    entry.m_Apart[2 * entry.m_ApartCount] = static_cast<std::uint32_t>(start);
                    entry.m_Apart[2 * entry.m_ApartCount + 1] = static_cast<std::uint32_t>(start + 1);
                    ++entry.m_ApartCount;
                }
            }
            weld_entry = &entry;
        }
        CarReflWeld & weld = *weld_entry;
        const std::vector<std::uint32_t> & group_of = weld.m_Group;
        const std::uint32_t groups = weld.m_Groups;

        // 9.15e '[CarReflections] ObjectNormals': a part is rigid in its own space, so its normals are built once there and
        // only turned into view space each frame (REFLEXION-WETTER.md C9-C12). Raw object space = (view - t) x R^-1 with the
        // mirror of w4 kept, so both mirrored halves of a body share the cached normals and R^-T turns them outwards again.
        const bool object_normals = m_ConfigCarReflObjectNormals != 0 && object_valid;
        const int seam_fix = object_normals && m_ConfigCarReflSeamFix != 0 ? 1 : 0;
        const auto raw_object = [&]( std::size_t i, double out[3] )
        {
            const auto view = CarReflViewOf( m_BatchVertices[i], viewport, view_of_clip );
            const double d[3] = { view[0] - model_view[12], view[1] - model_view[13], view[2] - model_view[14] };
            for (int j = 0; j < 3; ++j)
                out[j] = d[0] * object_raw[j] + d[1] * object_raw[3 + j] + d[2] * object_raw[6 + j];
        };
        float extent = 0.0f;
        bool cached = false;
        if (object_normals)
        {
            extent = CarReflExtent( m_BatchVertices.data(), count );
            // Built far away (few pixels, rounded screen positions) and now drawn much larger: build anew.
            cached = weld.m_ObjNormal.size() == count && weld.m_ObjCrease == m_ConfigCarReflCreaseCos && weld.m_ObjSeam == seam_fix &&
                extent <= weld.m_ObjExtent * 2.0f + 1.0f;
            const bool usable = cached;
            for (int k = 0; cached && k < weld.m_ObjCheckCount; ++k)
            {
                const std::uint32_t index = weld.m_ObjCheckIndex[static_cast<std::size_t>(k)];
                if (!valid( m_BatchVertices[index] ))
                {
                    cached = false;
                    break;
                }
                double p[3];
                raw_object( index, p );
                const auto & kept = weld.m_ObjCheck[static_cast<std::size_t>(k)];
                for (int j = 0; j < 3; ++j)
                    cached = cached && std::abs( p[j] - kept[static_cast<std::size_t>(j)] ) < 0.005;
            }
            if (weld.m_ObjRepaints != repaints)
            {
                if (m_CarReflDentFlip != m_FlipCount)
                {
                    m_CarReflDentFlip = m_FlipCount;
                    m_CarReflDentCorners = 0;
                }
                cached = usable && m_CarReflDentCorners >= CAR_REFL_DENT_CORNERS;
                if (cached)
                    ++m_CarReflDentLater;
                else if (usable)
                    m_CarReflDentCorners += count;
            }
        }

        // Nothing more to work out: CarReflVertices takes the corners and the kept normals into view space in one go.
        if (cached)
        {
            ++m_CarReflObjCached;
            part.kept_normal = weld.m_ObjNormal.data();
            return;
        }

        m_CarReflView.resize( count );
        for (std::size_t i = 0; i < count; ++i)
            m_CarReflView[i] = CarReflViewOf( m_BatchVertices[i], viewport, view_of_clip );

        // Orientation of the faces (9.15e, C10). Before: each face turned towards the camera, so the back faces the GPU culls
        // counted as front faces and bent the corners on the outline towards the camera (and jumped when a face turned).
        // Now one sign for the whole batch: the faces the GPU draws (screen winding against CULLMODE) face the camera, the
        // index order then gives every other face the same way round. A sign wrong as a whole does no harm (the shader turns
        // the normal to the camera per pixel); what counts is that all faces of a point agree.
        int orient = 0; // 0 = each face to the camera (as before), +1 / -1 = fixed sign for the batch
        if (object_normals)
        {
            const std::uint32_t cull_mode = render[rs::CULLMODE] & 3;
            std::int64_t vote = 0;
            std::uint64_t visible = 0;
            double centre[3] = {};
            std::size_t centre_count = 0;
            for (std::size_t i = 0; i < count; ++i)
                if (valid( m_BatchVertices[i] ))
                {
                    for (int j = 0; j < 3; ++j)
                        centre[j] += m_CarReflView[i][static_cast<std::size_t>(j)];
                    ++centre_count;
                }
            for (double & x : centre)
                x /= static_cast<double>(std::max<std::size_t>( centre_count, 1 ));
            double outward = 0.0;
            for (std::size_t i = 0; i + 2 < m_BatchIndices.size(); i += 3)
            {
                const std::uint16_t ia = m_BatchIndices[i], ib = m_BatchIndices[i + 1], ic = m_BatchIndices[i + 2];
                if (ia >= count || ib >= count || ic >= count || !valid( m_BatchVertices[ia] ) || !valid( m_BatchVertices[ib] ) ||
                    !valid( m_BatchVertices[ic] ))
                    continue;
                const auto & a = m_CarReflView[ia];
                const auto & b = m_CarReflView[ib];
                const auto & c = m_CarReflView[ic];
                const double u[3] = { b[0] - a[0], b[1] - a[1], b[2] - a[2] };
                const double v[3] = { c[0] - a[0], c[1] - a[1], c[2] - a[2] };
                const double cross[3] = { u[1] * v[2] - u[2] * v[1], u[2] * v[0] - u[0] * v[2], u[0] * v[1] - u[1] * v[0] };
                const double facing = cross[0] * a[0] + cross[1] * a[1] + cross[2] * a[2];
                // Centre of the part as a fallback without culling: faces point away from it.
                const double mid[3] = { (a[0] + b[0] + c[0]) / 3.0 - centre[0], (a[1] + b[1] + c[1]) / 3.0 - centre[1],
                                        (a[2] + b[2] + c[2]) / 3.0 - centre[2] };
                outward += cross[0] * mid[0] + cross[1] * mid[1] + cross[2] * mid[2];
                if (cull_mode != 2 && cull_mode != 3)
                    continue;
                const TlVertex & pa = m_BatchVertices[ia];
                const TlVertex & pb = m_BatchVertices[ib];
                const TlVertex & pc = m_BatchVertices[ic];
                // Screen y points down: area > 0 is clockwise on screen. CULL_CW (2) drops those, CULL_CCW (3) the others.
                const double area = (static_cast<double>(pb.m_X) - pa.m_X) * (static_cast<double>(pc.m_Y) - pa.m_Y) -
                    (static_cast<double>(pc.m_X) - pa.m_X) * (static_cast<double>(pb.m_Y) - pa.m_Y);
                if (std::abs( area ) < 1e-6 || facing == 0.0)
                    continue;
                if ((cull_mode == 2 ? area < 0.0 : area > 0.0))
                {
                    ++visible;
                    vote += facing < 0.0 ? 1 : -1;
                }
            }
            if (visible > 0)
            {
                const std::uint64_t against = (visible - static_cast<std::uint64_t>(vote < 0 ? -vote : vote)) / 2;
                m_CarReflOrientVisible += visible;
                m_CarReflOrientAgainst += against;
                // Mixed winding (more than a tenth against the rest): turned per face as before, and not kept.
                if (against * 10 > visible)
                    ++m_CarReflOrientMixed;
                else
                {
                    orient = vote >= 0 ? 1 : -1;
                    ++m_CarReflOrientCull;
                }
            }
            else
            {
                orient = outward >= 0.0 ? 1 : -1;
                ++m_CarReflOrientCentre;
            }
        }

        const auto face_of = [&]( std::size_t i, double cross[3] ) -> bool
        {
            const std::uint16_t ia = m_BatchIndices[i], ib = m_BatchIndices[i + 1], ic = m_BatchIndices[i + 2];
            if (ia >= count || ib >= count || ic >= count || !valid( m_BatchVertices[ia] ) || !valid( m_BatchVertices[ib] ) ||
                !valid( m_BatchVertices[ic] ))
                return false;
            const auto & a = m_CarReflView[ia];
            const auto & b = m_CarReflView[ib];
            const auto & c = m_CarReflView[ic];
            const double u[3] = { b[0] - a[0], b[1] - a[1], b[2] - a[2] };
            const double v[3] = { c[0] - a[0], c[1] - a[1], c[2] - a[2] };
            cross[0] = u[1] * v[2] - u[2] * v[1];
            cross[1] = u[2] * v[0] - u[0] * v[2];
            cross[2] = u[0] * v[1] - u[1] * v[0];
            const bool turn = orient == 0 ? cross[0] * a[0] + cross[1] * a[1] + cross[2] * a[2] > 0.0 : orient < 0;
            if (turn)
                for (int j = 0; j < 3; ++j)
                    cross[j] = -cross[j];
            return true;
        };

        // Area weighted face normals, summed per point.
        m_CarReflNormal.assign( static_cast<std::size_t>(groups) + 1, { 0.0, 0.0, 0.0 } );
        for (std::size_t i = 0; i + 2 < m_BatchIndices.size(); i += 3)
        {
            double cross[3];
            if (!face_of( i, cross ))
                continue;
            for (int k = 0; k < 3; ++k)
            {
                auto & sum = m_CarReflNormal[group_of[m_BatchIndices[i + k]]];
                for (int j = 0; j < 3; ++j)
                    sum[static_cast<std::size_t>(j)] += cross[j];
            }
        }

        // '[CarReflections] CreaseAngle' (9.15b): a corner takes only the faces at its point that lie within the angle of its own
        // faces (those using this very corner), so creases and sharp edges stay sharp instead of being rounded over.
        const bool crease = m_ConfigCarReflCreaseCos >= -1.0f;
        static thread_local std::vector<std::array<double, 3>> crease_own;
        static thread_local std::vector<std::array<double, 3>> crease_sum;
        static thread_local std::vector<std::uint32_t> group_start;
        static thread_local std::vector<std::uint32_t> group_list;
        if (crease)
        {
            crease_own.assign( count, { 0.0, 0.0, 0.0 } );
            for (std::size_t i = 0; i + 2 < m_BatchIndices.size(); i += 3)
            {
                double cross[3];
                if (!face_of( i, cross ))
                    continue;
                for (int k = 0; k < 3; ++k)
                    for (int j = 0; j < 3; ++j)
                        crease_own[m_BatchIndices[i + k]][static_cast<std::size_t>(j)] += cross[j];
            }
            for (auto & own : crease_own)
            {
                const double length = std::sqrt( own[0] * own[0] + own[1] * own[1] + own[2] * own[2] );
                if (length > 1e-20)
                    for (double & x : own)
                        x /= length;
            }
            // The corners of each point, as a list per group.
            group_start.assign( static_cast<std::size_t>(groups) + 2, 0 );
            for (std::size_t i = 0; i < count; ++i)
                ++group_start[group_of[i] + 1];
            for (std::size_t g = 1; g < group_start.size(); ++g)
                group_start[g] += group_start[g - 1];
            group_list.resize( count );
            {
                static thread_local std::vector<std::uint32_t> cursor;
                cursor.assign( group_start.begin(), group_start.end() - 1 );
                for (std::size_t i = 0; i < count; ++i)
                    group_list[cursor[group_of[i]]++] = static_cast<std::uint32_t>(i);
            }
            crease_sum.assign( count, { 0.0, 0.0, 0.0 } );
            const double limit = m_ConfigCarReflCreaseCos;
            for (std::size_t i = 0; i + 2 < m_BatchIndices.size(); i += 3)
            {
                double cross[3];
                if (!face_of( i, cross ))
                    continue;
                const double length = std::sqrt( cross[0] * cross[0] + cross[1] * cross[1] + cross[2] * cross[2] );
                if (length <= 1e-20)
                    continue;
                for (int k = 0; k < 3; ++k)
                {
                    const std::uint32_t group = group_of[m_BatchIndices[i + k]];
                    for (std::uint32_t at = group_start[group]; at < group_start[group + 1]; ++at)
                    {
                        const std::uint32_t corner = group_list[at];
                        const auto & own = crease_own[corner];
                        if ((cross[0] * own[0] + cross[1] * own[1] + cross[2] * own[2]) / length >= limit)
                            for (int j = 0; j < 3; ++j)
                                crease_sum[corner][static_cast<std::size_t>(j)] += cross[j];
                    }
                }
            }
        }

        // Normal of every corner in view space (zero = no face at this corner): summed above, then kept in the space of the
        // part (9.15e).
        static thread_local std::vector<std::array<double, 3>> corner_normal;
        corner_normal.resize( count );
        const auto to_view = [&]( const std::array<float, 3> & n, std::array<double, 3> & out )
        {
            for (int k = 0; k < 3; ++k)
                out[static_cast<std::size_t>(k)] = n[0] * object_raw[k * 3] + n[1] * object_raw[k * 3 + 1] + n[2] * object_raw[k * 3 + 2];
            const double length = std::sqrt( out[0] * out[0] + out[1] * out[1] + out[2] * out[2] );
            for (double & x : out)
                x = length > 1e-20 ? x / length : 0.0;
        };
        for (std::size_t i = 0; i < count; ++i)
        {
            const auto & crease_corner = crease ? crease_sum[i] : m_CarReflNormal[group_of[i]];
            const bool crease_found = crease && (crease_corner[0] != 0.0 || crease_corner[1] != 0.0 || crease_corner[2] != 0.0);
            const auto & sum = crease_found ? crease_corner : m_CarReflNormal[group_of[i]];
            const double length = std::sqrt( sum[0] * sum[0] + sum[1] * sum[1] + sum[2] * sum[2] );
            for (int j = 0; j < 3; ++j)
                corner_normal[i][static_cast<std::size_t>(j)] = length > 1e-20 ? sum[static_cast<std::size_t>(j)] / length : 0.0;
        }
        // Keep them: n_object = n_view x R^T (normals go with R^-T). With a fixed orientation only, the old way per face
        // depends on the camera.
        if (object_normals && orient != 0)
        {
            weld.m_ObjNormal.resize( count );
            for (std::size_t i = 0; i < count; ++i)
            {
                const auto & n = corner_normal[i];
                double o[3];
                for (int j = 0; j < 3; ++j)
                    o[j] = n[0] * object_rows[j * 3] + n[1] * object_rows[j * 3 + 1] + n[2] * object_rows[j * 3 + 2];
                double length = std::sqrt( o[0] * o[0] + o[1] * o[1] + o[2] * o[2] );
                // SeamFix (C12): the body halves are drawn apart, mirrored about x = 0 of the part, and never welded there.
                // A corner on that plane gets the normal of the two halves together: no part across.
                if (seam_fix != 0 && length > 1e-20 && valid( m_BatchVertices[i] ))
                {
                    double p[3];
                    raw_object( i, p );
                    if (std::abs( p[0] ) < 0.002 && std::abs( o[0] ) < 0.7 * length)
                    {
                        o[0] = 0.0;
                        length = std::sqrt( o[1] * o[1] + o[2] * o[2] );
                        ++m_CarReflSeamCorners;
                    }
                }
                auto & kept = weld.m_ObjNormal[i];
                for (int j = 0; j < 3; ++j)
                    kept[static_cast<std::size_t>(j)] = length > 1e-20 ? static_cast<float>(o[j] / length) : 0.0f;
                if (seam_fix != 0)
                    to_view( kept, corner_normal[i] );
            }
            // Corners to check the shape by, spread over the part.
            weld.m_ObjCheckCount = 0;
            for (std::size_t k = 0; k < 8 && count > 0; ++k)
            {
                for (std::size_t i = k * count / 8; i < (k + 1) * count / 8; ++i)
                    if (valid( m_BatchVertices[i] ))
                    {
                        double p[3];
                        raw_object( i, p );
                        const std::size_t at = static_cast<std::size_t>(weld.m_ObjCheckCount++);
                        weld.m_ObjCheckIndex[at] = static_cast<std::uint32_t>(i);
                        weld.m_ObjCheck[at] = { static_cast<float>(p[0]), static_cast<float>(p[1]), static_cast<float>(p[2]) };
                        break;
                    }
            }
            weld.m_ObjRepaints = repaints;
            weld.m_ObjCrease = m_ConfigCarReflCreaseCos;
            weld.m_ObjSeam = seam_fix;
            weld.m_ObjExtent = extent;
            ++m_CarReflObjBuilt;
        }

        part.corner_normal = &corner_normal;
    }

    // Called by step 7, writes into the list of the draw: position, normal, texture coordinates and weather position of the
    // vertices of the reflection pass.
    void Driver::CarReflVertices( const CarReflPart & part, CarReflVertex * out_vertices )
    {
        if (part.kept_normal != nullptr)
        {
            CarReflSpace space;
            space.m_Viewport = m_CarReflViewport.data();
            space.m_ViewOfClip = m_CarReflViewOfClip.data();
            space.m_Origin = part.model_view + 12;
            space.m_ObjectOfView = part.object_of_view;
            space.m_ObjectRaw = part.object_raw;
            space.m_Blended = part.blended;
            CarReflBuildVertices( m_BatchVertices.data(), part.kept_normal, part.count, space, out_vertices );
            return;
        }

        const bool blended = part.blended;
        const std::size_t count = part.count;
        const float (&model_view)[16] = part.model_view;
        const double (&object_of_view)[9] = part.object_of_view;
        const bool object_valid = part.object_valid;
        const std::vector<std::array<double, 3>> & corner_normal = *part.corner_normal;

        for (std::size_t i = 0; i < count; ++i)
        {
            const TlVertex & v = m_BatchVertices[i];
            CarReflVertex & out = out_vertices[i];
            out.m_Position[0] = v.m_X;
            out.m_Position[1] = v.m_Y;
            out.m_Position[2] = v.m_Z;
            out.m_Position[3] = v.m_Rhw;
            const auto & view = m_CarReflView[i];
            const auto & normal = corner_normal[i];
            const bool has_normal = normal[0] != 0.0 || normal[1] != 0.0 || normal[2] != 0.0;
            const double view_length = std::sqrt( view[0] * view[0] + view[1] * view[1] + view[2] * view[2] );
            for (int j = 0; j < 3; ++j)
            {
                out.m_View[j] = static_cast<float>(view[static_cast<std::size_t>(j)]);
                // Without a face: facing the camera.
                out.m_Normal[j] = static_cast<float>(has_normal ? normal[static_cast<std::size_t>(j)]
                    : (view_length > 0.0 ? -view[static_cast<std::size_t>(j)] / view_length : 0.0));
            }
            out.m_Uv[0] = v.m_U0;
            out.m_Uv[1] = v.m_V0;
            out.m_Uv[2] = blended ? static_cast<float>(v.m_Diffuse >> 24) / 255.0f : 1.0f;
            // object = (view - t) x R^-1; without a matrix the view position (drops then move with the camera)
            const double d[3] = { view[0] - model_view[12], view[1] - model_view[13], view[2] - model_view[14] };
            for (int j = 0; j < 3; ++j)
                out.m_Object[j] = static_cast<float>(object_valid
                    ? d[0] * object_of_view[j] + d[1] * object_of_view[3 + j] + d[2] * object_of_view[6 + j]
                    : view[static_cast<std::size_t>(j)]);
        }
    }

    // Step 7: shader settings of the part, then it joins the pending draw of the same state (drawn by
    // CarReflDrawPending at the end of R3DCarLOD::Draw).
    void Driver::CarReflQueue( CarReflPart & part )
    {
        const auto & render = m_D3D.m_Render;
        const std::uint32_t mask = part.mask;
        const Texture * texture = part.texture;
        const std::uint32_t hash = part.hash;
        const bool blended = part.blended;
        CarReflStats & stats = *part.stats;
        const bool glass_part = part.glass_part;
        const bool glass_page = part.glass_page;
        const std::size_t count = part.count;
        const bool matte_paint = part.matte_paint;
        const bool solid_split = part.solid_split;
        const double (&up)[3] = part.up;
        const double (&front)[3] = part.front;
        const double (&snow_up)[3] = part.snow_up;
        const float up_sign = part.up_sign;
        const int car_flow = part.car_flow;

        // Paint of a matte part: its triangles instead of those of the batch.
        const std::vector<std::uint16_t> & indices = matte_paint || solid_split ? m_CarReflIndices : m_BatchIndices;

        // Collected with the draws of the same state and drawn at the end of R3DCarLOD::Draw (CarReflDrawPending).
        ID3D11ShaderResourceView * const view = texture != nullptr ? texture->m_View.Get() : nullptr;
        ID3D11SamplerState * const sampler = GetSampler( 0 );
        const std::uint32_t cull = render[rs::CULLMODE] & 3;
        const std::uint32_t fog = render[rs::FOGCOLOR] | 0xFF000000u;
        const float alpha_ref = render[rs::ALPHATESTENABLE] != 0 && texture != nullptr && texture->m_Translucent
            ? static_cast<float>(render[rs::ALPHAREF] & 0xFF) / 255.0f : -1.0f;
        // Blended draws: below this alpha the pixel is glass, reflected only with '[CarReflections] Glass'.
        // B34: -2 marks a glass part, reflected as a whole with the glass settings (CarReflDrawPending).
        const float glass_ref = glass_part ? -2.0f : glass_page ? CAR_REFL_GLASS_PAGE : (blended && texture != nullptr ? 0.95f : -1.0f);
        // Paket B2 (15.3r point 6): the glass parts of the cockpit pass (0x10) carry the beads seen from inside.
        const bool inside_glass = m_ConfigCarDropCockpit != 0 && glass_part && (mask & 0xFF) == 0x10;
        // Paket B2b: in the cockpit pass only the glass parts carry weather. Since A2 (B42 paint mask) the tinted interior
        // (seats 45, dashboard 26, door trim 44 on the interior page) reflects as paint, the B34 rule 'interior page stays
        // matte' no longer holds there, and the drop branch ran on it (log 2026-12-16, 15.3s).
        // Paket B2c (log 2026-12-17): in the driver's view the steering wheel (46) comes in its own pass 0x40 right after
        // the cockpit pass, as paint by the B42 mask, and the driver, arms and hands (9, 43, 56) in pass 0x80. So: no
        // weather on anything but glass in the passes 0x10, 0x40 and 0x80, and never on the parts of the interior and its
        // people, in any pass (driver 9, interior 24, headliner 25, dashboard 26, instruments 28-30, arms 43, door trim 44,
        // seats 45, wheel 46, sun visors 49, hands 56, passenger 59).
        const int dry_pass = static_cast<int>(mask & 0xFF);
        const int dry_part = m_CarPart >= 0 ? m_CarPart >> 8 : -1;
        const bool interior_part = IsInteriorPart( dry_part );
        const bool cockpit_dry = !glass_part && (dry_pass == 0x10 || dry_pass == 0x40 || dry_pass == 0x80 || interior_part);
        if (inside_glass && m_CarDropCockpitLogged < 8 && m_CarReflGlassLogged.insert( 0x40000000 | m_CarPart ).second)
        {
            ++m_CarDropCockpitLogged;
            // To tell at the next test why only the rim of the windscreen showed beads (◐ alpha test of the game).
            Log( "Car drops cockpit (B2): pass %02X glass part %d/%d texture %08X %dx%d, blend %u, alpha test %u ref %u (%s), "
                "z write %u, cull %u, %zu triangles", mask, m_CarPart >> 8, m_CarPart & 0xFF, hash,
                texture != nullptr ? texture->m_Width : 0, texture != nullptr ? texture->m_Height : 0, blended ? 1u : 0u,
                render[rs::ALPHATESTENABLE] != 0 ? 1u : 0u, render[rs::ALPHAREF] & 0xFF,
                texture != nullptr && texture->m_Translucent ? "translucent texture" : "opaque texture",
                render[rs::ZWRITEENABLE] != 0 ? 1u : 0u, render[rs::CULLMODE], indices.size() / 3 );
        }
        const bool glass_outside = (glass_part || glass_page) && (mask & 0x50) == 0x50;
        if (glass_outside)
            m_CarReflGlassQueued = true;
        const UINT sample_mask = PartSampleMask();
        const float up_f[3] = { static_cast<float>(up[0]), static_cast<float>(up[1]), static_cast<float>(up[2]) };
        const float front_f[3] = { static_cast<float>(front[0]), static_cast<float>(front[1]), static_cast<float>(front[2]) };
        const float snow_up_f[3] = { static_cast<float>(snow_up[0]), static_cast<float>(snow_up[1]), static_cast<float>(snow_up[2]) };
        m_CarReflOutcome = glass_part ? "reflected as glass" : "reflected";
        m_CarReflGlassRefLast = glass_ref;
        CarReflPending * pending = nullptr;
        for (std::size_t k = 0; k < m_CarReflPendingCount && pending == nullptr; ++k)
        {
            CarReflPending & p = m_CarReflPending[k];
            if (p.m_View == view && p.m_Sampler == sampler && p.m_Cull == cull && p.m_Fog == fog && p.m_AlphaRef == alpha_ref &&
                p.m_GlassRef == glass_ref && std::memcmp( p.m_Up, up_f, sizeof( up_f ) ) == 0 && p.m_CarFlow == car_flow &&
                std::memcmp( p.m_Front, front_f, sizeof( front_f ) ) == 0 && p.m_UpSign == up_sign && p.m_Inside == inside_glass &&
                p.m_CockpitDry == cockpit_dry && p.m_SampleMask == sample_mask && p.m_GlassOutside == glass_outside &&
                std::memcmp( p.m_SnowUp, snow_up_f, sizeof( snow_up_f ) ) == 0)
                pending = &p;
        }
        if (pending == nullptr)
        {
            if (m_CarReflPendingCount == m_CarReflPending.size())
                m_CarReflPending.emplace_back();
            pending = &m_CarReflPending[m_CarReflPendingCount++];
            pending->m_View = view;
            pending->m_Sampler = sampler;
            pending->m_Cull = cull;
            pending->m_Fog = fog;
            pending->m_AlphaRef = alpha_ref;
            pending->m_GlassRef = glass_ref;
            std::memcpy( pending->m_Up, up_f, sizeof( up_f ) );
            std::memcpy( pending->m_Front, front_f, sizeof( front_f ) );
            std::memcpy( pending->m_SnowUp, snow_up_f, sizeof( snow_up_f ) );
            pending->m_UpSign = up_sign;
            pending->m_CarFlow = car_flow;
            pending->m_Inside = inside_glass;
            pending->m_GlassOutside = glass_outside;
            pending->m_CockpitDry = cockpit_dry;
            pending->m_SampleMask = sample_mask;
            pending->m_Vertices.clear();
            pending->m_Indices.clear();
        }
        // 16 bit indices: at most 65536 corners per draw, which the ring holds too.
        if (pending->m_Vertices.size() + count > CAR_REFL_VERTICES || pending->m_Indices.size() + indices.size() > CAR_REFL_INDICES)
        {
            CarReflDraw( *pending );
            pending->m_Vertices.clear();
            pending->m_Indices.clear();
        }
        const std::uint16_t base = static_cast<std::uint16_t>(pending->m_Vertices.size());
        CarReflVertex * const vertices = pending->m_Vertices.Append( count );
        CarReflVertices( part, vertices );
        std::uint16_t * const to = pending->m_Indices.Append( indices.size() );
        const std::uint16_t * const from = indices.data();
        for (std::size_t i = 0, end = indices.size(); i < end; ++i)
            to[i] = static_cast<std::uint16_t>(from[i] + base);
        ++m_CarReflPendingParts;

        // B36: at the probe, what the shader gets: normal, up of the car, the reflected direction, how much of it points up
        // and where it looks the frame up (|p| > 1 = above/beside the frame, the sky colour there).
        if (m_ProbeOn && m_ProbeX >= 0.0f && m_ProbeHits.size() > m_ProbeFirst)
        {
            for (std::size_t i = 0; i + 2 < indices.size(); i += 3)
            {
                const std::uint16_t ia = indices[i], ib = indices[i + 1], ic = indices[i + 2];
                if (ia >= count || ib >= count || ic >= count)
                    continue;
                const CarReflVertex & a = vertices[ia];
                const CarReflVertex & b = vertices[ib];
                const CarReflVertex & c = vertices[ic];
                const float d = (b.m_Position[1] - c.m_Position[1]) * (a.m_Position[0] - c.m_Position[0]) +
                    (c.m_Position[0] - b.m_Position[0]) * (a.m_Position[1] - c.m_Position[1]);
                if (std::fabs( d ) < 1e-6f)
                    continue;
                const float l1 = ((b.m_Position[1] - c.m_Position[1]) * (m_ProbeX - c.m_Position[0]) +
                    (c.m_Position[0] - b.m_Position[0]) * (m_ProbeY - c.m_Position[1])) / d;
                const float l2 = ((c.m_Position[1] - a.m_Position[1]) * (m_ProbeX - c.m_Position[0]) +
                    (a.m_Position[0] - c.m_Position[0]) * (m_ProbeY - c.m_Position[1])) / d;
                const float l3 = 1.0f - l1 - l2;
                if (l1 < 0.0f || l2 < 0.0f || l3 < 0.0f)
                    continue;
                double n[3], v[3];
                for (int j = 0; j < 3; ++j)
                {
                    n[j] = l1 * a.m_Normal[j] + l2 * b.m_Normal[j] + l3 * c.m_Normal[j];
                    v[j] = l1 * a.m_View[j] + l2 * b.m_View[j] + l3 * c.m_View[j];
                }
                const auto unit = []( double * x )
                {
                    const double l = std::sqrt( x[0] * x[0] + x[1] * x[1] + x[2] * x[2] );
                    if (l > 1e-12)
                        for (int j = 0; j < 3; ++j)
                            x[j] /= l;
                };
                unit( n );
                unit( v );
                if (n[0] * v[0] + n[1] * v[1] + n[2] * v[2] > 0.0)
                    for (double & x : n)
                        x = -x;
                const double nv = n[0] * v[0] + n[1] * v[1] + n[2] * v[2];
                double r[3];
                for (int j = 0; j < 3; ++j)
                    r[j] = v[j] - 2.0 * nv * n[j];
                const double upward = r[0] * up_f[0] + r[1] * up_f[1] + r[2] * up_f[2];
                const double normal_up = n[0] * up_f[0] + n[1] * up_f[1] + n[2] * up_f[2];
                const float * m = m_CarReflClipOfView.data();
                double cl[3];
                for (int j = 0; j < 3; ++j)
                    cl[j] = r[0] * m[j] + r[1] * m[4 + j] + r[2] * m[8 + j];
                const float * vp = m_CarReflViewport.data();
                double px = 99.0, py = 99.0;
                if (std::fabs( cl[2] ) > 1e-9)
                {
                    px = (cl[0] / cl[2] * vp[0] + vp[2]) / std::max( vp[2], 1.0f ) - 1.0;
                    py = (cl[1] / cl[2] * vp[1] + vp[3]) / std::max( vp[3], 1.0f ) - 1.0;
                }
                std::snprintf( m_ProbeHits[m_ProbeFirst].m_CarDetail, sizeof( m_ProbeHits[m_ProbeFirst].m_CarDetail ),
                    "normal %+.2f %+.2f %+.2f, up %+.2f %+.2f %+.2f (normal.up %+.2f), facing %.2f, reflected %+.2f %+.2f %+.2f "
                    "(upward %+.2f, behind camera %d), frame lookup %+.2f %+.2f", n[0], n[1], n[2], up_f[0], up_f[1], up_f[2],
                    normal_up, -nv, r[0], r[1], r[2], upward, cl[2] <= 0.0 ? 1 : 0, px, py );
                break;
            }
        }

        ++stats.m_Drawn;
        stats.m_Triangles += indices.size() / 3;
    }

    void Driver::CarReflDrawPending()
    {
        FrameLog::Scope frame_section( m_FrameLog, kFrameCarRefl );
        if (m_CarReflPendingCount == 0)
            return;
        for (std::size_t k = 0; k < m_CarReflPendingCount; ++k)
        {
            CarReflPending & pending = m_CarReflPending[k];
            CarReflDraw( pending );
            pending.m_Vertices.clear();
            pending.m_Indices.clear();
            pending.m_View = nullptr;
        }
        m_CarReflPendingCount = 0;

        // The game's ring back in place (ApplyPipeline binds it for every draw as well).
        ID3D11ShaderResourceView * none[4] = {};
        m_Context->PSSetShaderResources( 0, 4, none );
        m_Context->IASetInputLayout( m_SceneLayout.Get() );
        UINT stride = sizeof( TlVertex );
        UINT offset = 0;
        ID3D11Buffer * vertex_buffer = m_VertexBuffer.Get();
        m_Context->IASetVertexBuffers( 0, 1, &vertex_buffer, &stride, &offset );
        m_Context->IASetIndexBuffer( m_IndexBuffer.Get(), DXGI_FORMAT_R16_UINT, 0 );
        InvalidatePipeline();
    }

    // '[CarReflections] Sky' (9.15a): the sky image of the water reflection is drawn at the end of the main view, after the
    // cars; the cars take the one of the previous frame (the sky barely moves in a frame). Main view only: the rear view
    // mirror looks the other way. Without water on screen there is no sky image, the fog colour stays.
    bool Driver::CarSkyImageUsable() const
    {
        return m_ConfigCarReflSky != 0 && m_ReflSkyView && m_ReflViewIsMain && m_SkyImageFlip != 0xFFFFFFFFu &&
            m_FlipCount - m_SkyImageFlip <= 2;
    }

    // B36: the sky image exists only while water is on screen. With it the paint shows sky and bright highlights
    // ('HighlightBoost'), without it the plain fog colour: the red 996 turned matt from one frame to the next when a little
    // water at the edge of the screen went out of view. The last image stays for 'SkyHold' seconds, then it fades out over
    // 0.75 s (and in again the same way).
    float Driver::CarSkyImageBlend()
    {
        if (m_ConfigCarReflSky == 0 || !m_ReflSkyView || !m_ReflViewIsMain || m_SkyImageFlip == 0xFFFFFFFFu)
            return 0.0f;
        if (m_CarSkyBlendFlip != m_FlipCount)
        {
            const double now = std::chrono::duration<double>( std::chrono::steady_clock::now().time_since_epoch() ).count();
            const double dt = m_CarSkyBlendFlip == 0xFFFFFFFFu ? 0.0 : std::clamp( now - m_CarSkyBlendTime, 0.0, 0.25 );
            m_CarSkyBlendFlip = m_FlipCount;
            m_CarSkyBlendTime = now;
            const bool fresh = CarSkyImageUsable();
            if (fresh)
                m_CarSkyLastFresh = now;
            if (m_ConfigCarReflSkyHold == 0.0f)
                m_CarSkyBlend = fresh ? 1.0f : 0.0f;
            else
            {
                const float target = fresh || m_ConfigCarReflSkyHold < 0.0f || now - m_CarSkyLastFresh <= m_ConfigCarReflSkyHold ? 1.0f : 0.0f;
                const float step = static_cast<float>(dt / 0.75);
                m_CarSkyBlend = target > m_CarSkyBlend ? std::min( target, m_CarSkyBlend + step ) : std::max( target, m_CarSkyBlend - step );
            }
            if ((fresh ? 1 : 0) != m_CarSkyFreshLogged && m_CarSkyLogLines < 200)
            {
                ++m_CarSkyLogLines;
                m_CarSkyFreshLogged = fresh ? 1 : 0;
                Log( "Car reflections: sky image %s (flip %u, share %.2f, B36)", fresh ? "back" : "gone, held", m_FlipCount, m_CarSkyBlend );
            }
        }
        return m_CarSkyBlend;
    }

    // B36: the car reflection looked the sky up at the top row of the sky image of this camera; a small change of the camera
    // moved that row through the whole height of the sky texture. The game keeps the horizon band as a ring of 16 segments
    // (SkyHorizon, last level of Sky_Current): it is drawn once into a panorama and looked up by the direction in the world.
    void Driver::CarSkyNoteBatch()
    {
        // The water takes the panorama too ('[Water] ReflectionAnyAngle').
        const bool cars = m_ConfigCarRefl > 0 && m_ConfigCarReflSky != 0 && m_ConfigCarReflSkyPanorama != 0;
        if (!(cars || (m_ConfigReflections != 0 && WaterAnyAngle())) || !BatchIsSky())
            return;

        // The flat plane behind the band, the colour of the sky above it.
        if (m_Bound[0] == nullptr)
        {
            if (m_D3D.m_Render[rs::ALPHABLENDENABLE] == 0)
            {
                m_CarSkyFlatColour = m_BatchVertices.front().m_Diffuse | 0xFF000000u;
                m_CarSkyFlatFlip = m_FlipCount;
            }
            return;
        }

        std::uintptr_t sky = 0;
        std::int32_t levels = 0;
        std::uintptr_t horizon = 0;
        if (!SafeCopy( reinterpret_cast<const void *>(0x00627E48), &sky, 4 ) || sky == 0 ||
            !SafeCopy( reinterpret_cast<const void *>(sky + 0x28), &levels, 4 ) || levels < 1 || levels > 10 ||
            !SafeCopy( reinterpret_cast<const void *>(sky + static_cast<std::uintptr_t>(levels - 1) * 4), &horizon, 4 ) || horizon == 0)
            return;

        if (horizon != m_CarSkyHorizon)
        {
            std::uint32_t vtable = 0;
            std::int32_t count = 0;
            unsigned char ready = 0;
            std::uint32_t positions = 0, uvs = 0, colours = 0;
            if (!SafeCopy( reinterpret_cast<const void *>(horizon), &vtable, 4 ) || vtable != 0x005B3E54u ||
                !SafeCopy( reinterpret_cast<const void *>(horizon + 0x28), &count, 4 ) || count != 0x80 ||
                !SafeCopy( reinterpret_cast<const void *>(horizon + 0x54), &ready, 1 ) || ready == 0 ||
                !SafeCopy( reinterpret_cast<const void *>(horizon + 0x2C), &positions, 4 ) || positions == 0 ||
                !SafeCopy( reinterpret_cast<const void *>(horizon + 0x34), &uvs, 4 ) || uvs == 0 ||
                !SafeCopy( reinterpret_cast<const void *>(horizon + 0x3C), &colours, 4 ) || colours == 0 ||
                !SafeCopy( reinterpret_cast<const void *>(static_cast<std::uintptr_t>(positions)), m_CarSkyBandPositions.data(), sizeof( m_CarSkyBandPositions ) ) ||
                !SafeCopy( reinterpret_cast<const void *>(static_cast<std::uintptr_t>(uvs)), m_CarSkyBandUv.data(), sizeof( m_CarSkyBandUv ) ) ||
                !SafeCopy( reinterpret_cast<const void *>(static_cast<std::uintptr_t>(colours)), m_CarSkyBandColours.data(), sizeof( m_CarSkyBandColours ) ))
                return;
            // A new sky. The flat plane comes before the band: its colour of this frame is the new one, an older one is not.
            if (m_CarSkyFlatFlip != m_FlipCount)
                m_CarSkyFlatFlip = ~0ull;
            m_CarSkyHorizon = horizon;
            m_CarSkyBandView.Reset();
            m_CarSkyBandHash = 0;
            m_CarSkyPanoValid = false;
        }
        if (m_CarSkyBandView)
            return;

        // The texture of the band: the draw whose corners carry the texture coordinates of the ring.
        std::size_t matches = 0;
        for (const TlVertex & vertex : m_BatchVertices)
            for (const auto & uv : m_CarSkyBandUv)
                if (std::abs( vertex.m_U0 - uv[0] ) < 1e-3f && std::abs( vertex.m_V0 - uv[1] ) < 1e-3f)
                {
                    ++matches;
                    break;
                }
        if (matches >= 4 && matches * 2 >= m_BatchVertices.size() && m_Bound[0]->m_View)
        {
            m_CarSkyBandView = m_Bound[0]->m_View;
            m_CarSkyBandHash = static_cast<std::uint32_t>(m_Bound[0]->m_Hash);
        }
    }

    bool Driver::CarSkyPanoramaUsable() const
    {
        return m_ConfigCarReflSky != 0 && m_ConfigCarReflSkyPanorama != 0 && m_CarSkyPanoValid && m_CarSkyRowsValid && m_CarSkyPanoView &&
            *reinterpret_cast<const std::int32_t *>(0x0065B928) == 0;
    }

    void Driver::CarSkyBuildPanorama()
    {
        FrameLog::Scope frame_section( m_FrameLog, kFrameCarRefl );
        if (*reinterpret_cast<const std::int32_t *>(0x0065B928) != 0 || !m_CarSkyBandView || !m_CarSkyPanoVs || !m_CarSkyPanoPs || !m_CarSkyPanoLayout)
            return;

        // Above the band: the flat colour of the sky, without one the clear colour of the game. The flat plane is not drawn in
        // every view (the game culls it), so its colour is kept: falling back for a frame made the whole sky jump.
        const std::uint32_t zenith = (m_CarSkyFlatFlip != ~0ull ? m_CarSkyFlatColour : m_BackgroundColor) | 0xFF000000u;
        if (m_CarSkyPanoValid && m_CarSkyBuiltHorizon == m_CarSkyHorizon && m_CarSkyBuiltHash == m_CarSkyBandHash && m_CarSkyBuiltZenith == zenith)
            return;

        if (!m_CarSkyPano)
        {
            D3D11_TEXTURE2D_DESC desc = {};
            desc.Width = 512;
            desc.Height = 256;
            desc.MipLevels = 0;
            desc.ArraySize = 1;
            desc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
            desc.SampleDesc.Count = 1;
            desc.Usage = D3D11_USAGE_DEFAULT;
            desc.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
            desc.MiscFlags = D3D11_RESOURCE_MISC_GENERATE_MIPS;
            if (FAILED( m_Device->CreateTexture2D( &desc, nullptr, m_CarSkyPano.Put() ) ) ||
                FAILED( m_Device->CreateRenderTargetView( m_CarSkyPano.Get(), nullptr, m_CarSkyPanoRtv.Put() ) ) ||
                FAILED( m_Device->CreateShaderResourceView( m_CarSkyPano.Get(), nullptr, m_CarSkyPanoView.Put() ) ))
            {
                m_CarSkyPano.Reset();
                m_CarSkyPanoRtv.Reset();
                m_CarSkyPanoView.Reset();
                return;
            }
            D3D11_BLEND_DESC blend = {};
            blend.RenderTarget[0].BlendEnable = TRUE;
            blend.RenderTarget[0].SrcBlend = D3D11_BLEND_SRC_ALPHA;
            blend.RenderTarget[0].DestBlend = D3D11_BLEND_INV_SRC_ALPHA;
            blend.RenderTarget[0].BlendOp = D3D11_BLEND_OP_ADD;
            blend.RenderTarget[0].SrcBlendAlpha = D3D11_BLEND_ZERO;
            blend.RenderTarget[0].DestBlendAlpha = D3D11_BLEND_ONE;
            blend.RenderTarget[0].BlendOpAlpha = D3D11_BLEND_OP_ADD;
            blend.RenderTarget[0].RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL;
            m_Device->CreateBlendState( &blend, m_CarSkyPanoBlend.Put() );
            D3D11_DEPTH_STENCIL_DESC depth = {};
            depth.DepthEnable = FALSE;
            depth.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ZERO;
            depth.DepthFunc = D3D11_COMPARISON_ALWAYS;
            m_Device->CreateDepthStencilState( &depth, m_CarSkyPanoDepth.Put() );
            D3D11_RASTERIZER_DESC raster = {};
            raster.FillMode = D3D11_FILL_SOLID;
            raster.CullMode = D3D11_CULL_NONE;
            raster.DepthClipEnable = FALSE;
            m_Device->CreateRasterizerState( &raster, m_CarSkyPanoRaster.Put() );
            D3D11_SAMPLER_DESC sampler = {};
            sampler.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR;
            sampler.AddressU = D3D11_TEXTURE_ADDRESS_WRAP;
            sampler.AddressV = D3D11_TEXTURE_ADDRESS_CLAMP;
            sampler.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
            sampler.MaxLOD = D3D11_FLOAT32_MAX;
            m_Device->CreateSamplerState( &sampler, m_CarSkyPanoSampler.Put() );
        }
        if (!m_CarSkyPanoBlend || !m_CarSkyPanoDepth || !m_CarSkyPanoRaster || !m_CarSkyPanoSampler)
            return;

        struct PanoVertex
        {
            float m_X, m_Y, m_U, m_V;
            std::uint32_t m_Colour;
        };
        std::vector<PanoVertex> vertices;
        vertices.reserve( 16 * 3 * 6 * 2 );
        const auto height = []( float y ) { return 2.0f * (y + 0.35f) / 1.35f - 1.0f; }; // direction height -> clip y
        const auto around = []( const std::array<float, 4> & p )
        {
            return static_cast<float>(std::atan2( static_cast<double>(p[0]), static_cast<double>(p[2]) ) / 6.283185307179586 + 0.5);
        };
        const auto rise = []( const std::array<float, 4> & p )
        {
            const double flat = std::sqrt( static_cast<double>(p[0]) * p[0] + static_cast<double>(p[2]) * p[2] );
            return static_cast<float>(p[1] / std::sqrt( flat * flat + static_cast<double>(p[1]) * p[1] ));
        };
        float band_top = -1.0f, band_bottom = 1.0f;
        for (std::size_t segment = 0; segment < 16; ++segment)
        {
            const std::size_t base = segment * 4;
            const auto & top_a = m_CarSkyBandPositions[base];
            const auto & top_b = m_CarSkyBandPositions[base + 1];
            const auto & low_a = m_CarSkyBandPositions[base + 3];
            float a0 = around( top_a );
            float a1 = around( top_b );
            if (a1 - a0 > 0.5f)
                a1 -= 1.0f;
            else if (a0 - a1 > 0.5f)
                a1 += 1.0f;
            const float y_top = rise( top_a );
            const float y_low = rise( low_a );
            band_top = std::max( band_top, y_top );
            band_bottom = std::min( band_bottom, y_low );
            const auto & uv_ta = m_CarSkyBandUv[base];
            const auto & uv_tb = m_CarSkyBandUv[base + 1];
            const auto & uv_lb = m_CarSkyBandUv[base + 2];
            const auto & uv_la = m_CarSkyBandUv[base + 3];
            const std::uint32_t c_ta = m_CarSkyBandColours[base], c_tb = m_CarSkyBandColours[base + 1];
            const std::uint32_t c_lb = m_CarSkyBandColours[base + 2], c_la = m_CarSkyBandColours[base + 3];
            for (const float shift : { 0.0f, 1.0f, -1.0f })
            {
                const float x0 = 2.0f * (a0 + shift) - 1.0f;
                const float x1 = 2.0f * (a1 + shift) - 1.0f;
                if (std::max( x0, x1 ) <= -1.0f || std::min( x0, x1 ) >= 1.0f)
                    continue;
                const auto quad = [&]( const PanoVertex & a, const PanoVertex & b, const PanoVertex & c, const PanoVertex & d )
                {
                    vertices.push_back( a );
                    vertices.push_back( b );
                    vertices.push_back( c );
                    vertices.push_back( a );
                    vertices.push_back( c );
                    vertices.push_back( d );
                };
                // The band.
                quad( { x0, height( y_top ), uv_ta[0], uv_ta[1], c_ta }, { x1, height( y_top ), uv_tb[0], uv_tb[1], c_tb },
                    { x1, height( y_low ), uv_lb[0], uv_lb[1], c_lb }, { x0, height( y_low ), uv_la[0], uv_la[1], c_la } );
                // Above it the top row fades into the flat colour, no edge.
                const float y_fade = std::min( y_top + 0.14f, 1.0f );
                quad( { x0, height( y_fade ), uv_ta[0], uv_ta[1], c_ta & 0x00FFFFFFu }, { x1, height( y_fade ), uv_tb[0], uv_tb[1], c_tb & 0x00FFFFFFu },
                    { x1, height( y_top ), uv_tb[0], uv_tb[1], c_tb }, { x0, height( y_top ), uv_ta[0], uv_ta[1], c_ta } );
                // Below it the bottom row down to the end of the panorama.
                quad( { x0, height( y_low ), uv_la[0], uv_la[1], c_la }, { x1, height( y_low ), uv_lb[0], uv_lb[1], c_lb },
                    { x1, -1.0f, uv_lb[0], uv_lb[1], c_lb }, { x0, -1.0f, uv_la[0], uv_la[1], c_la } );
            }
        }

        D3D11_BUFFER_DESC buffer_desc = {};
        buffer_desc.ByteWidth = static_cast<UINT>(vertices.size() * sizeof( PanoVertex ));
        buffer_desc.Usage = D3D11_USAGE_IMMUTABLE;
        buffer_desc.BindFlags = D3D11_BIND_VERTEX_BUFFER;
        D3D11_SUBRESOURCE_DATA data = {};
        data.pSysMem = vertices.data();
        if (vertices.empty() || FAILED( m_Device->CreateBuffer( &buffer_desc, &data, m_CarSkyPanoVertices.Put() ) ))
            return;

        ID3D11ShaderResourceView * none[4] = {};
        m_Context->PSSetShaderResources( 0, 4, none );
        ID3D11RenderTargetView * target = m_CarSkyPanoRtv.Get();
        m_Context->OMSetRenderTargets( 1, &target, nullptr );
        float clear[4];
        ColorToFloat4( zenith, clear );
        clear[3] = 1.0f;
        GpuContext()->ClearRenderTargetView( target, clear );
        const D3D11_VIEWPORT viewport = { 0.0f, 0.0f, 512.0f, 256.0f, 0.0f, 1.0f };
        m_Context->RSSetViewports( 1, &viewport );
        m_Context->RSSetState( m_CarSkyPanoRaster.Get() );
        const float factor[4] = {};
        m_Context->OMSetBlendState( m_CarSkyPanoBlend.Get(), factor, 0xFFFFFFFF );
        m_Context->OMSetDepthStencilState( m_CarSkyPanoDepth.Get(), 0 );
        m_Context->IASetInputLayout( m_CarSkyPanoLayout.Get() );
        UINT stride = sizeof( PanoVertex );
        UINT offset = 0;
        ID3D11Buffer * vertex_buffer = m_CarSkyPanoVertices.Get();
        m_Context->IASetVertexBuffers( 0, 1, &vertex_buffer, &stride, &offset );
        m_Context->IASetPrimitiveTopology( D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST );
        m_Context->VSSetShader( m_CarSkyPanoVs.Get(), nullptr, 0 );
        m_Context->PSSetShader( m_CarSkyPanoPs.Get(), nullptr, 0 );
        ID3D11ShaderResourceView * band = m_CarSkyBandView.Get();
        ID3D11SamplerState * band_sampler = m_PresentSampler.Get();
        m_Context->PSSetShaderResources( 0, 1, &band );
        m_Context->PSSetSamplers( 0, 1, &band_sampler );
        GpuContext()->Draw( static_cast<UINT>(vertices.size()), 0 );
        m_Context->PSSetShaderResources( 0, 1, none );
        ID3D11RenderTargetView * no_target = nullptr;
        m_Context->OMSetRenderTargets( 1, &no_target, nullptr );
        GpuContext()->GenerateMips( m_CarSkyPanoView.Get() );

        m_CarSkyBuiltHorizon = m_CarSkyHorizon;
        m_CarSkyBuiltHash = m_CarSkyBandHash;
        m_CarSkyBuiltZenith = zenith;
        m_CarSkyPanoValid = true;
        Log( "Car reflections: sky panorama built (B36): band texture %08X, height of the band %.3f to %.3f, colour above it %08X",
            m_CarSkyBandHash, band_bottom, band_top, zenith );
    }

    void Driver::CarReflDraw(
        CarReflPending & pending
    )
    {
        const std::size_t count = pending.m_Vertices.size();
        const std::size_t index_count = pending.m_Indices.size();
        if (count == 0 || index_count == 0)
            return;

        // Vertices and indices into the own ring, as UploadRing: appended without overwrite, both anew together when full.
        D3D11_MAPPED_SUBRESOURCE mapped = {};
        const bool wrap = m_CarReflVertexCursor + count > CAR_REFL_VERTICES || m_CarReflIndexCursor + index_count > CAR_REFL_INDICES;
        if (wrap)
        {
            m_CarReflVertexCursor = 0;
            m_CarReflIndexCursor = 0;
        }
        const D3D11_MAP ring_map = wrap ? D3D11_MAP_WRITE_DISCARD : D3D11_MAP_WRITE_NO_OVERWRITE;
        if (FAILED( m_Context->Map( m_CarReflVertexBuffer.Get(), 0, ring_map, 0, &mapped ) ))
        {
            m_CarReflVertexCursor = CAR_REFL_VERTICES;
            m_CarReflIndexCursor = CAR_REFL_INDICES;
            return;
        }
        std::memcpy( static_cast<CarReflVertex *>(mapped.pData) + m_CarReflVertexCursor, pending.m_Vertices.data(), count * sizeof( CarReflVertex ) );
        m_Context->Unmap( m_CarReflVertexBuffer.Get(), 0 );
        if (FAILED( m_Context->Map( m_CarReflIndexBuffer.Get(), 0, ring_map, 0, &mapped ) ))
        {
            m_CarReflVertexCursor = CAR_REFL_VERTICES;
            m_CarReflIndexCursor = CAR_REFL_INDICES;
            return;
        }
        std::memcpy( static_cast<std::uint16_t *>(mapped.pData) + m_CarReflIndexCursor, pending.m_Indices.data(), index_count * sizeof( std::uint16_t ) );
        m_Context->Unmap( m_CarReflIndexBuffer.Get(), 0 );
        const UINT base_vertex = static_cast<UINT>(m_CarReflVertexCursor);
        const UINT first_index = static_cast<UINT>(m_CarReflIndexCursor);
        m_CarReflVertexCursor += count;
        m_CarReflIndexCursor += index_count;

        const float * viewport = m_CarReflViewport.data();
        const float * view_of_clip = m_CarReflViewOfClip.data();
        // B36: the sky by direction when the panorama is there, else the sky image of the water reflection.
        const bool sky_panorama = CarSkyPanoramaUsable();
        const float sky_blend = sky_panorama ? 1.0f : CarSkyImageBlend();
        const bool sky_image = sky_blend > 0.0f;

        // Layout of 'CarReflectConstants' in shaders::CAR_REFLECT.
        if (SUCCEEDED( m_Context->Map( m_CarReflConstants.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped ) ))
        {
            float constants[128] = {};
            // B36: view -> world for the sky by direction (x right + y up - z forward).
            if (sky_panorama)
            {
                for (int j = 0; j < 3; ++j)
                {
                    constants[96 + j * 4] = m_CarSkyRows[j];
                    constants[97 + j * 4] = m_CarSkyRows[3 + j];
                    constants[98 + j * 4] = -m_CarSkyRows[6 + j];
                }
                constants[99] = 1.0f;
            }
            // 9.15b: highlights and clearcoat (g_Highlight, g_Coat).
            constants[88] = m_ConfigCarReflHighlightBoost;
            constants[89] = m_ConfigCarReflHighlightThreshold;
            constants[91] = m_ReversedZ ? m_DepthScale : 0.0f; // as DrawConstants::m_Extra[3] and m_Rear[3]
            constants[103] = m_ReversedZ ? m_DepthOffset : 0.0f;
            constants[92] = m_ConfigCarReflClearCoat != 0 ? 1.0f : 0.0f;
            constants[93] = m_ConfigCarReflBaseCoat;
            constants[94] = m_ConfigCarReflBaseBlur;
            constants[95] = m_ConfigCarReflBaseTint;
            constants[123] = m_ConfigCarReflSkyStrength * CarSkyOpen( m_CarLodObject ); // g_SnowUp.w
            constants[2] = 1.0f / static_cast<float>(std::max( m_Width, 1 ));
            constants[3] = 1.0f / static_cast<float>(std::max( m_Height, 1 ));
            std::memcpy( constants + 4, viewport, sizeof( float ) * 4 );
            std::memcpy( constants + 8, view_of_clip, sizeof( float ) * 16 );
            std::memcpy( constants + 24, m_CarReflClipOfView.data(), sizeof( float ) * 16 );
            constants[40] = m_ConfigCarReflStrength;
            constants[41] = m_ConfigCarReflF0;
            constants[42] = m_ConfigCarReflBlur;
            constants[43] = static_cast<float>(m_ConfigCarReflDebug);
            // Direction of the camera: the view direction with the largest wc, the w column of the projection.
            const float * clip_of_view = m_CarReflClipOfView.data();
            const double forward[3] = { clip_of_view[2], clip_of_view[6], clip_of_view[10] };
            const double forward_length = std::sqrt( forward[0] * forward[0] + forward[1] * forward[1] + forward[2] * forward[2] );
            for (int j = 0; j < 3; ++j)
                constants[44 + j] = forward_length > 0.0 ? static_cast<float>(forward[j] / forward_length) : (j == 2 ? 1.0f : 0.0f);
            constants[47] = pending.m_AlphaRef;
            constants[48] = pending.m_GlassRef;
            constants[49] = 0.0f; // was the old 'Glass' key (all translucent pixels as paint), replaced by 'GlassParts'
            const bool glass_part = pending.m_GlassRef < -1.5f;
            for (int j = 0; j < 3; ++j)
                constants[52 + j] = pending.m_Up[j];
            constants[55] = m_ConfigCarReflGround;
            // The fog colour of the world stands in for the sky. B47: graded like the fog of the scene shader (world factor).
            float fog[4] = {};
            ColorToFloat4( pending.m_Fog, fog );
            constants[56] = fog[0] * m_CarReflWorldGrade[0];
            constants[57] = fog[1] * m_CarReflWorldGrade[1];
            constants[58] = fog[2] * m_CarReflWorldGrade[2];
            // B47: factor of the sky for the panorama (g_CarDrop.yzw), 1 by day.
            for (int j = 0; j < 3; ++j)
                constants[113 + j] = m_CarReflSkyGrade[j];
            if (!m_CarReflGradeLogged && (m_CarReflSkyGrade[0] != 1.0f || m_CarReflSkyGrade[1] != 1.0f || m_CarReflSkyGrade[2] != 1.0f))
            {
                m_CarReflGradeLogged = true;
                Log( "Car reflections: sky graded %.3f %.3f %.3f, fog %.3f %.3f %.3f (B47, panorama %s)",
                    m_CarReflSkyGrade[0], m_CarReflSkyGrade[1], m_CarReflSkyGrade[2],
                    m_CarReflWorldGrade[0], m_CarReflWorldGrade[1], m_CarReflWorldGrade[2], sky_panorama ? "on" : "off" );
            }
            constants[59] = sky_image ? 1.0f + sky_blend : 1.0f; // above 1: share of the sky image at t3 (9.15a, B36)
            constants[60] = m_ConfigCarReflFresnel;
            constants[61] = m_CarReflLevelOffset;
            const bool chain = m_ConfigCarReflBlurChain > 0 && m_BlurChainValid && m_BlurChainView;
            constants[62] = chain ? 1.0f : 0.0f;
            constants[63] = chain ? static_cast<float>(m_BlurDownLevels - 2) : 0.0f;
            // Weather on the car (PLAN.md 15.3): snow, its light, drops, time; drops per texture unit, snow colour.
            WeatherFxFrame();
            if (m_CarWeatherOn)
            {
                constants[64] = m_CarWeather[0];
                constants[65] = m_CarWeatherLight;
                // Drying (2026-12-24): glass parts and glass textures take the density of the glass, which dries slower.
                const bool glass_drops = glass_part || pending.m_GlassRef == CAR_REFL_GLASS_PAGE;
                constants[66] = glass_drops ? CarDropsGlassOf( m_CarWeather ) : m_CarWeather[1];
                constants[67] = m_CarWeather[2];
                constants[68] = m_ConfigCarDropCells;
                constants[69] = m_WeatherFx[11] > 0.0f ? m_WeatherFx[11] : 0.94f;
                constants[70] = m_WeatherFx[12] > 0.0f ? m_WeatherFx[12] : 0.96f;
                constants[71] = m_WeatherFx[13] > 0.0f ? m_WeatherFx[13] : 1.0f;
                constants[72] = pending.m_UpSign; // B50: sign of the part's up against the world up (drops run down)
                // B50: up of the world in view space (g_SnowUp) for snow and drop density.
                for (int j = 0; j < 3; ++j)
                    constants[120 + j] = pending.m_SnowUp[j];
                constants[73] = m_CarWeather[3] > 2.5f ? m_CarWeather[3] : 0.0f; // '[Weather] SnowDebug' 3 up-ness, 4 drops
                constants[74] = m_ConfigCarDropShine;
                constants[75] = m_ConfigCarSnowSoft;
                constants[83] = m_ConfigCarSnowBright;
                // B43: the front of the car (model z+ = back, AUSPUFF.md) in view space, for snow on faces pointing forward.
                for (int j = 0; j < 3; ++j)
                    constants[108 + j] = pending.m_Front[j];
                constants[111] = m_ConfigCarSnowFront;
                // Paket B (15.3q): g_CarDrop.x 2 = glass part (+ 1 = beads on glass refract, V5); was 'CarDropMinPixels'.
                constants[112] = (glass_part ? 2.0f : 0.0f) + (m_ConfigCarDropGlass ? 1.0f : 0.0f);
                // Paket B2: + 4 = glass seen from inside the car (cockpit), only with drops (else the alpha test stays).
                if (pending.m_Inside && constants[66] > 0.0f)
                    constants[112] += 4.0f;
                constants[124] = m_ConfigCarDropPaintShine;
                constants[125] = m_ConfigCarDropContrast;
                constants[126] = m_ConfigCarDropSpecks;
                constants[127] = m_ConfigCarDropRandom;
                constants[116] = m_ConfigCarDropFar; // V2: beads too small to draw darken and soften the mirror
                constants[117] = m_ConfigCarDropGlints; // 15.3m: glints of faded drops
                constants[118] = m_ConfigCarDropFilm; // V4: water film
                constants[119] = m_ConfigCarDropEdge; // V1: dark rim of a bead
                // w5: flow of the drops of this car: crept distance (space of the part), speed, direction of travel in the
                // space of the part and in view space.
                if (pending.m_CarFlow >= 0 && pending.m_CarFlow < static_cast<int>(std::size( m_CarFlowTracks )))
                {
                    const CarFlowTrack & track = m_CarFlowTracks[pending.m_CarFlow];
                    for (int j = 0; j < 3; ++j)
                    {
                        constants[76 + j] = track.m_Flow[j];
                        constants[80 + j] = track.m_DirObject[j];
                        constants[84 + j] = track.m_DirView[j];
                    }
                    constants[79] = track.m_Speed;
                }
                ++m_WeatherStats[m_CarWeather[0] > 0.0f ? 4 : 5];
            }
            // Glass seen from outside follows the ini. The cockpit pass keeps the values from before 2026-12-25 (strength 0.5,
            // head on 0.12, exponent 3, sky x 2, sent as -2 for the older highlight rule).
            const float glass_strength = pending.m_GlassOutside ? std::max( m_ConfigCarReflGlassStrength, 1e-4f ) : 0.5f;
            const float glass_f0 = std::clamp( (pending.m_GlassOutside ? m_ConfigCarReflGlassF0 : 0.12f) / glass_strength, 0.0f, 1.0f );
            const float glass_exponent = pending.m_GlassOutside ? CAR_REFL_GLASS_EXPONENT : 3.0f;
            // B34: the glass texture on a body part: glass look. All other blended textures keep the cut (handle and lamp rims).
            if (pending.m_GlassRef == CAR_REFL_GLASS_PAGE)
            {
                constants[50] = glass_strength;
                constants[51] = glass_f0;
                constants[60] = glass_exponent; // every pixel left of this draw is glass
            }
            if (glass_part || pending.m_GlassRef == CAR_REFL_GLASS_PAGE)
                constants[90] = pending.m_GlassOutside ? m_ConfigCarReflGlassSkyBoost : -2.0f;
            // B42: no snow on glass (glass parts here, glass texels of a body part in the shader).
            if (glass_part)
                constants[64] = 0.0f;
            // Paket B2b: the cockpit pass keeps its weather to the glass parts (no drops, film, wet gloss, snow inside).
            if (pending.m_CockpitDry)
            {
                constants[64] = 0.0f;
                constants[66] = 0.0f;
            }
            // B34: glass parts: glass look, no clip by alpha, no clearcoat; highlights only for lamps and the sun.
            if (glass_part)
            {
                // Cover = strength x (F0 + (1 - F0) x (1 - facing)^exponent): 'GlassReflectance' head on, 'GlassStrength' at a
                // flat angle (was strength x Schlick: 2 to 3 % at ordinary angles, not to be seen).
                constants[40] = glass_strength;
                constants[41] = glass_f0;
                constants[48] = -1.0f;
                constants[60] = glass_exponent;
                constants[92] = 0.0f;
            }
            std::memcpy( mapped.pData, constants, sizeof( constants ) );
            m_Context->Unmap( m_CarReflConstants.Get(), 0 );
        }

        if (!m_CarReflBlend)
        {
            // Over the paint by the strength of the reflection, the alpha of the frame stays.
            D3D11_BLEND_DESC desc = {};
            auto & target = desc.RenderTarget[0];
            target.BlendEnable = TRUE;
            target.SrcBlend = D3D11_BLEND_SRC_ALPHA;
            target.DestBlend = D3D11_BLEND_INV_SRC_ALPHA;
            target.BlendOp = D3D11_BLEND_OP_ADD;
            target.SrcBlendAlpha = D3D11_BLEND_ZERO;
            target.DestBlendAlpha = D3D11_BLEND_ONE;
            target.BlendOpAlpha = D3D11_BLEND_OP_ADD;
            target.RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL;
            m_Device->CreateBlendState( &desc, m_CarReflBlend.Put() );
        }
        if (!m_CarReflDepth)
        {
            // Same corners, same depth: only where the part itself is in front.
            D3D11_DEPTH_STENCIL_DESC desc = {};
            desc.DepthEnable = TRUE;
            desc.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ZERO;
            desc.DepthFunc = BufferCompare( D3D11_COMPARISON_LESS_EQUAL );
            m_Device->CreateDepthStencilState( &desc, m_CarReflDepth.Put() );
        }

        // Culled as the game culls the part (keys 0x300 + mode, apart from those of ApplyPipeline).
        const std::uint32_t cull = pending.m_Cull;
        auto & raster = m_Rasters[0x300u + cull];
        if (!raster)
        {
            D3D11_RASTERIZER_DESC desc = {};
            desc.FillMode = D3D11_FILL_SOLID;
            desc.CullMode = cull == 2 ? D3D11_CULL_FRONT : (cull == 3 ? D3D11_CULL_BACK : D3D11_CULL_NONE);
            desc.FrontCounterClockwise = FALSE;
            desc.DepthClipEnable = TRUE;
            desc.ScissorEnable = TRUE;
            m_Device->CreateRasterizerState( &desc, raster.Put() );
        }

        m_Context->IASetInputLayout( m_CarReflLayout.Get() );
        UINT stride = sizeof( CarReflVertex );
        UINT offset = 0;
        ID3D11Buffer * vertex_buffer = m_CarReflVertexBuffer.Get();
        m_Context->IASetVertexBuffers( 0, 1, &vertex_buffer, &stride, &offset );
        m_Context->IASetIndexBuffer( m_CarReflIndexBuffer.Get(), DXGI_FORMAT_R16_UINT, 0 );
        m_Context->IASetPrimitiveTopology( D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST );
        m_Context->VSSetShader( m_CarReflVs.Get(), nullptr, 0 );
        m_Context->PSSetShader( m_CarReflPs.Get(), nullptr, 0 );
        ID3D11Buffer * constant_buffer = m_CarReflConstants.Get();
        m_Context->VSSetConstantBuffers( 0, 1, &constant_buffer );
        ID3D11Buffer * constant_buffers[2] = { constant_buffer, m_CarLampConstants.Get() };
        m_Context->PSSetConstantBuffers( 0, 2, constant_buffers );
        ID3D11ShaderResourceView * views[4] = { m_CarReflSourceView.Get(), pending.m_View,
            m_ConfigCarReflBlurChain > 0 && m_BlurChainValid ? m_BlurChainView.Get() : nullptr,
            sky_panorama ? m_CarSkyPanoView.Get() : (sky_image ? m_ReflSkyView.Get() : nullptr) };
        ID3D11SamplerState * samplers[3] = { m_PresentSampler.Get(), pending.m_Sampler, m_CarSkyPanoSampler.Get() };
        m_Context->PSSetShaderResources( 0, 4, views );
        m_Context->PSSetSamplers( 0, 3, samplers );
        const float factor[4] = {};
        m_Context->OMSetBlendState( m_CarReflBlend.Get(), factor, pending.m_SampleMask );
        m_Context->OMSetDepthStencilState( m_CarReflDepth.Get(), 0 );
        m_Context->RSSetState( raster.Get() );
        GpuContext()->DrawIndexed( static_cast<UINT>(index_count), first_index, static_cast<INT>(base_vertex) );
        ++m_CarReflPendingDraws;
    }

    const std::vector<std::uint32_t> & Driver::CarReflCellColours(
        const Texture * texture
    )
    {
        auto [found, added] = m_CarReflCellColours.try_emplace( texture != nullptr ? texture->m_Hash : 0 );
        std::vector<std::uint32_t> & colours = found->second;
        if (!added || texture == nullptr || !texture->m_Texture || formats::IsBlockCompressed( texture->m_Format ))
            return colours;

        // Top level through a staging copy, once per texture (as MeasureDump); uploads are B8G8R8A8.
        D3D11_TEXTURE2D_DESC desc = {};
        texture->m_Texture->GetDesc( &desc );
        if (desc.Format != DXGI_FORMAT_B8G8R8A8_UNORM || desc.Width < 64 || desc.Height < 64)
            return colours;
        desc.MipLevels = 1;
        desc.ArraySize = 1;
        desc.Usage = D3D11_USAGE_STAGING;
        desc.BindFlags = 0;
        desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
        desc.MiscFlags = 0;
        ComPtr<ID3D11Texture2D> staging;
        if (FAILED( m_Device->CreateTexture2D( &desc, nullptr, staging.Put() ) ))
            return colours;
        GpuContext()->CopySubresourceRegion( staging.Get(), 0, 0, 0, 0, texture->m_Texture.Get(), 0, nullptr );
        D3D11_MAPPED_SUBRESOURCE mapped = {};
        if (FAILED( m_Context->Map( staging.Get(), 0, D3D11_MAP_READ, 0, &mapped ) ))
            return colours;

        // Mean of the texels with alpha of at least one half, 0xFFFFFFFF for a cell without any.
        colours.assign( 64 * 64, 0xFFFFFFFFu );
        const std::uint32_t cell_width = desc.Width / 64;
        const std::uint32_t cell_height = desc.Height / 64;
        for (std::uint32_t cy = 0; cy < 64; ++cy)
            for (std::uint32_t cx = 0; cx < 64; ++cx)
            {
                std::uint32_t sums[4] = {};
                for (std::uint32_t y = cy * cell_height; y < (cy + 1) * cell_height; ++y)
                {
                    const auto * row = static_cast<const std::uint8_t *>(mapped.pData) + static_cast<std::size_t>(y) * mapped.RowPitch;
                    for (std::uint32_t x = cx * cell_width; x < (cx + 1) * cell_width; ++x)
                    {
                        const std::uint8_t * bgra = row + static_cast<std::size_t>(x) * 4;
                        if (bgra[3] < 128)
                            continue;
                        ++sums[0];
                        sums[1] += bgra[2];
                        sums[2] += bgra[1];
                        sums[3] += bgra[0];
                    }
                }
                if (sums[0] != 0)
                    colours[static_cast<std::size_t>(cy) * 64 + cx] = (sums[1] / sums[0]) << 16 | (sums[2] / sums[0]) << 8 | sums[3] / sums[0];
            }
        m_Context->Unmap( staging.Get(), 0 );

        // Damage paints into the page and changes its hash, so the page is read again, now with scratched cloth that looks
        // like the paint (B28). A page that mostly matches a baseline of the same size (apart from the damaged cells)
        // takes the baseline's colours: the undamaged state, the first one seen.
        const auto near_colour = []( std::uint32_t a, std::uint32_t b )
        {
            int distance = 0;
            for (int shift = 0; shift < 24; shift += 8)
            {
                const int d = static_cast<int>(a >> shift & 0xFF) - static_cast<int>(b >> shift & 0xFF);
                distance += d * d;
            }
            return distance < 40 * 40;
        };
        bool inherited = false;
        for (const auto & baseline : m_CarReflBaselines)
        {
            if (baseline.m_Width != desc.Width || baseline.m_Height != desc.Height)
                continue;
            // The same layout (cells with and without texels, 95 %) and the same colours in 85 % of them: another model or
            // another paint of the same size must not take over (its cloth would read as paint).
            std::size_t valid = 0, either = 0, same = 0;
            for (std::size_t i = 0; i < 64 * 64; ++i)
            {
                const bool a = baseline.m_Colours[i] != 0xFFFFFFFFu, b = colours[i] != 0xFFFFFFFFu;
                either += a || b ? 1 : 0;
                if (a && b)
                {
                    ++valid;
                    same += near_colour( baseline.m_Colours[i], colours[i] ) ? 1 : 0;
                }
            }
            if (valid >= 64 && valid * 100 >= either * 95 && same * 100 >= valid * 85)
            {
                colours = baseline.m_Colours;
                inherited = true;
                break;
            }
        }
        if (!inherited)
        {
            if (m_CarReflBaselines.size() >= 32)
                m_CarReflBaselines.erase( m_CarReflBaselines.begin() );
            m_CarReflBaselines.push_back( { desc.Width, desc.Height, colours } );
        }
        if (m_CarReflLines < 300)
        {
            ++m_CarReflLines;
            Log( "Car reflections: colours of paint texture %08X read (%ux%u)%s", texture->m_Hash, desc.Width, desc.Height,
                inherited ? ", undamaged colours kept" : "" );
        }
        return colours;
    }
}
