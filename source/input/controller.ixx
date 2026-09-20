module;

#include <common.hxx>
#include <Xinput.h>
#include <atomic>
#include <cstring>

export module controller;

import common;
import settings;
import aimassist;

// The PC release shipped without pad support. The engine keeps Quake 3's winmm joystick behind
// in_joystick, but it only emits arrow keys and a scaled mouse delta, so there is no analog move,
// no triggers and no second stick. XInput is read here instead and pushed straight into the
// usercmd, with menus driven through the engine's own event queue.
namespace cgame
{
    // CG_DamageFeedback, the one place both the predicted and the snapshot path report a hit on the
    // local player. Third argument is the amount.
    constexpr uintptr_t nDamageFeedback = 0x0001E510;

    // CG_EntityEvent, entityState_t in eax and the event id in edi. Every shot and every melee the
    // game actually performs passes through here, the local player's predicted ones included.
    constexpr uintptr_t nEntityEvent = 0x000169E0;

    constexpr uintptr_t nPlayerState = 0x0011E0B4;
    constexpr size_t nPsAds = 0xA8;             // 0 at the hip, 1 fully down the sight

    constexpr uintptr_t nSnapshot = 0x0010B8A8;
    constexpr size_t nSnapClient = 0xA4;
    constexpr size_t nStateNumber = 0x06;

    constexpr uint8_t bDamageFeedback[] = { 0x83, 0xEC, 0x34, 0xDB, 0x44, 0x24, 0x40 };
    constexpr uint8_t bEntityEvent[] = { 0x83, 0xEC, 0x14, 0x85, 0xFF, 0x53, 0x55, 0x56, 0x8B, 0xF0 };

    constexpr int32_t nEvFireFirst = 0x9F;   // EV_FIRE_WEAPON, B, LASTSHOT
    constexpr int32_t nEvFireLast  = 0xA1;
    constexpr int32_t nEvMeleeFirst = 0xA4;  // EV_MELEE_SWIPE, EV_FIRE_MELEE, EV_MELEE_HIT
    constexpr int32_t nEvMeleeLast  = 0xA6;
    constexpr int32_t nEvFireMgFirst = 0xA8; // EV_FIRE_WEAPON_MG42, EV_FIRE_QUADBARREL_1, 2
    constexpr int32_t nEvFireMgLast  = 0xAA;
}

// The player is entity 0 in single player, and the server lives in this process.
namespace game
{
    constexpr uintptr_t nEntities = 0x0012FA80;
    constexpr size_t nEntityHealth = 0x1D8;
}

namespace ui
{
    // UI_SetActiveMenu opens "pregame" for id 7 and "briefing" for id 15, the two halves of the
    // click to start page. Neither has a focusable item, so only a click reaches them.
    constexpr uintptr_t nActiveMenu = 0x001BD394;
    constexpr int32_t nMenuPregame = 7;
    constexpr int32_t nMenuBriefing = 15;

    constexpr uintptr_t nMenuHandleKey    = 0x00011E20;  // cdecl(menu, key, down)
    constexpr uintptr_t nListBoxHandleKey = 0x00010430;  // item in edi, cdecl(key, down, force)
    constexpr uintptr_t nRunScript        = 0x0000F750;  // script in edx, cdecl(item)

    constexpr size_t nMenuItemCount = 0xC0;
    constexpr size_t nMenuItems     = 0x510;
    constexpr size_t nItemFlags     = 0x48;
    constexpr size_t nItemType      = 0xC8;
    constexpr size_t nItemTypeData  = 0x254;
    constexpr size_t nListDoubleClick = 0xE0;

    constexpr int32_t nTypeListBox = 6;
    constexpr int32_t nFlagFocus = 2;
}

namespace engine
{
    constexpr uintptr_t nInFrame        = 0x00450870;  // IN_Frame, once per main loop iteration
    constexpr uintptr_t nJoystickMove   = 0x0040A900;  // CL_JoystickMove(ecx = usercmd_t*)
    constexpr uintptr_t nCbufExecuteText = 0x00420AC0;
    constexpr uintptr_t nSysQueEvent    = 0x004522E0;

    constexpr uintptr_t nViewAngles     = 0x0142F304;  // float[3], pitch yaw roll
    constexpr uintptr_t nKeyCatchers    = 0x01439264;  // nonzero while a menu or the console owns input
    constexpr uintptr_t nClientState    = 0x01439260;  // 3 and 4 are the video and the briefing page
    constexpr uintptr_t nCameraActive   = 0x0142F314;  // nonzero while a scripted camera owns the view
    constexpr uintptr_t nFrameTime      = 0x01439380;  // cls.frametime, milliseconds
    constexpr uintptr_t nYawSpeedCvar   = 0x01423C54;
    constexpr uintptr_t nPitchSpeedCvar = 0x01423C6C;
    constexpr size_t    nCvarValue      = 0x1C;

    constexpr uint8_t bInFrame[]      = { 0xE8, 0x7B, 0x02, 0x00, 0x00, 0xA1, 0x24, 0x61, 0x8D, 0x00 };
    constexpr uint8_t bJoystickMove[] = { 0xA1, 0x70, 0x3C, 0x42, 0x01, 0x8B, 0x50, 0x20, 0xA1, 0x90, 0xCE, 0x86, 0x00 };
    constexpr uint8_t bCbufExecute[]  = { 0x8B, 0x44, 0x24, 0x04, 0x83, 0xE8, 0x00, 0x74, 0x2D };
    constexpr uint8_t bSysQueEvent[]  = { 0x8B, 0x0D, 0x70, 0xEA, 0x52, 0x01, 0x8B, 0x15, 0x84, 0x02, 0x53, 0x01 };

    constexpr int32_t nExecAppend = 2;
    constexpr int32_t nEventKey   = 1;
    constexpr int32_t nEventMouse = 3;

    constexpr int32_t nKeyEnter      = 13;
    constexpr int32_t nKeyEscape     = 27;
    constexpr int32_t nKeyUpArrow    = 154;
    constexpr int32_t nKeyDownArrow  = 155;
    constexpr int32_t nKeyLeftArrow  = 156;
    constexpr int32_t nKeyRightArrow = 157;
    constexpr int32_t nKeyMouse1     = 200;

    // JOY1 and up. The menus ignore them, so the ui hook can tell a pad press from a keyboard one.
    constexpr int32_t nKeyPadUp     = 207;
    constexpr int32_t nKeyPadDown   = 208;
    constexpr int32_t nKeyPadLeft   = 209;
    constexpr int32_t nKeyPadRight  = 210;
    constexpr int32_t nKeyPadAccept = 211;
}

static bool Matches(uintptr_t nAddress, const uint8_t* pBytes, size_t nLength)
{
    return std::memcmp(reinterpret_cast<const void*>(nAddress), pBytes, nLength) == 0;
}

using fnCbufExecuteText = void(__cdecl*)(int32_t, const char*);
using fnXInputGetState = DWORD(WINAPI*)(DWORD, XINPUT_STATE*);
using fnXInputSetState = DWORD(WINAPI*)(DWORD, XINPUT_VIBRATION*);

static fnXInputGetState pXInputGetState = nullptr;
static fnXInputSetState pXInputSetState = nullptr;

enum Button
{
    BTN_A, BTN_B, BTN_X, BTN_Y,
    BTN_LB, BTN_RB, BTN_LT, BTN_RT,
    BTN_BACK, BTN_START, BTN_LS, BTN_RS,
    BTN_UP, BTN_DOWN, BTN_LEFT, BTN_RIGHT,
    BTN_COUNT,
};

static constexpr WORD aXInputBits[BTN_COUNT] =
{
    XINPUT_GAMEPAD_A, XINPUT_GAMEPAD_B, XINPUT_GAMEPAD_X, XINPUT_GAMEPAD_Y,
    XINPUT_GAMEPAD_LEFT_SHOULDER, XINPUT_GAMEPAD_RIGHT_SHOULDER, 0, 0,
    XINPUT_GAMEPAD_BACK, XINPUT_GAMEPAD_START, XINPUT_GAMEPAD_LEFT_THUMB, XINPUT_GAMEPAD_RIGHT_THUMB,
    XINPUT_GAMEPAD_DPAD_UP, XINPUT_GAMEPAD_DPAD_DOWN, XINPUT_GAMEPAD_DPAD_LEFT, XINPUT_GAMEPAD_DPAD_RIGHT,
};

struct PadState
{
    uint16_t nButtons;
    float fLeftX, fLeftY, fRightX, fRightY;
    bool bConnected;
};

static std::mutex mutexPad;
static PadState padShared{};

static constexpr float fVibrationScale = 1.5f;
static constexpr float fAdsSensitivity = 0.6f;
static constexpr float fStickDeadzone = 0.24f;
static constexpr BYTE nTriggerThreshold = 30;

static std::atomic<int32_t> nStickLayout = 0;
static std::atomic<int32_t> nButtonLayout = 0;
static std::atomic<float> fSensitivity = 5.0f;
static std::atomic<bool> bInvertX = false;
static std::atomic<bool> bInvertY = false;
static std::atomic<bool> bVibration = true;

// Last device touched. Mouse and keyboard clear it.
static std::atomic<bool> bPadActive = false;

export void SetPadActive(bool bActive)
{
    bPadActive = bActive;
}

// Written by the tick, read by the usercmd hook on the same thread.
static float fMoveForward = 0.0f;
static float fMoveRight = 0.0f;
static float fLookX = 0.0f;
static float fLookY = 0.0f;

static std::atomic<uint64_t> nRumbleUntil = 0;

static DWORD nPadUser = 0;

static void SetVibration(float fLeft, float fRight)
{
    if (!pXInputSetState)
        return;

    const auto Motor = [](float f) { return static_cast<WORD>(std::clamp(f * fVibrationScale, 0.0f, 1.0f) * 65535.0f); };

    XINPUT_VIBRATION vibration{ Motor(fLeft), Motor(fRight) };
    pXInputSetState(nPadUser, &vibration);
}

static uintptr_t nCgameBase = 0;
static uintptr_t nUiBase = 0;

// Nothing rumbles while dead or while a scripted camera has the view.
static bool CanRumble()
{
    if (*reinterpret_cast<int32_t*>(engine::nCameraActive) != 0)
        return false;

    const auto nGame = reinterpret_cast<uintptr_t>(GetModuleHandleW(L"gamex86.dll"));
    return nGame && *reinterpret_cast<int32_t*>(nGame + game::nEntities + game::nEntityHealth) > 0;
}

static void Rumble(float fLeft, float fRight, uint32_t nMilliseconds)
{
    if (!bVibration || !bPadActive || !CanRumble())
        return;

    nRumbleUntil = GetTickCount64() + nMilliseconds;
    SetVibration(fLeft, fRight);
}

static void StopRumble()
{
    nRumbleUntil = 0;
    SetVibration(0.0f, 0.0f);
}

// Deadzone on the stick's distance from centre, not on each axis on its own. Per axis takes the
// bite out of both halves of a diagonal at once, which is what made diagonals slower than straight.
static void Stick(SHORT nRawX, SHORT nRawY, float& fOutX, float& fOutY)
{
    const auto fX = std::clamp(nRawX / 32767.0f, -1.0f, 1.0f);
    const auto fY = std::clamp(nRawY / 32767.0f, -1.0f, 1.0f);
    const auto fMagnitude = std::sqrt(fX * fX + fY * fY);

    if (fMagnitude <= fStickDeadzone)
    {
        fOutX = fOutY = 0.0f;
        return;
    }

    const auto fScaled = (std::min)((fMagnitude - fStickDeadzone) / (1.0f - fStickDeadzone), 1.0f);

    fOutX = fX / fMagnitude * fScaled;
    fOutY = fY / fMagnitude * fScaled;
}

static PadState ReadPad()
{
    PadState state{};

    XINPUT_STATE input{};
    if (!pXInputGetState)
        return state;

    if (pXInputGetState(nPadUser, &input) != ERROR_SUCCESS)
    {
        for (DWORD i = 0; i < XUSER_MAX_COUNT; i++)
        {
            if (pXInputGetState(i, &input) == ERROR_SUCCESS)
            {
                nPadUser = i;
                break;
            }

            if (i == XUSER_MAX_COUNT - 1)
                return state;
        }
    }

    const auto& pad = input.Gamepad;

    state.bConnected = true;
    Stick(pad.sThumbLX, pad.sThumbLY, state.fLeftX, state.fLeftY);
    Stick(pad.sThumbRX, pad.sThumbRY, state.fRightX, state.fRightY);

    for (int32_t i = 0; i < BTN_COUNT; i++)
        if (aXInputBits[i] && (pad.wButtons & aXInputBits[i]))
            state.nButtons |= 1 << i;

    if (pad.bLeftTrigger > nTriggerThreshold)
        state.nButtons |= 1 << BTN_LT;
    if (pad.bRightTrigger > nTriggerThreshold)
        state.nButtons |= 1 << BTN_RT;

    return state;
}

// Empty slots cost milliseconds, so polling stays off the frame thread.
static void PadThread()
{
    for (;;)
    {
        Sleep(8);

        const auto state = ReadPad();
        if (state.nButtons || state.fLeftX || state.fLeftY || state.fRightX || state.fRightY)
            bPadActive = true;

        {
            std::scoped_lock lock(mutexPad);
            padShared = state;
        }

        const auto nUntil = nRumbleUntil.load();
        if (nUntil && GetTickCount64() >= nUntil)
            StopRumble();
    }
}

static void StartPadThread()
{
    for (auto szModule : { "xinput1_4.dll", "xinput1_3.dll", "xinput9_1_0.dll" })
    {
        if (const auto hXInput = LoadLibraryA(szModule))
        {
            pXInputGetState = reinterpret_cast<fnXInputGetState>(GetProcAddress(hXInput, "XInputGetState"));
            pXInputSetState = reinterpret_cast<fnXInputSetState>(GetProcAddress(hXInput, "XInputSetState"));

            if (pXInputGetState && pXInputSetState)
                break;
        }
    }

    if (pXInputGetState && pXInputSetState)
        std::thread(PadThread).detach();
}

static void Exec(const char* szCommand)
{
    reinterpret_cast<fnCbufExecuteText>(engine::nCbufExecuteText)(engine::nExecAppend, szCommand);
}

// Sys_QueEvent takes its timestamp in EAX and the rest on the stack. Zero makes it stamp the event
// itself, which is what the engine's own callers do for input.
static void QueueEvent(int32_t nType, int32_t nValue, int32_t nValue2)
{
    const uintptr_t pFunction = engine::nSysQueEvent;

    __asm
    {
        push 0
        push 0
        push nValue2
        push nValue
        push nType
        xor eax, eax
        call pFunction
        add esp, 0x14
    }
}

static void SendKey(int32_t nKey, bool bDown)
{
    QueueEvent(engine::nEventKey, nKey, bDown ? 1 : 0);
}

struct Action
{
    int32_t nButton;
    const char* szPress;
    const char* szRelease;
};

// The Xbox 360 release's default sheet, mapped onto the PC engine's own commands. cl_run 0 is what
// that version used for aiming down the sight, which is what +speed toggles here.
static constexpr Action aActions[] =
{
    { BTN_RT,    "+attack\n",    "-attack\n"    },
    { BTN_LT,    "+speed\n",     "-speed\n"     },
    { BTN_RS,    "+melee\n",     "-melee\n"     },
    { BTN_A,     "+gostand\n",   "-gostand\n"   },
    { BTN_LEFT,  "+leanleft\n",  "-leanleft\n"  },
    { BTN_RIGHT, "+leanright\n", "-leanright\n" },
    { BTN_BACK,  "+scores\n",    "-scores\n"    },
    { BTN_LS,    "weapalt\n",    nullptr        },
    { BTN_RB,    "weapnext\n",   nullptr        },
    { BTN_Y,     "weapnext\n",   nullptr        },
    { BTN_LB,    "weapprev\n",   nullptr        },
};

static constexpr uint32_t nProneHoldMilliseconds = 300;
static constexpr uint32_t nRepeatDelayMilliseconds = 350;
static constexpr uint32_t nRepeatRateMilliseconds = 120;

static uint16_t nHeldButtons = 0;
static uint16_t nHeldGameButtons = 0;
static uint64_t nCrouchPressedAt = 0;
static bool bWentProne = false;
static bool bAdsHeld = false;
static uint64_t aMenuRepeatAt[BTN_COUNT]{};

static uint16_t ApplyLayout(uint16_t nButtons)
{
    const auto Swap = [&nButtons](int32_t nFirst, int32_t nSecond)
    {
        const auto bFirst = (nButtons >> nFirst) & 1;
        const auto bSecond = (nButtons >> nSecond) & 1;

        nButtons &= ~((1 << nFirst) | (1 << nSecond));
        nButtons |= static_cast<uint16_t>((bSecond << nFirst) | (bFirst << nSecond));
    };

    if (nButtonLayout == 1)
    {
        Swap(BTN_LT, BTN_RT);
        Swap(BTN_LS, BTN_RS);
    }

    return nButtons;
}

// Whatever is held has to let go on the way into a menu, or the game keeps firing behind it.
static void ReleaseGameButtons()
{
    for (const auto& action : aActions)
        if (action.szRelease && (nHeldGameButtons & (1 << action.nButton)))
            Exec(action.szRelease);

    nHeldGameButtons = 0;
    nCrouchPressedAt = 0;
    bAdsHeld = false;
    fMoveForward = fMoveRight = fLookX = fLookY = 0.0f;

    StopRumble();
}

static void TickGame(const PadState& state, uint16_t nButtons, uint64_t nNow)
{
    const auto nPressed = static_cast<uint16_t>(nButtons & ~nHeldGameButtons);
    const auto nReleased = static_cast<uint16_t>(nHeldGameButtons & ~nButtons);


    for (const auto& action : aActions)
    {
        if (nPressed & (1 << action.nButton))
            Exec(action.szPress);
        else if (action.szRelease && (nReleased & (1 << action.nButton)))
            Exec(action.szRelease);
    }

    // B toggles crouch per tap and drops straight to prone when it is held, like the console sheet.
    // Held prone sets cl_stance itself, since goprone now toggles.
    if (nPressed & (1 << BTN_B))
    {
        Exec("togglecrouch\n");
        nCrouchPressedAt = nNow;
        bWentProne = false;
    }
    else if ((nButtons & (1 << BTN_B)) && !bWentProne && nNow - nCrouchPressedAt >= nProneHoldMilliseconds)
    {
        Exec("set cl_stance 2\n");
        bWentProne = true;
    }

    // Use and reload share one button on console. The engine ignores the reload when a door or a
    // mounted gun takes the use instead.
    if (nPressed & (1 << BTN_X))
    {
        Exec("+activate\n");
        Exec("+reload\n");
    }
    if (nReleased & (1 << BTN_X))
    {
        Exec("-activate\n");
        Exec("-reload\n");
    }

    if (nPressed & (1 << BTN_START))
    {
        SendKey(engine::nKeyEscape, true);
        SendKey(engine::nKeyEscape, false);
    }

    const auto bSouthpaw = nStickLayout == 1;
    const auto fMoveX = bSouthpaw ? state.fRightX : state.fLeftX;
    const auto fMoveY = bSouthpaw ? state.fRightY : state.fLeftY;

    fMoveRight = fMoveX;
    fMoveForward = fMoveY;
    fLookX = bSouthpaw ? state.fLeftX : state.fRightX;
    fLookY = bSouthpaw ? state.fLeftY : state.fRightY;

    bAdsHeld = (nButtons & (1 << BTN_LT)) != 0;
    nHeldGameButtons = nButtons;
}

// Menus read the same key codes the keyboard sends, so the pad goes in through the event queue and
// nothing in the ui dll has to be touched.
// The click to start page is a full screen button with no focus, so only the left mouse button
// reaches it. Nothing else in the menus gets a synthetic click.
static bool IsPregame()
{
    if (!nUiBase)
        return false;

    const auto nMenu = *reinterpret_cast<int32_t*>(nUiBase + ui::nActiveMenu);
    return nMenu == ui::nMenuPregame || nMenu == ui::nMenuBriefing;
}

static void TickMenu(const PadState& state, uint16_t nButtons, uint64_t nNow)
{
    if (IsPregame())
    {
        if ((nButtons & ~nHeldButtons) & ((1 << BTN_A) | (1 << BTN_RT) | (1 << BTN_START)))
        {
            SendKey(engine::nKeyMouse1, true);
            SendKey(engine::nKeyMouse1, false);
        }

        nHeldButtons = nButtons;
        return;
    }

    const auto bSouthpaw = nStickLayout == 1;
    const auto fNavX = bSouthpaw ? state.fRightX : state.fLeftX;
    const auto fNavY = bSouthpaw ? state.fRightY : state.fLeftY;

    if (fNavY > 0.5f) nButtons |= 1 << BTN_UP;
    if (fNavY < -0.5f) nButtons |= 1 << BTN_DOWN;
    if (fNavX < -0.5f) nButtons |= 1 << BTN_LEFT;
    if (fNavX > 0.5f) nButtons |= 1 << BTN_RIGHT;

    const auto Nav = [&](int32_t nButton, int32_t nKey)
    {
        if (!(nButtons & (1 << nButton)))
            return;

        const auto bFirst = !(nHeldButtons & (1 << nButton));
        if (bFirst)
            aMenuRepeatAt[nButton] = nNow + nRepeatDelayMilliseconds;
        else if (nNow < aMenuRepeatAt[nButton])
            return;
        else
            aMenuRepeatAt[nButton] = nNow + nRepeatRateMilliseconds;

        SendKey(nKey, true);
        SendKey(nKey, false);
    };

    Nav(BTN_UP, engine::nKeyPadUp);
    Nav(BTN_DOWN, engine::nKeyPadDown);
    Nav(BTN_LEFT, engine::nKeyPadLeft);
    Nav(BTN_RIGHT, engine::nKeyPadRight);

    const auto nPressed = static_cast<uint16_t>(nButtons & ~nHeldButtons);

    if (nPressed & (1 << BTN_A))
    {
        SendKey(engine::nKeyPadAccept, true);
        SendKey(engine::nKeyPadAccept, false);
    }

    if (nPressed & ((1 << BTN_B) | (1 << BTN_START)))
    {
        SendKey(engine::nKeyEscape, true);
        SendKey(engine::nKeyEscape, false);
    }

    // Sliders and lists are hit tested against the cursor, so the look stick drives it.
    const auto fCursorX = bSouthpaw ? state.fLeftX : state.fRightX;
    const auto fCursorY = bSouthpaw ? state.fLeftY : state.fRightY;
    const auto nDeltaX = static_cast<int32_t>(fCursorX * fCursorX * fCursorX * 12.0f);
    const auto nDeltaY = static_cast<int32_t>(-fCursorY * fCursorY * fCursorY * 12.0f);

    if (nDeltaX || nDeltaY)
        QueueEvent(engine::nEventMouse, nDeltaX, nDeltaY);

    nHeldButtons = nButtons;
}

// cgame is reloaded per map and per vid_restart, so the old object is left behind rather than
// writing its bytes back over an image that has gone.
static SafetyHookInline* pDamageHook = nullptr;

static void __cdecl DamageFeedback_Hook(int32_t nYaw, int32_t nPitch, int32_t nDamage)
{
    pDamageHook->ccall<void>(nYaw, nPitch, nDamage);

    const auto fAmount = std::clamp(nDamage / 50.0f, 0.35f, 1.0f);
    Rumble(fAmount, fAmount * 0.6f, 250);
}

// Rumble follows the events the game itself raises, so a shot that never happens, a melee blocked by
// a turret and anything at all while dead stay silent.
static SafetyHookMid* pEventHook = nullptr;
static uint64_t nNextEventRumble = 0;

static void EntityEvent_Hook(SafetyHookContext& ctx)
{
    if (!nCgameBase || !ctx.eax)
        return;

    const auto pSnapshot = *reinterpret_cast<uint8_t**>(nCgameBase + cgame::nSnapshot);
    if (!pSnapshot)
        return;

    const auto pState = reinterpret_cast<uint8_t*>(ctx.eax);
    if (*reinterpret_cast<uint16_t*>(pState + cgame::nStateNumber) !=
        *reinterpret_cast<uint32_t*>(pSnapshot + cgame::nSnapClient))
        return;

    const auto nEvent = static_cast<int32_t>(ctx.edi);
    const auto nNow = GetTickCount64();

    if (nNow < nNextEventRumble)
        return;

    if ((nEvent >= cgame::nEvFireFirst && nEvent <= cgame::nEvFireLast) ||
        (nEvent >= cgame::nEvFireMgFirst && nEvent <= cgame::nEvFireMgLast))
    {
        nNextEventRumble = nNow + 45;
        Rumble(0.30f, 0.55f, 70);
    }
    else if (nEvent >= cgame::nEvMeleeFirst && nEvent <= cgame::nEvMeleeLast)
    {
        nNextEventRumble = nNow + 150;
        Rumble(0.55f, 0.55f, 150);
    }
}

// Menu_HandleKey hands a listbox its keys only while the mouse is inside its rect, so a pad can
// never scroll one. The pad's own key codes arrive here and go to the list directly instead, with
// left and right left alone so the buttons either side stay reachable.
static SafetyHookInline* pMenuKeyHook = nullptr;

static void* FindListBox(void* pMenu)
{
    const auto nMenu = reinterpret_cast<uintptr_t>(pMenu);
    const auto nCount = *reinterpret_cast<int32_t*>(nMenu + ui::nMenuItemCount);
    const auto ppItems = reinterpret_cast<void**>(nMenu + ui::nMenuItems);

    for (int32_t i = 0; i < nCount; i++)
        if (ppItems[i] && *reinterpret_cast<int32_t*>(reinterpret_cast<uintptr_t>(ppItems[i]) + ui::nItemType) == ui::nTypeListBox)
            return ppItems[i];

    return nullptr;
}

static bool HasFocusedItem(void* pMenu)
{
    const auto nMenu = reinterpret_cast<uintptr_t>(pMenu);
    const auto nCount = *reinterpret_cast<int32_t*>(nMenu + ui::nMenuItemCount);
    const auto ppItems = reinterpret_cast<void**>(nMenu + ui::nMenuItems);

    for (int32_t i = 0; i < nCount; i++)
    {
        const auto nItem = reinterpret_cast<uintptr_t>(ppItems[i]);
        if (nItem && (*reinterpret_cast<int32_t*>(nItem + ui::nItemFlags) & ui::nFlagFocus) &&
            *reinterpret_cast<int32_t*>(nItem + ui::nItemType) != ui::nTypeListBox)
            return true;
    }

    return false;
}

static void ListBoxKey(void* pItem, int32_t nKey)
{
    const uintptr_t pFunction = nUiBase + ui::nListBoxHandleKey;

    __asm
    {
        push edi
        mov edi, pItem
        push 1
        push 1
        push nKey
        call pFunction
        add esp, 0xC
        pop edi
    }
}

static void RunDoubleClick(void* pItem)
{
    const auto pData = *reinterpret_cast<void**>(reinterpret_cast<uintptr_t>(pItem) + ui::nItemTypeData);
    if (!pData)
        return;

    const auto pScript = *reinterpret_cast<const char**>(reinterpret_cast<uintptr_t>(pData) + ui::nListDoubleClick);
    if (!pScript || !*pScript)
        return;

    const uintptr_t pFunction = nUiBase + ui::nRunScript;

    __asm
    {
        mov edx, pScript
        push pItem
        call pFunction
        add esp, 4
    }
}

static void __cdecl MenuHandleKey_Hook(void* pMenu, int32_t nKey, int32_t nDown)
{
    if (pMenu && nKey >= engine::nKeyPadUp && nKey <= engine::nKeyPadAccept)
    {
        const auto pList = FindListBox(pMenu);

        if (pList && (nKey == engine::nKeyPadUp || nKey == engine::nKeyPadDown))
        {
            if (nDown)
                ListBoxKey(pList, nKey == engine::nKeyPadUp ? engine::nKeyUpArrow : engine::nKeyDownArrow);

            return;
        }

        if (pList && nKey == engine::nKeyPadAccept && !HasFocusedItem(pMenu))
        {
            if (nDown)
                RunDoubleClick(pList);

            return;
        }

        switch (nKey)
        {
        case engine::nKeyPadUp:     nKey = engine::nKeyUpArrow; break;
        case engine::nKeyPadDown:   nKey = engine::nKeyDownArrow; break;
        case engine::nKeyPadLeft:   nKey = engine::nKeyLeftArrow; break;
        case engine::nKeyPadRight:  nKey = engine::nKeyRightArrow; break;
        default:                    nKey = engine::nKeyEnter; break;
        }
    }

    pMenuKeyHook->ccall<void>(pMenu, nKey, nDown);
}

static SafetyHookInline InFrameHook{};
static SafetyHookInline JoystickMoveHook{};

static void __cdecl InFrame_Hook()
{
    InFrameHook.call<void>();

    PadState state{};
    {
        std::scoped_lock lock(mutexPad);
        state = padShared;
    }

    if (!state.bConnected)
    {
        if (nHeldGameButtons)
            ReleaseGameButtons();

        return;
    }

    const auto nNow = GetTickCount64();
    const auto nButtons = ApplyLayout(state.nButtons);
    const auto nState = *reinterpret_cast<int32_t*>(engine::nClientState);
    const auto bMenu = *reinterpret_cast<int32_t*>(engine::nKeyCatchers) != 0;

    // CL_KeyEvent only turns a key into the skip during a video or the briefing page when it is
    // below 0x80 or the left mouse button, so the pad borrows that one. Checked ahead of the menu
    // split because the briefing page is drawn with the menus holding input.
    if (nState == 3 || nState == 4)
    {
        if ((nButtons & ~nHeldButtons) & ((1 << BTN_A) | (1 << BTN_RT) | (1 << BTN_START)))
        {
            SendKey(engine::nKeyMouse1, true);
            SendKey(engine::nKeyMouse1, false);
        }

        if (nHeldGameButtons)
            ReleaseGameButtons();

        nHeldButtons = nButtons;
        return;
    }

    if (bMenu)
    {
        if (nHeldGameButtons)
            ReleaseGameButtons();

        TickMenu(state, nButtons, nNow);
        return;
    }

    TickGame(state, nButtons, nNow);
    nHeldButtons = nButtons;
}

// Runs inside CL_CreateCmd with the angles still in floats and the keyboard's move already applied,
// so the stick is added on top and CL_FinishMove packs the result.
static void __fastcall JoystickMove_Hook(uint8_t* pCmd, void*)
{
    JoystickMoveHook.fastcall<void>(pCmd, nullptr);

    const auto pAngles = reinterpret_cast<float*>(engine::nViewAngles);
    const auto fDelta = *reinterpret_cast<int32_t*>(engine::nFrameTime) * 0.001f;

    // Zero delta gives a neutral result, so the mouse gets no assist.
    AimAssistFrame(bPadActive ? fDelta : 0.0f, fLookX, bAdsHeld);
    const auto& assist = AimAssistResult();

    pAngles[1] += assist.fYawAdjust * fDelta + assist.fYawSnap;
    pAngles[0] += assist.fPitchSnap;

    if (fMoveForward == 0.0f && fMoveRight == 0.0f && fLookX == 0.0f && fLookY == 0.0f)
        return;

    const auto AddMove = [pCmd](size_t nOffset, float fValue)
    {
        const auto nTotal = static_cast<int32_t>(reinterpret_cast<int8_t*>(pCmd)[nOffset]) + static_cast<int32_t>(fValue * 127.0f);
        reinterpret_cast<int8_t*>(pCmd)[nOffset] = static_cast<int8_t>(std::clamp(nTotal, -127, 127));
    };

    AddMove(0x14, fMoveForward);
    AddMove(0x15, fMoveRight);

    const auto pYawSpeed = *reinterpret_cast<uintptr_t*>(engine::nYawSpeedCvar);
    const auto pPitchSpeed = *reinterpret_cast<uintptr_t*>(engine::nPitchSpeedCvar);

    if (!pYawSpeed || !pPitchSpeed)
        return;

    // A cubic response keeps the middle of the stick fine and the edge fast, and the 1 to 10 slider
    // lands on the same range the console version used, with pitch a little slower than yaw.
    const auto fScale = 0.1875f * (fSensitivity.load() - 1.0f) + 0.5f;
    const auto fYawRate = *reinterpret_cast<float*>(pYawSpeed + engine::nCvarValue);
    const auto fPitchRate = *reinterpret_cast<float*>(pPitchSpeed + engine::nCvarValue);

    // Down the sight the view is zoomed, so the same degrees per second read as faster. Scaled back
    // by the ads fraction, which eases with the transition instead of stepping.
    const auto fAds = nCgameBase
        ? std::clamp(*reinterpret_cast<float*>(nCgameBase + cgame::nPlayerState + cgame::nPsAds), 0.0f, 1.0f)
        : 0.0f;
    const auto fAdsScale = 1.0f - fAds * (1.0f - fAdsSensitivity);

    // The curve goes on the stick's distance from centre, then splits back over the two axes. Cubing
    // each axis by itself costs a diagonal most of its speed.
    const auto fLook = (std::min)(std::sqrt(fLookX * fLookX + fLookY * fLookY), 1.0f);
    const auto fCurve = fLook * fLook;

    const auto fYaw = fLookX * fCurve * fScale * fAdsScale * (bInvertX ? -1.0f : 1.0f);
    const auto fPitch = fLookY * fCurve * fScale * fAdsScale * 0.7f * (bInvertY ? -1.0f : 1.0f);

    pAngles[1] -= fYawRate * fDelta * fYaw * assist.fYawScale;
    pAngles[0] -= fPitchRate * fDelta * fPitch * assist.fPitchScale;
}

// The exe arrives packed, so the engine's code only shows up once its own stub has run.
static void InstallHooks()
{
    for (int32_t i = 0; i < 3000; ++i)
    {
        if (Matches(engine::nInFrame, engine::bInFrame, sizeof(engine::bInFrame)) &&
            Matches(engine::nJoystickMove, engine::bJoystickMove, sizeof(engine::bJoystickMove)) &&
            Matches(engine::nCbufExecuteText, engine::bCbufExecute, sizeof(engine::bCbufExecute)) &&
            Matches(engine::nSysQueEvent, engine::bSysQueEvent, sizeof(engine::bSysQueEvent)))
        {
            StartPadThread();

            InFrameHook = safetyhook::create_inline(reinterpret_cast<void*>(engine::nInFrame), InFrame_Hook);
            JoystickMoveHook = safetyhook::create_inline(reinterpret_cast<void*>(engine::nJoystickMove), JoystickMove_Hook);

            return;
        }

        Sleep(5);
    }
}

class Controller
{
public:
    Controller()
    {
        PavlovFix::onInitEvent() += []()
        {
            BindInt(nStickLayout, PREF_STICKLAYOUT);
            BindInt(nButtonLayout, PREF_BUTTONLAYOUT);
            BindFloat(fSensitivity, PREF_LOOKSENSITIVITY);
            BindBool(bInvertX, PREF_INVERTXAXIS);
            BindBool(bInvertY, PREF_INVERTYAXIS);
            BindBool(bVibration, PREF_VIBRATION);

            std::thread(InstallHooks).detach();

            // The ui dll is reloaded on every vid_restart, each time at a new base.
            CallbackHandler::RegisterCallback(L"uix86.dll", []()
            {
                nUiBase = reinterpret_cast<uintptr_t>(GetModuleHandleW(L"uix86.dll"));
                if (!nUiBase)
                    return;

                pMenuKeyHook = new SafetyHookInline(safetyhook::create_inline(reinterpret_cast<void*>(nUiBase + ui::nMenuHandleKey), MenuHandleKey_Hook));
            });

            CallbackHandler::RegisterCallback(L"cgamex86.dll", []()
            {
                nCgameBase = reinterpret_cast<uintptr_t>(GetModuleHandleW(L"cgamex86.dll"));
                if (!nCgameBase)
                    return;

                const auto nDamage = nCgameBase + cgame::nDamageFeedback;
                if (Matches(nDamage, cgame::bDamageFeedback, sizeof(cgame::bDamageFeedback)))
                    pDamageHook = new SafetyHookInline(safetyhook::create_inline(reinterpret_cast<void*>(nDamage), DamageFeedback_Hook));

                const auto nEvent = nCgameBase + cgame::nEntityEvent;
                if (Matches(nEvent, cgame::bEntityEvent, sizeof(cgame::bEntityEvent)))
                    pEventHook = new SafetyHookMid(safetyhook::create_mid(reinterpret_cast<void*>(nEvent), EntityEvent_Hook));
            });
        };

        PavlovFix::onShutdownEvent() += []() { StopRumble(); };
    }
} Controller;
