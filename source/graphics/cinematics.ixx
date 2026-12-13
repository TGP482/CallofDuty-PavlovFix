module;

#include <common.hxx>

export module cinematics;

import common;

// SCR_DrawScreenField blacks out the screen above 4:3 in every state but in game, and RE_StretchRaw
// draws the video before that queued quad, so it lands on top. Quake 3 skips cinematics too:
// CMP EAX,2 becomes SHR EAX,1 / DEC EAX, so states 2 and 3 both take the JZ. Multiplayer is in game
// at 6 and plays videos at 7, which takes the ADD ESP,4 ahead as well: POP ECX, AND AL,FE, CMP AL,6.
struct GameAddresses
{
    uintptr_t nSideClear;
    uint8_t bCheck[6];
    uint8_t bPatch[6];
    size_t nPatchSize;
};

static constexpr GameAddresses kBase{ 0x0041041F, { 0x83, 0xF8, 0x02, 0x74, 0x63, 0x8B }, { 0xD1, 0xE8, 0x48 }, 3 };
static constexpr GameAddresses kUO{ 0x00411602, { 0x83, 0xF8, 0x02, 0x0F, 0x84, 0x81 }, { 0xD1, 0xE8, 0x48 }, 3 };
static constexpr GameAddresses kBaseMP
{
    0x004188DF, { 0x83, 0xC4, 0x04, 0x83, 0xF8, 0x06 }, { 0x59, 0x24, 0xFE, 0x3C, 0x06, 0x90 }, 6
};
static constexpr GameAddresses kUOMP
{
    0x00419D8F, { 0x83, 0xC4, 0x04, 0x83, 0xF8, 0x06 }, { 0x59, 0x24, 0xFE, 0x3C, 0x06, 0x90 }, 6
};

static const auto& g = ForGame(kBase, kUO, kBaseMP, kUOMP);

static void PatchSideClear()
{
    if (WaitForCode(g.nSideClear, g.bCheck))
        injector::WriteMemoryRaw(g.nSideClear, (void*)g.bPatch, g.nPatchSize, true);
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
