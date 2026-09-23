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
    // CG_EntityEvent hands the entity state and the event id over in different registers per game.
    static uintptr_t Eax(const SafetyHookContext& ctx) { return ctx.eax; }
    static uintptr_t Ecx(const SafetyHookContext& ctx) { return ctx.ecx; }
    static uintptr_t Edi(const SafetyHookContext& ctx) { return ctx.edi; }

    using fnRegister = uintptr_t(*)(const SafetyHookContext&);

    struct GameAddresses
    {
        // CG_DamageFeedback, the one place both the predicted and the snapshot path report a hit on
        // the local player. Third argument is the amount.
        uintptr_t nDamageFeedback;

        // CG_EntityEvent. Every shot and every melee the game actually performs passes through here,
        // the local player's predicted ones included.
        uintptr_t nEntityEvent;
        fnRegister pEventState;
        fnRegister pEventId;

        uintptr_t nPlayerState;
        size_t nPsAds;              // 0 at the hip, 1 fully down the sight

        uintptr_t nSnapshot;
        size_t nSnapClient;

        uint8_t bDamageFeedback[7];
        uint8_t bEntityEvent[13];
        size_t nEntityEventSize;

        int32_t nEvFireFirst,   nEvFireLast;
        int32_t nEvMeleeFirst,  nEvMeleeLast;
        int32_t nEvFireMgFirst, nEvFireMgLast;
    };

    // Fire is EV_FIRE_WEAPON through EV_FIRE_WEAPON_LASTSHOT, melee EV_MELEE_SWIPE through
    // EV_MELEE_HIT, mounted EV_FIRE_WEAPON_MG42 through EV_FIRE_QUADBARREL_2. United Offensive
    // inserted events ahead of all three and an EV_FIRE_WEAPONC inside the first.
    static constexpr GameAddresses kBase
    {
        0x0001E510,
        0x000169E0, Eax, Edi,
        0x0011E0B4, 0xA8,
        0x0010B8A8, 0xA4,
        { 0x83, 0xEC, 0x34, 0xDB, 0x44, 0x24, 0x40 },
        { 0x83, 0xEC, 0x14, 0x85, 0xFF, 0x53, 0x55, 0x56, 0x8B, 0xF0 }, 10,
        0x9F, 0xA1,
        0xA4, 0xA6,
        0xA8, 0xAA,
    };

    static constexpr GameAddresses kUO
    {
        0x00025BA0,
        0x00018170, Ecx, Eax,
        0x0026D9E4, 0xD0,
        0x00259548, 0xCC,
        { 0x83, 0xEC, 0x34, 0xDB, 0x44, 0x24, 0x40 },
        { 0x83, 0xEC, 0x18, 0x53, 0x55, 0x56, 0x57, 0x8B, 0xF8, 0x85, 0xFF, 0x8B, 0xF1 }, 13,
        0xA3, 0xA6,
        0xA9, 0xAB,
        0xAD, 0xAF,
    };

    static const auto& g = ForGame(kBase, kUO);

    constexpr size_t nStateNumber = 0x06;
}

// The player is entity 0 in single player, and the server lives in this process.
namespace game
{
    struct GameAddresses
    {
        uintptr_t nEntities;
        size_t nEntityHealth;
    };

    static constexpr GameAddresses kBase{ 0x0012FA80, 0x1D8 };
    static constexpr GameAddresses kUO{ 0x001549C0, 0x1E0 };

    static const auto& g = ForGame(kBase, kUO);
}

namespace ui
{
    struct GameAddresses
    {
        // UI_SetActiveMenu opens "pregame" for id 7 and "briefing" for id 15, the two halves of the
        // click to start page. Neither has a focusable item, so only a click reaches them.
        uintptr_t nActiveMenu;

        uintptr_t nMenuHandleKey;     // cdecl(menu, key, down)
        uintptr_t nListBoxHandleKey;  // item in edi, cdecl(key, down, force)
        uintptr_t nRunScript;         // script in edx, cdecl(item)

        size_t nMenuItemCount;
        size_t nMenuItems;
        size_t nItemFlags;
        size_t nItemType;
        size_t nItemTypeData;
        size_t nListDoubleClick;
    };

    static constexpr GameAddresses kBase
    {
        0x001BD394,
        0x00011E20, 0x00010430, 0x0000F750,
        0xC0, 0x510, 0x48, 0xC8, 0x254, 0xE0,
    };

    static constexpr GameAddresses kUO
    {
        0x001BE418,
        0x000123F0, 0x00010950, 0x0000FCD0,
        0xC4, 0x520, 0x4C, 0xCC, 0x258, 0xE0,
    };

    static const auto& g = ForGame(kBase, kUO);

    constexpr int32_t nMenuPregame = 7;
    constexpr int32_t nMenuBriefing = 15;

    constexpr int32_t nTypeListBox = 6;
    constexpr int32_t nTypeYesNo = 11;
    constexpr int32_t nTypeMulti = 12;
    constexpr int32_t nFlagFocus = 2;

    // multiDef_t, the same in both games.
    constexpr size_t nMultiStrings = 0x000;
    constexpr size_t nMultiLabels  = 0x080;
    constexpr size_t nMultiValues  = 0x100;
    constexpr size_t nMultiCount   = 0x180;
}

namespace engine
{
    struct GameAddresses
    {
        uintptr_t nInFrame;          // IN_Frame, once per main loop iteration
        uintptr_t nJoystickMove;     // CL_JoystickMove(ecx = usercmd_t*)
        uintptr_t nCbufExecuteText;
        uintptr_t nSysQueEvent;

        uintptr_t nViewAngles;       // float[3], pitch yaw roll
        uintptr_t nKeyCatchers;      // nonzero while a menu or the console owns input
        uintptr_t nClientState;      // 3 and 4 are the video and the briefing page
        uintptr_t nCameraActive;     // nonzero while a scripted camera owns the view
        uintptr_t nFrameTime;        // cls.frametime, milliseconds
        uintptr_t nYawSpeedCvar;
        uintptr_t nPitchSpeedCvar;

        uint8_t bInFrame[10];
        uint8_t bJoystickMove[13];
        uint8_t bCbufExecute[9];
        uint8_t bSysQueEvent[12];
    };

    static constexpr GameAddresses kBase
    {
        0x00450870, 0x0040A900, 0x00420AC0, 0x004522E0,
        0x0142F304, 0x01439264, 0x01439260, 0x0142F314, 0x01439380, 0x01423C54, 0x01423C6C,
        { 0xE8, 0x7B, 0x02, 0x00, 0x00, 0xA1, 0x24, 0x61, 0x8D, 0x00 },
        { 0xA1, 0x70, 0x3C, 0x42, 0x01, 0x8B, 0x50, 0x20, 0xA1, 0x90, 0xCE, 0x86, 0x00 },
        { 0x8B, 0x44, 0x24, 0x04, 0x83, 0xE8, 0x00, 0x74, 0x2D },
        { 0x8B, 0x0D, 0x70, 0xEA, 0x52, 0x01, 0x8B, 0x15, 0x84, 0x02, 0x53, 0x01 },
    };

    static constexpr GameAddresses kUO
    {
        0x00452B30, 0x0040B6F0, 0x00421FB0, 0x00454590,
        0x0483736C, 0x04842104, 0x04842100, 0x0483737C, 0x04842220, 0x048CD5AC, 0x048CD5C8,
        { 0xE8, 0x6B, 0x02, 0x00, 0x00, 0xA1, 0xE4, 0xF7, 0x8E, 0x00 },
        { 0xA1, 0xCC, 0xD5, 0x8C, 0x04, 0x8B, 0x50, 0x20, 0xA1, 0xD0, 0x9F, 0x87, 0x00 },
        { 0x8B, 0x44, 0x24, 0x04, 0x83, 0xE8, 0x00, 0x74, 0x2D },
        { 0x8B, 0x0D, 0x20, 0xE2, 0x7B, 0x04, 0x8B, 0x15, 0x44, 0xFA, 0x7B, 0x04 },
    };

    static const auto& g = ForGame(kBase, kUO);

    constexpr size_t nCvarValue = 0x1C;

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
    if (*reinterpret_cast<int32_t*>(engine::g.nCameraActive) != 0)
        return false;

    const auto nGame = reinterpret_cast<uintptr_t>(GetModuleHandleW(GameDll()));
    return nGame && *reinterpret_cast<int32_t*>(nGame + game::g.nEntities + game::g.nEntityHealth) > 0;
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
    reinterpret_cast<fnCbufExecuteText>(engine::g.nCbufExecuteText)(engine::nExecAppend, szCommand);
}

// Sys_QueEvent takes its timestamp in EAX and the rest on the stack. Zero makes it stamp the event
// itself, which is what the engine's own callers do for input.
static void QueueEvent(int32_t nType, int32_t nValue, int32_t nValue2)
{
    const uintptr_t pFunction = engine::g.nSysQueEvent;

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

    const auto nMenu = *reinterpret_cast<int32_t*>(nUiBase + ui::g.nActiveMenu);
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
    const auto nState = cgame::g.pEventState(ctx);

    if (!nCgameBase || !nState)
        return;

    const auto pSnapshot = *reinterpret_cast<uint8_t**>(nCgameBase + cgame::g.nSnapshot);
    if (!pSnapshot)
        return;

    const auto pState = reinterpret_cast<uint8_t*>(nState);
    if (*reinterpret_cast<uint16_t*>(pState + cgame::nStateNumber) !=
        *reinterpret_cast<uint32_t*>(pSnapshot + cgame::g.nSnapClient))
        return;

    const auto nEvent = static_cast<int32_t>(cgame::g.pEventId(ctx));
    const auto nNow = GetTickCount64();

    if (nNow < nNextEventRumble)
        return;

    if ((nEvent >= cgame::g.nEvFireFirst && nEvent <= cgame::g.nEvFireLast) ||
        (nEvent >= cgame::g.nEvFireMgFirst && nEvent <= cgame::g.nEvFireMgLast))
    {
        nNextEventRumble = nNow + 45;
        Rumble(0.30f, 0.55f, 70);
    }
    else if (nEvent >= cgame::g.nEvMeleeFirst && nEvent <= cgame::g.nEvMeleeLast)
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
    const auto nCount = *reinterpret_cast<int32_t*>(nMenu + ui::g.nMenuItemCount);
    const auto ppItems = reinterpret_cast<void**>(nMenu + ui::g.nMenuItems);

    for (int32_t i = 0; i < nCount; i++)
        if (ppItems[i] && *reinterpret_cast<int32_t*>(reinterpret_cast<uintptr_t>(ppItems[i]) + ui::g.nItemType) == ui::nTypeListBox)
            return ppItems[i];

    return nullptr;
}

static bool HasFocusedItem(void* pMenu)
{
    const auto nMenu = reinterpret_cast<uintptr_t>(pMenu);
    const auto nCount = *reinterpret_cast<int32_t*>(nMenu + ui::g.nMenuItemCount);
    const auto ppItems = reinterpret_cast<void**>(nMenu + ui::g.nMenuItems);

    for (int32_t i = 0; i < nCount; i++)
    {
        const auto nItem = reinterpret_cast<uintptr_t>(ppItems[i]);
        if (nItem && (*reinterpret_cast<int32_t*>(nItem + ui::g.nItemFlags) & ui::nFlagFocus) &&
            *reinterpret_cast<int32_t*>(nItem + ui::g.nItemType) != ui::nTypeListBox)
            return true;
    }

    return false;
}

static void ListBoxKey(void* pItem, int32_t nKey)
{
    const uintptr_t pFunction = nUiBase + ui::g.nListBoxHandleKey;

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
    const auto pData = *reinterpret_cast<void**>(reinterpret_cast<uintptr_t>(pItem) + ui::g.nItemTypeData);
    if (!pData)
        return;

    const auto pScript = *reinterpret_cast<const char**>(reinterpret_cast<uintptr_t>(pData) + ui::g.nListDoubleClick);
    if (!pScript || !*pScript)
        return;

    const uintptr_t pFunction = nUiBase + ui::g.nRunScript;

    __asm
    {
        mov edx, pScript
        push pItem
        call pFunction
        add esp, 4
    }
}

static uintptr_t FocusedOption(void* pMenu)
{
    if (!pMenu)
        return 0;

    const auto nMenu = reinterpret_cast<uintptr_t>(pMenu);
    const auto nCount = *reinterpret_cast<int32_t*>(nMenu + ui::g.nMenuItemCount);
    const auto ppItems = reinterpret_cast<void**>(nMenu + ui::g.nMenuItems);

    for (int32_t i = 0; i < nCount; i++)
    {
        const auto nItem = reinterpret_cast<uintptr_t>(ppItems[i]);
        if (!nItem || !(*reinterpret_cast<int32_t*>(nItem + ui::g.nItemFlags) & ui::nFlagFocus))
            continue;

        const auto nType = *reinterpret_cast<int32_t*>(nItem + ui::g.nItemType);
        return nType == ui::nTypeYesNo || nType == ui::nTypeMulti ? nItem : 0;
    }

    return 0;
}

// The stock handlers only step forward, on Enter or a click with the cursor over the row. The row is
// stretched under the cursor for one Enter, and a list is reversed for that press to step back.
static void CycleOption(void* pMenu, uintptr_t nItem, bool bBack)
{
    const auto pRect = reinterpret_cast<float*>(nItem);
    float aRect[4];
    std::memcpy(aRect, pRect, sizeof(aRect));
    pRect[0] = pRect[1] = -1e6f;
    pRect[2] = pRect[3] = 2e6f;

    const auto nMulti = *reinterpret_cast<int32_t*>(nItem + ui::g.nItemType) == ui::nTypeMulti ? *reinterpret_cast<uintptr_t*>(nItem + ui::g.nItemTypeData) : 0;
    const auto nCount = nMulti ? *reinterpret_cast<int32_t*>(nMulti + ui::nMultiCount) : 0;
    const auto Flip = [&]()
    {
        std::reverse(reinterpret_cast<const char**>(nMulti + ui::nMultiStrings), reinterpret_cast<const char**>(nMulti + ui::nMultiStrings) + nCount);
        std::reverse(reinterpret_cast<const char**>(nMulti + ui::nMultiLabels), reinterpret_cast<const char**>(nMulti + ui::nMultiLabels) + nCount);
        std::reverse(reinterpret_cast<float*>(nMulti + ui::nMultiValues), reinterpret_cast<float*>(nMulti + ui::nMultiValues) + nCount);
    };

    if (bBack && nCount > 0)
        Flip();

    pMenuKeyHook->ccall<void>(pMenu, engine::nKeyEnter, 1);

    if (bBack && nCount > 0)
        Flip();

    std::memcpy(pRect, aRect, sizeof(aRect));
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

    // Left and right otherwise move between rows like up and down.
    if (nKey == engine::nKeyLeftArrow || nKey == engine::nKeyRightArrow)
    {
        if (const auto nItem = FocusedOption(pMenu))
        {
            if (nDown)
                CycleOption(pMenu, nItem, nKey == engine::nKeyLeftArrow);
            return;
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
    const auto nState = *reinterpret_cast<int32_t*>(engine::g.nClientState);
    const auto bMenu = *reinterpret_cast<int32_t*>(engine::g.nKeyCatchers) != 0;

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

    const auto pAngles = reinterpret_cast<float*>(engine::g.nViewAngles);
    const auto fDelta = *reinterpret_cast<int32_t*>(engine::g.nFrameTime) * 0.001f;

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

    const auto pYawSpeed = *reinterpret_cast<uintptr_t*>(engine::g.nYawSpeedCvar);
    const auto pPitchSpeed = *reinterpret_cast<uintptr_t*>(engine::g.nPitchSpeedCvar);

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
        ? std::clamp(*reinterpret_cast<float*>(nCgameBase + cgame::g.nPlayerState + cgame::g.nPsAds), 0.0f, 1.0f)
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
        if (Matches(engine::g.nInFrame, engine::g.bInFrame, sizeof(engine::g.bInFrame)) &&
            Matches(engine::g.nJoystickMove, engine::g.bJoystickMove, sizeof(engine::g.bJoystickMove)) &&
            Matches(engine::g.nCbufExecuteText, engine::g.bCbufExecute, sizeof(engine::g.bCbufExecute)) &&
            Matches(engine::g.nSysQueEvent, engine::g.bSysQueEvent, sizeof(engine::g.bSysQueEvent)))
        {
            StartPadThread();

            InFrameHook = safetyhook::create_inline(reinterpret_cast<void*>(engine::g.nInFrame), InFrame_Hook);
            JoystickMoveHook = safetyhook::create_inline(reinterpret_cast<void*>(engine::g.nJoystickMove), JoystickMove_Hook);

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
            CallbackHandler::RegisterCallback(UiDll(), []()
            {
                nUiBase = reinterpret_cast<uintptr_t>(GetModuleHandleW(UiDll()));
                if (!nUiBase)
                    return;

                pMenuKeyHook = new SafetyHookInline(safetyhook::create_inline(reinterpret_cast<void*>(nUiBase + ui::g.nMenuHandleKey), MenuHandleKey_Hook));
            });

            CallbackHandler::RegisterCallback(CgameDll(), []()
            {
                nCgameBase = reinterpret_cast<uintptr_t>(GetModuleHandleW(CgameDll()));
                if (!nCgameBase)
                    return;

                const auto nDamage = nCgameBase + cgame::g.nDamageFeedback;
                if (Matches(nDamage, cgame::g.bDamageFeedback, sizeof(cgame::g.bDamageFeedback)))
                    pDamageHook = new SafetyHookInline(safetyhook::create_inline(reinterpret_cast<void*>(nDamage), DamageFeedback_Hook));

                const auto nEvent = nCgameBase + cgame::g.nEntityEvent;
                if (Matches(nEvent, cgame::g.bEntityEvent, cgame::g.nEntityEventSize))
                    pEventHook = new SafetyHookMid(safetyhook::create_mid(reinterpret_cast<void*>(nEvent), EntityEvent_Hook));
            });
        };

        PavlovFix::onShutdownEvent() += []() { StopRumble(); };
    }
} Controller;
