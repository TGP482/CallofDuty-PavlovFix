module;

#include <common.hxx>

export module altf4;

import common;
import controller;

// The engine takes WM_SYSKEYDOWN for its own input and never lets DefWindowProc turn Alt+F4 into a
// close, so the key is dead. A low level keyboard hook sees it whatever the engine does with the
// message queue, and the quit runs through the console command the game uses itself.
// WM_CLOSE, which Steam sends, only queues "quit" and lets DefWindowProc destroy the window, which
// leaves the process running with no window, so it quits right there instead.
struct GameAddresses
{
    uintptr_t nCbufExecuteText;
    uintptr_t nWmClose;
    uint8_t bWmClose[5];
};

static constexpr GameAddresses kBase{ 0x00420AC0, 0x00454301, { 0xB8, 0x34, 0xA1, 0x55, 0x00 } };
static constexpr GameAddresses kUO{ 0x00421FB0, 0x00456F21, { 0xB8, 0x28, 0x50, 0x54, 0x00 } };
static constexpr GameAddresses kBaseMP{ 0x0042A180, 0x0046C391, { 0xB8, 0xBC, 0x19, 0x5A, 0x00 } };
static constexpr GameAddresses kUOMP{ 0x0042BCF0, 0x0046FDA1, { 0xB8, 0x6C, 0x81, 0x59, 0x00 } };

static const auto& g = ForGame(kBase, kUO, kBaseMP, kUOMP);

// The menu's Quit button runs it immediately, which is the path that exits cleanly in both games.
static constexpr int32_t nExecNow = 0;

using fnCbufExecuteText = void(__cdecl*)(int32_t, const char*);

static HHOOK hKeyHook{};
static bool bQuitPending = false;
static SafetyHookMid WmCloseHook{};

static void Quit()
{
    // Unpacked shows the original prologue, or the settings menu's jump once it has hooked it.
    const auto nFirst = *reinterpret_cast<const uint8_t*>(g.nCbufExecuteText);
    if (nFirst == 0x8B || nFirst == 0xE9)
        return reinterpret_cast<fnCbufExecuteText>(g.nCbufExecuteText)(nExecNow, "quit");

    PostMessageW(GetForegroundWindow(), WM_CLOSE, 0, 0);
}

static LRESULT CALLBACK KeyProc(int nCode, WPARAM wParam, LPARAM lParam)
{
    if (nCode == HC_ACTION && (wParam == WM_SYSKEYDOWN || wParam == WM_KEYDOWN))
    {
        const auto* pKey = reinterpret_cast<KBDLLHOOKSTRUCT*>(lParam);

        if (IsForeground())
            SetPadActive(false);

        const bool bAlt = (pKey->flags & LLKHF_ALTDOWN) || (GetAsyncKeyState(VK_MENU) & 0x8000);
        if (pKey->vkCode == VK_F4 && bAlt && IsForeground())
        {
            bQuitPending = true;
            return 1;
        }
    }

    // Quitting inside the callback lets Windows hand the key to the next window, Steam included, so it
    // waits for F4 to come up.
    if (nCode == HC_ACTION && (wParam == WM_SYSKEYUP || wParam == WM_KEYUP) && bQuitPending &&
        reinterpret_cast<KBDLLHOOKSTRUCT*>(lParam)->vkCode == VK_F4)
    {
        bQuitPending = false;
        if (IsForeground())
            PostMessageW(GetForegroundWindow(), WM_CLOSE, 0, 0);
        return 1;
    }

    return CallNextHookEx(hKeyHook, nCode, wParam, lParam);
}

static void HookWmClose()
{
    if (WaitForCode(g.nWmClose, g.bWmClose))
        WmCloseHook = safetyhook::create_mid(g.nWmClose, [](SafetyHookContext&) { Quit(); });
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
            std::thread(HookWmClose).detach();
        };

        PavlovFix::onShutdownEvent() += []()
        {
            if (hKeyHook)
                UnhookWindowsHookEx(hKeyHook);
        };
    }
} AltF4;
