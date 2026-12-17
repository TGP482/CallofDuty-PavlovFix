module;

#include <common.hxx>

export module brightness;

import common;
import logging;

// r_overBrightBits 1 halves the lightmaps and puts the 2x back in the hardware gamma ramp. At gamma 1
// Windows takes that ramp and brightens the whole desktop. Higher up it rejects it, so the world stays at
// half brightness and the gamma slider only washes it out. R_SetColorMappings reads the cvar into a
// register; zeroing that register pins overbright to 0. Base reads MOV EDI,[EAX+20]; United Offensive
// reads MOV ECX,[EAX+20] and its overbright is 0 or 1, so the TEST/JZ after it leaves EDI at 0 once ECX
// is zeroed. Multiplayer reads it into EDX (United Offensive ECX again) and only sets overbright when
// that is nonzero.
struct GameAddresses
{
    uintptr_t nOverbrightRead;
    uint8_t bRead[3];
    uint8_t bPatch[3];
    uintptr_t nRestoreDesktopGamma;
};

static constexpr GameAddresses kBase{ 0x004E59DA, { 0x8B, 0x78, 0x20 }, { 0x33, 0xFF, 0x90 }, 0x0050B620 };
static constexpr GameAddresses kUO{ 0x004D60B4, { 0x8B, 0x48, 0x20 }, { 0x33, 0xC9, 0x90 }, 0x0050D860 };
static constexpr GameAddresses kBaseMP{ 0x00511032, { 0x8B, 0x50, 0x20 }, { 0x33, 0xD2, 0x90 }, 0x0051DC20 };
static constexpr GameAddresses kUOMP{ 0x0050A674, { 0x8B, 0x48, 0x20 }, { 0x33, 0xC9, 0x90 }, 0x00524020 };

static const auto& g = ForGame(kBase, kUO, kBaseMP, kUOMP);

static void PinOverbright()
{
    if (WaitForCode(g.nOverbrightRead, g.bRead))
        injector::WriteMemoryRaw(g.nOverbrightRead, (void*)g.bPatch, sizeof(g.bPatch), true);
}

// The engine's first window predates the asi, so its doubled ramp is already on the desktop.
static void ClearOverbright()
{
    if (!Matches(g.nOverbrightRead, g.bRead, sizeof(g.bRead)))
        return;

    PinOverbright();
    reinterpret_cast<void(__cdecl*)()>(g.nRestoreDesktopGamma)();
}

static void FinishPinning()
{
    const bool bPinned = Matches(g.nOverbrightRead, g.bPatch, sizeof(g.bPatch));
    LogInfo("Brightness: overbright {}", bPinned ? "cleared at load" : "waits for the engine to unpack");

    if (!bPinned)
        std::thread(PinOverbright).detach();
}

// Ahead of every startup prompt, so they show at normal brightness.
static constexpr auto nStartupPromptPriority = 0;

class Brightness
{
public:
    Brightness()
    {
        PavlovFix::onStartupPromptEvent().add(ClearOverbright, nStartupPromptPriority);
        PavlovFix::onInitEvent() += FinishPinning;
    }
} Brightness;
