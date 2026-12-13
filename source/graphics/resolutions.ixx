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
    struct Addresses
    {
        uintptr_t nItemParseCvarFloatList;
        uintptr_t nCvarSet;
        uintptr_t nCvarVariableValue;
        uintptr_t nCmdExecuteText;

        size_t nItemCvar;      // char*
        size_t nItemTypeData;  // multiDef_t*
    };

    constexpr Addresses kBase{ 0x16790, 0x17F20, 0x17F40, 0x17FF0, 0x118, 0x254 };
    constexpr Addresses kUO  { 0x16DE0, 0x18600, 0x18620, 0x186D0, 0x11C, 0x258 };
    constexpr Addresses kBaseMP{ 0x18B20, 0x19CA0, 0x19CC0, 0x19D70, 0x118, 0x254 };
    constexpr Addresses kUOMP{ 0x1BAF0, 0x1D2C0, 0x1D2E0, 0x1D390, 0x118, 0x254 };

    // multiDef_t: strings[32], strs[32], values[32], count, strDef. Those arrays are indexed at fixed
    // offsets, so 32 entries is a hard ceiling. Unchanged in United Offensive.
    constexpr size_t nMultiStrings = 0x000;
    constexpr size_t nMultiValues  = 0x100;
    constexpr size_t nMultiCount   = 0x180;
    constexpr size_t nMultiMax     = 32;
}

static const auto& g = ForGame(ui::kBase, ui::kUO, ui::kBaseMP, ui::kUOMP);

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
    { 1920, 1200 },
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

        const auto SameSize = [&](const VideoMode& m) { return m.nWidth == nWidth && m.nHeight == nHeight; };
        if (std::none_of(Modes.begin(), Modes.end(), SameSize))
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
        const auto nModeArea = static_cast<int64_t>(Modes[i].nWidth) * Modes[i].nHeight;
        const auto nDiff = std::llabs(nModeArea - static_cast<int64_t>(nWidth) * nHeight);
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
    const auto nSelected = static_cast<int32_t>(Cvar_VariableValue("ui_r_mode"));
    const auto nIndex = static_cast<size_t>(std::clamp(nSelected, 0, static_cast<int32_t>(Modes.size()) - 1));
    const auto& mode = Modes[nIndex];

    Cvar_Set("r_mode", "-1");
    Cvar_Set("r_customwidth", std::to_string(mode.nWidth).c_str());
    Cvar_Set("r_customheight", std::to_string(mode.nHeight).c_str());
    Cvar_Set("r_customaspect", "1");
}

static void __cdecl CmdExecuteText_Hook(int32_t nWhen, const char* szText)
{
    char szCommand[16]{}, szDst[16]{}, szSrc[16]{};

    const bool bParsed = szText && !Modes.empty() && sscanf(szText, "%15s %15s %15s", szCommand, szDst, szSrc) == 3;
    if (bParsed && strcmp(szCommand, "setfromcvar") == 0)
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
    const auto szCvar = *reinterpret_cast<const char**>(pItem + g.nItemCvar);
    if (!szCvar || strcmp(szCvar, "ui_r_mode") != 0)
        return;

    const auto pMulti = *reinterpret_cast<uint8_t**>(pItem + g.nItemTypeData);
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
    const auto nBase = reinterpret_cast<uintptr_t>(GetModuleHandleW(UiDll()));
    if (!nBase)
        return;

    // Fingerprints, so a ui dll that is not the one these offsets came from is left alone.
    if (!Matches(nBase + g.nItemParseCvarFloatList, "\x81\xEC\x14\x04\x00\x00", 6) ||
        !Matches(nBase + g.nCmdExecuteText, "\x8B\x44\x24\x08\x8B\x4C\x24\x04\x50\x51\x6A\x10", 12))
        return LogWarn("Resolutions: the ui dll is not the expected build, video menu left alone");

    Cvar_Set = reinterpret_cast<fnCvarSet>(nBase + g.nCvarSet);
    Cvar_VariableValue = reinterpret_cast<fnCvarVariableValue>(nBase + g.nCvarVariableValue);

    const auto pItemParse = reinterpret_cast<void*>(nBase + g.nItemParseCvarFloatList);
    const auto pExecuteText = reinterpret_cast<void*>(nBase + g.nCmdExecuteText);
    pItemParseHook = new SafetyHookInline(safetyhook::create_inline(pItemParse, ItemParseCvarFloatList_Hook));
    pExecuteTextHook = new SafetyHookInline(safetyhook::create_inline(pExecuteText, CmdExecuteText_Hook));
}

// No config means a fresh install, where the game would otherwise come up at its default mode.
static constexpr auto szConfig = L"Main\\config.cfg";
static constexpr auto szConfigUO = L"uo\\uoconfig.cfg";
static constexpr auto szConfigMP = L"Main\\config_mp.cfg";
static constexpr auto szConfigUOMP = L"uo\\uoconfig_mp.cfg";

static void DefaultToDesktop()
{
    if (std::filesystem::exists(GetExeModulePath() / ForGame(szConfig, szConfigUO, szConfigMP, szConfigUOMP)))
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
            CallbackHandler::RegisterCallback(UiDll(), HookUI);
        };
    }
} Resolutions;
