// lfsp_ini.h – reading lfsp.ini in lfsp.asi (lfsp.cpp, weather.cpp, coverage.cpp). The built-in value comes from
// the table lfsp_defaults.h (the value at the read site only applies to keys that are missing there). Start report:
// every missing key goes to the log once with the built-in value, and so does every number outside the range of
// the table; it is limited to the range here. Other files (.tpg) pass unchanged. dx11z reads
// its keys itself (Driver::ReadLfspConfig).
#pragma once

#include <windows.h>

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <set>
#include <string>

#include "lfsp_defaults.h"

namespace lfsp_ini
{
    using LogFn = void (*)(const char *, ...);

    inline LogFn g_log = nullptr;
    inline std::string g_path;           // path of lfsp.ini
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

    // Is the key in the file (also empty)?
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
            g_log("INI: [%s] %s missing, built-in value '%s'", section, key, fallback ? fallback : "");
        }
    }

    // If the key is in the file: check the number against the range of the table (report once). Returns the
    // table entry if the value lies outside (Int and String then limit it), else nullptr.
    inline const LfspDefault * CheckRange(const char * section, const char * key, const char * file)
    {
        const LfspDefault * d = LfspFindDefault(section, key);
        if (!d || !d->min[0])
        {
            return nullptr;
        }
        char text[64] = {};
        GetPrivateProfileStringA(section, key, "", text, sizeof(text), file);
        if (!LfspOutOfRange(d, text))
        {
            return nullptr;
        }
        if (g_reported.insert(std::string("range:") + section + "]" + key).second && g_log)
        {
            g_log("INI: [%s] %s = %s is outside %s to %s, is limited", section, key, text, d->min, d->max);
        }
        return d;
    }

    // Limit the number to the range of the table entry
    inline double Clamp(const LfspDefault * d, double v)
    {
        const double lo = std::atof(d->min);
        const double hi = std::atof(d->max);
        return v < lo ? lo : (v > hi ? hi : v);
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
            else if (const LfspDefault * d = CheckRange(section, key, file))
            {
                const int v = static_cast<int>(GetPrivateProfileIntA(section, key, fallback, file));
                return static_cast<UINT>(static_cast<int>(Clamp(d, v)));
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
            else if (const LfspDefault * d = CheckRange(section, key, file))
            {
                GetPrivateProfileStringA(section, key, fallback, out, size, file);
                const int n = std::snprintf(out, size, "%g", Clamp(d, std::strtod(out, nullptr)));
                return n > 0 ? static_cast<DWORD>(n) : 0;
            }
        }
        return GetPrivateProfileStringA(section, key, fallback, out, size, file);
    }

    // Key that moved to another section: first [section] key, else [oldSection] oldKey (without
    // a message), else the built-in value (with a message under the new name).
    inline int IntMoved(const char * section, const char * key, const char * oldSection, const char * oldKey,
                        int fallback, const char * file)
    {
        fallback = LfspDefaultInt(section, key, fallback);
        if (Has(section, key, file))
        {
            const int v = static_cast<int>(GetPrivateProfileIntA(section, key, fallback, file));
            const LfspDefault * d = CheckRange(section, key, file);
            return d ? static_cast<int>(Clamp(d, v)) : v;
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

    // A number setting: String, then the number. The second form also limits it to low..high.
    inline float Float(const char * section, const char * key, const char * fallback, const char * file)
    {
        char text[32] = {};
        String(section, key, fallback, text, sizeof(text), file);
        return static_cast<float>(std::atof(text));
    }

    inline float Float(const char * section, const char * key, const char * fallback, float low, float high,
                       const char * file)
    {
        return std::clamp(Float(section, key, fallback, file), low, high);
    }
}

#define IniInt lfsp_ini::Int
#define IniString lfsp_ini::String
#define IniFloat lfsp_ini::Float
