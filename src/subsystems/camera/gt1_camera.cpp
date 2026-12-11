#include "gt1_camera.h"

#include <array>
#include <cstdint>
#include <cstring>

#include "core/log.h"
#include "game/addresses.h"

namespace nfs5
{
    namespace
    {
        // USA v3.5. 'Game_CamTick' calls 'Game_CamBumper0' with the view index once per view in
        // camera type 0. Type 1 and the other camera dispatch cases are not redirected.
        constexpr game::GameAddr MODE0_CALL = 0x00463E7D;
        constexpr game::GameAddr VANILLA_MODE0 = 0x00461D50;

        // Camera offset table, one 16 byte entry per camera type (x, y, z, flags). The table is global,
        // both views of a split screen use the same entries.
        constexpr game::GameAddr CAMERA_OFFSETS = 0x005CF610;
        constexpr std::size_t CAMERA_OFFSET_STRIDE = 16;

        // Type of a camera block, 'short' at +0xBC.
        constexpr std::size_t CAMERA_BLOCK_TYPE = 0xBC;

        // The original mode-0 body, left in the executable behind the v3.5 jump to mode 1. Its lost setup
        // continued at the first address while 'RACE_SUSPENDED' is set, else at the second.
        constexpr game::GameAddr MODE0_BODY = 0x00461D94;
        constexpr game::GameAddr MODE0_BODY_RUNNING = 0x00461DA1;

        // Known GT1 drivercamposstyle0, read from gt1.tpg and confirmed in running-game samples, as the
        // offset of camera type 1. Conservative data signature: unknown/modified car definitions are left
        // on the original path.
        constexpr std::array<std::uint8_t, 12> GT1_STYLE0_POS = {
            0x25, 0xAE, 0x93, 0x3E,
            0x86, 0x56, 0x8F, 0x3E,
            0x55, 0x84, 0x6B, 0x3E
        };

        // Run time addresses for the naked function below, set by 'Install'.
        std::uintptr_t s_CameraTypes = 0;     // 'CAMERA_BLOCKS' + 'CAMERA_BLOCK_TYPE'
        std::uintptr_t s_CameraOffsets = 0;
        std::uintptr_t s_RaceSuspended = 0;
        std::uintptr_t s_Mode0Body = 0;
        std::uintptr_t s_Mode0BodyRunning = 0;

        [[nodiscard]] bool HasGt1CameraData()
        {
            return std::memcmp(
                reinterpret_cast<const void *>((CAMERA_OFFSETS + CAMERA_OFFSET_STRIDE).Get()),
                GT1_STYLE0_POS.data(), GT1_STYLE0_POS.size()) == 0;
        }

        // The 2003 Enhanced patch replaced the original mode-0 prologue with a jump to mode 1. The
        // unmodified v3.5 executable still contains the original mode-0 BODY at 'MODE0_BODY'. Restore
        // its setup and resume at the corresponding existing code path, without reading or bundling
        // bytes from any other game executable.
        //
        // This entry is called with one cdecl int (the view), and must keep the game routine's x86
        // stack/register layout exactly: it jumps into the existing epilogue rather than returning here.
        // On exit as in the original: ebp the view, ebx the view times the camera block size, the type
        // offset in the three dwords at esp + 0x14.
#if defined(_MSC_VER) && defined(_M_IX86)
        __declspec(naked) void __cdecl RestoredMode0(int)
        {
            __asm {
                sub esp, 018h
                push ebx
                push ebp
                mov ebp, dword ptr [esp + 024h]
                mov eax, ebp
                shl eax, 5
                add eax, ebp
                lea ebx, [ebp + eax * 2]
                shl ebx, 2
                mov ecx, s_CameraTypes
                movsx ecx, word ptr [ebx + ecx]
                shl ecx, 4
                add ecx, s_CameraOffsets
                mov edx, dword ptr [ecx]
                mov dword ptr [esp + 014h], edx
                mov eax, dword ptr [ecx + 4]
                mov dword ptr [esp + 018h], eax
                mov eax, s_RaceSuspended
                mov eax, dword ptr [eax]
                mov ecx, dword ptr [ecx + 8]
                test eax, eax
                mov dword ptr [esp + 01Ch], ecx
                jne suspended
                jmp dword ptr [s_Mode0BodyRunning]
            suspended:
                jmp dword ptr [s_Mode0Body]
            }
        }
#else
#error GT1 camera restoration requires the 32 bit MSVC compiler (naked function, inline assembly)
#endif

        using CameraFn = void(__cdecl *)(int);
    }

    Gt1Camera & Gt1Camera::GetInstance()
    {
        static Gt1Camera camera;
        return camera;
    }

    void __cdecl Gt1Camera::Mode0Dispatch(int view)
    {
        // Every view: the original mode 0 copies the type 1 offset over the type 0 entry of the shared
        // table, a vanilla call for one view would change the restored camera of the other.
        if (HasGt1CameraData())
        {
            RestoredMode0(view);
            return;
        }

        const auto original = reinterpret_cast<CameraFn>(GetInstance().m_Mode0Call.GetOriginalTarget());

        if (original != nullptr)
            original(view);
    }

    void Gt1Camera::Install(
        bool enabled
    )
    {
        if (!enabled)
        {
            LOG_INFO( "GT1 camera: off by config" );
            return;
        }

        // PE layout verified by main.cpp before subsystems are initialized.
        // Avoid patching unexpected executables or conflicting hooks.
        if (!hook::MatchBytes( MODE0_CALL, "E8 CE DE FF FF" ) ||
            !hook::MatchBytes( VANILLA_MODE0, "33 C9 EB 1D" ) ||
            !hook::MatchBytes( MODE0_BODY, "A1 70 68 60 00 85 C0" ) ||
            !hook::MatchBytes( MODE0_BODY_RUNNING, "A1 D4 6A 60 00 85 C0" ))
        {
            LOG_WARN( "GT1 camera: camera code differs from v3.5 (another camera patch?), skipped" );
            return;
        }

        s_CameraTypes = game::var::CAMERA_BLOCKS.Get() + CAMERA_BLOCK_TYPE;
        s_CameraOffsets = CAMERA_OFFSETS.Get();
        s_RaceSuspended = game::var::RACE_SUSPENDED.Get();
        s_Mode0Body = MODE0_BODY.Get();
        s_Mode0BodyRunning = MODE0_BODY_RUNNING.Get();

        if (m_Mode0Call.Apply( "GT1CameraMode0", MODE0_CALL, reinterpret_cast<void *>(&Mode0Dispatch) ))
        {
            LOG_INFO( "GT1 camera: installed, original mode-0 camera while the GT1 camera offsets are loaded" );
        }
    }

    void Gt1Camera::Uninstall()
    {
        m_Mode0Call.Restore();
    }
}
