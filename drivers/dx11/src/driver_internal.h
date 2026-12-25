// driver_internal.h – shared helpers of the dx11z driver files (driver*.cpp): constants, types, hooks and
// functions that more than one of them uses. The definitions are in the .cpp files named above each group.

#pragma once

#include "driver.h"

#include <d3dcompiler.h>
#include <intrin.h>

#ifndef _MSC_VER
#ifndef _ReturnAddress
#define _ReturnAddress() __builtin_return_address(0)
#endif
#ifndef _AddressOfReturnAddress
#define _AddressOfReturnAddress() __builtin_frame_address(0)
#endif
#endif
#include <psapi.h>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <set>

#include "formats.h"
#include "../../../lfsp/lfsp_api.h"
#include "../../../lfsp/lfsp_defaults.h"
#include "../../../lfsp/lfsp_keys.h"

extern HMODULE g_Module;

namespace dx11z
{
    // ======== Constants, types and templates ========

    // driver.cpp
    // An export of lfsp.asi with its type from lfsp/lfsp_api.h. While lfsp.asi or the export is missing it is
    // looked up again, at most once a second, so a plugin loaded after the first use of dx11z is still found.
    template <typename Fn>
    class LfspExport
    {
    public:
        explicit LfspExport(
            const char * name
        ) : m_Name( name )
        {
        }

        // 'fn' is the export or nullptr. True on the first lookup and on the one that finds it later: then the
        // caller reports the state.
        bool Get(
            Fn & fn
        )
        {
            bool report = false;
            if (m_Fn == nullptr)
            {
                const ULONGLONG now = ::GetTickCount64();
                if (!m_Tried || now >= m_NextTry)
                {
                    m_NextTry = now + 1000;
                    if (HMODULE lfsp = ::GetModuleHandleA( "lfsp.asi" ))
                        m_Fn = reinterpret_cast<Fn>(reinterpret_cast<void *>(::GetProcAddress( lfsp, m_Name )));
                    report = !m_Tried || m_Fn != nullptr;
                    m_Tried = true;
                }
            }
            fn = m_Fn;
            return report;
        }

    private:
        const char * m_Name;
        Fn m_Fn = nullptr;
        bool m_Tried = false;
        ULONGLONG m_NextTry = 0;
    };

    // Entries of the game changed by the driver (import slots, table entries, call targets), 4 bytes each. The game
    // frees the driver at exit; RestoreGamePatches puts them back, so nothing calls into the freed module.
    struct GamePatch
    {
        std::uintptr_t m_Address;
        std::uint32_t m_Original;
    };
    constexpr float DEPTH_BIAS_UNIT = 1.0f / 32768.0f;
    constexpr std::size_t RAW_VERTICES = 65536;
    constexpr std::size_t RAW_INDICES = RAW_VERTICES * 4;
    constexpr std::size_t RING_BYTES = 8 * 1024 * 1024; // vertices and indices of the batches (UploadRing)
    constexpr std::size_t CONSTANT_RING_BYTES = 2 * 1024 * 1024; // draw constants (UploadDrawConstants)
    constexpr unsigned SHARE_INDICES = 65536; // meshes with higher indices are not shared (DrawTrianglesShared)

    // Ring of the car reflections (CarReflBatch), apart from the one of the game's batches.
    constexpr std::size_t CAR_REFL_VERTICES = 65536;
    constexpr std::size_t CAR_REFL_INDICES = CAR_REFL_VERTICES * 4;

    struct PresentConstants
    {
        float m_Rect[4];
        float m_Params[4];
        float m_Source[4];
        float m_Hdr[4];
    };

    struct ClearConstants
    {
        float m_Rect[4];
        float m_Target[4];
        float m_Color[4];
    };
    using SetForegroundWindowFn = BOOL( WINAPI * )(HWND);
    using SetActiveWindowFn = HWND( WINAPI * )(HWND);

    // driver_hooks.cpp
    constexpr std::uintptr_t LAMP_GLOW_CALLS[] = { 0x0043DA77, 0x0043DD62 };

    // ======== Functions and variables, by the file that defines them ========

    // driver.cpp
    extern std::vector<GamePatch> g_GamePatches;
    std::int64_t PerfNow();
    void RememberPatch(std::uintptr_t address);
    [[nodiscard]] float AsFloat(std::uint32_t bits);
    [[nodiscard]] std::uint32_t AsBits(float value);
    void ColorToFloat4(std::uint32_t color, float * out);
    [[nodiscard]] D3D11_BLEND ToBlend(std::uint32_t blend, bool alpha);
    [[nodiscard]] D3D11_TEXTURE_ADDRESS_MODE ToAddress(std::uint32_t mode);
    [[nodiscard]] D3D11_COMPARISON_FUNC ToCompare(std::uint32_t func);
    [[nodiscard]] D3D11_STENCIL_OP ToStencilOp(std::uint32_t op);
    void ToRgb565(const std::uint8_t * source, std::uint32_t source_pitch, std::uint8_t * destination, std::uint32_t destination_pitch, int width, int height);
    void FromMovieYuv(const std::uint8_t * source, std::uint32_t source_pitch, std::uint8_t * destination, std::uint32_t destination_pitch, int width, int height);
    bool FindMovieBars(const std::uint8_t * source, std::uint32_t source_pitch, int width, int height, int & top, int & bottom);
    void FromRgb565(const std::uint8_t * source, std::uint32_t source_pitch, std::uint8_t * destination, std::uint32_t destination_pitch, int width, int height);
    bool ReadIniBool(const char * key, bool fallback, const std::string & ini);
    extern SetForegroundWindowFn g_SetForegroundWindow;
    extern SetActiveWindowFn g_SetActiveWindow;
    void * PatchImport(HMODULE module, const char * dll, const char * name, void * replacement);
    void Multiply(const float * a, const float * b, float * c);
    bool InvertAffine(const float * m, float * out);

    // driver_hdr.cpp
    void HalfToBgra(const std::uint8_t * source, std::uint8_t * out);

    // driver_hooks.cpp
    bool SafeCopy(const void * source, void * target, std::size_t size);

    // driver_lights.cpp
    std::uintptr_t RacerCar(std::uint32_t index);
    bool NightNative();
}
