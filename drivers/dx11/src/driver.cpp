// driver.cpp – Device, shaders, start up, release and the shared helpers.
// Part of the Driver class (driver.h); shared helpers are in driver_internal.h.

#include "driver_internal.h"

#include "shaders.h"

namespace dx11z
{
    std::vector<GamePatch> g_GamePatches;

    std::int64_t PerfNow()
    {
        LARGE_INTEGER now = {};
        ::QueryPerformanceCounter( &now );
        return now.QuadPart;
    }

    void RememberPatch(
        std::uintptr_t address
    )
    {
        std::uint32_t original = 0;
        std::memcpy( &original, reinterpret_cast<const void *>(address), sizeof( original ) );
        g_GamePatches.push_back( { address, original } );
    }

    namespace
    {
        using CompileFn = HRESULT( WINAPI * )(LPCVOID, SIZE_T, LPCSTR, const D3D_SHADER_MACRO *, ID3DInclude *, LPCSTR, LPCSTR, UINT, UINT,
            ID3DBlob **, ID3DBlob **);

        constexpr std::uint32_t ABOUT_SIGNATURE = 0x44334437;

        constexpr std::uint32_t DRIVER_VERSION = 0x6B;

        constexpr std::uint32_t TEXTURE_MEMORY = 512u * 1024u * 1024u;

        // Vendor class reported to the game, 0x10 is what dx7z returns for current cards.
        constexpr std::int32_t SUBTYPE = 0x10;

        constexpr std::int32_t DX_VERSION = 11;

        const char AUTHOR[] = "NFS5 Enhanced D3D11 THRASH driver by iArtorias";

        const char * FormatName(
            int format
        )
        {
            switch (format)
            {
            case formats::P4: return "P4";
            case formats::P8: return "P8";
            case formats::ARGB1555: return "ARGB1555";
            case formats::RGB565: return "RGB565";
            case formats::RGB888: return "RGB888";
            case formats::ARGB8888: return "ARGB8888";
            case formats::ARGB4444: return "ARGB4444";
            case formats::DXT1: return "DXT1";
            case formats::DXT3: return "DXT3";
            default: return "?";
            }
        }
    }

    [[nodiscard]] float AsFloat(
        std::uint32_t bits
    )
    {
        float value;
        std::memcpy( &value, &bits, sizeof( value ) );
        return value;
    }

    [[nodiscard]] std::uint32_t AsBits(
        float value
    )
    {
        std::uint32_t bits;
        std::memcpy( &bits, &value, sizeof( bits ) );
        return bits;
    }

    void ColorToFloat4(
        std::uint32_t color,
        float * out
    )
    {
        out[0] = static_cast<float>((color >> 16) & 0xFF) / 255.0f;
        out[1] = static_cast<float>((color >> 8) & 0xFF) / 255.0f;
        out[2] = static_cast<float>(color & 0xFF) / 255.0f;
        out[3] = static_cast<float>((color >> 24) & 0xFF) / 255.0f;
    }

    // D3DBLEND to D3D11, the alpha channel version maps colour factors to alpha ones.
    [[nodiscard]] D3D11_BLEND ToBlend(
        std::uint32_t blend,
        bool alpha
    )
    {
        switch (blend)
        {
            case 1:
                return D3D11_BLEND_ZERO;

            case 2:
                return D3D11_BLEND_ONE;

            case 3:
                return alpha ? D3D11_BLEND_SRC_ALPHA : D3D11_BLEND_SRC_COLOR;

            case 4:
                return alpha ? D3D11_BLEND_INV_SRC_ALPHA : D3D11_BLEND_INV_SRC_COLOR;

            case 5:
                return D3D11_BLEND_SRC_ALPHA;

            case 6:
                return D3D11_BLEND_INV_SRC_ALPHA;

            case 7:
                return D3D11_BLEND_DEST_ALPHA;

            case 8:
                return D3D11_BLEND_INV_DEST_ALPHA;

            case 9:
                return alpha ? D3D11_BLEND_DEST_ALPHA : D3D11_BLEND_DEST_COLOR;

            case 10:
                return alpha ? D3D11_BLEND_INV_DEST_ALPHA : D3D11_BLEND_INV_DEST_COLOR;

            case 11:
                return D3D11_BLEND_SRC_ALPHA_SAT;

            default:
                return D3D11_BLEND_ONE;
        }
    }

    [[nodiscard]] D3D11_TEXTURE_ADDRESS_MODE ToAddress(
        std::uint32_t mode
    )
    {
        switch (mode)
        {
            case 2:
                return D3D11_TEXTURE_ADDRESS_MIRROR;

            case 3:
                return D3D11_TEXTURE_ADDRESS_CLAMP;
            case 4:
                return D3D11_TEXTURE_ADDRESS_BORDER;

            default:
                return D3D11_TEXTURE_ADDRESS_WRAP;
        }
    }

    [[nodiscard]] D3D11_COMPARISON_FUNC ToCompare(
        std::uint32_t func
    )
    {
        if (func < 1 || func > 8)
        {
            return D3D11_COMPARISON_ALWAYS;
        }

        return static_cast<D3D11_COMPARISON_FUNC>(func);
    }

    [[nodiscard]] D3D11_STENCIL_OP ToStencilOp(
        std::uint32_t op
    )
    {
        if (op < 1 || op > 8)
        {
            return D3D11_STENCIL_OP_KEEP;
        }

        return static_cast<D3D11_STENCIL_OP>(op);
    }

    void ToRgb565(
        const std::uint8_t * source,
        std::uint32_t source_pitch,
        std::uint8_t * destination,
        std::uint32_t destination_pitch,
        int width,
        int height
    )
    {
        for (int y = 0; y < height; ++y)
        {
            const auto * in = reinterpret_cast<const std::uint32_t *>( source + static_cast<std::size_t>( y ) * source_pitch );
            auto * out = reinterpret_cast<std::uint16_t *>( destination + static_cast<std::size_t>( y ) * destination_pitch );
            for (int x = 0; x < width; ++x)
            {
                const std::uint32_t c = in[x];
                out[x] = static_cast<std::uint16_t>( ((c >> 8) & 0xF800) | ((c >> 5) & 0x07E0) | ((c >> 3) & 0x001F) );
            }
        }
    }

    // Frames of the movie player are packed 4:2:2 with 7 bit components, two pixels per 32 bit
    // word: byte 0 is V, byte 1 is U, byte 2 is Y of the second pixel and byte 3 is Y of the
    // first. This is the conversion of the game ['sub_56AD70', 'sub_592610'] with a full range
    // result: the ITU-R BT.601 factors, biases per channel and 2 * field - bias clamped.
    // The game repeats the color of a pair for both pixels. The color sits between the two
    // pixels of a pair, so each pixel takes three quarters of its own pair and one quarter of
    // the neighbor on its side, which removes the color blocks at edges.
    void FromMovieYuv(
        const std::uint8_t * source,
        std::uint32_t source_pitch,
        std::uint8_t * destination,
        std::uint32_t destination_pitch,
        int width,
        int height
    )
    {
        auto channel = [] ( int field, int bias )
        {
            return static_cast<std::uint32_t>(std::clamp( 2 * (field & 0x1FF) - bias, 0, 255 ));
        };

        const int pairs = width / 2;

        for (int y = 0; y < height; ++y)
        {
            const std::uint8_t * row = source + static_cast<std::size_t>( y ) * source_pitch;
            auto * out = reinterpret_cast<std::uint32_t *>( destination + static_cast<std::size_t>( y ) * destination_pitch );

            for (int pair = 0; pair < pairs; ++pair)
            {
                const std::uint8_t * in = row + pair * 4;
                const std::uint8_t * before = row + std::max( pair - 1, 0 ) * 4;
                const std::uint8_t * after = row + std::min( pair + 1, pairs - 1 ) * 4;
                const int luma[2] = { in[3] & 0x7F, in[2] & 0x7F };
                const std::uint8_t * neighbor[2] = { before, after };

                for (int k = 0; k < 2; ++k)
                {
                    const float v = 0.75f * static_cast<float>(in[0] & 0x7F) + 0.25f * static_cast<float>(neighbor[k][0] & 0x7F);
                    const float u = 0.75f * static_cast<float>(in[1] & 0x7F) + 0.25f * static_cast<float>(neighbor[k][1] & 0x7F);
                    const float fv = v - 64.0f + 0.5f;
                    const float fu = u - 64.0f + 0.5f;

                    const std::uint32_t r = channel( 89 + luma[k] + static_cast<int>(std::lrintf( fv * 1.402f )), 177 );
                    const std::uint32_t g = channel( 67 + luma[k] + static_cast<int>(std::lrintf( fu * -0.3441f )) + static_cast<int>(std::lrintf( fv * -0.7141f )), 133 );
                    const std::uint32_t b = channel( 113 + luma[k] + static_cast<int>(std::lrintf( fu * 1.772f )), 225 );
                    out[pair * 2 + k] = 0xFF000000u | (r << 16) | (g << 8) | b;
                }
            }
        }
    }

    // Counts the rows at the top and at the bottom of a movie frame that are black from edge
    // to edge, the letterbox some movies carry inside the frame. Returns 'false' for a frame
    // that is black all over, which says nothing about the bars.
    bool FindMovieBars(
        const std::uint8_t * source,
        std::uint32_t source_pitch,
        int width,
        int height,
        int & top,
        int & bottom
    )
    {
        constexpr int BLACK = 3;

        auto black = [&] ( int y )
        {
            const std::uint8_t * in = source + static_cast<std::size_t>( y ) * source_pitch;

            for (int x = 0; x + 1 < width; x += 2, in += 4)
            {
                if ((in[2] & 0x7F) > BLACK || (in[3] & 0x7F) > BLACK)
                    return false;
            }

            return true;
        };

        top = 0;
        bottom = 0;

        while (top < height && black( top ))
            ++top;

        if (top == height)
            return false;

        while (bottom < height - top && black( height - 1 - bottom ))
            ++bottom;

        return true;
    }

    void FromRgb565(
        const std::uint8_t * source,
        std::uint32_t source_pitch,
        std::uint8_t * destination,
        std::uint32_t destination_pitch,
        int width,
        int height
    )
    {
        for (int y = 0; y < height; ++y)
        {
            const auto * in = reinterpret_cast<const std::uint16_t *>( source + static_cast<std::size_t>( y ) * source_pitch );
            auto * out = reinterpret_cast<std::uint32_t *>( destination + static_cast<std::size_t>( y ) * destination_pitch );
            for (int x = 0; x < width; ++x)
            {
                const std::uint32_t v = in[x];
                const std::uint32_t r = (v >> 11) & 31;
                const std::uint32_t g = (v >> 5) & 63;
                const std::uint32_t b = v & 31;
                out[x] = 0xFF000000u | (((r << 3) | (r >> 2)) << 16) | (((g << 2) | (g >> 4)) << 8) | ((b << 3) | (b >> 2));
            }
        }
    }

    // Same spellings as the booleans of the ASI ('1', 'true', 'on', 'yes' and the opposites).
    bool ReadIniBool(
        const char * key,
        bool fallback,
        const std::string & ini
    )
    {
        char buffer[16] = {};
        ::GetPrivateProfileStringA( "Dx11", key, "", buffer, sizeof( buffer ), ini.c_str() );

        std::string value = buffer;
        value.erase( std::remove_if( value.begin(), value.end(), [] ( unsigned char ch ) { return std::isspace( ch ) != 0; } ), value.end() );
        std::transform( value.begin(), value.end(), value.begin(), [] ( unsigned char ch ) { return static_cast<char>(std::tolower( ch )); } );

        if (value == "1" || value == "true" || value == "on" || value == "yes")
            return true;

        if (value == "0" || value == "false" || value == "off" || value == "no")
            return false;

        return fallback;
    }

    SetForegroundWindowFn g_SetForegroundWindow = nullptr;

    SetActiveWindowFn g_SetActiveWindow = nullptr;

    // Replaces one import of a module, returns the previous target.
    void * PatchImport(
        HMODULE module,
        const char * dll,
        const char * name,
        void * replacement
    )
    {
        auto * base = reinterpret_cast<std::uint8_t *>(module);
        const auto * dos = reinterpret_cast<const IMAGE_DOS_HEADER *>(base);
        const auto * nt = reinterpret_cast<const IMAGE_NT_HEADERS *>(base + dos->e_lfanew);
        const IMAGE_DATA_DIRECTORY & directory = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT];

        if (directory.VirtualAddress == 0)
        {
            return nullptr;
        }

        for (auto * entry = reinterpret_cast<IMAGE_IMPORT_DESCRIPTOR *>(base + directory.VirtualAddress); entry->Name != 0; ++entry)
        {
            if (_stricmp( reinterpret_cast<const char *>(base + entry->Name), dll ) != 0 || entry->OriginalFirstThunk == 0)
                continue;

            auto * names = reinterpret_cast<IMAGE_THUNK_DATA *>(base + entry->OriginalFirstThunk);
            auto * slots = reinterpret_cast<IMAGE_THUNK_DATA *>(base + entry->FirstThunk);

            for (; names->u1.AddressOfData != 0; ++names, ++slots)
            {
                if (IMAGE_SNAP_BY_ORDINAL( names->u1.Ordinal ))
                    continue;

                const auto * by_name = reinterpret_cast<const IMAGE_IMPORT_BY_NAME *>(base + names->u1.AddressOfData);

                if (std::strcmp( reinterpret_cast<const char *>(by_name->Name), name ) != 0)
                    continue;

                DWORD protection = 0;
                RememberPatch( reinterpret_cast<std::uintptr_t>(&slots->u1.Function) );
                ::VirtualProtect( &slots->u1.Function, sizeof( slots->u1.Function ), PAGE_READWRITE, &protection );
                void * previous = reinterpret_cast<void *>(slots->u1.Function);
                slots->u1.Function = reinterpret_cast<std::uintptr_t>(replacement);
                ::VirtualProtect( &slots->u1.Function, sizeof( slots->u1.Function ), protection, &protection );
                return previous;
            }
        }

        return nullptr;
    }

    Driver & Driver::GetInstance()
    {
        static Driver * instance = new Driver();
        return *instance;
    }

    void Driver::Log(
        const char * format,
        ...
    )
    {
        if (m_LogPath.empty())
        {
            char path[MAX_PATH] = {};
            ::GetModuleFileNameA( g_Module, path, MAX_PATH );

            m_LogPath = path;

            const std::size_t dot = m_LogPath.find_last_of( '.' );

            if (dot != std::string::npos)
            {
                m_LogPath.resize( dot );
            }

            m_LogPath += ".log";

            // The log of the previous start stays as <name>.prev.log (B28: a restart overwrote the log of the race).
            const std::string previous = m_LogPath.substr( 0, m_LogPath.size() - 4 ) + ".prev.log";
            ::MoveFileExA( m_LogPath.c_str(), previous.c_str(), MOVEFILE_REPLACE_EXISTING );

            m_LogWriter.Open( m_LogPath );
        }

        char buffer[1024];
        va_list args;
        va_start( args, format );
        std::vsnprintf( buffer, sizeof( buffer ), format, args );
        va_end( args );

        ++m_FrameLog.Counts().m_LogLines;
        FrameLog::Timer log_timer( m_FrameLog, kTimerLog );
        m_LogWriter.Write( buffer );
    }

    // Text of several lines, one log line each (Log takes up to 1023 characters).
    void Driver::LogLines(
        const std::string & text
    )
    {
        for (std::size_t from = 0; from < text.size();)
        {
            std::size_t to = text.find( '\n', from );
            if (to == std::string::npos)
                to = text.size();
            Log( "%s", text.substr( from, to - from ).c_str() );
            from = to + 1;
        }
    }

    // Device and resources.

    bool Driver::CreateDevice()
    {
        if (m_Device)
            return true;

        const D3D_FEATURE_LEVEL levels[] = { D3D_FEATURE_LEVEL_11_0, D3D_FEATURE_LEVEL_10_1, D3D_FEATURE_LEVEL_10_0 };
        D3D_FEATURE_LEVEL obtained = {};
        HRESULT hr = ::D3D11CreateDevice( nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, D3D11_CREATE_DEVICE_BGRA_SUPPORT, levels,
            static_cast<UINT>(std::size( levels )), D3D11_SDK_VERSION, m_Device.Put(), &obtained, m_Context.Put() );

        if (FAILED( hr ))
        {
            Log( "D3D11CreateDevice failed %08lX", static_cast<unsigned long>(hr) );
            return false;
        }

        m_LogWriter.Start();
        if (!m_TextureContentsLoaded)
        {
            // Only once: the entries stay when the game makes a new device.
            m_TextureContentsLoaded = true;
            const bool loaded = m_TextureContents.Load( TextureCachePath() );
            Log( "Texture cache: %zu entries%s", m_TextureContents.Size(), loaded ? "" : " (no usable file yet)" );
        }
        Log( "D3D11 device created, feature level %04X", static_cast<unsigned>(obtained) );

        DecideHdr();
        if (!CreateShaders())
            return false;

        D3D11_BUFFER_DESC desc = {};
        desc.Usage = D3D11_USAGE_DYNAMIC;
        desc.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;

        // One buffer for both, see UploadRing.
        desc.ByteWidth = static_cast<UINT>(RING_BYTES);
        desc.BindFlags = D3D11_BIND_VERTEX_BUFFER | D3D11_BIND_INDEX_BUFFER;
        m_Device->CreateBuffer( &desc, nullptr, m_VertexBuffer.Put() );
        m_IndexBuffer = m_VertexBuffer;

        desc.ByteWidth = static_cast<UINT>(CAR_REFL_VERTICES * sizeof( CarReflVertex ));
        desc.BindFlags = D3D11_BIND_VERTEX_BUFFER;
        m_Device->CreateBuffer( &desc, nullptr, m_CarReflVertexBuffer.Put() );

        desc.ByteWidth = static_cast<UINT>(CAR_REFL_INDICES * sizeof( std::uint16_t ));
        desc.BindFlags = D3D11_BIND_INDEX_BUFFER;
        m_Device->CreateBuffer( &desc, nullptr, m_CarReflIndexBuffer.Put() );

        desc.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
        desc.ByteWidth = sizeof( DrawConstants );
        m_Device->CreateBuffer( &desc, nullptr, m_DrawConstants.Put() );
        CreateConstantRing();
        desc.ByteWidth = sizeof( PresentConstants );
        m_Device->CreateBuffer( &desc, nullptr, m_PresentConstants.Put() );
        desc.ByteWidth = sizeof( ClearConstants );
        m_Device->CreateBuffer( &desc, nullptr, m_ClearConstants.Put() );
        desc.ByteWidth = 528; // MirrorConstants of the scene shader, also the constants of the reflection composite (9.14b: 368, any angle: 432, sea waves: 528)
        m_Device->CreateBuffer( &desc, nullptr, m_MirrorConstants.Put() );
        desc.ByteWidth = 512; // CarReflectConstants (Paket B2: + g_CarDrop2, B50: + world up, B43: + front of the car, 15.3: + weather on the car, w5: + flow of the drops, 9.15b: + highlight, clearcoat, B36: + sky by direction, 15.3k: + least drop size, 15.3m: + far drops)
        m_Device->CreateBuffer( &desc, nullptr, m_CarReflConstants.Put() );
        desc.ByteWidth = 400; // CarLamps
        m_Device->CreateBuffer( &desc, nullptr, m_CarLampConstants.Put() );
        desc.ByteWidth = 1728; // AoConstants (shaders::AO; 9zd: + method, apply, fog, last camera, fog table; cars near the camera)
        m_Device->CreateBuffer( &desc, nullptr, m_AoConstants.Put() );

        D3D11_SAMPLER_DESC sampler = {};
        sampler.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR;
        sampler.AddressU = D3D11_TEXTURE_ADDRESS_CLAMP;
        sampler.AddressV = D3D11_TEXTURE_ADDRESS_CLAMP;
        sampler.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
        sampler.MaxLOD = D3D11_FLOAT32_MAX;
        m_Device->CreateSamplerState( &sampler, m_PresentSampler.Put() );
        sampler.Filter = D3D11_FILTER_MIN_MAG_MIP_POINT;
        m_Device->CreateSamplerState( &sampler, m_PointSampler.Put() );

        D3D11_BLEND_DESC blend = {};
        blend.RenderTarget[0].RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL;
        m_Device->CreateBlendState( &blend, m_OpaqueBlend.Put() );
        m_Device->CreateBlendState( &blend, m_ClearColorBlend.Put() );
        blend.RenderTarget[0].RenderTargetWriteMask = 0;
        m_Device->CreateBlendState( &blend, m_ClearDepthOnlyBlend.Put() );

        D3D11_RASTERIZER_DESC raster = {};
        raster.FillMode = D3D11_FILL_SOLID;
        raster.CullMode = D3D11_CULL_NONE;
        raster.DepthClipEnable = TRUE;
        m_Device->CreateRasterizerState( &raster, m_PlainRaster.Put() );

        D3D11_DEPTH_STENCIL_DESC depth = {};
        depth.DepthEnable = TRUE;
        depth.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ALL;
        depth.DepthFunc = D3D11_COMPARISON_ALWAYS;
        depth.StencilEnable = TRUE;
        depth.StencilReadMask = 0xFF;
        depth.StencilWriteMask = 0xFF;
        depth.FrontFace.StencilFunc = D3D11_COMPARISON_ALWAYS;
        depth.FrontFace.StencilPassOp = D3D11_STENCIL_OP_REPLACE;
        depth.FrontFace.StencilFailOp = D3D11_STENCIL_OP_REPLACE;
        depth.FrontFace.StencilDepthFailOp = D3D11_STENCIL_OP_REPLACE;
        depth.BackFace = depth.FrontFace;
        m_Device->CreateDepthStencilState( &depth, m_ClearDepth.Put() );

        D3D11_DEPTH_STENCIL_DESC color_only = {};
        m_Device->CreateDepthStencilState( &color_only, m_ClearColorOnly.Put() );

        m_BatchVertices.reserve( BATCH_VERTICES );
        m_BatchIndices.reserve( BATCH_INDICES );

        // Full, so the first batch maps the new buffers with a discard.
        m_RingCursor = RING_BYTES;
        m_CarReflVertexCursor = CAR_REFL_VERTICES;
        m_CarReflIndexCursor = CAR_REFL_INDICES;
        InvalidatePipeline();
        return true;
    }

    // The ring for the draw constants needs constant buffers bound by range and appended to (Direct3D 11.1, Windows 8 and up);
    // without them every change goes into the one small buffer.
    void Driver::CreateConstantRing()
    {
        D3D11_FEATURE_DATA_D3D11_OPTIONS options = {};
        const bool able = SUCCEEDED( m_Device->CheckFeatureSupport( D3D11_FEATURE_D3D11_OPTIONS, &options, sizeof( options ) ) ) &&
            options.ConstantBufferOffsetting && options.MapNoOverwriteOnDynamicConstantBuffer && m_Context.HasRanges();
        m_ConstantCursor = CONSTANT_RING_BYTES;
        m_ConstantFirst = 0;
        if (able && m_ConfigConstantRing != 0)
        {
            D3D11_BUFFER_DESC desc = {};
            desc.Usage = D3D11_USAGE_DYNAMIC;
            desc.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
            desc.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
            desc.ByteWidth = static_cast<UINT>(CONSTANT_RING_BYTES);
            m_Device->CreateBuffer( &desc, nullptr, m_ConstantRing.Put() );
        }
        Log( "Draw constants: %s", m_ConstantRing ? "ring" : able ? "one buffer (ConstantRing 0)" : "one buffer (no Direct3D 11.1 ranges)" );
    }

    bool Driver::CreateShaders()
    {
        m_Compiler = ::LoadLibraryA( "d3dcompiler_47.dll" );

        if (m_Compiler == nullptr)
        {
            Log( "d3dcompiler_47.dll not found" );
            return false;
        }

        const auto compile = reinterpret_cast<CompileFn>(reinterpret_cast<void *>(::GetProcAddress( m_Compiler, "D3DCompile" )));

        if (compile == nullptr)
        {
            return false;
        }

        auto build = [&] ( const char * source, std::size_t length, const char * entry, const char * profile, ComPtr<ID3DBlob> & blob,
            const D3D_SHADER_MACRO * defines = nullptr )
        {
            std::vector<D3D_SHADER_MACRO> macros;
            for (; defines != nullptr && defines->Name != nullptr; ++defines)
                macros.push_back( *defines );
            if (m_ReversedZ)
                macros.push_back( { "REVERSED_Z", "1" } );
            if (m_HdrActive)
                macros.push_back( { "HDR_FRAME", "1" } );
            macros.push_back( { nullptr, nullptr } );
            ComPtr<ID3DBlob> errors;
            const HRESULT hr = compile( source, length, nullptr, macros.data(), nullptr, entry, profile, D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, blob.Put(),
                errors.Put() );

            if (FAILED( hr ))
            {
                Log( "Shader %s failed: %s", entry, errors ? static_cast<const char *>(errors->GetBufferPointer()) : "?" );
                return false;
            }

            return true;
        };

        const std::string scene = std::string( shaders::DEPTH_COMMON ) + shaders::TRACK_SUN + shaders::SCENE;
        const D3D_SHADER_MACRO loose[] = { { "LOOSE", "1" }, { nullptr, nullptr } }; // with the light for signs, crates, animals (loose_light.h)
        const std::string car_reflect = std::string( shaders::DEPTH_COMMON ) + shaders::CAR_REFLECT;
        const std::string present = std::string( shaders::DISPLAY_COMMON ) + shaders::PRESENT;
        const std::string movie = std::string( shaders::DISPLAY_COMMON ) + shaders::MOVIE;
        ComPtr<ID3DBlob> vs;
        ComPtr<ID3DBlob> ps;

        if (!build( scene.c_str(), scene.size(), "MainVS", "vs_4_0", vs ) ||
            !(m_Device->GetFeatureLevel() >= D3D_FEATURE_LEVEL_11_0 ? build( scene.c_str(), scene.size(), "MainPS", "ps_5_0", ps, loose ) :
                build( scene.c_str(), scene.size(), "MainPS", "ps_4_0", ps )))
        {
            return false;
        }

        m_Device->CreateVertexShader( vs->GetBufferPointer(), vs->GetBufferSize(), nullptr, m_SceneVs.Put() );
        m_Device->CreatePixelShader( ps->GetBufferPointer(), ps->GetBufferSize(), nullptr, m_ScenePs.Put() );

        // Variant for smoke, dust and spray in the particle layer, without what they never use (OnlySprite): a quarter faster.
        {
            const D3D_SHADER_MACRO sprite[] = { { "SPRITE_PASS", "1" }, { nullptr, nullptr } };
            ComPtr<ID3DBlob> ps_sprite;
            if (build( scene.c_str(), scene.size(), "MainPS", "ps_4_0", ps_sprite, sprite ))
                m_Device->CreatePixelShader( ps_sprite->GetBufferPointer(), ps_sprite->GetBufferSize(), nullptr, m_ScenePsSprite.Put() );
        }

        // Variant for draws that cannot discard (no alpha test, no edge pass): forced early depth and stencil test, which the
        // discard in the shader otherwise holds back on some hardware. Needs shader model 5 (feature level 11).
        if (m_Device->GetFeatureLevel() >= D3D_FEATURE_LEVEL_11_0 && m_ConfigEarlyZ != 0)
        {
            const D3D_SHADER_MACRO early[] = { { "EARLYZ", "1" }, { "LOOSE", "1" }, { nullptr, nullptr } };
            ComPtr<ID3DBlob> ps_early;
            if (build( scene.c_str(), scene.size(), "MainPS", "ps_5_0", ps_early, early ))
                m_Device->CreatePixelShader( ps_early->GetBufferPointer(), ps_early->GetBufferSize(), nullptr, m_ScenePsEarly.Put() );
            Log( "Scene pixel shader with early depth test: %s", m_ScenePsEarly ? "built" : "not available" );
        }

        const D3D11_INPUT_ELEMENT_DESC layout[] =
        {
            { "POSITION", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 0, D3D11_INPUT_PER_VERTEX_DATA, 0 },
            { "COLOR", 0, DXGI_FORMAT_R8G8B8A8_UNORM, 0, 16, D3D11_INPUT_PER_VERTEX_DATA, 0 },
            { "COLOR", 1, DXGI_FORMAT_R8G8B8A8_UNORM, 0, 20, D3D11_INPUT_PER_VERTEX_DATA, 0 },
            { "TEXCOORD", 0, DXGI_FORMAT_R32G32_FLOAT, 0, 24, D3D11_INPUT_PER_VERTEX_DATA, 0 },
            { "TEXCOORD", 1, DXGI_FORMAT_R32G32_FLOAT, 0, 32, D3D11_INPUT_PER_VERTEX_DATA, 0 },
        };

        m_Device->CreateInputLayout( layout, static_cast<UINT>(std::size( layout )), vs->GetBufferPointer(), vs->GetBufferSize(), m_SceneLayout.Put() );

        if (!build( present.c_str(), present.size(), "MainVS", "vs_4_0", vs ) ||
            !build( present.c_str(), present.size(), "MainPS", "ps_4_0", ps ))
        {
            return false;
        }

        m_Device->CreateVertexShader( vs->GetBufferPointer(), vs->GetBufferSize(), nullptr, m_PresentVs.Put() );
        m_Device->CreatePixelShader( ps->GetBufferPointer(), ps->GetBufferSize(), nullptr, m_PresentPs.Put() );

        // Movies fall back to the game's own scaling when this one does not build.
        if (build( movie.c_str(), movie.size(), "MainPS", "ps_4_0", ps ))
        {
            m_Device->CreatePixelShader( ps->GetBufferPointer(), ps->GetBufferSize(), nullptr, m_MoviePs.Put() );
        }

        // HDR: the same two into the back buffer, for the display.
        if (m_HdrActive)
        {
            const D3D_SHADER_MACRO display[] = { { "TO_HDR10", "1" }, { nullptr, nullptr } };
            if (!build( present.c_str(), present.size(), "MainPS", "ps_4_0", ps, display ))
                return false;
            m_Device->CreatePixelShader( ps->GetBufferPointer(), ps->GetBufferSize(), nullptr, m_PresentHdrPs.Put() );
            if (!build( movie.c_str(), movie.size(), "MainPS", "ps_4_0", ps, display ))
                return false;
            m_Device->CreatePixelShader( ps->GetBufferPointer(), ps->GetBufferSize(), nullptr, m_MovieHdrPs.Put() );
        }

        if (!build( shaders::CLEAR, sizeof( shaders::CLEAR ) - 1, "MainVS", "vs_4_0", vs ) ||
            !build( shaders::CLEAR, sizeof( shaders::CLEAR ) - 1, "MainPS", "ps_4_0", ps ))
        {
            return false;
        }

        m_Device->CreateVertexShader( vs->GetBufferPointer(), vs->GetBufferSize(), nullptr, m_ClearVs.Put() );
        m_Device->CreatePixelShader( ps->GetBufferPointer(), ps->GetBufferSize(), nullptr, m_ClearPs.Put() );

        // Water reflections (B15), optional: without them the game runs as before.
        if (build( scene.c_str(), scene.size(), "MirrorVS", "vs_4_0", vs ))
        {
            m_Device->CreateVertexShader( vs->GetBufferPointer(), vs->GetBufferSize(), nullptr, m_MirrorVs.Put() );
        }
        // '[Water] ReflectionSimpleShader' (9.13d): the scene shader without its light loops for the mirrored draws.
        const D3D_SHADER_MACRO mirror_pass[] = { { "MIRROR_PASS", "1" }, { nullptr, nullptr } };
        if (build( scene.c_str(), scene.size(), "MainPS", "ps_4_0", ps, mirror_pass ))
        {
            m_Device->CreatePixelShader( ps->GetBufferPointer(), ps->GetBufferSize(), nullptr, m_MirrorPs.Put() );
        }
        const D3D_SHADER_MACRO mirror_solid[] = { { "MIRROR_PASS", "1" }, { "MIRROR_SOLID", "1" }, { nullptr, nullptr } };
        if (build( scene.c_str(), scene.size(), "MainPS", "ps_4_0", ps, mirror_solid ))
        {
            m_Device->CreatePixelShader( ps->GetBufferPointer(), ps->GetBufferSize(), nullptr, m_MirrorSolidPs.Put() );
        }
        CreateWaterTrack( [&build]( const char * source, std::size_t length, const char * entry, const char * profile, ComPtr<ID3DBlob> & blob )
        {
            return build( source, length, entry, profile, blob );
        } );
        if (build( shaders::REFLECT, sizeof( shaders::REFLECT ) - 1, "MainVS", "vs_4_0", vs ) &&
            build( shaders::REFLECT, sizeof( shaders::REFLECT ) - 1, "MainPS", "ps_4_0", ps ))
        {
            m_Device->CreateVertexShader( vs->GetBufferPointer(), vs->GetBufferSize(), nullptr, m_ReflCompositeVs.Put() );
            m_Device->CreatePixelShader( ps->GetBufferPointer(), ps->GetBufferSize(), nullptr, m_ReflCompositePs.Put() );
        }
        const D3D_SHADER_MACRO sea_waves[] = { { "SEA_WAVES", "1" }, { nullptr, nullptr } };
        if (build( shaders::REFLECT, sizeof( shaders::REFLECT ) - 1, "MainPS", "ps_4_0", ps, sea_waves ))
        {
            m_Device->CreatePixelShader( ps->GetBufferPointer(), ps->GetBufferSize(), nullptr, m_ReflSeaPs.Put() );
        }
        CreateSeaWaves( [&build]( const char * source, std::size_t length, const char * entry, const char * profile, ComPtr<ID3DBlob> & blob )
        {
            return build( source, length, entry, profile, blob );
        } );
        if (build( shaders::REFLECT_PACK, sizeof( shaders::REFLECT_PACK ) - 1, "MainPS", "ps_4_0", ps ))
        {
            m_Device->CreatePixelShader( ps->GetBufferPointer(), ps->GetBufferSize(), nullptr, m_ReflPackPs.Put() );
        }
        const D3D_SHADER_MACRO multisampled[] = { { "STENCIL_MS", "1" }, { nullptr, nullptr } };
        if (build( shaders::REFLECT_PACK, sizeof( shaders::REFLECT_PACK ) - 1, "MainPS", "ps_4_1", ps, multisampled ))
        {
            m_Device->CreatePixelShader( ps->GetBufferPointer(), ps->GetBufferSize(), nullptr, m_ReflPackMsPs.Put() );
        }

        // Car reflections (PLAN.md 9.12b), optional as well.
        if (build( car_reflect.c_str(), car_reflect.size(), "MainVS", "vs_4_0", vs ) &&
            build( car_reflect.c_str(), car_reflect.size(), "MainPS", "ps_4_0", ps ))
        {
            m_Device->CreateVertexShader( vs->GetBufferPointer(), vs->GetBufferSize(), nullptr, m_CarReflVs.Put() );
            m_Device->CreatePixelShader( ps->GetBufferPointer(), ps->GetBufferSize(), nullptr, m_CarReflPs.Put() );
            const D3D11_INPUT_ELEMENT_DESC car_layout[] =
            {
                { "POSITION", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 0, D3D11_INPUT_PER_VERTEX_DATA, 0 },
                { "TEXCOORD", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 16, D3D11_INPUT_PER_VERTEX_DATA, 0 },
                { "TEXCOORD", 1, DXGI_FORMAT_R32G32B32_FLOAT, 0, 28, D3D11_INPUT_PER_VERTEX_DATA, 0 },
                { "TEXCOORD", 2, DXGI_FORMAT_R32G32B32_FLOAT, 0, 40, D3D11_INPUT_PER_VERTEX_DATA, 0 },
                { "TEXCOORD", 3, DXGI_FORMAT_R32G32B32_FLOAT, 0, 52, D3D11_INPUT_PER_VERTEX_DATA, 0 },
            };
            m_Device->CreateInputLayout( car_layout, static_cast<UINT>(std::size( car_layout )), vs->GetBufferPointer(), vs->GetBufferSize(),
                m_CarReflLayout.Put() );
        }
        // B36: the sky panorama of the car reflections.
        if (build( shaders::CAR_SKY_PANO, sizeof( shaders::CAR_SKY_PANO ) - 1, "MainVS", "vs_4_0", vs ) &&
            build( shaders::CAR_SKY_PANO, sizeof( shaders::CAR_SKY_PANO ) - 1, "MainPS", "ps_4_0", ps ))
        {
            m_Device->CreateVertexShader( vs->GetBufferPointer(), vs->GetBufferSize(), nullptr, m_CarSkyPanoVs.Put() );
            m_Device->CreatePixelShader( ps->GetBufferPointer(), ps->GetBufferSize(), nullptr, m_CarSkyPanoPs.Put() );
            const D3D11_INPUT_ELEMENT_DESC pano_layout[] =
            {
                { "POSITION", 0, DXGI_FORMAT_R32G32_FLOAT, 0, 0, D3D11_INPUT_PER_VERTEX_DATA, 0 },
                { "TEXCOORD", 0, DXGI_FORMAT_R32G32_FLOAT, 0, 8, D3D11_INPUT_PER_VERTEX_DATA, 0 },
                { "COLOR", 0, DXGI_FORMAT_B8G8R8A8_UNORM, 0, 16, D3D11_INPUT_PER_VERTEX_DATA, 0 },
            };
            m_Device->CreateInputLayout( pano_layout, 3, vs->GetBufferPointer(), vs->GetBufferSize(), m_CarSkyPanoLayout.Put() );
        }
        // Own rain and snow (16.4 / 16.5).
        if (build( shaders::PRECIP, sizeof( shaders::PRECIP ) - 1, "PrecipVS", "vs_4_0", vs ) &&
            build( shaders::PRECIP, sizeof( shaders::PRECIP ) - 1, "PrecipPS", "ps_4_0", ps ))
        {
            m_Device->CreateVertexShader( vs->GetBufferPointer(), vs->GetBufferSize(), nullptr, m_PrecipVs.Put() );
            m_Device->CreatePixelShader( ps->GetBufferPointer(), ps->GetBufferSize(), nullptr, m_PrecipPs.Put() );
        }
        // Cloud layers in front of the sky dome (16.8, Paket F).
        if (build( shaders::CLOUDS, sizeof( shaders::CLOUDS ) - 1, "CloudVS", "vs_4_0", vs ) &&
            build( shaders::CLOUDS, sizeof( shaders::CLOUDS ) - 1, "CloudPS", "ps_4_0", ps ))
        {
            m_Device->CreateVertexShader( vs->GetBufferPointer(), vs->GetBufferSize(), nullptr, m_CloudVs.Put() );
            m_Device->CreatePixelShader( ps->GetBufferPointer(), ps->GetBufferSize(), nullptr, m_CloudPs.Put() );
        }
        if (build( shaders::CAR_DOWN, sizeof( shaders::CAR_DOWN ) - 1, "MainPS", "ps_4_0", ps ))
        {
            m_Device->CreatePixelShader( ps->GetBufferPointer(), ps->GetBufferSize(), nullptr, m_CarReflDownPs.Put() );
        }
        // Reflection on the wet road (16.2b/c).
        if (build( shaders::WET_ROAD, sizeof( shaders::WET_ROAD ) - 1, "SourcePS", "ps_4_0", ps ))
            m_Device->CreatePixelShader( ps->GetBufferPointer(), ps->GetBufferSize(), nullptr, m_WetSourcePs.Put() );
        if (build( shaders::WET_ROAD, sizeof( shaders::WET_ROAD ) - 1, "TracePS", "ps_4_0", ps ))
            m_Device->CreatePixelShader( ps->GetBufferPointer(), ps->GetBufferSize(), nullptr, m_WetTracePs.Put() );
        if (build( shaders::WET_ROAD, sizeof( shaders::WET_ROAD ) - 1, "MainPS", "ps_4_0", ps ))
            m_Device->CreatePixelShader( ps->GetBufferPointer(), ps->GetBufferSize(), nullptr, m_WetRoadPs.Put() );
        // Shared blur chain (9.16a).
        if (build( shaders::BLUR, sizeof( shaders::BLUR ) - 1, "DownPS", "ps_4_0", ps ))
            m_Device->CreatePixelShader( ps->GetBufferPointer(), ps->GetBufferSize(), nullptr, m_BlurDownPs.Put() );
        if (build( shaders::BLUR, sizeof( shaders::BLUR ) - 1, "UpPS", "ps_4_0", ps ))
            m_Device->CreatePixelShader( ps->GetBufferPointer(), ps->GetBufferSize(), nullptr, m_BlurUpPs.Put() );
        // Ambient occlusion ('[AmbientOcclusion]'), shader model 5 for the bit counts of the sectors.
        if (build( shaders::AO, sizeof( shaders::AO ) - 1, "MainPS", "ps_5_0", ps ))
            m_Device->CreatePixelShader( ps->GetBufferPointer(), ps->GetBufferSize(), nullptr, m_AoPs.Put() );
        if (build( shaders::AO, sizeof( shaders::AO ) - 1, "FilterPS", "ps_5_0", ps ))
            m_Device->CreatePixelShader( ps->GetBufferPointer(), ps->GetBufferSize(), nullptr, m_AoFilterPs.Put() );
        if (build( shaders::AO, sizeof( shaders::AO ) - 1, "ApplyPS", "ps_5_0", ps ))
            m_Device->CreatePixelShader( ps->GetBufferPointer(), ps->GetBufferSize(), nullptr, m_AoApplyPs.Put() );
        if (build( shaders::AO, sizeof( shaders::AO ) - 1, "DepthHalfPS", "ps_5_0", ps ))
            m_Device->CreatePixelShader( ps->GetBufferPointer(), ps->GetBufferSize(), nullptr, m_AoDepthHalfPs.Put() );
        if (build( shaders::AO, sizeof( shaders::AO ) - 1, "DepthMipPS", "ps_5_0", ps ))
            m_Device->CreatePixelShader( ps->GetBufferPointer(), ps->GetBufferSize(), nullptr, m_AoDepthMipPs.Put() );
        if (build( shaders::AO, sizeof( shaders::AO ) - 1, "UpsamplePS", "ps_5_0", ps ))
            m_Device->CreatePixelShader( ps->GetBufferPointer(), ps->GetBufferSize(), nullptr, m_AoUpsamplePs.Put() );
        // Shadows of the sun ('[SunShadows]').
        CreateSunShadows( [&build]( const char * source, std::size_t length, const char * entry, const char * profile, ComPtr<ID3DBlob> & blob )
        {
            return build( source, length, entry, profile, blob );
        } );
        CreateLeaves( [&build]( const char * source, std::size_t length, const char * entry, const char * profile, ComPtr<ID3DBlob> & blob )
        {
            return build( source, length, entry, profile, blob );
        } );
        CreateSunDisc( [&build]( const char * source, std::size_t length, const char * entry, const char * profile, ComPtr<ID3DBlob> & blob )
        {
            return build( source, length, entry, profile, blob );
        } );
        CreateParticleLayer( [&build]( const char * source, std::size_t length, const char * entry, const char * profile, ComPtr<ID3DBlob> & blob )
        {
            return build( source, length, entry, profile, blob );
        } );
        // '[Dx11] SkyEdgeFill' (B32).
        if (build( shaders::SKY_EDGE, sizeof( shaders::SKY_EDGE ) - 1, "ColumnPS", "ps_4_0", ps ))
            m_Device->CreatePixelShader( ps->GetBufferPointer(), ps->GetBufferSize(), nullptr, m_SkyEdgeColumnPs.Put() );
        if (build( shaders::SKY_EDGE, sizeof( shaders::SKY_EDGE ) - 1, "SmoothPS", "ps_4_0", ps ))
            m_Device->CreatePixelShader( ps->GetBufferPointer(), ps->GetBufferSize(), nullptr, m_SkyEdgeSmoothPs.Put() );
        if (build( shaders::SKY_EDGE, sizeof( shaders::SKY_EDGE ) - 1, "FillPS", "ps_4_0", ps ))
            m_Device->CreatePixelShader( ps->GetBufferPointer(), ps->GetBufferSize(), nullptr, m_SkyEdgeFillPs.Put() );

        return m_SceneVs && m_ScenePs && m_SceneLayout && m_PresentVs && m_PresentPs && m_ClearVs && m_ClearPs;
    }

    // THRASH entry points.

    AboutBlock * Driver::About()
    {
        if (m_Modes.empty())
            BuildModeList();

        m_FormatFlags.fill( 0 );
        m_FormatFlags[formats::ARGB1555] = 1;
        m_FormatFlags[formats::RGB565] = 1;
        m_FormatFlags[formats::ARGB8888] = 1;
        m_FormatFlags[formats::ARGB4444] = 1;

        AboutBlock & about = m_About;
        about = {};
        about.m_Signature = ABOUT_SIGNATURE;
        about.m_Size = sizeof( AboutBlock );
        about.m_Version = DRIVER_VERSION;

        // Square textures, power of 2 width and height, windowed capable.
        about.m_Flags = 0x01 | 0x02 | 0x04 | 0x08 | 0x20;
        about.m_TextureWidthMin = 1;
        about.m_TextureWidthMax = 4096;
        about.m_TextureWidthMultiple = 1;
        about.m_TextureHeightMin = 1;
        about.m_TextureHeightMax = 4096;
        about.m_TextureHeightMultiple = 1;
        about.m_FormatCount = static_cast<std::int32_t>(m_FormatFlags.size());
        about.m_Formats = m_FormatFlags.data();
        about.m_PaletteFormatCount = static_cast<std::int32_t>(m_PaletteFlags.size());
        about.m_PaletteFormats = m_PaletteFlags.data();
        about.m_ModeCount = static_cast<std::int32_t>(m_Modes.size()) - 1;
        about.m_Modes = m_Modes.data();
        about.m_Stages = MAX_STAGES;
        about.m_Subtype = SUBTYPE;
        about.m_TextureMemory = TEXTURE_MEMORY;
        about.m_Author = AUTHOR;
        about.m_DxVersion = DX_VERSION;
        std::strncpy( about.m_Name, "Direct3D 11", sizeof( about.m_Name ) - 1 );
        return &about;
    }

    int Driver::Init()
    {
        Log( "THRASH_init" );

        LoadConfig();
        MakeDpiAware();

        if (!CreateDevice())
        {
            return 0;
        }

        BuildModeList();
        m_D3D.Reset();
        ResetStateCache();
        m_StateStore.clear();
        return 1;
    }

    void Driver::ReleaseAll()
    {
        if (m_FrameLog.Recording())
            Log( "Frame log: stopped, the device is released" );
        LogLines( m_CpuProfile.Stop() );
        LogLines( m_FrameLog.Release() );
        if (m_Context)
        {
            m_Context->ClearState();
            m_Context->Flush();
        }

        ReleaseFrame();
        m_BackBufferView.Reset();
        m_PresentHdrPs.Reset();
        m_MovieHdrPs.Reset();

        if (m_SwapChain)
        {
            m_SwapChain->SetFullscreenState( FALSE, nullptr );
        }

        m_SwapChain.Reset();
        m_BackBufferWidth = 0;
        m_BackBufferHeight = 0;
        RestoreWindowProc();

        m_Samplers.clear();
        m_Blends.clear();
        m_DepthStates.clear();
        m_Rasters.clear();
        m_SceneVs.Reset();
        m_ScenePs.Reset();
        m_ScenePsEarly.Reset();
        m_ScenePsSprite.Reset();
        m_SceneLayout.Reset();
        m_PresentVs.Reset();
        m_PresentPs.Reset();
        m_MoviePs.Reset();
        m_MovieView.Reset();
        m_MovieTexture.Reset();
        m_MovieWidth = 0;
        m_MovieHeight = 0;
        m_ClearVs.Reset();
        m_GlowPending.clear();
        m_GlowQueryFree.clear();
        m_GlowTestDepth.Reset();
        m_GlowProbes.clear();
        m_GlowCurrent = -1;
        m_ClearPs.Reset();
        m_MirrorVs.Reset();
        m_MirrorPs.Reset();
        m_MirrorSolidPs.Reset();
        ReleaseWaterTrack( true );
        m_CarReflDownPs.Reset();
        m_CarReflResolveView.Reset();
        m_CarReflResolve.Reset();
        m_CarReflSourceRtv.Reset();
        m_BlurDownPs.Reset();
        m_BlurUpPs.Reset();
        m_BlurChainView.Reset();
        for (auto & view : m_BlurDownRtv)
            view.Reset();
        for (auto & view : m_BlurDownSrv)
            view.Reset();
        for (auto & view : m_BlurChainRtv)
            view.Reset();
        m_BlurDown.Reset();
        m_BlurChain.Reset();
        m_BlurChainValid = false;
        m_ReflCompositeVs.Reset();
        m_SkyEdgeCopyView.Reset();
        m_SkyEdgeCopy.Reset();
        m_PrecipBackView.Reset();
        m_PrecipBack.Reset();
        m_PrecipBackValid = false;
        m_PrecipBackFlip = 0xFFFFFFFFu;
        m_CloudNoiseView.Reset();
        m_CloudNoise.Reset();
        m_CloudNoiseTried = false;
        m_SkyEdgeTableRtv.Reset();
        m_SkyEdgeTableView.Reset();
        m_SkyEdgeTable.Reset();
        m_SkyEdgeSmoothRtv.Reset();
        m_SkyEdgeSmoothView.Reset();
        m_SkyEdgeSmooth.Reset();
        m_SkyEdgeSmoothPs.Reset();
        m_SkyEdgeColumnPs.Reset();
        m_SkyEdgeFillPs.Reset();
        m_SkyEdgeConstants.Reset();
        m_SkyEdgeRaster.Reset();
        m_SkyEdgeState = 0;
        m_ReflCompositePs.Reset();
        ReleaseSeaWaves();
        m_ReflPackPs.Reset();
        m_ReflPackMsPs.Reset();
        m_ReflMaskRtv.Reset();
        m_ReflMaskSrv.Reset();
        m_ReflMask.Reset();
        m_ReflMaskDepthRtv.Reset();
        m_ReflMaskDepthSrv.Reset();
        m_ReflMaskDepth.Reset();
        m_AoRawRtv.Reset();
        m_AoRawSrv.Reset();
        m_AoRaw.Reset();
        m_AoTempRtv.Reset();
        m_AoTempSrv.Reset();
        m_AoTemp.Reset();
        m_AoHistoryRtv.Reset();
        m_AoHistorySrv.Reset();
        m_AoHistory.Reset();
        for (int level = 0; level < AO_DEPTH_LEVELS; ++level)
        {
            m_AoDepthLevelSrv[level].Reset();
            m_AoDepthLevelRtv[level].Reset();
        }
        m_AoDepthMipsSrv.Reset();
        m_AoDepthMips.Reset();
        m_AoPrevValid = false;
        m_AoConstants.Reset();
        m_AoMultiply.Reset();
        m_AoRaster.Reset();
        m_WetSourcePs.Reset();
        m_WetTracePs.Reset();
        m_WetRoadPs.Reset();
        m_WetConstants.Reset();
        m_WetRaster[0].Reset();
        m_WetRaster[1].Reset();
        m_WetBlend.Reset();
        m_WetStencil.Reset();
        WetRelease();
        m_AoPs.Reset();
        m_AoFilterPs.Reset();
        m_AoApplyPs.Reset();
        m_AoDepthHalfPs.Reset();
        m_AoDepthMipPs.Reset();
        m_AoUpsamplePs.Reset();
        m_AoHalfRtv.Reset();
        m_AoHalfSrv.Reset();
        m_AoHalf.Reset();
        m_MirrorConstants.Reset();
        m_ReflBlends.clear();
        m_ReflNoColour.Reset();
        m_ReflShoreDebug.Reset();
        m_ReflSky.Reset();
        m_ReflSkyView.Reset();
        m_SkyImageFlip = 0xFFFFFFFFu; // B36: no held sky image without its texture
        m_ReflWeightRtv.Reset();
        m_ReflWeightSrv.Reset();
        m_ReflWeight.Reset();
        m_ReflWeightBlend.Reset();
        m_ReflDepthStates.clear();
        m_ReflRasters.clear();
        m_ReflTargetSrv.Reset();
        m_ReflTargetView.Reset();
        m_ReflTarget.Reset();
        m_ReflDepthView.Reset();
        m_ReflDepth.Reset();
        m_ReflWidth = 0;
        m_ReflHeight = 0;
        m_ReflBatches.clear();
        m_ReflUsed = 0;
        m_ReflWater.clear();
        m_ReflWaterHash.clear();
        m_DrawConstants.Reset();
        m_ConstantRing.Reset();
        m_PresentConstants.Reset();
        m_ClearConstants.Reset();
        m_VertexBuffer.Reset();
        m_IndexBuffer.Reset();
        ReleaseSunShadows();
        m_SunDisc = {};
        ReleaseSpriteLight();
        ReleaseLeaves();
        ReleaseParticleLayer();
        m_CarReflVertexBuffer.Reset();
        m_CarReflIndexBuffer.Reset();
        m_CarReflPending.clear();
        m_CarReflPendingCount = 0;
        m_CarReflWeldCache.clear();
        m_PresentSampler.Reset();
        m_PointSampler.Reset();
        m_OpaqueBlend.Reset();
        m_PlainRaster.Reset();
        m_ClearDepth.Reset();
        m_ClearColorOnly.Reset();
        m_ClearColorBlend.Reset();
        m_ClearDepthOnlyBlend.Reset();
        InvalidatePipeline();
        m_Context.Reset();
        m_Device.Reset();

        if (!m_TextureContents.Save( TextureCachePath() ))
            Log( "Texture cache: could not write %s", TextureCachePath().c_str() );
        Log( "Texture cache: %zu entries at the end", m_TextureContents.Size() );
        Log( "Device released" );
        m_LogWriter.Stop();
    }

    // 4 x 4 row vector matrices: c = a x b.
    void Multiply(
        const float * a,
        const float * b,
        float * c
    )
    {
        for (int row = 0; row < 4; ++row)
        {
            for (int column = 0; column < 4; ++column)
            {
                float sum = 0.0f;
                for (int k = 0; k < 4; ++k)
                {
                    sum += a[row * 4 + k] * b[k * 4 + column];
                }
                c[row * 4 + column] = sum;
            }
        }
    }

    // Inverse of an affine row vector matrix (rotation and scale in 3 x 3, translation in row 3).
    bool InvertAffine(
        const float * m,
        float * out
    )
    {
        const double a = m[0], b = m[1], c = m[2], d = m[4], e = m[5], f = m[6], g = m[8], h = m[9], i = m[10];
        const double det = a * (e * i - f * h) - b * (d * i - f * g) + c * (d * h - e * g);

        if (std::abs( det ) < 1e-12)
            return false;

        const double r[9] = {
            (e * i - f * h) / det, (c * h - b * i) / det, (b * f - c * e) / det,
            (f * g - d * i) / det, (a * i - c * g) / det, (c * d - a * f) / det,
            (d * h - e * g) / det, (b * g - a * h) / det, (a * e - b * d) / det };

        for (int row = 0; row < 3; ++row)
        {
            for (int column = 0; column < 3; ++column)
            {
                out[row * 4 + column] = static_cast<float>(r[row * 3 + column]);
            }
            out[row * 4 + 3] = 0.0f;
        }

        for (int column = 0; column < 3; ++column)
        {
            out[12 + column] = static_cast<float>(-(m[12] * r[column] + m[13] * r[3 + column] + m[14] * r[6 + column]));
        }

        out[15] = 1.0f;
        return true;
    }
}
