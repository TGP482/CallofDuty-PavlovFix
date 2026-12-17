module;

#include <common.hxx>

export module hdr;

import common;
import logging;

// Any CDS_FULLSCREEN mode set drops HDR. A set to the desktop mode changes nothing, so it is skipped.
// Depth is ignored, Windows 8 and later always run the desktop at 32 bit.
static SafetyHookInline ChangeDisplaySettingsAHook{};
static bool bSkipped = false;

static bool MatchesDesktop(const DEVMODEA* pMode)
{
    DEVMODEW desktop{};
    desktop.dmSize = sizeof(desktop);
    if (!EnumDisplaySettingsW(nullptr, ENUM_REGISTRY_SETTINGS, &desktop))
        return false;

    if (pMode->dmPelsWidth != desktop.dmPelsWidth || pMode->dmPelsHeight != desktop.dmPelsHeight)
        return false;

    return !(pMode->dmFields & DM_DISPLAYFREQUENCY) || pMode->dmDisplayFrequency == desktop.dmDisplayFrequency;
}

static LONG WINAPI ChangeDisplaySettingsA_Hook(DEVMODEA* pMode, DWORD nFlags)
{
    // Restore after a skipped set: the display never left the desktop mode.
    if (!pMode)
    {
        if (std::exchange(bSkipped, false))
            return DISP_CHANGE_SUCCESSFUL;
    }
    else if ((nFlags & CDS_FULLSCREEN) && MatchesDesktop(pMode))
    {
        if (!bSkipped)
            LogInfo("HDR: {}x{} is the desktop mode, display mode change skipped", pMode->dmPelsWidth,
                pMode->dmPelsHeight);
        bSkipped = true;
        return DISP_CHANGE_SUCCESSFUL;
    }
    else
    {
        bSkipped = false;
        LogInfo("HDR: display mode set to {}x{}, HDR is off until the desktop mode is back", pMode->dmPelsWidth,
            pMode->dmPelsHeight);
    }

    return ChangeDisplaySettingsAHook.stdcall<LONG>(pMode, nFlags);
}

class HDR
{
public:
    HDR()
    {
        PavlovFix::onInitEvent().add([]()
        {
            if (const auto p = GetProcAddress(GetModuleHandleW(L"user32.dll"), "ChangeDisplaySettingsA"))
                ChangeDisplaySettingsAHook = safetyhook::create_inline(p, ChangeDisplaySettingsA_Hook);
        }, 0);
    }
} HDR;
