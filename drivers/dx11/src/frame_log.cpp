#include "frame_log.h"

#include <algorithm>
#include <cstdarg>
#include <cstdio>
#include <cmath>

namespace dx11z
{
    namespace
    {
        constexpr std::uint8_t kEndMark = 0xFF;
        constexpr int kInitialStamps = 64;

        std::int64_t Now()
        {
            LARGE_INTEGER now = {};
            ::QueryPerformanceCounter( &now );
            return now.QuadPart;
        }
    }

    const char * FrameSectionName( int section )
    {
        static const char * const names[kFrameSectionCount + 1] = { "world", "cars", "carrefl", "water", "wetroad", "ao", "clouds", "precip",
            "particles", "sky", "lights", "sun", "present", "unassigned" };
        return section >= 0 && section <= kFrameSectionCount ? names[section] : "?";
    }

    FrameLog::~FrameLog()
    {
        m_File.Close();
        ReleaseQueries();
    }

    double FrameLog::Seconds() const
    {
        return m_Recording ? static_cast<double>(Now() - m_StartTick) * m_TickMs / 1000.0 : 0.0;
    }

    bool FrameLog::Begin( FrameSection section, bool gpu )
    {
        if (!m_Recording)
            return false;
        m_Stack.push_back( { section, gpu } );
        Switch();
        return true;
    }

    void FrameLog::End()
    {
        if (!m_Recording || m_Stack.empty())
            return;
        m_Stack.pop_back();
        Switch();
    }

    // CPU time up to now to the section it was in; the innermost section is the CPU section, the innermost one with
    // GPU work the GPU section, a timestamp where that changes.
    void FrameLog::Switch()
    {
        const std::int64_t now = Now();
        Slot & slot = m_Slot[m_Current];
        slot.m_Cpu[m_Section] += static_cast<double>(now - m_LastTick) * m_TickMs;
        m_LastTick = now;
        m_Section = m_Stack.empty() ? kFrameWorld : m_Stack.back().m_Section;
        int gpu = kFrameWorld;
        for (auto it = m_Stack.rbegin(); it != m_Stack.rend(); ++it)
        {
            if (it->m_Gpu)
            {
                gpu = it->m_Section;
                break;
            }
        }
        m_GpuSection = gpu;
    }

    void FrameLog::StampSection()
    {
        if (!m_Recording)
        {
            m_Stamped = m_GpuSection;
            return;
        }
        Mark( m_GpuSection );
    }

    void FrameLog::Mark( int section )
    {
        Slot & slot = m_Slot[m_Current];
        if (!slot.m_FrameOpen)
            return;
        // The last stamp is kept for the end of the frame, the one before for 'unassigned': the GPU time from there on
        // belongs to no section (instead of to the last one marked).
        const bool end = section == kEndMark;
        if (!end && slot.m_Overflow)
        {
            ++slot.m_Lost;
            m_Stamped = section; // counted once per change, the GPU time stays unassigned
            return;
        }
        if (!end && slot.m_Marks >= kMaxMarks - 2)
        {
            slot.m_Overflow = true;
            ++slot.m_Lost;
            section = kFrameUnassigned;
        }
        if (slot.m_Marks >= static_cast<int>(slot.m_Stamps.size()))
        {
            const D3D11_QUERY_DESC desc = { D3D11_QUERY_TIMESTAMP, 0 };
            ID3D11Query * query = nullptr;
            if (FAILED( m_Device->CreateQuery( &desc, &query ) ) || !query)
            {
                ++slot.m_Lost;
                if (!end)
                    m_Stamped = section;
                return;
            }
            slot.m_Stamps.push_back( query );
            slot.m_Sections.push_back( 0 );
        }
        m_Context->End( slot.m_Stamps[slot.m_Marks] );
        slot.m_Sections[slot.m_Marks] = static_cast<std::uint8_t>(section);
        ++slot.m_Marks;
        if (!end)
            m_Stamped = section;
    }

    bool FrameLog::Start( ID3D11Device * device, ID3D11DeviceContext * context, const std::string & folder )
    {
        if (m_Recording || !device || !context)
            return false;

        if (device != m_Device)
            ReleaseQueries();
        m_Device = device;
        m_Context = context;

        for (Slot & slot : m_Slot)
        {
            if (!slot.m_Disjoint)
            {
                const D3D11_QUERY_DESC desc = { D3D11_QUERY_TIMESTAMP_DISJOINT, 0 };
                if (FAILED( m_Device->CreateQuery( &desc, &slot.m_Disjoint ) ))
                    return false;
            }
            while (static_cast<int>(slot.m_Stamps.size()) < kInitialStamps)
            {
                const D3D11_QUERY_DESC desc = { D3D11_QUERY_TIMESTAMP, 0 };
                ID3D11Query * query = nullptr;
                if (FAILED( m_Device->CreateQuery( &desc, &query ) ) || !query)
                    break;
                slot.m_Stamps.push_back( query );
                slot.m_Sections.push_back( 0 );
            }
            slot.m_Pending = false;
            slot.m_FrameOpen = false;
        }

        SYSTEMTIME time = {};
        ::GetLocalTime( &time );
        char name[64] = {};
        std::snprintf( name, sizeof( name ), "dx11z_frames_%04u%02u%02u_%02u%02u%02u.csv", time.wYear, time.wMonth, time.wDay,
            time.wHour, time.wMinute, time.wSecond );
        m_Path = folder + name;
        m_FileOpen = m_File.Open( m_Path );
        if (!m_FileOpen)
            return false;
        m_File.Start();
        m_Row.clear();

        Add( "frame,time_s,race,frame_ms,present_ms" );
        for (int s = 0; s < kFrameSectionCount; ++s)
            Add( ",cpu_%s", FrameSectionName( s ) );
        Add( ",gpu_total" );
        for (int s = 0; s <= kFrameSectionCount; ++s)
            Add( ",gpu_%s", FrameSectionName( s ) );
        Add( ",marks,lost_marks,batches,vertices,scene_draws,gpu_commands,pipelines,state_sets,state_same,flush_ms,pipeline_ms,bind_ms,uploads,upload_ms,log_lines,log_ms" );
        m_File.Write( m_Row.c_str() );

        LARGE_INTEGER frequency = {};
        ::QueryPerformanceFrequency( &frequency );
        m_TickMs = 1000.0 / static_cast<double>(frequency.QuadPart);

        m_FrameTimes.clear();
        m_FrameTimes.reserve( 1 << 16 );
        std::fill( std::begin( m_CpuSum ), std::end( m_CpuSum ), 0.0 );
        std::fill( std::begin( m_GpuSum ), std::end( m_GpuSum ), 0.0 );
        m_GpuTotalSum = 0.0;
        m_MarkSum = 0.0;
        m_PresentSum = 0.0;
        m_GpuFrames = 0;
        m_GpuMissing = 0;
        m_LostMarks = 0;
        m_Frames = 0;
        m_Stack.clear();
        m_Section = kFrameWorld;
        m_GpuSection = kFrameWorld;
        m_Stamped = kFrameWorld;
        m_Current = 0;
        m_Oldest = 0;
        m_StartTick = Now();
        m_StartTsc = __rdtsc();
        std::fill( std::begin( m_CountSum ), std::end( m_CountSum ), 0.0 );
        std::fill( std::begin( m_TimerOn ), std::end( m_TimerOn ), false );
        m_FrameTick = m_StartTick;
        m_Recording = true;
        OpenFrame();
        return true;
    }

    void FrameLog::OpenFrame()
    {
        Slot & slot = m_Slot[m_Current];
        // All slots still wait for the GPU: this one is the oldest, wait for it.
        if (slot.m_Pending)
        {
            ReadSlot( slot, true );
            m_Oldest = (m_Oldest + 1) % kSlots;
        }
        slot.m_Marks = 0;
        slot.m_Lost = 0;
        slot.m_Overflow = false;
        std::fill( std::begin( slot.m_Cpu ), std::end( slot.m_Cpu ), 0.0 );
        m_Counts = FrameCounts();
        m_Context->Begin( slot.m_Disjoint );
        slot.m_FrameOpen = true;
        m_LastTick = Now();
        Mark( m_GpuSection );
    }

    void FrameLog::BeforePresent()
    {
        if (!m_Recording)
            return;
        Switch();
        Slot & slot = m_Slot[m_Current];
        Mark( kEndMark );
        m_Context->End( slot.m_Disjoint );
        slot.m_FrameOpen = false;
        m_PresentTick = Now();
    }

    void FrameLog::AfterPresent( bool race )
    {
        if (!m_Recording)
            return;
        Slot & slot = m_Slot[m_Current];
        if (slot.m_FrameOpen)
            return; // no BeforePresent
        const std::int64_t now = Now();
        slot.m_PresentMs = static_cast<double>(now - m_PresentTick) * m_TickMs;
        slot.m_FrameMs = static_cast<double>(now - m_FrameTick) * m_TickMs;
        slot.m_Time = static_cast<double>(m_FrameTick - m_StartTick) * m_TickMs / 1000.0;
        slot.m_Frame = m_Frames++;
        slot.m_Race = race;
        slot.m_Pending = true;
        m_FrameTimes.push_back( static_cast<float>(slot.m_FrameMs) );
        m_PresentSum += slot.m_PresentMs;
        for (int s = 0; s < kFrameSectionCount; ++s)
            m_CpuSum[s] += slot.m_Cpu[s];
        m_LostMarks += static_cast<std::uint64_t>(slot.m_Lost);
        m_MarkSum += slot.m_Marks;
        slot.m_Counts = m_Counts;
        m_TscMs = static_cast<double>(now - m_StartTick) * m_TickMs / static_cast<double>(std::max<std::uint64_t>( 1, __rdtsc() - m_StartTsc ));
        const double counts[7] = { static_cast<double>(m_Counts.m_Batches), static_cast<double>(m_Counts.m_Vertices),
            static_cast<double>(m_Counts.m_SceneDraws), static_cast<double>(m_Counts.m_GpuCommands), static_cast<double>(m_Counts.m_Pipelines),
            static_cast<double>(m_Counts.m_Sets), static_cast<double>(m_Counts.m_SetsSame) };
        for (int c = 0; c < 7; ++c)
            m_CountSum[c] += counts[c];
        for (int t = 0; t < kTimerCount; ++t)
            m_CountSum[7 + t] += static_cast<double>(m_Counts.m_Time[t]);
        m_FrameTick = now;

        // Rows in frame order: read from the oldest frame on until one is not done yet.
        while (m_Slot[m_Oldest].m_Pending && ReadSlot( m_Slot[m_Oldest], false ))
            m_Oldest = (m_Oldest + 1) % kSlots;

        m_Current = (m_Current + 1) % kSlots;
        OpenFrame();
    }

    bool FrameLog::ReadSlot( Slot & slot, bool wait )
    {
        const UINT flags = wait ? 0u : static_cast<UINT>(D3D11_ASYNC_GETDATA_DONOTFLUSH);
        const std::int64_t give_up = Now() + static_cast<std::int64_t>(500.0 / m_TickMs);
        bool gpu = true;
        // S_FALSE = not done yet: without wait the frame stays pending, with wait try again up to 0.5 s.
        const auto get = [&]( ID3D11Query * query, void * data, UINT size ) -> int
        {
            for (;;)
            {
                const HRESULT hr = m_Context->GetData( query, data, size, flags );
                if (hr == S_OK)
                    return 1;
                if (hr != S_FALSE)
                    return -1;
                if (!wait)
                    return 0;
                if (Now() > give_up)
                    return -1;
                ::Sleep( 0 );
            }
        };

        D3D11_QUERY_DATA_TIMESTAMP_DISJOINT disjoint = {};
        const int got = get( slot.m_Disjoint, &disjoint, sizeof( disjoint ) );
        if (got == 0)
            return false;
        if (got < 0 || disjoint.Disjoint || disjoint.Frequency == 0 || slot.m_Marks < 2)
            gpu = false;

        std::uint64_t stamps[kMaxMarks] = {};
        for (int i = 0; gpu && i < slot.m_Marks; ++i)
        {
            const int r = get( slot.m_Stamps[i], &stamps[i], sizeof( std::uint64_t ) );
            if (r == 0)
                return false;
            if (r < 0)
                gpu = false;
        }

        double gpu_ms[kFrameSectionCount + 1] = {};
        double total = 0.0;
        if (gpu)
        {
            const double ms = 1000.0 / static_cast<double>(disjoint.Frequency);
            for (int i = 0; i + 1 < slot.m_Marks; ++i)
            {
                const int s = slot.m_Sections[i];
                if (s <= kFrameSectionCount && stamps[i + 1] >= stamps[i])
                    gpu_ms[s] += static_cast<double>(stamps[i + 1] - stamps[i]) * ms;
            }
            total = stamps[slot.m_Marks - 1] >= stamps[0] ? static_cast<double>(stamps[slot.m_Marks - 1] - stamps[0]) * ms : 0.0;
            ++m_GpuFrames;
            m_GpuTotalSum += total;
            for (int s = 0; s <= kFrameSectionCount; ++s)
                m_GpuSum[s] += gpu_ms[s];
        }
        else
            ++m_GpuMissing;

        WriteRow( slot, gpu, gpu_ms, total );
        slot.m_Pending = false;
        return true;
    }

    void FrameLog::WriteRow( const Slot & slot, bool gpu, const double * gpu_ms, double gpu_total )
    {
        if (!m_FileOpen)
            return;
        m_Row.clear();
        Add( "%llu,%.4f,%d,%.3f,%.3f", static_cast<unsigned long long>(slot.m_Frame), slot.m_Time,
            slot.m_Race ? 1 : 0, slot.m_FrameMs, slot.m_PresentMs );
        for (int s = 0; s < kFrameSectionCount; ++s)
            Add( ",%.3f", slot.m_Cpu[s] );
        if (gpu)
        {
            Add( ",%.3f", gpu_total );
            for (int s = 0; s <= kFrameSectionCount; ++s)
                Add( ",%.3f", gpu_ms[s] );
        }
        else
        {
            for (int s = 0; s <= kFrameSectionCount + 1; ++s)
                Add( "," );
        }
        const FrameCounts & c = slot.m_Counts;
        Add( ",%d,%d,%u,%u,%u,%u,%u,%u,%u,%.3f,%.3f,%.3f,%u,%.3f,%u,%.3f", slot.m_Marks, slot.m_Lost, c.m_Batches, c.m_Vertices,
            c.m_SceneDraws, c.m_GpuCommands, c.m_Pipelines, c.m_Sets, c.m_SetsSame, static_cast<double>(c.m_Time[kTimerFlush]) * m_TscMs,
            static_cast<double>(c.m_Time[kTimerPipeline]) * m_TscMs, static_cast<double>(c.m_Time[kTimerBind]) * m_TscMs,
            c.m_Uploads, static_cast<double>(c.m_Time[kTimerUpload]) * m_TscMs, c.m_LogLines, static_cast<double>(c.m_Time[kTimerLog]) * m_TscMs );
        m_File.Write( m_Row.c_str() );
    }

    void FrameLog::Add(
        const char * format,
        ...
    )
    {
        char text[512];
        va_list args;
        va_start( args, format );
        std::vsnprintf( text, sizeof( text ), format, args );
        va_end( args );
        m_Row += text;
    }

    std::string FrameLog::Stop()
    {
        if (!m_Recording)
            return std::string();

        // The frame begun after the last Present has no row.
        Slot & open = m_Slot[m_Current];
        if (open.m_FrameOpen)
        {
            m_Context->End( open.m_Disjoint );
            open.m_FrameOpen = false;
        }
        for (int i = 0; i < kSlots; ++i)
        {
            Slot & slot = m_Slot[m_Oldest];
            if (slot.m_Pending)
                ReadSlot( slot, true );
            m_Oldest = (m_Oldest + 1) % kSlots;
        }
        m_Recording = false;
        m_Stack.clear();
        m_Section = kFrameWorld;
        m_GpuSection = kFrameWorld;
        m_Stamped = kFrameWorld;
        m_File.Close();
        m_FileOpen = false;

        const std::size_t n = m_FrameTimes.size();
        char line[1024] = {};
        if (n == 0)
        {
            std::snprintf( line, sizeof( line ), "Frame log: no frames, file %s", m_Path.c_str() );
            return line;
        }

        const double seconds = static_cast<double>(m_FrameTick - m_StartTick) * m_TickMs / 1000.0;
        std::vector<float> sorted = m_FrameTimes;
        std::sort( sorted.begin(), sorted.end() );
        const auto percentile = [&]( double p )
        {
            const std::size_t i = std::min( n - 1, static_cast<std::size_t>(p * static_cast<double>(n - 1) + 0.5) );
            return static_cast<double>(sorted[i]);
        };
        double sum = 0.0;
        std::size_t over16 = 0, over33 = 0;
        for (float t : sorted)
        {
            sum += t;
            over16 += t > 1000.0f / 60.0f ? 1 : 0;
            over33 += t > 1000.0f / 30.0f ? 1 : 0;
        }
        const std::size_t worst = std::max<std::size_t>( 1, n / 100 );
        double worst_sum = 0.0;
        for (std::size_t i = n - worst; i < n; ++i)
            worst_sum += sorted[i];
        const double low = worst_sum > 0.0 ? 1000.0 * static_cast<double>(worst) / worst_sum : 0.0;

        std::string text;
        std::snprintf( line, sizeof( line ),
            "Frame log: %zu frames in %.1f s = %.1f fps; frame ms mean %.2f, p50 %.2f, p99 %.2f, p99.9 %.2f, max %.2f; 1%% low %.1f fps; "
            "%zu frames over 16.7 ms, %zu over 33.3 ms; in Present %.2f ms",
            n, seconds, seconds > 0.0 ? static_cast<double>(n) / seconds : 0.0, sum / static_cast<double>(n), percentile( 0.5 ),
            percentile( 0.99 ), percentile( 0.999 ), static_cast<double>(sorted.back()), low, over16, over33,
            m_PresentSum / static_cast<double>(n) );
        text = line;
        text += "\nFrame log: CPU ms per frame";
        for (int s = 0; s < kFrameSectionCount; ++s)
        {
            std::snprintf( line, sizeof( line ), " %s %.3f", FrameSectionName( s ), m_CpuSum[s] / static_cast<double>(n) );
            text += line;
        }
        if (m_GpuFrames > 0)
        {
            const double g = static_cast<double>(m_GpuFrames);
            std::snprintf( line, sizeof( line ), "\nFrame log: GPU ms per frame (%llu frames, %llu without) total %.3f",
                static_cast<unsigned long long>(m_GpuFrames), static_cast<unsigned long long>(m_GpuMissing), m_GpuTotalSum / g );
            text += line;
            for (int s = 0; s <= kFrameSectionCount; ++s)
            {
                std::snprintf( line, sizeof( line ), " %s %.3f", FrameSectionName( s ), m_GpuSum[s] / g );
                text += line;
            }
        }
        else
            text += "\nFrame log: no GPU times (timestamp queries never done or disjoint)";
        const double f = static_cast<double>(n);
        std::snprintf( line, sizeof( line ), "\nFrame log: work per frame: %.0f batches, %.0f vertices, %.0f scene draws, %.0f GPU commands, "
            "%.0f pipelines, %.0f state calls (%.0f set the same again); Flush %.3f ms, in it ApplyPipeline %.3f ms, in it the state block %.3f ms",
            m_CountSum[0] / f, m_CountSum[1] / f, m_CountSum[2] / f, m_CountSum[3] / f, m_CountSum[4] / f, m_CountSum[5] / f, m_CountSum[6] / f,
            m_CountSum[7] * m_TscMs / f, m_CountSum[8] * m_TscMs / f, m_CountSum[9] * m_TscMs / f );
        text += line;
        std::snprintf( line, sizeof( line ), "\nFrame log: %.0f GPU stamps per frame, %llu section changes without one; file %s",
            m_MarkSum / static_cast<double>(n), static_cast<unsigned long long>(m_LostMarks), m_Path.c_str() );
        text += line;
        return text;
    }

    void FrameLog::ReleaseQueries()
    {
        for (Slot & slot : m_Slot)
        {
            if (slot.m_Disjoint)
                slot.m_Disjoint->Release();
            slot.m_Disjoint = nullptr;
            for (ID3D11Query * query : slot.m_Stamps)
                query->Release();
            slot.m_Stamps.clear();
            slot.m_Sections.clear();
            slot.m_Pending = false;
            slot.m_FrameOpen = false;
        }
        m_Device = nullptr;
        m_Context = nullptr;
    }

    std::string FrameLog::Release()
    {
        std::string summary = Stop();
        ReleaseQueries();
        return summary;
    }
}
