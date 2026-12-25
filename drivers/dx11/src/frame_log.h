#pragma once

// Frame log, '[Debug] FrameLogKey' in lfsp.ini: one CSV row per presented frame with the frame time, the time spent
// in Present, and the CPU and GPU time of each section of the frame. A section's time leaves out the sections nested in
// it, so the sections of a frame add up to its total. GPU times come from timestamp queries read a few frames later,
// without waiting for the GPU. Behind them the work of the scene draws: counts and CPU times (FrameCounts).

#include <windows.h>
#include <d3d11.h>
#include <intrin.h>

#include <cstdint>
#include <string>
#include <vector>

#include "log_writer.h"

namespace dx11z
{
    enum FrameSection : int
    {
        kFrameWorld,    // everything outside the other sections: the game, its world and HUD draws
        kFrameCars,     // car part draws (R3DCarLOD::Draw), glass replay
        kFrameCarRefl,  // car reflections: frame copy, blur chain, sky panorama, second paint draw
        kFrameWater,    // water reflection (DrawReflections, mirror batch capture)
        kFrameWet,      // reflection on the wet road
        kFrameAo,       // ambient occlusion
        kFrameClouds,   // cloud layer
        kFramePrecip,   // rain and snow
        kFrameParticles,// particle systems of the game (tire smoke, dust, spray)
        kFrameSky,      // sky edge fill, sky image
        kFrameLights,   // lamp glow tests, head light map, car light collection
        kFrameSun,      // sun shadows: maps, light over the track
        kFramePresent,  // resolve, copy, scale into the back buffer, overlays
        kFrameSectionCount,
        kFrameUnassigned = kFrameSectionCount // GPU only: the rest of a frame after its last free timestamp
    };

    // Work of one frame on the way from the game's batches to Direct3D.
    struct FrameCounts
    {
        std::uint32_t m_Batches = 0;    // batches of the game (Driver::Flush)
        std::uint32_t m_Vertices = 0;   // their vertices
        std::uint32_t m_SceneDraws = 0; // draws of these batches, with the edge, shore and back face passes
        std::uint32_t m_GpuCommands = 0;// all draws, copies, clears and resolves (Driver::GpuContext)
        std::uint32_t m_Pipelines = 0;  // calls of Driver::ApplyPipeline
        std::uint32_t m_Sets = 0;       // state calls of the driver (state_cache.h)
        std::uint32_t m_SetsSame = 0;   // of these the ones that set what was set already: StateCache 1 leaves them out
        std::uint32_t m_Uploads = 0;    // textures the game handed over (Driver::TextureUpdate)
        std::uint32_t m_LogLines = 0;   // lines for dx11z.log
        std::uint64_t m_Time[5] = {};   // time stamp counter, by FrameTimer
    };

    enum FrameTimer : int
    {
        kTimerFlush,    // Driver::Flush as a whole, with the reflection work inside
        kTimerPipeline, // Driver::ApplyPipeline, inside Flush
        kTimerBind,     // the block of state calls at the end of ApplyPipeline
        kTimerUpload,   // Driver::TextureUpdate
        kTimerLog,      // Driver::Log, handing the line over
        kTimerCount
    };

    class FrameLog
    {
    public:

        ~FrameLog();

        // Section changes; Begin returns false when not recording (End is then not needed). gpu = false: CPU work
        // only (called per mesh or batch), no timestamp, its GPU time stays with the section around it.
        bool Begin( FrameSection section, bool gpu = true );
        void End();

        bool Recording() const { return m_Recording; }
        // Before a GPU command: the timestamp of the section it belongs to, when that differs from the last one. A
        // section without GPU work so costs no timestamp.
        void Touch()
        {
            ++m_Counts.m_GpuCommands;
            if (m_GpuSection != m_Stamped)
                StampSection();
        }
        double Seconds() const;
        // Counted all the time, read only while recording.
        FrameCounts & Counts() { return m_Counts; }
        // The section the CPU is in, for the CPU profile (read by its thread).
        const int * SectionAddress() const { return &m_Section; }
        const std::string & Path() const { return m_Path; }

        // Opens <folder>dx11z_frames_<date>_<time>.csv and starts with the next frame.
        bool Start( ID3D11Device * device, ID3D11DeviceContext * context, const std::string & folder );
        // Waits for the GPU times still open, closes the file; returns the summary line for dx11z.log.
        std::string Stop();
        // Stop and free the queries, before the device goes.
        std::string Release();

        // Around IDXGISwapChain::Present: the end of a frame and the start of the next.
        void BeforePresent();
        void AfterPresent( bool race );

        // Scope of a section, for function bodies.
        class Scope
        {
        public:
            Scope( FrameLog & log, FrameSection section, bool gpu = true ) : m_Log( log ), m_On( log.Begin( section, gpu ) ) {}
            ~Scope()
            {
                if (m_On)
                    m_Log.End();
            }
            Scope( const Scope & ) = delete;
            Scope & operator=( const Scope & ) = delete;

        private:
            FrameLog & m_Log;
            bool m_On;
        };

        // CPU time of a block into FrameCounts::m_Time. Costs nothing but a test when not recording.
        class Timer
        {
        public:
            Timer( FrameLog & log, FrameTimer timer ) : m_Log( log ), m_Timer( timer ), m_On( log.m_Recording && !log.m_TimerOn[timer] )
            {
                if (m_On)
                {
                    log.m_TimerOn[timer] = true;
                    m_Start = __rdtsc();
                }
            }
            ~Timer() { Stop(); }
            void Stop()
            {
                if (m_On)
                {
                    m_Log.m_Counts.m_Time[m_Timer] += __rdtsc() - m_Start;
                    m_Log.m_TimerOn[m_Timer] = false;
                    m_On = false;
                }
            }
            Timer( const Timer & ) = delete;
            Timer & operator=( const Timer & ) = delete;

        private:
            FrameLog & m_Log;
            FrameTimer m_Timer;
            bool m_On;
            std::uint64_t m_Start = 0;
        };

    private:

        static constexpr int kSlots = 8;       // frames in flight for the GPU queries
        static constexpr int kMaxMarks = 1024; // section changes per frame with a GPU timestamp

        struct Slot
        {
            ID3D11Query * m_Disjoint = nullptr;
            std::vector<ID3D11Query *> m_Stamps;
            std::vector<std::uint8_t> m_Sections; // section from this stamp on
            int m_Marks = 0;
            bool m_Pending = false;
            bool m_FrameOpen = false;
            // CPU side of the row.
            std::uint64_t m_Frame = 0;
            double m_Time = 0.0;
            double m_FrameMs = 0.0;
            double m_PresentMs = 0.0;
            double m_Cpu[kFrameSectionCount] = {};
            int m_Lost = 0;
            bool m_Overflow = false;
            bool m_Race = false;
            FrameCounts m_Counts;
        };

        void Switch();
        void StampSection();
        void Mark( int section );
        bool ReadSlot( Slot & slot, bool wait );
        void WriteRow( const Slot & slot, bool gpu, const double * gpu_ms, double gpu_total );
        void OpenFrame();
        void ReleaseQueries();

        bool m_Recording = false;
        ID3D11Device * m_Device = nullptr;
        ID3D11DeviceContext * m_Context = nullptr;
        void Add( const char * format, ... ); // to m_Row
        LogWriter m_File; // a write of 64 KB now and then made frames of 10 ms and more
        bool m_FileOpen = false;
        std::string m_Row;
        std::string m_Path;

        Slot m_Slot[kSlots];
        int m_Current = 0;
        int m_Oldest = 0;          // oldest slot that may still be pending
        struct Open
        {
            int m_Section;
            bool m_Gpu;
        };
        std::vector<Open> m_Stack; // nested sections
        int m_Section = kFrameWorld;    // CPU time goes here
        int m_GpuSection = kFrameWorld; // section of the GPU commands from now on
        int m_Stamped = kFrameWorld;    // section of the last timestamp (equal to m_GpuSection when not recording)

        double m_TickMs = 0.0;     // ms per QueryPerformanceCounter tick
        std::int64_t m_StartTick = 0;
        std::int64_t m_LastTick = 0;    // last section change
        std::int64_t m_FrameTick = 0;   // after the last Present
        std::int64_t m_PresentTick = 0; // before Present
        std::uint64_t m_Frames = 0;

        FrameCounts m_Counts;      // frame in progress
        bool m_TimerOn[kTimerCount] = {};
        std::uint64_t m_StartTsc = 0;
        double m_TscMs = 0.0;      // ms per tick of the time stamp counter, measured since the start

        // For the summary.
        double m_CountSum[7 + kTimerCount] = {};
        std::vector<float> m_FrameTimes;
        double m_CpuSum[kFrameSectionCount] = {};
        double m_GpuSum[kFrameSectionCount + 1] = {};
        double m_MarkSum = 0.0;
        double m_GpuTotalSum = 0.0;
        double m_PresentSum = 0.0;
        std::uint64_t m_GpuFrames = 0;
        std::uint64_t m_GpuMissing = 0;
        std::uint64_t m_LostMarks = 0;
    };

    const char * FrameSectionName( int section );
}
