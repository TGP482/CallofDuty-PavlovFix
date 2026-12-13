module;

#include <common.hxx>
#include <cstring>

export module pickupglow;

import common;
import settings;
import logging;

// Pickups use the pickup and pickup_masked shader types, whose second stage is an additive layer
// pulsing on rgbGen wave. The .stype text is blanked from that stage on before the shader parser
// sees it. Shaders rebuild on vid_restart and every level load.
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
static SafetyHookMid ParseHook{};

static void BlankExtraStages(char* p)
{
    int32_t nDepth = 0, nStage = 0;
    char* pStart = nullptr;
    for (; *p; ++p)
    {
        if (*p == '{' && ++nDepth == 2 && ++nStage > 1)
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
    if (!bPickupGlow && std::strstr(szPath, "/pickup"))
        BlankExtraStages(**reinterpret_cast<char***>(ctx.esp));
}

class PickupGlow
{
public:
    PickupGlow()
    {
        PavlovFix::onInitEvent() += []()
        {
            BindBool(bPickupGlow, PREF_PICKUPGLOW);

            std::thread([]()
            {
                if (!WaitForCode(g.nParseShaderType, g.bCheck))
                    return LogWarn("PickupGlow: shader type parse not found");

                ParseHook = safetyhook::create_mid(g.nParseShaderType, ParseShaderType_Hook);
                LogInfo("PickupGlow: {}, hook {}", bPickupGlow ? "on" : "off", ParseHook.enabled());
            }).detach();
        };
    }
} PickupGlow;
