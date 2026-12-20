#pragma once

// CPU profile, '[Debug] FrameLogProfile' in lfsp.ini: runs with the frame log (frame_log.h) and writes
// <frame log name>.profile.txt. A thread of its own stops the game thread about once a millisecond for some
// microseconds and notes where it is, with the return addresses on its stack; at the start and every five seconds it
// reads the CPU time of every thread of the process. Nothing is evaluated here: the file holds raw addresses, the
// report script maps them to functions.

#include <windows.h>

#include <string>

namespace dx11z
{
    class CpuProfile
    {
    public:

        // Profiles the calling thread. 'section' is the frame section the game thread is in, 'front_end' the game's own
        // menu flag; both are read while the thread is stopped and must stay valid until Stop.
        bool Start( const std::string & path, const int * section, const int * front_end );
        // Waits for the last lines of the file; returns the summary line for dx11z.log, empty when not running.
        std::string Stop();

        bool Running() const { return m_Thread != nullptr; }

    private:

        static DWORD WINAPI ThreadMain( void * parameter );
        void Run();

        HANDLE m_Thread = nullptr;
        HANDLE m_StopEvent = nullptr;
        HANDLE m_DoneEvent = nullptr;
        HANDLE m_Target = nullptr;   // the game thread
        DWORD m_TargetId = 0;
        std::uintptr_t m_StackBase = 0; // of the game thread
        const int * m_Section = nullptr;
        const int * m_FrontEnd = nullptr;
        std::string m_Path;
        std::string m_Summary;       // written by the thread before m_DoneEvent
    };
}
