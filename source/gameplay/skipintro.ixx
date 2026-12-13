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
static constexpr GameAddresses kBaseMP{ 0x0043A035, { 0x75, 0x2D, 0x8B, 0x00 } };
static constexpr GameAddresses kUOMP{ 0x0043C1E4, { 0x75, 0x41, 0x8B, 0x00 } };

static const auto& g = ForGame(kBase, kUO, kBaseMP, kUOMP);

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
