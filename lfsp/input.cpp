// Keys: polling once per frame, only while the game window is in front and no name is being typed.

#include "lfsp_internal.h"

namespace lfsp
{
    // ---- Keys ----
    bool GameInForeground()
    {
        HWND fg = GetForegroundWindow();
        DWORD pid = 0;
        GetWindowThreadProcessId(fg, &pid);
        return pid == GetCurrentProcessId();
    }

    // Key held and the game window in front (else it also works when typing in other programs)
    bool GameKeyDown(int vk)
    {
        return vk != 0 && GameInForeground() && (GetAsyncKeyState(vk) & 0x8000) != 0;
    }

    bool KeyPressed(int vk, bool & wasDown)
    {
        const bool down = GameKeyDown(vk);
        const bool pressed = down && !wasDown;
        wasDown = down;
        return pressed;
    }

    // Menu: when typing (driver name, save game) F and V should not switch windows or roof. In the menu a press
    // only counts if no other character key came kTypingGapMs before and after it; so the switch happens
    // kTypingGapMs later. In the race at once.
    constexpr DWORD kTypingGapMs = 400;
    DWORD g_charKeyTick[256] = {}; // last press per character key (GetTickCount | 1), 0 = none yet
    bool g_charKeyDown[256] = {};
    DWORD g_windowPending = 0;     // time of the press in the menu, 0 = none
    DWORD g_roofPending = 0;

    bool IsCharKey(int vk)
    {
        // Punctuation keys (VK_OEM_1..VK_OEM_3 = 0xBA..0xC0, VK_OEM_4..VK_OEM_8 = 0xDB..0xDF, VK_OEM_102 = 0xE2)
        // also type characters, since lfsp_keys.h knows their names
        return (vk >= 'A' && vk <= 'Z') || (vk >= '0' && vk <= '9') || vk == VK_SPACE || vk == VK_BACK ||
               (vk >= VK_OEM_1 && vk <= VK_OEM_3) || (vk >= VK_OEM_4 && vk <= VK_OEM_8) || vk == VK_OEM_102;
    }

    void TrackTyping(DWORD now)
    {
        if (!GameInForeground())
        {
            return;
        }
        for (int vk = 0; vk < 256; ++vk)
        {
            if (!IsCharKey(vk))
            {
                continue;
            }
            const bool down = (GetAsyncKeyState(vk) & 0x8000) != 0;
            if (down && !g_charKeyDown[vk])
            {
                g_charKeyTick[vk] = now | 1;
            }
            g_charKeyDown[vk] = down;
        }
    }

    bool TypedNear(int key, DWORD at)
    {
        for (int vk = 0; vk < 256; ++vk)
        {
            if (vk == key || !g_charKeyTick[vk] || !IsCharKey(vk))
            {
                continue;
            }
            const int diff = static_cast<int>(g_charKeyTick[vk] - at);
            if (diff > -static_cast<int>(kTypingGapMs) && diff < static_cast<int>(kTypingGapMs))
            {
                return true;
            }
        }
        return false;
    }

    void PollKeys()
    {
        const DWORD now = GetTickCount();
        const bool fe = InFrontend();
        if (fe)
        {
            TrackTyping(now);
        }
        if (KeyPressed(g_windowKey, g_windowKeyDown))
        {
            if (fe && IsCharKey(g_windowKey))
            {
                g_windowPending = now | 1;
            }
            else
            {
                ++g_windowToggles;
                Log("Window key pressed (%s)", fe ? "menu" : "race");
            }
        }
        if (KeyPressed(g_roofKey, g_roofKeyDown))
        {
            if (fe && IsCharKey(g_roofKey))
            {
                g_roofPending = now | 1;
            }
            else
            {
                ++g_roofToggles;
                Log("Roof key pressed (%s)", fe ? "menu" : "race");
            }
        }
        if (!fe)
        {
            g_windowPending = g_roofPending = 0;
        }
        if (g_windowPending && now - g_windowPending >= kTypingGapMs)
        {
            if (TypedNear(g_windowKey, g_windowPending))
            {
                Log("Window key in the menu while typing, not switched");
            }
            else
            {
                ++g_windowToggles;
                Log("Window key pressed (menu)");
            }
            g_windowPending = 0;
        }
        if (g_roofPending && now - g_roofPending >= kTypingGapMs)
        {
            if (TypedNear(g_roofKey, g_roofPending))
            {
                Log("Roof key in the menu while typing, not switched");
            }
            else
            {
                ++g_roofToggles;
                Log("Roof key pressed (menu)");
            }
            g_roofPending = 0;
        }
        if (KeyPressed(g_reloadKey, g_reloadKeyDown) && !(fe && IsCharKey(g_reloadKey) && TypedNear(g_reloadKey, now)))
        {
            ReloadConfig();
        }
        if (KeyPressed(g_smokeInfoKey, g_smokeInfoKeyDown) && !(fe && IsCharKey(g_smokeInfoKey) && TypedNear(g_smokeInfoKey, now)))
        {
            lfsp_smoke::ToggleInfo();
        }
    }
}
