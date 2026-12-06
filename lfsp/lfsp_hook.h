// lfsp_hook.h – Patch- und Hook-Helfer für lfsp.asi (lfsp.cpp, weather.cpp). Jede Stelle wird vor dem Schreiben gegen
// ihre Originalbytes geprüft; passt sie nicht, bleibt sie unverändert und das Log nennt sie. Bis v9v hatten lfsp.cpp
// und weather.cpp je eine eigene Fassung.
#pragma once

#include <windows.h>

#include <cstddef>
#include <cstdint>
#include <cstring>

namespace lfsp_hook
{
    using LogFn = void (*)(const char *, ...);

    // Bytes in den Code schreiben, Seitenschutz danach wie vorher
    inline bool Write(std::uintptr_t target, const void * data, std::size_t size)
    {
        DWORD old = 0;
        if (!VirtualProtect(reinterpret_cast<void *>(target), size, PAGE_EXECUTE_READWRITE, &old))
        {
            return false;
        }
        std::memcpy(reinterpret_cast<void *>(target), data, size);
        VirtualProtect(reinterpret_cast<void *>(target), size, old, &old);
        FlushInstructionCache(GetCurrentProcess(), reinterpret_cast<void *>(target), size);
        return true;
    }

    // Platz für Trampoline: ein gemeinsamer Block statt eines VirtualAlloc (64 KB Adressraum) je Hook
    inline SRWLOCK g_trampLock = SRWLOCK_INIT;
    inline unsigned char * g_trampBlock = nullptr;
    inline std::size_t g_trampUsed = 0;
    constexpr std::size_t kTrampBlockSize = 0x10000;

    inline unsigned char * AllocTrampoline(std::size_t size)
    {
        size = (size + 15) & ~static_cast<std::size_t>(15);
        AcquireSRWLockExclusive(&g_trampLock);
        if (!g_trampBlock || g_trampUsed + size > kTrampBlockSize)
        {
            g_trampBlock = static_cast<unsigned char *>(
                VirtualAlloc(nullptr, kTrampBlockSize, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE));
            g_trampUsed = 0;
        }
        unsigned char * p = g_trampBlock ? g_trampBlock + g_trampUsed : nullptr;
        if (p)
        {
            g_trampUsed += size;
        }
        ReleaseSRWLockExclusive(&g_trampLock);
        return p;
    }

    // Bytes ersetzen, nur wenn die Originalbytes passen
    inline bool PatchBytes(LogFn log, const char * prefix, const char * name, std::uintptr_t target,
                           const unsigned char * expected, const unsigned char * replacement, std::size_t size)
    {
        if (std::memcmp(reinterpret_cast<void *>(target), expected, size) != 0 || !Write(target, replacement, size))
        {
            log("%sPatch %s @%08X: Bytes passen nicht, uebersprungen", prefix, name, static_cast<unsigned>(target));
            return false;
        }
        log("%sPatch %s @%08X installiert", prefix, name, static_cast<unsigned>(target));
        return true;
    }

    // JMP dest an target (Rest mit NOP), nur wenn die Originalbytes passen
    inline bool PatchJump(LogFn log, const char * prefix, const char * name, std::uintptr_t target,
                          const unsigned char * expected, std::size_t size, void * dest)
    {
        unsigned char code[32] = {};
        if (size < 5 || size > sizeof(code) || std::memcmp(reinterpret_cast<void *>(target), expected, size) != 0)
        {
            log("%sPatch %s @%08X: Bytes passen nicht, uebersprungen", prefix, name, static_cast<unsigned>(target));
            return false;
        }
        code[0] = 0xE9;
        const auto rel = static_cast<std::int32_t>(reinterpret_cast<std::uintptr_t>(dest) - (target + 5));
        std::memcpy(code + 1, &rel, 4);
        std::memset(code + 5, 0x90, size - 5);
        if (!Write(target, code, size))
        {
            log("%sPatch %s @%08X: Schreiben fehlgeschlagen", prefix, name, static_cast<unsigned>(target));
            return false;
        }
        log("%sPatch %s @%08X installiert", prefix, name, static_cast<unsigned>(target));
        return true;
    }

    // Inline-Hook: die ersten size Bytes (ganze Befehle ohne relative Adressen, mindestens 5) wandern in ein
    // Trampolin, das hinter ihnen weiterspringt; *original zeigt darauf, bevor der Sprung zu detour geschrieben wird.
    inline bool InstallHook(LogFn log, const char * prefix, const char * name, std::uintptr_t target,
                            const unsigned char * expected, std::size_t size, void * detour, void ** original)
    {
        unsigned char code[32] = {};
        if (size < 5 || size > sizeof(code) || std::memcmp(reinterpret_cast<void *>(target), expected, size) != 0)
        {
            log("%sHook %s @%08X: Bytes passen nicht, uebersprungen", prefix, name, static_cast<unsigned>(target));
            return false;
        }
        unsigned char * tramp = AllocTrampoline(size + 5);
        if (!tramp)
        {
            log("%sHook %s @%08X: kein Speicher fuer das Trampolin", prefix, name, static_cast<unsigned>(target));
            return false;
        }
        std::memcpy(tramp, expected, size);
        tramp[size] = 0xE9;
        const auto back = static_cast<std::int32_t>(target + size - (reinterpret_cast<std::uintptr_t>(tramp) + size + 5));
        std::memcpy(tramp + size + 1, &back, 4);
        FlushInstructionCache(GetCurrentProcess(), tramp, size + 5);
        *original = tramp;
        code[0] = 0xE9;
        const auto rel = static_cast<std::int32_t>(reinterpret_cast<std::uintptr_t>(detour) - (target + 5));
        std::memcpy(code + 1, &rel, 4);
        std::memset(code + 5, 0x90, size - 5);
        if (!Write(target, code, size))
        {
            log("%sHook %s @%08X: Schreiben fehlgeschlagen", prefix, name, static_cast<unsigned>(target));
            return false;
        }
        log("%sHook %s @%08X installiert", prefix, name, static_cast<unsigned>(target));
        return true;
    }
}
