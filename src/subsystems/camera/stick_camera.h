#pragma once

#include <cstdint>
#include <memory>

#include "core/config.h"
#include "core/hook_util.h"
#include "game/addresses.h"
#include "stick_camera_math.h"

namespace nfs5
{
    // Turns the race camera with the right stick of the SDL gamepad, '[StickCamera]'.
    // Chase and heli views circle around the car, the inside views look around from the eye point.
    // The finished view of the game is turned, the camera block of the game is never written.
    class StickCamera
    {
    private:

        StickCameraSettings m_Settings;
        hook::CallSitePatch m_ViewCall;
        hook::CallSitePatch m_CycleCall;
        hook::CallSitePatch m_ListenerCall;
        std::unique_ptr< safetyhook::InlineHook > m_DrawHook;

        stick_camera::State m_State;
        stick_camera::Base m_Base;
        bool m_Valid = false;
        std::int16_t m_Type = -1;
        std::int64_t m_LastTime = 0; // '0' before the first frame of a view
        float m_FrameTime = 0.0f;
        bool m_Paused = false;
        float m_StickX = 0.0f;
        float m_StickY = 0.0f;
        bool m_WaitRelease = false; // after the camera key and after looking behind the stick has to be let go first
        bool m_StickRead = false; // for the current frame, see 'BeginFrame'
        bool m_Behind = false; // look behind is held
        bool m_BehindCut = false; // its first frame, nothing is smoothed from the frame before
        float m_CarPosition[3] = {};
        float m_WallOffset[2] = {}; // smoothed way off the walls, x and z
        float m_Lift = 0.0f; // smoothed lift above the ground
        bool m_HideDriver = false;

        // Sound: what the stick has done to the last view, and how far the listener has followed. '-1' after a cut of the
        // game [another view, car put back], the listener is then at its place at once.
        stick_camera::Turned m_Turned;
        stick_camera::Turned m_Heard;
        std::int16_t m_HeardType = -1;
        std::uint32_t m_ViewTick = 0;
        std::uint32_t m_HeardTraceTick = 0;

        // Axis of the right stick the player has bound to something else than looking, left/right and up/down.
        bool m_AxisBound[2] = {};

        // Input words of the look actions while the camera has their stick, '0' where nothing was taken.
        std::uint32_t m_LookWords[game::camera::LOOK_BINDING_COUNT] = {};
        std::uint32_t m_TraceTick = 0;

        // Set by another camera plugin for the current frame, see 'BeginFrame'.
        bool m_Allowed = true;
        float m_Raised = 0.0f;

        StickCamera() = default;

        // 'Game_CamView', cdecl with the player, the view that is filled and '1' for the rear view mirror.
        static void __cdecl ViewHook(
            int player,
            float * view,
            int mirror
        );

        // 'Game_CamCycle', cdecl with the player, the camera key.
        static void __cdecl CycleHook(
            int player
        );

        // 'Game_CamListener', cdecl with the player, the listener that is filled and its velocity.
        static void __cdecl ListenerHook(
            int player,
            float * listener,
            const float ** velocity
        );

        // 'R3DObject::Draw', thiscall with one argument.
        static void __fastcall DrawHook(
            void * object,
            void * edx,
            int argument
        );

        void Reset();

        // Starts again at the view of the game after another view was chosen or the car was put back on
        // the track. 'false' where the stick has no camera to turn.
        bool CheckView();

        void OnView(
            float * view
        );

        // Turns the listener of the sound like the view.
        void OnListener(
            float * listener
        );

        void ReadStick();

        // Starts and ends looking behind, both from one frame to the next.
        void UpdateBehind(
            float x,
            float y
        );

        void CheckBindings(
            int device
        );

        // Gives the look actions their stick back.
        void ReleaseLook();

        void Turn(
            float * view,
            const std::uint8_t * car
        );

        // The view straight to the back while look behind is held.
        void LookBehind(
            float * view,
            const std::uint8_t * car
        );

        void KeepClear(
            float * position,
            const std::uint8_t * car
        );

    public:

        StickCamera( const StickCamera & ) = delete;
        StickCamera & operator=( const StickCamera & ) = delete;

        static StickCamera & GetInstance();

        bool Install(
            const StickCameraSettings & settings
        );

        void Uninstall();

        // For a plugin that changes the view inside 'Game_CamView' itself, before the stick turns it.
        // 'allowed' false keeps the stick off for this frame (the plugin shows a camera of its own),
        // 'raised' is the height in metres the plugin adds to the camera of the game. May be called more
        // than once per frame, the last call counts. Returns how far the stick has the view, '0' to '1',
        // so that effects of the plugin can fade out meanwhile.
        float BeginFrame(
            bool allowed,
            float raised
        );
    };
}
