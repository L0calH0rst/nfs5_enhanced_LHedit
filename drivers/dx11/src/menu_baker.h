// menu_baker.h – Works out the baked light of all tracks ahead, from their files while the menu is open ('[BakedLight] InMenu').
// The race then only has to read it.

#pragma once

#include "track_bake.h"

#include <atomic>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace dx11z
{
    class MenuBaker
    {
    public:
        struct Settings
        {
            std::string m_Tracks; // folder with the tracks, with the last \.
            std::string m_Lights; // folder for the light, with the last \.
            float m_SunHeight = 0.0f; // 'SunHeight', 0 = that of each track
            BakeSettings m_Bake;
        };
        struct Report
        {
            std::string m_Track;
            const char * m_What = ""; // null terminated, for the log
            float m_Seconds = 0.0f;
        };

        MenuBaker() = default;
        ~MenuBaker();
        MenuBaker( const MenuBaker & ) = delete;
        MenuBaker & operator=( const MenuBaker & ) = delete;

        // Goes through all tracks on a thread of its own, one after the other. Not while Busy().
        void Start( const Settings & settings );
        void Stop() { m_Stop = true; } // does not wait: the thread ends soon after
        [[nodiscard]] bool Busy() const { return m_Busy; }
        // What was done since the last time.
        std::vector<Report> TakeReports();

    private:
        void Run( const Settings & settings );
        const char * Bake( const Settings & settings, const struct TrackSun & sun );

        std::thread m_Thread;
        std::atomic<bool> m_Stop = false, m_Busy = false;
        std::mutex m_Lock;
        std::vector<Report> m_Reports;
    };
}
