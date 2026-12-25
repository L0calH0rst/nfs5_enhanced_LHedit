// driver_bake.h – State of '[BakedLight]' in the driver, for driver_bake.cpp and driver_sunshadow.cpp.

#pragma once

#include "track_baker.h"

namespace dx11z
{
    struct Driver::BakeState
    {
        TrackBaker m_Baker;
        BakedLight m_Light; // ready, SunShadow takes it with the next frame
        TrackBake m_Cars; // only the light on cars
        std::uint64_t m_Since = 0; // GetTickCount64 of the first frame with it
        float m_Share = 0.0f; // comes in softly
        bool m_CarLogged = false;
        // Lamps of the track on each car at night, see OnCarLight.
        struct CarLamps
        {
            const float * m_Place = nullptr; // names the car
            std::uint64_t m_Flip = 0; // frame + 1
            float m_Add[3] = {}; // on top of the night factor
        };
        CarLamps m_CarLamps[32];
        bool m_LampsLogged = false;
        // 'EyeAdaptation': the light the eyes are used to, 0 = none yet.
        float m_Eyes = 0.0f;
        float m_EyePlace[3] = {};
        std::int64_t m_EyeTime = 0;
        float m_EyeLeast = 1.0f, m_EyeMost = 1.0f; // for the log
        ComPtr<ID3D11BlendState> m_EyeBlend;
    };
}
