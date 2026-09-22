module;

#include <common.hxx>
#include <cstring>

export module altf4;

import common;
import controller;

// The engine takes WM_SYSKEYDOWN for its own input and never lets DefWindowProc turn Alt+F4 into a
// close, so the key is dead. A low level keyboard hook sees it whatever the engine does with the
// message queue, and the quit runs through the console command the game uses itself.
namespace engine
{
    constexpr uintptr_t nCbufExecuteText = 0x00420AC0;
    constexpr uintptr_t nCbufExecuteTextUO = 0x00421FB0;
    // The menu's Quit button runs it immediately, which is the path that exits cleanly in both games.
    constexpr int32_t nExecNow = 0;
}

using fnCbufExecuteText = void(__cdecl*)(int32_t, const char*);

static HHOOK hKeyHook{};

static bool IsForeground()
{
    DWORD nProcess = 0;
    GetWindowThreadProcessId(GetForegroundWindow(), &nProcess);
    return nProcess == GetCurrentProcessId();
}

static void Quit()
{
    // Not the ui dll's wrapper for this. It only forwards here, it goes with the dll on a vid_restart,
    // and the video menu hooks that wrapper, which leaves a jump where the fingerprint used to be.
    const auto nExecuteText = ForGame(engine::nCbufExecuteText, engine::nCbufExecuteTextUO);

    // The exe arrives packed, so the engine's code only shows up once its own stub has run.
    if (memcmp(reinterpret_cast<void*>(nExecuteText), "\x8B\x44\x24\x04\x83\xE8\x00\x74\x2D", 9) == 0)
        return reinterpret_cast<fnCbufExecuteText>(nExecuteText)(engine::nExecNow, "quit");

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
