#pragma once

#include <memory>

#include "core/hook_util.h"

namespace nfs5
{
    // '[CarFixes] TachNeedleFix': cockpit rev counter of the 935/78 "Moby Dick".
    //
    // The game turns every rev counter needle with one straight line, turns = TACH0RPM + TACH1000RPM * rpm / 1000
    // ('nfs5.car' record +2F0h/+2F4h). The dial of the 935 has two scales: 0 to 5000 rpm squeezed into a quarter
    // turn, above that 45 degrees per 1000 rpm. The line of the 935 fits the upper scale only, so the needle rests
    // in the red band at 0 rpm and runs almost a full turn. The fix bends the line at 5000 rpm.
    class TachNeedle
    {
    public:
        static TachNeedle & GetInstance();
        void Install( bool enabled );
        void Uninstall();

        // Needle angle of the 935 in turns, relative to the rest position of the needle in '935.crp'.
        [[nodiscard]] static float Turns935( float rpm ) noexcept;

    private:
        static void OnTachValue( safetyhook::Context & ctx );

        std::unique_ptr< safetyhook::MidHook > m_Hook;
    };
}
