// Debug: [SimTrace] (data breakpoints on carSpecs fields), [Debug] ForceCops and [Debug] StateLog.

#include "lfsp_internal.h"

namespace lfsp
{
    // ---- carSpecs tracer ([SimTrace], phase 14 step 2, doc/TOOLS.md) ----
    // Up to 4 fields of the carSpecs of a race car ([car + 0x760] + offset) as data breakpoints DR0–DR3
    // (read/write, 4 bytes) on all threads of the game. The exception handler only counts: per field and EIP,
    // split into "value unchanged after" (read or write of the same value) and "value changed" (write).
    // An own thread sets the breakpoints in the race, renews them every second (new threads), removes them when
    // leaving the race and writes the table to lfsp_simtrace.log every DumpSeconds.
    // EIP is the instruction AFTER the access (data breakpoints are traps).
    constexpr int kTraceSlots = 2048; // per field, open addressing by EIP
    struct TraceHit
    {
        volatile LONG eip;
        volatile LONG same;
        volatile LONG changed;
    };
    TraceHit g_traceHits[4][kTraceSlots] = {};
    volatile LONG g_traceLost = 0;   // hits for which no free place was left
    volatile LONG g_traceTotal = 0;
    volatile LONG g_traceArmed = 0;  // 1 = addresses valid, count hits
    std::uintptr_t g_traceAddr[4] = {};
    std::uintptr_t g_tracePrev[4] = {};  // addresses of the previous race (do not count as foreign)
    volatile LONG g_traceValue[4] = {}; // last seen value per field
    std::string g_tracePath;
    DWORD g_traceSelfBase = 0;  // image of lfsp.asi (to spot hits caused by the handler itself)
    DWORD g_traceSelfSize = 0;

    void TraceCount(int field, std::uintptr_t eip, bool changed)
    {
        TraceHit * table = g_traceHits[field];
        const LONG key = static_cast<LONG>(eip);
        unsigned i = static_cast<unsigned>((eip * 2654435761u) >> 21) & (kTraceSlots - 1);
        for (int probe = 0; probe < kTraceSlots; ++probe, i = (i + 1) & (kTraceSlots - 1))
        {
            const LONG seen = table[i].eip;
            if (seen == key || (seen == 0 && (InterlockedCompareExchange(&table[i].eip, key, 0) == 0 || table[i].eip == key)))
            {
                InterlockedIncrement(changed ? &table[i].changed : &table[i].same);
                return;
            }
        }
        InterlockedIncrement(&g_traceLost);
    }

    // Debug register no. slot from a context
    DWORD & TraceDr(CONTEXT & c, int slot)
    {
        DWORD * dr[4] = { &c.Dr0, &c.Dr1, &c.Dr2, &c.Dr3 };
        return *dr[slot];
    }

    LONG CALLBACK SimTraceVeh(EXCEPTION_POINTERS * info)
    {
        if (info->ExceptionRecord->ExceptionCode != EXCEPTION_SINGLE_STEP)
        {
            return EXCEPTION_CONTINUE_SEARCH;
        }
        CONTEXT & c = *info->ContextRecord;
        // The handler reads the field itself, and the same breakpoint fires again (DR7 stays active during the
        // exception). Only acknowledge hits from LFSP itself, else the handler calls itself without end.
        if (c.Eip - g_traceSelfBase < g_traceSelfSize && (c.Dr6 & ((1u << g_simTraceFieldCount) - 1)) != 0)
        {
            c.Dr6 = 0;
            return EXCEPTION_CONTINUE_EXECUTION;
        }
        const bool hasDr = (c.ContextFlags & CONTEXT_DEBUG_REGISTERS) == CONTEXT_DEBUG_REGISTERS;
        bool mine = false;
        for (int i = 0; i < g_simTraceFieldCount; ++i)
        {
            // only hits on own slots with an own address (dx11z uses DR0 for its measure snapshot)
            if ((c.Dr6 & (1u << i)) == 0 ||
                (hasDr && ((c.Dr7 & (3u << (2 * i))) == 0 ||
                           (TraceDr(c, i) != g_traceAddr[i] && TraceDr(c, i) != g_tracePrev[i]))))
            {
                continue;
            }
            mine = true;
            if (!g_traceArmed || (hasDr && TraceDr(c, i) != g_traceAddr[i]))
            {
                // after removing: else the context of this exception would set the slot again when going on
                if (hasDr)
                {
                    c.Dr7 &= ~(3u << (2 * i));
                }
                continue;
            }
            LONG now = 0;
            __try
            {
                now = *reinterpret_cast<volatile LONG *>(g_traceAddr[i]);
            }
            __except (EXCEPTION_EXECUTE_HANDLER)
            {
                continue;
            }
            const LONG before = InterlockedExchange(&g_traceValue[i], now);
            TraceCount(i, c.Eip, now != before);
            InterlockedIncrement(&g_traceTotal);
        }
        if (!mine)
        {
            return EXCEPTION_CONTINUE_SEARCH;
        }
        c.Dr6 = 0;
        return EXCEPTION_CONTINUE_EXECUTION;
    }

    // Set DR0..DR(n-1)/DR7 on all threads of the game except our own (arm), or clear our own slots.
    // foreign: threads with a foreign breakpoint on one of our slots (LFSP sets nothing there).
    struct TraceApply
    {
        int threads = 0;
        int changed = 0;
        int foreign = 0;
        int failed = 0;
    };

    TraceApply SimTraceApply(bool arm)
    {
        TraceApply r;
        const DWORD pid = GetCurrentProcessId();
        const DWORD self = GetCurrentThreadId();
        HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0);
        if (snap == INVALID_HANDLE_VALUE)
        {
            r.failed = -1;
            return r;
        }
        THREADENTRY32 te = {};
        te.dwSize = sizeof(te);
        for (BOOL ok = Thread32First(snap, &te); ok; ok = Thread32Next(snap, &te))
        {
            if (te.th32OwnerProcessID != pid || te.th32ThreadID == self)
            {
                continue;
            }
            HANDLE t = OpenThread(THREAD_GET_CONTEXT | THREAD_SET_CONTEXT | THREAD_SUSPEND_RESUME, FALSE, te.th32ThreadID);
            if (!t)
            {
                ++r.failed;
                continue;
            }
            ++r.threads;
            // between suspend and resume nothing that takes locks (no log, no memory)
            if (SuspendThread(t) != static_cast<DWORD>(-1))
            {
                CONTEXT c = {};
                c.ContextFlags = CONTEXT_DEBUG_REGISTERS;
                if (GetThreadContext(t, &c))
                {
                    DWORD dr7 = c.Dr7;
                    bool foreign = false;
                    for (int i = 0; i < g_simTraceFieldCount; ++i)
                    {
                        if ((c.Dr7 & (3u << (2 * i))) != 0 && TraceDr(c, i) != g_traceAddr[i] &&
                            TraceDr(c, i) != g_tracePrev[i])
                        {
                            foreign = true;
                        }
                    }
                    if (foreign)
                    {
                        ++r.foreign;
                    }
                    else
                    {
                        for (int i = 0; i < g_simTraceFieldCount; ++i)
                        {
                            dr7 &= ~((3u << (2 * i)) | (0xFu << (16 + 4 * i)));
                            if (arm)
                            {
                                dr7 |= (1u << (2 * i)) | (0xFu << (16 + 4 * i)); // L, RW = 11, LEN = 11 (4 bytes)
                            }
                        }
                        bool change = dr7 != c.Dr7;
                        for (int i = 0; arm && i < g_simTraceFieldCount; ++i)
                        {
                            change = change || TraceDr(c, i) != g_traceAddr[i];
                            TraceDr(c, i) = static_cast<DWORD>(g_traceAddr[i]);
                        }
                        if (change)
                        {
                            c.Dr7 = dr7;
                            if (SetThreadContext(t, &c))
                            {
                                ++r.changed;
                            }
                            else
                            {
                                ++r.failed;
                            }
                        }
                    }
                }
                else
                {
                    ++r.failed;
                }
                ResumeThread(t);
            }
            else
            {
                ++r.failed;
            }
            CloseHandle(t);
        }
        CloseHandle(snap);
        return r;
    }

    // carSpecs of the watched car in the race, else nullptr
    unsigned char * SimTraceSpecs()
    {
        __try
        {
            if (!InRace())
            {
                return nullptr;
            }
            unsigned char * car = nullptr;
            if (g_simTraceCar <= 0)
            {
                car = PlayerCar();
            }
            else
            {
                // list of all cars (with opponents), not kCars: that one only holds the player cars
                car = CarAt(static_cast<std::uint32_t>(g_simTraceCar - 1));
            }
            return car ? *reinterpret_cast<unsigned char **>(car + kCarSpecs) : nullptr;
        }
        __except (EXCEPTION_EXECUTE_HANDLER)
        {
            return nullptr;
        }
    }

    // Read the name and start values of the fields; false if the carSpecs cannot be read
    bool SimTraceRead(const unsigned char * specs, char (&name)[32])
    {
        __try
        {
            std::memcpy(name, specs, sizeof(name) - 1);
            name[sizeof(name) - 1] = 0;
            for (int i = 0; i < g_simTraceFieldCount; ++i)
            {
                g_traceValue[i] = *reinterpret_cast<const volatile LONG *>(specs + g_simTraceFields[i]);
            }
            return true;
        }
        __except (EXCEPTION_EXECUTE_HANDLER)
        {
            return false;
        }
    }

    void SimTraceDump(int races, const std::string & names)
    {
        FILE * f = std::fopen(g_tracePath.c_str(), "w");
        if (!f)
        {
            return;
        }
        std::fprintf(f, "; LFSP SimTrace: accesses to carSpecs (= [car + 0x760], .sim up to 0x147), data breakpoints "
                        "read/write\n");
        std::fprintf(f, "; EIP = instruction AFTER the access. Kind R = value unchanged after (read or write of the same "
                        "value), W = value changed (write)\n");
        std::fprintf(f, "; function names: python simtrace_report.py lfsp_simtrace.log function_map.csv\n");
        std::fprintf(f, "; Car %d, fields", g_simTraceCar);
        for (int i = 0; i < g_simTraceFieldCount; ++i)
        {
            std::fprintf(f, " 0x%03X", g_simTraceFields[i]);
        }
        std::fprintf(f, "\n; Race %d (%s), hits %ld, without place %ld, time %lu ms\n", races, names.c_str(),
                     g_traceTotal, g_traceLost, GetTickCount());
        std::fprintf(f, "; Field EIP         Kind Count\n");
        for (int i = 0; i < g_simTraceFieldCount; ++i)
        {
            std::vector<std::pair<LONG, std::pair<std::uint32_t, char>>> rows;
            for (const TraceHit & h : g_traceHits[i])
            {
                if (h.eip && h.same)
                {
                    rows.push_back({ h.same, { static_cast<std::uint32_t>(h.eip), 'R' } });
                }
                if (h.eip && h.changed)
                {
                    rows.push_back({ h.changed, { static_cast<std::uint32_t>(h.eip), 'W' } });
                }
            }
            std::sort(rows.begin(), rows.end(), [](const auto & a, const auto & b) { return a.first > b.first; });
            if (rows.empty())
            {
                std::fprintf(f, "; 0x%03X no access\n", g_simTraceFields[i]);
            }
            for (const auto & row : rows)
            {
                std::fprintf(f, "0x%03X 0x%08X  %c  %ld\n", g_simTraceFields[i], row.second.first, row.second.second,
                             row.first);
            }
        }
        std::fclose(f);
    }

    DWORD WINAPI SimTraceThread(void *)
    {
        unsigned char * specs = nullptr; // watched carSpecs, nullptr = not set
        bool vehAdded = false;
        int races = 0;
        std::string names;
        DWORD lastApply = 0;
        DWORD lastDump = GetTickCount();
        LONG dumpedTotal = 0;
        for (;;)
        {
            Sleep(100);
            unsigned char * now = SimTraceSpecs();
            const DWORD tick = GetTickCount();
            if (specs && now != specs)
            {
                g_traceArmed = 0;
                const TraceApply r = SimTraceApply(false);
                Log("SimTrace: breakpoints removed (%d threads, %d changed, %d errors), hits so far %ld", r.threads,
                    r.changed, r.failed, g_traceTotal);
                for (int i = 0; i < g_simTraceFieldCount; ++i)
                {
                    g_tracePrev[i] = g_traceAddr[i];
                }
                specs = nullptr;
                SimTraceDump(races, names);
                dumpedTotal = g_traceTotal;
            }
            char name[32] = {};
            if (!specs && now && SimTraceRead(now, name))
            {
                if (!vehAdded)
                {
                    // only now: a handler registered later is at the front of the chain (before the one of dx11z)
                    AddVectoredExceptionHandler(1, &SimTraceVeh);
                    vehAdded = true;
                }
                for (int i = 0; i < g_simTraceFieldCount; ++i)
                {
                    g_traceAddr[i] = reinterpret_cast<std::uintptr_t>(now) + g_simTraceFields[i];
                }
                g_traceArmed = 1;
                const TraceApply r = SimTraceApply(true);
                specs = now;
                ++races;
                names += names.empty() ? "" : "; ";
                names += name;
                lastApply = tick;
                Log("SimTrace: race %d, '%s', carSpecs %p: breakpoints on %d threads (%d set, %d used by others, %d "
                    "errors)", races, name, now, r.threads, r.changed, r.foreign, r.failed);
                if (r.foreign)
                {
                    Log("SimTrace: WARNING %d threads already have breakpoints on DR0-DR%d, no measuring there",
                        r.foreign, g_simTraceFieldCount - 1);
                }
            }
            else if (specs && tick - lastApply >= 1000)
            {
                // catch up with new threads (loading, sound) and lost DR7
                const TraceApply r = SimTraceApply(true);
                lastApply = tick;
                if (r.changed || r.foreign)
                {
                    Log("SimTrace: breakpoints renewed on %d of %d threads (%d used by others)", r.changed, r.threads,
                        r.foreign);
                }
            }
            if (specs && tick - lastDump >= static_cast<DWORD>(g_simTraceDumpSec) * 1000u)
            {
                lastDump = tick;
                if (g_traceTotal != dumpedTotal)
                {
                    dumpedTotal = g_traceTotal;
                    SimTraceDump(races, names);
                }
            }
        }
    }

    // ---- Force the police ([Debug] ForceCops) ----
    // The game loads the police places (.cop) and only sets police if COPS (0x657414) is set at the race start.
    // Police cars are made by the race setup (kRaceSetup): in a single race only with cheat 5, else in some
    // events. ForceCops sets cheat 5 in RaceSetupBefore and, to be safe, COPS = 1 at the start of
    // Sim_RaceInit (0x414DB0, before AI_LoadCopFile).
    constexpr std::uintptr_t kSimRaceInit = 0x414DB0;
    void * g_origSimRaceInit = nullptr;

    void __cdecl ForceCopsBefore()
    {
        int & cops = *reinterpret_cast<int *>(kCops);
        Log("ForceCops: race start, COPS %d -> 1", cops);
        cops = 1;
    }

    __declspec(naked) void HookSimRaceInit()
    {
        __asm {
            pushad
            pushfd
            call ForceCopsBefore
            popfd
            popad
            jmp  g_origSimRaceInit
        }
    }

    // ---- Log menu and mode variables ([Debug] StateLog) ----
    // Read every 100 ms, every change goes to the log (doc/re/OFFEN.md check lines 10, 11, 14): FEGAME_TYPE, RACE_TYPE,
    // return value of the menu, result of PlayGame, Car Chrome, Car Detail, mode kFeMode.
    struct StateVar
    {
        const char * name;
        uintptr_t addr;
    };
    const StateVar kStateVars[] = {
        { "FEGAME_TYPE 0x6573E8", 0x6573E8 }, { "RACE_TYPE 0x6573EC", 0x6573EC },
        { "menu code 0x5DC1C0", 0x5DC1C0 },  { "PlayGame 0x699FC8", 0x699FC8 },
        { "CarChrome 0x657D60", 0x657D60 },   { "CarDetail 0x657D68", 0x657D68 },
        { "COPS 0x657414", 0x657414 },
    };

    // MSVC wants the return at the end (C4716) and at the same time reports it as unreachable (C4702). C4702 comes from
    // the optimiser, so turning it off applies to the whole function.
#pragma warning(push)
#pragma warning(disable : 4702)
    DWORD WINAPI StateLogThread(void *)
    {
        int last[sizeof(kStateVars) / sizeof(kStateVars[0])];
        bool have = false;
        for (;;)
        {
            for (size_t i = 0; i < sizeof(kStateVars) / sizeof(kStateVars[0]); ++i)
            {
                int v = 0;
                __try
                {
                    v = *reinterpret_cast<const int *>(kStateVars[i].addr);
                }
                __except (EXCEPTION_EXECUTE_HANDLER)
                {
                    v = -1;
                }
                if (!have || v != last[i])
                {
                    Log("StateLog: %s = %d (0x%X)%s", kStateVars[i].name, v, v, InRace() ? " in the race" : "");
                    last[i] = v;
                }
            }
            have = true;
            Sleep(100);
        }
        return 0;
    }
#pragma warning(pop)

    void StartStateLog()
    {
        if (!g_stateLog)
        {
            return;
        }
        HANDLE t = CreateThread(nullptr, 0, &StateLogThread, nullptr, 0, nullptr);
        Log("StateLog: Thread %s", t ? "started" : "failed");
        if (t)
        {
            CloseHandle(t);
        }
    }

    void InstallForceCops()
    {
        if (!g_forceCops)
        {
            return;
        }
        static const unsigned char kBytes[] = { 0x56, 0x57, 0xBE, 0x01, 0x00, 0x00, 0x00 }; // push esi; push edi; mov esi, 1
        InstallHook("force the police", kSimRaceInit, kBytes, sizeof(kBytes), reinterpret_cast<void *>(&HookSimRaceInit),
                    &g_origSimRaceInit);
    }

    void StartSimTrace(const std::string & base)
    {
        if (!g_simTrace)
        {
            return;
        }
        g_tracePath = base + "_simtrace.log";
        HMODULE self = nullptr;
        if (GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                               reinterpret_cast<LPCSTR>(&SimTraceVeh), &self))
        {
            const auto * dos = reinterpret_cast<const IMAGE_DOS_HEADER *>(self);
            const auto * nt = reinterpret_cast<const IMAGE_NT_HEADERS *>(reinterpret_cast<const char *>(self) + dos->e_lfanew);
            g_traceSelfBase = reinterpret_cast<DWORD>(self);
            g_traceSelfSize = nt->OptionalHeader.SizeOfImage;
        }
        HANDLE t = CreateThread(nullptr, 0, &SimTraceThread, nullptr, 0, nullptr);
        Log("SimTrace: thread %s, output %s", t ? "started" : "failed", g_tracePath.c_str());
        if (t)
        {
            CloseHandle(t);
        }
    }
}
