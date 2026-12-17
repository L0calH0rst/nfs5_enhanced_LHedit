// Own sounds (roof, windows) through MCI in a separate thread, and their volume from the game's effects slider.

#include "lfsp_internal.h"

namespace lfsp
{
    // ---- Sounds through MCI in an own thread ----
    // mciSendString with mpegvideo (DirectShow) can block when opening and playing; until v9v this ran in the game thread
    // (key press, first frame). Now the game thread puts commands into a queue, an own thread runs them one after
    // the other. mpegvideo needs a message loop in the thread that opens the device: so the thread waits
    // with MsgWaitForMultipleObjects and dispatches messages. With Measure slow commands (> 5 ms) go to the log.
    struct SoundCommand
    {
        std::string text;
        std::string what; // text for an error message ("" = report errors only with Measure)
    };

    SRWLOCK g_soundLock = SRWLOCK_INIT;
    std::vector< SoundCommand > g_soundQueue;
    HANDLE g_soundWake = nullptr;
    bool g_soundThreadFailed = false;

    void RunSoundCommand(const SoundCommand & c)
    {
        LARGE_INTEGER t0, t1, freq;
        QueryPerformanceCounter(&t0);
        const MCIERROR err = mciSendStringA(c.text.c_str(), nullptr, 0, nullptr);
        QueryPerformanceCounter(&t1);
        QueryPerformanceFrequency(&freq);
        const double ms = static_cast<double>(t1.QuadPart - t0.QuadPart) * 1000.0 / static_cast<double>(freq.QuadPart);
        if (err != 0 && (!c.what.empty() || g_measure))
        {
            char text[256] = {};
            mciGetErrorStringA(err, text, sizeof(text));
            Log("Sound: '%s' failed (%s)%s%s", c.text.c_str(), text, c.what.empty() ? "" : ": ",
                c.what.c_str());
        }
        if (g_measure && ms > 5.0)
        {
            Log("Sound: '%s' took %.1f ms", c.text.c_str(), ms);
        }
    }

    DWORD WINAPI SoundThread(void *)
    {
        for (;;)
        {
            MsgWaitForMultipleObjects(1, &g_soundWake, FALSE, INFINITE, QS_ALLINPUT);
            MSG msg;
            while (PeekMessageA(&msg, nullptr, 0, 0, PM_REMOVE))
            {
                TranslateMessage(&msg);
                DispatchMessageA(&msg);
            }
            std::vector< SoundCommand > todo;
            AcquireSRWLockExclusive(&g_soundLock);
            todo.swap(g_soundQueue);
            ReleaseSRWLockExclusive(&g_soundLock);
            for (const SoundCommand & c : todo)
            {
                RunSoundCommand(c);
            }
        }
    }

    // Queue a command; the thread is made at the first command (not in DllMain). Without a thread directly, as until v9v.
    void QueueSound(std::string text, std::string what)
    {
        if (!g_soundWake && !g_soundThreadFailed)
        {
            g_soundWake = CreateEventA(nullptr, FALSE, FALSE, nullptr);
            HANDLE t = g_soundWake ? CreateThread(nullptr, 0, &SoundThread, nullptr, 0, nullptr) : nullptr;
            if (t)
            {
                CloseHandle(t);
            }
            else
            {
                if (g_soundWake)
                {
                    CloseHandle(g_soundWake);
                    g_soundWake = nullptr;
                }
                g_soundThreadFailed = true;
            }
            Log("Sound: own thread %s", t ? "started" : "failed, commands in the game thread");
        }
        SoundCommand c{ std::move(text), std::move(what) };
        if (!g_soundWake)
        {
            RunSoundCommand(c);
            return;
        }
        AcquireSRWLockExclusive(&g_soundLock);
        g_soundQueue.push_back(std::move(c));
        ReleaseSRWLockExclusive(&g_soundLock);
        SetEvent(g_soundWake);
    }

    // Open a sound under an MCI alias (type mpegvideo plays WAV and MP3 and can set the volume).
    void OpenSound(const char * alias, const std::string & file, int volume)
    {
        if (file.empty())
        {
            return;
        }
        const std::string path = (file.find(':') != std::string::npos ? "" : g_soundDir) + file;
        std::string use = path;
        if (GetFileAttributesA(use.c_str()) == INVALID_FILE_ATTRIBUTES)
        {
            const auto dot = use.find_last_of('.');
            const std::string ext = dot == std::string::npos ? "" : use.substr(dot);
            const std::string other = _stricmp(ext.c_str(), ".mp3") == 0 ? ".wav" : ".mp3";
            use = (dot == std::string::npos ? use : use.substr(0, dot)) + other;
            if (GetFileAttributesA(use.c_str()) == INVALID_FILE_ATTRIBUTES)
            {
                Log("Sound %s: %s missing (also %s)", alias, path.c_str(), other.c_str());
                return;
            }
        }
        QueueSound("open \"" + use + "\" type mpegvideo alias " + alias, std::string(alias) + " not opened");
        QueueSound(std::string("setaudio ") + alias + " volume to " + std::to_string(volume * 10));
        Log("Sound %s: %s (volume %d %%)", alias, use.c_str(), volume);
    }

    float CarSoundGain(void * model); // further down (needs camera and car list)

    // Volume when playing: RoofVolume/WindowVolume × effects slider of the game × distance (SoundFollowGame)
    void PlayCarSound(const char * alias, void * model)
    {
        const int base = std::strcmp(alias, "window") == 0 ? g_windowVolume : g_roofVolume;
        const float gain = g_soundFollowGame ? CarSoundGain(model) : 1.0f;
        const int volume = std::clamp(static_cast<int>(static_cast<float>(base) * 10.0f * gain + 0.5f), 0, 1000);
        QueueSound(std::string("setaudio ") + alias + " volume to " + std::to_string(volume));
        if (g_measure)
        {
            Log("Sound %s: volume %d of 1000 (base %d %%, factor %.2f)", alias, volume, base, gain);
        }
        if (volume == 0)
        {
            return;
        }
        QueueSound(std::string("play ") + alias + " from 0");
    }

    // ---- Sounds: effects slider of the game and distance to the listener (C7) ----
    // Snd_PlaySample uses the effects slider 0x5D1744 as factor / 128 (DAT_005d1744 * x >> 7); Game_SimStep fades it
    // in at the race start, Snd_ToggleMute sets it to 0. 0x657C94 != 0 = sound off. Listener: 0x655E50 (Game_CamListener,
    // already moved to the car with TvSoundDistance).
    constexpr std::uintptr_t kSfxLevel = 0x5D1744;
    constexpr std::uintptr_t kAudioOff = 0x657C94;
    constexpr std::uintptr_t kSoundListener = 0x655E50;

    unsigned char * SimCarOfModel(void * model)
    {
        for (int i = 0; i < g_maxCars; ++i)
        {
            unsigned char * car = CarAt(static_cast<std::uint32_t>(i));
            if (car && At<void *>(car, 0x74C) == model)
            {
                return car;
            }
        }
        return nullptr;
    }

    float CarSoundGain(void * model)
    {
        if (*reinterpret_cast<const int *>(kAudioOff) != 0)
        {
            return 0.0f;
        }
        float gain = std::clamp(static_cast<float>(*reinterpret_cast<const int *>(kSfxLevel)) / 128.0f, 0.0f, 1.0f);
        if (InFrontend() || g_soundDistance <= 0.0f)
        {
            return gain;
        }
        const unsigned char * car = SimCarOfModel(model);
        if (car)
        {
            const float * p = &At<float>(const_cast<unsigned char *>(car), kCarPos);
            const float * l = reinterpret_cast<const float *>(kSoundListener);
            const float d = std::sqrt((p[0] - l[0]) * (p[0] - l[0]) + (p[1] - l[1]) * (p[1] - l[1]) + (p[2] - l[2]) * (p[2] - l[2]));
            gain *= d > g_soundDistance ? g_soundDistance / d : 1.0f;
        }
        return gain;
    }

    // Pause menu: Sim_gStepCount stands still (as in AnimNowMs). Running roof and window sounds pause.
    void UpdateSoundPause()
    {
        static int lastStep = 0;
        static DWORD lastChange = 0;
        static bool paused = false;
        const DWORD now = GetTickCount();
        const int step = *reinterpret_cast<const int *>(kSimStepCount);
        if (step != lastStep || InFrontend())
        {
            lastStep = step;
            lastChange = now;
        }
        const bool pause = now - lastChange > 100;
        if (pause == paused || !g_soundsOpen)
        {
            return;
        }
        paused = pause;
        for (const char * alias : { "roofopen", "roofclose", "window" })
        {
            QueueSound(std::string(pause ? "pause " : "resume ") + alias);
        }
    }
}
