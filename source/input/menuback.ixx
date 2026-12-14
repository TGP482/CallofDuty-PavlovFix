module;

#include <common.hxx>
#include <bitset>

export module menuback;

import common;

// Right click and Backspace back out of menus as Escape does. Typing in a field and capturing a bind
// keep both keys as they are. Single player only.
namespace ui
{
    struct GameAddresses
    {
        uintptr_t nKeyEvent;          // UI_KeyEvent, the key in ebx and down in edi
        uintptr_t nWaitingForKey;
        uintptr_t nEditingField;
    };

    static constexpr GameAddresses kBase{ 0x0000C5F0, 0x001BD358, 0x001BD35C };
    static constexpr GameAddresses kUO{ 0x0000C970, 0x001BE42C, 0x001BE430 };
    static constexpr GameAddresses kNone{};

    static const auto& g = ForGame(kBase, kUO, kNone, kNone);
}

static constexpr uintptr_t nKeyEscape = 27;
static constexpr uintptr_t nKeyBackspace = 127;
static constexpr uintptr_t nKeyMouse2 = 201;

static uintptr_t nUiBase = 0;

// A key that went down as Escape comes up as Escape.
static std::bitset<256> aSentAsEscape{};

static bool IsMenuTakingBack()
{
    const auto bWaitingForKey = *reinterpret_cast<int32_t*>(nUiBase + ui::g.nWaitingForKey) != 0;
    const auto bEditingField = *reinterpret_cast<int32_t*>(nUiBase + ui::g.nEditingField) != 0;
    return !bWaitingForKey && !bEditingField;
}

// vmMain saves ebx around the call, so the key can be swapped in place.
static void KeyEvent_Hook(SafetyHookContext& ctx)
{
    const auto nKey = ctx.ebx;
    if (nKey != nKeyBackspace && nKey != nKeyMouse2)
        return;

    const auto bDown = ctx.edi != 0;
    if (bDown)
        aSentAsEscape[nKey] = IsMenuTakingBack();

    if (aSentAsEscape[nKey])
        ctx.ebx = nKeyEscape;

    if (!bDown)
        aSentAsEscape[nKey] = false;
}

// The ui dll is reloaded on every vid_restart at a new base, so the old hook is left behind.
static void HookUi()
{
    nUiBase = reinterpret_cast<uintptr_t>(GetModuleHandleW(UiDll()));
    if (!nUiBase)
        return;

    aSentAsEscape.reset();
    const auto pKeyEvent = reinterpret_cast<void*>(nUiBase + ui::g.nKeyEvent);
    new SafetyHookMid(safetyhook::create_mid(pKeyEvent, KeyEvent_Hook));
}

class MenuBack
{
public:
    MenuBack()
    {
        PavlovFix::onInitEvent() += []()
        {
            if (ui::g.nKeyEvent)
                CallbackHandler::RegisterCallback(UiDll(), HookUi);
        };
    }
} MenuBack;
