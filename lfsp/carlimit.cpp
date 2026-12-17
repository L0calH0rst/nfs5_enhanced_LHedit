// More than 9 cars ([Cars] MaxCars, 12.4): the moved car list and descriptions, and the replay side files.

#include "lfsp_internal.h"

namespace lfsp
{
    // ---- More than 9 cars (12.4, VERKEHR.md §6.6) ----
    // The descriptions (0x65808C, 9 x 0x580) are the end of the race state 0x6573E8 (0x3E24 bytes). The block is
    // cleared (2 x PUSH 0x3E24) and copied to 0x5E9A20 for replay/restart (3 x save, 1 x back). The race state
    // stays in place; at these places LFSP syncs the moved descriptions: 0..8 with the old area (so that the copy
    // and so the replay files hold the first 9), 9.. with a shadow buffer.
    constexpr std::uint32_t kDescRegion = 7;           // index of DESC in carlimit_table.h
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

    // Replaces MOV ECX,0xF89 before REP MOVSD race state -> 0x5E9A20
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

    // Replaces MOV dword ptr [0x5E99FC],0 / REP MOVSD (0x5E9A20 -> race state, 0x413DC5) and syncs after it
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

    // Replaces PUSH 0x3E24 (length when clearing the race state): puts 0x3E24 below the return address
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

    // dx11z and nfs5_enhanced (interpolation) get the moved list through LfspCarList. Whoever reads the old place
    // 0x5E8B34 (tyresmoke.cpp, dx11z and nfs5_enhanced without the export) finds the first 9 entries there.
    // After every entry (Sim_SortCarIntoLists, cdecl) LFSP mirrors the first 9 of the moved list back there.
    using CarAddFn = void(__cdecl *)(int);
    CarAddFn g_origCarAdd = nullptr;

    void __cdecl HookCarAdd(int car)
    {
        g_origCarAdd(car);
        std::memcpy(reinterpret_cast<void *>(kCarList), g_carLimitNew[0], kGameCars * 4);
    }

    // Saved replays: the file only holds the copy of the race state with 9 descriptions. LFSP stores
    // the rest in lfsp_replays\<checksum of the copy>.bin and loads them again (File_GameSaveQuiet writes,
    // Game_LoadReplayFile loads to 0x5E9A20). If the file is missing with more than 9 cars, NUMCARS of the copy is cut
    // to 9; if the replay has more cars than MaxCars allows now, to MaxCars (also with MaxCars = 9, then without a
    // file). Behind the descriptions is the file name of the replay; if that file is missing, LFSP deletes the
    // side file at the next save (CleanReplaySidecars).
    constexpr std::uintptr_t kReplayBuf = 0x5E9A20;
    constexpr std::uint32_t kRaceStateSize = 0x3E24;
    constexpr std::uint32_t kReplayNumCars = 0x658080 - 0x6573E8; // NUMCARS in the copy of the race state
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
        std::uint32_t h = 2166136261u; // FNV-1a over the copy of the race state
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

    // Name of the replay in the side file: relative to the game folder (g_soundDir, folder of lfsp.asi) if it lies
    // in it; so the link stays when the game folder is moved. Else the full path.
    std::string ReplayNameForSidecar(const char * full)
    {
        const std::size_t n = g_soundDir.size();
        if (n > 0 && std::strlen(full) > n && _strnicmp(full, g_soundDir.c_str(), n) == 0)
        {
            return full + n;
        }
        return full;
    }

    // Saved name -> path: relative names (from v9v) start at the game folder, full ones (until v9u) unchanged
    std::string ReplayPathFromSidecar(const std::string & stored)
    {
        const bool absolute = (stored.size() > 1 && stored[1] == ':') || stored.rfind("\\\\", 0) == 0;
        return absolute ? stored : g_soundDir + stored;
    }

    // Does the folder the replay was in exist? If it is missing (game folder moved, drive gone), we cannot
    // say whether the replay was deleted: the side file then stays.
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

    // Delete side files whose replay does not exist any more. Files without a name (before v8a) stay, and so do
    // those whose folder is missing (ReplayFolderExists).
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
                Log("Cars: side file %s deleted, replay '%s' does not exist any more", path.c_str(),
                    replayPath.c_str());
            }
        } while (FindNextFileA(find, &fd));
        FindClose(find);
        if (removed)
        {
            Log("Cars: %d old side files in %s deleted", removed, dir.c_str());
        }
    }

    void __cdecl HookFileWrite(const char * name, const void * data, std::uint32_t size)
    {
        g_origFileWrite(name, data, size);
        if (reinterpret_cast<std::uintptr_t>(data) != kReplayBuf || !g_descShadow)
        {
            return;
        }
        // With at most 9 cars everything is in the replay itself; HookReplayLoad then reads no side file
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
            // name of the replay (for CleanReplaySidecars); older LFSP versions only read up to the descriptions
            char full[MAX_PATH] = {};
            const DWORD n = name ? GetFullPathNameA(name, MAX_PATH, full, nullptr) : 0;
            const std::string stored = n > 0 && n < MAX_PATH ? ReplayNameForSidecar(full) : std::string();
            const std::uint32_t len = static_cast<std::uint32_t>(stored.size());
            std::fwrite(&len, sizeof(len), 1, f);
            std::fwrite(stored.data(), 1, len, f);
            std::fclose(f);
            Log("Cars: replay '%s' saved, descriptions from car 10 in %s", name ? name : "", path.c_str());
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
            // MaxCars = 9: the tables only have 9 places, a larger replay would run over their end
            Log("Cars: replay with %d cars, MaxCars 9 -> cut to 9", numCars);
            numCars = kGameCars;
            return;
        }
        const std::string path = ReplaySidecar(); // checksum before cutting (as when saving)
        std::uint32_t head[2] = {};
        FILE * f = std::fopen(path.c_str(), "rb");
        const bool ok = f && std::fread(head, sizeof(head), 1, f) == 1 && head[0] == 0x5053464Cu &&
                        static_cast<int>(head[1]) >= numCars && head[1] <= 16;
        if (ok)
        {
            // More cars than MaxCars allows now: load the first MaxCars
            const int load = numCars < g_maxCars ? numCars : g_maxCars;
            const int stored = static_cast<int>(head[1]) - kGameCars;
            const int want = load - kGameCars;
            std::memset(g_descShadow, 0, (g_maxCars - kGameCars) * kDescSize);
            std::fread(g_descShadow, kDescSize, want < stored ? want : stored, f);
            Log("Cars: replay with %d cars, %d loaded (MaxCars %d), descriptions from %s", numCars, load,
                g_maxCars, path.c_str());
            numCars = load;
        }
        else
        {
            Log("Cars: replay with %d cars without a matching %s, cut to 9", numCars, path.c_str());
            numCars = kGameCars;
        }
        if (f)
        {
            std::fclose(f);
        }
    }

    // Start of Game_LoadReplayFile (0x4146F0), hook place of HookReplayLoad
    constexpr unsigned char kReplayLoadBytes[] = { 0x83, 0xEC, 0x54, 0xA1, 0x60, 0xB3, 0x65, 0x00 };

    // After InstallCarLimit, with every MaxCars: load the side file (MaxCars > 9) or cut a replay saved with more
    // cars (HookReplayLoad)
    void InstallReplayGuard()
    {
        InstallHook("cars replay load", 0x4146F0, kReplayLoadBytes, sizeof(kReplayLoadBytes),
                    reinterpret_cast<void *>(&HookReplayLoad), reinterpret_cast<void **>(&g_origReplayLoad));
    }

    struct CarLimitCode
    {
        std::uintptr_t at;
        unsigned char expected[12];
        std::uint32_t size;
        void * stub;     // nullptr: only replace the immediate value (value)
        int value;       // new value for imm8/imm32 when stub == nullptr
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
            // menu: sum of all cars at most 9 (kRaceSetup)
            { 0x4ED389, { 0x83, 0xF9, 0x09 }, 3, nullptr, g_maxCars, 2, 1 },
            { 0x4ED38E, { 0xB8, 0x09, 0x00, 0x00, 0x00 }, 5, nullptr, g_maxCars, 1, 4 },
            // sound per car 0x6563C8: clear length 8 dwords
            { 0x4A876E, { 0xB9, 0x08, 0x00, 0x00, 0x00 }, 5, nullptr, g_maxCars, 1, 4 },
            // pool of the AI states (AI_StatePoolClear/AI_StatePoolClear2): clear length 10 used flags
            { 0x40B491, { 0xB9, 0x0A, 0x00, 0x00, 0x00 }, 5, nullptr, 2 * g_maxCars, 1, 4 },
            { 0x40B4B1, { 0xB9, 0x0A, 0x00, 0x00, 0x00 }, 5, nullptr, 2 * g_maxCars, 1, 4 },
            // descriptions: save, get back, clear
            { 0x413E7A, { 0xB9, 0x89, 0x0F, 0x00, 0x00 }, 5, reinterpret_cast<void *>(&DescSaveStub), 0, 0, 0 },
            { 0x413FF1, { 0xB9, 0x89, 0x0F, 0x00, 0x00 }, 5, reinterpret_cast<void *>(&DescSaveStub), 0, 0, 0 },
            { 0x414687, { 0xB9, 0x89, 0x0F, 0x00, 0x00 }, 5, reinterpret_cast<void *>(&DescSaveStub), 0, 0, 0 },
            { 0x413DC5, { 0xC7, 0x05, 0xFC, 0x99, 0x5E, 0x00, 0x00, 0x00, 0x00, 0x00, 0xF3, 0xA5 }, 12,
              reinterpret_cast<void *>(&DescRestoreStub), 0, 0, 0 },
            { 0x4B4DAA, { 0x68, 0x24, 0x3E, 0x00, 0x00 }, 5, reinterpret_cast<void *>(&DescClearStub), 0, 0, 0 },
            { 0x4B6AB3, { 0x68, 0x24, 0x3E, 0x00, 0x00 }, 5, reinterpret_cast<void *>(&DescClearStub), 0, 0, 0 },
        };

        // 1. Check everything before anything is written
        int bad = 0;
        for (const auto & site : kCarLimitSites)
        {
            if (*reinterpret_cast<const std::uint32_t *>(site.site) != site.value)
            {
                if (bad++ < 5)
                {
                    Log("Cars: place %08X has %08X instead of %08X", site.site,
                        *reinterpret_cast<const std::uint32_t *>(site.site), site.value);
                }
            }
        }
        for (const auto & c : code)
        {
            if (std::memcmp(reinterpret_cast<const void *>(c.at), c.expected, c.size) != 0)
            {
                Log("Cars: code %08X does not match", static_cast<unsigned>(c.at));
                ++bad;
            }
        }
        // The hooks from step 3 too: without them MaxCars would run without the side files of the replays and without
        // the mirror of the list at 0x5E8B34 (readers of the old place).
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
                Log("Cars: hook place %08X does not match", static_cast<unsigned>(h.at));
                ++bad;
            }
        }
        if (bad)
        {
            Log("Cars: %d differences, MaxCars stays 9 (nothing changed)", bad);
            g_maxCars = kGameCars;
            return;
        }

        // 2. Make new memory and take over the old content
        g_descShadow = static_cast<std::uint8_t *>(VirtualAlloc(nullptr, (g_maxCars - kGameCars) * kDescSize,
                                                                 MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE));
        if (!g_descShadow)
        {
            Log("Cars: no memory for the shadow buffer, MaxCars stays 9");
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
                Log("Cars: no memory, MaxCars stays 9");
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
        // 3. Rewrite the code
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
            // Loop end (CMP reg,end): new end; else the same distance to the start of the matching area.
            // The distance can be negative (folded base, e.g. [ESI*4 + list - 0x48] in the sound, VERKEHR.md §6.7).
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

        InstallHook("cars replay save", 0x59E170, kFileWriteBytes, sizeof(kFileWriteBytes),
                    reinterpret_cast<void *>(&HookFileWrite), reinterpret_cast<void **>(&g_origFileWrite));
        // Game_LoadReplayFile is hooked by InstallReplayGuard (also with MaxCars = 9)
        InstallHook("cars mirror the list", 0x40F160, kCarAddBytes, sizeof(kCarAddBytes),
                    reinterpret_cast<void *>(&HookCarAdd), reinterpret_cast<void **>(&g_origCarAdd));

        // 4. Command table of the menu (0x5D1E40…): convert addresses of the descriptions that are already in it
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
        Log("Cars: MaxCars %d active, %u code places, %u special places, %d table entries converted", g_maxCars,
            static_cast<unsigned>(sizeof(kCarLimitSites) / sizeof(kCarLimitSites[0])),
            static_cast<unsigned>(sizeof(code) / sizeof(code[0])), table);
    }
}
