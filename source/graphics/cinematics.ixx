module;

#include <common.hxx>

export module cinematics;

import common;

// SCR_DrawScreenField blacks out the screen above 4:3 in every state but in game, and RE_StretchRaw
// draws the video before that queued quad, so it lands on top. Quake 3 skips cinematics too:
// CMP EAX,2 becomes SHR EAX,1 / DEC EAX, so states 2 and 3 both take the JZ.
struct GameAddresses
{
    uintptr_t nSideClear;
    uint8_t bCheck[5];
};

static constexpr GameAddresses kBase{ 0x0041041F, { 0x83, 0xF8, 0x02, 0x74, 0x63 } };
static constexpr GameAddresses kUO{ 0x00411602, { 0x83, 0xF8, 0x02, 0x0F, 0x84 } };

static const auto& g = ForGame(kBase, kUO);

static void PatchSideClear()
{
    if (WaitForCode(g.nSideClear, g.bCheck))
        injector::WriteMemoryRaw(g.nSideClear, (void*)"\xD1\xE8\x48", 3, true);
}

class Cinematics
{
public:
    Cinematics()
    {
        PavlovFix::onInitEvent() += []()
        {
            std::thread(PatchSideClear).detach();
        };
    }
} Cinematics;
