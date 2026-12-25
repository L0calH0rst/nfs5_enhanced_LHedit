#include "tach_needle.h"

#include <algorithm>
#include <cmath>
#include <cstdint>

#include "core/log.h"

namespace nfs5
{
    namespace
    {
        // 'R3DCar::Update', return address of the 'GetChannel( 0xB )' call: 'mov ecx, [ebp-4]', 'push 0Ch',
        // 'mov [eax+8], ecx'. Here edi is the car and [ebp-4] the finished needle angle in turns.
        constexpr game::GameAddr TACH_STORE = 0x0043855C;
        constexpr std::string_view TACH_STORE_BYTES = "8B 4D FC 6A 0C 89 48 08";

        constexpr std::uintptr_t CAR_DESC = 0x558;   // pointer to the car description
        constexpr std::uintptr_t CAR_RPM = 0xDB4;    // engine speed, rpm
        constexpr std::uintptr_t DESC_TACH_0 = 0x524;     // needle angle at 0 rpm, turns
        constexpr std::uintptr_t DESC_TACH_1000 = 0x528;  // needle angle per 1000 rpm, turns

        // The pair in 'nfs5.car' that only the 935 has. A data pack with other values keeps the game formula.
        constexpr float TACH_0_935 = -0.12f;
        constexpr float TACH_1000_935 = 0.11f;

        // Measured on the dial texture 'gal1' of '935.crp', degrees clockwise from the top.
        constexpr float NEEDLE_REST = 121.44f;  // needle model without rotation
        constexpr float DIAL_ZERO = 180.0f;     // lowest dot, 0 rpm
        constexpr float DIAL_KNEE_RPM = 5000.0f;
        constexpr float LOWER_DEGREES = 18.0f;  // per 1000 rpm up to the '5'
        constexpr float UPPER_DEGREES = 45.0f;  // per 1000 rpm from the '5' on
        constexpr float DIAL_MAX_RPM = 10000.0f; // just past the red band, before the needle reaches the 0 again

        [[nodiscard]] bool Near( float a, float b ) noexcept
        {
            return std::fabs( a - b ) < 0.0005f;
        }
    }

    TachNeedle & TachNeedle::GetInstance()
    {
        static TachNeedle instance;
        return instance;
    }

    float TachNeedle::Turns935( float rpm ) noexcept
    {
        const float clamped = std::clamp( rpm, 0.0f, DIAL_MAX_RPM );
        const float lower = std::min( clamped, DIAL_KNEE_RPM );
        const float upper = clamped - lower;
        const float degrees = DIAL_ZERO + (lower * LOWER_DEGREES + upper * UPPER_DEGREES) * 0.001f;
        return (degrees - NEEDLE_REST) / 360.0f;
    }

    void TachNeedle::OnTachValue( safetyhook::Context & ctx )
    {
        const std::uintptr_t desc = hook::Ref< std::uintptr_t >( ctx.edi + CAR_DESC );

        if (!Near( hook::Ref< float >( desc + DESC_TACH_0 ), TACH_0_935 ) ||
            !Near( hook::Ref< float >( desc + DESC_TACH_1000 ), TACH_1000_935 ))
        {
            return;
        }

        hook::Ref< float >( ctx.ebp - 4 ) = Turns935( hook::Ref< float >( ctx.edi + CAR_RPM ) );
    }

    void TachNeedle::Install( bool enabled )
    {
        if (!enabled)
            return;

        m_Hook = hook::CreateMid( "TachNeedleFix", TACH_STORE, TACH_STORE_BYTES, &OnTachValue );
        LOG_INFO( "TachNeedleFix: {}", m_Hook ? "active" : "not applied, site does not match" );
    }

    void TachNeedle::Uninstall()
    {
        m_Hook.reset();
    }
}
