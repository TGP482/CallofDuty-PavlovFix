module;

#include <common.hxx>

export module brightness;

import common;

// r_overBrightBits 1 halves the lightmaps and puts the 2x back in the hardware gamma ramp, which
// Windows past XP rejects, so the world stays at half brightness and the gamma slider only washes
// it out. R_SetColorMappings reads the cvar with MOV EDI,[EAX+20]; zeroing EDI pins overbright to 0.
static constexpr uintptr_t nOverbrightRead = 0x004E59DA;

// The exe arrives packed, so the engine's code only shows up once its own stub has run.
static void PinOverbright()
{
    const auto p = reinterpret_cast<uint8_t*>(nOverbrightRead);
    for (int32_t i = 0; i < 3000 && p[0] != 0x8B; ++i)
        Sleep(5);

    if (p[0] == 0x8B && p[1] == 0x78 && p[2] == 0x20)
        injector::WriteMemoryRaw(p, (void*)"\x33\xFF\x90", 3, true);
}

class Brightness
{
public:
    Brightness()
    {
        PavlovFix::onInitEvent() += []() { std::thread(PinOverbright).detach(); };
    }
} Brightness;
