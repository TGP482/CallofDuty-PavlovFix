module;

#include <common.hxx>
#include <cstdio>

export module fpscounter;

import common;
import settings;
import logging;
import hudfixes;

struct GameAddresses
{
    // SCR_UpdateScreen, ahead of the renderer's end frame call, with the menus and the console drawn.
    uintptr_t nEndFrame;
    uint8_t bEndFrame[8];

    // The renderer's draw text export.
    uintptr_t nDrawText;

    // The ui module. The renderer asks it for the font, and faults without one.
    uintptr_t nUiModule;
};

static constexpr GameAddresses kBase
{
    0x004105FD, { 0xA1, 0xA4, 0x55, 0x4E, 0x01, 0x8B, 0x48, 0x20 }, 0x01426E3C, 0x014BD648
};
static constexpr GameAddresses kUO
{
    0x0041180D, { 0xA1, 0x84, 0x70, 0x80, 0x04, 0x8B, 0x48, 0x20 }, 0x0482E064, 0x0482DF44
};
static constexpr GameAddresses kBaseMP
{
    0x00418B9D, { 0xA1, 0xA4, 0x2A, 0x91, 0x01, 0x8B, 0x48, 0x20 }, 0x0148BB74, 0x018E2B5C
};
static constexpr GameAddresses kUOMP
{
    0x0041A04D, { 0xA1, 0x64, 0x90, 0x92, 0x04, 0x8B, 0x48, 0x20 }, 0x0495817C, 0x04957F24
};

static const auto& g = ForGame(kBase, kUO, kBaseMP, kUOMP);

// Picks the HUD font size that fits the resolution.
static constexpr int32_t nFontNormal = 1;

// As Overlord Fix, in the 640x480 space. Text scale 1 is 48 high.
static constexpr float fSize = 15.0f;
static constexpr float fMargin = 8.0f;
static constexpr float fScale = fSize / 48.0f;

static constexpr float aWhite[4] = { 1.0f, 1.0f, 1.0f, 1.0f };
static constexpr float aBlack[4] = { 0.0f, 0.0f, 0.0f, 1.0f };

using DrawText_t = void(__cdecl*)(float fX, float fY, int32_t nFont, float fScale, const float* pColor,
    const char* szText, float fSpacing, int32_t nMaxChars, int32_t nStyle);

static SafetyHookMid EndFrameHook{};

// Frames over the last half second, so the number holds still long enough to read.
static float FrameRate()
{
    static LARGE_INTEGER frequency{}, start{};
    static int32_t nFrames = 0;
    static float fFps = 0.0f;

    LARGE_INTEGER now;
    QueryPerformanceCounter(&now);
    if (!frequency.QuadPart)
    {
        QueryPerformanceFrequency(&frequency);
        start = now;
    }

    nFrames++;
    const auto fElapsed = static_cast<float>(now.QuadPart - start.QuadPart) / frequency.QuadPart;
    if (fElapsed >= 0.5f)
    {
        fFps = nFrames / fElapsed;
        nFrames = 0;
        start = now;
    }

    return fFps;
}

static void EndFrame_Hook(SafetyHookContext&)
{
    const auto fFps = FrameRate();
    const auto DrawHudText = *reinterpret_cast<DrawText_t*>(g.nDrawText);
    const auto bUiLoaded = *reinterpret_cast<uintptr_t*>(g.nUiModule) != 0;
    if (!PavlovFixSettings.GetInt(PREF_FPSCOUNTER) || !DrawHudText || !bUiLoaded)
        return;

    char szText[32];
    std::snprintf(szText, sizeof(szText), "FPS: %.1f", fFps);

    const auto fX = HudScreenLeft() + fMargin;
    const auto fBaseline = fMargin + fSize;
    DrawHudText(fX + 1.0f, fBaseline + 1.0f, nFontNormal, fScale, aBlack, szText, 0.0f, 0, 0);
    DrawHudText(fX, fBaseline, nFontNormal, fScale, aWhite, szText, 0.0f, 0, 0);
}

static void HookEndFrame()
{
    if (!WaitForCode(g.nEndFrame, g.bEndFrame))
        return LogWarn("FpsCounter: end frame call not found, counter off");

    EndFrameHook = safetyhook::create_mid(reinterpret_cast<void*>(g.nEndFrame), EndFrame_Hook);
}

class FpsCounter
{
public:
    FpsCounter()
    {
        PavlovFix::onInitEvent() += []()
        {
            std::thread(HookEndFrame).detach();
        };
    }
} FpsCounter;
