// track_baker.h – Has the baked light of a track worked out or read from its file on a thread of its own, while the race runs.

#pragma once

#include "baked_light.h"

#include <atomic>
#include <string>
#include <thread>

namespace dx11z
{
    class TrackBaker
    {
    public:
        struct Order
        {
            TrackGeometry m_Track; // after FitSkyLight
            SunLight m_Light;
            TrackSources m_Sources; // empty: the light can only be read
            std::vector<std::array<float, 3>> m_Road;
            std::vector<std::uint32_t> m_Whole;
            BakeSettings m_Settings;
            std::string m_File; // where it is kept
            std::uint64_t m_Stamp = 0; // BakeStamp
            std::uint64_t m_Key = 0; // BakeKey
        };
        struct Result
        {
            BakedLight m_Light;
            TrackBake m_Bake; // its pictures are on the graphics card already: only the light on cars and the report
            bool m_Ok = false, m_Read = false, m_Saved = false;
            float m_Seconds = 0.0f;
        };

        TrackBaker() = default;
        ~TrackBaker() { Stop(); }
        TrackBaker( const TrackBaker & ) = delete;
        TrackBaker & operator=( const TrackBaker & ) = delete;

        void Start( ID3D11Device * device, Order && order );
        void Stop(); // waits for the thread, some milliseconds
        [[nodiscard]] bool Busy() const { return m_Thread.joinable() && !m_Done; }
        void Wait( unsigned most ) const; // milliseconds
        // The result once, when it is there.
        bool Take( Result & out );

    private:
        std::thread m_Thread;
        std::atomic<bool> m_Stop = false, m_Done = false;
        Result m_Result;
    };
}
