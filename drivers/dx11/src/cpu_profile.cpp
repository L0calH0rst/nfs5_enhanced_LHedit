#include "cpu_profile.h"

#include <intrin.h>
#include <psapi.h>
#include <tlhelp32.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <map>
#include <vector>

extern HMODULE g_Module;

// File format, one record per line, addresses in hex:
//   M base size name                      module (written at the end)
//   S ms race section eip ret ret ...     sample; return addresses from the innermost call outwards
//   T id main priority affinity start cpu_ms cycles alive ret ret ...
//                                         thread: CPU time and cycles during the recording; the outermost return
//                                         addresses in the game tell which thread function it runs
//   E seconds samples failed stopped_ms tsc_mhz
// The stack is searched for values that point behind a call instruction. It can also find old return addresses that
// were not overwritten yet, so the callers are a good hint and not a proof; the eip itself is exact.

namespace dx11z
{
    namespace
    {
        constexpr std::size_t kStackWords = 2048;  // copied per sample
        constexpr std::size_t kMaxReturns = 24;    // noted per sample
        constexpr std::size_t kThreadReturns = 6;

        struct CodeRange
        {
            std::uintptr_t m_Begin;
            std::uintptr_t m_End;
        };

        struct ThreadEntry
        {
            HANDLE m_Handle = nullptr;
            std::uint64_t m_FirstTime = 0; // 100 ns
            std::uint64_t m_FirstCycles = 0;
            std::uintptr_t m_Start = 0;
            std::vector<std::uintptr_t> m_Returns;
        };

        using NtQueryInformationThreadFn = LONG( WINAPI * )( HANDLE, int, void *, ULONG, ULONG * );
        constexpr int kThreadBasicInformation = 0;
        constexpr int kThreadStartAddress = 9;

        struct ThreadBasic
        {
            LONG m_ExitStatus;
            void * m_Teb;
            void * m_ProcessId;
            void * m_ThreadId;
            ULONG_PTR m_Affinity;
            LONG m_Priority;
            LONG m_BasePriority;
        };

        std::int64_t Ticks()
        {
            LARGE_INTEGER now = {};
            ::QueryPerformanceCounter( &now );
            return now.QuadPart;
        }

        std::uint64_t ThreadTime( HANDLE thread )
        {
            FILETIME created = {}, ended = {}, kernel = {}, user = {};
            if (!::GetThreadTimes( thread, &created, &ended, &kernel, &user ))
                return 0;
            const auto value = []( const FILETIME & t ) { return (static_cast<std::uint64_t>(t.dwHighDateTime) << 32) | t.dwLowDateTime; };
            return value( kernel ) + value( user );
        }

        // The executable sections of a loaded module.
        void AddCode( HMODULE module, std::vector<CodeRange> & ranges )
        {
            if (!module)
                return;
            const auto base = reinterpret_cast<std::uintptr_t>(module);
            const auto * dos = reinterpret_cast<const IMAGE_DOS_HEADER *>(base);
            const auto * nt = reinterpret_cast<const IMAGE_NT_HEADERS *>(base + static_cast<std::uintptr_t>(dos->e_lfanew));
            const IMAGE_SECTION_HEADER * section = IMAGE_FIRST_SECTION( nt );
            for (unsigned i = 0; i < nt->FileHeader.NumberOfSections; ++i, ++section)
                if ((section->Characteristics & IMAGE_SCN_MEM_EXECUTE) != 0 && section->Misc.VirtualSize > 8)
                    ranges.push_back( { base + section->VirtualAddress, base + section->VirtualAddress + section->Misc.VirtualSize } );
        }

        // Moves the calling thread off the physical core(s) 'thread' may run on. False when that leaves no core, also when
        // 'thread' is not bound to a core.
        bool LeaveCoreOf( HANDLE thread )
        {
            GROUP_AFFINITY target = {};
            DWORD_PTR process_mask = 0, system_mask = 0;
            if (!::GetThreadGroupAffinity( thread, &target ) || !::GetProcessAffinityMask( ::GetCurrentProcess(), &process_mask, &system_mask ))
                return false;
            DWORD_PTR avoid = static_cast<DWORD_PTR>(target.Mask);
            DWORD bytes = 0;
            ::GetLogicalProcessorInformation( nullptr, &bytes );
            std::vector<SYSTEM_LOGICAL_PROCESSOR_INFORMATION> cores( bytes / sizeof( SYSTEM_LOGICAL_PROCESSOR_INFORMATION ) );
            if (!cores.empty() && ::GetLogicalProcessorInformation( cores.data(), &bytes ))
                for (const auto & core : cores)
                    if (core.Relationship == RelationProcessorCore && (core.ProcessorMask & target.Mask) != 0)
                        avoid |= core.ProcessorMask;
            const DWORD_PTR rest = process_mask & ~avoid;
            return rest != 0 && ::SetThreadAffinityMask( ::GetCurrentThread(), rest ) != 0;
        }

        // True when 'address' is in one of the ranges and directly behind a call instruction.
        bool IsReturnAddress( std::uintptr_t address, const std::vector<CodeRange> & ranges )
        {
            const auto in = std::find_if( ranges.begin(), ranges.end(),
                [address]( const CodeRange & r ) { return address >= r.m_Begin + 7 && address < r.m_End; } );
            if (in == ranges.end())
                return false;
            const auto * p = reinterpret_cast<const std::uint8_t *>(address);
            if (p[-5] == 0xE8)
                return true;
            // call r/m32: FF /2 with the length that its mod and rm fields ask for.
            const auto indirect = [p]( int length )
            {
                if (p[-length] != 0xFF)
                    return false;
                const int modrm = p[-length + 1];
                if (((modrm >> 3) & 7) != 2)
                    return false;
                const int mod = modrm >> 6;
                const int rm = modrm & 7;
                int expected = 2;
                if (mod != 3 && rm == 4)
                    ++expected;
                if (mod == 1)
                    expected += 1;
                else if (mod == 2 || (mod == 0 && rm == 5) || (mod == 0 && rm == 4 && (p[-length + 2] & 7) == 5))
                    expected += 4;
                return expected == length;
            };
            return indirect( 2 ) || indirect( 3 ) || indirect( 4 ) || indirect( 6 ) || indirect( 7 );
        }

        class ThreadTable
        {
        public:

            ThreadTable( const std::vector<CodeRange> & game ) : m_Game( game )
            {
                m_Query = reinterpret_cast<NtQueryInformationThreadFn>(reinterpret_cast<void *>(
                    ::GetProcAddress( ::GetModuleHandleW( L"ntdll.dll" ), "NtQueryInformationThread" )));
            }

            ~ThreadTable()
            {
                for (auto & [id, entry] : m_Threads)
                    ::CloseHandle( entry.m_Handle );
            }

            ThreadTable( const ThreadTable & ) = delete;
            ThreadTable & operator=( const ThreadTable & ) = delete;

            // Threads not seen yet. first: the recording starts, the CPU time so far does not belong to it.
            void Refresh( bool first )
            {
                const HANDLE snapshot = ::CreateToolhelp32Snapshot( TH32CS_SNAPTHREAD, 0 );
                if (snapshot == INVALID_HANDLE_VALUE)
                    return;
                THREADENTRY32 item = {};
                item.dwSize = sizeof( item );
                for (BOOL ok = ::Thread32First( snapshot, &item ); ok; ok = ::Thread32Next( snapshot, &item ))
                {
                    if (item.th32OwnerProcessID != ::GetCurrentProcessId() || m_Threads.count( item.th32ThreadID ) != 0)
                        continue;
                    // The open handle keeps the times readable after the thread has ended.
                    const HANDLE thread = ::OpenThread( THREAD_QUERY_INFORMATION, FALSE, item.th32ThreadID );
                    if (!thread)
                        continue;
                    ThreadEntry entry;
                    entry.m_Handle = thread;
                    if (first)
                    {
                        entry.m_FirstTime = ThreadTime( thread );
                        ULONG64 cycles = 0;
                        ::QueryThreadCycleTime( thread, &cycles );
                        entry.m_FirstCycles = cycles;
                    }
                    if (m_Query)
                        m_Query( thread, kThreadStartAddress, &entry.m_Start, sizeof( entry.m_Start ), nullptr );
                    m_Threads.emplace( item.th32ThreadID, std::move( entry ) );
                }
                ::CloseHandle( snapshot );
                for (auto & [id, entry] : m_Threads)
                    if (entry.m_Returns.empty())
                        ReadOutermost( entry );
            }

            void Write( FILE * file, DWORD main_thread )
            {
                for (auto & [id, entry] : m_Threads)
                {
                    GROUP_AFFINITY affinity = {};
                    ::GetThreadGroupAffinity( entry.m_Handle, &affinity );
                    ULONG64 cycles = 0;
                    ::QueryThreadCycleTime( entry.m_Handle, &cycles );
                    DWORD code = 0;
                    const bool alive = ::GetExitCodeThread( entry.m_Handle, &code ) && code == STILL_ACTIVE;
                    std::fprintf( file, "T %lu %d %d %llX %08X %.1f %llu %d", id, id == main_thread ? 1 : 0,
                        ::GetThreadPriority( entry.m_Handle ), static_cast<unsigned long long>(affinity.Mask),
                        static_cast<unsigned>(entry.m_Start), static_cast<double>(ThreadTime( entry.m_Handle ) - entry.m_FirstTime) / 10000.0,
                        static_cast<unsigned long long>(cycles - entry.m_FirstCycles), alive ? 1 : 0 );
                    for (const std::uintptr_t address : entry.m_Returns)
                        std::fprintf( file, " %08X", static_cast<unsigned>(address) );
                    std::fprintf( file, "\n" );
                }
            }

        private:

            // The oldest return addresses of the game on the stack of a thread. They do not change while it runs, so it is
            // not stopped for this; ReadProcessMemory fails instead of faulting when the thread ends meanwhile.
            void ReadOutermost( ThreadEntry & entry )
            {
                ThreadBasic basic = {};
                if (!m_Query || m_Query( entry.m_Handle, kThreadBasicInformation, &basic, sizeof( basic ), nullptr ) < 0 || !basic.m_Teb)
                    return;
                NT_TIB tib = {};
                SIZE_T got = 0;
                if (!::ReadProcessMemory( ::GetCurrentProcess(), basic.m_Teb, &tib, sizeof( tib ), &got ) || got != sizeof( tib ) ||
                    reinterpret_cast<void *>(tib.Self) != basic.m_Teb)
                    return;
                const auto base = reinterpret_cast<std::uintptr_t>(tib.StackBase);
                const auto limit = reinterpret_cast<std::uintptr_t>(tib.StackLimit);
                if (base <= limit)
                    return;
                std::uintptr_t words[512] = {};
                const std::size_t count = std::min<std::size_t>( 512, (base - limit) / sizeof( std::uintptr_t ) );
                if (!::ReadProcessMemory( ::GetCurrentProcess(), reinterpret_cast<const void *>(base - count * sizeof( std::uintptr_t )),
                    words, count * sizeof( std::uintptr_t ), &got ))
                    return;
                for (std::size_t i = count; i-- > 0 && entry.m_Returns.size() < kThreadReturns;)
                    if (IsReturnAddress( words[i], m_Game ))
                        entry.m_Returns.push_back( words[i] );
            }

            const std::vector<CodeRange> & m_Game;
            NtQueryInformationThreadFn m_Query = nullptr;
            std::map<DWORD, ThreadEntry> m_Threads;
        };

        void WriteModules( FILE * file )
        {
            std::vector<HMODULE> modules( 1024 );
            DWORD bytes = 0;
            const HANDLE process = ::GetCurrentProcess();
            if (!::EnumProcessModules( process, modules.data(), static_cast<DWORD>(modules.size() * sizeof( HMODULE )), &bytes ))
                return;
            modules.resize( std::min<std::size_t>( modules.size(), bytes / sizeof( HMODULE ) ) );
            for (const HMODULE module : modules)
            {
                MODULEINFO info = {};
                char name[MAX_PATH] = {};
                if (::GetModuleInformation( process, module, &info, sizeof( info ) ) && ::GetModuleBaseNameA( process, module, name, MAX_PATH ))
                    std::fprintf( file, "M %08X %08X %s\n", static_cast<unsigned>(reinterpret_cast<std::uintptr_t>(info.lpBaseOfDll)),
                        static_cast<unsigned>(info.SizeOfImage), name );
            }
        }
    }

    bool CpuProfile::Start( const std::string & path, const int * section, const int * front_end )
    {
        if (m_Thread)
            return false;

        const HANDLE self = ::GetCurrentProcess();
        if (!::DuplicateHandle( self, ::GetCurrentThread(), self, &m_Target,
            THREAD_GET_CONTEXT | THREAD_SUSPEND_RESUME | THREAD_QUERY_INFORMATION, FALSE, 0 ))
            return false;
        m_TargetId = ::GetCurrentThreadId();
        m_StackBase = reinterpret_cast<std::uintptr_t>(reinterpret_cast<const NT_TIB *>(::NtCurrentTeb())->StackBase);
        m_Section = section;
        m_FrontEnd = front_end;
        m_Path = path;
        m_Summary.clear();
        m_StopEvent = ::CreateEventW( nullptr, TRUE, FALSE, nullptr );
        m_DoneEvent = ::CreateEventW( nullptr, TRUE, FALSE, nullptr );

        // The thread holds the module, so the game can free the driver while the thread is still on its last lines.
        HMODULE module = nullptr;
        if (m_StopEvent && m_DoneEvent && ::GetModuleHandleExW( GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS,
            reinterpret_cast<const wchar_t *>(&CpuProfile::ThreadMain), &module ))
        {
            m_Thread = ::CreateThread( nullptr, 0, &CpuProfile::ThreadMain, this, 0, nullptr );
            if (!m_Thread)
                ::FreeLibrary( module );
        }
        if (!m_Thread)
        {
            for (HANDLE * handle : { &m_StopEvent, &m_DoneEvent, &m_Target })
            {
                if (*handle)
                    ::CloseHandle( *handle );
                *handle = nullptr;
            }
            return false;
        }
        return true;
    }

    std::string CpuProfile::Stop()
    {
        if (!m_Thread)
            return std::string();
        ::SetEvent( m_StopEvent );
        // The thread handle is signalled too when the process is ending and has already killed the thread.
        const HANDLE wait[2] = { m_DoneEvent, m_Thread };
        const DWORD result = ::WaitForMultipleObjects( 2, wait, FALSE, INFINITE );
        std::string summary = result == WAIT_OBJECT_0 ? m_Summary : "CPU profile: the thread ended early, file incomplete";
        for (HANDLE * handle : { &m_Thread, &m_StopEvent, &m_DoneEvent, &m_Target })
        {
            ::CloseHandle( *handle );
            *handle = nullptr;
        }
        return summary;
    }

    DWORD WINAPI CpuProfile::ThreadMain( void * parameter )
    {
        auto * self = static_cast<CpuProfile *>(parameter);
        const HANDLE done = self->m_DoneEvent;
        self->Run();
        ::SetEvent( done ); // from here on the object may be gone
        ::FreeLibraryAndExitThread( g_Module, 0 );
    }

    void CpuProfile::Run()
    {
        FILE * file = std::fopen( m_Path.c_str(), "w" );
        if (!file)
        {
            m_Summary = "CPU profile: cannot write " + m_Path;
            return;
        }
        std::setvbuf( file, nullptr, _IOFBF, 1 << 18 );

        std::vector<CodeRange> game;
        AddCode( ::GetModuleHandleW( nullptr ), game );
        std::vector<CodeRange> code = game;
        AddCode( g_Module, code );
        for (const wchar_t * name : { L"nfs5_enhanced.asi", L"lfsp.asi", L"nfsp_texpool.asi" })
            AddCode( ::GetModuleHandleW( name ), code );

        LARGE_INTEGER frequency = {};
        ::QueryPerformanceFrequency( &frequency );
        const double tick_ms = 1000.0 / static_cast<double>(frequency.QuadPart);

        // This thread spins from sample to sample, so it must not get the core of the game thread.
        const bool apart = LeaveCoreOf( m_Target );
        ::SetThreadPriority( ::GetCurrentThread(), apart ? THREAD_PRIORITY_HIGHEST : THREAD_PRIORITY_NORMAL );

        ThreadTable threads( game );
        threads.Refresh( true );
        const std::int64_t start = Ticks();
        const std::uint64_t start_tsc = __rdtsc();
        std::int64_t next_refresh = start + 5 * frequency.QuadPart;

        std::vector<std::uintptr_t> stack( kStackWords );
        std::uint64_t samples = 0;
        std::uint64_t failed = 0;
        std::int64_t stopped = 0;
        std::uint32_t random = 0x9E3779B9u;
        std::int64_t due_tick = start;

        while (::WaitForSingleObject( m_StopEvent, 0 ) == WAIT_TIMEOUT)
        {
            // Exponential gaps with a mean of 1 ms, waited out on the performance counter. Both matter: stopping a thread that
            // sleeps shifts its waking, so with a smallest gap the work right after it was never seen; and timers end on the
            // clock tick of the system, like the waits of the game.
            random = random * 1664525u + 1013904223u;
            const double gap = -std::log( (static_cast<double>(random >> 8) + 1.0) / 16777217.0 );
            due_tick = std::max( due_tick + static_cast<std::int64_t>(std::min( gap, 10.0 ) / tick_ms), Ticks() );
            while (Ticks() < due_tick)
                ::YieldProcessor();

            CONTEXT context = {};
            context.ContextFlags = CONTEXT_CONTROL;
            std::size_t words = 0;
            int section = 0;
            int front_end = 0;

            // Between suspend and resume nothing that takes a lock: no memory, no file, no log.
            const std::int64_t before = Ticks();
            if (::SuspendThread( m_Target ) == static_cast<DWORD>(-1))
            {
                ++failed;
                continue;
            }
            const bool ok = ::GetThreadContext( m_Target, &context ) != FALSE;
            if (ok)
            {
                const std::uintptr_t esp = context.Esp & ~static_cast<std::uintptr_t>(3);
                if (esp < m_StackBase && m_StackBase - esp < 0x01000000u)
                {
                    words = std::min( kStackWords, (m_StackBase - esp) / sizeof( std::uintptr_t ) );
                    std::memcpy( stack.data(), reinterpret_cast<const void *>(esp), words * sizeof( std::uintptr_t ) );
                }
                section = *static_cast<const volatile int *>(m_Section);
                front_end = *static_cast<const volatile int *>(m_FrontEnd);
            }
            ::ResumeThread( m_Target );
            const std::int64_t after = Ticks();
            stopped += after - before;
            if (!ok)
            {
                ++failed;
                continue;
            }

            ++samples;
            std::fprintf( file, "S %.1f %d %d %08lX", static_cast<double>(before - start) * tick_ms, front_end == 0 ? 1 : 0, section, context.Eip );
            std::size_t found = 0;
            for (std::size_t i = 0; i < words && found < kMaxReturns; ++i)
            {
                if (IsReturnAddress( stack[i], code ))
                {
                    std::fprintf( file, " %08X", static_cast<unsigned>(stack[i]) );
                    ++found;
                }
            }
            std::fprintf( file, "\n" );

            if (after >= next_refresh)
            {
                threads.Refresh( false );
                next_refresh = after + 5 * frequency.QuadPart;
            }
        }

        threads.Refresh( false );
        const double ms = static_cast<double>(Ticks() - start) * tick_ms;
        const double mhz = static_cast<double>(__rdtsc() - start_tsc) / (ms * 1000.0);
        threads.Write( file, m_TargetId );
        WriteModules( file );
        std::fprintf( file, "E %.3f %llu %llu %.1f %.1f\n", ms / 1000.0, static_cast<unsigned long long>(samples),
            static_cast<unsigned long long>(failed), static_cast<double>(stopped) * tick_ms, mhz );
        const bool written = std::ferror( file ) == 0;
        std::fclose( file );

        char line[512] = {};
        std::snprintf( line, sizeof( line ), "CPU profile: %llu samples in %.1f s, %llu failed, game thread stopped %.2f %% of the time%s; file ",
            static_cast<unsigned long long>(samples), ms / 1000.0, static_cast<unsigned long long>(failed),
            ms > 0.0 ? 100.0 * static_cast<double>(stopped) * tick_ms / ms : 0.0, written ? "" : ", WRITE ERROR" );
        m_Summary = line + m_Path;
    }
}
