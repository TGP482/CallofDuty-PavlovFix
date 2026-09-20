module;

#include <common.hxx>

export module stance;

import common;

// gocrouch and goprone only ever set cl_stance, so only +gostand can raise it again. The engine
// already registers togglecrouch and toggleprone, which drop to stand when that stance is held.
static constexpr uintptr_t nGoCrouch = 0x0040A4E0;
static constexpr uintptr_t nToggleCrouch = 0x0040A410;
static constexpr uintptr_t nGoProne = 0x0040A4B0;
static constexpr uintptr_t nToggleProne = 0x0040A460;

// The exe arrives packed, so the engine's code only shows up once its own stub has run.
static void RedirectStanceCommands()
{
    const uint8_t sig[] = { 0xA1, 0x40, 0xD0, 0x86, 0x00 };
    const auto crouch = reinterpret_cast<uint8_t*>(nGoCrouch);
    const auto prone = reinterpret_cast<uint8_t*>(nGoProne);

    for (int32_t i = 0; i < 3000 && (memcmp(crouch, sig, sizeof(sig)) || memcmp(prone, sig, sizeof(sig))); ++i)
        Sleep(5);

    if (memcmp(crouch, sig, sizeof(sig)) || memcmp(prone, sig, sizeof(sig)))
        return;

    injector::MakeJMP(nGoCrouch, nToggleCrouch, true);
    injector::MakeJMP(nGoProne, nToggleProne, true);
}

class StanceToggles
{
public:
    StanceToggles()
    {
        PavlovFix::onInitEvent() += []() { std::thread(RedirectStanceCommands).detach(); };
    }
} StanceToggles;
