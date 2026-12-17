module;

#include <common.hxx>
#include <charconv>
#include <format>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

export module prompts;

import common;
import logging;
import controller;

// Every hint that names a key (use, pickups, doors, the MG42, script hint strings, stance hints) asks
// one cgame lookup for the names bound to a command, and so do the scripts through getKeyBinding. While
// the pad is in use it answers with the button instead, so "Press [F] to pick up" reads "Press [X] to
// pick up".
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

    // The scripts' way into that lookup: the command, then pointers to the two names, all on the stack.
    constexpr uintptr_t nScriptKeys = 0x0001B260;
    constexpr uintptr_t nScriptKeysUO = 0x00022770;
    constexpr uintptr_t nScriptKeysCheck = 0x1E;
    constexpr uint8_t bScriptKeys[] = { 0x8B, 0x54, 0x24, 0x04, 0x8B, 0x4C, 0x24, 0x0C, 0x8B, 0x44, 0x24, 0x08, 0x52 };

    // The localized string lookup, just after the engine answers: the reference in ESI, the text in EAX.
    constexpr uintptr_t nStringFound = 0x0001AA0F;
    constexpr uintptr_t nStringFoundUO = 0x00021EFF;
    constexpr uint8_t bStringFound[] = { 0x83, 0xC4, 0x08, 0x85, 0xC0, 0x0F, 0x85 };
}

struct GameAddresses
{
    uintptr_t nGetString;       // string table lookup, the reference in EDX, the text in EAX
    uintptr_t nLocalizeMessage;
    uintptr_t nDrawRow;         // one row of on screen messages, the cells in EBX and their count in EDI
};

static constexpr GameAddresses kBase{ 0x004A1300, 0x0049F270, 0x00409130 };
static constexpr GameAddresses kUO{ 0x004A5F60, 0x004A3E50, 0x00409B70 };

static const auto& g = ForGame(kBase, kUO, kBase, kUO);

namespace engine
{
    constexpr uintptr_t nGetStringCheck = 0x15;
    constexpr uint8_t bGetString[] = { 0x83, 0xEC, 0x20, 0x53, 0x56, 0x33, 0xDB, 0x8B, 0xC2, 0x57 };
    constexpr uint8_t bLocalizeMessage[] = { 0x81, 0xEC, 0x20, 0x08, 0x00, 0x00, 0xA1 };
    constexpr uint8_t bDrawRow[] = { 0x83, 0xEC, 0x14, 0x8B, 0x44, 0x24, 0x20, 0x89, 0x44, 0x24, 0x10 };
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
static bool bScriptAsks = false;

static bool IsMove(std::string_view command)
{
    static constexpr std::array<std::string_view, 4> aMoves{ "+forward", "+back", "+moveleft", "+moveright" };
    return std::ranges::find(aMoves, command) != aMoves.end();
}

static void KeyNames_Hook(SafetyHookContext& ctx)
{
    const auto* szCommand = *reinterpret_cast<const char**>(ctx.esp + 4);
    if (!IsPadActive() || !szCommand)
        return;

    const std::string_view command(szCommand);
    const auto bMove = IsMove(command);
    const auto binding = PadBindingFor(command);
    if (!bMove && !binding)
        return;

    if (bMove)
        label = IsSouthpaw() ? "RIGHT STICK" : "LEFT STICK";
    else
        label = aLabels[binding->nButton];

    const auto bHold = binding && binding->bHold;
    if (bHold && !bScriptAsks)
        label.insert(0, "HOLD ");

    // The scripts have their own "Hold down" lines for + commands, and use them if the toggle is unbound.
    const auto bToggle = bHold && !command.starts_with('+');
    *reinterpret_cast<const char**>(ctx.eax) = label.c_str();
    *reinterpret_cast<const char**>(ctx.ecx) = "";
    ctx.eax = bScriptAsks && bToggle ? 0 : 1;
    ctx.eip = nReturn;
}

static const char* GetString(const char* szReference)
{
    const auto nFunction = g.nGetString;
    const char* szText = nullptr;
    __asm
    {
        push 0
        mov edx, szReference
        call nFunction
        add esp, 4
        mov szText, eax
    }
    return szText;
}

// A script keeps the answer, so it gets a reference that names the command instead of the key, and the key is
// looked up when the text is shown. Hex, as a reference takes letters, digits and underscores only.
static constexpr std::string_view svReference = "BOUND_KEY_";

static std::string MakeReference(std::string_view command)
{
    std::string reference(svReference);
    for (const uint8_t nCharacter : command)
        reference += std::format("{:02X}", nCharacter);
    return reference;
}

static std::string CommandOf(std::string_view reference)
{
    std::string command;
    for (size_t i = svReference.size(); i + 2 <= reference.size(); i += 2)
    {
        uint8_t nCharacter = 0;
        std::from_chars(reference.data() + i, reference.data() + i + 2, nCharacter, 16);
        command += static_cast<char>(nCharacter);
    }
    return command;
}

// Leaked like the hook above.
static SafetyHookInline* pScriptKeysHook = nullptr;

static int32_t AskKeys(const char* szCommand, const char** pFirst, const char** pSecond)
{
    bScriptAsks = true;
    const auto nCount = pScriptKeysHook->ccall<int32_t>(szCommand, pFirst, pSecond);
    bScriptAsks = false;
    return nCount;
}

static int32_t __cdecl ScriptKeys_Hook(const char* szCommand, const char** pFirst, const char** pSecond)
{
    static std::string reference;

    const auto nCount = AskKeys(szCommand, pFirst, pSecond);
    if (strcmp(*pFirst, "KEY_UNBOUND") != 0)
    {
        reference = MakeReference(szCommand);
        *pFirst = reference.c_str();
    }
    return nCount;
}

// The button or the key a command is on right now.
static std::string KeyText(const std::string& command)
{
    const char* szFirst = "";
    const char* szSecond = "";
    if (pScriptKeysHook)
        AskKeys(command.c_str(), &szFirst, &szSecond);

    // One character is the key itself, longer names have a string in each language.
    const auto* szText = szFirst[0] && szFirst[1] ? GetString(szFirst) : nullptr;
    return szText ? szText : szFirst;
}

// On screen messages are stored as text once and drawn from that. A mark, one of the characters 1 to 8, holds
// the key's place in the stored text, and each draw puts the key in.
static constexpr size_t nMarks = 8;
static std::array<std::string, nMarks> markCommands;
static bool bLocalizingMessage = false;

static char MarkFor(const std::string& command)
{
    static size_t nNext = 0;

    auto mark = std::ranges::find(markCommands, command);
    if (mark == markCommands.end())
    {
        mark = markCommands.begin() + nNext;
        *mark = command;
        nNext = (nNext + 1) % nMarks;
    }
    return static_cast<char>(mark - markCommands.begin() + 1);
}

static bool IsMark(uint16_t nCell)
{
    const size_t nCharacter = nCell & 0xFF;
    return nCharacter >= 1 && nCharacter <= nMarks && !markCommands[nCharacter - 1].empty();
}

// A cell is the character with its color in the high byte.
static const std::vector<uint16_t>& FillMarks(std::span<const uint16_t> cells)
{
    static std::vector<uint16_t> row;
    row.clear();
    for (const auto nCell : cells)
    {
        if (!IsMark(nCell))
        {
            row.push_back(nCell);
            continue;
        }

        for (const uint8_t nCharacter : KeyText(markCommands[(nCell & 0xFF) - 1]))
            row.push_back(static_cast<uint16_t>((nCell & 0xFF00) | nCharacter));
    }

    while (row.size() > cells.size() && (row.back() & 0xFF) == ' ')
        row.pop_back();
    return row;
}

// Null when the reference is not one of ours.
static const char* ScriptKeyText(std::string_view reference)
{
    static std::string text;
    if (!reference.starts_with(svReference))
        return nullptr;

    const auto command = CommandOf(reference);
    text = bLocalizingMessage ? std::string(1, MarkFor(command)) : KeyText(command);
    return text.c_str();
}

static __declspec(naked) void ReturnToCaller()
{
    __asm ret
}

static void GetString_Hook(SafetyHookContext& ctx)
{
    const auto* szReference = reinterpret_cast<const char*>(ctx.edx);
    const auto* szKey = szReference ? ScriptKeyText(szReference) : nullptr;
    if (!szKey)
        return;

    ctx.eax = reinterpret_cast<uintptr_t>(szKey);
    ctx.eip = reinterpret_cast<uintptr_t>(&ReturnToCaller);
}

static SafetyHookInline LocalizeMessageHook{};

static const char* __cdecl LocalizeMessage_Hook(const char* szText, const char* szContext, int32_t nErrorLevel)
{
    // "game message" or "bold game message", what iprintln and iprintlnbold print.
    bLocalizingMessage = szContext && strstr(szContext, "game message");
    const auto* szLocalized = LocalizeMessageHook.ccall<const char*>(szText, szContext, nErrorLevel);
    bLocalizingMessage = false;
    return szLocalized;
}

static void DrawRow_Hook(SafetyHookContext& ctx)
{
    const std::span cells(reinterpret_cast<const uint16_t*>(ctx.ebx), ctx.edi);
    if (std::ranges::none_of(cells, IsMark))
        return;

    const auto& row = FillMarks(cells);
    ctx.ebx = reinterpret_cast<uintptr_t>(row.data());
    ctx.edi = row.size();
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

static bool bMessagesHooked = false;

// Single player only. Without the exe's side nothing could turn a reference back into a key.
static void HookScriptKeys(uintptr_t nCgame)
{
    const auto nScriptKeys = nCgame + (IsUnitedOffensive() ? cgame::nScriptKeysUO : cgame::nScriptKeys);
    if (!bMessagesHooked || !Matches(nScriptKeys + cgame::nScriptKeysCheck, cgame::bScriptKeys, sizeof(cgame::bScriptKeys)))
        return;

    const auto pScriptKeys = reinterpret_cast<void*>(nScriptKeys);
    pScriptKeysHook = new SafetyHookInline(safetyhook::create_inline(pScriptKeys, ScriptKeys_Hook));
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
    HookScriptKeys(nCgame);
}

static SafetyHookMid GetStringHook{};
static SafetyHookMid DrawRowHook{};

static void HookMessages()
{
    if (!WaitForCode(g.nGetString + engine::nGetStringCheck, engine::bGetString) ||
        !Matches(g.nLocalizeMessage, engine::bLocalizeMessage, sizeof(engine::bLocalizeMessage)) ||
        !Matches(g.nDrawRow, engine::bDrawRow, sizeof(engine::bDrawRow)))
        return LogWarn("Prompts: message drawing not found, script hints keep their keys");

    GetStringHook = safetyhook::create_mid(g.nGetString, GetString_Hook);
    LocalizeMessageHook = safetyhook::create_inline(reinterpret_cast<void*>(g.nLocalizeMessage), LocalizeMessage_Hook);
    DrawRowHook = safetyhook::create_mid(g.nDrawRow, DrawRow_Hook);
    bMessagesHooked = true;
}

class Prompts
{
public:
    Prompts()
    {
        PavlovFix::onInitEvent() += []()
        {
            CallbackHandler::RegisterCallback(CgameDll(), HookCgame);
            if (!IsMultiplayer())
                std::thread(HookMessages).detach();
        };
    }
} Prompts;
