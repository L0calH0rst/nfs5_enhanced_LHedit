#include "log_writer.h"

namespace dx11z
{
    bool LogWriter::Open(
        const std::string & path
    )
    {
        Close();
        ::AcquireSRWLockExclusive( &m_FileLock );
        m_File = ::CreateFileA( path.c_str(), GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, CREATE_ALWAYS,
            FILE_ATTRIBUTE_NORMAL, nullptr );
        const bool open = m_File != INVALID_HANDLE_VALUE;
        ::ReleaseSRWLockExclusive( &m_FileLock );
        return open;
    }

    void LogWriter::Close()
    {
        Stop();
        ::AcquireSRWLockExclusive( &m_FileLock );
        if (m_File != INVALID_HANDLE_VALUE)
            ::CloseHandle( m_File );
        m_File = INVALID_HANDLE_VALUE;
        ::ReleaseSRWLockExclusive( &m_FileLock );
    }

    void LogWriter::Write(
        const char * line
    )
    {
        ::AcquireSRWLockExclusive( &m_Lock );
        // The log had Windows line ends before as well (text mode).
        for (; *line != '\0'; ++line)
        {
            if (*line == '\n')
                m_Pending += '\r';
            m_Pending += *line;
        }
        m_Pending += "\r\n";
        if (m_Threaded)
        {
            ::ReleaseSRWLockExclusive( &m_Lock );
            ::WakeConditionVariable( &m_Wake );
            return;
        }
        std::string text;
        text.swap( m_Pending );
        ::AcquireSRWLockExclusive( &m_FileLock );
        ::ReleaseSRWLockExclusive( &m_Lock );
        Put( text );
        ::ReleaseSRWLockExclusive( &m_FileLock );
    }

    void LogWriter::Start()
    {
        if (m_Thread != nullptr)
            return;
        // The thread holds the module: a FreeLibrary without Stop must not take the code away under it.
        if (!::GetModuleHandleExA( GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS, 
            reinterpret_cast<const char *>(&LogWriter::ThreadMain), &m_Module ))
            return;
        m_Quit = false;
        m_Threaded = true;
        m_Thread = ::CreateThread( nullptr, 0, ThreadMain, this, 0, nullptr );
        if (m_Thread == nullptr)
        {
            m_Threaded = false;
            ::FreeLibrary( m_Module );
            return;
        }
        ::SetThreadPriority( m_Thread, THREAD_PRIORITY_BELOW_NORMAL );
    }

    void LogWriter::Stop()
    {
        if (m_Thread == nullptr)
            return;
        ::AcquireSRWLockExclusive( &m_Lock );
        m_Quit = true;
        ::ReleaseSRWLockExclusive( &m_Lock );
        ::WakeConditionVariable( &m_Wake );
        ::WaitForSingleObject( m_Thread, INFINITE );
        ::CloseHandle( m_Thread );
        m_Thread = nullptr;
    }

    void LogWriter::Drain()
    {
        // No other thread is left. This one may have been killed with a lock in its hand: never wait for one. Killed between the
        // write and the clear, its last lines appear twice, but none is missing.
        if (!::TryAcquireSRWLockExclusive( &m_Lock ))
            return;
        m_Threaded = false;
        Put( m_Writing );
        Put( m_Pending );
        m_Writing.clear();
        m_Pending.clear();
        ::ReleaseSRWLockExclusive( &m_Lock );
    }

    DWORD WINAPI LogWriter::ThreadMain(
        void * parameter
    )
    {
        auto * self = static_cast<LogWriter *>(parameter);
        const HMODULE module = self->m_Module;
        self->Run();
        ::FreeLibraryAndExitThread( module, 0 );
    }

    void LogWriter::Run()
    {
        for (bool quit = false; !quit;)
        {
            ::AcquireSRWLockExclusive( &m_Lock );
            while (m_Pending.empty() && !m_Quit)
                ::SleepConditionVariableSRW( &m_Wake, &m_Lock, INFINITE, 0 );
            m_Writing.swap( m_Pending );
            quit = m_Quit;
            if (quit)
                m_Threaded = false;
            ::AcquireSRWLockExclusive( &m_FileLock );
            ::ReleaseSRWLockExclusive( &m_Lock );
            Put( m_Writing );
            m_Writing.clear();
            ::ReleaseSRWLockExclusive( &m_FileLock );
        }
    }

    // Under m_FileLock.
    void LogWriter::Put(
        const std::string & text
    )
    {
        DWORD written = 0;
        if (m_File != INVALID_HANDLE_VALUE && !text.empty())
            ::WriteFile( m_File, text.data(), static_cast<DWORD>(text.size()), &written, nullptr );
    }
}
