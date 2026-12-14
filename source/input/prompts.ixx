module;

#include <common.hxx>
#include <optional>
#include <string>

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

static void HookCgame()
{
    const auto nCgame = reinterpret_cast<uintptr_t>(GetModuleHandleW(CgameDll()));
    if (!nCgame)
        return;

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
