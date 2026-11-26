// lfsp_keys.h – Tastennamen der lfsp.ini, gemeinsam für lfsp.asi und dx11z (DistanceKey), damit überall dieselben
// Schreibweisen gelten: ein Buchstabe oder eine Ziffer (F, 7), eines der Zeichen , . - + (Tasten VK_OEM_COMMA,
// _PERIOD, _MINUS, _PLUS), F1..F24, ein Name (INSERT, DELETE, HOME, END, PAGEUP, PAGEDOWN, PAUSE, SCROLL, TAB, SPACE,
// ENTER, ESC, BACKSPACE, UP, DOWN, LEFT, RIGHT, NUMPAD0..9, auch deutsch EINFG, ENTF, POS1, ENDE, BILDAUF, BILDAB,
// ROLLEN, LEERTASTE, EINGABE, RUECKTASTE) oder ein virtueller Tastencode in Hex (0x46). Leer = keine Taste (0).
#pragma once

#include <windows.h>

#include <cctype>
#include <cstdlib>
#include <cstring>

inline int LfspParseKey(const char * text)
{
    char s[32] = {};
    std::size_t n = 0;
    for (const char * p = text ? text : ""; *p && n + 1 < sizeof(s); ++p)
    {
        if (!std::isspace(static_cast<unsigned char>(*p)))
        {
            s[n++] = static_cast<char>(std::toupper(static_cast<unsigned char>(*p)));
        }
    }
    if (n == 0)
    {
        return 0;
    }
    if (n == 1 && std::isalnum(static_cast<unsigned char>(s[0])))
    {
        return s[0];
    }
    if (n == 1)
    {
        switch (s[0])
        {
        case ',': return VK_OEM_COMMA;
        case '.': return VK_OEM_PERIOD;
        case '-': return VK_OEM_MINUS;
        case '+': return VK_OEM_PLUS;
        default: return 0;
        }
    }
    if (n > 2 && s[0] == '0' && s[1] == 'X')
    {
        const long vk = std::strtol(s + 2, nullptr, 16);
        return vk > 0 && vk < 256 ? static_cast<int>(vk) : 0;
    }
    if (s[0] == 'F' && std::isdigit(static_cast<unsigned char>(s[1])))
    {
        const int f = std::atoi(s + 1);
        return f >= 1 && f <= 24 ? VK_F1 + f - 1 : 0;
    }
    if ((std::strncmp(s, "NUMPAD", 6) == 0 && n == 7) || (std::strncmp(s, "NUM", 3) == 0 && n == 4))
    {
        const char d = s[n - 1];
        return d >= '0' && d <= '9' ? VK_NUMPAD0 + (d - '0') : 0;
    }
    struct Name
    {
        const char * name;
        int vk;
    };
    static const Name kNames[] = {
        { "INSERT", VK_INSERT }, { "INS", VK_INSERT }, { "EINFG", VK_INSERT },
        { "DELETE", VK_DELETE }, { "DEL", VK_DELETE }, { "ENTF", VK_DELETE },
        { "HOME", VK_HOME }, { "POS1", VK_HOME },
        { "END", VK_END }, { "ENDE", VK_END },
        { "PAGEUP", VK_PRIOR }, { "PGUP", VK_PRIOR }, { "BILDAUF", VK_PRIOR },
        { "PAGEDOWN", VK_NEXT }, { "PGDN", VK_NEXT }, { "BILDAB", VK_NEXT },
        { "PAUSE", VK_PAUSE }, { "SCROLL", VK_SCROLL }, { "ROLLEN", VK_SCROLL },
        { "TAB", VK_TAB }, { "SPACE", VK_SPACE }, { "LEERTASTE", VK_SPACE },
        { "ENTER", VK_RETURN }, { "RETURN", VK_RETURN }, { "EINGABE", VK_RETURN },
        { "ESC", VK_ESCAPE }, { "ESCAPE", VK_ESCAPE },
        { "BACKSPACE", VK_BACK }, { "RUECKTASTE", VK_BACK },
        { "UP", VK_UP }, { "DOWN", VK_DOWN }, { "LEFT", VK_LEFT }, { "RIGHT", VK_RIGHT },
    };
    for (const Name & k : kNames)
    {
        if (std::strcmp(s, k.name) == 0)
        {
            return k.vk;
        }
    }
    return 0;
}
