module;

#include <common.hxx>

export module window;

import common;
import logging;

// Fullscreen, the engine registers Alt+Tab as a hotkey of its own and makes its window topmost, so
// Windows never switches away and nothing can come in front. Its WIN_DisableAltTab is made a no op
// and the topmost flag is dropped. The first window predates the asi; dpiscaling's vid_restart
// rebuilds it through here, and its WM_DESTROY unregisters the hotkey it took.
// The packer routes imports through its own stubs, which skip an inline hook on CreateWindowExA, so
// the window is changed at the engine's call instead: EAX exstyle, EDX style, ESI x, EDI y, EBX w, EBP h.
struct GameAddresses
{
    uintptr_t nDisableAltTab;
    uint8_t bDisableAltTab[6];
    uintptr_t nCreateWindow;
    uintptr_t nSysCommand;
};

static constexpr GameAddresses kBase{ 0x00453F20, { 0x51, 0xA1, 0xB4, 0x82, 0x8D, 0x00 }, 0x004FD9A1, 0x004543F5 };
static constexpr GameAddresses kUO{ 0x00456B20, { 0x51, 0xA1, 0xA8, 0x69, 0x8F, 0x00 }, 0x0050304D, 0x00457015 };
static constexpr GameAddresses kBaseMP{ 0x0046BFB0, { 0x51, 0xA1, 0x54, 0xE7, 0x93, 0x00 }, 0x004EEC91, 0x0046C485 };
static constexpr GameAddresses kUOMP{ 0x0046F9A0, { 0x51, 0xA1, 0xA8, 0x5F, 0x9D, 0x00 }, 0x004F4670, 0x0046FE95 };

static const auto& g = ForGame(kBase, kUO, kBaseMP, kUOMP);

static constexpr uint8_t bCreateWindow[] = { 0x6A, 0x00, 0x51, 0x6A, 0x00, 0x6A, 0x00, 0x55, 0x53, 0x57, 0x56, 0x52 };

// The window procedure's WM_SYSCOMMAND: cmp ebx, SC_SCREENSAVE, the one command it swallows.
static constexpr uint8_t bSysCommand[] = { 0x81, 0xFB, 0x40, 0xF1, 0x00, 0x00, 0x0F, 0x85 };

static SafetyHookMid CreateWindowHook{};
static SafetyHookMid SysCommandHook{};

static void CreateWindow_Hook(SafetyHookContext& ctx)
{
    ctx.eax &= ~WS_EX_TOPMOST;

    LogInfo("Window: {}x{} at {},{} style {:08X} exstyle {:08X}", (int32_t)ctx.ebx, (int32_t)ctx.ebp,
        (int32_t)ctx.esi, (int32_t)ctx.edi, ctx.edx, ctx.eax);
}

// F10 and Alt open the window menu, which stalls the game until it closes. Swallowed as the screensaver is.
static void SysCommand_Hook(SafetyHookContext& ctx)
{
    // Windows uses the low four bits itself.
    if ((ctx.ebx & 0xFFF0) == SC_KEYMENU)
        ctx.ebx = SC_SCREENSAVE;
}

static void HookEngine()
{
    if (WaitForCode(g.nDisableAltTab, g.bDisableAltTab))
        injector::WriteMemory<uint8_t>(g.nDisableAltTab, 0xC3, true);

    if (WaitForCode(g.nCreateWindow, bCreateWindow))
        CreateWindowHook = safetyhook::create_mid(g.nCreateWindow, CreateWindow_Hook);

    if (WaitForCode(g.nSysCommand, bSysCommand))
        SysCommandHook = safetyhook::create_mid(g.nSysCommand, SysCommand_Hook);

    const bool bAltTabOff = *reinterpret_cast<uint8_t*>(g.nDisableAltTab) == 0xC3;
    LogInfo("Window: alt tab {} create hook {} menu key hook {}", bAltTabOff, CreateWindowHook.enabled(),
        SysCommandHook.enabled());
}

class Window
{
public:
    Window()
    {
        PavlovFix::onInitEvent() += []()
        {
            std::thread(HookEngine).detach();
        };
    }
} Window;
