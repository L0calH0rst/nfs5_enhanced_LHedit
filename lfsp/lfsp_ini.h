// lfsp_ini.h – Lesen der lfsp.ini in lfsp.asi (lfsp.cpp, weather.cpp, coverage.cpp). Der eingebaute Wert kommt aus
// der Tabelle lfsp_defaults.h (der Wert an der Lesestelle gilt nur für Schlüssel, die dort fehlen). Startbericht: Jeder
// fehlende Schlüssel kommt einmal mit dem eingebauten Wert ins Log, jeder Zahlenwert außerhalb des Bereichs der
// Tabelle ebenso. Andere Dateien (.tpg) gehen unverändert durch. dx11z macht dasselbe in Driver::ReadLfspConfig.
#pragma once

#include <windows.h>

#include <cstdio>
#include <set>
#include <string>

#include "lfsp_defaults.h"

namespace lfsp_ini
{
    using LogFn = void (*)(const char *, ...);

    inline LogFn g_log = nullptr;
    inline std::string g_path;           // Pfad der lfsp.ini
    inline std::set< std::string > g_reported;
    inline int g_missing = 0;

    inline void Begin(const char * path, LogFn log)
    {
        g_path = path ? path : "";
        g_log = log;
    }

    inline bool IsConfig(const char * file)
    {
        return file && !g_path.empty() && _stricmp(file, g_path.c_str()) == 0;
    }

    // Steht der Schlüssel in der Datei (auch leer)?
    inline bool Has(const char * section, const char * key, const char * file)
    {
        char probe[4] = {};
        GetPrivateProfileStringA(section, key, "\x01", probe, sizeof(probe), file);
        return probe[0] != '\x01';
    }

    inline void Missing(const char * section, const char * key, const char * fallback)
    {
        const LfspDefault * d = LfspFindDefault(section, key);
        if ((d && (d->flags & (kLfspLegacy | kLfspOptional))) || !g_reported.insert(std::string(section) + "]" + key).second)
        {
            return;
        }
        ++g_missing;
        if (g_log)
        {
            g_log("INI: [%s] %s fehlt, eingebauter Wert '%s'", section, key, fallback ? fallback : "");
        }
    }

    // Steht der Schlüssel in der Datei: Zahlenwert gegen den Bereich der Tabelle prüfen (einmal melden)
    inline void CheckRange(const char * section, const char * key, const char * file)
    {
        const LfspDefault * d = LfspFindDefault(section, key);
        if (!d || !d->min[0])
        {
            return;
        }
        char text[64] = {};
        GetPrivateProfileStringA(section, key, "", text, sizeof(text), file);
        if (LfspOutOfRange(d, text) && g_reported.insert(std::string("range:") + section + "]" + key).second && g_log)
        {
            g_log("INI: [%s] %s = %s liegt ausserhalb %s bis %s, wird begrenzt", section, key, text, d->min, d->max);
        }
    }

    inline UINT Int(const char * section, const char * key, int fallback, const char * file)
    {
        if (section && key && IsConfig(file))
        {
            fallback = LfspDefaultInt(section, key, fallback);
            if (!Has(section, key, file))
            {
                char text[16] = {};
                std::snprintf(text, sizeof(text), "%d", fallback);
                Missing(section, key, text);
            }
            else
            {
                CheckRange(section, key, file);
            }
        }
        return GetPrivateProfileIntA(section, key, fallback, file);
    }

    inline DWORD String(const char * section, const char * key, const char * fallback, char * out, DWORD size,
                        const char * file)
    {
        if (section && key && IsConfig(file))
        {
            fallback = LfspDefaultText(section, key, fallback);
            if (!Has(section, key, file))
            {
                Missing(section, key, fallback);
            }
            else
            {
                CheckRange(section, key, file);
            }
        }
        return GetPrivateProfileStringA(section, key, fallback, out, size, file);
    }

    // Schlüssel, der in eine andere Sektion umgezogen ist: erst [section] key, sonst [oldSection] oldKey (ohne
    // Meldung), sonst der eingebaute Wert (mit Meldung unter dem neuen Namen).
    inline int IntMoved(const char * section, const char * key, const char * oldSection, const char * oldKey,
                        int fallback, const char * file)
    {
        fallback = LfspDefaultInt(section, key, fallback);
        if (Has(section, key, file))
        {
            CheckRange(section, key, file);
            return static_cast<int>(GetPrivateProfileIntA(section, key, fallback, file));
        }
        if (Has(oldSection, oldKey, file))
        {
            return static_cast<int>(GetPrivateProfileIntA(oldSection, oldKey, fallback, file));
        }
        return static_cast<int>(Int(section, key, fallback, file));
    }

    inline void StringMoved(const char * section, const char * key, const char * oldSection, const char * oldKey,
                            const char * fallback, char * out, DWORD size, const char * file)
    {
        fallback = LfspDefaultText(section, key, fallback);
        if (Has(section, key, file))
        {
            GetPrivateProfileStringA(section, key, fallback, out, size, file);
        }
        else if (Has(oldSection, oldKey, file))
        {
            GetPrivateProfileStringA(oldSection, oldKey, fallback, out, size, file);
        }
        else
        {
            String(section, key, fallback, out, size, file);
        }
    }
}

#define IniInt lfsp_ini::Int
#define IniString lfsp_ini::String
