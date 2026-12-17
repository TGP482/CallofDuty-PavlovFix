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

    // The renderer's draw text export, two behind its text width one.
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
static constexpr float fCounterSize = 15.0f;
static constexpr float fMargin = 8.0f;
static constexpr float fScaleUnit = 48.0f;

static constexpr float aWhite[4] = { 1.0f, 1.0f, 1.0f, 1.0f };
static constexpr float aBlack[4] = { 0.0f, 0.0f, 0.0f, 1.0f };

using DrawText_t = void(__cdecl*)(float fX, float fY, int32_t nFont, float fScale, const float* pColor,
    const char* szText, float fSpacing, int32_t nMaxChars, int32_t nStyle);

using TextWidth_t = int32_t(__cdecl*)(const char* szText, int32_t nFont, float fScale, float fSpacing, int32_t nMaxChars);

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

// Both in the 640x480 space, and only from onOverlayEvent.
export float HudTextWidth(const char* szText, float fSize)
{
    const auto pTextWidth = *reinterpret_cast<TextWidth_t*>(g.nDrawText - 2 * sizeof(uintptr_t));
    return static_cast<float>(pTextWidth(szText, nFontNormal, fSize / fScaleUnit, 0.0f, 0));
}

// The text's top left at x, y.
export void DrawHudText(const char* szText, float fX, float fY, float fSize, const float* pColor)
{
    const auto pDrawText = *reinterpret_cast<DrawText_t*>(g.nDrawText);
    pDrawText(fX, fY + fSize, nFontNormal, fSize / fScaleUnit, pColor, szText, 0.0f, 0, 0);
}

static void DrawCounter(float fFps)
{
    char szText[32];
    std::snprintf(szText, sizeof(szText), "FPS: %.1f", fFps);

    const auto fX = HudScreenLeft() + fMargin;
    DrawHudText(szText, fX + 1.0f, fMargin + 1.0f, fCounterSize, aBlack);
    DrawHudText(szText, fX, fMargin, fCounterSize, aWhite);
}

static void EndFrame_Hook(SafetyHookContext&)
{
    const auto fFps = FrameRate();
    const auto bRenderer = *reinterpret_cast<uintptr_t*>(g.nDrawText) != 0;
    const auto bUiLoaded = *reinterpret_cast<uintptr_t*>(g.nUiModule) != 0;
    if (!bRenderer || !bUiLoaded)
        return;

    if (PavlovFixSettings.GetInt(PREF_FPSCOUNTER))
        DrawCounter(fFps);

    PavlovFix::onOverlayEvent().executeAll();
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
