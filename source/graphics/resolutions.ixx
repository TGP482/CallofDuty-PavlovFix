module;

#include <common.hxx>
#include <format>
#include <vector>
#include <cstring>
#include <cstdio>

export module resolutions;

import common;
import logging;

namespace ui
{
    constexpr uintptr_t nItemParseCvarFloatList = 0x16790;
    constexpr uintptr_t nCvarSet                = 0x17F20;
    constexpr uintptr_t nCvarVariableValue      = 0x17F40;
    constexpr uintptr_t nCmdExecuteText         = 0x17FF0;

    constexpr size_t nItemCvar     = 0x118;  // char*
    constexpr size_t nItemTypeData = 0x254;  // multiDef_t*

    // multiDef_t: strings[32], strs[32], values[32], count, strDef. Those arrays are indexed at fixed
    // offsets, so 32 entries is a hard ceiling.
    constexpr size_t nMultiStrings = 0x000;
    constexpr size_t nMultiValues  = 0x100;
    constexpr size_t nMultiCount   = 0x180;
    constexpr size_t nMultiMax     = 32;
}

using fnCvarSet           = void(__cdecl*)(const char*, const char*);
using fnCvarVariableValue = float(__cdecl*)(const char*);

// vid_restart unloads the ui dll and loads it again, so the hooks go back on at the next load. The
// old objects are leaked on purpose: the bytes they would restore belong to an image that is gone,
// and writing them back over the fresh one removes the new hook.
static SafetyHookInline* pItemParseHook{};
static SafetyHookInline* pExecuteTextHook{};

static fnCvarSet Cvar_Set{};
static fnCvarVariableValue Cvar_VariableValue{};

struct VideoMode
{
    int32_t nWidth;
    int32_t nHeight;
    std::string szLabel;
};

static std::vector<VideoMode> Modes;

// The r_mode table the game shipped with, for reading back a config written before the fix.
static constexpr std::pair<int32_t, int32_t> StockModes[] =
{
    { 320, 240 }, { 400, 300 }, { 512, 384 }, { 640, 480 }, { 800, 600 }, { 960, 720 },
    { 1024, 768 }, { 1152, 864 }, { 1280, 1024 }, { 1600, 1200 }, { 2048, 1536 }, { 856, 480 },
};

static void BuildModes()
{
    DEVMODEW mode{};
    mode.dmSize = sizeof(mode);

    for (DWORD i = 0; EnumDisplaySettingsW(nullptr, i, &mode); ++i)
    {
        // Refresh rate and colour depth duplicates collapse into one entry per size.
        if (mode.dmBitsPerPel < 32 || mode.dmPelsWidth < 640)
            continue;

        const auto nWidth = static_cast<int32_t>(mode.dmPelsWidth);
        const auto nHeight = static_cast<int32_t>(mode.dmPelsHeight);

        if (std::none_of(Modes.begin(), Modes.end(), [&](const VideoMode& m) { return m.nWidth == nWidth && m.nHeight == nHeight; }))
            Modes.push_back({ nWidth, nHeight, std::format("{}x{}", nWidth, nHeight) });
    }

    std::sort(Modes.begin(), Modes.end(), [](const VideoMode& a, const VideoMode& b)
    {
        return std::make_pair(a.nWidth * a.nHeight, a.nWidth) < std::make_pair(b.nWidth * b.nHeight, b.nWidth);
    });

    // The widget stops reading at 32, so the smallest sizes go first.
    if (Modes.size() > ui::nMultiMax)
        Modes.erase(Modes.begin(), Modes.end() - ui::nMultiMax);
}

static size_t IndexForSize(int32_t nWidth, int32_t nHeight)
{
    size_t nBest = 0;
    int64_t nBestDiff = INT64_MAX;

    for (size_t i = 0; i < Modes.size(); ++i)
    {
        const auto nDiff = std::llabs(static_cast<int64_t>(Modes[i].nWidth) * Modes[i].nHeight - static_cast<int64_t>(nWidth) * nHeight);
        if (nDiff < nBestDiff)
        {
            nBestDiff = nDiff;
            nBest = i;
        }
    }

    return nBest;
}

// Menu open: the engine would copy r_mode into ui_r_mode, and r_mode is -1 with custom sizes in use.
static void SyncMenuIndex()
{
    const auto nMode = static_cast<int32_t>(Cvar_VariableValue("r_mode"));

    const auto bStock = nMode >= 0 && nMode < static_cast<int32_t>(std::size(StockModes));
    const auto nWidth = bStock ? StockModes[nMode].first : static_cast<int32_t>(Cvar_VariableValue("r_customwidth"));
    const auto nHeight = bStock ? StockModes[nMode].second : static_cast<int32_t>(Cvar_VariableValue("r_customheight"));

    Cvar_Set("ui_r_mode", std::to_string(IndexForSize(nWidth, nHeight)).c_str());
}

// Apply: the list holds our own indices, so r_mode becomes the custom mode instead.
static void ApplySelected()
{
    const auto nIndex = static_cast<size_t>(std::clamp(static_cast<int32_t>(Cvar_VariableValue("ui_r_mode")), 0, static_cast<int32_t>(Modes.size()) - 1));
    const auto& mode = Modes[nIndex];

    Cvar_Set("r_mode", "-1");
    Cvar_Set("r_customwidth", std::to_string(mode.nWidth).c_str());
    Cvar_Set("r_customheight", std::to_string(mode.nHeight).c_str());
    Cvar_Set("r_customaspect", "1");
}

static void __cdecl CmdExecuteText_Hook(int32_t nWhen, const char* szText)
{
    char szCommand[16]{}, szDst[16]{}, szSrc[16]{};

    if (szText && !Modes.empty() && sscanf(szText, "%15s %15s %15s", szCommand, szDst, szSrc) == 3 && strcmp(szCommand, "setfromcvar") == 0)
    {
        if (strcmp(szDst, "r_mode") == 0 && strcmp(szSrc, "ui_r_mode") == 0)
            return ApplySelected();

        if (strcmp(szDst, "ui_r_mode") == 0 && strcmp(szSrc, "r_mode") == 0)
            return SyncMenuIndex();
    }

    pExecuteTextHook->ccall<void>(nWhen, szText);
}

static void FillList(uint8_t* pItem)
{
    const auto szCvar = *reinterpret_cast<const char**>(pItem + ui::nItemCvar);
    if (!szCvar || strcmp(szCvar, "ui_r_mode") != 0)
        return;

    const auto pMulti = *reinterpret_cast<uint8_t**>(pItem + ui::nItemTypeData);
    if (!pMulti || Modes.empty())
        return;

    for (size_t i = 0; i < Modes.size(); ++i)
    {
        // Modes is built once and never touched again, so the labels outlive the menu.
        *reinterpret_cast<const char**>(pMulti + ui::nMultiStrings + i * sizeof(void*)) = Modes[i].szLabel.c_str();
        *reinterpret_cast<float*>(pMulti + ui::nMultiValues + i * sizeof(float)) = static_cast<float>(i);
    }

    *reinterpret_cast<int32_t*>(pMulti + ui::nMultiCount) = static_cast<int32_t>(Modes.size());
}

static int32_t __cdecl ItemParseCvarFloatList_Hook(uint8_t* pItem, int32_t nHandle)
{
    const auto nResult = pItemParseHook->ccall<int32_t>(pItem, nHandle);
    if (nResult)
        FillList(pItem);

    return nResult;
}

static void HookUI()
{
    const auto nBase = reinterpret_cast<uintptr_t>(GetModuleHandleW(L"uix86.dll"));
    if (!nBase)
        return;

    // Fingerprints, so a ui dll that is not the one these offsets came from is left alone.
    if (memcmp(reinterpret_cast<void*>(nBase + ui::nItemParseCvarFloatList), "\x81\xEC\x14\x04\x00\x00", 6) != 0 ||
        memcmp(reinterpret_cast<void*>(nBase + ui::nCmdExecuteText), "\x8B\x44\x24\x08\x8B\x4C\x24\x04\x50\x51\x6A\x10", 12) != 0)
        return LogWarn("Resolutions: uix86.dll is not the expected build, video menu left alone");

    Cvar_Set = reinterpret_cast<fnCvarSet>(nBase + ui::nCvarSet);
    Cvar_VariableValue = reinterpret_cast<fnCvarVariableValue>(nBase + ui::nCvarVariableValue);

    pItemParseHook = new SafetyHookInline(safetyhook::create_inline(reinterpret_cast<void*>(nBase + ui::nItemParseCvarFloatList), ItemParseCvarFloatList_Hook));
    pExecuteTextHook = new SafetyHookInline(safetyhook::create_inline(reinterpret_cast<void*>(nBase + ui::nCmdExecuteText), CmdExecuteText_Hook));
}

// No config.cfg means a fresh install, where the game would otherwise come up at its default mode.
static void DefaultToDesktop()
{
    if (std::filesystem::exists(GetExeModulePath() / "Main" / "config.cfg"))
        return;

    DEVMODEW mode{};
    mode.dmSize = sizeof(mode);
    if (!EnumDisplaySettingsW(nullptr, ENUM_CURRENT_SETTINGS, &mode))
        return;

    AppendCommandLineSwitch(std::format("+set r_mode -1 +set r_customwidth {} +set r_customheight {} +set r_customaspect 1",
        mode.dmPelsWidth, mode.dmPelsHeight));
}

class Resolutions
{
public:
    Resolutions()
    {
        PavlovFix::onInitEvent() += []()
        {
            BuildModes();
            DefaultToDesktop();

            // The engine loads the ui dll long after this, and again on every vid_restart.
            CallbackHandler::RegisterCallback(L"uix86.dll", HookUI);
        };
    }
} Resolutions;
