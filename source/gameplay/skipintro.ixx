module;

#include <common.hxx>

export module skipintro;

import common;
import settings;

// Com_Init queues the logo videos while com_introplayed is 0, which config.cfg archives over any
// +set. The JNZ past them becomes a JMP.
struct GameAddresses
{
    uintptr_t nIntroCheck;
    uint8_t bCheck[4];
};

static constexpr GameAddresses kBase{ 0x00430356, { 0x75, 0x21, 0xB8, 0xFC } };
static constexpr GameAddresses kUO{ 0x004321DE, { 0x75, 0x1E, 0xB8, 0x38 } };

static const auto& g = ForGame(kBase, kUO);

static void SkipLogos()
{
    if (WaitForCode(g.nIntroCheck, g.bCheck))
        injector::WriteMemory<uint8_t>(g.nIntroCheck, 0xEB, true);
}

class SkipIntro
{
public:
    SkipIntro()
    {
        PavlovFix::onInitEvent() += []()
        {
            if (PavlovFixSettings.GetInt(PREF_SKIPINTRO))
                std::thread(SkipLogos).detach();
        };
    }
} SkipIntro;
