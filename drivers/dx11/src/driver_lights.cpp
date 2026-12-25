// driver_lights.cpp – Headlights, tail lights, high beam and the headlight map.
// Part of the Driver class (driver.h); shared helpers are in driver_internal.h.

#include "track_geometry.h"
#include "driver_internal.h"

namespace dx11z
{
    namespace
    {
        // Own light map for '[Dx11] HeadlightsMap': uncompressed 8, 24 or 32 bit BMP as grey, row 0 next to the car.
        bool LoadHeadMapBmp(
            const std::string & file,
            std::vector<std::uint8_t> & pixels,
            int & width,
            int & height
        )
        {
            std::vector<std::uint8_t> data;
            if (FILE * handle = std::fopen( file.c_str(), "rb" ))
            {
                std::uint8_t buffer[4096];
                std::size_t read = 0;
                while ((read = std::fread( buffer, 1, sizeof( buffer ), handle )) > 0)
                {
                    data.insert( data.end(), buffer, buffer + read );
                }
                std::fclose( handle );
            }

            auto u16 = [&data]( std::size_t at ) { return static_cast<std::uint32_t>(data[at] | (data[at + 1] << 8)); };
            auto u32 = [&data]( std::size_t at ) { return static_cast<std::uint32_t>(data[at] | (data[at + 1] << 8) | (data[at + 2] << 16) | (data[at + 3] << 24)); };

            if (data.size() < 54 || data[0] != 'B' || data[1] != 'M')
                return false;

            const std::uint32_t offset = u32( 10 );
            const std::uint32_t header = u32( 14 );
            const auto w = static_cast<std::int32_t>(u32( 18 ));
            const auto h = static_cast<std::int32_t>(u32( 22 ));
            const std::uint32_t bits = u16( 28 );
            const std::uint32_t compression = u32( 30 );
            const int rows = h < 0 ? -h : h;

            if (header < 40 || compression != 0 || w < 16 || w > 4096 || rows < 16 || rows > 4096 || (bits != 8 && bits != 24 && bits != 32))
                return false;

            const std::size_t stride = ((static_cast<std::size_t>(w) * bits + 31) / 32) * 4;
            if (offset + stride * static_cast<std::size_t>(rows) > data.size())
                return false;

            std::uint8_t palette[256] = {};
            if (bits == 8)
            {
                std::uint32_t colours = u32( 46 );
                if (colours == 0 || colours > 256)
                    colours = 256;
                if (14 + header + colours * 4 > data.size())
                    return false;
                for (std::uint32_t i = 0; i < colours; ++i)
                {
                    const std::uint8_t * entry = data.data() + 14 + header + i * 4;
                    palette[i] = static_cast<std::uint8_t>((entry[0] * 114 + entry[1] * 587 + entry[2] * 299 + 500) / 1000);
                }
            }

            width = w;
            height = rows;
            pixels.assign( static_cast<std::size_t>(w) * static_cast<std::size_t>(rows), 0 );

            for (int row = 0; row < rows; ++row)
            {
                // Bottom up BMP: the first stored row is the bottom of the picture, the map row next to the car.
                const int stored = h > 0 ? row : rows - 1 - row;
                const std::uint8_t * line = data.data() + offset + stride * static_cast<std::size_t>(stored);
                std::uint8_t * out = pixels.data() + static_cast<std::size_t>(row) * static_cast<std::size_t>(w);

                for (int x = 0; x < w; ++x)
                {
                    if (bits == 8)
                    {
                        out[x] = palette[line[x]];
                    }
                    else
                    {
                        const std::uint8_t * p = line + static_cast<std::size_t>(x) * (bits / 8);
                        out[x] = static_cast<std::uint8_t>((p[0] * 114 + p[1] * 587 + p[2] * 299 + 500) / 1000);
                    }
                }
            }

            return true;
        }
    }

    bool Driver::UpdateHeadMap(
        bool day
    )
    {
        FrameLog::Scope frame_section( m_FrameLog, kFrameLights, false );
        if (!m_Device)
            return false;

        // Own map from '[Dx11] HeadlightsMap', any size, the shader samples it with the same coordinates.
        if (!m_ConfigHeadMapFile.empty())
        {
            constexpr std::uintptr_t CUSTOM_KEY = 2;
            if (m_HeadMap && m_HeadMapPointer == CUSTOM_KEY)
                return true;

            if (!m_CustomMapTried)
            {
                m_CustomMapTried = true;
                if (!LoadHeadMapBmp( m_ConfigHeadMapFile, m_CustomMap, m_CustomMapWidth, m_CustomMapHeight ))
                {
                    Log( "Headlights: own map '%s' missing or not a supported BMP, the game's map is used", m_ConfigHeadMapFile.c_str() );
                    m_CustomMap.clear();
                }
            }

            if (!m_CustomMap.empty())
            {
                D3D11_TEXTURE2D_DESC desc = {};
                desc.Width = static_cast<UINT>(m_CustomMapWidth);
                desc.Height = static_cast<UINT>(m_CustomMapHeight);
                desc.MipLevels = 1;
                desc.ArraySize = 1;
                desc.Format = DXGI_FORMAT_R8_UNORM;
                desc.SampleDesc.Count = 1;
                desc.Usage = D3D11_USAGE_IMMUTABLE;
                desc.BindFlags = D3D11_BIND_SHADER_RESOURCE;
                const D3D11_SUBRESOURCE_DATA data = { m_CustomMap.data(), static_cast<UINT>(m_CustomMapWidth), 0 };

                m_HeadMap.Reset();
                m_HeadMapView.Reset();
                if (FAILED( m_Device->CreateTexture2D( &desc, &data, m_HeadMap.Put() ) ))
                    return false;

                m_Device->CreateShaderResourceView( m_HeadMap.Get(), nullptr, m_HeadMapView.Put() );
                if (!m_HeadSampler)
                {
                    D3D11_SAMPLER_DESC sampler = {};
                    sampler.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR;
                    sampler.AddressU = D3D11_TEXTURE_ADDRESS_CLAMP;
                    sampler.AddressV = D3D11_TEXTURE_ADDRESS_CLAMP;
                    sampler.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
                    sampler.MaxLOD = D3D11_FLOAT32_MAX;
                    m_Device->CreateSamplerState( &sampler, m_HeadSampler.Put() );
                }

                m_HeadMapPointer = CUSTOM_KEY;
                Log( "Headlights: own light map '%s' uploaded, %dx%d", m_ConfigHeadMapFile.c_str(), m_CustomMapWidth, m_CustomMapHeight );
                return true;
            }
        }

        std::uint8_t copy[128 * 128];
        std::uintptr_t key = 1;

        if (day)
        {
            // By day the game never loads it: read the same 128 x 128 map from 'GameData\Render\night.psh'
            // (SHPP with one 8 bit entry 'nght', pixels at 0x28, identical to the night copy).
            if (m_HeadMap && m_HeadMapPointer == key)
                return true;

            if (m_DayMap.empty())
            {
                char path[MAX_PATH] = {};
                ::GetModuleFileNameA( nullptr, path, MAX_PATH );
                std::string file = path;
                const std::size_t slash = file.find_last_of( "\\/" );
                file = (slash != std::string::npos ? file.substr( 0, slash + 1 ) : std::string()) + "GameData\\Render\\night.psh";

                std::vector<std::uint8_t> data;
                if (FILE * handle = std::fopen( file.c_str(), "rb" ))
                {
                    std::uint8_t buffer[4096];
                    std::size_t read = 0;
                    while ((read = std::fread( buffer, 1, sizeof( buffer ), handle )) > 0)
                    {
                        data.insert( data.end(), buffer, buffer + read );
                    }
                    std::fclose( handle );
                }

                const bool shape = data.size() >= 0x28 + sizeof( copy ) && std::memcmp( data.data(), "SHPP", 4 ) == 0 &&
                    data[0x1C] == 0x80 && data[0x1D] == 0 && data[0x1E] == 0x80 && data[0x1F] == 0;

                if (!shape)
                {
                    Log( "Headlights: day map '%s' missing or not as expected", file.c_str() );
                    m_ConfigHeadlightsDay = 0;
                    return false;
                }

                m_DayMap.assign( data.begin() + 0x28, data.begin() + 0x28 + static_cast<std::ptrdiff_t>(sizeof( copy )) );
            }

            std::memcpy( copy, m_DayMap.data(), sizeof( copy ) );
        }
        else
        {
            key = *reinterpret_cast<const std::uintptr_t *>(0x0061E1CC);
            if (key == 0)
                return false;

            // The map is static per track, check pointer and content once per frame.
            if (m_HeadMap && key == m_HeadMapPointer && m_HeadMapFlip == m_FlipCount)
                return true;

            if (!SafeCopy( reinterpret_cast<const void *>(key), copy, sizeof( copy ) ))
                return false;
        }

        std::uint32_t sum = 2166136261u;
        for (const std::uint8_t value : copy)
        {
            sum = (sum ^ value) * 16777619u;
        }

        m_HeadMapFlip = m_FlipCount;

        if (m_HeadMap && key == m_HeadMapPointer && sum == m_HeadMapSum)
            return true;

        if (!m_HeadMap)
        {
            D3D11_TEXTURE2D_DESC desc = {};
            desc.Width = 128;
            desc.Height = 128;
            desc.MipLevels = 1;
            desc.ArraySize = 1;
            desc.Format = DXGI_FORMAT_R8_UNORM;
            desc.SampleDesc.Count = 1;
            desc.Usage = D3D11_USAGE_DEFAULT;
            desc.BindFlags = D3D11_BIND_SHADER_RESOURCE;

            if (FAILED( m_Device->CreateTexture2D( &desc, nullptr, m_HeadMap.Put() ) ))
                return false;

            m_Device->CreateShaderResourceView( m_HeadMap.Get(), nullptr, m_HeadMapView.Put() );

            D3D11_SAMPLER_DESC sampler = {};
            sampler.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR;
            sampler.AddressU = D3D11_TEXTURE_ADDRESS_CLAMP;
            sampler.AddressV = D3D11_TEXTURE_ADDRESS_CLAMP;
            sampler.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
            sampler.MaxLOD = D3D11_FLOAT32_MAX;
            m_Device->CreateSamplerState( &sampler, m_HeadSampler.Put() );
        }

        GpuContext()->UpdateSubresource( m_HeadMap.Get(), 0, nullptr, copy, 128, 0 );
        m_HeadMapPointer = key;
        m_HeadMapSum = sum;
        Log( "Headlights: light map %s uploaded (hash %08X)", day ? "from night.psh (day)" : "of the game (night)", sum );
        return true;
    }

    // Light colour by model year from the LFSP plugin (lfsp.asi, PLAN.md 9.9): multiplies the colour, no plugin = unchanged.
    void Driver::ApplyLfspTint()
    {
        static LfspExport<LfspHeadlightTintFn> tint_export( "LfspHeadlightTint" );
        LfspHeadlightTintFn tint_fn = nullptr;
        if (tint_export.Get( tint_fn ))
            Log( "Headlights: LFSP colour by year %s", tint_fn != nullptr ? "found" : "not available (lfsp.asi missing or older)" );

        float tint[3] = { 1.0f, 1.0f, 1.0f };
        const int year = tint_fn != nullptr ? tint_fn( tint ) : 0;
        if (year != m_HeadTintYear)
        {
            m_HeadTintYear = year;
            if (year > 0)
                Log( "Headlights: LFSP tint for model year %d: %.2f %.2f %.2f", year, tint[0], tint[1], tint[2] );
            else
                Log( "Headlights: LFSP tint off" );
        }
        if (year <= 0)
            return;

        for (std::size_t c = 0; c < 3; ++c)
        {
            m_HeadColour[c] *= tint[c];
        }
    }

    namespace
    {
        // Racer list (game: 0x005E8B34, 9 slots, count at 0x00658080). With LFSP [Cars] MaxCars > 9 (lfsp.asi v7w,
        // PLAN.md 12.4) the list is moved and longer; LfspCarList gives the current one and its capacity.
        // Without the export, the game's list.
        const std::uintptr_t * RacerList(
            std::uint32_t * capacity
        )
        {
            static LfspExport<LfspCarListFn> list_export( "LfspCarList" );
            LfspCarListFn list_fn = nullptr;
            list_export.Get( list_fn );
            void ** list = reinterpret_cast<void **>(0x005E8B34);
            int slots = 9;
            if (list_fn != nullptr)
                slots = list_fn( &list );
            *capacity = static_cast<std::uint32_t>(slots);
            return reinterpret_cast<const std::uintptr_t *>(list);
        }
    }

    // Car of racer 'index', 0 outside the list.
    std::uintptr_t RacerCar(
        std::uint32_t index
    )
    {
        std::uint32_t capacity = 0;
        const std::uintptr_t * list = RacerList( &capacity );
        return index < capacity ? list[index] : 0;
    }

    namespace
    {
        // Number of racers in the race, at most the list's capacity.
        std::uint32_t RacerCount()
        {
            std::uint32_t capacity = 0;
            RacerList( &capacity );
            return std::min( *reinterpret_cast<const std::uint32_t *>(0x00658080), capacity );
        }

        // Tint for another racer from LFSP (lfsp.asi v6d): model year of that car. Without the export, no tint.
        int LfspTintForCar(
            std::uintptr_t car,
            float * rgb
        )
        {
            static LfspExport<LfspHeadlightTintForCarFn> tint_export( "LfspHeadlightTintForCar" );
            LfspHeadlightTintForCarFn tint_fn = nullptr;
            tint_export.Get( tint_fn );
            return tint_fn != nullptr ? tint_fn( reinterpret_cast<const void *>(car), rgb ) : 0;
        }

        // Same test as FUN_00453110: a byte per headlight in the table at [[car+0x74C]+0x2D4]; 0 = off or broken.
        bool CarLightsOn(
            std::uintptr_t car,
            std::uint8_t (&lights)[2]
        )
        {
            std::uintptr_t object = 0;
            std::uintptr_t table = 0;
            lights[0] = lights[1] = 0;
            SafeCopy( reinterpret_cast<const void *>(car + 0x74C), &object, 4 ) && object != 0 &&
                SafeCopy( reinterpret_cast<const void *>(object + 0x2D4), &table, 4 ) && table != 0 &&
                SafeCopy( reinterpret_cast<const void *>(table), lights, sizeof( lights ) );
            return lights[0] != 0 || lights[1] != 0;
        }
    }

    // High beam from LFSP (lfsp.asi v6e, PLAN.md 9.10), asked once per frame: longer, narrower, brighter and less
    // height falloff for the player's light only. Without the export it stays the low beam.
    float Driver::UpdateHighBeam()
    {
        if (m_HighFlip != m_FlipCount)
        {
            m_HighFlip = m_FlipCount;
            static LfspExport<LfspHighBeamFn> high_export( "LfspHighBeam" );
            LfspHighBeamFn high_fn = nullptr;
            if (high_export.Get( high_fn ))
                Log( "Headlights: LFSP high beam %s", high_fn != nullptr ? "found" : "not available (lfsp.asi missing or older)" );
            // Like a headlight flasher it also works with the light switch off (9.10c); the bytes are only logged.
            const std::uint32_t player = *reinterpret_cast<const std::uint32_t *>(0x0065741C);
            const std::uintptr_t car = RacerCar( player );
            std::uint8_t lights[2] = {};
            if (car != 0)
                CarLightsOn( car, lights );
            const float high = high_fn != nullptr ? std::clamp( high_fn(), 0.0f, 1.0f ) : 0.0f;
            if ((high > 0.0f) != m_HighKey)
            {
                m_HighKey = high > 0.0f;
                Log( "Headlights: high beam key %s, light bytes %u %u", m_HighKey ? "down" : "up", lights[0], lights[1] );
            }
            m_High = high;
        }
        return m_High;
    }

    void Driver::ApplyHighBeam()
    {
        UpdateHighBeam();

        // Scales map distance to map rows: a longer reach means a smaller z scale, a narrower cone a larger x scale.
        m_HeadHigh[0] = 1.0f / (1.0f + (m_ConfigHighRange - 1.0f) * m_High);
        m_HeadHigh[1] = 1.0f / (1.0f + (m_ConfigHighWidth - 1.0f) * m_High);
        m_HeadHigh[2] = 1.0f + (m_ConfigHighHeight - 1.0f) * m_High;
        m_HeadHigh[3] = 0.0f;
        const float strength = 1.0f + (m_ConfigHighStrength - 1.0f) * m_High;
        for (std::size_t c = 0; c < 3; ++c)
        {
            m_HeadColour[c] *= strength;
        }
    }

    // Object to light space of a car like FUN_004526c0 for the player (doc/LICHT.md 8.4a): 3 x 3 = rotation
    // car+0x364 transposed (FUN_00532a00) or as stored, translation = -position car+0x330 through that 3 x 3
    // (FUN_00532a40 via the engine's matrix stack, row or column form unknown), then FUN_00539cd0 builds the
    // 4 x 4 from the 3 x 3 rows and the translation row, plus the forward offset 0x0061BD50 on element 14.
    // layout 1: transposed, row form; 2: as stored, row form; 3: transposed, column form; 4: as stored, column form.
    bool Driver::CarObjectToLight(
        std::uintptr_t car,
        int layout,
        float * out
    )
    {
        float position[3] = {};
        float rotation[9] = {};
        if (layout < 1 || layout > 4 ||
            !SafeCopy( reinterpret_cast<const void *>(car + 0x330), position, sizeof( position ) ) ||
            !SafeCopy( reinterpret_cast<const void *>(car + 0x364), rotation, sizeof( rotation ) ))
            return false;

        const bool transposed = layout == 1 || layout == 3;
        const bool column_form = layout >= 3;
        float m[9] = {};
        for (int row = 0; row < 3; ++row)
        {
            for (int column = 0; column < 3; ++column)
                m[row * 3 + column] = transposed ? rotation[column * 3 + row] : rotation[row * 3 + column];
        }

        float t[3] = {};
        for (int i = 0; i < 3; ++i)
        {
            for (int j = 0; j < 3; ++j)
                t[i] -= column_form ? m[i * 3 + j] * position[j] : position[j] * m[j * 3 + i];
        }

        for (int row = 0; row < 3; ++row)
        {
            for (int column = 0; column < 3; ++column)
                out[row * 4 + column] = m[row * 3 + column];
            out[row * 4 + 3] = 0.0f;
            out[12 + row] = t[row];
        }
        out[15] = 1.0f;
        out[14] += *reinterpret_cast<const float *>(0x0061BD50);
        return true;
    }

    // Tail light glow of all racers (PLAN.md 11.5, doc/LICHT.md 9.5): rear light space = the car's light space turned
    // by 180 degrees (x and z negated, z > 0 behind the car, x > 0 its left). Strength per side from the lamp table
    // [[car + 0x74C] + 0x2D4] (doc/LICHT.md 9.3): tail 12/13, brake 2/3; a broken lamp is 0. With the light switch on
    // the game keeps 2/3 at 1 as dimmed tail lights (strength [model + 0x2D8] < 1), braking sets the strength to 1 (11.5e).
    // Turn signals (11.5d/e, doc/LICHT.md 9.6): LFSP knows the position and colour of each lamp of the model
    // (LfspModelLamps). Lamps at model z < 0 are at the front and light a second glow in front of the car, each in the
    // colour of its lamp. The game blinks 4/5 and 10/11 in phase P = (time [0x6B7C7C] / ([0x5DEB48] / 2)) & 1 and the
    // rear lamps 6/7 in the opposite phase; the glow blinks all of them in phase P. A lamp that stays dark in its own
    // phase for 3 frames in a row counts as broken.
    void Driver::CollectRearLights(
        std::uint32_t racers
    )
    {
        if (m_ConfigTailGlow == 0 || m_CarMatrixLayout <= 0)
            return;

        // LfspLamp: lfsp/lfsp_api.h, the same struct lfsp.asi fills.
        static LfspExport<LfspModelLampsFn> lamps_export( "LfspModelLamps" );
        LfspModelLampsFn lamps_fn = nullptr;
        if (lamps_export.Get( lamps_fn ))
            Log( "Tail glow: LFSP lamp data %s", lamps_fn != nullptr ? "found" : "not available (lfsp.asi missing or older), no signal glow" );

        float colour[4] = {};
        ColorToFloat4( 0xFF000000u | m_ConfigTailColour, colour );
        const float forward_offset = *reinterpret_cast<const float *>(0x0061BD50);

        for (std::uint32_t i = 0; i < racers && m_RearLights.size() < static_cast<std::size_t>(MAX_REAR_LIGHTS); ++i)
        {
            const std::uintptr_t car = RacerCar( i );
            std::uintptr_t model = 0;
            std::uintptr_t table = 0;
            std::uint8_t lamps[14] = {};
            if (car == 0 || !SafeCopy( reinterpret_cast<const void *>(car + 0x74C), &model, 4 ) || model == 0 ||
                !SafeCopy( reinterpret_cast<const void *>(model + 0x2D4), &table, 4 ) || table == 0 ||
                !SafeCopy( reinterpret_cast<const void *>(table), lamps, sizeof( lamps ) ))
                continue;

            RearLight light;
            light.m_Car = car;
            if (!CarObjectToLight( car, m_CarMatrixLayout, light.m_ObjectToLight.data() ))
                continue;
            RearLight front = light;
            for (int row = 0; row < 4; ++row)
            {
                light.m_ObjectToLight[static_cast<std::size_t>(row * 4)] = -light.m_ObjectToLight[static_cast<std::size_t>(row * 4)];
                light.m_ObjectToLight[static_cast<std::size_t>(row * 4 + 2)] = -light.m_ObjectToLight[static_cast<std::size_t>(row * 4 + 2)];
            }

            // Light switch on (bit 0 of car + 0xD87, not the flasher): the tail lights glow brighter (11.5f).
            std::uint8_t switch_bits = 0;
            SafeCopy( reinterpret_cast<const void *>(car + 0xD87), &switch_bits, 1 );
            const float tail_strength = m_ConfigTailStrength + ((switch_bits & 1) != 0 ? m_ConfigTailLights : 0.0f);
            const float tail[2] = { lamps[12] != 0 ? tail_strength : 0.0f, lamps[13] != 0 ? tail_strength : 0.0f };
            std::uintptr_t strengths = 0;
            float strength[4] = {};
            SafeCopy( reinterpret_cast<const void *>(model + 0x2D8), &strengths, 4 ) && strengths != 0 &&
                SafeCopy( reinterpret_cast<const void *>(strengths), strength, sizeof( strength ) );
            const float brake[2] = { lamps[2] != 0 && strength[2] > 0.99f ? m_ConfigTailBrake : 0.0f,
                                     lamps[3] != 0 && strength[3] > 0.99f ? m_ConfigTailBrake : 0.0f };
            for (std::size_t c = 0; c < 3; ++c)
            {
                light.m_Left[c] = colour[c] * (tail[0] + brake[0]);
                light.m_Right[c] = colour[c] * (tail[1] + brake[1]);
            }

            // Signal lamps that are lit right now; 10/11 only count while the signal of that side is set, otherwise
            // they show the brake. Bits 3/4 of car + 0xD87, hazards car + 0xB50 == 3 (doc/LICHT.md 9.3).
            std::uint8_t bits = 0;
            std::int32_t hazard = 0;
            SafeCopy( reinterpret_cast<const void *>(car + 0xD87), &bits, 1 );
            SafeCopy( reinterpret_cast<const void *>(car + 0xB50), &hazard, 4 );
            const bool side_set[2] = { (bits & 0x08) != 0 || hazard == 3, (bits & 0x10) != 0 || hazard == 3 };
            const std::int32_t half = *reinterpret_cast<const std::int32_t *>(0x005DEB48) / 2;
            const bool phase = half > 0 && ((*reinterpret_cast<const std::int32_t *>(0x006B7C7C) / half) & 1) != 0;
            if (i < m_SignalCar.size() && m_SignalCar[i] != car)
            {
                m_SignalCar[i] = car;
                m_SignalMiss[i].fill( 0 );
            }
            bool front_lit = false;
            float front_z = 0.0f;
            LfspLamp known[16] = {};
            const int count = lamps_fn != nullptr && (m_ConfigTailSignals > 0.0f || m_ConfigTailReverse > 0.0f)
                ? lamps_fn( reinterpret_cast<const void *>(model), known, 16 ) : 0;
            for (int k = 0; k < count; ++k)
            {
                const int n = known[k].number;
                // Reversing light (11.5g): lamp 8 is on in reverse gear (car + 0xD82 == 0, doc/LICHT.md 9.3) and 0 when
                // broken; only cars whose model has the lamp. Lights both sides behind the car in the colour of the lamp.
                if (n == 8)
                {
                    if (lamps[8] != 0 && m_ConfigTailReverse > 0.0f)
                    {
                        float lamp[4] = {};
                        ColorToFloat4( 0xFF000000u | known[k].colour, lamp );
                        const float peak = std::max( lamp[0], std::max( lamp[1], lamp[2] ) );
                        for (std::size_t c = 0; c < 3; ++c)
                        {
                            const float value = (peak < 0.05f ? 1.0f : lamp[c] / peak) * m_ConfigTailReverse;
                            light.m_Left[c] += value;
                            light.m_Right[c] += value;
                        }
                    }
                    continue;
                }
                const bool signal = n >= 4 && n <= 7;
                const bool combined = n == 10 || n == 11;
                if ((!signal && !combined) || n >= static_cast<int>(sizeof( lamps )) || i >= m_SignalCar.size())
                    continue;
                const int side = (n & 1) == 0 ? 0 : 1; // 0 = left (4, 6, 10), 1 = right (5, 7, 11)
                if (!side_set[side])
                    continue;
                std::uint8_t & miss = m_SignalMiss[i][static_cast<std::size_t>(n)];
                // The game lights this lamp now: 6/7 in the opposite phase, unless LFSP removed the NOT (11.5f, 0x43943A).
                const bool rear_inverted = *reinterpret_cast<const std::uint16_t *>(0x0043943A) == 0xD0F7;
                if (((n == 6 || n == 7) && rear_inverted) != phase)
                    miss = lamps[n] != 0 ? 0 : static_cast<std::uint8_t>(std::min( miss + 1, 255 ));
                if (!phase || miss >= 3)
                    continue;

                // Colour of the lamp, brightest channel = 1; black (no colour in the model) -> amber.
                float lamp[4] = {};
                ColorToFloat4( 0xFF000000u | known[k].colour, lamp );
                const float peak = std::max( lamp[0], std::max( lamp[1], lamp[2] ) );
                if (peak < 0.05f)
                {
                    lamp[0] = 1.0f;
                    lamp[1] = 0.55f;
                    lamp[2] = 0.0f;
                }
                else
                {
                    for (std::size_t c = 0; c < 3; ++c)
                        lamp[c] /= peak;
                }

                // Model: x > 0 left (lamps 0, 4, 6), z < 0 front (lamps 0/1). Rear space: x > 0 is the car's left;
                // front space (not turned): x > 0 is its right, z = -model z + forward offset.
                const bool in_front = known[k].pos[2] < 0.0f;
                float * target = in_front ? (side == 0 ? front.m_Right.data() : front.m_Left.data())
                                          : (side == 0 ? light.m_Left.data() : light.m_Right.data());
                for (std::size_t c = 0; c < 3; ++c)
                    target[c] = std::max( target[c], lamp[c] * m_ConfigTailSignals );
                if (in_front)
                {
                    front_lit = true;
                    front_z = std::max( front_z, -known[k].pos[2] );
                }
            }
            if (count > 0 && (m_LampsLogged & (1 << i)) == 0)
            {
                m_LampsLogged |= 1 << i;
                for (int k = 0; k < count; ++k)
                {
                    Log( "Tail glow: racer %u lamp %2d at %.2f %.2f %.2f colour %08X", i, known[k].number, known[k].pos[0],
                        known[k].pos[1], known[k].pos[2], known[k].colour );
                }
            }

            if (light.m_Left[0] + light.m_Left[1] + light.m_Left[2] + light.m_Right[0] + light.m_Right[1] + light.m_Right[2] > 0.0f)
                m_RearLights.push_back( light );
            if (front_lit && m_RearLights.size() < static_cast<std::size_t>(MAX_REAR_LIGHTS))
            {
                // Front light space z = model z + forward offset (CarObjectToLight); the glow starts at the lamp.
                const float offset = front_z + forward_offset;
                front.m_Left[3] = offset > 0.3f && offset < 5.0f ? offset : m_ConfigTailOffset;
                m_RearLights.push_back( front );
            }
        }

        if (static_cast<int>(m_RearLights.size()) != m_RearLightsLogged)
        {
            m_RearLightsLogged = static_cast<int>(m_RearLights.size());
            Log( "Tail glow: %u of %u racers", static_cast<unsigned>(m_RearLights.size()), racers );
        }
    }

    // The game flags the race as night (0x628A28) and has the night track layers that light the meshes. LFSP sets the flag
    // as well for "Night" on a track that is a day track in the game; it has no such layers, so the day path must light it.
    bool NightNative()
    {
        static LfspExport<LfspNightSyntheticFn> synthetic_export( "LfspNightSynthetic" );
        LfspNightSyntheticFn synthetic_fn = nullptr;
        synthetic_export.Get( synthetic_fn );
        return *reinterpret_cast<const std::uint16_t *>(0x00628A28) != 0 && (synthetic_fn == nullptr || synthetic_fn() == 0);
    }

    // The other racers with their light on (PLAN.md 9.11), once per frame.
    void Driver::CollectCarLights()
    {
        FrameLog::Scope frame_section( m_FrameLog, kFrameLights, false );
        if (m_CarLightsFlip == m_FlipCount)
            return;

        m_CarLightsFlip = m_FlipCount;
        m_CarLights.clear();
        m_RearLights.clear();
        if (m_ConfigOpponents == 0 && m_ConfigTailGlow == 0)
            return;

        const std::uint32_t player = *reinterpret_cast<const std::uint32_t *>(0x0065741C);
        const std::uint32_t racers = RacerCount();
        const bool night = NightNative();
        const std::uintptr_t player_car = RacerCar( player );

        // Check the layout of the rotation once against the game's own player matrix: FUN_004526c0 builds it in
        // every night frame (also with the switch off), by day the day path builds it (9.11c).
        if (m_CarMatrixLayout == 0 && player_car != 0)
        {
            if (night || m_GameMatrixFlip == m_FlipCount)
            {
                const auto * game = reinterpret_cast<const float *>(0x0061BCCC);
                float difference[5] = { 1e30f, 1e30f, 1e30f, 1e30f, 1e30f };
                int best = 1;
                for (int layout = 1; layout <= 4; ++layout)
                {
                    float mine[16] = {};
                    if (!CarObjectToLight( player_car, layout, mine ))
                        continue;
                    difference[layout] = 0.0f;
                    for (int i = 0; i < 16; ++i)
                        difference[layout] = std::max( difference[layout], std::abs( mine[i] - game[i] ) );
                    if (difference[layout] < difference[best])
                        best = layout;
                }
                // A stale 0x0061BCCC (built for the previous frame) does not match: try again on later frames.
                ++m_CarMatrixTries;
                m_CarMatrixLayout = difference[best] < 0.05f ? best : (m_CarMatrixTries < 20 ? 0 : -1);
                Log( "Headlights opponents: car matrix check against 0x0061BCCC, difference transposed/row %g, stored/row %g, "
                    "transposed/column %g, stored/column %g -> %d%s (try %d)", difference[1], difference[2], difference[3], difference[4],
                    best, m_CarMatrixLayout > 0 ? "" : m_CarMatrixLayout == 0 ? ", no match yet" : ", no match, opponents off",
                    m_CarMatrixTries );
                if (m_CarMatrixLayout < 0)
                {
                    float position[3] = {};
                    float rotation[9] = {};
                    SafeCopy( reinterpret_cast<const void *>(player_car + 0x330), position, sizeof( position ) );
                    SafeCopy( reinterpret_cast<const void *>(player_car + 0x364), rotation, sizeof( rotation ) );
                    Log( "Headlights opponents:   position %g %g %g, rotation %g %g %g | %g %g %g | %g %g %g, offset %g", position[0],
                        position[1], position[2], rotation[0], rotation[1], rotation[2], rotation[3], rotation[4], rotation[5], rotation[6],
                        rotation[7], rotation[8], *reinterpret_cast<const float *>(0x0061BD50) );
                    for (int row = 0; row < 4; ++row)
                    {
                        Log( "Headlights opponents:   game row %d: %g %g %g %g", row, game[row * 4], game[row * 4 + 1], game[row * 4 + 2],
                            game[row * 4 + 3] );
                    }
                }
            }
        }
        if (m_CarMatrixLayout <= 0)
            return;

        float base[4] = {};
        if (night)
        {
            ColorToFloat4( *reinterpret_cast<const std::uint32_t *>(0x0061BD4C), base );
        }
        else
        {
            ColorToFloat4( 0xFF000000u | m_ConfigDayColour, base );
            for (std::size_t c = 0; c < 3; ++c)
                base[c] *= m_ConfigDayStrength;
        }

        CollectRearLights( racers );

        // Light position: the camera (the light map reaches about 100 units, doc/LICHT.md 8.4); without a camera the player.
        float eye[3] = {};
        {
            std::uintptr_t context = 0;
            std::uintptr_t view = 0;
            if (SafeCopy( reinterpret_cast<const void *>(0x00628130), &context, 4 ) && context != 0 &&
                SafeCopy( reinterpret_cast<const void *>(context + 0x10), &view, 4 ) && view != 0)
                SafeCopy( reinterpret_cast<const void *>(view + 0x10C), eye, sizeof( eye ) );
            if (eye[0] == 0.0f && eye[1] == 0.0f && eye[2] == 0.0f && player_car != 0)
                SafeCopy( reinterpret_cast<const void *>(player_car + 0x330), eye, sizeof( eye ) );
        }
        // '[Lights] CarLightRadius' (B33): was 100, cars further out never lit the road.
        const float reach2 = m_ConfigCarLightRadius * m_ConfigCarLightRadius;
        const std::size_t limit = static_cast<std::size_t>(std::clamp( m_ConfigMaxCarLights, 1, MAX_CAR_LIGHTS ));
        // '[Lights] CarLightFadeStart' (9.11e, doc/LICHT.md 8.4c): full light up to the fade start, then smoothstep down to 0 at
        // CarLightRadius, so a car coming closer does not switch its light on in one frame. Fade start at or beyond the radius:
        // hard cut as before.
        const float fade_start = m_ConfigCarLightFadeStart;
        const float fade_width = m_ConfigCarLightRadius - fade_start;
        const auto distance_fade = [fade_start, fade_width]( float distance2 )
        {
            if (fade_width <= 0.0f)
                return 1.0f;
            const float t = std::clamp( (std::sqrt( distance2 ) - fade_start) / fade_width, 0.0f, 1.0f );
            return 1.0f - t * t * (3.0f - 2.0f * t);
        };

        // Opponents and police first, then the traffic cars (flag 0x10 at car + 0x52C, doc/VERKEHR.md 1), each group nearest
        // to the camera first and only within reach, as many as the limit allows: traffic never pushes out an opponent.
        // Traffic only glows weakly ('TrafficHeadlightGlow') and only in a night race (also a forced one).
        const bool race_night = *reinterpret_cast<const std::uint16_t *>(0x00628A28) != 0;
        const std::int64_t collect_start = PerfNow();
        std::vector<std::pair<float, std::uint32_t>> opponent_order;
        std::vector<std::pair<float, std::uint32_t>> traffic_order;
        std::uint32_t states = 0;
        for (std::uint32_t i = 0; i < racers && m_ConfigOpponents != 0; ++i)
        {
            const std::uintptr_t car = RacerCar( i );
            std::uint8_t lights[2] = {};
            if (car == 0 || i == player || !CarLightsOn( car, lights ))
                continue;
            std::uint8_t kind = 0;
            SafeCopy( reinterpret_cast<const void *>(car + 0x52C), &kind, 1 );
            const bool traffic = (kind & 0x10) != 0;
            if (traffic && (m_ConfigTrafficGlow <= 0.0f || !race_night))
                continue;
            float position[3] = {};
            SafeCopy( reinterpret_cast<const void *>(car + 0x330), position, sizeof( position ) );
            const float dx = position[0] - eye[0], dy = position[1] - eye[1], dz = position[2] - eye[2];
            const float distance2 = dx * dx + dy * dy + dz * dz;
            // Fully faded lights (below one step of 8 bits) take no slot of the limit.
            if (distance2 > reach2 || distance_fade( distance2 ) < 1.0f / 255.0f)
                continue;
            (traffic ? traffic_order : opponent_order).emplace_back( distance2, i );
        }
        std::sort( opponent_order.begin(), opponent_order.end() );
        std::sort( traffic_order.begin(), traffic_order.end() );
        std::uint32_t traffic_lit = 0;
        for (int group = 0; group < 2; ++group)
        {
            const bool traffic = group == 1;
            for (const auto & entry : (traffic ? traffic_order : opponent_order))
            {
                if (m_CarLights.size() >= limit)
                    break;
                const std::uintptr_t car = RacerCar( entry.second );
                CarLight light;
                light.m_Car = car;
                if (!CarObjectToLight( car, m_CarMatrixLayout, light.m_ObjectToLight.data() ))
                    continue;
                // Reach (B33): opponents '[Lights] HeadlightsOpponentsRange', traffic that times 'TrafficHeadlightRange'.
                const float range = traffic ? m_ConfigOpponentsRange * m_ConfigTrafficRange : m_ConfigOpponentsRange;
                if (range > 0.0f && range != 1.0f)
                {
                    // Other reach: scale the forward axis (column 2) of light space, keeping the lamp start (offset 0x0061BD50).
                    const float k = 1.0f / range;
                    const float offset = *reinterpret_cast<const float *>(0x0061BD50);
                    for (int row = 0; row < 3; ++row)
                        light.m_ObjectToLight[static_cast<std::size_t>(row * 4 + 2)] *= k;
                    light.m_ObjectToLight[14] = (light.m_ObjectToLight[14] - offset) * k + offset;
                }
                float tint[3] = { 1.0f, 1.0f, 1.0f };
                LfspTintForCar( car, tint );
                const float strength = (traffic ? m_ConfigTrafficGlow : m_ConfigOpponentsStrength) * distance_fade( entry.first );
                for (std::size_t c = 0; c < 3; ++c)
                    light.m_Colour[c] = base[c] * tint[c] * strength;
                light.m_Colour[3] = 1.0f;
                states |= 1u << entry.second;
                traffic_lit += traffic ? 1 : 0;
                m_CarLights.push_back( light );
            }
        }

        // Cost of the collection (CPU) and the number of active lights, averaged over 600 frames.
        m_CarLightsTicks += PerfNow() - collect_start;
        m_CarLightsActive += static_cast<std::uint64_t>(m_CarLights.size());
        if (++m_CarLightsFrames >= 600)
        {
            LARGE_INTEGER frequency = {};
            ::QueryPerformanceFrequency( &frequency );
            Log( "Car lights: %.1f active on average (limit %zu, reach %.0f, now %u: %u opponents, %u traffic), collection %.1f us per frame",
                static_cast<double>(m_CarLightsActive) / static_cast<double>(m_CarLightsFrames), limit, static_cast<double>(m_ConfigCarLightRadius),
                static_cast<unsigned>(m_CarLights.size()), static_cast<unsigned>(m_CarLights.size()) - traffic_lit, traffic_lit,
                static_cast<double>(m_CarLightsTicks) * 1e6 / std::max( 1.0, static_cast<double>(frequency.QuadPart) ) / static_cast<double>(m_CarLightsFrames) );
            m_CarLightsFrames = 0;
            m_CarLightsTicks = 0;
            m_CarLightsActive = 0;
        }

        if (static_cast<int>(states) != m_CarLightsLogged)
        {
            m_CarLightsLogged = static_cast<int>(states);
            Log( "Headlights opponents: %u of %u racers with light (%s, mask %03X, player %u, traffic with glow %u of %u candidates, %u opponents in reach)",
                static_cast<unsigned>(m_CarLights.size()), racers, night ? "night" : "day", states, player, traffic_lit,
                static_cast<unsigned>(traffic_order.size()), static_cast<unsigned>(opponent_order.size()) );
        }
    }

    bool Driver::PrepareHeadMesh(
        bool day
    )
    {
        // The renderer's EAGL camera (renderer[0], FUN_005393a0) keeps object x view at +0x188 and the
        // projection at +0x148; FUN_005385b0 transforms the vertices with their product into clip space.
        const std::uintptr_t renderer = *reinterpret_cast<const std::uintptr_t *>(0x0069E0D4);
        std::uintptr_t camera = 0;
        float model_view[16] = {};
        float projection_matrix[16] = {};
        bool valid = renderer != 0 && SafeCopy( reinterpret_cast<const void *>(renderer), &camera, 4 ) && camera != 0 &&
            SafeCopy( reinterpret_cast<const void *>(camera + 0x188), model_view, sizeof( model_view ) ) &&
            SafeCopy( reinterpret_cast<const void *>(camera + 0x148), projection_matrix, sizeof( projection_matrix ) );

        // Clip (x, y, w) is affine in the view position: columns 0, 1 and the w column of the projection.
        // At night w is column 3. By day the camera keeps column 3 at (0, 0, 0, 1) and the renderer
        // divides by the depth of column 2 (z = -z view, doc/LICHT.md 7.12).
        const bool affine = std::abs( projection_matrix[3] ) < 1e-6f && std::abs( projection_matrix[7] ) < 1e-6f &&
            std::abs( projection_matrix[11] ) < 1e-6f;
        const int w = affine ? 2 : 3;
        m_HeadWColumn = w;
        if (valid && (m_HeadColumnLogged & (1u << (w + (day ? 4 : 0)))) == 0)
        {
            m_HeadColumnLogged |= 1u << (w + (day ? 4 : 0));
            Log( "Headlights: %s projection, w from column %d: %8.4f %8.4f %8.4f %8.4f | %8.4f %8.4f %8.4f %8.4f | %8.4f %8.4f %8.4f %8.4f | "
                "%8.4f %8.4f %8.4f %8.4f", day ? "day" : "night", w, projection_matrix[0], projection_matrix[1], projection_matrix[2],
                projection_matrix[3], projection_matrix[4], projection_matrix[5], projection_matrix[6], projection_matrix[7], projection_matrix[8],
                projection_matrix[9], projection_matrix[10], projection_matrix[11], projection_matrix[12], projection_matrix[13],
                projection_matrix[14], projection_matrix[15] );
        }
        const float clip_of_view[16] = {
            projection_matrix[0], projection_matrix[1], projection_matrix[w], 0.0f,
            projection_matrix[4], projection_matrix[5], projection_matrix[4 + w], 0.0f,
            projection_matrix[8], projection_matrix[9], projection_matrix[8 + w], 0.0f,
            projection_matrix[12], projection_matrix[13], projection_matrix[12 + w], 1.0f };
        float view_of_clip[16] = {};
        float inverse[16] = {};
        m_HeadFailStep = valid ? 0 : 1;
        valid = valid && InvertAffine( clip_of_view, view_of_clip ) && InvertAffine( model_view, inverse );
        if (!valid && m_HeadFailStep == 0)
            m_HeadFailStep = 2;

        // Viewport of the renderer FUN_00543ae0: x = xc / wc * fx + cx, y = yc / wc * fy + cy.
        float projection[4] = {};
        valid = valid && renderer != 0 && SafeCopy( reinterpret_cast<const void *>(renderer + 0x2C), projection, 8 ) &&
            SafeCopy( reinterpret_cast<const void *>(renderer + 0x38), projection + 2, 8 ) && projection[0] != 0.0f && projection[1] != 0.0f;
        if (!valid && m_HeadFailStep == 0)
            m_HeadFailStep = 3;

        // The map does not depend on the matrices, by day it is loaded even when they are not ready yet.
        const bool map = (valid || day) && UpdateHeadMap( day );
        if (valid && !map)
            m_HeadFailStep = 4;
        valid = valid && map;

        Flush();

        if (!valid)
        {
            if (day && m_DayFailDumps < 3)
            {
                ++m_DayFailDumps;
                Log( "Headlights by day: step %d failed, renderer %08X camera %08X, viewport %g %g %g %g", m_HeadFailStep,
                    static_cast<unsigned>(renderer), static_cast<unsigned>(camera), projection[0], projection[1], projection[2], projection[3] );
                for (int row = 0; row < 4; ++row)
                {
                    Log( "Headlights by day:   model view %10.4f %10.4f %10.4f %10.4f | projection %10.4f %10.4f %10.4f %10.4f",
                        model_view[row * 4], model_view[row * 4 + 1], model_view[row * 4 + 2], model_view[row * 4 + 3],
                        projection_matrix[row * 4], projection_matrix[row * 4 + 1], projection_matrix[row * 4 + 2], projection_matrix[row * 4 + 3] );
                }
            }
            m_HeadMesh = false;
            m_HeadFrameValid = false;
            return false;
        }

        // Screen side (xc, yc, wc, 1) -> view -> object -> headlight space.
        float clip_to_object[16] = {};
        Multiply( view_of_clip, inverse, clip_to_object );
        std::memcpy( m_HeadClipToObject.data(), clip_to_object, sizeof( clip_to_object ) );
        Multiply( clip_to_object, reinterpret_cast<const float *>(0x0061BCCC), m_HeadViewToLight.data() );

        CollectCarLights();
        m_HeadExtraCount = 0;
        for (const CarLight & light : m_CarLights)
        {
            Multiply( clip_to_object, light.m_ObjectToLight.data(), m_HeadExtraViewToLight.data() + m_HeadExtraCount * 16 );
            ++m_HeadExtraCount;
        }
        m_HeadRearCount = 0;
        for (const RearLight & light : m_RearLights)
        {
            Multiply( clip_to_object, light.m_ObjectToLight.data(), m_HeadRearViewToLight.data() + m_HeadRearCount * 16 );
            ++m_HeadRearCount;
        }
        std::memcpy( m_HeadModelView.data(), model_view, sizeof( model_view ) );
        std::memcpy( m_HeadProjectionMatrix.data(), projection_matrix, sizeof( projection_matrix ) );
        std::memcpy( m_HeadProjection.data(), projection, sizeof( projection ) );

        if (day)
        {
            // The values FUN_00452680 sets for a night race (scale x 3.62, z 1.28, colour grey 128),
            // adjusted by 'HeadlightsDayRange', 'HeadlightsDayColour' and 'HeadlightsDayStrength'.
            const std::uint32_t scale_x = 0x4067AE14u;
            const std::uint32_t scale_z = 0x3FA3D70Au;
            std::memcpy( &m_HeadScale[0], &scale_x, sizeof( float ) );
            std::memcpy( &m_HeadScale[1], &scale_z, sizeof( float ) );
            // At night this path only runs for the other cars (player light off): no day range.
            const bool night = NightNative();
            m_HeadScale[0] /= night ? 1.0f : m_ConfigDayRange;
            m_HeadScale[1] /= night ? 1.0f : m_ConfigDayRange;
            if (night)
            {
                // Night through the track path: player light off (flasher) or only the other cars.
                ColorToFloat4( *reinterpret_cast<const std::uint32_t *>(0x0061BD4C), m_HeadColour.data() );
            }
            else
            {
                ColorToFloat4( 0xFF000000u | m_ConfigDayColour, m_HeadColour.data() );
                for (std::size_t c = 0; c < 3; ++c)
                {
                    m_HeadColour[c] *= m_ConfigDayStrength;
                }
            }
        }
        else
        {
            m_HeadScale[0] = *reinterpret_cast<const float *>(0x0061D170);
            m_HeadScale[1] = *reinterpret_cast<const float *>(0x0061E178);
            ColorToFloat4( *reinterpret_cast<const std::uint32_t *>(0x0061BD4C), m_HeadColour.data() );
        }

        ApplyLfspTint();
        ApplyHighBeam();
        if (m_HeadPlayerOff)
        {
            m_HeadColour[0] = m_HeadColour[1] = m_HeadColour[2] = 0.0f;
        }
        m_HeadScale[2] = *reinterpret_cast<const float *>(0x005CEC60);
        m_HeadMesh = true;
        m_HeadFrameValid = true;
        return true;
    }

    void Driver::OnHeadlightFactor(
        int count
    )
    {
        if (m_ConfigHeadlights == 0 || count <= 0)
            return;

        m_HeadCount = 0;
        m_HeadPlayerOff = false;
        if (!PrepareHeadMesh( false ))
            return;

        m_HeadCount = count;

        // Mode 1: the game adds nothing, FUN_00453110 copies the base colour (factor <= 0).
        if (m_ConfigHeadlights == 1)
        {
            std::memset( reinterpret_cast<void *>(0x0061BD60), 0, static_cast<std::size_t>(std::min( count, 4096 )) * sizeof( float ) );
        }
    }

    void Driver::OnBeforeMeshDraw()
    {
        if (!m_DayMesh)
            return;

        // FUN_00543ae0 updates the camera matrices itself (FUN_005393a0), the light is prepared at its
        // first draw into the driver (doc/LICHT.md 7.11).
        Flush();
        m_HeadMesh = false;
        m_DayPending = true;
    }

    void Driver::PrepareDayPending()
    {
        if (!m_DayPending)
            return;

        m_DayPending = false;

        if (PrepareHeadMesh( true ))
        {
            if ((m_DayLogged & 4) == 0)
            {
                m_DayLogged |= 4;
                Log( "Headlights by day: first lit track draw" );
            }
        }
        else
        {
            if ((m_DayLogged & 8) == 0)
            {
                m_DayLogged |= 8;
                Log( "Headlights by day: track draw not lit, step %d failed", m_HeadFailStep );
            }
        }
    }

    // Material of the track mesh drawn next: lamps and light shafts ('[Weather] StormGlowTextures') are not darkened by the
    // storm, the lighthouse beam gets a soft edge ('[Weather] BeamSoftEdge'). Both in batches of their own.
    void Driver::SetTrackGlow(
        std::uint32_t self_lit
    )
    {
        constexpr std::uint32_t BEAM = 0x7368746C; // 'lths', the only light shaft of the tracks (coastal)
        // At night lit windows, lanterns and neon signs stay as bright as by day, like the lighthouse ('[SunShadows] LampsNight').
        const bool night_glow = self_lit != 0 && m_NightLamps && NewTrackLightOn() && IsNightGlow( self_lit );
        const bool glow = night_glow || (self_lit != 0 && std::find( m_ConfigStormGlow.begin(), m_ConfigStormGlow.end(), self_lit ) != m_ConfigStormGlow.end());
        constexpr std::uint32_t BEAM_LAMP = 0x6C68746C; // 'lthl', the lamp of the same lighthouse
        const bool beam = self_lit == BEAM && m_ConfigBeamSoftEdge;
        const bool lighthouse = night_glow || (glow && (self_lit == BEAM || self_lit == BEAM_LAMP));
        if (glow != m_TrackGlow || beam != m_TrackBeam || lighthouse != m_TrackLighthouse)
            Flush();
        m_TrackGlow = glow;
        m_TrackBeam = beam;
        m_TrackLighthouse = lighthouse;
        if ((glow || beam) && m_StormGlowLogged.insert( self_lit ).second)
            Log( "Track light '%.4s': kept bright in the storm %d, soft beam %d", reinterpret_cast<const char *>(&self_lit), glow ? 1 : 0, beam ? 1 : 0 );
    }

    void Driver::OnTrackChunk(
        bool begin,
        int surface,
        std::uint32_t self_lit,
        bool painted_shadow
    )
    {
        SetTrackGlow( begin ? self_lit : 0 );
        m_TrackChunkTexture = nullptr;
        m_TrackLitNext = static_cast<std::uint8_t>(!begin || !NewTrackLightOn() || self_lit != 0 ? 0 : painted_shadow ? 2 : 1);

        // Wet surfaces (16.2a): class of the chunk from its surface (REFLEXION-WETTER.md §6, 16.0b): road 1, 4, 7, 10, 11, 12;
        // rough 2, 3, 5, 9, 13, 15; other track 0, 6, 8, 14; not readable none.
        int next_class = 0;
        if (begin && m_ConfigWetHook)
        {
            m_TrackSurface = surface;
            ++m_WetChunks[surface >= 0 && surface < 16 ? surface : 16];
            constexpr std::uint16_t road = (1u << 1) | (1u << 4) | (1u << 7) | (1u << 10) | (1u << 11) | (1u << 12);
            constexpr std::uint16_t rough = (1u << 2) | (1u << 3) | (1u << 5) | (1u << 9) | (1u << 13) | (1u << 15);
            if (surface >= 0 && surface < 16)
                next_class = (road >> surface) & 1 ? 1 : (rough >> surface) & 1 ? 2 : 3;
        }
        // Snow white goes on the draws inside the chunk draw: batches must not reach across its edges. The same for the
        // wet surfaces, when the class changes.
        if ((m_ConfigSnowWhite && m_WeatherFxOn && m_WeatherFx[7] > 0.0f) || (m_WetFrameOn && next_class != m_TrackClass))
            Flush();
        m_TrackClass = next_class;
        if (!begin)
            m_TrackSurface = -1;
        m_TrackDrawDepth = std::max( m_TrackDrawDepth + (begin ? 1 : -1), 0 );
        if (m_ConfigHeadlightsDay > 0)
            OnDayTrackDraw( begin );
    }

    void Driver::OnDayTrackDraw(
        bool begin
    )
    {
        if (!begin)
        {
            if (m_DayMesh)
            {
                Flush();
                m_HeadMesh = false;
                m_DayMesh = false;
            }
            m_DayPending = false;
            return;
        }

        if (m_ConfigHeadlights == 0 || (m_ConfigHeadlightsDay == 0 && m_ConfigOpponents == 0 && m_ConfigTailGlow == 0))
            return;

        // Also at night: when the player's light is off, the other cars light the track through this path.
        auto * night = reinterpret_cast<std::uint16_t *>(0x00628A28);
        if ((m_DayLogged & 1) == 0)
        {
            m_DayLogged |= 1;
            Log( "Headlights by day: first track chunk draw, night flag %u, player %u", static_cast<unsigned>(*night),
                *reinterpret_cast<const std::uint32_t *>(0x0065741C) );
        }

        const std::uint32_t index = *reinterpret_cast<const std::uint32_t *>(0x0065741C);
        const std::uintptr_t car = RacerCar( index );
        if (car == 0)
        {
            return;
        }

        std::uint8_t lights[2] = {};
        const bool switch_on = CarLightsOn( car, lights );

        if ((m_DayLogged & 2) == 0)
        {
            m_DayLogged |= 2;
            Log( "Headlights by day: player car %08X, light bytes %u %u", static_cast<unsigned>(car), lights[0], lights[1] );
        }

        // The high beam key lights the player's own beam even with the switch off (flasher, 9.10c).
        const bool flasher = UpdateHighBeam() > 0.0f;
        const bool native_night = NightNative();
        const bool player_on = flasher || (!native_night && (m_ConfigHeadlightsDay == 2 || (m_ConfigHeadlightsDay == 1 && switch_on)));

        // Night with the player's light on: the game's own path through FUN_00452910 lights the meshes.
        if (native_night && switch_on)
        {
            return;
        }

        if ((player_on || m_CarMatrixLayout == 0) && !native_night && m_DayLightFlip != m_FlipCount)
        {
            m_DayLightFlip = m_FlipCount;

            // FUN_004526c0 builds the headlight matrix 0x0061BCCC from the car in DAT_0061bcc8, but only
            // in night mode: set the 16 bit night flag for the call. No police light by day.
            *reinterpret_cast<std::uintptr_t *>(0x0061BCC8) = car;
            *reinterpret_cast<float *>(0x0061BD50) = 0.0f;
            const std::uint16_t saved = *night;
            *night = 1;
            reinterpret_cast<void( __cdecl * )()>(0x004526C0)();
            *night = saved;
            *reinterpret_cast<std::uintptr_t *>(0x0061E180) = 0;
            m_GameMatrixFlip = m_FlipCount;
        }

        // Player light off (night, 'HeadlightsDay' 0, or switch off with 1) and no flasher: only the other cars light the track.
        if (!player_on)
        {
            CollectCarLights();
            if (m_CarLights.empty() && m_RearLights.empty())
                return;
        }
        m_HeadPlayerOff = !player_on;

        // The matrices of the chunk are only valid inside it, OnBeforeMeshDraw prepares every draw.
        m_HeadCount = 0;
        m_DayMesh = true;
    }

    void Driver::OnMeshDrawn(
        void * renderer
    )
    {
        if (!m_HeadMesh)
            return;

        // By day the light ends with the world draw, the next one prepares it again.
        if (m_DayMesh)
        {
            if ((m_DayLogged & 16) == 0)
            {
                m_DayLogged |= 16;
                Log( "Headlights by day check: viewport fx %g fy %g cx %g cy %g, w column %d, scale %g %g %g", m_HeadProjection[0],
                    m_HeadProjection[1], m_HeadProjection[2], m_HeadProjection[3], m_HeadWColumn, m_HeadScale[0], m_HeadScale[1], m_HeadScale[2] );
                const auto * vertices = reinterpret_cast<const std::uint8_t *>(renderer) + 0x434;
                for (int i = 0; i < 4; ++i)
                {
                    float tl[4] = {};
                    if (!SafeCopy( vertices + static_cast<std::size_t>(i) * 32, tl, sizeof( tl ) ) || tl[3] <= 0.0f)
                        continue;

                    const float wc = 1.0f / tl[3];
                    const float view[4] = { (tl[0] - m_HeadProjection[2]) * wc / m_HeadProjection[0],
                        (tl[1] - m_HeadProjection[3]) * wc / m_HeadProjection[1], wc, 1.0f };
                    float light[3] = {};
                    for (int column = 0; column < 3; ++column)
                    {
                        light[column] = view[0] * m_HeadViewToLight[column] + view[1] * m_HeadViewToLight[4 + column] +
                            view[2] * m_HeadViewToLight[8 + column] + m_HeadViewToLight[12 + column];
                    }
                    Log( "Headlights by day check: v%d screen %.1f %.1f rhw %.6f -> light %.3f %.3f %.3f", i, tl[0], tl[1], tl[3], light[0],
                        light[1], light[2] );
                }
            }
            Flush();
            m_HeadMesh = false;
            m_DayPending = false;
            return;
        }

        // Check of the reconstruction in the snapshot frame: light space from the vertex array the
        // driver received versus the game's own result in DAT_0061d178 (doc/LICHT.md 7.3).

        Flush();
        m_HeadMesh = false;
    }
}
