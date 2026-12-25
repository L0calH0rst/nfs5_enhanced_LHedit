// track_suns.h – Where the sun stands on each track.

#pragma once

#include <cmath>
#include <string>

namespace dx11z
{
    // Sun of each track, degrees over the horizon and clockwise from +z. Not stored in the game: searched on the tracks,
    // the direction whose shadows and bright sides explain the baked light best (the game baked some tracks with two
    // lights from two sides, coastal a warm one at 20 / 130 and a cool one at 32 / 195: one between them). The five city
    // tracks and the skidpad have no sun in their colours, the industrial one hardly any.
    struct TrackSun
    {
        const char * m_Name;
        float m_Height;
        float m_Turn;

        // Place of the sun, 'own' = 'SunHeight', 0 = that of the track. Far away: all shadows run the same way, and the numbers stay exact.
        void Place( float own, float place[3] ) const
        {
            constexpr float DISTANCE = 60000.0f; // metres
            const float height = (own > 0.0f ? own : m_Height) * 0.0174533f, turn = m_Turn * 0.0174533f;
            place[0] = DISTANCE * std::cos( height ) * std::sin( turn );
            place[1] = DISTANCE * std::sin( height );
            place[2] = DISTANCE * std::cos( height ) * std::cos( turn );
        }
    };
    inline constexpr TrackSun TRACK_SUNS[] = { { "coastal", 26.0f, 150.0f }, { "alps", 44.0f, 130.0f }, { "forest", 68.0f, 5.0f }, { "castle", 68.0f, 315.0f },
        { "autobahn", 62.0f, 50.0f }, { "farmland", 22.0f, 85.0f }, { "foothills", 40.0f, 310.0f }, { "canyon", 80.0f, 280.0f } };

    // 'name' in small letters, without the folder. Null: no sun.
    inline const TrackSun * SunOfTrackName( const std::string & name )
    {
        for (const TrackSun & one : TRACK_SUNS)
            if (name.rfind( one.m_Name, 0 ) == 0)
                return &one;
        return nullptr;
    }
}
