// Offline check of 'WallTurnSpeed' ('src/subsystems/car_fixes/wall_turn_math.h'), without the game. Not part of a build target:
//   cl /nologo /W4 /WX /EHsc /std:c++20 /utf-8 tools\test_wall_turn.cpp && test_wall_turn.exe
// Exit code 0 = all checks passed.

#include "../src/subsystems/car_fixes/wall_turn_math.h"

#include <cstdio>
#include <limits>

using nfs5::wall_turn::Soften;

namespace
{
    int g_failed = 0;

    void Near( const char * what, float got, float want )
    {
        const bool ok = std::fabs( got - want ) <= 1e-6f;
        g_failed += ok ? 0 : 1;
        std::printf( "%s  %-62s %10.5f  (wanted %.5f)\n", ok ? "ok  " : "FAIL", what, got, want );
    }
}

int main()
{
    const float nan = std::numeric_limits<float>::quiet_NaN();

    Near( "off: value of the game", Soften( 0.05f, 0.14f, 0.1f, 0.0f ), 0.14f );
    Near( "full speed: value of the game", Soften( 0.0f, 0.14f, 2.0f, 2.0f ), 0.14f );
    Near( "above full speed: value of the game", Soften( 0.0f, -0.14f, 9.0f, 2.0f ), -0.14f );
    Near( "quarter of the speed: half the turn", Soften( 0.0f, 0.14f, 0.5f, 2.0f ), 0.07f );
    Near( "the same to the other side", Soften( 0.0f, -0.14f, 0.5f, 2.0f ), -0.07f );
    Near( "turning into the wall is stopped", Soften( -0.3f, 0.14f, 0.5f, 2.0f ), 0.07f );
    Near( "turning into the wall is stopped, other side", Soften( 0.3f, -0.14f, 0.5f, 2.0f ), -0.07f );
    Near( "already turning away: rate is kept", Soften( 0.1f, 0.14f, 0.5f, 2.0f ), 0.1f );
    Near( "already turning away, other side", Soften( -0.1f, -0.14f, 0.5f, 2.0f ), -0.1f );
    Near( "turning away too fast: limited like the game", Soften( 0.5f, 0.14f, 0.5f, 2.0f ), 0.14f );
    Near( "parallel to the wall: rotation is stopped like the game", Soften( 0.2f, 0.0f, 0.5f, 2.0f ), 0.0f );
    Near( "moving away from the obstacle: no turn", Soften( -0.1f, 0.14f, -1.0f, 2.0f ), 0.0f );
    Near( "invalid speed: value of the game", Soften( 0.0f, 0.14f, nan, 2.0f ), 0.14f );

    std::printf( "%s\n", g_failed == 0 ? "all checks passed" : "FAILED" );
    return g_failed == 0 ? 0 : 1;
}
