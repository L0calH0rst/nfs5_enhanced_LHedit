#include "menu_baker.h"

#include "track_images.h"
#include "track_prep.h"
#include "track_suns.h"

#include <chrono>

#include <windows.h>

namespace dx11z
{
    namespace
    {
        // A broken file must not end the game.
        bool GuardedRead( const std::uint8_t * file, TrackGeometry & track, std::vector<std::array<float, 3>> & road )
        {
            __try
            {
                if (!ReadTrackGeometry( file, file, track ))
                    return false;
                ReadTrackRoad( file, file, road );
                return true;
            }
            __except (EXCEPTION_EXECUTE_HANDLER)
            {
                return false;
            }
        }
    }

    MenuBaker::~MenuBaker()
    {
        Stop();
        if (m_Thread.joinable())
            m_Thread.join();
    }

    void MenuBaker::Start( const Settings & settings )
    {
        if (m_Busy)
            return;
        if (m_Thread.joinable())
            m_Thread.join();
        m_Stop = false;
        m_Busy = true;
        try
        {
            m_Thread = std::thread( [this, settings] { Run( settings ); } );
        }
        catch (const std::exception &)
        {
            m_Busy = false;
        }
    }

    std::vector<MenuBaker::Report> MenuBaker::TakeReports()
    {
        const std::lock_guard<std::mutex> lock( m_Lock );
        return std::exchange( m_Reports, {} );
    }

    void MenuBaker::Run( const Settings & settings )
    {
        ::SetThreadPriority( ::GetCurrentThread(), THREAD_PRIORITY_LOWEST );
        for (const TrackSun & sun : TRACK_SUNS)
        {
            if (m_Stop)
                break;
            const auto start = std::chrono::steady_clock::now();
            const char * what = nullptr;
            try
            {
                what = Bake( settings, sun );
            }
            catch (const std::exception &)
            {
                what = "FAILED, out of memory";
            }
            if (what == nullptr)
                continue;
            try
            {
                const std::lock_guard<std::mutex> lock( m_Lock );
                m_Reports.push_back( { sun.m_Name, what, std::chrono::duration<float>( std::chrono::steady_clock::now() - start ).count() } );
            }
            catch (const std::exception &)
            {
            }
        }
        m_Busy = false;
    }

    // The same steps in the same order as in the race (UpdateSunTrack, TrackBaker): only then the race takes the file. Null: nothing to do.
    const char * MenuBaker::Bake( const Settings & settings, const TrackSun & sun )
    {
        PrepOrder order;
        order.m_Track = settings.m_Tracks + sun.m_Name;
        order.m_File = settings.m_Lights + sun.m_Name + ".light";
        order.m_Settings = settings.m_Bake;
        order.m_Sky = order.m_Bake = true;
        sun.Place( settings.m_SunHeight, order.m_Sun );
        order.m_Stamp = BakeStamp( order.m_Track, order.m_Sun, settings.m_Bake );
        if (HasPrep( order.m_File, order.m_Stamp ))
            return nullptr;

        TrackPrep prep;
        {
            std::vector<std::uint8_t> data;
            if (!ReadWholeFile( order.m_Track + ".crp", data ))
                return "not there";
            if (!GuardedRead( data.data(), prep.m_Track, prep.m_Road ))
                return "not readable";
        }
        const QuietFit quiet = { m_Stop, settings.m_Bake.m_Threads };
        MakePrep( order, prep, &quiet );
        if (!prep.m_Sky)
            return m_Stop ? "stopped" : "has no sun in its light";
        if (StampBake( order.m_File, prep.m_Key, order.m_Stamp ))
            return "is still good";
        TrackBake bake;
        if (!BakeTrack( prep.m_Track, prep.m_Light, prep.m_Sources, prep.m_Road, prep.m_Whole, settings.m_Bake, m_Stop, bake ) || m_Stop)
            return m_Stop ? "stopped" : "FAILED";
        return SaveBake( order.m_File, prep.m_Key, bake, order.m_Stamp ) ? "worked out and saved" : "NOT saved";
    }
}
