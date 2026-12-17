// Debug: [SimTrace] (data breakpoints on carSpecs fields), [Debug] ForceCops and [Debug] StateLog.

#include "lfsp_internal.h"

namespace lfsp
{
    // ---- carSpecs-Tracer ([SimTrace], Phase 14 Stufe 2, doc/TOOLS.md) ----
    // Bis zu 4 Felder der carSpecs eines Rennautos ([car + 0x760] + Offset) als Daten-Haltepunkte DR0–DR3
    // (Lesen/Schreiben, 4 Byte) auf allen Threads des Spiels. Der Exception-Handler zählt nur: je Feld und EIP,
    // getrennt nach "Wert danach unverändert" (Lesen oder Schreiben desselben Werts) und "Wert geändert" (Schreiben).
    // Ein eigener Thread setzt die Haltepunkte im Rennen, erneuert sie jede Sekunde (neue Threads), entfernt sie beim
    // Verlassen des Rennens und schreibt die Tabelle alle DumpSeconds nach lfsp_simtrace.log.
    // EIP ist der Befehl NACH dem Zugriff (Daten-Haltepunkte sind Traps).
    constexpr int kTraceSlots = 2048; // je Feld, offene Adressierung über EIP
    struct TraceHit
    {
        volatile LONG eip;
        volatile LONG same;
        volatile LONG changed;
    };
    TraceHit g_traceHits[4][kTraceSlots] = {};
    volatile LONG g_traceLost = 0;   // Treffer, für die kein Platz mehr frei war
    volatile LONG g_traceTotal = 0;
    volatile LONG g_traceArmed = 0;  // 1 = Adressen gültig, Treffer zählen
    std::uintptr_t g_traceAddr[4] = {};
    std::uintptr_t g_tracePrev[4] = {};  // Adressen des vorigen Rennens (gelten nicht als fremd)
    volatile LONG g_traceValue[4] = {}; // letzter gesehener Wert je Feld
    std::string g_tracePath;
    DWORD g_traceSelfBase = 0;  // Abbild von lfsp.asi (Treffer durch den Handler selbst erkennen)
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

    // Debug-Register Nr. slot aus einem Kontext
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
        // Der Handler liest das Feld selbst, dabei löst derselbe Haltepunkt erneut aus (DR7 bleibt während der
        // Ausnahme aktiv). Treffer aus LFSP selbst nur quittieren, sonst ruft sich der Handler endlos auf.
        if (c.Eip - g_traceSelfBase < g_traceSelfSize && (c.Dr6 & ((1u << g_simTraceFieldCount) - 1)) != 0)
        {
            c.Dr6 = 0;
            return EXCEPTION_CONTINUE_EXECUTION;
        }
        const bool hasDr = (c.ContextFlags & CONTEXT_DEBUG_REGISTERS) == CONTEXT_DEBUG_REGISTERS;
        bool mine = false;
        for (int i = 0; i < g_simTraceFieldCount; ++i)
        {
            // nur Treffer auf eigenen Slots mit eigener Adresse (dx11z benutzt DR0 für seinen Mess-Snapshot)
            if ((c.Dr6 & (1u << i)) == 0 ||
                (hasDr && ((c.Dr7 & (3u << (2 * i))) == 0 ||
                           (TraceDr(c, i) != g_traceAddr[i] && TraceDr(c, i) != g_tracePrev[i]))))
            {
                continue;
            }
            mine = true;
            if (!g_traceArmed || (hasDr && TraceDr(c, i) != g_traceAddr[i]))
            {
                // nach dem Entfernen: der Kontext dieser Exception setzte den Slot sonst beim Fortsetzen wieder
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

    // DR0..DR(n-1)/DR7 auf allen Threads des Spiels außer dem eigenen setzen (arm) bzw. die eigenen Slots löschen.
    // foreign: Threads mit fremdem Haltepunkt auf einem unserer Slots (dort setzt LFSP nichts).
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
            // zwischen Suspend und Resume nichts, was Sperren nimmt (kein Log, kein Speicher)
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
                                dr7 |= (1u << (2 * i)) | (0xFu << (16 + 4 * i)); // L, RW = 11, LEN = 11 (4 Byte)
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

    // carSpecs des beobachteten Autos im Rennen, sonst nullptr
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
                // Liste aller Autos (mit Gegnern), nicht kCars: dort stehen nur die Spielerautos
                car = CarAt(static_cast<std::uint32_t>(g_simTraceCar - 1));
            }
            return car ? *reinterpret_cast<unsigned char **>(car + kCarSpecs) : nullptr;
        }
        __except (EXCEPTION_EXECUTE_HANDLER)
        {
            return nullptr;
        }
    }

    // Name und Ausgangswerte der Felder lesen; false, wenn die carSpecs nicht lesbar sind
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
        std::fprintf(f, "; LFSP SimTrace: Zugriffe auf carSpecs (= [Auto + 0x760], .sim bis 0x147), Daten-Haltepunkte "
                        "Lesen/Schreiben\n");
        std::fprintf(f, "; EIP = Befehl NACH dem Zugriff. Art R = Wert danach unveraendert (Lesen oder Schreiben desselben "
                        "Werts), W = Wert geaendert (Schreiben)\n");
        std::fprintf(f, "; Funktionsnamen: python simtrace_report.py lfsp_simtrace.log function_map.csv\n");
        std::fprintf(f, "; Car %d, Felder", g_simTraceCar);
        for (int i = 0; i < g_simTraceFieldCount; ++i)
        {
            std::fprintf(f, " 0x%03X", g_simTraceFields[i]);
        }
        std::fprintf(f, "\n; Rennen %d (%s), Treffer %ld, ohne Platz %ld, Stand %lu ms\n", races, names.c_str(),
                     g_traceTotal, g_traceLost, GetTickCount());
        std::fprintf(f, "; Feld  EIP         Art  Anzahl\n");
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
                std::fprintf(f, "; 0x%03X ohne Zugriff\n", g_simTraceFields[i]);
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
        unsigned char * specs = nullptr; // beobachtete carSpecs, nullptr = nicht gesetzt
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
                Log("SimTrace: Haltepunkte entfernt (%d Threads, %d geaendert, %d Fehler), Treffer bisher %ld", r.threads,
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
                    // erst jetzt: ein später angemeldeter Handler steht vorn in der Kette (vor dem von dx11z)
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
                Log("SimTrace: Rennen %d, '%s', carSpecs %p: Haltepunkte auf %d Threads (%d gesetzt, %d fremd belegt, %d "
                    "Fehler)", races, name, now, r.threads, r.changed, r.foreign, r.failed);
                if (r.foreign)
                {
                    Log("SimTrace: WARNUNG %d Threads haben schon Haltepunkte auf DR0-DR%d, dort wird nicht gemessen",
                        r.foreign, g_simTraceFieldCount - 1);
                }
            }
            else if (specs && tick - lastApply >= 1000)
            {
                // neue Threads (Laden, Ton) und verlorene DR7 nachziehen
                const TraceApply r = SimTraceApply(true);
                lastApply = tick;
                if (r.changed || r.foreign)
                {
                    Log("SimTrace: Haltepunkte erneuert auf %d von %d Threads (%d fremd belegt)", r.changed, r.threads,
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

    // ---- Polizei erzwingen ([Debug] ForceCops) ----
    // Das Spiel lädt die Polizei-Stellen (.cop) und setzt Polizei nur, wenn COPS (0x657414) beim Rennstart gesetzt ist.
    // Polizeiautos legt der Rennaufbau (kRaceSetup) an: im Einzelrennen nur mit Cheat 5, sonst in einzelnen
    // Veranstaltungen. ForceCops setzt Cheat 5 in RaceSetupBefore und zur Sicherheit COPS = 1 am Anfang von
    // Sim_RaceInit (0x414DB0, vor AI_LoadCopFile).
    constexpr std::uintptr_t kSimRaceInit = 0x414DB0;
    void * g_origSimRaceInit = nullptr;

    void __cdecl ForceCopsBefore()
    {
        int & cops = *reinterpret_cast<int *>(kCops);
        Log("ForceCops: Rennstart, COPS %d -> 1", cops);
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

    // ---- Menü- und Modusvariablen mitschreiben ([Debug] StateLog) ----
    // Alle 100 ms lesen, jede Änderung ins Log (doc/re/OFFEN.md Prüfzeilen 10, 11, 14): FEGAME_TYPE, RACE_TYPE,
    // Rückgabe des Menüs, Ergebnis PlayGame, Car Chrome, Car Detail, Modus kFeMode.
    struct StateVar
    {
        const char * name;
        uintptr_t addr;
    };
    const StateVar kStateVars[] = {
        { "FEGAME_TYPE 0x6573E8", 0x6573E8 }, { "RACE_TYPE 0x6573EC", 0x6573EC },
        { "Menue-Code 0x5DC1C0", 0x5DC1C0 },  { "PlayGame 0x699FC8", 0x699FC8 },
        { "CarChrome 0x657D60", 0x657D60 },   { "CarDetail 0x657D68", 0x657D68 },
        { "COPS 0x657414", 0x657414 },
    };

    // MSVC verlangt die Rückgabe am Ende (C4716) und meldet sie zugleich als unerreichbar (C4702). C4702 kommt vom
    // Optimierer, daher gilt die Abschaltung für die ganze Funktion.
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
                    Log("StateLog: %s = %d (0x%X)%s", kStateVars[i].name, v, v, InRace() ? " im Rennen" : "");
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
        Log("StateLog: Thread %s", t ? "gestartet" : "fehlgeschlagen");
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
        InstallHook("Polizei erzwingen", kSimRaceInit, kBytes, sizeof(kBytes), reinterpret_cast<void *>(&HookSimRaceInit),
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
        Log("SimTrace: Thread %s, Ausgabe %s", t ? "gestartet" : "fehlgeschlagen", g_tracePath.c_str());
        if (t)
        {
            CloseHandle(t);
        }
    }
}
