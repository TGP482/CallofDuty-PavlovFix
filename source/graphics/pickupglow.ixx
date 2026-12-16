module;

#include <common.hxx>
#include <cstring>

export module pickupglow;

import common;
import settings;
import logging;

// Pickups and objective items have shader types of their own, with the glow as extra stages after the
// normal ones. The .stype text is blanked from there on before the shader parser sees it. Shaders
// rebuild on vid_restart and every level load.
struct GameAddresses
{
    uintptr_t nParseShaderType;
    uint8_t bCheck[5];
};

static constexpr GameAddresses kBase{ 0x004F128A, { 0xE8, 0x11, 0xE9, 0xFF, 0xFF } };
static constexpr GameAddresses kUO{ 0x004F61A4, { 0xE8, 0xF7, 0xE6, 0xFF, 0xFF } };
static constexpr GameAddresses kBaseMP{ 0x004FCBFA, { 0xE8, 0x11, 0xE9, 0xFF, 0xFF } };
static constexpr GameAddresses kUOMP{ 0x00502A04, { 0xE8, 0xF7, 0xE6, 0xFF, 0xFF } };

static const auto& g = ForGame(kBase, kUO, kBaseMP, kUOMP);

static bool bPickupGlow = true;
static bool bObjectiveGlow = true;
static SafetyHookMid ParseHook{};

static void BlankStagesAfter(int32_t nKept, char* p)
{
    int32_t nDepth = 0, nStage = 0;
    char* pStart = nullptr;
    for (; *p; ++p)
    {
        if (*p == '{' && ++nDepth == 2 && ++nStage > nKept)
            pStart = p;
        else if (*p == '}' && nDepth-- == 2 && pStart)
        {
            std::fill(pStart, p + 1, ' ');
            pStart = nullptr;
        }
    }
}

static void ParseShaderType_Hook(SafetyHookContext& ctx)
{
    const auto szPath = reinterpret_cast<const char*>(ctx.esp + 0x1C);
    auto* szText = **reinterpret_cast<char***>(ctx.esp);
    if (!bPickupGlow && std::strstr(szPath, "/pickup"))
        BlankStagesAfter(1, szText);

    // The world one has its lightmap as the second stage.
    if (!bObjectiveGlow && std::strstr(szPath, "objective"))
        BlankStagesAfter(std::strstr(szPath, "/world/") ? 2 : 1, szText);
}

class PickupGlow
{
public:
    PickupGlow()
    {
        PavlovFix::onInitEvent() += []()
        {
            BindBool(bPickupGlow, PREF_PICKUPGLOW);
            BindBool(bObjectiveGlow, PREF_OBJECTIVEGLOW);

            std::thread([]()
            {
                if (!WaitForCode(g.nParseShaderType, g.bCheck))
                    return LogWarn("PickupGlow: shader type parse not found");

                ParseHook = safetyhook::create_mid(g.nParseShaderType, ParseShaderType_Hook);
                LogInfo("PickupGlow: {}, objectives {}, hook {}", bPickupGlow ? "on" : "off",
                    bObjectiveGlow ? "on" : "off", ParseHook.enabled());
            }).detach();
        };
    }
} PickupGlow;
