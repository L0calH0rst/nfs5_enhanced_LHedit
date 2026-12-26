// driver_draw.cpp – Batches: vertices, primitives, samplers, constants and Flush.
// Part of the Driver class (driver.h); shared helpers are in driver_internal.h.

#include "driver_internal.h"

namespace dx11z
{
    // Drawing.

    void Driver::BeginBatch(
        Primitive primitive,
        std::size_t vertices,
        std::size_t indices
    )
    {
        if (m_Locked)
        {
            UnlockWindow( nullptr );
        }

        PrepareDayPending();
        NoteQueueList();
        NoteTrackLit();

        if (m_BatchPrimitive != primitive || m_BatchVertices.size() + vertices > BATCH_VERTICES ||
            m_BatchIndices.size() + indices > BATCH_INDICES)
        {
            Flush();
        }

        m_BatchPrimitive = primitive;
    }

    template<typename Index>
    void Driver::PushVertices(
        const std::uint8_t * vertices,
        std::size_t count,
        Index index
    )
    {
        const std::size_t first = m_BatchVertices.size();
        m_BatchVertices.resize( first + count ); // the new ones are 0: m_U1 and m_V1 with one pair of coordinates
        TlVertex * out = m_BatchVertices.data() + first;

        // The size as a constant: the copy is a few moves then, no call of memcpy.
        if (m_TwoUvSets)
        {
            static_assert( sizeof( TlVertex ) == 40 );
            for (std::size_t i = 0; i < count; ++i)
                std::memcpy( &out[i], vertices + static_cast<std::ptrdiff_t>( index( i ) ) * 40, 40 );
        }
        else
        {
            for (std::size_t i = 0; i < count; ++i)
                std::memcpy( &out[i], vertices + static_cast<std::ptrdiff_t>( index( i ) ) * 32, 32 );
        }
        FinishVertices( out, count );
    }

    void Driver::PushVertex(
        const std::uint8_t * source
    )
    {
        PushVertices( source, 1, []( std::size_t ) { return 0; } );
    }

    void Driver::FinishVertices(
        TlVertex * vertices,
        std::size_t count
    )
    {
        if (m_DepthBias != 0.0f || m_SkidDraw || m_LampStreakDraw || (m_LampGlowDraw && m_GlowCurrent >= 0))
            for (std::size_t i = 0; i < count; ++i)
                BiasVertex( vertices[i] );

        if (m_CarShadowAlpha < 1.0f)
            for (std::size_t i = 0; i < count; ++i)
            {
                const auto alpha = static_cast<std::uint32_t>(static_cast<float>(vertices[i].m_Diffuse >> 24) * m_CarShadowAlpha + 0.5f);
                vertices[i].m_Diffuse = (vertices[i].m_Diffuse & 0xFFFFFFu) | alpha << 24;
            }

        if (m_WhiteDiffuse)
            for (std::size_t i = 0; i < count; ++i)
                vertices[i].m_Diffuse = 0xFFFFFFFF;

        if (m_FogTableActive)
            for (std::size_t i = 0; i < count; ++i)
            {
                // Rounded as std::lround does (away from 0), without its call. Exact in double, outside of int it gives 0.
                const int index = std::clamp( static_cast<int>(static_cast<double>(vertices[i].m_Z * 255.0f) + 0.5), 0, 255 );
                vertices[i].m_Specular = static_cast<std::uint32_t>(m_FogTable[static_cast<std::size_t>(index)]) << 24;
            }
    }

    void Driver::BiasVertex(
        TlVertex & vertex
    )
    {
        float bias = m_DepthBias;
        if (m_LampGlowDraw && m_GlowCurrent >= 0)
            NoteLampGlowVertex( vertex );

        // B39: z = 1 - n / w, so a fixed bias in z moves a part by bias * w² / n metres: a few mm up close, half a metre and more
        // at 30 m, and the steering wheel comes through roof and glass. Beyond 'CarDepthBias' metres the shift stays the same
        // in metres; at least a quarter unit is kept against flicker of decals far away (as the lamp glow, B23).
        if (bias != 0.0f)
        {
            const int kind = m_LampGlowDraw ? 3 : m_CarDepthDraw ? 1 : m_SkidDraw ? 2 : 0;
            if (kind == 1)
            {
                if (m_ConfigDepthBiasMeasure)
                    NoteCarDepthBias( false );
                if (m_ConfigCarDepthBias > 0.0f && vertex.m_Rhw > 0.0f && vertex.m_Rhw < 1e30f)
                {
                    const float share = vertex.m_Rhw * m_ConfigCarDepthBias;
                    if (share < 1.0f)
                    {
                        const float least = std::min( std::fabs( bias ), DEPTH_BIAS_UNIT * 0.25f );
                        const float scaled = bias * share * share;
                        bias = std::fabs( scaled ) < least ? std::copysign( least, bias ) : scaled;
                    }
                }
            }
            // B55: the glow comes with a fixed least shift ('LampGlowMinBias', B23). In metres that grows with w²: 3 m at 90 m, but
            // 14 to 39 m at 200 m, and lamps shone through hills. At most 'LampGlowDepth' metres, plus the quarter unit the glass of
            // the car keeps above. Without 'CarDepthBias' the glass has the whole shift of the game, then no limit.
            if (kind == 3 && bias < 0.0f && m_ConfigLampGlowDepth > 0.0f && m_ConfigCarDepthBias > 0.0f && vertex.m_Rhw > 0.0f && vertex.m_Rhw < 1e30f)
            {
                const float share = std::min( m_ConfigLampGlowDepth * vertex.m_Rhw, 0.5f );
                const float limit = m_DepthScale * vertex.m_Rhw * share / (1.0f - share) + DEPTH_BIAS_UNIT * 0.25f;
                bias = std::max( bias, -limit );
            }
            // A shift of bias * w / (1 - z) metres, at most 'DepthBiasCap' * w: |bias| <= cap * (1 - z). Up close (1 - z large)
            // nothing changes, far away enough is left against flicker (24 bit depth steps are far smaller).
            if (kind != 3 && m_ConfigDepthBiasCap > 0.0f)
            {
                const float room = m_ConfigDepthBiasCap * std::max( 0.0f, 1.0f - vertex.m_Z );
                if (std::fabs( bias ) > room)
                    bias = std::copysign( room, bias );
            }
            if (m_ConfigDepthBiasMeasure)
                NoteDepthBias( kind, m_DepthBias, bias, vertex );
        }
        vertex.m_Z += bias;

        // Skid marks lie flat at the height of the car body and run straight for several metres, the curved
        // road cuts through them (BUGS.md 19.1). Moving them by a share of the distance keeps the bias small up close.
        // Grass and dirt (a brown mark, see lfsp/skidmarks.cpp) are more uneven than the road.
        if (m_SkidDraw)
        {
            const int brown = static_cast<int>(vertex.m_Diffuse >> 16 & 0xFF) - static_cast<int>(vertex.m_Diffuse & 0xFF);
            const float share = m_ConfigSkidSoil && brown > 8 ? m_ConfigSkidBias * 5.0f : m_ConfigSkidBias;
            vertex.m_Z = std::max( 0.0f, vertex.m_Z - share * (1.0f - vertex.m_Z) );
        }

        // Lamp reflections on the wet road (REFLEXION-WETTER.md 16.2d): one flat quad per lamp, a bump of the road hides it.
        if (m_LampStreakDraw)
            LiftLampStreakVertex( vertex );
    }

    void Driver::DrawTriangles(
        const std::uint8_t * vertices,
        const int * indices,
        int count,
        int stride_indices
    )
    {
        if (vertices == nullptr || count <= 0)
            return;

        if (indices != nullptr && count > 1 && DrawTrianglesShared( vertices, indices, count, stride_indices ))
            return;

        // As many triangles at once as the batch has room for. BeginBatch makes room for one, and what it looks after (lock,
        // head light mesh, queue list) does not change while the game waits in here.
        for (int done = 0; done < count;)
        {
            BeginBatch( Primitive::TRIANGLES, 3, 3 );
            const std::size_t base = m_BatchVertices.size();
            const std::size_t room = std::min( BATCH_VERTICES - base, BATCH_INDICES - m_BatchIndices.size() ) / 3;
            const int triangles = static_cast<int>(std::min<std::size_t>( room, static_cast<std::size_t>(count - done) ));
            const std::size_t corners = static_cast<std::size_t>(triangles) * 3;

            if (indices == nullptr)
                PushVertices( vertices, corners, [done]( std::size_t i ) { return done * 3 + static_cast<int>(i); } );
            else if (stride_indices == 3)
                PushVertices( vertices, corners, [from = indices + done * 3]( std::size_t i ) { return from[i]; } );
            else
                PushVertices( vertices, corners, [from = indices + done * stride_indices, stride_indices]( std::size_t i )
                {
                    return from[static_cast<int>(i / 3) * stride_indices + static_cast<int>(i % 3)];
                } );

            const std::size_t first = m_BatchIndices.size();
            m_BatchIndices.resize( first + corners );
            std::uint16_t * out = m_BatchIndices.data() + first;
            for (std::size_t i = 0; i < corners; ++i)
                out[i] = static_cast<std::uint16_t>(base + i);
            done += triangles;
        }
    }

    // An indexed mesh with each of its corners once in the batch, instead of three corners of its own per triangle: fewer
    // vertices to copy, to measure and to transform. Not for cars: the car reflections find creases by the corners of the
    // single triangles (CarReflBatch). False when the mesh has to go the long way.
    bool Driver::DrawTrianglesShared(
        const std::uint8_t * vertices,
        const int * indices,
        int count,
        int stride_indices
    )
    {
        if (m_ConfigShareVertices == 0 || m_CarLodMask != 0 || m_LampGlowDraw || m_ConfigMenuSpriteMeasure)
            return false;
        for (int t = 0; t < count; ++t)
            for (int c = 0; c < 3; ++c)
                if (static_cast<unsigned>(indices[t * stride_indices + c]) >= SHARE_INDICES)
                    return false;

        m_ShareSlots.resize( SHARE_INDICES );
        for (int t = 0; t < count;)
        {
            BeginBatch( Primitive::TRIANGLES, 3, 3 );
            // A slot is valid while it carries the number of this pass: the source or the batch is another one next time.
            if (++m_SharePass == 0)
            {
                std::fill( m_ShareSlots.begin(), m_ShareSlots.end(), ShareSlot() );
                m_SharePass = 1;
            }
            const std::size_t base = m_BatchVertices.size();
            m_ShareSources.clear();
            for (; t < count && base + m_ShareSources.size() + 3 <= BATCH_VERTICES && m_BatchIndices.size() + 3 <= BATCH_INDICES; ++t)
                for (int c = 0; c < 3; ++c)
                {
                    const int source = indices[t * stride_indices + c];
                    ShareSlot & slot = m_ShareSlots[static_cast<std::size_t>(source)];
                    if (slot.m_Pass != m_SharePass)
                    {
                        slot.m_Pass = m_SharePass;
                        slot.m_Vertex = static_cast<std::uint32_t>(base + m_ShareSources.size());
                        m_ShareSources.push_back( source );
                    }
                    m_BatchIndices.push_back( static_cast<std::uint16_t>(slot.m_Vertex) );
                }
            PushVertices( vertices, m_ShareSources.size(), [from = m_ShareSources.data()]( std::size_t i ) { return from[i]; } );
        }
        return true;
    }

    void Driver::DrawPolygon(
        const std::uint8_t * const * corners,
        int count
    )
    {
        if (corners == nullptr || (count != 3 && count != 4))
            return;

        for (int corner = 0; corner < count; ++corner)
        {
            if (corners[corner] == nullptr)
            {
                return;
            }
        }

        BeginBatch( Primitive::TRIANGLES, static_cast<std::size_t>( count ), count == 4 ? 6 : 3 );
        const auto base = static_cast<std::uint16_t>( m_BatchVertices.size() );

        for (int corner = 0; corner < count; ++corner)
        {
            PushVertex( corners[corner] );
        }

        static constexpr std::uint16_t QUAD[6] = { 0, 1, 2, 0, 2, 3 };
        for (int i = 0; i < (count == 4 ? 6 : 3); ++i)
        {
            m_BatchIndices.push_back( static_cast<std::uint16_t>( base + QUAD[i] ) );
        }
    }

    void Driver::DrawQuads(
        const std::uint8_t * vertices,
        const int * indices,
        int count
    )
    {
        if (vertices == nullptr || count <= 0)
            return;

        for (int i = 0; i < count; ++i)
        {
            BeginBatch( Primitive::TRIANGLES, 4, 6 );
            const auto base = static_cast<std::uint16_t>( m_BatchVertices.size() );

            PushVertices( vertices, 4, [indices, first = i * 4]( std::size_t corner )
            {
                const int at = first + static_cast<int>(corner);
                return indices != nullptr ? indices[at] : at;
            } );
            for (const int corner : { 0, 1, 2, 0, 2, 3 })
            {
                m_BatchIndices.push_back( static_cast<std::uint16_t>( base + corner ) );
            }
        }
    }

    void Driver::DrawStrip(
        const std::uint8_t * vertices,
        const int * indices,
        int triangles,
        bool fan
    )
    {
        if (vertices == nullptr || triangles <= 0)
        {
            return;
        }
        const int count = triangles + 2;

        if (static_cast<std::size_t>(count) > BATCH_VERTICES)
            return;

        // Strips and fans bypass the per vertex processing in dx7z.
        const float bias = m_DepthBias;
        const bool white = m_WhiteDiffuse;
        const bool table = m_FogTableActive;

        m_DepthBias = 0.0f;
        m_WhiteDiffuse = false;
        m_FogTableActive = false;

        BeginBatch( Primitive::TRIANGLES, static_cast<std::size_t>(count), static_cast<std::size_t>(triangles) * 3 );
        const auto base = static_cast<std::uint16_t>(m_BatchVertices.size());

        PushVertices( vertices, static_cast<std::size_t>(count), [indices]( std::size_t i )
        {
            return indices != nullptr ? indices[i] : static_cast<int>(i);
        } );

        for (int i = 0; i < triangles; ++i)
        {
            std::uint16_t a;
            std::uint16_t b;
            std::uint16_t c;

            if (fan)
            {
                a = 0;
                b = static_cast<std::uint16_t>( i + 1 );
                c = static_cast<std::uint16_t>( i + 2 );
            }
            else if ((i & 1) == 0)
            {
                a = static_cast<std::uint16_t>(i);
                b = static_cast<std::uint16_t>(i + 1);
                c = static_cast<std::uint16_t>(i + 2);
            }
            else
            {
                a = static_cast<std::uint16_t>(i + 1);
                b = static_cast<std::uint16_t>(i);
                c = static_cast<std::uint16_t>(i + 2);
            }

            m_BatchIndices.push_back( static_cast<std::uint16_t>(base + a) );
            m_BatchIndices.push_back( static_cast<std::uint16_t>(base + b) );
            m_BatchIndices.push_back( static_cast<std::uint16_t>(base + c) );
        }

        m_DepthBias = bias;
        m_WhiteDiffuse = white;
        m_FogTableActive = table;
    }

    void Driver::DrawLines(
        const std::uint8_t * vertices,
        const int * indices,
        int count,
        bool strip
    )
    {
        if (vertices == nullptr || count <= 0)
            return;

        const std::uint32_t stride = VertexStride();

        for (int i = 0; i < count; ++i)
        {
            BeginBatch( Primitive::LINES, 2, 2 );

            const auto base = static_cast<std::uint16_t>( m_BatchVertices.size() );
            int a;
            int b;

            if (strip)
            {
                a = indices != nullptr ? indices[i] : i;
                b = indices != nullptr ? indices[i + 1] : i + 1;
            }
            else
            {
                a = indices != nullptr ? indices[i * 2] : i * 2;
                b = indices != nullptr ? indices[i * 2 + 1] : i * 2 + 1;
            }

            PushVertex( vertices + static_cast<std::size_t>(a) * stride );
            PushVertex( vertices + static_cast<std::size_t>(b) * stride );

            m_BatchIndices.push_back( base );
            m_BatchIndices.push_back( static_cast<std::uint16_t>(base + 1) );
        }
    }

    void Driver::DrawPoints(
        const std::uint8_t * vertices,
        const int * indices,
        int count
    )
    {
        if (vertices == nullptr || count <= 0)
            return;

        const std::uint32_t stride = VertexStride();

        for (int i = 0; i < count; ++i)
        {
            BeginBatch( Primitive::POINTS, 1, 1 );

            const auto base = static_cast<std::uint16_t>( m_BatchVertices.size() );
            const int index = indices != nullptr ? indices[i] : i;
            PushVertex( vertices + static_cast<std::size_t>( index ) * stride );
            m_BatchIndices.push_back( base );
        }
    }

    void Driver::DrawRaw(
        const std::uint32_t * description
    )
    {
        if (description == nullptr || !m_FrameView)
            return;

        if (m_ConfigDepthBiasMeasure && m_CarDepthDraw && m_DepthBias != 0.0f)
            NoteCarDepthBias( true );
        PrepareDayPending();
        NoteQueueList();
        Flush();
        NoteTrackLit();

        if (m_Locked)
            UnlockWindow( nullptr );

        // { primitive, fvf, vertices, vertex count (u16), indices, index count (u16) }.
        const std::uint32_t primitive = description[0];
        const std::uint32_t fvf = description[1];
        const auto * vertices = reinterpret_cast<const std::uint8_t *>(description[2]);
        const std::size_t vertex_count = description[3] & 0xFFFF;
        const auto * indices = reinterpret_cast<const std::uint16_t *>(description[4]);
        const std::size_t index_count = description[5] & 0xFFFF;
        const std::size_t stride = (fvf & 0xF00) == 0x200 ? 40 : 32;

        if (vertices == nullptr || vertex_count == 0 || vertex_count > RAW_VERTICES)
        {
            return;
        }

        // Expand strips and fans into lists so one topology per primitive class suffices.
        std::vector<std::uint16_t> & list = m_BatchIndices;
        list.clear();

        const std::size_t count = indices != nullptr ? index_count : vertex_count;
        auto at = [&] ( std::size_t i ) -> std::uint16_t
        {
            return indices != nullptr ? indices[i] : static_cast<std::uint16_t>(i);
        };

        Primitive kind = Primitive::TRIANGLES;
        switch (primitive)
        {
            case 1:
                kind = Primitive::POINTS;

                for (std::size_t i = 0; i < count; ++i)
                {
                    list.push_back( at( i ) );
                }
                break;

            case 2:
                kind = Primitive::LINES;

                for (std::size_t i = 0; i + 1 < count; i += 2)
                {
                    list.push_back( at( i ) );
                    list.push_back( at( i + 1 ) );
                }
                break;

            case 3:
                kind = Primitive::LINES;

                for (std::size_t i = 0; i + 1 < count; ++i)
                {
                    list.push_back( at( i ) );
                    list.push_back( at( i + 1 ) );
                }
                break;

            case 4:
                for (std::size_t i = 0; i + 2 < count; i += 3)
                {
                    list.push_back( at( i ) );
                    list.push_back( at( i + 1 ) );
                    list.push_back( at( i + 2 ) );
                }
                break;

            case 5:
                for (std::size_t i = 0; i + 2 < count; ++i)
                {
                    const bool odd = (i & 1) != 0;
                    list.push_back( at( odd ? i + 1 : i ) );
                    list.push_back( at( odd ? i : i + 1 ) );
                    list.push_back( at( i + 2 ) );
                }
                break;

            case 6:
                for (std::size_t i = 1; i + 1 < count; ++i)
                {
                    list.push_back( at( 0 ) );
                    list.push_back( at( i ) );
                    list.push_back( at( i + 1 ) );
                }
                break;

            default:
                list.clear();
                return;
        }

        if (list.empty() || list.size() > RAW_INDICES)
        {
            list.clear();
            return;
        }

        m_BatchVertices.resize( vertex_count );

        for (std::size_t i = 0; i < vertex_count; ++i)
        {
            TlVertex vertex = {};
            std::memcpy( &vertex, vertices + i * stride, stride );
            m_BatchVertices[i] = vertex;
        }

        m_BatchPrimitive = kind;
        Flush();
    }

    ID3D11SamplerState * Driver::GetSampler(
        int stage
    )
    {
        const auto & s = m_D3D.m_Stage[static_cast<std::size_t>(stage)];

        const std::uint64_t key = static_cast<std::uint64_t>(s[tss::MAGFILTER] & 7) | (static_cast<std::uint64_t>(s[tss::MINFILTER] & 7) << 3) |
            (static_cast<std::uint64_t>(s[tss::MIPFILTER] & 3) << 6) | (static_cast<std::uint64_t>(s[tss::ADDRESSU] & 7) << 8) |
            (static_cast<std::uint64_t>(s[tss::ADDRESSV] & 7) << 11) | (static_cast<std::uint64_t>(m_SamplerGeneration & 0x3FFFFu) << 14) |
            (static_cast<std::uint64_t>(s[tss::MIPMAPLODBIAS]) << 32);

        const std::size_t index = static_cast<std::size_t>(stage);

        if (m_SamplerCache[index] != nullptr && m_SamplerKeys[index] == key)
        {
            return m_SamplerCache[index];
        }

        auto & cached = m_Samplers[key];

        if (!cached)
        {
            const bool anisotropic = s[tss::MAGFILTER] == 5 || s[tss::MINFILTER] == 3 || (m_ConfigAnisotropy > 1 && s[tss::MINFILTER] >= 2);
            const bool mag_linear = s[tss::MAGFILTER] >= 2;
            const bool min_linear = s[tss::MINFILTER] >= 2;
            const std::uint32_t game_mip = s[tss::MIPFILTER];
            const std::uint32_t mip = m_ConfigForceMips && min_linear && game_mip <= 1 ? 3u : game_mip;

            D3D11_SAMPLER_DESC desc = {};
            if (anisotropic)
            {
                desc.Filter = D3D11_FILTER_ANISOTROPIC;
                desc.MaxAnisotropy = m_ConfigAnisotropy > 1 ? static_cast<UINT>(std::min( m_ConfigAnisotropy, 16 )) : 16u;
            }
            else
            {
                int filter = 0;

                if (mip == 3)
                {
                    filter |= 0x1;
                }

                if (mag_linear)
                {
                    filter |= 0x4;
                }

                if (min_linear)
                {
                    filter |= 0x10;
                }

                desc.Filter = static_cast<D3D11_FILTER>(filter);
                desc.MaxAnisotropy = 1;
            }

            desc.AddressU = ToAddress( s[tss::ADDRESSU] );
            desc.AddressV = ToAddress( s[tss::ADDRESSV] );
            desc.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
            // Fine textures shimmer at grazing angles (HD-TEXTUREN.md): the extra bias only applies where mips are sampled.
            desc.MipLODBias = AsFloat( s[tss::MIPMAPLODBIAS] ) + (mip >= 2 ? m_ConfigTextureLodBias : 0.0f);
            desc.ComparisonFunc = D3D11_COMPARISON_NEVER;
            desc.MinLOD = 0.0f;

            // Mip filter none samples the top level only.
            desc.MaxLOD = mip <= 1 || m_ConfigTestNoMips ? 0.0f : D3D11_FLOAT32_MAX;
            m_Device->CreateSamplerState( &desc, cached.Put() );

        }

        m_SamplerKeys[index] = key;
        m_SamplerCache[index] = cached.Get();
        return cached.Get();
    }

    bool Driver::UploadRing(
        const TlVertex * vertices,
        std::size_t vertex_count,
        const std::uint16_t * indices,
        std::size_t index_count,
        UINT & base_vertex,
        UINT & first_index
    )
    {
        if (vertex_count == 0 || index_count == 0 || vertex_count > RAW_VERTICES || index_count > RAW_INDICES)
            return false;

        // Vertices and indices lie in one buffer, one behind the other: one Map per batch. A full buffer starts anew, the draws
        // already queued keep the old one.
        const std::size_t vertex_bytes = vertex_count * sizeof( TlVertex );
        const std::size_t index_bytes = index_count * sizeof( std::uint16_t );
        std::size_t first = (m_RingCursor + sizeof( TlVertex ) - 1) / sizeof( TlVertex );
        D3D11_MAP map = D3D11_MAP_WRITE_NO_OVERWRITE;
        if (first * sizeof( TlVertex ) + vertex_bytes + index_bytes > RING_BYTES)
        {
            first = 0;
            map = D3D11_MAP_WRITE_DISCARD;
        }

        D3D11_MAPPED_SUBRESOURCE mapped = {};
        if (FAILED( m_Context->Map( m_VertexBuffer.Get(), 0, map, 0, &mapped ) ))
        {
            m_RingCursor = RING_BYTES;
            return false;
        }
        const std::size_t index_at = first * sizeof( TlVertex ) + vertex_bytes;
        std::memcpy( static_cast<TlVertex *>(mapped.pData) + first, vertices, vertex_bytes );
        std::memcpy( static_cast<std::uint8_t *>(mapped.pData) + index_at, indices, index_bytes );
        m_Context->Unmap( m_VertexBuffer.Get(), 0 );

        base_vertex = static_cast<UINT>(first);
        first_index = static_cast<UINT>(index_at / sizeof( std::uint16_t ));
        m_RingCursor = index_at + index_bytes;
        return true;
    }

    // The draw constants at slot 0 of both shader stages.
    void Driver::BindDrawConstants()
    {
        if (m_ConstantRing)
        {
            m_Context->SetConstantRange( m_ConstantRing.Get(), m_ConstantFirst, sizeof( DrawConstants ) / 16 );
            return;
        }
        ID3D11Buffer * buffer = m_DrawConstants.Get();
        m_Context->VSSetConstantBuffers( 0, 1, &buffer );
        m_Context->PSSetConstantBuffers( 0, 1, &buffer );
    }

    void Driver::UploadDrawConstants(
        const void * data,
        std::size_t size
    )
    {
        if (size != sizeof( DrawConstants ))
            return; // never: every caller hands over a whole block

        // The block is the head (everything before the light arrays) and the first m_Extra / m_Rear entries of each array: the
        // shader reads no more of them, so only these are compared and written (a draw without lights moves 400 bytes, not 3216).
        const auto & constants = *static_cast<const DrawConstants *>(data);
        const std::size_t extra = static_cast<std::size_t>(std::clamp( constants.m_Extra[0], 0, MAX_CAR_LIGHTS ));
        const std::size_t rear = static_cast<std::size_t>(std::clamp( constants.m_Rear[0], 0, MAX_REAR_LIGHTS ));
        struct Region
        {
            std::size_t m_Offset;
            std::size_t m_Size;
        };
        const Region regions[6] = {
            { 0, offsetof( DrawConstants, m_ExtraColour ) },
            { offsetof( DrawConstants, m_ExtraColour ), extra * sizeof( constants.m_ExtraColour[0] ) },
            { offsetof( DrawConstants, m_ExtraViewToLight ), extra * sizeof( constants.m_ExtraViewToLight[0] ) },
            { offsetof( DrawConstants, m_RearLeft ), rear * sizeof( constants.m_RearLeft[0] ) },
            { offsetof( DrawConstants, m_RearRight ), rear * sizeof( constants.m_RearRight[0] ) },
            { offsetof( DrawConstants, m_RearViewToLight ), rear * sizeof( constants.m_RearViewToLight[0] ) } };
        const auto * source = static_cast<const std::uint8_t *>(data);
        auto * last = reinterpret_cast<std::uint8_t *>(&m_LastConstants);

        // Unchanged since the last upload: most batches of a frame share their state, only the texture differs.
        if (m_ConstantsValid)
        {
            bool same = true;
            for (const Region & region : regions)
                same = same && (region.m_Size == 0 || std::memcmp( last + region.m_Offset, source + region.m_Offset, region.m_Size ) == 0);
            if (same)
                return;
        }

        // The ring (Direct3D 11.1): the block behind the last one, no new buffer from the display driver per change. Blocks may
        // overlap the unused light arrays of the one before, no shader reads those.
        ID3D11Buffer * buffer = m_DrawConstants.Get();
        D3D11_MAP map = D3D11_MAP_WRITE_DISCARD;
        std::size_t offset = 0;
        if (m_ConstantRing)
        {
            buffer = m_ConstantRing.Get();
            if (m_ConstantCursor + sizeof( DrawConstants ) <= CONSTANT_RING_BYTES)
            {
                offset = m_ConstantCursor;
                map = D3D11_MAP_WRITE_NO_OVERWRITE;
            }
        }
        D3D11_MAPPED_SUBRESOURCE mapped = {};
        if (FAILED( m_Context->Map( buffer, 0, map, 0, &mapped ) ))
        {
            m_ConstantsValid = false;
            m_ConstantCursor = CONSTANT_RING_BYTES;
            return;
        }
        std::size_t end = 0;
        for (const Region & region : regions)
        {
            if (region.m_Size == 0)
                continue;
            std::memcpy( static_cast<std::uint8_t *>(mapped.pData) + offset + region.m_Offset, source + region.m_Offset, region.m_Size );
            std::memcpy( last + region.m_Offset, source + region.m_Offset, region.m_Size );
            end = std::max( end, region.m_Offset + region.m_Size );
        }
        m_Context->Unmap( buffer, 0 );
        m_ConstantFirst = static_cast<UINT>(offset / 16);
        m_ConstantCursor = offset + (end + 255) / 256 * 256; // a range starts at a multiple of 256 bytes
        m_ConstantsValid = true;
    }

    // True when nothing in the scene shader can throw a pixel of this draw away: no alpha test, or an alpha test that the texture
    // cannot fail. The alpha of a pixel is at least the product of the smallest texture alphas, the vertex alpha (all opaque) and
    // the texture factor alpha; the shore and far fade of the water change the alpha and stay out.
    bool Driver::CannotDiscard(
        const DrawConstants & constants
    ) const
    {
        const auto & render = m_D3D.m_Render;
        if (render[rs::ALPHATESTENABLE] == 0 || constants.m_Flags[2] == 8)
            return true;
        if (m_ConfigEarlyZ < 2 || constants.m_AlphaRef[1] > 0.0f || constants.m_AlphaRef[3] > 0.0f)
            return false;
        const std::int32_t func = constants.m_Flags[2];
        if (func != 5 && func != 7)
            return false;
        float least = static_cast<float>(render[rs::TEXTUREFACTOR] >> 24) / 255.0f;
        for (const Texture * texture : { m_Bound[0], m_Bound[1] })
            if (texture != nullptr)
                least *= static_cast<float>(texture->m_AlphaMin) / 255.0f;
        if (m_BatchVertices.empty() || !m_Bounds.m_Opaque)
            return false;
        const float reference = static_cast<float>(render[rs::ALPHAREF] & 0xFF);
        return least * 255.0f >= reference + 1.0f;
    }

    // The bounding sphere of the batch in view space, from the same vertex transform as the vertex shader (screen position and
    // rhw back to the camera space of the game). False when the vertices do not allow it (rhw 0, no projection yet).
    bool Driver::BatchViewSphere(
        float * centre,
        float & radius
    )
    {
        if (m_BatchSphere >= 0)
        {
            std::copy( m_BatchSphereAt, m_BatchSphereAt + 3, centre );
            radius = m_BatchSphereAt[3];
            return m_BatchSphere != 0;
        }
        m_BatchSphere = 0;
        if (m_BatchVertices.empty() || m_HeadProjection[0] == 0.0f || m_HeadProjection[1] == 0.0f)
            return false;

        float low[3] = {};
        float high[3] = {};
        if (!MeasureViewBox( m_BatchVertices.data(), m_BatchVertices.size(), m_HeadProjection.data(), low, high ))
            return false;
        float half = 0.0f;
        for (int axis = 0; axis < 3; ++axis)
        {
            centre[axis] = 0.5f * (low[axis] + high[axis]);
            const float extent = 0.5f * (high[axis] - low[axis]);
            half += extent * extent;
        }
        // A margin for a light matrix with a little scale and for float noise.
        radius = std::sqrt( half ) * 1.1f + 0.5f;
        std::copy( centre, centre + 3, m_BatchSphereAt );
        m_BatchSphereAt[3] = radius;
        m_BatchSphere = 1;
        return true;
    }

    bool Driver::WantsParticles( const void * system, bool & mark ) const
    {
        mark = m_ConfigSoftDistance > 0.0f;
        return !HidesGameGrass( system );
    }

    void Driver::OnParticleDraw(
        bool begin,
        const void * system
    )
    {
        // Batched draws of before (and of the particles themselves at the end) go out with their own mark.
        Flush();
        m_ParticleDraw = begin;
        if (begin)
            BeginSpriteLight( system );
        else
            ++m_ParticleSystems;
    }

    // Lines are one pixel wide at any resolution, while the game spaces them for 640x480 scaled up: the
    // damage gauge's gradient, drawn as stacked lines, falls apart into thin stripes (BUGS.md B18). The same
    // happens when the frame is rendered larger than the game's. Each line becomes a quad across its minor
    // axis, as wide as one pixel of 640x480.
    void Driver::WidenLines()
    {
        const float width = std::max( 1.0f, static_cast<float>(m_Height) / 480.0f );

        if (width <= 1.0f && m_ScaleX <= 1.0f && m_ScaleY <= 1.0f)
            return;

        const std::size_t lines = m_BatchIndices.size() / 2;

        if (lines * 4 > std::min<std::size_t>( RAW_VERTICES, 0xFFFF ) || lines * 6 > RAW_INDICES)
            return;

        // Wound so the game's cull mode keeps the quad: 2 removes clockwise, 3 counter-clockwise (y down).
        const std::uint32_t cull = m_D3D.m_Render[rs::CULLMODE];
        std::vector<TlVertex> vertices;
        std::vector<std::uint16_t> indices;
        vertices.reserve( lines * 4 );
        indices.reserve( lines * 6 );

        for (std::size_t i = 0; i < lines; ++i)
        {
            const TlVertex & a = m_BatchVertices[m_BatchIndices[i * 2]];
            const TlVertex & b = m_BatchVertices[m_BatchIndices[i * 2 + 1]];
            const bool flat = std::fabs( b.m_X - a.m_X ) >= std::fabs( b.m_Y - a.m_Y );
            const float dx = flat ? 0.0f : 0.5f * width;
            const float dy = flat ? 0.5f * width : 0.0f;

            const auto base = static_cast<std::uint16_t>(vertices.size());
            TlVertex corner = a;
            corner.m_X -= dx;
            corner.m_Y -= dy;
            vertices.push_back( corner );
            corner.m_X += 2.0f * dx;
            corner.m_Y += 2.0f * dy;
            vertices.push_back( corner );
            corner = b;
            corner.m_X -= dx;
            corner.m_Y -= dy;
            vertices.push_back( corner );
            corner.m_X += 2.0f * dx;
            corner.m_Y += 2.0f * dy;
            vertices.push_back( corner );

            const TlVertex * v = &vertices[base];
            const float winding = (v[1].m_X - v[0].m_X) * (v[2].m_Y - v[0].m_Y) - (v[1].m_Y - v[0].m_Y) * (v[2].m_X - v[0].m_X);
            const bool reverse = (cull == 2 && winding > 0.0f) || (cull == 3 && winding < 0.0f);

            static constexpr int ORDER[2][6] = { { 0, 1, 2, 2, 1, 3 }, { 0, 2, 1, 2, 3, 1 } };

            for (const int k : ORDER[reverse ? 1 : 0])
                indices.push_back( static_cast<std::uint16_t>(base + k) );
        }

        m_BatchVertices.assign( vertices.begin(), vertices.end() );
        m_BatchIndices.assign( indices.begin(), indices.end() );
        m_BatchPrimitive = Primitive::TRIANGLES;
    }

    // B40: menu pictures drawn mirrored get texture coordinates half a texel off along the mirrored axis (measured: plain
    // u 187.0 … 251.0, mirrored 250.5 … 186.5). Point sampled at three times the menu size the last render pixel then hits
    // the texel next to the picture in the game's atlas (transparent there: a line of the background shows). A quad whose
    // coordinate falls along an axis and sits on .5 texels there is shifted by +0.5 texel, as the plain one (251 … 187).
    void Driver::MenuFlipFix()
    {
        constexpr std::uintptr_t FRONT_END = 0x0065B928; // src/game/addresses.h
        if (m_BatchPrimitive != Primitive::TRIANGLES || *reinterpret_cast<const std::uint32_t *>(FRONT_END) == 0)
            return;
        const Texture * texture = m_Bound[0] != nullptr ? m_Bound[0] : m_Bound[1];
        if (texture == nullptr || texture->m_Width <= 0 || texture->m_Height <= 0)
            return;
        const auto & stage = m_D3D.m_Stage[static_cast<std::size_t>(texture->m_Stage)];
        if (stage[tss::MAGFILTER] != 1 || stage[tss::MINFILTER] != 1)
            return;

        // The menu sends each picture as two triangles (six corners, measured). Each triangle is checked alone: right angled and
        // axis aligned, every corner on the low or high edge of the axis, the same coordinate along an edge. Corners shared by
        // two triangles are shifted once.
        const std::size_t count = m_BatchVertices.size();
        if (m_BatchIndices.size() % 3 != 0)
            return;
        const float size[2] = { static_cast<float>(texture->m_Width), static_cast<float>(texture->m_Height) };
        m_MenuFlipMarks.assign( count, 0 );
        unsigned fixed = 0;
        for (std::size_t t = 0; t + 2 < m_BatchIndices.size(); t += 3)
        {
            const std::size_t index[3] = { m_BatchIndices[t], m_BatchIndices[t + 1], m_BatchIndices[t + 2] };
            if (index[0] >= count || index[1] >= count || index[2] >= count)
                return;
            for (int axis = 0; axis < 2; ++axis)
            {
                const auto position = [axis]( const TlVertex & p ) { return axis == 0 ? p.m_X : p.m_Y; };
                const auto coord = [axis]( const TlVertex & p ) { return axis == 0 ? p.m_U0 : p.m_V0; };
                float low = 1e30f, high = -1e30f;
                for (const std::size_t i : index)
                {
                    low = std::min( low, position( m_BatchVertices[i] ) );
                    high = std::max( high, position( m_BatchVertices[i] ) );
                }
                if (high - low < 1.0f)
                    continue;
                float at_low = 0.0f, at_high = 0.0f;
                bool seen_low = false, seen_high = false, aligned = true, half = true;
                for (const std::size_t i : index)
                {
                    const float p = position( m_BatchVertices[i] );
                    const float c = coord( m_BatchVertices[i] );
                    const float texels = c * size[axis];
                    half = half && std::fabs( texels - std::floor( texels ) - 0.5f ) < 0.01f;
                    const bool on_low = std::fabs( p - low ) < 0.05f;
                    if (!on_low && std::fabs( p - high ) >= 0.05f)
                    {
                        aligned = false;
                        break;
                    }
                    float & edge = on_low ? at_low : at_high;
                    bool & seen = on_low ? seen_low : seen_high;
                    if (seen && std::fabs( edge - c ) * size[axis] > 0.01f)
                    {
                        aligned = false;
                        break;
                    }
                    edge = c;
                    seen = true;
                }
                // Pictures drawn as polygons (lower main menu oval: three triangles cut to the oval, corners inside the picture) are
                // checked by their linear mapping instead: mirrored at the original size the coordinate falls one texel per game
                // pixel along the axis, stays the same across it, and coordinate + position sits on half a texel (measured
                // 250.5 + 320.01; plain 187 - 256.01). Also for triangles with a single corner on the far edge, which pass the edge
                // test but have no half texel there.
                const bool by_edges = aligned && half && seen_low && seen_high && at_low > at_high;
                bool clipped = false;
                if (!by_edges)
                {
                    const TlVertex & a = m_BatchVertices[index[0]];
                    const TlVertex & b = m_BatchVertices[index[1]];
                    const TlVertex & c = m_BatchVertices[index[2]];
                    const float along[3] = { position( a ), position( b ), position( c ) };
                    const float across[3] = { axis == 0 ? a.m_Y : a.m_X, axis == 0 ? b.m_Y : b.m_X, axis == 0 ? c.m_Y : c.m_X };
                    const float texels[3] = { coord( a ) * size[axis], coord( b ) * size[axis], coord( c ) * size[axis] };
                    const float p1 = along[1] - along[0], q1 = across[1] - across[0], t1 = texels[1] - texels[0];
                    const float p2 = along[2] - along[0], q2 = across[2] - across[0], t2 = texels[2] - texels[0];
                    const float det = p1 * q2 - p2 * q1;
                    if (std::fabs( det ) > 1.0f)
                    {
                        const float per_along = (t1 * q2 - t2 * q1) / det;
                        const float per_across = (p1 * t2 - p2 * t1) / det;
                        const float sum = texels[0] + along[0];
                        clipped = std::fabs( per_along + 1.0f ) < 0.01f && std::fabs( per_across ) < 0.01f &&
                            std::fabs( sum - std::floor( sum ) - 0.5f ) < 0.1f;
                    }
                }
                if (clipped)
                {
                    for (const std::size_t i : index)
                        m_MenuFlipMarks[i] |= static_cast<std::uint8_t>(1u << axis);
                    ++fixed;
                    continue;
                }
                if (half && !aligned && m_MenuFlipSkips < 40)
                {
                    ++m_MenuFlipSkips;
                    const TlVertex & a = m_BatchVertices[index[0]];
                    const TlVertex & b = m_BatchVertices[index[1]];
                    const TlVertex & c = m_BatchVertices[index[2]];
                    Log( "MenuFlipFix: triangle left out (not axis aligned), texture %08X axis %d: (%.3f %.3f %.3f) (%.3f %.3f %.3f) "
                        "(%.3f %.3f %.3f)", texture->m_Hash, axis, a.m_X, a.m_Y, coord( a ) * size[axis], b.m_X, b.m_Y, coord( b ) * size[axis], c.m_X,
                        c.m_Y, coord( c ) * size[axis] );
                }
                if (!aligned || !half || !seen_low || !seen_high || at_low <= at_high)
                    continue;
                for (const std::size_t i : index)
                    m_MenuFlipMarks[i] |= static_cast<std::uint8_t>(1u << axis);
                ++fixed;
            }
        }
        if (fixed == 0)
            return;
        for (std::size_t i = 0; i < count; ++i)
        {
            if (m_MenuFlipMarks[i] & 1u)
                m_BatchVertices[i].m_U0 += 0.5f / size[0];
            if (m_MenuFlipMarks[i] & 2u)
                m_BatchVertices[i].m_V0 += 0.5f / size[1];
        }
        const unsigned before = m_MenuFlipFixed;
        m_MenuFlipFixed += fixed;
        for (unsigned mark = 1; mark <= m_MenuFlipFixed && mark <= 100000u; mark *= 10)
            if (before < mark)
            {
                Log( "MenuFlipFix: %u mirrored menu triangles shifted by half a texel (texture %08X %dx%d)", m_MenuFlipFixed, texture->m_Hash,
                    texture->m_Width, texture->m_Height );
                break;
            }
    }

    // Log line for 'ReversedZ', the first few of a session: without that relation a draw has no finer depth than before.
    void Driver::NoteNearPlane()
    {
        const TlVertex & v = m_BatchVertices.front();
        const float gap = std::fabs( (1.0f - v.m_Z) - (m_DepthScale * v.m_Rhw - m_DepthOffset) );
        ++(gap <= 5e-7f ? m_NearFollow : m_NearOther);
        if (gap > 5e-7f)
            m_NearGapSum += gap;
        if (m_NearFollow + m_NearOther < 100000)
            return;
        ++m_NearLines;
        Log( "ReversedZ: near plane %.3f, far plane %.0f, %u of %u batches of the world take their depth from 1 / w (the others: mean gap %.2e)",
            m_ReflNear, m_DepthFar, m_NearFollow, m_NearFollow + m_NearOther, m_NearOther > 0 ? m_NearGapSum / m_NearOther : 0.0 );
        m_NearFollow = m_NearOther = 0;
        m_NearGapSum = 0.0;
    }

    void Driver::Flush()
    {
        if (m_BatchIndices.empty() || m_BatchVertices.empty() || !m_FrameView)
        {
            m_BatchVertices.clear();
            m_BatchIndices.clear();
            return;
        }

        FrameLog::Timer frame_timer( m_FrameLog, kTimerFlush );
        m_LayerThisDraw = ParticleLayerBatch();
        // A part of a car that is gone (LfspPartShares).
        if (m_PartShare <= 0.0f)
        {
            m_BatchVertices.clear();
            m_BatchIndices.clear();
            m_BatchPrimitive = Primitive::NONE;
            return;
        }
        // B42: glass of a car waits for the end of the car.
        if (CarGlassKeep())
            return;
        GaugeBatch();

        if (m_BatchPrimitive == Primitive::LINES)
            WidenLines();

        if (m_ConfigMenuFlipFix)
            MenuFlipFix();

        if (m_ConfigMenuSpriteMeasure)
            MenuSpriteMeasure();

        const std::size_t probe_first = m_ProbeHits.size();
        m_ProbeFirst = probe_first;
        if (m_ProbeOn)
        {
            ProbeBatch();
        }

        // The game's own shine layer on a window that has the own reflection ('[CarReflections] GlassGameShine').
        if (CarGameShineBatch())
        {
            if (m_ProbeHits.size() > probe_first)
                m_ProbeHits[probe_first].m_CarOutcome = "the game's shine layer on a window (GlassGameShine)";
            m_BatchVertices.clear();
            m_BatchIndices.clear();
            m_BatchPrimitive = Primitive::NONE;
            return;
        }

        // Blending while writing depth, see '[Dx11] AlphaEdgeFix'.
        const auto & render = m_D3D.m_Render;

        if (m_PrecipMark != 0)
            PrecipMeasureBatch();

        // Water reflections (B15): the game's baked reflections are the alpha blended draws of queue list 1.
        const bool reflections = m_ConfigReflections && m_QueueList > 0 && m_MirrorVs && m_ReflCompositePs &&
            m_BatchPrimitive == Primitive::TRIANGLES;
        // Baked reflections are listed by texture; most come in queue list 1, some (AE995C5F) in list 3.
        if (reflections && m_ConfigRemoveBaked && render[rs::ALPHABLENDENABLE] != 0 && IsBakedTexture())
        {
            m_BatchVertices.clear();
            m_BatchIndices.clear();
            m_BatchPrimitive = Primitive::NONE;
            return;
        }

        // The painted shadows of the track ('[SunShadows] NewLight' 1) are baked light too.
        if (m_TrackLitBatch == 2 && (m_NightLamps ? m_NightWhole && m_NightWholeShare >= 1.0f : m_ConfigSunNewLight >= 1.0f) && TrackLightReady())
        {
            m_BatchVertices.clear();
            m_BatchIndices.clear();
            m_BatchPrimitive = Primitive::NONE;
            return;
        }

        const bool water = reflections && IsWaterTexture();
        // '[Water] WaterEvenColour': the game lights the water near the player brighter than further out (a circle
        // around the car). All water vertices get one colour, the running mean of the water drawn so far.
        // Mode 2 (B33): not the mean but the ground level, the mean of the darkest quarter. At dusk and night the circle is
        // the car's own light; the mean then lit all the water brighter than the shore next to it, whose vertices keep the
        // game's colours, and the edge between them stood out.
        if (water && m_ConfigWaterEvenColour && !m_BatchVertices.empty())
        {
            double sum[3] = {};
            double n = 0.0;
            if (m_ConfigWaterEvenColour == 2)
            {
                std::vector<std::pair<std::uint32_t, std::uint32_t>> order; // brightness, colour
                order.reserve( m_BatchVertices.size() );
                for (const TlVertex & v : m_BatchVertices)
                    order.emplace_back( ((v.m_Diffuse >> 16) & 0xFF) * 2 + ((v.m_Diffuse >> 8) & 0xFF) * 5 + (v.m_Diffuse & 0xFF), v.m_Diffuse );
                const std::size_t take = std::max<std::size_t>( 1, order.size() / 4 );
                std::nth_element( order.begin(), order.begin() + static_cast<std::ptrdiff_t>(take - 1), order.end() );
                for (std::size_t i = 0; i < take; ++i)
                    for (int c = 0; c < 3; ++c)
                        sum[c] += (order[i].second >> (16 - c * 8)) & 0xFF;
                n = static_cast<double>(take);
            }
            else
            {
                for (const TlVertex & v : m_BatchVertices)
                    for (int c = 0; c < 3; ++c)
                        sum[c] += (v.m_Diffuse >> (16 - c * 8)) & 0xFF;
                n = static_cast<double>(m_BatchVertices.size());
            }
            for (int c = 0; c < 3; ++c)
                m_WaterColour[c] = m_WaterColour[c] < 0.0f ? static_cast<float>(sum[c] / n)
                    : m_WaterColour[c] * 0.98f + static_cast<float>(sum[c] / n) * 0.02f;
            const std::uint32_t rgb = (static_cast<std::uint32_t>(std::lround( m_WaterColour[0] )) << 16) |
                (static_cast<std::uint32_t>(std::lround( m_WaterColour[1] )) << 8) | static_cast<std::uint32_t>(std::lround( m_WaterColour[2] ));
            for (TlVertex & v : m_BatchVertices)
                v.m_Diffuse = (v.m_Diffuse & 0xFF000000u) | rgb;
        }

        // From here on the vertices stay as they are until the batch is drawn.
        m_Bounds = MeasureBatch( m_BatchVertices.data(), m_BatchVertices.size() );
        if (m_ReversedZ && m_QueueList > 0 && m_NearLines < 5)
            NoteNearPlane();
        m_BatchSphere = -1;

        // The plane is fitted to the water itself; the far sea of some tracks is not flat (B15, jumps).
        if (water && !IsFarWaterTexture())
        {
            constexpr std::size_t MAX_WATER = 3 * 8192;
            for (std::size_t i = 0; i + 2 < m_BatchIndices.size() && m_ReflWater.size() + 3 <= MAX_WATER; i += 3)
            {
                bool valid = true;
                std::array<std::array<float, 3>, 3> corners = {};
                for (std::size_t k = 0; k < 3; ++k)
                {
                    const TlVertex & v = m_BatchVertices[m_BatchIndices[i + k]];
                    valid = valid && v.m_Rhw > 0.0f && v.m_Rhw < 1e30f;
                    corners[k] = { v.m_X, v.m_Y, valid ? 1.0f / v.m_Rhw : 0.0f };
                }
                if (valid)
                {
                    m_ReflWater.insert( m_ReflWater.end(), corners.begin(), corners.end() );
                    m_ReflWaterHash.push_back( m_Bound[0] != nullptr ? m_Bound[0]->m_Hash : 0 );
                }
            }
        }

        // Kept for the mirrored pass: depth tested, opaque or normally blended (no additive lights, no water).
        // Not the skid marks: flat on the road they hardly show in the mirror, but after a while there are
        // a hundred thousand triangles of them, copied and drawn once more each frame.
        const std::uint32_t capture_source = render[rs::SRCBLEND];
        const std::uint32_t capture_destination = render[rs::DESTBLEND];
        // Not kept in the rear view mirror with '[Water] ReflectionMirrorView' 0, it gets no reflection.
        // '[Water] ReflectionLights' (9.14a): additive lights (SrcAlpha or One onto One) too, mirrored into a target of their own.
        const bool capture_light = m_ConfigReflectionLights != 0 && render[rs::ALPHABLENDENABLE] != 0 &&
            (capture_source == 5 || capture_source == 2) && capture_destination == 2;
        m_ReflCapture = reflections && !water && !m_SkidDraw && render[rs::ZENABLE] != 0 && (m_ConfigReflectionMirrorView != 0 || m_ReflViewIsMain) &&
            (render[rs::ALPHABLENDENABLE] == 0 || capture_source == 12 || (capture_source == 5 && capture_destination == 6) || capture_light);

        // The sky comes before the first queue run of the frame (list 0); kept as well and put in front of
        // every reflection of the frame, so water reflecting the sky is not left empty.
        if (m_ReflSkyPhase && m_ConfigReflections && m_QueueList == 0 && m_MirrorVs && m_ReflCompositePs &&
            m_BatchPrimitive == Primitive::TRIANGLES &&
            (render[rs::ALPHABLENDENABLE] == 0 || capture_source == 12 || (capture_source == 5 && capture_destination == 6)))
            m_ReflCapture = true;
        // Only with alpha test on, as the world is drawn. Without it the front end writes depth
        // with fully transparent quads on purpose, the profile list is masked that way (B10).
        const bool edge_candidate = (m_ConfigAlphaEdgeFix || m_ConfigAlphaToCoverage) && m_BatchPrimitive == Primitive::TRIANGLES &&
            render[rs::ALPHABLENDENABLE] != 0 && render[rs::ALPHATESTENABLE] != 0 && render[rs::ZENABLE] != 0 &&
            render[rs::ZWRITEENABLE] != 0 && !m_TrackBeam && BatchTranslucent();
        // Alpha to coverage (AlphaEdgeFix = 3) is for the alpha tested world of a race only. Menus and the HUD (front end, depth
        // func ALWAYS, screen space vertices) are half transparent gradients and glyph edges: eight coverage steps make bands and
        // stairs there. Those draws keep the two pass fix, as they have with AlphaEdgeFix = 1.
        bool coverage_world = false;
        if (edge_candidate && m_ConfigAlphaToCoverage)
        {
            const float rhw_min = m_Bounds.m_Rhw[0];
            coverage_world = *reinterpret_cast<const std::int32_t *>(0x0065B928) == 0 && render[rs::ZFUNC] != 8 && rhw_min < 0.999f;
            // Only real cut outs: the alpha of water edges, shadows, smoke and glass is a gradient and the coverage of eight samples
            // would turn it into bands. A fade through the vertex colour is a gradient as well.
            float mid = 0.0f;
            for (const Texture * texture : { m_Bound[0], m_Bound[1] })
                if (texture != nullptr && texture->m_Translucent)
                    mid = std::max( mid, texture->m_AlphaMid );
            const bool vertex_fade = !m_Bounds.m_Opaque;
            const bool gradient = mid > m_ConfigCoverageMid || vertex_fade || IsWaterTexture() ||
                (m_Bound[0] != nullptr && std::find( m_ConfigShoreTextures.begin(), m_ConfigShoreTextures.end(), m_Bound[0]->m_Hash ) != m_ConfigShoreTextures.end());
            const bool menu = !coverage_world;
            coverage_world = coverage_world && !gradient;
            // One line per texture, the first 80: the decision and why.
            static std::set<std::uint32_t> coverage_seen;
            const std::uint32_t texture_hash = m_Bound[0] != nullptr ? static_cast<std::uint32_t>(m_Bound[0]->m_Hash) : 0u;
            if (coverage_seen.size() < 80 && coverage_seen.insert( texture_hash ).second)
                Log( "AlphaEdgeFix 3: texture %08X -> %s (%s, alpha 32..224 share %.3f of limit %.2f, vertex alpha %s, water %d, front end %d, zfunc %u, rhw min %g, %u vertices)",
                    texture_hash, coverage_world ? "alpha to coverage" : "two pass", menu ? "menu/HUD" : gradient ? "gradient" : "cut out", mid,
                    m_ConfigCoverageMid, vertex_fade ? "fades" : "opaque", IsWaterTexture() ? 1 : 0,
                    *reinterpret_cast<const std::int32_t *>(0x0065B928) != 0 ? 1 : 0, static_cast<unsigned>(render[rs::ZFUNC]), rhw_min,
                    static_cast<unsigned>(m_BatchVertices.size()) );
        }
        const bool edge_split = edge_candidate && (!m_ConfigAlphaToCoverage || !coverage_world);

        CarSkyNoteBatch(); // B36: the band and the flat colour of the sky, for the car reflections

        m_EdgePass = edge_split ? 1 : (edge_candidate ? 3 : 0);

        ApplyPipeline();

        if (m_ReflCapture)
        {
            m_ReflCapture = false;
            if (m_PartShare >= 0.5f)
                CaptureMirrorBatch();
        }

        // Car reflections draw a car part batch once more from a ring of their own (CarReflBatch).
        const bool car_reflection = m_CarLodMask != 0 && m_ConfigCarRefl > 0;
        UINT base_vertex = 0;
        UINT first_index = 0;
        if (!UploadRing( m_BatchVertices.data(), m_BatchVertices.size(), m_BatchIndices.data(), m_BatchIndices.size(), base_vertex, first_index ))
        {
            m_BatchVertices.clear();
            m_BatchIndices.clear();
            m_BatchPrimitive = Primitive::NONE;
            return;
        }
        const UINT index_count = static_cast<UINT>(m_BatchIndices.size());

        D3D11_PRIMITIVE_TOPOLOGY topology = D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST;

        if (m_BatchPrimitive == Primitive::LINES)
        {
            topology = D3D11_PRIMITIVE_TOPOLOGY_LINELIST;
        }
        else if (m_BatchPrimitive == Primitive::POINTS)
        {
            topology = D3D11_PRIMITIVE_TOPOLOGY_POINTLIST;
        }

        ++m_FrameLog.Counts().m_Batches;
        m_FrameLog.Counts().m_Vertices += static_cast<std::uint32_t>(m_BatchVertices.size());
        m_Context->IASetPrimitiveTopology( topology );
        ++m_FrameLog.Counts().m_SceneDraws;
        GpuContext()->DrawIndexed( index_count, first_index, static_cast<INT>(base_vertex) );

        if (edge_split)
        {
            m_EdgePass = 2;
            ApplyPipeline();
            ++m_FrameLog.Counts().m_SceneDraws;
            GpuContext()->DrawIndexed( index_count, first_index, static_cast<INT>(base_vertex) );
        }

        // Water reflections (B15): the water part of a shore texture (alpha below the edge reference) joins the
        // water mask, drawn again without colour; the edge pass 2 of the shader keeps only that part.
        if (m_ConfigReflections && m_QueueList > 0 && m_MirrorVs && m_ReflCompositePs && m_BatchPrimitive == Primitive::TRIANGLES &&
            render[rs::ZENABLE] != 0 && m_Bound[0] != nullptr &&
            std::find( m_ConfigShoreTextures.begin(), m_ConfigShoreTextures.end(), m_Bound[0]->m_Hash ) != m_ConfigShoreTextures.end())
        {
            // The whole shore joins the mask; how much it mirrors comes from its transparency (weight target),
            // so the reflection fades in with the shore instead of starting at a hard line.
            m_ShorePass = true;
            m_EdgePass = m_ReflWeightRtv ? 0 : 2;
            ++m_ReflShoreDraws;
            ApplyPipeline();
            ++m_FrameLog.Counts().m_SceneDraws;
            GpuContext()->DrawIndexed( index_count, first_index, static_cast<INT>(base_vertex) );
            m_ShorePass = false;

            if (m_ReflWeightRtv && m_ReflWeightBlend)
            {
                ID3D11RenderTargetView * weight = m_ReflWeightRtv.Get();
                m_Context->OMSetRenderTargets( 1, &weight, nullptr );
                const float factor[4] = {};
                m_Context->OMSetBlendState( m_ReflWeightBlend.Get(), factor, 0xFFFFFFFF );
                GpuContext()->DrawIndexed( index_count, first_index, static_cast<INT>(base_vertex) );
                ID3D11RenderTargetView * frame = m_FrameView.Get();
                m_Context->OMSetRenderTargets( 1, &frame, m_DepthView.Get() );
            }
        }

        // '[Dx11] ForceTwoSided', the faces the game culls, pushed back.
        const std::uint32_t game_cull = render[rs::CULLMODE];

        // Opaque textures only. Cut out shapes such as signs come with their own back face,
        // whose cut is a little smaller, so the mirrored front would show as a coloured rim.
        const bool cut_out = (m_Bound[0] != nullptr && m_Bound[0]->m_Translucent) || (m_Bound[1] != nullptr && m_Bound[1]->m_Translucent);

        if (m_ConfigForceTwoSided && !cut_out && m_BatchPrimitive == Primitive::TRIANGLES && (game_cull == 2 || game_cull == 3))
        {
            m_BackPass = true;
            m_EdgePass = 0;
            ApplyPipeline();
            ++m_FrameLog.Counts().m_SceneDraws;
            GpuContext()->DrawIndexed( index_count, first_index, static_cast<INT>(base_vertex) );
            m_BackPass = false;
        }

        m_EdgePass = 0;

        // Car reflections (PLAN.md 9.12b): body parts of R3DCarLOD::Draw once more, with the reflection.
        if (car_reflection)
        {
            m_CarReflOutcome = "left out (no reason noted)";
            m_CarReflGlassRefLast = 0.0f;
            CarReflBatch();
            // B36: what became of the draw under the probe.
            if (m_ProbeHits.size() > probe_first)
            {
                m_ProbeHits[probe_first].m_CarOutcome = m_CarReflOutcome;
                m_ProbeHits[probe_first].m_CarGlassRef = m_CarReflGlassRefLast;
            }
        }

        m_BatchVertices.clear();
        m_BatchIndices.clear();
        m_BatchPrimitive = Primitive::NONE;
    }

    bool Driver::BatchTranslucent() const
    {
        if (m_Bound[0] != nullptr && m_Bound[0]->m_Translucent)
            return true;
        if (m_Bound[1] != nullptr && m_Bound[1]->m_Translucent)
            return true;

        // Faded geometry carries its alpha in the vertex colour.
        return !m_Bounds.m_Opaque;
    }
}
