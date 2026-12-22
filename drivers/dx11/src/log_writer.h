// log_writer.h – Text file written by a thread of its own: dx11z.log while the device lives, the rows of the frame log,
// lfsp.log (lfsp.asi compiles this file too).
// Opening and writing a file can wait for the disk or the virus scanner: up to 55 ms in one frame of a race (TOOLS.md, stutters).

#pragma once

#include <windows.h>

#include <string>

namespace dx11z
{
    class LogWriter
    {
    public:

        LogWriter() = default;
        LogWriter( const LogWriter & ) = delete;
        LogWriter & operator=( const LogWriter & ) = delete;

        // Opens the file empty, false when that fails. Before Start and after Stop every line is written at once by the caller.
        bool Open( const std::string & path );
        void Close();
        // Adds one line, from any thread.
        void Write( const char * line );
        // From here on the thread writes, as soon as a line is there. From DllMain it begins when that returns.
        void Start();
        // Waits until all lines are written and the thread is gone. Not from DllMain.
        void Stop();
        // Writes what is left when the process ends, the thread is already gone then. Only from DllMain at process exit.
        void Drain();

    private:

        static DWORD WINAPI ThreadMain( void * parameter );
        void Run();
        void Put( const std::string & text );

        SRWLOCK m_Lock = SRWLOCK_INIT;      // m_Pending, m_Threaded
        SRWLOCK m_FileLock = SRWLOCK_INIT;  // m_File, so lines stay in order
        CONDITION_VARIABLE m_Wake = CONDITION_VARIABLE_INIT;
        std::string m_Pending;
        std::string m_Writing;              // what the thread is writing, empty again when it is in the file
        bool m_Threaded = false;
        bool m_Quit = false;
        HANDLE m_File = INVALID_HANDLE_VALUE;
        HANDLE m_Thread = nullptr;
        HMODULE m_Module = nullptr;         // held by the thread
    };
}
