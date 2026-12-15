module;

#include <common.hxx>
#include <optional>
#include <string>
#include <string_view>

export module prompts;

import common;
import logging;
import controller;

// Every hint that names a key (use, pickups, doors, the MG42, script hint strings, stance hints) asks
// one cgame lookup for the names bound to a command. While the pad is in use it answers with the
// button instead, so "Press [F] to pick up" reads "Press [X] to pick up".
namespace cgame
{
    // The command on the stack, pointers to the first and second name out through EAX and ECX,
    // the count of names returned. Same bytes in all four builds.
    constexpr uintptr_t nKeyNames = 0x00039810;
    constexpr uintptr_t nKeyNamesUO = 0x000427D0;
    constexpr uintptr_t nKeyNamesMP = 0x000487A0;
    constexpr uintptr_t nKeyNamesUOMP = 0x00056A60;
    constexpr uint8_t bKeyNames[] = { 0x55, 0x8B, 0x6C, 0x24, 0x08, 0x56, 0xC6, 0x05 };
    // Its RET, fine to reach before anything is pushed.
    constexpr uintptr_t nReturnOffset = 0x75;
    constexpr uint8_t bReturn = 0xC3;

    // The localized string lookup, just after the engine answers: the reference in ESI, the text in EAX.
    constexpr uintptr_t nStringFound = 0x0001AA0F;
    constexpr uintptr_t nStringFoundUO = 0x00021EFF;
    constexpr uint8_t bStringFound[] = { 0x83, 0xC4, 0x08, 0x85, 0xC0, 0x0F, 0x85 };
}

static constexpr const char* aLabels[BTN_COUNT] =
{
    "A", "B", "X", "Y",
    "LB", "RB", "LT", "RT",
    "BACK", "START", "LS", "RS",
    "DPAD UP", "DPAD DOWN", "DPAD LEFT", "DPAD RIGHT",
};

// cgame reloads at a new base every map, a destroyed hook would write into freed memory.
static SafetyHookMid* pKeyNamesHook = nullptr;
static uintptr_t nReturn = 0;
static std::string label;

static void KeyNames_Hook(SafetyHookContext& ctx)
{
    if (!IsPadActive())
        return;

    const auto* szCommand = *reinterpret_cast<const char**>(ctx.esp + 4);
    const auto binding = szCommand ? PadBindingFor(szCommand) : std::nullopt;
    if (!binding)
        return;

    label = binding->bHold ? std::string("HOLD ") + aLabels[binding->nButton] : aLabels[binding->nButton];
    *reinterpret_cast<const char**>(ctx.eax) = label.c_str();
    *reinterpret_cast<const char**>(ctx.ecx) = "";
    ctx.eax = 1;
    ctx.eip = nReturn;
}

// "Hold USE [F] to pick up" reads "Hold [X] to pick up", as on the Xbox 360. Ammo comes from a held
// press too. English only.
static void StringFound_Hook(SafetyHookContext& ctx)
{
    static constexpr std::string_view svUse = "USE [";
    static std::string text;

    const auto* szText = reinterpret_cast<const char*>(ctx.eax);
    if (!szText || !IsPadActive())
        return;

    const auto nUse = std::string_view(szText).find(svUse);
    if (nUse == std::string_view::npos)
        return;

    text = szText;
    text.erase(nUse, svUse.size() - 1);
    const auto bAmmo = !_stricmp(reinterpret_cast<const char*>(ctx.esi), "CGAME_PICKUPAMMO");
    if (bAmmo && text.starts_with("Press"))
        text.replace(0, 5, "Hold");

    ctx.eax = reinterpret_cast<uintptr_t>(text.c_str());
}

static void HookStrings(uintptr_t nCgame)
{
    const auto nStringFound = nCgame + ForGame(cgame::nStringFound, cgame::nStringFoundUO, uintptr_t{}, uintptr_t{});
    if (IsMultiplayer() || !Matches(nStringFound, cgame::bStringFound, sizeof(cgame::bStringFound)))
        return;

    new SafetyHookMid(safetyhook::create_mid(reinterpret_cast<void*>(nStringFound), StringFound_Hook));
}

static void HookCgame()
{
    const auto nCgame = reinterpret_cast<uintptr_t>(GetModuleHandleW(CgameDll()));
    if (!nCgame)
        return;

    HookStrings(nCgame);

    const auto nOffset = ForGame(cgame::nKeyNames, cgame::nKeyNamesUO, cgame::nKeyNamesMP, cgame::nKeyNamesUOMP);
    const auto nKeyNames = nCgame + nOffset;
    nReturn = nKeyNames + cgame::nReturnOffset;
    if (!Matches(nKeyNames, cgame::bKeyNames, sizeof(cgame::bKeyNames)) || !Matches(nReturn, &cgame::bReturn, 1))
        return LogWarn("Prompts: cgame key name lookup not found");

    const auto pKeyNames = reinterpret_cast<void*>(nKeyNames);
    pKeyNamesHook = new SafetyHookMid(safetyhook::create_mid(pKeyNames, KeyNames_Hook));
}

class Prompts
{
public:
    Prompts()
    {
        PavlovFix::onInitEvent() += []()
        {
            CallbackHandler::RegisterCallback(CgameDll(), HookCgame);
        };
    }
} Prompts;
