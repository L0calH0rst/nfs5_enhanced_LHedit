#include "sim_fixes.h"

#include <cstdint>

#include "core/log.h"
#include "game/addresses.h"

namespace nfs5
{
    SimFixes & SimFixes::GetInstance()
    {
        static SimFixes instance;
        return instance;
    }

    void SimFixes::Install( bool object_damage_side, bool yaw_torque )
    {
        namespace fn = game::fn;

        if (object_damage_side)
        {
            // Normal n points from the obstacle to the car, n · right > 0 means the obstacle is on the
            // left. The game then takes zone 2 (front right) or 4 (rear right). Inverting both branches
            // gives 0 front left / 2 front right / 4 rear right / 6 rear left like walls and cars.
            if (hook::MatchBytes( fn::OBJECT_HIT_ZONE.m_Address, fn::OBJECT_HIT_ZONE.m_Signature ))
            {
                constexpr std::uint8_t JNE[] = { 0x75 };
                constexpr std::uint8_t JE[] = { 0x74 };
                m_ZoneFront.Apply( "ObjectDamageSideFix front", fn::OBJECT_HIT_ZONE.m_Address + fn::OBJECT_HIT_ZONE_FRONT, "74 04", JNE );
                m_ZoneRear.Apply( "ObjectDamageSideFix rear", fn::OBJECT_HIT_ZONE.m_Address + fn::OBJECT_HIT_ZONE_REAR, "75 05", JE );
            }

            LOG_INFO( "ObjectDamageSideFix: {}",
                m_ZoneFront.IsApplied() && m_ZoneRear.IsApplied() ? "active" : "not applied, site does not match" );
        }

        if (yaw_torque)
        {
            // torque = lateral term - longitudinal term, 'fsubp st(1)' (DE E9) -> 'faddp st(1)' (DE C1).
            if (hook::MatchBytes( fn::YAW_TORQUE.m_Address, fn::YAW_TORQUE.m_Signature ))
            {
                constexpr std::uint8_t FADDP[] = { 0xDE, 0xC1 };
                m_YawTorque.Apply( "YawTorqueFix", fn::YAW_TORQUE.m_Address + fn::YAW_TORQUE_SUB, "DE E9", FADDP );
            }

            LOG_INFO( "YawTorqueFix: {}", m_YawTorque.IsApplied() ? "active" : "not applied, site does not match" );
        }
    }

    void SimFixes::Uninstall()
    {
        m_YawTorque.Restore();
        m_ZoneRear.Restore();
        m_ZoneFront.Restore();
    }
}
