#pragma once

#include <cstdint>
#include <memory>

#include "core/hook_util.h"

namespace nfs5
{
    // Errors in the car simulation of the original game.
    //
    // '[CarFixes] ObjectDamageSideFix': a diagonal hit on a round obstacle (pole, lamp) damages the
    // opposite corner, front left dents front right and breaks the right headlight. Walls and cars
    // pick the right corner. The fix swaps the two branches that pick the diagonal zone.
    //
    // '[CarFixes] YawTorqueFix': the yaw torque of unequal longitudinal wheel forces has the wrong
    // sign, braking with the left wheels on grass pulls the car towards the grass. The fix adds the
    // longitudinal term instead of subtracting it. Changes the handling at the limit.
    //
    // '[CarFixes] WallTurnSpeed': after a contact with a wall or a round obstacle the game sets the yaw
    // rate to a value that depends only on the angle to the wall, up to 64 degrees per second even when
    // the car rolls against it at walking speed. The car jumps by about 4 degrees at every touch. The fix
    // scales the value with the speed into the wall. Only cars of players, not in network games: there all
    // computers have to calculate the same.
    class SimFixes
    {
    public:
        static SimFixes & GetInstance();
        void Install( bool object_damage_side, bool yaw_torque, float wall_turn_speed );
        void Uninstall();

    private:
        static void __cdecl ImpactYawKickHook( std::uint8_t * car, float closing, const float * normal );

        float m_WallTurnSpeed = 0.0f;
        std::unique_ptr< safetyhook::InlineHook > m_ImpactYawKick;
        hook::BytePatch m_ZoneFront;
        hook::BytePatch m_ZoneRear;
        hook::BytePatch m_YawTorque;
    };
}
