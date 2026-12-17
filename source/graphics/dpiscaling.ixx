module;

#include <common.hxx>

export module dpiscaling;

import common;
import logging;
import maxdefaults;

// Windows virtualises DPI unaware processes: the engine asks for a 1920x1080 window, Windows makes
// it 2880x1620 at 150% and crops it to the panel, which reads as a zoomed in image. Declaring
// awareness before the first window keeps the backbuffer 1:1 with the display.
static void SetDPIAware()
{
    const auto hUser32 = GetModuleHandleW(L"user32.dll");

    // -4 is PER_MONITOR_AWARE_V2. It arrived with the function itself, so no second context to try.
    using fnSetContext = BOOL(WINAPI*)(HANDLE);
    if (const auto pSetContext = (fnSetContext)GetProcAddress(hUser32, "SetProcessDpiAwarenessContext"))
    {
        if (pSetContext((HANDLE)-4))
            return LogInfo("DPIScaling: per monitor aware v2");
    }

    // 8.1 and older, and the fallback when awareness was already claimed by a compat shim.
    using fnSetAware = BOOL(WINAPI*)();
    if (const auto pSetAware = (fnSetAware)GetProcAddress(hUser32, "SetProcessDPIAware"))
    {
        pSetAware();
        return LogInfo("DPIScaling: system aware");
    }

    LogWarn("DPIScaling: no awareness entry point in user32");
}

// The engine's first window predates the asi, so it stays unaware until vid_restart rebuilds it,
// which MSAA's pixel format needs too. Queued at the end of Com_Init ahead of the intro video,
// which a later restart would cut off.
struct GameAddresses
{
    uintptr_t nComInitEnd;
    uint8_t bCheck[5];
    uintptr_t nCbufExecuteText;
};

static constexpr GameAddresses kBase{ 0x00430379, { 0x68, 0x90, 0xB1, 0x55, 0x00 }, 0x00420AC0 };
static constexpr GameAddresses kUO{ 0x004321FE, { 0x6A, 0x01, 0x68, 0xA0, 0x1B }, 0x00421FB0 };
static constexpr GameAddresses kBaseMP{ 0x0043A064, { 0x68, 0xA8, 0x7D, 0x5A, 0x00 }, 0x0042A180 };
static constexpr GameAddresses kUOMP{ 0x0043C227, { 0x53, 0x68, 0x44, 0x21, 0x59 }, 0x0042BCF0 };

static const auto& g = ForGame(kBase, kUO, kBaseMP, kUOMP);

static constexpr int32_t nExecInsert = 1;

// Archived, so from the next launch the first window starts without overbright too.
static constexpr auto szRestart = "set r_overBrightBits 0;vid_restart";

static SafetyHookMid ComInitEndHook{};

using fnCbufExecuteText = void(__cdecl*)(int32_t, const char*);

static void ComInitEnd_Hook(SafetyHookContext&)
{
    reinterpret_cast<fnCbufExecuteText>(g.nCbufExecuteText)(nExecInsert, (MaxDefaults() + szRestart).c_str());
}

static void HookComInit()
{
    if (WaitForCode(g.nComInitEnd, g.bCheck))
        ComInitEndHook = safetyhook::create_mid(g.nComInitEnd, ComInitEnd_Hook);
}

class DPIScaling
{
public:
    DPIScaling()
    {
        // Priority 0: awareness is a one shot, and only counts before anything creates a window.
        PavlovFix::onInitEvent().add(SetDPIAware, 0);
        PavlovFix::onInitEvent() += []() { std::thread(HookComInit).detach(); };
    }
} DPIScaling;
