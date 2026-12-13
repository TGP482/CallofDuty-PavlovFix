module;

#include <common.hxx>

export module brightness;

import common;

// r_overBrightBits 1 halves the lightmaps and puts the 2x back in the hardware gamma ramp, which
// Windows past XP rejects, so the world stays at half brightness and the gamma slider only washes
// it out. R_SetColorMappings reads the cvar into a register; zeroing that register pins overbright
// to 0. Base reads MOV EDI,[EAX+20]; United Offensive reads MOV ECX,[EAX+20] and its overbright is
// 0 or 1, so the TEST/JZ after it leaves EDI at 0 once ECX is zeroed. Multiplayer reads it into
// EDX (United Offensive ECX again) and only sets overbright when that is nonzero.
struct GameAddresses
{
    uintptr_t nOverbrightRead;
    uint8_t bRead[3];
    uint8_t bPatch[3];
};

static constexpr GameAddresses kBase{ 0x004E59DA, { 0x8B, 0x78, 0x20 }, { 0x33, 0xFF, 0x90 } };
static constexpr GameAddresses kUO{ 0x004D60B4, { 0x8B, 0x48, 0x20 }, { 0x33, 0xC9, 0x90 } };
static constexpr GameAddresses kBaseMP{ 0x00511032, { 0x8B, 0x50, 0x20 }, { 0x33, 0xD2, 0x90 } };
static constexpr GameAddresses kUOMP{ 0x0050A674, { 0x8B, 0x48, 0x20 }, { 0x33, 0xC9, 0x90 } };

static const auto& g = ForGame(kBase, kUO, kBaseMP, kUOMP);

static void PinOverbright()
{
    if (WaitForCode(g.nOverbrightRead, g.bRead))
        injector::WriteMemoryRaw(g.nOverbrightRead, (void*)g.bPatch, sizeof(g.bPatch), true);
}

class Brightness
{
public:
    Brightness()
    {
        PavlovFix::onInitEvent() += []() { std::thread(PinOverbright).detach(); };
    }
} Brightness;
