module;

#include <common.hxx>
#include <cstring>

export module altf4;

import common;
import controller;

// The engine takes WM_SYSKEYDOWN for its own input and never lets DefWindowProc turn Alt+F4 into a
// close, so the key is dead. A low level keyboard hook sees it whatever the engine does with the
// message queue, and the quit runs through the console command the game uses itself.
namespace ui
{
    constexpr uintptr_t nCmdExecuteText = 0x17FF0;
    constexpr int32_t nExecAppend = 2;
}

using fnCmdExecuteText = void(__cdecl*)(int32_t, const char*);

static HHOOK hKeyHook{};

static bool IsForeground()
{
    DWORD nProcess = 0;
    GetWindowThreadProcessId(GetForegroundWindow(), &nProcess);
    return nProcess == GetCurrentProcessId();
}

static void Quit()
{
    const auto nBase = reinterpret_cast<uintptr_t>(GetModuleHandleW(L"uix86.dll"));

    // Same fingerprint the resolution list checks, so a ui dll these offsets do not match is left alone.
    if (nBase && memcmp(reinterpret_cast<void*>(nBase + ui::nCmdExecuteText), "\x8B\x44\x24\x08\x8B\x4C\x24\x04\x50\x51\x6A\x10", 12) == 0)
        return reinterpret_cast<fnCmdExecuteText>(nBase + ui::nCmdExecuteText)(ui::nExecAppend, "quit\n");

    PostMessageW(GetForegroundWindow(), WM_CLOSE, 0, 0);
}

static LRESULT CALLBACK KeyProc(int nCode, WPARAM wParam, LPARAM lParam)
{
    if (nCode == HC_ACTION && (wParam == WM_SYSKEYDOWN || wParam == WM_KEYDOWN))
    {
        const auto* pKey = reinterpret_cast<KBDLLHOOKSTRUCT*>(lParam);

        if (IsForeground())
            SetPadActive(false);

        if (pKey->vkCode == VK_F4 && ((pKey->flags & LLKHF_ALTDOWN) || (GetAsyncKeyState(VK_MENU) & 0x8000)) && IsForeground())
        {
            Quit();
            return 1;
        }
    }

    return CallNextHookEx(hKeyHook, nCode, wParam, lParam);
}

class AltF4
{
public:
    AltF4()
    {
        PavlovFix::onInitEvent() += []()
        {
            // Callback runs on this thread, which is the one that pumps the window's messages.
            hKeyHook = SetWindowsHookExW(WH_KEYBOARD_LL, KeyProc, GetModuleHandleW(nullptr), 0);
        };

        PavlovFix::onShutdownEvent() += []()
        {
            if (hKeyHook)
                UnhookWindowsHookEx(hKeyHook);
        };
    }
} AltF4;
