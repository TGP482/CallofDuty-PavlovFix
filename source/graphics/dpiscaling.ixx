module;

#include <common.hxx>

export module dpiscaling;

import common;
import logging;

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

class DPIScaling
{
public:
    DPIScaling()
    {
        // Priority 0: awareness is a one shot, and only counts before anything creates a window.
        PavlovFix::onInitEvent().add(SetDPIAware, 0);
    }
} DPIScaling;
