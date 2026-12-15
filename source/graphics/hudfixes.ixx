module;

#include <common.hxx>
#include <gl/GL.h>
#include <cstring>
#include <cmath>
#include <span>

#pragma comment(lib, "opengl32.lib")

export module hudfixes;

import common;
import settings;
import logging;

// Every 2D element is authored in a 640x480 space that the engine stretches over the whole
// framebuffer, so the HUD, the menus and the loading screens squash above 4:3. The 2D ortho is
// widened to hold that space at the screen's own aspect, which scales the entire layer uniformly
// and centres it, and the elements that were written against a screen edge are then pushed back
// out to it. Menus, loading screens and cinematics stay centred at 4:3.

namespace engine
{
    struct Addresses
    {
        // sub esp,10 / fstp [esp+8] / fild vidWidth / fstp [esp] / push 0 / push 0 / call glOrtho, in
        // RB_SetGL2D. Hooked on the call, where esp holds the six doubles. United Offensive builds the
        // frame differently and arrives at the call with the same six.
        uintptr_t nSetGL2DOrtho;

        // switch (*args): CL_CgameSystemCalls, every 2D coordinate cgame hands the renderer.
        uintptr_t nCgameSyscall;

        // The message window restore copies only the saved line width into a grid row, so a row that
        // is now wider keeps whatever was printed there before. Cleared here the way a linefeed does.
        // Single player only, as are the objectives and the hud.menu layout below.
        uintptr_t nRestoreLine;
        uintptr_t nRestoreCheck;
        uint8_t bRestoreLine[8];
        uintptr_t nLineWidth;

        // The shellshock blur, command 10 of the backend list. It lays the captured framebuffer back
        // over 0,0 to vidWidth,vidHeight in raw pixels, which the widened 2D space then shrinks.
        uintptr_t nBlurDraw;
        uintptr_t nBlurCheck;

        // The pointer cgame keeps its own state behind, the refdef fov the spread is measured
        // against, and how far a tick is pulled back in.
        uintptr_t nCgState;
        uintptr_t nFovX;
        uintptr_t nFovY;
        uintptr_t nTickShrink;

        // Offsets into the cgame dll, which is reloaded at a different base every vid_restart.
        // Menu_PaintAll paints hud.menu, CG_DrawObjectivePointers the compass markers riding on it,
        // and CG_DrawMissionObjectives the objectives list. Only draws inside these are edge anchored.
        uintptr_t nMenuPaintAll;
        uint8_t bMenuPaintAll[7];
        uintptr_t nHudElements;
        uintptr_t nHudElementsCheck;
        uint8_t bHudElements[6];

        // Takes its argument in eax, so it is bracketed rather than wrapped.
        uintptr_t nObjectivesBegin;
        uintptr_t nObjectivesEnd;

        // Past every early out, so the ironsight reticle and the letterbox bars stay outside, and the
        // closing setcolor every path that drew anything reaches.
        uintptr_t nCrosshairBegin;
        uintptr_t nCrosshairEnd;
        uint8_t bCrosshairBegin[8];
        uint8_t bCrosshairEnd[6];

        // Menu_UpdatePosition, and which register it takes the menu in.
        uintptr_t nMenuUpdatePosition;
        uint8_t bMenuUpdatePosition[12];
        bool bMenuInEcx;

        uintptr_t nMenus;
        uintptr_t nMenuCount;
        uintptr_t nMenuSize;
        uintptr_t nMenuItemCount;
        uintptr_t nMenuItems;
        uintptr_t nItemTextScale;

        // First overlay draw in CG_DrawAdsOverlay, shader in the ninth argument.
        uintptr_t nScopeOverlay;
        uint8_t bScopeOverlay[5];

        // Draws one hud element, and which register it takes the element in.
        uintptr_t nElementDraw;
        bool bElementInEcx;

        // call re.DrawStretchPic in CL_UISystemCalls, esp on the nine arguments, and the three
        // pushes ahead of it. United Offensive's multiplayer calls a wrapper with the same nine.
        uintptr_t nUiStretchPic;
        uint8_t bUiStretchPic[5];

        // The weapon icons shown along the top while switching. Single player only, as is the next one.
        uintptr_t nWeaponStrip;
        uint8_t bWeaponStrip[4];

        // A centred message line about to be drawn, its y in ecx, and the line height's place on the stack.
        uintptr_t nCentredLine;
        uint8_t bCentredLine[5];
        uintptr_t nCentredHeight;
    };

    constexpr Addresses kBase
    {
        0x004CCC87,
        0x00401A50,
        0x00408EB0, 0x00408EA8, { 0x8D, 0x14, 0x55, 0xA4, 0x35, 0x40, 0x01, 0x52 }, 0x014235B4,
        0x004CE71A, 0x004CE716,
        0x125668, 0x125734, 0x125738, 0x264,
        0x3D3E0, { 0x83, 0xEC, 0x10, 0x85, 0xC0, 0x74, 0x0C }, 0x186F0, 5, { 0x81, 0xEC, 0x00, 0x04, 0x00, 0x00 },
        0x1F570, 0x1F88A,
        0x100BE, 0x1064C, { 0x8D, 0x74, 0x24, 0x34, 0x8D, 0x7C, 0x24, 0x30 }, { 0x6A, 0x00, 0x6A, 0x4A, 0xFF, 0x15 },
        0x34670, { 0x83, 0xEC, 0x08, 0x85, 0xF6, 0x74, 0x6A, 0x8B, 0x06, 0x8B, 0x4E, 0x04 }, false,
        0x246380, 0xCEB20, 0x910, 0xC0, 0x510, 0xE0,
        0xF8A4, { 0xE8, 0x27, 0x35, 0x01, 0x00 },
        0x18570, false,
        0x00410E50, { 0x52, 0x50, 0x51, 0xFF, 0x15 },
        0x2B520, { 0x83, 0xEC, 0x74, 0xA1 },
        0x00409339, { 0x8B, 0x44, 0x24, 0x34, 0x50 }, 0x14,
    };

    constexpr Addresses kUO
    {
        0x004D7DFC,
        0x00401B80,
        0x0040990C, 0x00409904, { 0x8D, 0x14, 0x55, 0x04, 0xD6, 0x8C, 0x04, 0x52 }, 0x048ED614,
        0x004D9926, 0x004D9922,
        0x275DF0, 0x275EC0, 0x275EC4, 0x2C0,
        0x46760, { 0x83, 0xEC, 0x34, 0x85, 0xC0, 0x74, 0x0C }, 0x1FAC0, 5, { 0x81, 0xEC, 0x00, 0x04, 0x00, 0x00 },
        0x26CB0, 0x26FCA,
        0x119E6, 0x11F7C, { 0x8D, 0x74, 0x24, 0x34, 0x8D, 0x7C, 0x24, 0x30 }, { 0x6A, 0x00, 0x6A, 0x4A, 0xFF, 0x15 },
        0x3D110, { 0x51, 0x57, 0x33, 0xFF, 0x3B, 0xCF, 0x0F, 0x84, 0x8A, 0x00, 0x00, 0x00 }, true,
        0x13F0E0, 0x13D4F8, 0x920, 0xC4, 0x520, 0xE4,
        0x111EE, { 0xE8, 0x7D, 0x95, 0x01, 0x00 },
        0x1F950, true,
        0x0041205B, { 0x52, 0x50, 0x51, 0xFF, 0x15 },
        0x339A0, { 0x81, 0xEC, 0x80, 0x00 },
        0x00409D71, { 0x8B, 0x44, 0x24, 0x3C, 0x50 }, 0x20,
    };

    constexpr Addresses kBaseMP
    {
        0x004B98A7,
        0x00401F40,
        0, 0, {}, 0,
        0x004BB3FA, 0x004BB3F6,
        0x20D238, 0x20D340, 0x20D344, 0x264,
        0x4C9F0, { 0x83, 0xEC, 0x14, 0x85, 0xC0, 0x74, 0x0C }, 0x20C10, 0, { 0x81, 0xEC, 0xF8, 0x00, 0x00, 0x00 },
        0, 0,
        0x17921, 0x17EBC, { 0x8D, 0x74, 0x24, 0x20, 0x8D, 0x7C, 0x24, 0x24 }, { 0x6A, 0x00, 0x6A, 0x48, 0xFF, 0x15 },
        0, {}, false,
        0, 0, 0, 0, 0, 0,
        0x171A4, { 0xE8, 0x77, 0xB6, 0x01, 0x00 },
        0x20A70, false,
        0x0041A4DF, { 0x50, 0x51, 0x52, 0xFF, 0x15 },
        0, {},
        0, {}, 0,
    };

    constexpr Addresses kUOMP
    {
        0x004BF2AC,
        0x00401F30,
        0, 0, {}, 0,
        0x004C0DD6, 0x004C0DD2,
        0x487980, 0x487A88, 0x487A8C, 0x2C0,
        0x5ADC0, { 0x83, 0xEC, 0x34, 0x85, 0xC0, 0x74, 0x0C }, 0x2A4A0, 0, { 0x81, 0xEC, 0xF8, 0x01, 0x00, 0x00 },
        0, 0,
        0x19F13, 0x1A4AF, { 0x8D, 0x74, 0x24, 0x34, 0x8D, 0x7C, 0x24, 0x30 }, { 0x6A, 0x00, 0x6A, 0x48, 0xFF, 0x15 },
        0, {}, false,
        0, 0, 0, 0, 0, 0,
        0x1971E, { 0xE8, 0xCD, 0x49, 0x02, 0x00 },
        0x2A310, true,
        0x0041BF95, { 0x52, 0x50, 0x51, 0xE8, 0x26 },
        0, {},
        0, {}, 0,
    };

    // The same in both builds.
    constexpr uint8_t bSetGL2DOrtho[] = { 0xFF, 0x15 };
    constexpr uint8_t bCgameSyscall[] = { 0x55, 0x8B, 0xEC, 0x83, 0xE4, 0xF8 };
    constexpr uint8_t bBlurDraw[] = { 0x6A, 0x00, 0x6A, 0x00, 0xE8 };
    constexpr uint8_t bElementDraw[] = { 0xB8, 0x44, 0x20, 0x00, 0x00, 0xE8 };
    constexpr uint8_t bObjectivesBegin[] = { 0x83, 0xEC, 0x74, 0x53, 0x56, 0x57 };
    constexpr uint8_t bObjectivesEnd[] = { 0x5F, 0x5E, 0x5B, 0x83, 0xC4, 0x74, 0xC3 };

    constexpr uintptr_t nMenuPaintAllCheck = 5;
    constexpr uintptr_t nWindowName = 0x20;

    constexpr intptr_t nRegisterShader = 0x31;
    constexpr intptr_t nTextWidth     = 0x35;
    constexpr intptr_t nTextHeight    = 0x36;
    constexpr intptr_t nDrawText      = 0x37;
    constexpr intptr_t nStretchPic    = 0x4B;
    constexpr intptr_t nRotatedPic    = 0x4D;
    constexpr intptr_t nRotatedQuad   = 0x4E;
    constexpr intptr_t nGetGlconfig   = 0x50;

    constexpr uintptr_t nGlconfigWidth  = 0x84;
    constexpr uintptr_t nGlconfigHeight = 0x88;

    constexpr intptr_t nMessageWindow = 0x1C;
    constexpr intptr_t nBoldWindow    = 0x1D;
    constexpr intptr_t nMiniConsole   = 0x1E;
    constexpr intptr_t nSubtitleWindow = 0x1F;

    constexpr intptr_t nUiMouseEvent = 4;
}

static const auto& g = ForGame(engine::kBase, engine::kUO, engine::kBaseMP, engine::kUOMP);

// Multiplayer numbers the same calls lower, United Offensive's the same as the base game's. Everything
// below works in single player numbers; a call with no single player match comes through as -1.
static constexpr std::pair<intptr_t, intptr_t> aMultiplayerCalls[] =
{
    { engine::nRegisterShader, 0x30 }, { engine::nTextWidth, 0x34 }, { engine::nTextHeight, 0x35 },
    { engine::nDrawText, 0x36 }, { engine::nStretchPic, 0x49 }, { engine::nRotatedPic, 0x4B },
    { engine::nRotatedQuad, 0x4C }, { engine::nGetGlconfig, 0x4E }, { engine::nMessageWindow, 0x1A },
    { engine::nBoldWindow, 0x1B }, { engine::nMiniConsole, 0x1C }, { engine::nSubtitleWindow, 0x1D },
};

static intptr_t SinglePlayerCall(intptr_t nCall)
{
    if (!IsMultiplayer())
        return nCall;

    for (const auto& [nSingle, nMulti] : aMultiplayerCalls)
    {
        if (nMulti == nCall)
            return nSingle;
    }
    return -1;
}

static intptr_t GameCall(intptr_t nCall)
{
    if (!IsMultiplayer())
        return nCall;

    for (const auto& [nSingle, nMulti] : aMultiplayerCalls)
    {
        if (nSingle == nCall)
            return nMulti;
    }
    return -1;
}

// Xbox 360 hud.menu layout, pc values beside it. The 360 stretches its 640x480 layout over 16:9 and
// draws the compass and stance icon 1.2x taller. Here sizes stay uniform and each element keeps the
// 360's margin to the edge it hangs off; centred ones keep their offset from the centre.
struct HudLayout
{
    const char* szMenu;
    float fX;
    float fY;
    float fConsoleX;
    float fConsoleY;
    float fScale;
    const char* szTextItem;
    float fTextScale;
    float fConsoleTextScale;
};

static constexpr float fConsoleStretch = 4.0f / 3.0f;

// The compass disc ends 201/256 across its texture and is narrower round than stretched, so its
// neighbours close the gap.
static constexpr float fCompassSlack = 160.0f * (201.0f / 256.0f) * (1.0f - 1.2f / fConsoleStretch);

static constexpr HudLayout aHudLayout[] =
{
    { "Cursorhints", 300.0f, 325.0f, 300.0f, 280.0f, 1.0f, "", 0.21f, 0.3f },
    { "stance", 100.0f, 434.375f, 140.0f - fCompassSlack, 379.375f, 1.2f, "", 0.21f, 0.3f },
    { "tankstatus", 100.0f, 434.375f, 140.0f - fCompassSlack, 394.375f, 1.0f, nullptr, 0.0f, 0.0f },
    { "weaponinfo", 0.0f, 420.375f, -53.0f, 365.375f, 1.0f, "ammotex", 0.21f, 0.325f },
    { "Health", 488.0f, 460.0f, 435.0f, 405.0f, 1.0f, nullptr, 0.0f, 0.0f },
    { "Compass", -25.0f, 345.0f, 15.0f, 290.0f, 1.2f, nullptr, 0.0f, 0.0f },
};

// The 360 sets its compass needle 0.5 stretched right and 2 up of where the compass grows it to.
static constexpr float fConsoleNeedleX = 0.6f;
static constexpr float fConsoleNeedleY = -2.0f;

// Sizes cgame keeps as constants, by the instruction reading each one in the base game and United
// Offensive. The compass markers grow with the compass, the stance hint lines sit higher and further apart.
struct HudConstant
{
    uintptr_t nBase;
    uintptr_t nUO;
    float fStock;
    float fConsole;
};

static constexpr HudConstant aHudConstants[] =
{
    { 0x0D888, 0x0F1CE, 43.75f, 52.5f }, // objective marker radius
    { 0x0DE69, 0x0F7AE, 43.75f, 52.5f }, // tank marker radius
    { 0x1CDEC, 0x24414, 43.75f, 52.5f }, // friendly marker radius
    { 0x0D8C2, 0x0F208, 10.0f,  12.0f }, // objective marker size
    { 0x0DEA3, 0x0F7E8, 16.0f,  19.2f }, // tank marker size
    { 0x1CE3C, 0x24464, 32.0f,  32.4f }, // friendly marker size
    { 0x1C39F, 0x23904, 1.5f,   9.5f },  // stance hint raise
    { 0x1C46F, 0x239DE, 1.5f,   5.5f },  // stance hint line gap
};

static constexpr uintptr_t nConstantOperand = 2;

// 360 weapon strip 80 in from the right and 50 down, against 8 and 8, with no slot keys on the icons.
static constexpr float fConsoleStripX = 8.0f - 80.0f * fConsoleStretch;
static constexpr float fConsoleStripY = 42.0f;

// 360 centred message lines are 24 apart, against 16.
static constexpr int32_t nCentredLineHeight = 16;
static constexpr int32_t nConsoleCentredGap = 8;

// 360 message window at 50 stretched, 60 higher than the pc; subtitles at 142,365 against 135,425.
// Its hud element text is drawn 65 higher, which keeps the intro location lines off the subtitles.
static constexpr intptr_t nConsoleMessageX = 67;
static constexpr intptr_t nConsoleMessageRaise = 60;
static constexpr intptr_t nConsoleSubtitleX = 142;
static constexpr intptr_t nConsoleSubtitleY = 365;
static constexpr float fConsoleElementRaise = 65.0f;

// 360 objectives list at 79,70 against 20,150, tick box at 65, lines at 0.315 against 0.28.
static constexpr float fConsoleObjectiveX = 59.0f + 65.0f * (fConsoleStretch - 1.0f);
static constexpr float fConsoleObjectiveY = -80.0f;
static constexpr float fObjectiveScale = 0.28f;
static constexpr float fConsoleObjectiveScale = 0.315f;

static constexpr float fVirtualWidth = 640.0f;
static constexpr float fVirtualHeight = 480.0f;

static float fScreenWidth = 0.0f;
static float fScreenHeight = 0.0f;
static float fSpanWidth = 0.0f;
static float fEdge = 0.0f;

static uintptr_t nCgameBase = 0;

static int32_t nHudDepth = 0;
static bool bMenuPaint = false;
static bool bHudElements = false;
static bool bObjectives = false;
static bool bWeaponStrip = false;
static int32_t* pElement = nullptr;
static bool bTankHud = false;
static bool bTankHudSeen = false;
static int32_t nCrosshairDepth = 0;

static bool bConsoleHud = false;

// What cgame reads in place of aHudConstants.
static float aHudValues[std::size(aHudConstants)] = {};

static SafetyHookMid SetGL2DHook{};
static SafetyHookMid* pUiMainHook = nullptr;
static SafetyHookMid* pCrosshairBeginHook = nullptr;
static SafetyHookMid* pCrosshairEndHook = nullptr;
static SafetyHookInline CgameSyscallHook{};
static SafetyHookInline SwapBuffersHook{};
static SafetyHookInline* pMenuPaintHook = nullptr;
static SafetyHookInline* pHudElementsHook = nullptr;
static SafetyHookInline* pWeaponStripHook = nullptr;
// cgame is reloaded at a new base every vid_restart, and a hook that is destroyed writes its saved
// bytes back to the address it patched, which by then belongs to whatever the engine allocated in
// the freed range. These are abandoned instead of destroyed, a few bytes per resolution change.
static SafetyHookMid* pObjectivesBeginHook = nullptr;
static SafetyHookMid* pObjectivesEndHook = nullptr;
static SafetyHookMid* pScopeOverlayHook = nullptr;
static SafetyHookMid* pElementDrawHook = nullptr;
static SafetyHookMid* pCentredLineHook = nullptr;

static bool IsWide()
{
    return fEdge > 0.0f;
}

// Where the left edge of the screen sits in the 640x480 space, 0 at 4:3.
export float HudScreenLeft()
{
    return IsWide() ? -fEdge * fVirtualWidth / fScreenWidth : 0.0f;
}

static void SetScreen(float fWidth, float fHeight)
{
    if (fWidth <= 0.0f || fHeight <= 0.0f || (fWidth == fScreenWidth && fHeight == fScreenHeight))
        return;

    fScreenWidth = fWidth;
    fScreenHeight = fHeight;

    // The 640x480 space measured in framebuffer pixels once it keeps its own aspect.
    fSpanWidth = fWidth * fWidth / (fHeight * (fVirtualWidth / fVirtualHeight));
    fEdge = (fWidth * 3.0f > fHeight * 4.0f) ? (fSpanWidth - fWidth) * 0.5f : 0.0f;

    LogInfo("Hud: {:g}x{:g}, 2D span {:g}, edge {:g}", fWidth, fHeight, fSpanWidth, fEdge);
}

// Overlays cgame lays over the whole screen, the damage flash among them, are meant to reach the
// edges whatever the aspect is, so they are stretched even outside the hud.
static bool IsFullWidth(float fX, float fWidth)
{
    return fX <= 1.0f && fX + fWidth >= fScreenWidth - 1.0f;
}

// Which edge the element was written against, taken from where it sits in the 640 space. Anything
// crossing the centre is centred, anything covering the full width stays full width.
static void AdjustRect(float* pX, float* pWidth)
{
    const float fLeft = *pX;
    const float fRight = *pX + *pWidth;

    if (fLeft <= 1.0f && fRight >= fScreenWidth - 1.0f)
    {
        *pX = -fEdge;
        *pWidth = fSpanWidth;
    }
    else if (fRight <= fScreenWidth * 0.5f)
        *pX -= fEdge;
    else if (fLeft >= fScreenWidth * 0.5f)
        *pX += fEdge;
    else if (bMenuPaint)
    {
        // A long weapon name backdrop reaches over the centre yet still hangs off the ammo box.
        const float fOffset = (fLeft + fRight - fScreenWidth) * 0.5f;
        if (std::fabs(fOffset) > fScreenWidth * 0.05f)
            *pX += (fOffset < 0.0f) ? -fEdge : fEdge;
    }
}

static void AdjustQuad(float* pVerts)
{
    if (!pVerts)
        return;

    float fLeft = pVerts[0];
    float fRight = pVerts[0];

    for (int32_t i = 2; i < 8; i += 2)
    {
        if (pVerts[i] < fLeft)
            fLeft = pVerts[i];
        if (pVerts[i] > fRight)
            fRight = pVerts[i];
    }

    float fX = fLeft;
    float fWidth = fRight - fLeft;
    AdjustRect(&fX, &fWidth);

    for (int32_t i = 0; i < 8; i += 2)
        pVerts[i] += fX - fLeft;
}

// Text is handed over in 640 space and scaled by the engine. It is anchored on the edge it
// sits nearer, an unmeasured line counting from where it starts so a left aligned block stays a
// block, and text with equal margins is taken as centred. The width comes from the measurement
// cgame itself takes before it centres a string; measuring again here would run the string through
// the engine's own formatting buffer a second time and corrupt the text waiting to be drawn.
static intptr_t nMeasuredText = 0;
static intptr_t nMeasuredWidth = 0;

static void AdjustText(intptr_t* pArgs)
{
    const auto nWidth = (pArgs[6] && pArgs[6] == nMeasuredText) ? nMeasuredWidth : 0;

    auto* pX = reinterpret_cast<float*>(&pArgs[1]);
    const float fLeftMargin = *pX;
    const float fRightMargin = fVirtualWidth - (*pX + static_cast<float>(nWidth));

    if (std::fabs(fLeftMargin - fRightMargin) <= 2.0f)
        return;

    const float fShift = fEdge * fVirtualWidth / fScreenWidth;
    *pX += (fLeftMargin < fRightMargin) ? -fShift : fShift;
}

// The engine's own message windows take a whole number column in the 640 space.
static void AdjustWindow(intptr_t* pArgs)
{
    const auto nShift = static_cast<intptr_t>(fEdge * fVirtualWidth / fScreenWidth);
    const auto nHalf = static_cast<intptr_t>(fVirtualWidth * 0.5f);

    if (pArgs[1] < nHalf)
        pArgs[1] -= nShift;
    else if (pArgs[1] > nHalf)
        pArgs[1] += nShift;
}

// A weapon file number the engine multiplies the tick size by to pull the tick back in.
static float TickShrink()
{
    if (!nCgameBase)
        return 0.0f;

    const auto nState = *reinterpret_cast<uintptr_t*>(nCgameBase + g.nCgState);
    return nState ? *reinterpret_cast<float*>(nState + g.nTickShrink) : 0.0f;
}

// The engine sizes the gap with 640 / fov_x across and 480 / fov_y down, so it moves with the
// field of view, and fov_y follows the screen shape so it is wider than it is tall above 4:3. Both
// axes go on the stock fov instead: same spacing at every fov and aspect, stock look at stock fov.
// Multiplayer keeps cg_fov at the game's own 80.
static const float fStockFov = IsMultiplayer() ? 80.0f : 91.31f;

static float SpreadScale(bool bVertical)
{
    if (!nCgameBase || fScreenHeight <= 0.0f)
        return 1.0f;

    const auto nFov = bVertical ? g.nFovY : g.nFovX;
    const float fFov = *reinterpret_cast<float*>(nCgameBase + nFov);

    if (fFov <= 0.0f)
        return 1.0f;

    return bVertical ? (fScreenWidth * fFov) / (fScreenHeight * fStockFov) : fFov / fStockFov;
}

// Which way a tick's size pushes it. Up and left carry one extra 640x480 unit matching the texture's off centre line.
static float TickTerm(float fOffset, float fTick)
{
    if (std::fabs(fOffset) < 0.5f)
        return 0.0f;

    return (fOffset > 0.0f) ? fTick : -(fTick + 1.0f);
}

// The gap arrives in real pixels, already right at any resolution: the spread is an angle turned
// into 640x480 pixels, clamped, then scaled back out by vidWidth / 640. The tick's own size and the
// offsets that hang it off the end of the gap are still raw 640x480 numbers. Two spaces in one
// coordinate, so they are split: the gap only wants the squeeze the widened layer puts on x undone,
// the 640x480 part wants the full scale. RB_RotatedPic turns the quad's corners, so a tick on its
// side swaps extents.
static void AdjustCrosshair(intptr_t* pArgs, bool bRotated)
{
    auto* pFloat = reinterpret_cast<float*>(pArgs);

    const float fRatio = fSpanWidth / fScreenWidth;
    const float fPixels = fScreenHeight / fVirtualHeight;
    const float fSpan = fPixels * fRatio;

    const bool bOnSide = bRotated && std::fabs(std::fmod(std::fabs(pFloat[9]), 180.0f) - 90.0f) < 1.0f;

    const float fWidth = pFloat[3] * (bOnSide ? fPixels : fSpan);
    const float fHeight = pFloat[4] * (bOnSide ? fSpan : fPixels);

    const float fCentreX = fScreenWidth * 0.5f;
    const float fCentreY = fScreenHeight * 0.5f;

    const float fOffsetX = (pFloat[1] + pFloat[3] * 0.5f) - fCentreX;
    const float fOffsetY = (pFloat[2] + pFloat[4] * 0.5f) - fCentreY;

    const float fTick = bRotated ? pFloat[3] * (0.5f - TickShrink()) : 0.0f;
    const float fTickX = TickTerm(fOffsetX, fTick);
    const float fTickY = TickTerm(fOffsetY, fTick);

    // Only a tick pushed out by the spread carries a gap, the rest of the offset is view kick.
    const float fGapX = (fTickX != 0.0f) ? SpreadScale(false) : 1.0f;
    const float fGapY = (fTickY != 0.0f) ? SpreadScale(true) : 1.0f;

    const float fQuadX = fCentreX + (fOffsetX - fTickX) * fGapX * fRatio + fTickX * fSpan;
    const float fQuadY = fCentreY + (fOffsetY - fTickY) * fGapY + fTickY * fPixels;

    pFloat[1] = fQuadX - fWidth * 0.5f;
    pFloat[2] = fQuadY - fHeight * 0.5f;
    pFloat[3] = fWidth;
    pFloat[4] = fHeight;
}

static void SetGL2D_Hook(SafetyHookContext& ctx)
{
    auto* pOrtho = reinterpret_cast<double*>(ctx.esp);
    SetScreen(static_cast<float>(pOrtho[1]), static_cast<float>(pOrtho[2]));

    if (!IsWide())
        return;

    pOrtho[0] = -fEdge;
    pOrtho[1] = fScreenWidth + fEdge;
}

// Nothing draws outside the 4:3 box, so the strips keep whatever the last frame left in them,
// cursor trails and overlay notifications included. The back buffer is wiped as it comes back.
static BOOL WINAPI SwapBuffers_Hook(HDC hDC)
{
    const auto bResult = SwapBuffersHook.stdcall<BOOL>(hDC);

    if (IsWide())
    {
        const auto bScissor = glIsEnabled(GL_SCISSOR_TEST);
        if (bScissor)
            glDisable(GL_SCISSOR_TEST);

        glClearColor(0.0f, 0.0f, 0.0f, 1.0f);
        glClear(GL_COLOR_BUFFER_BIT);

        if (bScissor)
            glEnable(GL_SCISSOR_TEST);
    }

    return bResult;
}

// UI_MOUSE_EVENT adds raw pixel deltas to a cursor clamped to the 640x480 space, so the pointer
// crosses the menu in 640 pixels of mouse travel whatever the resolution is. Scaled to the box the
// menu is drawn in, it tracks the mouse one to one. The remainder is carried so slow movement is
// not rounded away.
static void UiMain_Hook(SafetyHookContext& ctx)
{
    auto* pStack = reinterpret_cast<intptr_t*>(ctx.esp);
    if (pStack[1] != engine::nUiMouseEvent || fScreenHeight <= 0.0f)
        return;

    static float fCarryX = 0.0f;
    static float fCarryY = 0.0f;

    const float fScale = fVirtualHeight / fScreenHeight;

    fCarryX += static_cast<float>(pStack[2]) * fScale;
    fCarryY += static_cast<float>(pStack[3]) * fScale;

    const auto nDeltaX = static_cast<intptr_t>(fCarryX);
    const auto nDeltaY = static_cast<intptr_t>(fCarryY);

    fCarryX -= static_cast<float>(nDeltaX);
    fCarryY -= static_cast<float>(nDeltaY);

    pStack[2] = nDeltaX;
    pStack[3] = nDeltaY;
}

// Only the hud.menu element list, the compass markers and the objectives list are anchored,
// picture and text alike, so an element and its backdrop always move together. Overlays like the
// sniper scope are one texture split into tiles drawn side by side, and moving a tile on its own
// tears the picture apart, so everything outside these keeps the centred 4:3 layout.
static void UpdatePosition(uintptr_t nMenu)
{
    const auto pUpdate = nCgameBase + g.nMenuUpdatePosition;

    if (g.bMenuInEcx)
    {
        __asm
        {
            mov ecx, nMenu
            call pUpdate
        }

        return;
    }

    __asm
    {
        push esi
        mov esi, nMenu
        call pUpdate
        pop esi
    }
}

static const HudLayout* FindLayout(uintptr_t nWindow)
{
    const auto* szName = *reinterpret_cast<const char**>(nWindow + engine::nWindowName);
    if (!szName)
        return nullptr;

    for (const auto& layout : aHudLayout)
        if (!std::strcmp(szName, layout.szMenu))
            return &layout;

    return nullptr;
}

static float Stretched(float fX, int32_t nSide)
{
    if (nSide < 0)
        return fX * fConsoleStretch;
    if (nSide > 0)
        return fVirtualWidth - (fVirtualWidth - fX) * fConsoleStretch;
    return fVirtualWidth * 0.5f + (fX - fVirtualWidth * 0.5f) * fConsoleStretch;
}

static int32_t Side(float fLeft, float fRight)
{
    if (fRight <= fVirtualWidth * 0.5f)
        return -1;
    if (fLeft >= fVirtualWidth * 0.5f)
        return 1;
    return 0;
}

// The horizontal span of the items on each side of the menu, indexed by side + 1.
struct SideSpans
{
    float fMin[3];
    float fMax[3];
};

static std::span<const uintptr_t> MenuItems(uintptr_t nMenu)
{
    const auto nItems = *reinterpret_cast<int32_t*>(nMenu + g.nMenuItemCount);
    const auto* pItems = reinterpret_cast<const uintptr_t*>(nMenu + g.nMenuItems);
    return { pItems, static_cast<size_t>((std::max)(nItems, 0)) };
}

static SideSpans MeasureEdges(uintptr_t nMenu)
{
    SideSpans spans{ { fVirtualWidth, fVirtualWidth, fVirtualWidth }, { 0.0f, 0.0f, 0.0f } };
    for (const auto nItem : MenuItems(nMenu))
    {
        if (!nItem)
            continue;

        const auto* pItem = reinterpret_cast<float*>(nItem);
        const auto nSide = Side(pItem[0], pItem[0] + pItem[2]) + 1;
        spans.fMin[nSide] = (std::min)(spans.fMin[nSide], pItem[0]);
        spans.fMax[nSide] = (std::max)(spans.fMax[nSide], pItem[0] + pItem[2]);
    }
    return spans;
}

// A centred item overlapping an edge group, like the weapon name beside the ammo box, rides with it.
static int32_t ItemSide(const float* pItem, const SideSpans& spans)
{
    const auto nSide = Side(pItem[0], pItem[0] + pItem[2]);
    if (nSide)
        return nSide;
    if (spans.fMax[2] > 0.0f && pItem[0] + pItem[2] > spans.fMin[2])
        return 1;
    if (spans.fMin[0] < fVirtualWidth && pItem[0] < spans.fMax[0])
        return -1;
    return 0;
}

// The centre group is measured again once the items riding with an edge are taken out of it.
static void MeasureCentre(uintptr_t nMenu, SideSpans& spans)
{
    spans.fMin[1] = fVirtualWidth;
    spans.fMax[1] = 0.0f;

    for (const auto nItem : MenuItems(nMenu))
    {
        if (!nItem)
            continue;

        const auto* pItem = reinterpret_cast<float*>(nItem);
        if (ItemSide(pItem, spans))
            continue;

        spans.fMin[1] = (std::min)(spans.fMin[1], pItem[0]);
        spans.fMax[1] = (std::max)(spans.fMax[1], pItem[0] + pItem[2]);
    }
}

// Items hanging off the same edge move together so a backdrop and its text stay stacked. The
// compass and the stance icon grow about their menu's own corner, the way the 360 grows them.
static void PlaceItems(uintptr_t nMenu, float fScale)
{
    const auto* pMenu = reinterpret_cast<float*>(nMenu);
    auto spans = MeasureEdges(nMenu);
    MeasureCentre(nMenu, spans);

    for (const auto nItem : MenuItems(nMenu))
    {
        if (!nItem)
            continue;

        auto* pItem = reinterpret_cast<float*>(nItem);
        const auto nSide = ItemSide(pItem, spans);

        float fAnchor = (spans.fMin[nSide + 1] + spans.fMax[nSide + 1]) * 0.5f;
        if (nSide < 0)
            fAnchor = spans.fMin[0];
        else if (nSide > 0)
            fAnchor = spans.fMax[2];

        pItem[0] = pMenu[0] + (pItem[0] - pMenu[0]) * fScale + Stretched(fAnchor, nSide) - fAnchor;
        pItem[1] = pMenu[1] + (pItem[1] - pMenu[1]) * fScale;
        pItem[2] *= fScale;
        pItem[3] *= fScale;

        const auto* szItem = *reinterpret_cast<const char**>(nItem + engine::nWindowName);
        if (szItem && !std::strcmp(szItem, "compassneedle"))
        {
            pItem[0] += fConsoleNeedleX;
            pItem[1] += fConsoleNeedleY;
        }
    }
}

// hudelem_t as int32 slots: type, x, y, fontScale, font, alignX, alignY, width at 12, height at 13.
// The 360 scripts place these apart from the pc ones. Pc values in, 360 values out, sizes uniform.
namespace hudelem
{
    constexpr size_t nType = 0;
    constexpr size_t nX = 1;
    constexpr size_t nY = 2;
    constexpr size_t nFontScale = 3;
    constexpr size_t nAlignX = 5;
    constexpr size_t nAlignY = 6;
    constexpr size_t nWidth = 12;
    constexpr size_t nHeight = 13;

    constexpr int32_t nTypeShader = 3;
    constexpr int32_t nAlignStart = 0;
    constexpr int32_t nAlignMiddle = 1;
    constexpr int32_t nAlignEnd = 2;

    // The two timer types and the two clock types.
    static bool IsTimer(int32_t nType) { return nType == 4 || nType == 5; }
    static bool IsClock(int32_t nType) { return nType == 8 || nType == 9; }
}

static const int32_t nTankBarX = static_cast<int32_t>(Stretched(575.0f, 1));
static const int32_t nTankIconX = 530 + nTankBarX - 575;
static const int32_t nFlakIconX = static_cast<int32_t>(Stretched(602.0f, 1)) - 32;
static const int32_t nClockX = static_cast<int32_t>(Stretched(44.0f, -1)) + 32;

static void ConsoleElement(int32_t* p)
{
    using namespace hudelem;

    const auto At = [&](int32_t nAtX, int32_t nAtY) { return p[nX] == nAtX && p[nY] == nAtY; };
    const auto Aligned = [&](int32_t nHorizontal, int32_t nVertical)
    {
        return p[nAlignX] == nHorizontal && p[nAlignY] == nVertical;
    };
    const bool bShader = p[nType] == nTypeShader;
    const bool bTimerLeft = IsTimer(p[nType]) && Aligned(nAlignStart, nAlignMiddle) && (p[nX] == 460 || p[nX] == 470);
    const bool bTankBar = bShader && Aligned(nAlignEnd, nAlignEnd) && (At(635, 450) || At(nTankBarX, 390));
    const bool bIconSize = p[nWidth] == 64 && p[nHeight] == 64;
    const bool bIconPlace = At(590, 420) || At(nTankIconX, 360) || At(nFlakIconX, 360);
    const bool bFireIcon = bShader && Aligned(nAlignMiddle, nAlignMiddle) && bIconSize && bIconPlace;

    // Mission timer, left at 460 or 470 against centred at 320,110 and 1.2 scale.
    if (bTimerLeft)
    {
        p[nAlignX] = nAlignMiddle;
        p[nX] = 320;
        p[nY] = 110;
        *reinterpret_cast<float*>(&p[nFontScale]) = 1.2f;
    }
    // Tank health bar, 635,450 against 575,390.
    else if (bTankBar)
    {
        p[nX] = nTankBarX;
        p[nY] = 390;
        bTankHudSeen = true;
    }
    // Fire ready icon, 590,420 against 530,360 beside the tank bar and 570,360 on a flak gun.
    else if (bFireIcon)
    {
        p[nX] = bTankHud ? nTankIconX : nFlakIconX;
        p[nY] = 360;
    }
    // Stopwatch at 36, the 360's setClock adds 40.
    else if (IsClock(p[nType]) && p[nX] == 36)
        p[nX] = nClockX;
}

static void ConsoleObjectives(intptr_t nCall, intptr_t* pArgs)
{
    auto* pFloat = reinterpret_cast<float*>(pArgs);

    switch (nCall)
    {
    case engine::nTextHeight:
        if (pFloat[2] == fObjectiveScale)
            pFloat[2] = fConsoleObjectiveScale;
        break;
    case engine::nDrawText:
        pFloat[1] += fConsoleObjectiveX;
        pFloat[2] += fConsoleObjectiveY;
        if (pFloat[4] == fObjectiveScale)
            pFloat[4] = fConsoleObjectiveScale;
        break;
    case engine::nStretchPic:
        pFloat[1] += fConsoleObjectiveX * fScreenWidth / fVirtualWidth;
        pFloat[2] += fConsoleObjectiveY * fScreenHeight / fVirtualHeight;
        break;
    }
}

static void ConsoleWeaponStrip(intptr_t nCall, intptr_t* pArgs)
{
    if (nCall != engine::nStretchPic)
        return;

    auto* pFloat = reinterpret_cast<float*>(pArgs);
    pFloat[1] += fEdge + fConsoleStripX * fScreenWidth / fVirtualWidth;
    pFloat[2] += fConsoleStripY * fScreenHeight / fVirtualHeight;
}

static void ApplyHudConstants()
{
    for (size_t i = 0; i < std::size(aHudConstants); ++i)
        aHudValues[i] = bConsoleHud ? aHudConstants[i].fConsole : aHudConstants[i].fStock;
}

static void ApplyHudLayout()
{
    // Multiplayer's hud menus are its own, laid out where it wants them.
    if (!g.nMenus)
        return;

    ApplyHudConstants();

    const auto nCount = *reinterpret_cast<int32_t*>(nCgameBase + g.nMenuCount);

    for (int32_t i = 0; i < nCount; ++i)
    {
        const auto nMenu = nCgameBase + g.nMenus + i * g.nMenuSize;
        const auto* pLayout = FindLayout(nMenu);
        if (!pLayout)
            continue;

        auto* pRect = reinterpret_cast<float*>(nMenu);
        pRect[0] = bConsoleHud ? pLayout->fConsoleX : pLayout->fX;
        pRect[1] = bConsoleHud ? pLayout->fConsoleY : pLayout->fY;

        UpdatePosition(nMenu);

        if (bConsoleHud)
            PlaceItems(nMenu, pLayout->fScale);

        if (!pLayout->szTextItem)
            continue;

        const auto fTextScale = bConsoleHud ? pLayout->fConsoleTextScale : pLayout->fTextScale;
        for (const auto nItem : MenuItems(nMenu))
        {
            if (!nItem)
                continue;

            const auto* szItem = *reinterpret_cast<const char**>(nItem + engine::nWindowName);
            if (*pLayout->szTextItem && (!szItem || std::strcmp(szItem, pLayout->szTextItem)))
                continue;

            *reinterpret_cast<float*>(nItem + g.nItemTextScale) = fTextScale;
        }
    }
}

static void MenuPaint_Hook()
{
    ApplyHudLayout();

    ++nHudDepth;
    bMenuPaint = true;
    pMenuPaintHook->ccall<void>();
    bMenuPaint = false;
    --nHudDepth;
}

static void HudElements_Hook()
{
    ++nHudDepth;
    bHudElements = true;
    bTankHudSeen = false;
    pHudElementsHook->ccall<void>();
    bTankHud = bTankHudSeen;
    pElement = nullptr;
    bHudElements = false;
    --nHudDepth;
}

static void WeaponStrip_Hook()
{
    bWeaponStrip = true;
    pWeaponStripHook->ccall<void>();
    bWeaponStrip = false;
}

static void CentredLine_Hook(SafetyHookContext& ctx)
{
    if (bConsoleHud && *reinterpret_cast<int32_t*>(ctx.esp + g.nCentredHeight) == nCentredLineHeight)
        ctx.ecx -= nConsoleCentredGap;
}

static void ElementDraw_Hook(SafetyHookContext& ctx)
{
    pElement = reinterpret_cast<int32_t*>(g.bElementInEcx ? ctx.ecx : ctx.esi);

    if (bConsoleHud)
        ConsoleElement(pElement);
}

static void HudBegin_Hook(SafetyHookContext&)
{
    ++nHudDepth;
    bObjectives = true;
}

static void HudEnd_Hook(SafetyHookContext&)
{
    bObjectives = false;

    if (nHudDepth > 0)
        --nHudDepth;
}

static void CrosshairBegin_Hook(SafetyHookContext&)
{
    ++nCrosshairDepth;
}

static void CrosshairEnd_Hook(SafetyHookContext&)
{
    if (nCrosshairDepth > 0)
        --nCrosshairDepth;
}

// A centred element draws label and value apart, anchoring each would pull them apart.
static bool IsCentredElement()
{
    return pElement && pElement[hudelem::nAlignX] == hudelem::nAlignMiddle && pElement[hudelem::nX] == 320;
}

static void ConsoleMessageWindow(intptr_t* pArgs)
{
    pArgs[1] = nConsoleMessageX;
    pArgs[2] -= nConsoleMessageRaise;
}

// Pushes the hud back out to the screen edges once the 2D layer is wider than 4:3.
static void AdjustWide(intptr_t nCall, intptr_t* pArgs)
{
    auto* pFloat = reinterpret_cast<float*>(pArgs);

    switch (nCall)
    {
    case engine::nStretchPic:
    case engine::nRotatedPic:
        if (nHudDepth || IsFullWidth(pFloat[1], pFloat[3]))
            AdjustRect(&pFloat[1], &pFloat[3]);
        break;
    case engine::nRotatedQuad:
        if (nHudDepth)
            AdjustQuad(reinterpret_cast<float*>(pArgs[1]));
        break;
    case engine::nDrawText:
        if (nHudDepth && !IsCentredElement())
            AdjustText(pArgs);
        break;
    case engine::nMessageWindow:
        if (bConsoleHud)
            ConsoleMessageWindow(pArgs);
        AdjustWindow(pArgs);
        break;
    case engine::nBoldWindow:
    case engine::nMiniConsole:
        AdjustWindow(pArgs);
        break;
    }
}

static void AdjustArgs(intptr_t nCall, intptr_t* pArgs)
{
    // The crosshair is fixed at 4:3 as well, where there is no widening to undo but the fov still is.
    const bool bPicture = nCall == engine::nStretchPic || nCall == engine::nRotatedPic;
    const bool bCrosshair = nCrosshairDepth && fScreenHeight > 0.0f && bPicture;

    if (bConsoleHud && bObjectives)
        ConsoleObjectives(nCall, pArgs);

    if (bConsoleHud && bWeaponStrip)
        ConsoleWeaponStrip(nCall, pArgs);

    if (bCrosshair)
        AdjustCrosshair(pArgs, nCall == engine::nRotatedPic);
    else if (IsWide())
        AdjustWide(nCall, pArgs);
    else if (bConsoleHud && nCall == engine::nMessageWindow)
        ConsoleMessageWindow(pArgs);

    if (bConsoleHud && nCall == engine::nSubtitleWindow)
    {
        pArgs[1] = nConsoleSubtitleX;
        pArgs[2] = nConsoleSubtitleY;
    }

    if (bConsoleHud && bHudElements && nCall == engine::nDrawText)
        reinterpret_cast<float*>(pArgs)[2] -= fConsoleElementRaise;
}

static void LatchResult(intptr_t nCall, const intptr_t* pArgs, intptr_t nResult)
{
    if (nCall == engine::nTextWidth)
    {
        nMeasuredText = pArgs[1];
        nMeasuredWidth = nResult;
    }

    // cgame asks for glconfig in CG_Init, ahead of anything it draws and again after a vid_restart.
    if (nCall == engine::nGetGlconfig && pArgs[1])
    {
        const auto nConfig = static_cast<uintptr_t>(pArgs[1]);
        const auto nWidth = *reinterpret_cast<int32_t*>(nConfig + engine::nGlconfigWidth);
        const auto nHeight = *reinterpret_cast<int32_t*>(nConfig + engine::nGlconfigHeight);
        SetScreen(static_cast<float>(nWidth), static_cast<float>(nHeight));
    }
}

static intptr_t __cdecl CgameSyscall_Hook(intptr_t* pArgs)
{
    const auto nCall = pArgs ? SinglePlayerCall(pArgs[0]) : -1;

    // The slot keys, which the 360 leaves out.
    if (bConsoleHud && bWeaponStrip && nCall == engine::nDrawText)
        return 0;

    if (pArgs)
        AdjustArgs(nCall, pArgs);

    const auto nResult = CgameSyscallHook.ccall<intptr_t>(pArgs);

    if (pArgs)
        LatchResult(nCall, pArgs, nResult);

    return nResult;
}

// Con_RestoreWindow memcpys the saved cells over the front of the row and leaves the rest of it
// alone, so a message restored after a resolution change is drawn with the tail of whatever the
// wider row still holds. The row is cleared first, exactly as Con_Linefeed would.
static SafetyHookMid* pRestoreLineHook = nullptr;

static void RestoreLine_Hook(SafetyHookContext& ctx)
{
    auto* pRow = *reinterpret_cast<uint16_t**>(ctx.esp);
    const auto nWidth = *reinterpret_cast<int32_t*>(g.nLineWidth);

    if (!pRow || nWidth <= 0 || nWidth > 4096)
        return;

    for (int32_t i = 0; i < nWidth; ++i)
        pRow[i] = 0x0720;
}

// The blur quad is written in raw pixels, so the widened 2D space lays it across three quarters of
// the screen and the strip either side keeps whatever the capture left there. Stretched to the span
// it covers the screen again.
static SafetyHookMid* pBlurDrawHook = nullptr;

static void BlurDraw_Hook(SafetyHookContext& ctx)
{
    if (!IsWide())
        return;

    auto* pArgs = reinterpret_cast<float*>(ctx.esp);
    pArgs[0] = -fEdge;
    pArgs[2] = fSpanWidth;
}

static void FillSides(intptr_t nShader)
{
    for (const float fX : { -fEdge, fScreenWidth })
    {
        const float aRect[] = { fX, 0.0f, fEdge, fScreenHeight, 0.0f, 0.0f, 0.0f, 1.0f };
        intptr_t aArgs[10] = { GameCall(engine::nStretchPic) };
        std::memcpy(&aArgs[1], aRect, sizeof(aRect));
        aArgs[9] = nShader;
        CgameSyscallHook.ccall<intptr_t>(aArgs);
    }
}

// The scope only fills the 4:3 box, so the strips past it get the same edge texel the game fills with.
static void ScopeOverlay_Hook(SafetyHookContext& ctx)
{
    if (!IsWide())
        return;

    FillSides(reinterpret_cast<intptr_t*>(ctx.esp)[8]);
}

// A full 4:3 menu picture leaves the game showing either side of it, so the strips go black with it.
static SafetyHookMid* pUiStretchPicHook = nullptr;

static void UiStretchPic_Hook(SafetyHookContext& ctx)
{
    const auto* pPic = reinterpret_cast<float*>(ctx.esp);

    const bool bFromCorner = pPic[0] <= 1.0f && pPic[1] <= 1.0f;
    const bool bFullScreen = pPic[2] >= fScreenWidth - 1.0f && pPic[3] >= fScreenHeight - 1.0f;
    if (!IsWide() || !bFromCorner || !bFullScreen)
        return;

    intptr_t aArgs[] = { GameCall(engine::nRegisterShader), reinterpret_cast<intptr_t>("black"), 5 };
    FillSides(CgameSyscallHook.ccall<intptr_t>(aArgs));
}

// Hooks in the reloaded dlls are abandoned rather than destroyed, see above.
static SafetyHookMid* NewMidHook(uintptr_t nAddress, safetyhook::MidHookFn fn)
{
    return new SafetyHookMid(safetyhook::create_mid(reinterpret_cast<void*>(nAddress), fn));
}

template<class T>
static SafetyHookInline* NewInlineHook(uintptr_t nAddress, T fn)
{
    return new SafetyHookInline(safetyhook::create_inline(reinterpret_cast<void*>(nAddress), fn));
}

static bool EngineReady()
{
    if (!Matches(g.nSetGL2DOrtho, engine::bSetGL2DOrtho, sizeof(engine::bSetGL2DOrtho)))
        return false;
    return Matches(g.nCgameSyscall, engine::bCgameSyscall, sizeof(engine::bCgameSyscall));
}

static void InstallHooks()
{
    if (!WaitUntil(EngineReady))
        return LogWarn("Hud: RB_SetGL2D or CL_CgameSystemCalls never appeared");

    SetGL2DHook = safetyhook::create_mid(reinterpret_cast<void*>(g.nSetGL2DOrtho), SetGL2D_Hook);
    CgameSyscallHook = safetyhook::create_inline(reinterpret_cast<void*>(g.nCgameSyscall), CgameSyscall_Hook);

    if (Matches(g.nBlurCheck, engine::bBlurDraw, sizeof(engine::bBlurDraw)))
        pBlurDrawHook = NewMidHook(g.nBlurDraw, BlurDraw_Hook);
    else
        LogWarn("Hud: shellshock blur draw not found");

    if (g.nRestoreLine && Matches(g.nRestoreCheck, g.bRestoreLine, sizeof(g.bRestoreLine)))
        pRestoreLineHook = NewMidHook(g.nRestoreLine, RestoreLine_Hook);
    else if (g.nRestoreLine)
        LogWarn("Hud: message restore not found");

    if (Matches(g.nUiStretchPic - 3, g.bUiStretchPic, sizeof(g.bUiStretchPic)))
        pUiStretchPicHook = NewMidHook(g.nUiStretchPic, UiStretchPic_Hook);
    else
        LogWarn("Hud: ui picture draw not found");

    if (g.nCentredLine && Matches(g.nCentredLine, g.bCentredLine, sizeof(g.bCentredLine)))
        pCentredLineHook = NewMidHook(g.nCentredLine, CentredLine_Hook);
    else if (g.nCentredLine)
        LogWarn("Hud: centred message line not found");

    LogInfo("Hud: hooks {} {}", SetGL2DHook.enabled(), CgameSyscallHook.enabled());
}

static bool CgameMatches(uintptr_t nBase)
{
    if (!Matches(nBase + g.nMenuPaintAll + engine::nMenuPaintAllCheck, g.bMenuPaintAll, sizeof(g.bMenuPaintAll)))
        return false;
    if (!Matches(nBase + g.nHudElements + g.nHudElementsCheck, g.bHudElements, sizeof(g.bHudElements)))
        return false;
    if (!Matches(nBase + g.nCrosshairBegin, g.bCrosshairBegin, sizeof(g.bCrosshairBegin)))
        return false;
    if (!Matches(nBase + g.nCrosshairEnd, g.bCrosshairEnd, sizeof(g.bCrosshairEnd)))
        return false;

    // The rest is single player only.
    if (!g.nObjectivesBegin)
        return true;
    if (!Matches(nBase + g.nObjectivesBegin, engine::bObjectivesBegin, sizeof(engine::bObjectivesBegin)))
        return false;
    if (!Matches(nBase + g.nObjectivesEnd, engine::bObjectivesEnd, sizeof(engine::bObjectivesEnd)))
        return false;
    return Matches(nBase + g.nMenuUpdatePosition, g.bMenuUpdatePosition, sizeof(g.bMenuUpdatePosition));
}

// Points each instruction at aHudValues, in place of the constant it shares with unrelated code.
static void HookHudConstants(uintptr_t nBase)
{
    ApplyHudConstants();

    for (size_t i = 0; i < std::size(aHudConstants); ++i)
    {
        const auto& constant = aHudConstants[i];
        const auto nRead = nBase + (IsUnitedOffensive() ? constant.nUO : constant.nBase);
        auto** ppValue = reinterpret_cast<float**>(nRead + nConstantOperand);
        if (*reinterpret_cast<uint8_t*>(nRead) == 0xD8 && **ppValue == constant.fStock)
            injector::WriteMemory<float*>(ppValue, &aHudValues[i], true);
        else
            LogWarn("Hud: size {} at {:#x} not found", i, nRead);
    }
}

// cgame is reloaded per map and per vid_restart, each time at a new base.
static void HookCgame()
{
    const auto nBase = reinterpret_cast<uintptr_t>(GetModuleHandleW(CgameDll()));
    if (!nBase)
        return LogWarn("Hud: cgame not loaded");

    if (!CgameMatches(nBase))
        return LogWarn("Hud: cgame signatures not found");

    nCgameBase = nBase;

    if (Matches(nBase + g.nScopeOverlay, g.bScopeOverlay, sizeof(g.bScopeOverlay)))
        pScopeOverlayHook = NewMidHook(nBase + g.nScopeOverlay, ScopeOverlay_Hook);
    else
        LogWarn("Hud: scope overlay not found");

    if (Matches(nBase + g.nElementDraw, engine::bElementDraw, sizeof(engine::bElementDraw)))
        pElementDrawHook = NewMidHook(nBase + g.nElementDraw, ElementDraw_Hook);
    else
        LogWarn("Hud: element draw not found");

    nHudDepth = 0;
    nCrosshairDepth = 0;
    bObjectives = false;
    bWeaponStrip = false;
    pElement = nullptr;

    pMenuPaintHook = NewInlineHook(nBase + g.nMenuPaintAll, MenuPaint_Hook);
    pHudElementsHook = NewInlineHook(nBase + g.nHudElements, HudElements_Hook);
    pCrosshairBeginHook = NewMidHook(nBase + g.nCrosshairBegin, CrosshairBegin_Hook);
    pCrosshairEndHook = NewMidHook(nBase + g.nCrosshairEnd, CrosshairEnd_Hook);

    if (g.nObjectivesBegin)
    {
        pObjectivesBeginHook = NewMidHook(nBase + g.nObjectivesBegin, HudBegin_Hook);
        pObjectivesEndHook = NewMidHook(nBase + g.nObjectivesEnd, HudEnd_Hook);
        LogInfo("Hud: objectives hooks {} {}", pObjectivesBeginHook->enabled(), pObjectivesEndHook->enabled());
        HookHudConstants(nBase);
    }

    if (g.nWeaponStrip && Matches(nBase + g.nWeaponStrip, g.bWeaponStrip, sizeof(g.bWeaponStrip)))
        pWeaponStripHook = NewInlineHook(nBase + g.nWeaponStrip, WeaponStrip_Hook);
    else if (g.nWeaponStrip)
        LogWarn("Hud: weapon strip not found");

    LogInfo("Hud: cgame hooks {} {} {} {} at base {:#x}, console hud {}", pMenuPaintHook->enabled(),
        pHudElementsHook->enabled(), pCrosshairBeginHook->enabled(), pCrosshairEndHook->enabled(), nBase, bConsoleHud);
}

// The ui dll is unloaded and reloaded at a new base over and over, so this hook is abandoned rather
// than destroyed, same as the cgame ones.
static void HookUi()
{
    const auto hUi = GetModuleHandleW(UiDll());
    const auto pMain = hUi ? GetProcAddress(hUi, "vmMain") : nullptr;

    if (!pMain)
        return LogWarn("Hud: ui vmMain not found");

    pUiMainHook = NewMidHook(reinterpret_cast<uintptr_t>(pMain), UiMain_Hook);
    LogInfo("Hud: ui mouse hook {}", pUiMainHook->enabled());
}

class HudFixes
{
public:
    HudFixes()
    {
        PavlovFix::onInitEvent() += []()
        {
            // The 360 layout is the single player hud's.
            if (!IsMultiplayer())
                BindBool(bConsoleHud, PREF_CONSOLEHUD);

            std::thread(InstallHooks).detach();

            if (const auto pSwap = GetProcAddress(GetModuleHandleW(L"gdi32.dll"), "SwapBuffers"))
                SwapBuffersHook = safetyhook::create_inline(reinterpret_cast<void*>(pSwap), SwapBuffers_Hook);

            CallbackHandler::RegisterCallback(CgameDll(), HookCgame);
            CallbackHandler::RegisterCallback(UiDll(), HookUi);
        };
    }
} HudFixes;
