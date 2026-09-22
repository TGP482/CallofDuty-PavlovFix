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

static const auto& g = ForGame(kBase, kUO);

// The exe arrives packed, so the engine's code only shows up once its own stub has run.
static void RedirectStanceCommands()
{
    const auto crouch = reinterpret_cast<uint8_t*>(g.nGoCrouch);
    const auto prone = reinterpret_cast<uint8_t*>(g.nGoProne);

    for (int32_t i = 0; i < 3000 && (memcmp(crouch, g.bSig, sizeof(g.bSig)) || memcmp(prone, g.bSig, sizeof(g.bSig))); ++i)
        Sleep(5);

    if (memcmp(crouch, g.bSig, sizeof(g.bSig)) || memcmp(prone, g.bSig, sizeof(g.bSig)))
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
