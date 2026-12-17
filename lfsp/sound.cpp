// Own sounds (roof, windows) through MCI in a separate thread, and their volume from the game's effects slider.

#include "lfsp_internal.h"

namespace lfsp
{
    // ---- Geräusche über MCI in einem eigenen Faden ----
    // mciSendString kann mit mpegvideo (DirectShow) beim Öffnen und Abspielen blockieren; bis v9v lief das im Spiel-Faden
    // (Tastendruck, erstes Bild). Jetzt stellt der Spiel-Faden Befehle in eine Schlange, ein eigener Faden führt sie der
    // Reihe nach aus. mpegvideo braucht in dem Faden, der das Gerät öffnet, eine Nachrichtenschleife: der Faden wartet
    // deshalb mit MsgWaitForMultipleObjects und verteilt Nachrichten. Mit Measure kommen langsame Befehle (> 5 ms) ins Log.
    struct SoundCommand
    {
        std::string text;
        std::string what; // Text für eine Fehlermeldung ("" = Fehler nur mit Measure melden)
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
            Log("Geraeusch: '%s' fehlgeschlagen (%s)%s%s", c.text.c_str(), text, c.what.empty() ? "" : ": ",
                c.what.c_str());
        }
        if (g_measure && ms > 5.0)
        {
            Log("Geraeusch: '%s' dauerte %.1f ms", c.text.c_str(), ms);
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

    // Befehl einreihen; der Faden entsteht beim ersten Befehl (nicht in DllMain). Ohne Faden wie bis v9v direkt.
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
            Log("Geraeusch: eigener Faden %s", t ? "gestartet" : "fehlgeschlagen, Befehle im Spiel-Faden");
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

    // Geräusch unter einem MCI-Alias öffnen (Typ mpegvideo spielt WAV und MP3 und kann die Lautstärke setzen).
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
                Log("Geraeusch %s: %s fehlt (auch %s)", alias, path.c_str(), other.c_str());
                return;
            }
        }
        QueueSound("open \"" + use + "\" type mpegvideo alias " + alias, std::string(alias) + " nicht geoeffnet");
        QueueSound(std::string("setaudio ") + alias + " volume to " + std::to_string(volume * 10));
        Log("Geraeusch %s: %s (Lautstaerke %d %%)", alias, use.c_str(), volume);
    }

    float CarSoundGain(void * model); // weiter unten (braucht Kamera und Autoliste)

    // Lautstärke beim Abspielen: RoofVolume/WindowVolume × Effekte-Regler des Spiels × Abstand (SoundFollowGame)
    void PlayCarSound(const char * alias, void * model)
    {
        const int base = std::strcmp(alias, "window") == 0 ? g_windowVolume : g_roofVolume;
        const float gain = g_soundFollowGame ? CarSoundGain(model) : 1.0f;
        const int volume = std::clamp(static_cast<int>(static_cast<float>(base) * 10.0f * gain + 0.5f), 0, 1000);
        QueueSound(std::string("setaudio ") + alias + " volume to " + std::to_string(volume));
        if (g_measure)
        {
            Log("Geraeusch %s: Lautstaerke %d von 1000 (Grundwert %d %%, Faktor %.2f)", alias, volume, base, gain);
        }
        if (volume == 0)
        {
            return;
        }
        QueueSound(std::string("play ") + alias + " from 0");
    }

    // ---- Geräusche: Effekte-Regler des Spiels und Abstand zum Hörer (C7) ----
    // Snd_PlaySample nimmt den Effekte-Regler 0x5D1744 als Faktor / 128 (DAT_005d1744 * x >> 7); Game_SimStep blendet ihn
    // zum Rennstart ein, Snd_ToggleMute setzt ihn auf 0. 0x657C94 != 0 = Ton aus. Hörer: 0x655E50 (Game_CamListener,
    // mit TvSoundDistance schon ans Auto gerückt).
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

    // Pausenmenü: Sim_gStepCount steht still (wie in AnimNowMs). Laufende Verdeck- und Scheibengeräusche halten an.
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
