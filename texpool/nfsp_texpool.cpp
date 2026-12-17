// nfsp_texpool.asi – enlarges the texture pool "DTEX" of Need for Speed Porsche (HD textures, task 2.1).
// Target: Porsche.exe v3.5 (TimeDateStamp 0x393C2E8F). Derivation: doc/knowledge.md (texture pool DTEX).
// In the race the game makes the pool with FUN_00553fc0(0x1800000) = 24 MB. A 1024² texture 8888
// with mips needs 5.6 MB; if the pool overflows, FUN_00554ad0 crashes (0x554AE6).
// The ASI replaces the size at both call sites (and in the log text next to them) with TexturePoolMB.
// Also the main memory "RAM" (pool 0): Sys_PlatformInit calls Mem_InitPools(0x1800000, …) (push at 0x4A541F),
// also fixed at 24 MB. From it the game makes, among others, the texture pages of the cars as windows (LoadTexPages ->
// Sys_WindowCreateDefault); if it is full, Car_BlitShape crashes (0x444627). Size from RamPoolMB.
// Also the memory query Sys_GetTotalPhys (0x53C3D0, GlobalMemoryStatus.dwTotalPhys): Porsche.exe is Large Address
// Aware, from 4 GB RAM Windows returns 0xFFFFFFFF there. Almost all callers read that as signed (−1 or
// "0 MB"): coarser car LOD in R3DCar__SelectLod, graphics level detection R_Detect*, FE_IsLowMemory (menu "lite",
// opponent choice without "random car", doc/BUGS.md B27). TotalPhysFix redirects the function to an own one that
// reads the memory through GlobalMemoryStatusEx and limits it to 0x7FFFFFFF (2 GB).

#include <windows.h>

#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>

namespace
{
    constexpr std::uint32_t kExpectedTimestamp = 0x393C2E8F;
    constexpr std::uint32_t kOriginalSize = 0x1800000;

    // address of the imm32 of "push 0x1800000": per call FUN_00553fc0 and the argument of the log output after it
    constexpr std::uintptr_t kSites[] = {0x4679DB, 0x4679EA, 0x467F46, 0x467F55};

    // imm32 of "push 0x1800000" before the call Mem_InitPools in Sys_PlatformInit
    constexpr std::uintptr_t kRamSite = 0x4A5420;
    // Mem_gPoolTable: entry 0 is "RAM", set only by Mem_InitPools
    constexpr std::uintptr_t kPoolTable = 0x6B4F20;

    // Sys_GetTotalPhys: sub esp,0x20 / lea eax,[esp]
    constexpr std::uintptr_t kTotalPhys = 0x53C3D0;
    constexpr std::uint8_t kTotalPhysBytes[] = {0x83, 0xEC, 0x20, 0x8D, 0x44};

    std::string g_logPath;

    void Log(const char* format, ...)
    {
        FILE* file = std::fopen(g_logPath.c_str(), "a");
        if (!file)
            return;
        va_list args;
        va_start(args, format);
        std::vfprintf(file, format, args);
        va_end(args);
        std::fputc('\n', file);
        std::fclose(file);
    }

    void WriteImm32(std::uintptr_t site, std::uint32_t value)
    {
        DWORD old;
        VirtualProtect(reinterpret_cast<void*>(site), 4, PAGE_EXECUTE_READWRITE, &old);
        *reinterpret_cast<std::uint32_t*>(site) = value;
        VirtualProtect(reinterpret_cast<void*>(site), 4, old, &old);
    }

    void PatchRam(const std::string& ini)
    {
        int megabytes = GetPrivateProfileIntA("General", "RamPoolMB", 64, ini.c_str());
        if (megabytes < 24)
            megabytes = 24;
        if (megabytes > 512)
            megabytes = 512;
        if (megabytes == 24)
            return;

        if (*reinterpret_cast<std::uint32_t*>(kPoolTable) != 0)
        {
            Log("Main memory: already made when the ASI was loaded, stays 24 MB");
            return;
        }
        auto* value = reinterpret_cast<std::uint32_t*>(kRamSite);
        if (*reinterpret_cast<std::uint8_t*>(kRamSite - 1) != 0x68 || *value != kOriginalSize)
        {
            Log("Place %08X has unexpected bytes, main memory not changed", static_cast<unsigned>(kRamSite));
            return;
        }
        WriteImm32(kRamSite, static_cast<std::uint32_t>(megabytes) << 20);
        FlushInstructionCache(GetCurrentProcess(), nullptr, 0);
        Log("Main memory: %d MB instead of 24 MB", megabytes);
    }

    SIZE_T __cdecl TotalPhys()
    {
        MEMORYSTATUSEX status = {};
        status.dwLength = sizeof(status);
        if (!GlobalMemoryStatusEx(&status))
            return 0x7FFFFFFF;
        return status.ullTotalPhys > 0x7FFFFFFFull ? 0x7FFFFFFF : static_cast<SIZE_T>(status.ullTotalPhys);
    }

    void PatchTotalPhys(const std::string& ini)
    {
        if (!GetPrivateProfileIntA("General", "TotalPhysFix", 1, ini.c_str()))
            return;
        auto* code = reinterpret_cast<std::uint8_t*>(kTotalPhys);
        if (std::memcmp(code, kTotalPhysBytes, sizeof(kTotalPhysBytes)) != 0)
        {
            Log("Place %08X has unexpected bytes, memory query not changed", static_cast<unsigned>(kTotalPhys));
            return;
        }
        DWORD old;
        VirtualProtect(code, 5, PAGE_EXECUTE_READWRITE, &old);
        code[0] = 0xE9;
        *reinterpret_cast<std::int32_t*>(code + 1) =
            static_cast<std::int32_t>(reinterpret_cast<std::uintptr_t>(&TotalPhys) - (kTotalPhys + 5));
        VirtualProtect(code, 5, old, &old);
        FlushInstructionCache(GetCurrentProcess(), code, 5);
        Log("Memory query: %u MB reported (limited to 2048)", static_cast<unsigned>(TotalPhys() >> 20));
    }

    void Install(HMODULE self)
    {
        char path[MAX_PATH];
        GetModuleFileNameA(self, path, MAX_PATH);
        std::string base(path);
        base = base.substr(0, base.find_last_of('.'));
        g_logPath = base + ".log";
        std::remove(g_logPath.c_str());

        auto* exe = reinterpret_cast<std::uint8_t*>(GetModuleHandleA(nullptr));
        auto* dos = reinterpret_cast<IMAGE_DOS_HEADER*>(exe);
        auto* nt = reinterpret_cast<IMAGE_NT_HEADERS*>(exe + dos->e_lfanew);
        if (reinterpret_cast<std::uintptr_t>(exe) != 0x400000 || nt->FileHeader.TimeDateStamp != kExpectedTimestamp)
        {
            Log("Wrong Porsche.exe (TimeDateStamp 0x%08X), nothing changed", nt->FileHeader.TimeDateStamp);
            return;
        }

        const std::string ini = base + ".ini";
        PatchRam(ini);
        PatchTotalPhys(ini);

        int megabytes = GetPrivateProfileIntA("General", "TexturePoolMB", 256, ini.c_str());
        if (megabytes < 24)
            megabytes = 24;
        if (megabytes > 1536)
            megabytes = 1536;
        const std::uint32_t size = static_cast<std::uint32_t>(megabytes) << 20;

        for (std::uintptr_t site : kSites)
        {
            auto* value = reinterpret_cast<std::uint32_t*>(site);
            if (*reinterpret_cast<std::uint8_t*>(site - 1) != 0x68 || *value != kOriginalSize)
            {
                Log("Place %08X has unexpected bytes, nothing changed", static_cast<unsigned>(site));
                return;
            }
        }
        for (std::uintptr_t site : kSites)
            WriteImm32(site, size);
        FlushInstructionCache(GetCurrentProcess(), nullptr, 0);
        Log("Texture pool in the race: %d MB instead of 24 MB", megabytes);
    }
}

BOOL WINAPI DllMain(HMODULE module, DWORD reason, LPVOID)
{
    if (reason == DLL_PROCESS_ATTACH)
    {
        DisableThreadLibraryCalls(module);
        Install(module);
    }
    return TRUE;
}
