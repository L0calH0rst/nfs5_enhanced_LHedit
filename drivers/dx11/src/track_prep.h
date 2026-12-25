// track_prep.h – The light of the corners of a track (FitSkyLight) and all that is made of it, worked out or read from its file.
// The file lies beside that of the baked light. With both there the light of a track is ready when the race starts.

#pragma once

#include "loose_light.h"
#include "track_bake.h"

#include <array>
#include <string>
#include <vector>

namespace dx11z
{
    struct TrackPrep
    {
        TrackGeometry m_Track; // in: as ReadTrackGeometry leaves it
        std::vector<std::array<float, 3>> m_Road; // in: ReadTrackRoad

        SunLight m_Light;
        LooseLight::Maps m_Loose;
        TrackSources m_Sources; // for BakeTrack; empty when read
        std::vector<std::uint32_t> m_Whole;
        std::uint64_t m_Key = 0; // BakeKey
        bool m_Ok = false; // FitSunLight
        bool m_Sky = false; // FitSkyLight
        bool m_LooseOk = false;
        bool m_Read = false; // from the file
    };

    struct PrepOrder
    {
        float m_Sun[3] = {}; // its place
        bool m_Sky = false; // the light for 'NewLight' as well
        bool m_Bake = false; // and what BakeTrack needs
        std::string m_Track; // files of the track without the ending
        std::string m_File; // of the baked light; the file of this one is beside it
        std::uint64_t m_Stamp = 0; // BakeStamp
        BakeSettings m_Settings;
    };

    // Reads it, or works it out and keeps it. Without 'm_Bake' no file is used. May throw std::bad_alloc.
    void MakePrep( const PrepOrder & order, TrackPrep & prep, const QuietFit * quiet = nullptr );

    // Whether both files are there with this stamp.
    bool HasPrep( const std::string & file, std::uint64_t stamp );
}
