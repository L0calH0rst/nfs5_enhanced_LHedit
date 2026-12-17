// More than 9 cars ([Cars] MaxCars, 12.4): the moved car list and descriptions, and the replay side files.

#include "lfsp_internal.h"

namespace lfsp
{
    // ---- Mehr als 9 Autos (12.4, VERKEHR.md §6.6) ----
    // Die Beschreibungen (0x65808C, 9 x 0x580) sind das Ende des Rennzustands 0x6573E8 (0x3E24 Byte). Der Block wird
    // gelöscht (2 x PUSH 0x3E24) und für Wiederholung/Neustart nach 0x5E9A20 kopiert (3 x sichern, 1 x zurück). Der
    // Rennzustand bleibt am Platz; an diesen Stellen gleicht LFSP die verlegten Beschreibungen ab: 0..8 mit dem alten
    // Bereich (damit die Kopie und damit Wiederholungsdateien die ersten 9 enthalten), 9.. mit einem Schattenpuffer.
    constexpr std::uint32_t kDescRegion = 7;           // Index von DESC in carlimit_table.h
    constexpr std::uintptr_t kDescOld = 0x65808C;
    constexpr std::uint32_t kDescSize = 0x580;
    std::uint8_t * g_descShadow = nullptr;

    std::uint32_t RegionNewSize(std::uint32_t r)
    {
        return kCarLimitRegionElem[r] * kCarLimitRegionFactor[r] * static_cast<std::uint32_t>(g_maxCars);
    }

    void __cdecl DescSave()
    {
        std::memcpy(reinterpret_cast<void *>(kDescOld), g_carLimitNew[kDescRegion], kGameCars * kDescSize);
        std::memcpy(g_descShadow, g_carLimitNew[kDescRegion] + kGameCars * kDescSize, (g_maxCars - kGameCars) * kDescSize);
    }

    void __cdecl DescRestore()
    {
        std::memcpy(g_carLimitNew[kDescRegion], reinterpret_cast<void *>(kDescOld), kGameCars * kDescSize);
        std::memcpy(g_carLimitNew[kDescRegion] + kGameCars * kDescSize, g_descShadow, (g_maxCars - kGameCars) * kDescSize);
    }

    void __cdecl DescClear()
    {
        std::memset(g_carLimitNew[kDescRegion], 0, static_cast<std::size_t>(g_maxCars) * kDescSize);
    }

    // Ersetzt MOV ECX,0xF89 vor REP MOVSD Rennzustand -> 0x5E9A20
    __declspec(naked) void DescSaveStub()
    {
        __asm {
            pushad
            pushfd
            call DescSave
            popfd
            popad
            mov ecx, 0xF89
            ret
        }
    }

    // Ersetzt MOV dword ptr [0x5E99FC],0 / REP MOVSD (0x5E9A20 -> Rennzustand, 0x413DC5) und gleicht danach ab
    __declspec(naked) void DescRestoreStub()
    {
        __asm {
            mov dword ptr ds:[0x5E99FC], 0
            rep movsd
            pushad
            pushfd
            call DescRestore
            popfd
            popad
            ret
        }
    }

    // Ersetzt PUSH 0x3E24 (Länge beim Löschen des Rennzustands): legt 0x3E24 unter die Rücksprungadresse
    __declspec(naked) void DescClearStub()
    {
        __asm {
            push dword ptr [esp]
            mov dword ptr [esp + 4], 0x3E24
            pushad
            pushfd
            call DescClear
            popfd
            popad
            ret
        }
    }

    // dx11z und nfs5_enhanced (Interpolation) holen die verlegte Liste über LfspCarList. Wer die alte Stelle 0x5E8B34
    // liest (tyresmoke.cpp, dx11z und nfs5_enhanced ohne den Export), findet dort die ersten 9 Einträge.
    // Nach jedem Eintrag (Sim_SortCarIntoLists, cdecl) spiegelt LFSP die ersten 9 der verlegten Liste dorthin zurück.
    using CarAddFn = void(__cdecl *)(int);
    CarAddFn g_origCarAdd = nullptr;

    void __cdecl HookCarAdd(int car)
    {
        g_origCarAdd(car);
        std::memcpy(reinterpret_cast<void *>(kCarList), g_carLimitNew[0], kGameCars * 4);
    }

    // Gespeicherte Wiederholungen: die Datei enthält nur die Rennzustands-Kopie mit 9 Beschreibungen. LFSP legt
    // die übrigen in lfsp_replays\<Prüfsumme der Kopie>.bin ab und lädt sie wieder (File_GameSaveQuiet schreibt,
    // Game_LoadReplayFile lädt nach 0x5E9A20). Fehlt die Datei bei mehr als 9 Autos, wird NUMCARS der Kopie auf 9
    // gekürzt; hat die Wiederholung mehr Autos als MaxCars jetzt erlaubt, auf MaxCars (auch bei MaxCars = 9, dann ohne
    // Datei). Hinter den Beschreibungen steht der Dateiname der Wiederholung; fehlt diese Datei, löscht LFSP die
    // Begleitdatei beim nächsten Speichern (CleanReplaySidecars).
    constexpr std::uintptr_t kReplayBuf = 0x5E9A20;
    constexpr std::uint32_t kRaceStateSize = 0x3E24;
    constexpr std::uint32_t kReplayNumCars = 0x658080 - 0x6573E8; // NUMCARS in der Rennzustands-Kopie
    using FileWriteFn = void(__cdecl *)(const char *, const void *, std::uint32_t);
    using ReplayLoadFn = void(__cdecl *)();
    FileWriteFn g_origFileWrite = nullptr;
    ReplayLoadFn g_origReplayLoad = nullptr;

    std::string ReplaySidecarDir()
    {
        return g_soundDir + "lfsp_replays\\";
    }

    std::string ReplaySidecar()
    {
        std::uint32_t h = 2166136261u; // FNV-1a über die Rennzustands-Kopie
        const auto * b = reinterpret_cast<const unsigned char *>(kReplayBuf);
        for (std::uint32_t i = 0; i < kRaceStateSize; ++i)
        {
            h = (h ^ b[i]) * 16777619u;
        }
        char name[32] = {};
        std::snprintf(name, sizeof(name), "%08X.bin", h);
        const std::string dir = ReplaySidecarDir();
        CreateDirectoryA(dir.c_str(), nullptr);
        return dir + name;
    }

    // Name der Wiederholung in der Begleitdatei: relativ zum Spielordner (g_soundDir, Ordner von lfsp.asi), wenn sie
    // darin liegt; so bleibt die Zuordnung, wenn der Spielordner verschoben wird. Sonst der volle Pfad.
    std::string ReplayNameForSidecar(const char * full)
    {
        const std::size_t n = g_soundDir.size();
        if (n > 0 && std::strlen(full) > n && _strnicmp(full, g_soundDir.c_str(), n) == 0)
        {
            return full + n;
        }
        return full;
    }

    // Gespeicherter Name -> Pfad: relative Namen (ab v9v) gelten ab dem Spielordner, volle (bis v9u) unverändert
    std::string ReplayPathFromSidecar(const std::string & stored)
    {
        const bool absolute = (stored.size() > 1 && stored[1] == ':') || stored.rfind("\\\\", 0) == 0;
        return absolute ? stored : g_soundDir + stored;
    }

    // Gibt es den Ordner, in dem die Wiederholung lag? Fehlt er (Spielordner verschoben, Laufwerk weg), lässt sich nicht
    // sagen, ob die Wiederholung gelöscht wurde: die Begleitdatei bleibt dann.
    bool ReplayFolderExists(const std::string & path)
    {
        const std::size_t slash = path.find_last_of("\\/");
        if (slash == std::string::npos)
        {
            return false;
        }
        const DWORD attr = GetFileAttributesA(path.substr(0, slash).c_str());
        return attr != INVALID_FILE_ATTRIBUTES && (attr & FILE_ATTRIBUTE_DIRECTORY) != 0;
    }

    // Begleitdateien, deren Wiederholung nicht mehr existiert, löschen. Dateien ohne Namen (vor v8a) bleiben, ebenso
    // solche, deren Ordner fehlt (ReplayFolderExists).
    void CleanReplaySidecars()
    {
        const std::string dir = ReplaySidecarDir();
        WIN32_FIND_DATAA fd = {};
        HANDLE find = FindFirstFileA((dir + "*.bin").c_str(), &fd);
        if (find == INVALID_HANDLE_VALUE)
        {
            return;
        }
        int removed = 0;
        do
        {
            const std::string path = dir + fd.cFileName;
            FILE * f = std::fopen(path.c_str(), "rb");
            if (!f)
            {
                continue;
            }
            std::uint32_t head[2] = {};
            std::string replay;
            if (std::fread(head, sizeof(head), 1, f) == 1 && head[0] == 0x5053464Cu && head[1] > kGameCars &&
                head[1] <= 16 && std::fseek(f, static_cast<long>((head[1] - kGameCars) * kDescSize), SEEK_CUR) == 0)
            {
                std::uint32_t len = 0;
                if (std::fread(&len, sizeof(len), 1, f) == 1 && len > 0 && len < MAX_PATH)
                {
                    replay.resize(len);
                    if (std::fread(&replay[0], 1, len, f) != len)
                    {
                        replay.clear();
                    }
                }
            }
            std::fclose(f);
            const std::string replayPath = replay.empty() ? std::string() : ReplayPathFromSidecar(replay);
            if (!replayPath.empty() && GetFileAttributesA(replayPath.c_str()) == INVALID_FILE_ATTRIBUTES &&
                ReplayFolderExists(replayPath) && DeleteFileA(path.c_str()))
            {
                ++removed;
                Log("Autos: Begleitdatei %s geloescht, Wiederholung '%s' gibt es nicht mehr", path.c_str(),
                    replayPath.c_str());
            }
        } while (FindNextFileA(find, &fd));
        FindClose(find);
        if (removed)
        {
            Log("Autos: %d alte Begleitdateien in %s geloescht", removed, dir.c_str());
        }
    }

    void __cdecl HookFileWrite(const char * name, const void * data, std::uint32_t size)
    {
        g_origFileWrite(name, data, size);
        if (reinterpret_cast<std::uintptr_t>(data) != kReplayBuf || !g_descShadow)
        {
            return;
        }
        // Mit höchstens 9 Autos steht alles in der Wiederholung selbst; HookReplayLoad liest dann keine Begleitdatei
        const int numCars = *reinterpret_cast<const int *>(kReplayBuf + kReplayNumCars);
        if (numCars <= kGameCars)
        {
            CleanReplaySidecars();
            return;
        }
        const std::string path = ReplaySidecar();
        if (FILE * f = std::fopen(path.c_str(), "wb"))
        {
            const std::uint32_t head[2] = { 0x5053464Cu /* LFSP */, static_cast<std::uint32_t>(g_maxCars) };
            std::fwrite(head, sizeof(head), 1, f);
            std::fwrite(g_descShadow, kDescSize, g_maxCars - kGameCars, f);
            // Name der Wiederholung (für CleanReplaySidecars); ältere LFSP lesen nur bis zu den Beschreibungen
            char full[MAX_PATH] = {};
            const DWORD n = name ? GetFullPathNameA(name, MAX_PATH, full, nullptr) : 0;
            const std::string stored = n > 0 && n < MAX_PATH ? ReplayNameForSidecar(full) : std::string();
            const std::uint32_t len = static_cast<std::uint32_t>(stored.size());
            std::fwrite(&len, sizeof(len), 1, f);
            std::fwrite(stored.data(), 1, len, f);
            std::fclose(f);
            Log("Autos: Wiederholung '%s' gespeichert, Beschreibungen ab Auto 10 in %s", name ? name : "", path.c_str());
        }
        CleanReplaySidecars();
    }

    void __cdecl HookReplayLoad()
    {
        g_origReplayLoad();
        auto & numCars = *reinterpret_cast<int *>(kReplayBuf + kReplayNumCars);
        if (numCars <= kGameCars)
        {
            return;
        }
        if (!g_descShadow)
        {
            // MaxCars = 9: die Tabellen haben nur 9 Plätze, eine größere Wiederholung liefe über ihr Ende
            Log("Autos: Wiederholung mit %d Autos, MaxCars 9 -> gekuerzt auf 9", numCars);
            numCars = kGameCars;
            return;
        }
        const std::string path = ReplaySidecar(); // Prüfsumme vor dem Kürzen (wie beim Speichern)
        std::uint32_t head[2] = {};
        FILE * f = std::fopen(path.c_str(), "rb");
        const bool ok = f && std::fread(head, sizeof(head), 1, f) == 1 && head[0] == 0x5053464Cu &&
                        static_cast<int>(head[1]) >= numCars && head[1] <= 16;
        if (ok)
        {
            // Mehr Autos als MaxCars jetzt erlaubt: die ersten MaxCars laden
            const int load = numCars < g_maxCars ? numCars : g_maxCars;
            const int stored = static_cast<int>(head[1]) - kGameCars;
            const int want = load - kGameCars;
            std::memset(g_descShadow, 0, (g_maxCars - kGameCars) * kDescSize);
            std::fread(g_descShadow, kDescSize, want < stored ? want : stored, f);
            Log("Autos: Wiederholung mit %d Autos, %d geladen (MaxCars %d), Beschreibungen aus %s", numCars, load,
                g_maxCars, path.c_str());
            numCars = load;
        }
        else
        {
            Log("Autos: Wiederholung mit %d Autos ohne passende %s, gekuerzt auf 9", numCars, path.c_str());
            numCars = kGameCars;
        }
        if (f)
        {
            std::fclose(f);
        }
    }

    // Anfang von Game_LoadReplayFile (0x4146F0), Hook-Stelle von HookReplayLoad
    constexpr unsigned char kReplayLoadBytes[] = { 0x83, 0xEC, 0x54, 0xA1, 0x60, 0xB3, 0x65, 0x00 };

    // Nach InstallCarLimit, mit jedem MaxCars: Begleitdatei laden (MaxCars > 9) bzw. eine mit mehr Autos
    // gespeicherte Wiederholung kürzen (HookReplayLoad)
    void InstallReplayGuard()
    {
        InstallHook("Autos Wiederholung laden", 0x4146F0, kReplayLoadBytes, sizeof(kReplayLoadBytes),
                    reinterpret_cast<void *>(&HookReplayLoad), reinterpret_cast<void **>(&g_origReplayLoad));
    }

    struct CarLimitCode
    {
        std::uintptr_t at;
        unsigned char expected[12];
        std::uint32_t size;
        void * stub;     // nullptr: nur Direktwert ersetzen (value)
        int value;       // neuer Wert für imm8/imm32 bei stub == nullptr
        std::uint32_t immOffset;
        std::uint32_t immSize;
    };

    void InstallCarLimit()
    {
        if (g_maxCars <= kGameCars)
        {
            return;
        }
        const CarLimitCode code[] = {
            // Menü: Summe aller Autos höchstens 9 (kRaceSetup)
            { 0x4ED389, { 0x83, 0xF9, 0x09 }, 3, nullptr, g_maxCars, 2, 1 },
            { 0x4ED38E, { 0xB8, 0x09, 0x00, 0x00, 0x00 }, 5, nullptr, g_maxCars, 1, 4 },
            // Ton je Auto 0x6563C8: Löschlänge 8 Dwords
            { 0x4A876E, { 0xB9, 0x08, 0x00, 0x00, 0x00 }, 5, nullptr, g_maxCars, 1, 4 },
            // Pool der KI-Zustände (AI_StatePoolClear/AI_StatePoolClear2): Löschlänge 10 Belegt-Flags
            { 0x40B491, { 0xB9, 0x0A, 0x00, 0x00, 0x00 }, 5, nullptr, 2 * g_maxCars, 1, 4 },
            { 0x40B4B1, { 0xB9, 0x0A, 0x00, 0x00, 0x00 }, 5, nullptr, 2 * g_maxCars, 1, 4 },
            // Beschreibungen: sichern, zurückholen, löschen
            { 0x413E7A, { 0xB9, 0x89, 0x0F, 0x00, 0x00 }, 5, reinterpret_cast<void *>(&DescSaveStub), 0, 0, 0 },
            { 0x413FF1, { 0xB9, 0x89, 0x0F, 0x00, 0x00 }, 5, reinterpret_cast<void *>(&DescSaveStub), 0, 0, 0 },
            { 0x414687, { 0xB9, 0x89, 0x0F, 0x00, 0x00 }, 5, reinterpret_cast<void *>(&DescSaveStub), 0, 0, 0 },
            { 0x413DC5, { 0xC7, 0x05, 0xFC, 0x99, 0x5E, 0x00, 0x00, 0x00, 0x00, 0x00, 0xF3, 0xA5 }, 12,
              reinterpret_cast<void *>(&DescRestoreStub), 0, 0, 0 },
            { 0x4B4DAA, { 0x68, 0x24, 0x3E, 0x00, 0x00 }, 5, reinterpret_cast<void *>(&DescClearStub), 0, 0, 0 },
            { 0x4B6AB3, { 0x68, 0x24, 0x3E, 0x00, 0x00 }, 5, reinterpret_cast<void *>(&DescClearStub), 0, 0, 0 },
        };

        // 1. Alles prüfen, bevor etwas geschrieben wird
        int bad = 0;
        for (const auto & site : kCarLimitSites)
        {
            if (*reinterpret_cast<const std::uint32_t *>(site.site) != site.value)
            {
                if (bad++ < 5)
                {
                    Log("Autos: Stelle %08X hat %08X statt %08X", site.site,
                        *reinterpret_cast<const std::uint32_t *>(site.site), site.value);
                }
            }
        }
        for (const auto & c : code)
        {
            if (std::memcmp(reinterpret_cast<const void *>(c.at), c.expected, c.size) != 0)
            {
                Log("Autos: Code %08X passt nicht", static_cast<unsigned>(c.at));
                ++bad;
            }
        }
        // Die Hooks aus Schritt 3 ebenso: ohne sie liefe MaxCars ohne Begleitdateien der Wiederholungen und ohne
        // Spiegel der Liste an 0x5E8B34 (Leser der alten Stelle).
        static const unsigned char kCarAddBytes[] = { 0x53, 0x55, 0x8B, 0x6C, 0x24, 0x0C };
        static const unsigned char kFileWriteBytes[] = { 0x8B, 0x44, 0x24, 0x04, 0x81, 0xEC, 0x04, 0x01, 0x00, 0x00 };
        struct HookSite
        {
            std::uintptr_t at;
            const unsigned char * bytes;
            std::size_t size;
        };
        const HookSite hookSites[] = {
            { 0x59E170, kFileWriteBytes, sizeof(kFileWriteBytes) },
            { 0x4146F0, kReplayLoadBytes, sizeof(kReplayLoadBytes) },
            { 0x40F160, kCarAddBytes, sizeof(kCarAddBytes) },
        };
        for (const auto & h : hookSites)
        {
            if (std::memcmp(reinterpret_cast<const void *>(h.at), h.bytes, h.size) != 0)
            {
                Log("Autos: Hook-Stelle %08X passt nicht", static_cast<unsigned>(h.at));
                ++bad;
            }
        }
        if (bad)
        {
            Log("Autos: %d Abweichungen, MaxCars bleibt 9 (nichts geändert)", bad);
            g_maxCars = kGameCars;
            return;
        }

        // 2. Neuen Speicher anlegen und bisherigen Inhalt übernehmen
        g_descShadow = static_cast<std::uint8_t *>(VirtualAlloc(nullptr, (g_maxCars - kGameCars) * kDescSize,
                                                                 MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE));
        if (!g_descShadow)
        {
            Log("Autos: kein Speicher fuer den Schattenpuffer, MaxCars bleibt 9");
            g_maxCars = kGameCars;
            return;
        }
        for (std::uint32_t r = 0; r < kCarLimitRegionCount; ++r)
        {
            const std::uint32_t oldSize = kCarLimitRegionEnd[r] - kCarLimitRegionStart[r];
            const std::uint32_t newSize = RegionNewSize(r);
            auto * mem = static_cast<std::uint8_t *>(VirtualAlloc(nullptr, newSize, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE));
            if (!mem)
            {
                Log("Autos: kein Speicher, MaxCars bleibt 9");
                g_maxCars = kGameCars;
                for (std::uint32_t k = 0; k < r; ++k)
                {
                    VirtualFree(g_carLimitNew[k], 0, MEM_RELEASE);
                    g_carLimitNew[k] = nullptr;
                }
                VirtualFree(g_descShadow, 0, MEM_RELEASE);
                g_descShadow = nullptr;
                return;
            }
            std::memcpy(mem, reinterpret_cast<const void *>(kCarLimitRegionStart[r]), oldSize < newSize ? oldSize : newSize);
            g_carLimitNew[r] = mem;
        }
        // 3. Code umschreiben
        auto write = [](std::uintptr_t at, const void * bytes, std::size_t size)
        {
            DWORD old = 0;
            VirtualProtect(reinterpret_cast<void *>(at), size, PAGE_EXECUTE_READWRITE, &old);
            std::memcpy(reinterpret_cast<void *>(at), bytes, size);
            VirtualProtect(reinterpret_cast<void *>(at), size, old, &old);
            FlushInstructionCache(GetCurrentProcess(), reinterpret_cast<void *>(at), size);
        };
        for (const auto & site : kCarLimitSites)
        {
            // Schleifenende (CMP reg,Ende): neues Ende; sonst gleicher Abstand zum Anfang des zugeordneten Bereichs.
            // Der Abstand kann negativ sein (gefaltete Basis, z. B. [ESI*4 + Liste - 0x48] im Ton, VERKEHR.md §6.7).
            const auto base = static_cast<std::uint32_t>(reinterpret_cast<std::uintptr_t>(g_carLimitNew[site.region]));
            const std::uint32_t value = site.end ? base + RegionNewSize(site.region)
                                                 : base + (site.value - kCarLimitRegionStart[site.region]);
            write(site.site, &value, 4);
        }
        for (const auto & c : code)
        {
            if (c.stub)
            {
                unsigned char call[12];
                std::memset(call, 0x90, sizeof(call));
                call[0] = 0xE8;
                const auto rel = static_cast<std::int32_t>(reinterpret_cast<std::uintptr_t>(c.stub) - (c.at + 5));
                std::memcpy(call + 1, &rel, 4);
                write(c.at, call, c.size);
            }
            else if (c.immSize == 1)
            {
                const auto v = static_cast<unsigned char>(c.value);
                write(c.at + c.immOffset, &v, 1);
            }
            else
            {
                write(c.at + c.immOffset, &c.value, 4);
            }
        }

        InstallHook("Autos Wiederholung speichern", 0x59E170, kFileWriteBytes, sizeof(kFileWriteBytes),
                    reinterpret_cast<void *>(&HookFileWrite), reinterpret_cast<void **>(&g_origFileWrite));
        // Game_LoadReplayFile hakt InstallReplayGuard ein (auch mit MaxCars = 9)
        InstallHook("Autos Liste spiegeln", 0x40F160, kCarAddBytes, sizeof(kCarAddBytes),
                    reinterpret_cast<void *>(&HookCarAdd), reinterpret_cast<void **>(&g_origCarAdd));

        // 4. Befehlstabelle des Menüs (0x5D1E40…): schon eingetragene Adressen der Beschreibungen umrechnen
        int table = 0;
        for (std::uintptr_t at = 0x5D1E40; at < 0x5D4000; at += 4)
        {
            auto & v = *reinterpret_cast<std::uint32_t *>(at);
            if (v >= kCarLimitRegionStart[kDescRegion] && v < kCarLimitRegionEnd[kDescRegion])
            {
                v = static_cast<std::uint32_t>(CarAddr(v));
                ++table;
            }
        }
        Log("Autos: MaxCars %d aktiv, %u Code-Stellen, %u Sonderstellen, %d Tabelleneinträge umgerechnet", g_maxCars,
            static_cast<unsigned>(sizeof(kCarLimitSites) / sizeof(kCarLimitSites[0])),
            static_cast<unsigned>(sizeof(code) / sizeof(code[0])), table);
    }
}
