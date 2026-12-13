module;

#include <common.hxx>
#include <cstring>

export module hitindicator;

import common;
import settings;
import logging;

namespace cgame
{
    // CG_DrawDamageDirection, draws hudHitDirection toward each recent attacker. All four builds
    // open with the same bytes.
    constexpr uintptr_t nDrawDamageDirection = 0x000109A0;
    constexpr uintptr_t nDrawDamageDirectionUO = 0x000122D0;
    constexpr uintptr_t nDrawDamageDirectionMP = 0x00018380;
    constexpr uintptr_t nDrawDamageDirectionUOMP = 0x0001A980;
    constexpr uint8_t bDrawDamageDirection[] = { 0x83, 0xEC, 0x3C, 0xA1 };
}

static bool bHitIndicator = true;
// cgame reloads at a new base every map, a destroyed hook would write into freed memory.
static SafetyHookInline* pDrawHook = nullptr;

static void __cdecl DrawDamageDirection_Hook()
{
    if (bHitIndicator)
        pDrawHook->ccall<void>();
}

class HitIndicator
{
public:
    HitIndicator()
    {
        PavlovFix::onInitEvent() += []()
        {
            BindBool(bHitIndicator, PREF_HITINDICATOR);

            CallbackHandler::RegisterCallback(CgameDll(), []()
            {
                const auto nCgame = reinterpret_cast<uintptr_t>(GetModuleHandleW(CgameDll()));
                if (!nCgame)
                    return;

                const auto nOffset = ForGame(cgame::nDrawDamageDirection, cgame::nDrawDamageDirectionUO,
                                             cgame::nDrawDamageDirectionMP, cgame::nDrawDamageDirectionUOMP);
                const auto nDraw = nCgame + nOffset;
                if (!Matches(nDraw, cgame::bDrawDamageDirection, sizeof(cgame::bDrawDamageDirection)))
                    return LogWarn("HitIndicator: CG_DrawDamageDirection not found");

                const auto pDraw = reinterpret_cast<void*>(nDraw);
                pDrawHook = new SafetyHookInline(safetyhook::create_inline(pDraw, DrawDamageDirection_Hook));
                LogInfo("HitIndicator: {}, hook {}", bHitIndicator ? "shown" : "hidden", pDrawHook->enabled());
            });
        };
    }
} HitIndicator;
