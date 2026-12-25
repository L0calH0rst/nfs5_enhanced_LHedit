#pragma once

// The calculation of 'WallTurnSpeed' without any game address, 'tools/test_wall_turn.cpp' checks the same code outside
// the game.

#include <algorithm>
#include <cmath>

namespace nfs5::wall_turn
{
    // Yaw rate after a contact. 'before': yaw rate before the contact, 'full': the fixed value the game sets, 'closing':
    // speed into the wall in m/s, 'full_speed': closing speed from which on the full value applies.
    // The square root keeps enough turn for a car that is pressed against a wall, it still comes free.
    // The result always has the direction of 'full' and is never larger than it. A car that already turns away from the
    // wall is not slowed down below that.
    [[nodiscard]] inline float Soften(
        float before,
        float full,
        float closing,
        float full_speed
    )
    {
        if (!(full_speed > 0.0f) || !(closing < full_speed) || full == 0.0f)
        {
            return full;
        }

        const float limit = std::fabs( full );
        const float least = limit * std::sqrt( std::max( closing, 0.0f ) / full_speed );
        const float away = full > 0.0f ? before : -before;
        const float turn = std::clamp( away, least, limit );
        return full > 0.0f ? turn : -turn;
    }
}
