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
};

static constexpr GameAddresses kBase{ 0x00453F20, { 0x51, 0xA1, 0xB4, 0x82, 0x8D, 0x00 }, 0x004FD9A1 };
static constexpr GameAddresses kUO{ 0x00456B20, { 0x51, 0xA1, 0xA8, 0x69, 0x8F, 0x00 }, 0x0050304D };
static constexpr GameAddresses kBaseMP{ 0x0046BFB0, { 0x51, 0xA1, 0x54, 0xE7, 0x93, 0x00 }, 0x004EEC91 };
static constexpr GameAddresses kUOMP{ 0x0046F9A0, { 0x51, 0xA1, 0xA8, 0x5F, 0x9D, 0x00 }, 0x004F4670 };

static const auto& g = ForGame(kBase, kUO, kBaseMP, kUOMP);

static constexpr uint8_t bCreateWindow[] = { 0x6A, 0x00, 0x51, 0x6A, 0x00, 0x6A, 0x00, 0x55, 0x53, 0x57, 0x56, 0x52 };

static SafetyHookMid CreateWindowHook{};

static void CreateWindow_Hook(SafetyHookContext& ctx)
{
    ctx.eax &= ~WS_EX_TOPMOST;

    LogInfo("Window: {}x{} at {},{} style {:08X} exstyle {:08X}", (int32_t)ctx.ebx, (int32_t)ctx.ebp,
        (int32_t)ctx.esi, (int32_t)ctx.edi, ctx.edx, ctx.eax);
}

static void HookEngine()
{
    if (WaitForCode(g.nDisableAltTab, g.bDisableAltTab))
        injector::WriteMemory<uint8_t>(g.nDisableAltTab, 0xC3, true);

    if (WaitForCode(g.nCreateWindow, bCreateWindow))
        CreateWindowHook = safetyhook::create_mid(g.nCreateWindow, CreateWindow_Hook);

    const bool bAltTabOff = *reinterpret_cast<uint8_t*>(g.nDisableAltTab) == 0xC3;
    LogInfo("Window: alt tab {} create hook {}", bAltTabOff, CreateWindowHook.enabled());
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
