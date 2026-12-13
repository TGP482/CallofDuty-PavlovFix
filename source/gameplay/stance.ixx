module;

#include <common.hxx>

export module stance;

import common;

// gocrouch and goprone only ever set cl_stance, so only +gostand can raise it again. The engine
// already registers togglecrouch and toggleprone, which drop to stand when that stance is held.
struct GameAddresses
{
    uintptr_t nGoCrouch;
    uintptr_t nToggleCrouch;
    uintptr_t nGoProne;
    uintptr_t nToggleProne;
    uint8_t bSig[5];
};

static constexpr GameAddresses kBase{ 0x0040A4E0, 0x0040A410, 0x0040A4B0, 0x0040A460, { 0xA1, 0x40, 0xD0, 0x86, 0x00 } };
static constexpr GameAddresses kUO{ 0x0040AF90, 0x0040AEC0, 0x0040AF60, 0x0040AF10, { 0xA1, 0x80, 0xA1, 0x87, 0x00 } };
static constexpr GameAddresses kBaseMP{ 0x0040B820, 0x0040B750, 0x0040B7F0, 0x0040B7A0, { 0xA1, 0xF0, 0xBC, 0x8B, 0x00 } };
static constexpr GameAddresses kUOMP{ 0x0040BDC0, 0x0040BCF0, 0x0040BD90, 0x0040BD40, { 0xA1, 0x90, 0xE0, 0x8C, 0x00 } };

static const auto& g = ForGame(kBase, kUO, kBaseMP, kUOMP);

static void RedirectStanceCommands()
{
    const auto Ready = []()
    {
        return Matches(g.nGoCrouch, g.bSig, sizeof(g.bSig)) && Matches(g.nGoProne, g.bSig, sizeof(g.bSig));
    };
    if (!WaitUntil(Ready))
        return;

    injector::MakeJMP(g.nGoCrouch, g.nToggleCrouch, true);
    injector::MakeJMP(g.nGoProne, g.nToggleProne, true);
}

class StanceToggles
{
public:
    StanceToggles()
    {
        PavlovFix::onInitEvent() += []() { std::thread(RedirectStanceCommands).detach(); };
    }
} StanceToggles;
