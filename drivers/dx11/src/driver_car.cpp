// driver_car.cpp – Car drawing: car LOD draws, car parts, glass, depth bias.
// Part of the Driver class (driver.h); shared helpers are in driver_internal.h.

#include "driver_internal.h"

namespace dx11z
{
    // Without the part hook LFSP is not asked: it then takes the parts out of the geometry itself.
    int Driver::AskPartShares(
        const void * layer,
        LfspPartShare (&shares)[4]
    )
    {
        static LfspExport<LfspPartSharesFn> shares_export( "LfspPartShares" );
        LfspPartSharesFn shares_fn = nullptr;
        if (!m_CarPartHooked || layer == nullptr)
            return 0;
        if (shares_export.Get( shares_fn ))
            Log( "Car parts that fade: LFSP export LfspPartShares %s", shares_fn != nullptr ? "found" : "not available" );
        return shares_fn != nullptr ? std::clamp( shares_fn( layer, shares, 4 ), 0, 4 ) : 0;
    }

    void Driver::SetPartShare(
        int part
    )
    {
        float share = 1.0f;
        for (int i = 0; i < m_PartShareCount; ++i)
            if (m_PartShares[i].part == part)
                share = m_PartShares[i].share;
        if (share == m_PartShare)
            return;
        Flush(); // the batch so far belongs to the part before
        m_PartShare = share;
    }

    // Samples of a pixel that the part covers. Without MSAA there is one: the part is there or not.
    UINT Driver::PartSampleMask() const
    {
        if (m_PartShare >= 1.0f)
            return 0xFFFFFFFFu;
        const float samples = std::clamp( m_PartShare, 0.0f, 1.0f ) * static_cast<float>(std::min<UINT>( m_Samples, 16 ));
        return (1u << static_cast<unsigned>(samples + 0.5f)) - 1u;
    }

    std::uint32_t Driver::BeginCarLodDraw(
        std::uint32_t mask,
        bool room,
        const void * object
    )
    {
        const std::uint32_t previous = m_CarLodMask;
        m_CarLodObject = object;
        // B42: draws so far belong to no car glass; the glass kept from here on is drawn at the end of this call.
        if (m_ConfigCarGlassLast)
        {
            Flush();
            m_GlassMarks.push_back( m_GlassDraws.size() );
        }
        // B39: car parts for 'CarDepthBias', menu rooms left out.
        m_CarDepthDraw = !room;
        m_CarDepthPass = mask;
        m_CarDepthPart = -1;
        m_PartShareCount = room ? 0 : AskPartShares( object, m_PartShares );
        GaugeBegin( room ? nullptr : object );

        if (m_ConfigCarRefl <= 0)
            return previous;

        // The draws so far are not of this pass; batches end at the edges of the call.
        Flush();
        CarReflDrawPending();
        m_CarReflGlassCount = 0;

        // A menu room is no car: no reflection on its walls, and the frame copy waits for the car so it shows the room.
        if (room)
        {
            if (!m_CarReflRoomLogged)
            {
                m_CarReflRoomLogged = true;
                Log( "Car reflections: menu room left out (pass %02X)", mask );
            }
            m_CarLodMask = 0;
            return previous;
        }

        ++m_CarReflLodCalls;
        m_CarLodMask = mask != 0 ? mask : 0x100;
        m_CarPartMatte = false;
        m_CarPartBody = false;
        m_CarPart = -1;

        // The camera of this view (the rear view mirror has its own), read like the water reflections do.
        float clip_of_view[16] = {};
        float view_of_clip[16] = {};
        float viewport[4] = {};
        m_CarReflCamera = ReadCamera( clip_of_view, view_of_clip, viewport );
        if (m_CarReflCamera)
        {
            std::memcpy( m_CarReflClipOfView.data(), clip_of_view, sizeof( clip_of_view ) );
            std::memcpy( m_CarReflViewOfClip.data(), view_of_clip, sizeof( view_of_clip ) );
            std::memcpy( m_CarReflViewport.data(), viewport, sizeof( viewport ) );
        }

        // B50: up of the world (y) in view space for the snow on the cars. View space = (right, up, -forward) of the world
        // camera (9.14b, as CarFlowTrackFor), so world y in view space is (right.y, up.y, -forward.y). A failed read keeps
        // the value of the same frame; without one the snow falls back to the up of the part.
        {
            float rows[9] = {};
            float position[3] = {};
            if (ReadWorldCamera( rows, position ))
            {
                UpdateCarLampList( rows, position );
                const float up_world[3] = { rows[1], rows[4], -rows[7] };
                const float length = std::sqrt( up_world[0] * up_world[0] + up_world[1] * up_world[1] + up_world[2] * up_world[2] );
                if (length > 0.5f)
                {
                    for (int j = 0; j < 3; ++j)
                        m_CarWorldUp[j] = up_world[j] / length;
                    m_CarWorldUpValid = true;
                    m_CarWorldUpFlip = m_FlipCount;
                }
            }
            else if (m_CarWorldUpFlip != m_FlipCount)
                m_CarWorldUpValid = false;
        }

        // B36: the sky by direction: the axes of this view, and the panorama when the sky has changed.
        if (m_ConfigCarReflSky != 0 && m_ConfigCarReflSkyPanorama != 0)
        {
            float position[3] = {};
            m_CarSkyRowsValid = ReadWorldCamera( m_CarSkyRows, position );
            CarSkyBuildPanorama();
        }

        // What is reflected: the frame as it is before the first car part of the frame, the world without the cars.
        if (m_CarReflCopyFlip != m_FlipCount)
        {
            m_CarReflCopyFlip = m_FlipCount;
            // Every N frames only: the paint is no perfect mirror (Blur), the copy of the frame before looks nearly the same.
            if (m_ConfigCarReflInterval <= 1 || !m_CarReflSourceValid || m_FlipCount % static_cast<std::uint64_t>(m_ConfigCarReflInterval) == 0)
            {
                m_CarReflSourceValid = CopyCarReflSource();
                // The shared blur chain from the full size frame (the resolve of a half size copy, else level 0 of the copy).
                if (m_ConfigCarReflBlurChain > 0)
                    m_BlurChainValid = m_CarReflSourceValid &&
                        BuildBlurChain( m_CarReflLevelOffset > 0.0f ? m_CarReflResolveView.Get() : m_CarReflSourceView.Get() );
            }
            ++m_CarReflFrames;
        }

        return previous;
    }

    void Driver::EndCarLodDraw(
        std::uint32_t previous
    )
    {
        SetPartShare( -1 );
        m_PartShareCount = 0;
        if (m_GaugeCar)
            Flush(); // the last batch may be instruments
        m_GaugeCar = false;
        m_GaugeDraw = 0;
        // B42: the glass of this call after all its other parts (before the reflections of the call).
        if (!m_GlassMarks.empty())
        {
            Flush();
            const std::size_t from = m_GlassMarks.back();
            m_GlassMarks.pop_back();
            CarGlassReplay( from );
        }
        m_CarDepthDraw = false;
        m_CarDepthPart = -1;
        if (m_ConfigCarRefl <= 0)
            return;

        Flush();
        // The reflections of the call, collected per state (9.13c): after all its parts, before anything drawn later.
        CarReflDrawPending();
        m_CarLodMask = previous;
        m_CarPartMatte = false;
        m_CarPartBody = false;
        m_CarPart = -1;
    }

    void Driver::OnCarPart(
        int part,
        int variant
    )
    {
        SetPartShare( part );
        // B42: the batch so far belongs to the part before (glass is kept by part).
        if ((m_ConfigCarGlassLast || m_GaugeCar) && m_CarDepthDraw)
            Flush();
        m_CarDepthPart = part >= 0 ? part << 8 | (variant & 0xFF) : -1;
        if (m_ConfigCarRefl <= 0 || m_CarLodMask == 0)
            return;

        bool matte = false;
        if (part >= 0)
            for (const std::uint32_t entry : m_ConfigCarReflMatte)
                matte = matte || ((entry >> 8) == static_cast<std::uint32_t>(part) &&
                    ((entry & 0xFF) == 0xFF || (entry & 0xFF) == static_cast<std::uint32_t>(variant)));

        // Each part of a pass once, to find the ones that should be matte.
        const std::uint32_t key = (m_CarLodMask & 0xFFF) << 16 | static_cast<std::uint32_t>(part & 0xFF) << 8 | static_cast<std::uint32_t>(variant & 0xFF);
        if (m_CarReflPartsSeen.insert( key ).second && m_CarReflPartsSeen.size() <= 400)
            Log( "Car reflections: pass %02X part %d/%d%s", m_CarLodMask, part, variant, matte ? " matte" : "" );

        // The batch so far belongs to the previous part; the body gets batches of its own to learn the paint textures,
        // each matte part too, for the log.
        const bool body = part == 1;
        const int id = part << 8 | (variant & 0xFF);
        // B34: glass and 'SkipParts' as well: in a batch with a neighbour they would count as whichever part came last.
        const auto listed = [part]( const std::vector<int> & list ) { return std::find( list.begin(), list.end(), part ) != list.end(); };
        const bool own = listed( m_ConfigCarReflGlassParts ) || listed( m_ConfigCarReflSkipParts );
        if (matte != m_CarPartMatte || body != m_CarPartBody || own != m_CarPartOwn || ((matte || own) && id != m_CarPart))
            Flush();
        m_CarPartMatte = matte;
        m_CarPartBody = body;
        m_CarPartOwn = own;
        m_CarPart = id;
    }

    // B42 (BUGS.md §34): the game draws a blended glass part (the rear window of the 356 is part 54) in the middle of the car
    // and writes its depth; parts behind it that come later fail the depth test, and the window shows the road. The glass
    // batches are kept here with their state and drawn by CarGlassReplay at the end of the R3DCarLOD::Draw call.
    bool Driver::CarGlassKeep()
    {
        if (!m_ConfigCarGlassLast || m_GlassReplay || !m_CarDepthDraw || m_GlassMarks.empty() || m_CarDepthPart < 0)
            return false;
        const auto & render = m_D3D.m_Render;
        if (render[rs::ALPHABLENDENABLE] == 0 || render[rs::ZENABLE] == 0 || render[rs::ZWRITEENABLE] == 0 ||
            m_BatchPrimitive != Primitive::TRIANGLES)
            return false;
        const int part = m_CarDepthPart >> 8;
        if (std::find( m_ConfigCarReflGlassParts.begin(), m_ConfigCarReflGlassParts.end(), part ) == m_ConfigCarReflGlassParts.end())
            return false;

        GlassDraw draw;
        draw.m_D3D = m_D3D;
        draw.m_Bound = m_Bound;
        draw.m_Primitive = m_BatchPrimitive;
        draw.m_Vertices.swap( m_BatchVertices );
        draw.m_Indices.swap( m_BatchIndices );
        draw.m_CarPart = m_CarPart;
        draw.m_DepthPart = m_CarDepthPart;
        draw.m_QueueList = m_QueueList;
        draw.m_Matte = m_CarPartMatte;
        draw.m_Body = m_CarPartBody;
        draw.m_Own = m_CarPartOwn;
        draw.m_PartShare = m_PartShare;
        m_GlassDraws.push_back( std::move( draw ) );
        m_BatchVertices.clear();
        m_BatchIndices.clear();
        m_BatchPrimitive = Primitive::NONE;
        ++m_GlassKept;

        const int key = static_cast<int>(m_CarDepthPass & 0xFF) << 16 | m_CarDepthPart;
        if (m_GlassLogged.size() < 40 && m_GlassLogged.insert( key ).second)
            Log( "Car glass last (B42): pass %02X part %d/%d drawn at the end of its car (texture %08X)", m_CarDepthPass & 0xFF,
                part, m_CarDepthPart & 0xFF, m_Bound[0] != nullptr ? static_cast<unsigned>(m_Bound[0]->m_Hash) : 0u );
        return true;
    }

    // '[CarReflections] GlassGameShine' (2026-12-25): the game draws every window twice with the same corners: the glass and
    // then its own shine layer (carcmn.fsh SPC3, in the garage FESH; Car Chrome in the options): a fixed picture of a sky,
    // white at the top, 17 to 44 % cover. With the own reflection on the same window the sky was there twice. True = this
    // batch was that layer and is done: left out, or for a key between 0 and 1 drawn here with less alpha.
    bool Driver::CarGameShineBatch()
    {
        if (m_CarGameShineDraw || m_ConfigCarReflGameShine >= 1.0f || m_ConfigCarRefl <= 0 || m_CarLodMask == 0 || !m_CarReflGlassQueued ||
            m_CarReflGlassCount == 0 || m_CarReflGlassCount != m_BatchVertices.size() || m_BatchPrimitive != Primitive::TRIANGLES)
            return false;
        const auto & render = m_D3D.m_Render;
        const Texture * texture = m_Bound[0];
        if (texture == nullptr || texture->m_GlassPage || texture->m_AlphaMid < 0.95f || render[rs::ALPHABLENDENABLE] == 0 ||
            render[rs::SRCBLEND] != 5 || render[rs::DESTBLEND] != 6)
            return false;
        const TlVertex & first = m_BatchVertices[0];
        if (m_CarReflGlassFirst[0] != first.m_X || m_CarReflGlassFirst[1] != first.m_Y || m_CarReflGlassFirst[2] != first.m_Z)
            return false;

        if (m_CarGameShineLogged.size() < 16 && m_CarGameShineLogged.insert( texture->m_Hash ).second)
            Log( "Car reflections: texture %08X %dx%d part %d/%d is the game's shine layer on a window, %.0f%% of it kept (GlassGameShine)",
                texture->m_Hash, texture->m_Width, texture->m_Height, m_CarPart >> 8, m_CarPart & 0xFF, m_ConfigCarReflGameShine * 100.0f );
        if (m_ConfigCarReflGameShine > 0.0f)
        {
            for (TlVertex & v : m_BatchVertices)
                v.m_Diffuse = (v.m_Diffuse & 0x00FFFFFFu) |
                    static_cast<std::uint32_t>(static_cast<float>(v.m_Diffuse >> 24) * m_ConfigCarReflGameShine + 0.5f) << 24;
            // The alpha test of the game (reference 10) would cut the thin parts of the fainter layer.
            const std::uint32_t alpha_ref = render[rs::ALPHAREF];
            m_D3D.m_Render[rs::ALPHAREF] = 0;
            InvalidatePipeline();
            m_CarGameShineDraw = true;
            Flush();
            m_CarGameShineDraw = false;
            m_D3D.m_Render[rs::ALPHAREF] = alpha_ref;
            InvalidatePipeline();
        }
        return true;
    }

    void Driver::CarGlassReplay(
        std::size_t from
    )
    {
        FrameLog::Scope frame_section( m_FrameLog, kFrameCars );
        if (from >= m_GlassDraws.size())
        {
            m_GlassDraws.resize( std::min( from, m_GlassDraws.size() ) );
            return;
        }

        const D3D7State d3d = m_D3D;
        const auto bound = m_Bound;
        const int car_part = m_CarPart;
        const int depth_part = m_CarDepthPart;
        const int queue_list = m_QueueList;
        const bool matte = m_CarPartMatte;
        const bool body = m_CarPartBody;
        const bool own = m_CarPartOwn;
        const float part_share = m_PartShare;

        m_GlassReplay = true;
        for (std::size_t i = from; i < m_GlassDraws.size(); ++i)
        {
            GlassDraw & draw = m_GlassDraws[i];
            m_D3D = draw.m_D3D;
            m_Bound = draw.m_Bound;
            m_CarPart = draw.m_CarPart;
            m_CarDepthPart = draw.m_DepthPart;
            m_QueueList = draw.m_QueueList;
            m_CarPartMatte = draw.m_Matte;
            m_CarPartBody = draw.m_Body;
            m_CarPartOwn = draw.m_Own;
            m_PartShare = draw.m_PartShare;
            m_BatchPrimitive = draw.m_Primitive;
            m_BatchVertices.swap( draw.m_Vertices );
            m_BatchIndices.swap( draw.m_Indices );
            InvalidatePipeline();
            Flush();
        }
        m_GlassReplay = false;

        m_D3D = d3d;
        m_Bound = bound;
        m_CarPart = car_part;
        m_CarDepthPart = depth_part;
        m_QueueList = queue_list;
        m_CarPartMatte = matte;
        m_CarPartBody = body;
        m_CarPartOwn = own;
        m_PartShare = part_share;
        InvalidatePipeline();
        m_GlassDraws.resize( from );
    }

    void Driver::NoteCarDepthBias(
        bool raw
    )
    {
        const auto units = static_cast<std::int32_t>(std::lround( m_DepthBias / DEPTH_BIAS_UNIT ));
        const std::uint64_t key = static_cast<std::uint64_t>(m_CarDepthPass & 0xFF) << 48 |
            static_cast<std::uint64_t>(static_cast<std::uint32_t>(m_CarDepthPart) & 0xFFFF) << 32 |
            static_cast<std::uint64_t>(static_cast<std::uint32_t>(units) & 0x7FFFFFFF) << 1 | (raw ? 1u : 0u);
        if (key == m_CarDepthLastKey)
            return;
        m_CarDepthLastKey = key;
        if (m_CarDepthLogged.size() >= 300 || !m_CarDepthLogged.insert( key ).second)
            return;
        Log( "Car depth bias: pass %02X part %d/%d bias %d%s (B39, CarDepthBias %.2f m)", m_CarDepthPass, m_CarDepthPart >= 0 ? m_CarDepthPart >> 8 : -1,
            m_CarDepthPart >= 0 ? m_CarDepthPart & 0xFF : -1, units, raw ? " raw draw, not applied" : "", m_ConfigCarDepthBias );
    }

    void Driver::NoteDepthBias(
        int kind,
        float game,
        float applied,
        const TlVertex & vertex
    )
    {
        if (m_DepthBiasLines >= 800 || !(vertex.m_Rhw > 0.0f && vertex.m_Rhw < 1e30f) || !(vertex.m_Z > 0.0f && vertex.m_Z < 1.0f))
            return;

        // The glow changes its bias every frame (1/d²): one entry per texture.
        const auto units = static_cast<std::int32_t>(std::lround( game / DEPTH_BIAS_UNIT ));
        const std::uint32_t hash = m_Bound[0] != nullptr ? m_Bound[0]->m_Hash : 0;
        const std::uint64_t key = static_cast<std::uint64_t>(kind & 0xFF) << 56 |
            static_cast<std::uint64_t>(static_cast<std::uint32_t>(kind == 3 ? 0 : units) & 0xFFFFFF) << 32 | hash;
        if (key != m_DepthBiasLastKey || m_DepthBiasLast == nullptr)
        {
            m_DepthBiasLastKey = key;
            m_DepthBiasLast = &m_DepthBiasStats[key];
        }

        // z = 1 - n / w: a change dz moves the point by dz * w / (1 - z) metres.
        const float w = 1.0f / vertex.m_Rhw;
        const float room = 1.0f - vertex.m_Z;
        const float shift = std::fabs( game ) * w / room;
        if (shift <= m_DepthBiasLast->m_Logged * 2.0f || shift < 0.001f)
            return;
        m_DepthBiasLast->m_Logged = shift;
        ++m_DepthBiasLines;

        static const char * const kinds[] = { "world", "car part", "skid", "lamp glow" };
        char part[24] = {};
        if (kind == 1 && m_CarDepthPart >= 0)
            std::snprintf( part, sizeof( part ), " part %d/%d", m_CarDepthPart >> 8, m_CarDepthPart & 0xFF );
        Log( "Depth bias shift (B39): %s%s texture %08X bias %d: %.3f m at %.1f m (near %.2f m), applied %.3f m (CarDepthBias %.2f, "
            "DepthBiasCap %.4f; cap 0.003 would allow %.3f m)", kinds[kind & 3], part, hash, units, shift, w, room * w,
            std::fabs( applied ) * w / room, m_ConfigCarDepthBias, m_ConfigDepthBiasCap, kind == 3 ? shift : std::min( shift, 0.003f * w ) );
    }
}
