#pragma once

#include "core/hook_util.h"

namespace nfs5
{
    // Two sign errors in the car simulation of the original game.
    //
    // '[CarFixes] ObjectDamageSideFix': a diagonal hit on a round obstacle (pole, lamp) damages the
    // opposite corner, front left dents front right and breaks the right headlight. Walls and cars
    // pick the right corner. The fix swaps the two branches that pick the diagonal zone.
    //
    // '[CarFixes] YawTorqueFix': the yaw torque of unequal longitudinal wheel forces has the wrong
    // sign, braking with the left wheels on grass pulls the car towards the grass. The fix adds the
    // longitudinal term instead of subtracting it. Changes the handling at the limit.
    class SimFixes
    {
    public:
        static SimFixes & GetInstance();
        void Install( bool object_damage_side, bool yaw_torque );
        void Uninstall();

    private:
        hook::BytePatch m_ZoneFront;
        hook::BytePatch m_ZoneRear;
        hook::BytePatch m_YawTorque;
    };
}
