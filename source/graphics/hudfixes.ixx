module;

#include <common.hxx>
#include <gl/GL.h>
#include <cstring>
#include <cmath>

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
    // sub esp,10 / fstp [esp+8] / fild vidWidth / fstp [esp] / push 0 / push 0 / call glOrtho, in
    // RB_SetGL2D. Hooked on the call, where esp holds the six doubles.
    constexpr uintptr_t nSetGL2DOrtho = 0x004CCC87;
    constexpr uint8_t bSetGL2DOrtho[] = { 0xFF, 0x15 };

    // switch (*args): CL_CgameSystemCalls, every 2D coordinate cgame hands the renderer.
    constexpr uintptr_t nCgameSyscall = 0x00401A50;
    constexpr uint8_t bCgameSyscall[] = { 0x55, 0x8B, 0xEC, 0x83, 0xE4, 0xF8 };

    constexpr intptr_t nTextWidth     = 0x35;
    constexpr intptr_t nDrawText      = 0x37;
    constexpr intptr_t nStretchPic    = 0x4B;
    constexpr intptr_t nRotatedPic    = 0x4D;
    constexpr intptr_t nRotatedQuad   = 0x4E;
    constexpr intptr_t nGetGlconfig   = 0x50;

    // The pointer cgame keeps its own state behind, how far a tick is pulled back in, and the
    // refdef fov the spread is measured against.
    constexpr uintptr_t nCgState = 0x125668;
    constexpr uintptr_t nFovX = 0x125734;
    constexpr uintptr_t nFovY = 0x125738;
    constexpr uintptr_t nTickShrink = 0x264;

    constexpr uintptr_t nGlconfigWidth  = 0x84;
    constexpr uintptr_t nGlconfigHeight = 0x88;

    constexpr intptr_t nMessageWindow = 0x1C;
    constexpr intptr_t nBoldWindow    = 0x1D;
    constexpr intptr_t nMiniConsole   = 0x1E;
    constexpr intptr_t nSubtitleWindow = 0x1F;

    constexpr intptr_t nUiMouseEvent = 4;

    // The message window restore copies only the saved line width into a grid row, so a row that
    // is now wider keeps whatever was printed there before. Cleared here the way a linefeed does.
    constexpr uintptr_t nRestoreLine = 0x00408EB0;
    constexpr uintptr_t nRestoreCheck = 0x00408EA8;
    constexpr uint8_t bRestoreLine[] = { 0x8D, 0x14, 0x55, 0xA4, 0x35, 0x40, 0x01, 0x52 };

    constexpr uintptr_t nLineWidth = 0x014235B4;

    // The shellshock blur, command 10 of the backend list. It lays the captured framebuffer back
    // over 0,0 to vidWidth,vidHeight in raw pixels, which the widened 2D space then shrinks.
    constexpr uintptr_t nBlurDraw = 0x004CE71A;
    constexpr uintptr_t nBlurCheck = 0x004CE716;
    constexpr uint8_t bBlurDraw[] = { 0x6A, 0x00, 0x6A, 0x00, 0xE8 };

    // Offsets into cgamex86, which is reloaded at a different base every vid_restart.
    // Menu_PaintAll paints hud.menu, CG_DrawObjectivePointers the compass markers riding on it,
    // and CG_DrawMissionObjectives the objectives list. Only draws inside these are edge anchored.
    constexpr uintptr_t nMenuPaintAll = 0x3D3E0;
    constexpr uint8_t bMenuPaintAll[] = { 0x83, 0xEC, 0x10, 0x85, 0xC0, 0x74, 0x0C };
    constexpr uintptr_t nMenuPaintAllCheck = 5;

    constexpr uintptr_t nHudElements = 0x186F0;
    constexpr uint8_t bHudElements[] = { 0x81, 0xEC, 0x00, 0x04, 0x00, 0x00 };
    constexpr uintptr_t nHudElementsCheck = 5;

    // Takes its argument in eax, so it is bracketed rather than wrapped.
    constexpr uintptr_t nObjectivesBegin = 0x1F570;
    constexpr uint8_t bObjectivesBegin[] = { 0x83, 0xEC, 0x74, 0x53, 0x56, 0x57 };

    constexpr uintptr_t nObjectivesEnd = 0x1F88A;
    constexpr uint8_t bObjectivesEnd[] = { 0x5F, 0x5E, 0x5B, 0x83, 0xC4, 0x74, 0xC3 };

    // Past every early out, so the ironsight reticle and the letterbox bars stay outside.
    constexpr uintptr_t nCrosshairBegin = 0x100BE;
    constexpr uint8_t bCrosshairBegin[] = { 0x8D, 0x74, 0x24, 0x34, 0x8D, 0x7C, 0x24, 0x30 };

    // The closing setcolor, which every path that drew anything reaches.
    constexpr uintptr_t nCrosshairEnd = 0x1064C;
    constexpr uint8_t bCrosshairEnd[] = { 0x6A, 0x00, 0x6A, 0x4A, 0xFF, 0x15 };

    // Menu_Paint, menu in ecx, and Menu_UpdatePosition, menu in esi.
    constexpr uintptr_t nMenuPaint = 0x3B710;
    constexpr uint8_t bMenuPaint[] = { 0x83, 0xEC, 0x10, 0x56, 0x8B, 0xF1, 0x85, 0xF6 };
    constexpr uintptr_t nMenuUpdatePosition = 0x34670;
    constexpr uint8_t bMenuUpdatePosition[] = { 0x83, 0xEC, 0x08, 0x85, 0xF6, 0x74, 0x6A };

    constexpr uintptr_t nMenus = 0x246380;
    constexpr uintptr_t nMenuCount = 0xCEB20;
    constexpr uintptr_t nMenuSize = 0x910;
    constexpr uintptr_t nMenuItemCount = 0xC0;
    constexpr uintptr_t nMenuItems = 0x510;
    constexpr uintptr_t nWindowName = 0x20;
    constexpr uintptr_t nItemTextScale = 0xE0;

    // cg_hudCompassSize value, which every compass ownerdraw scales by.
    constexpr uintptr_t nCompassSize = 0x12A948;
}

// Xbox 360 hud.menu layout, pc values beside it. The 360 stretches its 640x480 layout over 16:9 and
// draws the compass and stance icon 1.2x taller. Here sizes stay uniform and each element keeps the
// 360's margin to the edge it hangs off; centred ones keep their offset from the centre.
struct HudLayout
{
    const char* szMenu;
    float fX, fY;
    float fConsoleX, fConsoleY;
    float fScale;
    const char* szTextItem;
    float fTextScale, fConsoleTextScale;
};

static constexpr float fConsoleCompassScale = 1.2f;

static constexpr HudLayout aHudLayout[] =
{
    { "Cursorhints", 300.0f, 325.0f, 300.0f, 280.0f, 1.0f, "", 0.21f, 0.3f },
    { "stance", 100.0f, 434.375f, 140.0f, 379.375f, 1.2f, "", 0.21f, 0.3f },
    { "tankstatus", 100.0f, 434.375f, 140.0f, 394.375f, 1.0f, nullptr, 0.0f, 0.0f },
    { "weaponinfo", 0.0f, 420.375f, -53.0f, 365.375f, 1.0f, "ammotex", 0.21f, 0.325f },
    { "Health", 488.0f, 460.0f, 435.0f, 405.0f, 1.0f, nullptr, 0.0f, 0.0f },
    { "Compass", -25.0f, 345.0f, 15.0f, 290.0f, 1.0f, nullptr, 0.0f, 0.0f },
};

static constexpr float fConsoleStretch = 4.0f / 3.0f;

// cg_hudCompassSize scales the compass about this point.
static constexpr float fCompassAnchorX = -25.0f;
static constexpr float fCompassAnchorY = 345.0f;
static constexpr float fCompassSizeUnits = 160.0f;

// 360 message window at 50 stretched, 60 higher than the pc; subtitles at 142,365 against 135,425.
static constexpr intptr_t nConsoleMessageX = 67;
static constexpr intptr_t nConsoleMessageRaise = 60;
static constexpr intptr_t nConsoleSubtitleX = 142;
static constexpr intptr_t nConsoleSubtitleY = 365;

static constexpr float fVirtualWidth = 640.0f;
static constexpr float fVirtualHeight = 480.0f;

static float fScreenWidth = 0.0f;
static float fScreenHeight = 0.0f;
static float fSpanWidth = 0.0f;
static float fEdge = 0.0f;

static uintptr_t nCgameBase = 0;

static int32_t nHudDepth = 0;
static int32_t nCrosshairDepth = 0;

static bool bConsoleHud = false;
static float fCompassSize = 1.0f;


static SafetyHookMid SetGL2DHook{};
static SafetyHookMid* pUiMainHook = nullptr;
static SafetyHookMid* pCrosshairBeginHook = nullptr;
static SafetyHookMid* pCrosshairEndHook = nullptr;
static SafetyHookInline CgameSyscallHook{};
static SafetyHookInline SwapBuffersHook{};
static SafetyHookInline* pMenuPaintHook = nullptr;
static SafetyHookInline* pHudElementsHook = nullptr;
// cgame is reloaded at a new base every vid_restart, and a hook that is destroyed writes its saved
// bytes back to the address it patched, which by then belongs to whatever the engine allocated in
// the freed range. These are abandoned instead of destroyed, a few bytes per resolution change.
static SafetyHookMid* pObjectivesBeginHook = nullptr;
static SafetyHookMid* pObjectivesEndHook = nullptr;
static SafetyHookMid* pMenuEntryHook = nullptr;

static bool IsWide()
{
    return fEdge > 0.0f;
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

// Text is handed over in 640 space and scaled by the engine. It is anchored on where it starts
// rather than on how far it reaches, so a left aligned block stays a block whatever each line
// measures, and text with equal margins is taken as centred. The width comes from the measurement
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
    *pX += (*pX < fVirtualWidth * 0.5f) ? -fShift : fShift;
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

    const auto nState = *reinterpret_cast<uintptr_t*>(nCgameBase + engine::nCgState);
    return nState ? *reinterpret_cast<float*>(nState + engine::nTickShrink) : 0.0f;
}

// The engine sizes the gap with 640 / fov_x across and 480 / fov_y down, so it moves with the
// field of view, and fov_y follows the screen shape so it is wider than it is tall above 4:3. Both
// axes go on the stock fov instead: same spacing at every fov and aspect, stock look at stock fov.
static constexpr float fStockFov = 91.31f;

static float SpreadScale(bool bVertical)
{
    if (!nCgameBase || fScreenHeight <= 0.0f)
        return 1.0f;

    const auto nFov = bVertical ? engine::nFovY : engine::nFovX;
    const float fFov = *reinterpret_cast<float*>(nCgameBase + nFov);

    if (fFov <= 0.0f)
        return 1.0f;

    return bVertical ? (fScreenWidth * fFov) / (fScreenHeight * fStockFov) : fFov / fStockFov;
}

// Which side of the centre a tick sits on, and so which way its own size pushes it. The engine's
// extra unit of 640x480 pixel alignment rides into the gap, a third of a pixel at 4K.
static float TickTerm(float fOffset, float fTick)
{
    if (std::fabs(fOffset) < 0.5f)
        return 0.0f;

    return (fOffset > 0.0f) ? fTick : -fTick;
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
    const auto pUpdate = nCgameBase + engine::nMenuUpdatePosition;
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

// The compass is moved as one piece, its origin solved back through the size scale.
static void PlaceCompass(float* pRect)
{
    const float fSize = fCompassSize * fConsoleCompassScale;
    const float fLeft = Stretched(pRect[0], -1);

    pRect[0] = (fLeft - fCompassAnchorX) / fSize + fCompassAnchorX;
    pRect[1] = (pRect[1] - fCompassAnchorY + (fSize - 1.0f) * fCompassSizeUnits) / fSize + fCompassAnchorY;
}

// Items hanging off the same edge move together so a backdrop and its text stay stacked.
static void PlaceItems(uintptr_t nMenu, float fScale)
{
    const auto nItems = *reinterpret_cast<int32_t*>(nMenu + engine::nMenuItemCount);
    const auto* pItems = reinterpret_cast<uintptr_t*>(nMenu + engine::nMenuItems);

    float fMin[3] = { fVirtualWidth, fVirtualWidth, fVirtualWidth };
    float fMax[3] = { 0.0f, 0.0f, 0.0f };

    for (int32_t j = 0; j < nItems; ++j)
    {
        if (!pItems[j])
            continue;

        const auto* pItem = reinterpret_cast<float*>(pItems[j]);
        const auto nSide = Side(pItem[0], pItem[0] + pItem[2]) + 1;
        fMin[nSide] = (std::min)(fMin[nSide], pItem[0]);
        fMax[nSide] = (std::max)(fMax[nSide], pItem[0] + pItem[2]);
    }

    for (int32_t j = 0; j < nItems; ++j)
    {
        if (!pItems[j])
            continue;

        auto* pItem = reinterpret_cast<float*>(pItems[j]);
        const auto nSide = Side(pItem[0], pItem[0] + pItem[2]);

        float fAnchor = (fMin[nSide + 1] + fMax[nSide + 1]) * 0.5f;
        if (nSide < 0)
            fAnchor = fMin[0];
        else if (nSide > 0)
            fAnchor = fMax[2];

        const float fGrow = pItem[2] * (fScale - 1.0f);
        pItem[0] += Stretched(fAnchor, nSide) - fAnchor - fGrow * (nSide + 1) * 0.5f;
        pItem[2] *= fScale;
        pItem[3] *= fScale;
    }
}

static void ApplyHudLayout()
{
    const auto nCount = *reinterpret_cast<int32_t*>(nCgameBase + engine::nMenuCount);

    for (int32_t i = 0; i < nCount; ++i)
    {
        const auto nMenu = nCgameBase + engine::nMenus + i * engine::nMenuSize;
        const auto* pLayout = FindLayout(nMenu);
        if (!pLayout)
            continue;

        const bool bCompass = !std::strcmp(pLayout->szMenu, "Compass");

        auto* pRect = reinterpret_cast<float*>(nMenu);
        pRect[0] = bConsoleHud ? pLayout->fConsoleX : pLayout->fX;
        pRect[1] = bConsoleHud ? pLayout->fConsoleY : pLayout->fY;

        if (bConsoleHud && bCompass)
            PlaceCompass(pRect);

        UpdatePosition(nMenu);

        if (bConsoleHud && !bCompass)
            PlaceItems(nMenu, pLayout->fScale);

        if (!pLayout->szTextItem)
            continue;

        const auto nItems = *reinterpret_cast<int32_t*>(nMenu + engine::nMenuItemCount);
        const auto* pItems = reinterpret_cast<uintptr_t*>(nMenu + engine::nMenuItems);

        for (int32_t j = 0; j < nItems; ++j)
        {
            if (!pItems[j])
                continue;

            const auto* szItem = *reinterpret_cast<const char**>(pItems[j] + engine::nWindowName);
            if (*pLayout->szTextItem && (!szItem || std::strcmp(szItem, pLayout->szTextItem)))
                continue;

            *reinterpret_cast<float*>(pItems[j] + engine::nItemTextScale) = bConsoleHud ? pLayout->fConsoleTextScale : pLayout->fTextScale;
        }
    }
}

static void MenuEntry_Hook(SafetyHookContext& ctx)
{
    if (!nHudDepth || !ctx.ecx)
        return;

    const auto* pLayout = FindLayout(ctx.ecx);
    const bool bCompass = bConsoleHud && pLayout && !std::strcmp(pLayout->szMenu, "Compass");

    *reinterpret_cast<float*>(nCgameBase + engine::nCompassSize) = bCompass ? fCompassSize * fConsoleCompassScale : fCompassSize;
}

static void MenuPaint_Hook()
{
    auto* pCompassSize = reinterpret_cast<float*>(nCgameBase + engine::nCompassSize);
    fCompassSize = *pCompassSize;

    ApplyHudLayout();

    ++nHudDepth;
    pMenuPaintHook->ccall<void>();
    --nHudDepth;

    *pCompassSize = fCompassSize;
}

static void HudElements_Hook()
{
    ++nHudDepth;
    pHudElementsHook->ccall<void>();
    --nHudDepth;
}

static void HudBegin_Hook(SafetyHookContext&)
{
    ++nHudDepth;
}

static void HudEnd_Hook(SafetyHookContext&)
{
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

static intptr_t __cdecl CgameSyscall_Hook(intptr_t* pArgs)
{
    // The crosshair is fixed at 4:3 as well, where there is no widening to undo but the fov still is.
    const bool bCrosshair = pArgs && nCrosshairDepth && fScreenHeight > 0.0f &&
        (pArgs[0] == engine::nStretchPic || pArgs[0] == engine::nRotatedPic);

    if (bCrosshair)
        AdjustCrosshair(pArgs, pArgs[0] == engine::nRotatedPic);
    else if (pArgs && IsWide())
    {
        auto* pFloat = reinterpret_cast<float*>(pArgs);

        switch (pArgs[0])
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
            if (nHudDepth)
                AdjustText(pArgs);
            break;
        case engine::nMessageWindow:
            if (bConsoleHud)
            {
                pArgs[1] = nConsoleMessageX;
                pArgs[2] -= nConsoleMessageRaise;
            }
            AdjustWindow(pArgs);
            break;
        case engine::nBoldWindow:
        case engine::nMiniConsole:
            AdjustWindow(pArgs);
            break;
        }
    }
    else if (pArgs && bConsoleHud && pArgs[0] == engine::nMessageWindow)
    {
        pArgs[1] = nConsoleMessageX;
        pArgs[2] -= nConsoleMessageRaise;
    }

    if (pArgs && bConsoleHud && pArgs[0] == engine::nSubtitleWindow)
    {
        pArgs[1] = nConsoleSubtitleX;
        pArgs[2] = nConsoleSubtitleY;
    }

    const auto nResult = CgameSyscallHook.ccall<intptr_t>(pArgs);

    if (pArgs && pArgs[0] == engine::nTextWidth)
    {
        nMeasuredText = pArgs[1];
        nMeasuredWidth = nResult;
    }

    // cgame asks for glconfig in CG_Init, ahead of anything it draws and again after a vid_restart.
    if (pArgs && pArgs[0] == engine::nGetGlconfig && pArgs[1])
    {
        const auto nConfig = static_cast<uintptr_t>(pArgs[1]);
        SetScreen(static_cast<float>(*reinterpret_cast<int32_t*>(nConfig + engine::nGlconfigWidth)),
            static_cast<float>(*reinterpret_cast<int32_t*>(nConfig + engine::nGlconfigHeight)));
    }

    return nResult;
}

// Con_RestoreWindow memcpys the saved cells over the front of the row and leaves the rest of it
// alone, so a message restored after a resolution change is drawn with the tail of whatever the
// wider row still holds. The row is cleared first, exactly as Con_Linefeed would.
static SafetyHookMid* pRestoreLineHook = nullptr;

static void RestoreLine_Hook(SafetyHookContext& ctx)
{
    auto* pRow = *reinterpret_cast<uint16_t**>(ctx.esp);
    const auto nWidth = *reinterpret_cast<int32_t*>(engine::nLineWidth);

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

static bool Matches(uintptr_t nAddress, const uint8_t* pBytes, size_t nLength)
{
    return std::memcmp(reinterpret_cast<const void*>(nAddress), pBytes, nLength) == 0;
}

// The exe arrives packed, so the engine's code only shows up once its own stub has run.
static void InstallHooks()
{
    for (int32_t i = 0; i < 3000; ++i)
    {
        if (Matches(engine::nSetGL2DOrtho, engine::bSetGL2DOrtho, sizeof(engine::bSetGL2DOrtho)) &&
            Matches(engine::nCgameSyscall, engine::bCgameSyscall, sizeof(engine::bCgameSyscall)))
        {
            SetGL2DHook = safetyhook::create_mid(reinterpret_cast<void*>(engine::nSetGL2DOrtho), SetGL2D_Hook);
            CgameSyscallHook = safetyhook::create_inline(reinterpret_cast<void*>(engine::nCgameSyscall), CgameSyscall_Hook);

            if (Matches(engine::nBlurCheck, engine::bBlurDraw, sizeof(engine::bBlurDraw)))
                pBlurDrawHook = new SafetyHookMid(safetyhook::create_mid(reinterpret_cast<void*>(engine::nBlurDraw), BlurDraw_Hook));
            else
                LogWarn("Hud: shellshock blur draw not found");

            if (Matches(engine::nRestoreCheck, engine::bRestoreLine, sizeof(engine::bRestoreLine)))
                pRestoreLineHook = new SafetyHookMid(safetyhook::create_mid(reinterpret_cast<void*>(engine::nRestoreLine), RestoreLine_Hook));
            else
                LogWarn("Hud: message restore not found");

            return LogInfo("Hud: hooks {} {}", SetGL2DHook.enabled(), CgameSyscallHook.enabled());
        }

        Sleep(5);
    }

    LogWarn("Hud: RB_SetGL2D or CL_CgameSystemCalls never appeared");
}

class HudFixes
{
public:
    HudFixes()
    {
        PavlovFix::onInitEvent() += []()
        {
            BindBool(bConsoleHud, PREF_CONSOLEHUD);
            std::thread(InstallHooks).detach();

            if (const auto pSwap = GetProcAddress(GetModuleHandleW(L"gdi32.dll"), "SwapBuffers"))
                SwapBuffersHook = safetyhook::create_inline(reinterpret_cast<void*>(pSwap), SwapBuffers_Hook);

            // cgame is reloaded per map and per vid_restart, each time at a new base.
            CallbackHandler::RegisterCallback(L"cgamex86.dll", []()
            {
                const auto nBase = reinterpret_cast<uintptr_t>(GetModuleHandleW(L"cgamex86.dll"));
                if (!nBase)
                    return LogWarn("Hud: cgamex86 not loaded");

                const auto nMenus = nBase + engine::nMenuPaintAll;
                const auto nElements = nBase + engine::nHudElements;
                const auto nObjectivesBegin = nBase + engine::nObjectivesBegin;
                const auto nObjectivesEnd = nBase + engine::nObjectivesEnd;
                const auto nBegin = nBase + engine::nCrosshairBegin;
                const auto nEnd = nBase + engine::nCrosshairEnd;
                const auto nMenuEntry = nBase + engine::nMenuPaint;

                if (!Matches(nMenus + engine::nMenuPaintAllCheck, engine::bMenuPaintAll, sizeof(engine::bMenuPaintAll)) ||
                    !Matches(nElements + engine::nHudElementsCheck, engine::bHudElements, sizeof(engine::bHudElements)) ||
                    !Matches(nObjectivesBegin, engine::bObjectivesBegin, sizeof(engine::bObjectivesBegin)) ||
                    !Matches(nObjectivesEnd, engine::bObjectivesEnd, sizeof(engine::bObjectivesEnd)) ||
                    !Matches(nBegin, engine::bCrosshairBegin, sizeof(engine::bCrosshairBegin)) ||
                    !Matches(nEnd, engine::bCrosshairEnd, sizeof(engine::bCrosshairEnd)) ||
                    !Matches(nMenuEntry, engine::bMenuPaint, sizeof(engine::bMenuPaint)) ||
                    !Matches(nBase + engine::nMenuUpdatePosition, engine::bMenuUpdatePosition, sizeof(engine::bMenuUpdatePosition)))
                    return LogWarn("Hud: cgamex86 signatures not found");

                nCgameBase = nBase;
                nHudDepth = 0;
                nCrosshairDepth = 0;

                pMenuPaintHook = new SafetyHookInline(safetyhook::create_inline(reinterpret_cast<void*>(nMenus), MenuPaint_Hook));
                pHudElementsHook = new SafetyHookInline(safetyhook::create_inline(reinterpret_cast<void*>(nElements), HudElements_Hook));
                pObjectivesBeginHook = new SafetyHookMid(safetyhook::create_mid(reinterpret_cast<void*>(nObjectivesBegin), HudBegin_Hook));
                pObjectivesEndHook = new SafetyHookMid(safetyhook::create_mid(reinterpret_cast<void*>(nObjectivesEnd), HudEnd_Hook));
                pCrosshairBeginHook = new SafetyHookMid(safetyhook::create_mid(reinterpret_cast<void*>(nBegin), CrosshairBegin_Hook));
                pCrosshairEndHook = new SafetyHookMid(safetyhook::create_mid(reinterpret_cast<void*>(nEnd), CrosshairEnd_Hook));
                pMenuEntryHook = new SafetyHookMid(safetyhook::create_mid(reinterpret_cast<void*>(nMenuEntry), MenuEntry_Hook));

                LogInfo("Hud: cgame hooks {} {} {} {} {} {} {} at base {:#x}, console hud {}", pMenuPaintHook->enabled(), pHudElementsHook->enabled(),
                    pObjectivesBeginHook->enabled(), pObjectivesEndHook->enabled(), pCrosshairBeginHook->enabled(),
                    pCrosshairEndHook->enabled(), pMenuEntryHook->enabled(), nBase, bConsoleHud);
            });

            // uix86 is unloaded and reloaded at a new base over and over, so this hook is
            // abandoned rather than destroyed, same as the cgame ones.
            CallbackHandler::RegisterCallback(L"uix86.dll", []()
            {
                const auto hUi = GetModuleHandleW(L"uix86.dll");
                const auto pMain = hUi ? GetProcAddress(hUi, "vmMain") : nullptr;

                if (!pMain)
                    return LogWarn("Hud: uix86 vmMain not found");

                pUiMainHook = new SafetyHookMid(safetyhook::create_mid(reinterpret_cast<void*>(pMain), UiMain_Hook));
                LogInfo("Hud: ui mouse hook {}", pUiMainHook->enabled());
            });
        };
    }
} HudFixes;
