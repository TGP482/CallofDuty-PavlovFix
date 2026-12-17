module;

#include <common.hxx>

export module mousebuttons;

import common;
import logging;

// Both games have names and binds for MOUSE4 and MOUSE5, but the window procedure ignores the side buttons'
// messages and IN_MouseEvent stops at three. Both are extended to five, as Call of Duty 2 has them.
struct GameAddresses
{
    uintptr_t nButtonFlags;     // the window procedure's test for the middle button
    uintptr_t nMessageCases;    // its case for each message, from WM_MBUTTONDOWN on
    uintptr_t nButtonCount;     // IN_MouseEvent's loop end
};

static constexpr GameAddresses kBase{ 0x004544EA, 0x00454650, 0x0045062F };
static constexpr GameAddresses kUO{ 0x0045710A, 0x00457270, 0x004528EF };
static constexpr GameAddresses kBaseMP{ 0x0046C57A, 0x0046C6E0, 0x00466B5F };
static constexpr GameAddresses kUOMP{ 0x0046FF8A, 0x004700F0, 0x00469C0F };

static const auto& g = ForGame(kBase, kUO, kBaseMP, kUOMP);

static constexpr uint8_t bButtonFlags[] = { 0xF6, 0xC3, 0x10, 0x74, 0x03, 0x83, 0xC8, 0x04, 0x50, 0xE8 };
static constexpr uint8_t bButtonCount[] = { 0x83, 0xFF, 0x03, 0x7C };

// The push of the finished flags.
static constexpr uintptr_t nFlagsPush = 8;

static constexpr uint8_t nButtonCase = 0;

static SafetyHookMid ButtonFlagsHook{};

// MK_XBUTTON1 and MK_XBUTTON2, 0x20 and 0x40, become the engine's bits 3 and 4.
static void ButtonFlags_Hook(SafetyHookContext& ctx)
{
    ctx.eax |= (ctx.ebx & (MK_XBUTTON1 | MK_XBUTTON2)) >> 2;
}

static void InstallHooks()
{
    if (!WaitForCode(g.nButtonFlags, bButtonFlags) || !WaitForCode(g.nButtonCount, bButtonCount))
        return LogWarn("MouseButtons: window procedure not found, no side buttons");

    ButtonFlagsHook = safetyhook::create_mid(g.nButtonFlags + nFlagsPush, ButtonFlags_Hook);
    injector::WriteMemory<uint8_t>(g.nButtonCount + 2, 5, true);

    for (const auto nMessage : { WM_XBUTTONDOWN, WM_XBUTTONUP })
        injector::WriteMemory<uint8_t>(g.nMessageCases + nMessage - WM_MBUTTONDOWN, nButtonCase, true);
}

class MouseButtons
{
public:
    MouseButtons()
    {
        PavlovFix::onInitEvent() += []()
        {
            std::thread(InstallHooks).detach();
        };
    }
} MouseButtons;
