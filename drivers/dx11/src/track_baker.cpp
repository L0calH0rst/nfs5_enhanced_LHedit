#include "track_baker.h"

#include <chrono>

namespace dx11z
{
    void TrackBaker::Start( ID3D11Device * device, Order && order )
    {
        Stop();
        m_Stop = m_Done = false;
        m_Result = {};
        device->AddRef();
        ComPtr<ID3D11Device> keep;
        *keep.Put() = device;
        m_Thread = std::thread( [this, own = std::move( order ), keep = std::move( keep )]() mutable
        {
            ::SetThreadPriority( ::GetCurrentThread(), THREAD_PRIORITY_LOWEST );
            const auto start = std::chrono::steady_clock::now();
            Result & out = m_Result;
            try
            {
                const std::uint64_t key = own.m_Key;
                out.m_Read = LoadBake( own.m_File, key, out.m_Bake );
                const bool sources = !own.m_Sources.m_Corners.empty();
                if (!out.m_Read && !sources)
                    ::DeleteFileA( own.m_File.c_str() ); // damaged: the next race works all of it out
                const bool there = out.m_Read || sources && BakeTrack( own.m_Track, own.m_Light, own.m_Sources, own.m_Road, own.m_Whole, own.m_Settings, m_Stop, out.m_Bake );
                // The order takes some 20 MB, the pictures are copied next.
                const std::string file = std::move( own.m_File );
                const std::uint64_t stamp = own.m_Stamp;
                own = {};
                if (there && !m_Stop)
                {
                    out.m_Ok = out.m_Light.Set( keep.Get(), out.m_Bake );
                    out.m_Saved = !out.m_Read && SaveBake( file, key, out.m_Bake, stamp );
                }
            }
            catch (const std::exception &) // the game leaves little room at times: then the light of the corners stays
            {
                out.m_Ok = false;
            }
            out.m_Bake.m_Places = {};
            out.m_Bake.m_Light = {};
            out.m_Bake.m_LampLight = {};
            out.m_Bake.m_NightLight = {};
            out.m_Bake.m_NightPlaces = {};
            out.m_Bake.m_Shade = {};
            out.m_Seconds = std::chrono::duration<float>( std::chrono::steady_clock::now() - start ).count();
            m_Done = true;
        } );
    }

    void TrackBaker::Wait( unsigned most ) const
    {
        for (const std::uint64_t start = ::GetTickCount64(); Busy() && ::GetTickCount64() - start < most;)
            ::Sleep( 1 );
    }

    void TrackBaker::Stop()
    {
        m_Stop = true;
        if (m_Thread.joinable())
            m_Thread.join();
        m_Done = false;
    }

    bool TrackBaker::Take( Result & out )
    {
        if (!m_Done)
            return false;
        m_Thread.join();
        m_Done = false;
        out = std::move( m_Result );
        m_Result = {};
        return true;
    }
}
