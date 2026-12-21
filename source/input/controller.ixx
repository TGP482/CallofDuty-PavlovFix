module;

#include <common.hxx>
#include <SDL3/SDL.h>
#include <atomic>
#include <bit>
#include <cstring>
#include <format>
#include <optional>
#include <span>
#include <string_view>

export module controller;

import common;
import settings;
import aimassist;
import fov;
import logging;

// The PC release shipped without pad support. The engine keeps Quake 3's winmm joystick behind
// in_joystick, but it only emits arrow keys and a scaled mouse delta, so there is no analog move,
// no triggers and no second stick. SDL reads the pad here instead and pushes it straight into the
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
        // entityState number, a short in single player and an int up front in multiplayer.
        size_t nStateNumber;
        // Snapshot health, multiplayer only: there the server is not in this process.
        size_t nSnapHealth;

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
        0x0010B8A8, 0xA4, 0x06, 0,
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
        0x00259548, 0xCC, 0x06, 0,
        { 0x83, 0xEC, 0x34, 0xDB, 0x44, 0x24, 0x40 },
        { 0x83, 0xEC, 0x18, 0x53, 0x55, 0x56, 0x57, 0x8B, 0xF8, 0x85, 0xFF, 0x8B, 0xF1 }, 13,
        0xA3, 0xA6,
        0xA9, 0xAB,
        0xAD, 0xAF,
    };

    // Multiplayer keeps the event numbers of its own game's single player.
    static constexpr GameAddresses kBaseMP
    {
        0x00029B60,
        0x0001EE90, Eax, Edi,
        0x0020AF14, 0xB8,
        0x001E5F20, 0xB8, 0x00, 0x100,
        { 0x83, 0xEC, 0x34, 0xDB, 0x44, 0x24, 0x40 },
        { 0x83, 0xEC, 0x14, 0x85, 0xFF, 0x53, 0x55, 0x56, 0x8B, 0xF0 }, 10,
        0x9F, 0xA1,
        0xA4, 0xA6,
        0xA8, 0xAA,
    };

    static constexpr GameAddresses kUOMP
    {
        0x00034AC0,
        0x00022810, Ecx, Eax,
        0x004831C4, 0xE0,
        0x00459160, 0xE0, 0x00, 0x128,
        { 0x83, 0xEC, 0x34, 0xDB, 0x44, 0x24, 0x40 },
        { 0x83, 0xEC, 0x18, 0x53, 0x55, 0x56, 0x57, 0x8B, 0xF8, 0x85, 0xFF, 0x8B, 0xF1 }, 13,
        0xA3, 0xA6,
        0xA9, 0xAB,
        0xAD, 0xAF,
    };

    static const auto& g = ForGame(kBase, kUO, kBaseMP, kUOMP);
}

// The player is entity 0 in single player, and the server lives in this process. Not in multiplayer.
namespace game
{
    struct GameAddresses
    {
        uintptr_t nEntities;
        size_t nEntityHealth;
        size_t nEntitySize;
        size_t nEntityClient;
        size_t nEntityItem;
        size_t nClientHint;       // entity the use hint is up for, a short
        uintptr_t nUseHoldTime;   // g_useholdtime's value, how long a weapon pickup takes
    };

    static constexpr GameAddresses kBase{ 0x0012FA80, 0x1D8, 0x2C8, 0x104, 0x240, 0x3AC, 0x00297E0C };
    static constexpr GameAddresses kUO{ 0x001549C0, 0x1E0, 0x2D0, 0x108, 0x248, 0x5EC, 0x002C114C };
    static constexpr GameAddresses kNone{};

    constexpr uint8_t nTypeItem = 2;
    constexpr uint16_t nEntityNone = 0x7FF;

    // gitem_t
    constexpr size_t nItemKind = 0x20;
    constexpr int32_t nItemWeapon = 1;

    static const auto& g = ForGame(kBase, kUO, kNone, kNone);
}

namespace ui
{
    // Item_ListBox_HandleKey takes the item in edi and cdecl(key, down, force) in single player.
    // Multiplayer moves the item to ecx and the key to eax and keeps cdecl(down, force), United
    // Offensive's cdecl(force) alone.
    enum class ListBoxCall
    {
        ItemInEdi,
        DownAndForce,
        ForceOnly,
    };

    struct GameAddresses
    {
        // UI_SetActiveMenu opens "pregame" for id 7 and "briefing" for id 15, the two halves of the
        // click to start page. Neither has a focusable item, so only a click reaches them.
        // Multiplayer has no such page.
        uintptr_t nActiveMenu;

        uintptr_t nMenuHandleKey;     // cdecl(menu, key, down)
        uintptr_t nListBoxHandleKey;
        ListBoxCall eListBoxCall;
        uintptr_t nRunScript;         // script in edx, cdecl(item)

        size_t nMenuItemCount;
        size_t nMenuItems;
        size_t nItemFlags;
        size_t nItemType;
        size_t nItemTypeData;
        size_t nListDoubleClick;
        uintptr_t nWaitingForKey;     // g_waitingForKey, set while a bind row captures a key

        // Single player only. Zero leaves the pad menus as they were.
        uintptr_t nMenuGetFocused;    // no args, returns the topmost menu holding focus
        uintptr_t nMenuMouseMove;     // cdecl(menu, x, y)
        uintptr_t nCursorDraw;        // UI_Refresh's cursor draw, skipped up to nCursorDrawEnd
        uintptr_t nCursorDrawEnd;
        size_t nMenuCursorItem;
        size_t nItemMouseEnter;
        size_t nItemMouseExit;
        uintptr_t nTextFocus;         // Item_SetFocus's text item cursor test, jumped to the focus at nTextFocusEnd
        uintptr_t nTextFocusEnd;
        size_t nItemText;
        size_t nItemAction;
        uintptr_t nOpenMenuCount;
        uintptr_t nOpenMenus;         // topmost last
    };

    static constexpr GameAddresses kBase
    {
        0x001BD394,
        0x00011E20, 0x00010430, ListBoxCall::ItemInEdi, 0x0000F750,
        0xC0, 0x510, 0x48, 0xC8, 0x254, 0xE0, 0x001BD358,
        0x00015390, 0x00015580, 0x00007FDA, 0x00008014,
        0xC8, 0x100, 0x104,
        0x0000FA27, 0x0000FAA2, 0xE8, 0x108, 0x001BD36C, 0x0021A460,
    };

    static constexpr GameAddresses kUO
    {
        0x001BE418,
        0x000123F0, 0x00010950, ListBoxCall::ItemInEdi, 0x0000FCD0,
        0xC4, 0x520, 0x4C, 0xCC, 0x258, 0xE0, 0x001BE42C,
        0x000159B0, 0x00015BA0, 0x00008301, 0x0000833C,
        0xCC, 0x104, 0x108,
        0x0000FF97, 0x00010003, 0xEC, 0x10C, 0x001BE440, 0x001E5140,
    };

    static constexpr GameAddresses kBaseMP
    {
        0,
        0x00014210, 0x000126D0, ListBoxCall::DownAndForce, 0x000119F0,
        0xC0, 0x50C, 0x48, 0xC8, 0x254, 0xE0, 0x001C04A8,
    };

    static constexpr GameAddresses kUOMP
    {
        0,
        0x00016C00, 0x00014FE0, ListBoxCall::ForceOnly, 0x00014230,
        0xC0, 0x510, 0x48, 0xC8, 0x254, 0xE0, 0x001C46C8,
    };

    static const auto& g = ForGame(kBase, kUO, kBaseMP, kUOMP);

    constexpr int32_t nMenuPregame = 7;
    constexpr int32_t nMenuBriefing = 15;

    constexpr int32_t nTypeListBox = 6;
    constexpr int32_t nTypeYesNo = 11;
    constexpr int32_t nTypeMulti = 12;
    constexpr int32_t nTypeBind = 13;

    // Menus and items share the window name and flags. A decoration takes no focus.
    constexpr size_t nWindowName = 0x20;
    constexpr int32_t nFlagMouseOver = 1;
    constexpr int32_t nFlagFocus = 2;
    constexpr int32_t nFlagVisible = 4;
    constexpr int32_t nFlagDecoration = 0x10;

    // itemDef_t keeps its measured text width this far before its type.
    constexpr size_t nTextWidthBeforeType = 8;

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
        uintptr_t nClientState;
        int32_t nStateVideo;
        int32_t nStateBriefing;      // -1 in multiplayer, which has none
        uintptr_t nCameraActive;     // nonzero while a scripted camera owns the view, 0 for none
        uintptr_t nFrameTime;        // cls.frametime, milliseconds
        uintptr_t nYawSpeedCvar;
        uintptr_t nPitchSpeedCvar;
        uintptr_t nStanceCvar;       // cl_stance

        uint8_t bInFrame[10];
        uint8_t bJoystickMove[13];
        uint8_t bSysQueEvent[12];
    };

    static constexpr GameAddresses kBase
    {
        0x00450870, 0x0040A900, 0x00420AC0, 0x004522E0,
        0x0142F304, 0x01439264, 0x01439260, 3, 4, 0x0142F314, 0x01439380, 0x01423C54, 0x01423C6C, 0x01423C48,
        { 0xE8, 0x7B, 0x02, 0x00, 0x00, 0xA1, 0x24, 0x61, 0x8D, 0x00 },
        { 0xA1, 0x70, 0x3C, 0x42, 0x01, 0x8B, 0x50, 0x20, 0xA1, 0x90, 0xCE, 0x86, 0x00 },
        { 0x8B, 0x0D, 0x70, 0xEA, 0x52, 0x01, 0x8B, 0x15, 0x84, 0x02, 0x53, 0x01 },
    };

    static constexpr GameAddresses kUO
    {
        0x00452B30, 0x0040B6F0, 0x00421FB0, 0x00454590,
        0x0483736C, 0x04842104, 0x04842100, 3, 4, 0x0483737C, 0x04842220, 0x048CD5AC, 0x048CD5C8, 0x048CD5A0,
        { 0xE8, 0x6B, 0x02, 0x00, 0x00, 0xA1, 0xE4, 0xF7, 0x8E, 0x00 },
        { 0xA1, 0xCC, 0xD5, 0x8C, 0x04, 0x8B, 0x50, 0x20, 0xA1, 0xD0, 0x9F, 0x87, 0x00 },
        { 0x8B, 0x0D, 0x20, 0xE2, 0x7B, 0x04, 0x8B, 0x15, 0x44, 0xFA, 0x7B, 0x04 },
    };

    // Multiplayer plays videos at state 7 and never moves the camera for a script.
    static constexpr GameAddresses kBaseMP
    {
        0x00466DA0, 0x0040BC40, 0x0042A180, 0x00468930,
        0x01493BE0, 0x015B8AA4, 0x015B8AA0, 7, -1, 0, 0x015B8BBC, 0x01488814, 0x01488830, 0x01488808,
        { 0xE8, 0x7B, 0x02, 0x00, 0x00, 0xA1, 0xA4, 0xB3, 0x93, 0x00 },
        { 0xA1, 0x34, 0x88, 0x48, 0x01, 0x8B, 0x50, 0x20, 0xA1, 0x40, 0xBB, 0x8B, 0x00 },
        { 0x8B, 0x0D, 0x1C, 0x45, 0x99, 0x01, 0x8B, 0x15, 0x24, 0x5D, 0x99, 0x01 },
    };

    static constexpr GameAddresses kUOMP
    {
        0x00469E50, 0x0040C210, 0x0042BCF0, 0x0046BA10,
        0x0496379C, 0x04AD3D64, 0x04AD3D60, 7, -1, 0, 0x04AD3E7C, 0x04E1CBCC, 0x04E1CBE8, 0x04E1CBC0,
        { 0xE8, 0x6B, 0x02, 0x00, 0x00, 0xA1, 0xC4, 0xDB, 0x9C, 0x00 },
        { 0xA1, 0xEC, 0xCB, 0xE1, 0x04, 0x8B, 0x50, 0x20, 0xA1, 0xE0, 0xDE, 0x8C, 0x00 },
        { 0x8B, 0x0D, 0x40, 0xBC, 0x89, 0x04, 0x8B, 0x15, 0x64, 0xD4, 0x89, 0x04 },
    };

    static const auto& g = ForGame(kBase, kUO, kBaseMP, kUOMP);

    constexpr size_t nCvarValue = 0x1C;
    constexpr size_t nCvarInteger = 0x20;

    // cl_stance
    constexpr int32_t nStand  = 0;
    constexpr int32_t nCrouch = 1;
    constexpr int32_t nProne  = 2;

    // usercmd_t forwardmove and rightmove, signed bytes.
    constexpr size_t nCmdForward = 0x14;
    constexpr size_t nCmdRight = 0x15;

    constexpr int32_t nExecAppend = 2;
    constexpr int32_t nEventKey   = 1;
    constexpr int32_t nEventChar  = 2;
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

using fnCbufExecuteText = void(__cdecl*)(int32_t, const char*);

export enum Button
{
    BTN_A, BTN_B, BTN_X, BTN_Y,
    BTN_LB, BTN_RB, BTN_LT, BTN_RT,
    BTN_BACK, BTN_START, BTN_LS, BTN_RS,
    BTN_UP, BTN_DOWN, BTN_LEFT, BTN_RIGHT,
    BTN_COUNT,
};

// The triggers are axes, read apart.
static constexpr SDL_GamepadButton aSdlButtons[BTN_COUNT] =
{
    SDL_GAMEPAD_BUTTON_SOUTH, SDL_GAMEPAD_BUTTON_EAST, SDL_GAMEPAD_BUTTON_WEST, SDL_GAMEPAD_BUTTON_NORTH,
    SDL_GAMEPAD_BUTTON_LEFT_SHOULDER, SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER,
    SDL_GAMEPAD_BUTTON_INVALID, SDL_GAMEPAD_BUTTON_INVALID,
    SDL_GAMEPAD_BUTTON_BACK, SDL_GAMEPAD_BUTTON_START, SDL_GAMEPAD_BUTTON_LEFT_STICK, SDL_GAMEPAD_BUTTON_RIGHT_STICK,
    SDL_GAMEPAD_BUTTON_DPAD_UP, SDL_GAMEPAD_BUTTON_DPAD_DOWN, SDL_GAMEPAD_BUTTON_DPAD_LEFT, SDL_GAMEPAD_BUTTON_DPAD_RIGHT,
};

export struct PadState
{
    uint16_t nButtons;
    float fLeftX, fLeftY, fRightX, fRightY;
    bool bConnected;
};

static std::mutex mutexPad;
static PadState padShared{};

export PadState LatestPad()
{
    std::scoped_lock lock(mutexPad);
    return padShared;
}

static constexpr float fVibrationScale = 1.5f;
static constexpr float fAdsSensitivity = 0.6f;
static constexpr float fStickDeadzone = 0.24f;
static constexpr int32_t nTriggerThreshold = 30;

static std::atomic<int32_t> nStickLayout = 0;
static std::atomic<int32_t> nButtonLayout = 0;
static std::atomic<float> fSensitivity = 5.0f;
static std::atomic<bool> bInvertX = false;
static std::atomic<bool> bInvertY = false;
static std::atomic<int32_t> nVibration = 100;

// Last device touched. Mouse and keyboard clear it.
static std::atomic<bool> bPadActive = false;

export void SetPadActive(bool bActive)
{
    bPadActive = bActive;
}

export bool IsPadActive()
{
    return bPadActive;
}

// Written by the tick, read by the usercmd hook on the same thread.
static float fMoveForward = 0.0f;
static float fMoveRight = 0.0f;
static float fLookX = 0.0f;
static float fLookY = 0.0f;

static std::atomic<uint64_t> nRumbleUntil = 0;

// First pad plugged in plays until unplugged. Only the pad thread opens and closes it.
static std::atomic<SDL_Gamepad*> pPad = nullptr;

static void SetVibration(float fLeft, float fRight)
{
    const auto pRumblePad = pPad.load();
    if (!pRumblePad)
        return;

    const auto fStrength = fVibrationScale * nVibration / 100.0f;
    const auto Motor = [fStrength](float f)
    {
        return static_cast<Uint16>(std::clamp(f * fStrength, 0.0f, 1.0f) * 65535.0f);
    };

    // SDL rejects a pad closed meanwhile. Duration 0 holds the motors until the next call.
    SDL_RumbleGamepad(pRumblePad, Motor(fLeft), Motor(fRight), 0);
}

static uintptr_t nCgameBase = 0;
static uintptr_t nUiBase = 0;

// Nothing rumbles while dead or while a scripted camera has the view.
static bool CanRumble()
{
    if (IsMultiplayer())
    {
        if (!nCgameBase)
            return false;

        const auto pSnapshot = *reinterpret_cast<uint8_t**>(nCgameBase + cgame::g.nSnapshot);
        return pSnapshot && *reinterpret_cast<int32_t*>(pSnapshot + cgame::g.nSnapHealth) > 0;
    }

    if (*reinterpret_cast<int32_t*>(engine::g.nCameraActive) != 0)
        return false;

    const auto nGame = reinterpret_cast<uintptr_t>(GetModuleHandleW(GameDll()));
    return nGame && *reinterpret_cast<int32_t*>(nGame + game::g.nEntities + game::g.nEntityHealth) > 0;
}

static void Rumble(float fLeft, float fRight, uint32_t nMilliseconds)
{
    if (!nVibration || !bPadActive || !CanRumble())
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
static void Stick(Sint16 nRawX, Sint16 nRawY, float& fOutX, float& fOutY)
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

static void OpenFirstPad()
{
    int nCount = 0;
    const auto pIds = SDL_GetGamepads(&nCount);
    if (!pIds)
        return;

    if (nCount > 0)
    {
        const auto pOpened = SDL_OpenGamepad(pIds[0]);
        const auto szName = pOpened ? SDL_GetGamepadName(pOpened) : SDL_GetError();
        LogInfo("controller {}: {}", pOpened ? "plugged in" : "failed to open", szName ? szName : "");
        pPad = pOpened;
    }

    SDL_free(pIds);
}

static void UpdatePad()
{
    static bool bRescan = true;

    SDL_PumpEvents();

    SDL_Event event{};
    while (SDL_PeepEvents(&event, 1, SDL_GETEVENT, SDL_EVENT_FIRST, SDL_EVENT_LAST) == 1)
    {
        if (event.type == SDL_EVENT_GAMEPAD_ADDED || event.type == SDL_EVENT_GAMEPAD_REMOVED)
            bRescan = true;
    }

    if (!bRescan)
        return;

    bRescan = false;

    const auto pOld = pPad.load();
    if (pOld && SDL_GamepadConnected(pOld))
        return;

    if (pOld)
    {
        pPad = nullptr;
        SDL_CloseGamepad(pOld);
        LogInfo("controller unplugged");
    }

    OpenFirstPad();
}

// SDL's sticks have y down. Not plain negation, -32768 has no positive.
static Sint16 StickUp(Sint16 nRaw)
{
    return static_cast<Sint16>(-1 - nRaw);
}

static PadState ReadPad()
{
    PadState state{};

    UpdatePad();

    const auto pReadPad = pPad.load();
    if (!pReadPad)
        return state;

    state.bConnected = true;

    const auto nLeftX = SDL_GetGamepadAxis(pReadPad, SDL_GAMEPAD_AXIS_LEFTX);
    const auto nLeftY = StickUp(SDL_GetGamepadAxis(pReadPad, SDL_GAMEPAD_AXIS_LEFTY));
    const auto nRightX = SDL_GetGamepadAxis(pReadPad, SDL_GAMEPAD_AXIS_RIGHTX);
    const auto nRightY = StickUp(SDL_GetGamepadAxis(pReadPad, SDL_GAMEPAD_AXIS_RIGHTY));
    Stick(nLeftX, nLeftY, state.fLeftX, state.fLeftY);
    Stick(nRightX, nRightY, state.fRightX, state.fRightY);

    for (int32_t i = 0; i < BTN_COUNT; i++)
    {
        const auto eButton = aSdlButtons[i];
        if (eButton != SDL_GAMEPAD_BUTTON_INVALID && SDL_GetGamepadButton(pReadPad, eButton))
            state.nButtons |= 1 << i;
    }

    // 0 to 32767 into 0 to 255.
    const auto nLeftTrigger = SDL_GetGamepadAxis(pReadPad, SDL_GAMEPAD_AXIS_LEFT_TRIGGER) >> 7;
    const auto nRightTrigger = SDL_GetGamepadAxis(pReadPad, SDL_GAMEPAD_AXIS_RIGHT_TRIGGER) >> 7;
    if (nLeftTrigger > nTriggerThreshold)
        state.nButtons |= 1 << BTN_LT;
    if (nRightTrigger > nTriggerThreshold)
        state.nButtons |= 1 << BTN_RT;

    return state;
}

// Polling stays off the frame thread.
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
    // SDL's own backends stay on, WGI alone misses pads under Proton and before Windows 10.
    SDL_SetHint(SDL_HINT_JOYSTICK_THREAD, "1");
    SDL_SetHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS, "1");

    if (!SDL_Init(SDL_INIT_GAMEPAD))
    {
        LogWarn("SDL failed to start, no controller: {}", SDL_GetError());
        return;
    }

    std::thread(PadThread).detach();
}

static void Exec(const char* szCommand)
{
    reinterpret_cast<fnCbufExecuteText>(engine::g.nCbufExecuteText)(engine::nExecAppend, szCommand);
}

// Sys_QueEvent takes its timestamp in EAX and the rest on the stack. Zero makes it stamp the event
// itself, which is what the engine's own callers do for input.
export void QueueEvent(int32_t nType, int32_t nValue, int32_t nValue2)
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

static void __cdecl SkipEvent()
{
}

// While the F10 panel holds input, presses, typed characters and mouse motion are dropped. Releases
// still go through, so nothing stays held behind it.
static void SysQueEvent_Hook(SafetyHookContext& ctx)
{
    if (!GameInputBlocked())
        return;

    // Return address first, then type, value and value2.
    const auto* pArgs = reinterpret_cast<const int32_t*>(ctx.esp);
    const auto nType = pArgs[1];
    const auto bPress = nType == engine::nEventKey && pArgs[3] != 0;

    if (bPress || nType == engine::nEventChar || nType == engine::nEventMouse)
        ctx.eip = reinterpret_cast<uintptr_t>(&SkipEvent);
}

static void Tap(int32_t nKey)
{
    QueueEvent(engine::nEventKey, nKey, 1);
    QueueEvent(engine::nEventKey, nKey, 0);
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

// A, RT or Start click through a video or the click to start page.
static constexpr uint16_t nSkipButtons = (1 << BTN_A) | (1 << BTN_RT) | (1 << BTN_START);

static constexpr uint32_t nProneHoldMilliseconds = 300;
// As the Xbox 360 version: a tap of X reloads, a hold picks the weapon up. The PC takes 10.
static constexpr int32_t nUseHoldMilliseconds = 250;
static constexpr uint32_t nRepeatDelayMilliseconds = 350;
static constexpr uint32_t nRepeatRateMilliseconds = 120;

static uint16_t nHeldButtons = 0;
static uint16_t nHeldGameButtons = 0;
static uint64_t nStancePressedAt = 0;
static int32_t nStanceBefore = engine::nStand;
static bool bStanceHeld = false;
static uint64_t nUsePressedAt = 0;
static bool bReloadOnTap = false;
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

export struct PadBinding
{
    int32_t nButton;
    bool bHold;
};

// What TickGame and UpdateStance send outside aActions. Prone is B held.
static constexpr std::pair<std::string_view, PadBinding> aOtherBindings[] =
{
    { "+activate",    { BTN_X, false } },
    { "+reload",      { BTN_X, false } },
    { "togglecrouch", { BTN_B, false } },
    { "gocrouch",     { BTN_B, false } },
    { "lowerstance",  { BTN_B, false } },
    { "+movedown",    { BTN_B, false } },
    { "goprone",      { BTN_B, true  } },
    { "toggleprone",  { BTN_B, true  } },
    { "+prone",       { BTN_B, true  } },
    { "+moveup",      { BTN_A, false } },
    { "raisestance",  { BTN_A, false } },
    { "toggle cl_run",       { BTN_LT, true  } },
    { "weaponslot primary",  { BTN_Y,  false } },
    { "weaponslot primaryb", { BTN_Y,  false } },
    { "weaponslot grenade",  { BTN_Y,  false } },
};

// The button a command sits on, for prompts. The layout only swaps pairs, so the same swap maps it back.
export std::optional<PadBinding> PadBindingFor(std::string_view command)
{
    std::optional<PadBinding> binding;
    for (const auto& action : aActions)
    {
        const std::string_view press(action.szPress);
        if (!binding && press.substr(0, press.size() - 1) == command)
            binding = PadBinding{ action.nButton, false };
    }

    for (const auto& [name, other] : aOtherBindings)
    {
        if (!binding && name == command)
            binding = other;
    }

    if (binding)
        binding->nButton = std::countr_zero(ApplyLayout(static_cast<uint16_t>(1 << binding->nButton)));
    return binding;
}

export bool IsSouthpaw()
{
    return nStickLayout == 1;
}

static void ReleaseUse()
{
    Exec("-activate\n");
    Exec("-reload\n");
}

// Whatever is held has to let go on the way into a menu, or the game keeps firing behind it.
static void ReleaseGameButtons()
{
    for (const auto& action : aActions)
        if (action.szRelease && (nHeldGameButtons & (1 << action.nButton)))
            Exec(action.szRelease);

    if (nHeldGameButtons & (1 << BTN_X))
        ReleaseUse();

    nHeldGameButtons = 0;
    bStanceHeld = false;
    bAdsHeld = false;
    fMoveForward = fMoveRight = fLookX = fLookY = 0.0f;

    StopRumble();
}

// Southpaw swaps the sticks: move and menu navigation on one, look and the menu cursor on the other.
struct Sticks
{
    float fMoveX;
    float fMoveY;
    float fLookX;
    float fLookY;
};

static Sticks SplitSticks(const PadState& state)
{
    const auto bSouthpaw = IsSouthpaw();

    Sticks sticks{};
    sticks.fMoveX = bSouthpaw ? state.fRightX : state.fLeftX;
    sticks.fMoveY = bSouthpaw ? state.fRightY : state.fLeftY;
    sticks.fLookX = bSouthpaw ? state.fLeftX : state.fRightX;
    sticks.fLookY = bSouthpaw ? state.fLeftY : state.fRightY;
    return sticks;
}

static int32_t Stance()
{
    const auto nCvar = *reinterpret_cast<uintptr_t*>(engine::g.nStanceCvar);
    return nCvar ? *reinterpret_cast<int32_t*>(nCvar + engine::nCvarInteger) : engine::nStand;
}

static void SetStance(int32_t nStance)
{
    Exec(std::format("set cl_stance {}\n", nStance).c_str());
}

// Call of Duty 2's +stance. A press crouches at once. Letting go stands up only if it began crouched, and
// a hold goes prone, or stands up from prone.
static void UpdateStance(uint16_t nPressed, uint16_t nReleased, uint64_t nNow)
{
    if (nPressed & (1 << BTN_B))
    {
        nStanceBefore = Stance();
        nStancePressedAt = nNow;
        bStanceHeld = true;
        if (nStanceBefore != engine::nCrouch)
            SetStance(engine::nCrouch);
        return;
    }

    if (!bStanceHeld)
        return;

    if (nReleased & (1 << BTN_B))
    {
        bStanceHeld = false;
        if (nStanceBefore == engine::nCrouch)
            SetStance(engine::nStand);
    }
    else if (nNow - nStancePressedAt >= nProneHoldMilliseconds)
    {
        bStanceHeld = false;
        SetStance(nStanceBefore == engine::nProne ? engine::nStand : engine::nProne);
    }
}

static uintptr_t GameBase()
{
    return IsMultiplayer() ? 0 : reinterpret_cast<uintptr_t>(GetModuleHandleW(GameDll()));
}

// The keyboard keeps the game's own hold time.
static void UpdateUseHoldTime()
{
    static int32_t nStock = 0;
    const auto nGame = GameBase();
    if (!nGame)
        return;

    auto& nHoldTime = *reinterpret_cast<int32_t*>(nGame + game::g.nUseHoldTime);
    if (bPadActive && nHoldTime != nUseHoldMilliseconds)
    {
        nStock = nHoldTime;
        nHoldTime = nUseHoldMilliseconds;
    }
    else if (!bPadActive && nHoldTime == nUseHoldMilliseconds)
    {
        nHoldTime = nStock;
    }
}

static bool IsLookingAtWeapon()
{
    const auto nGame = GameBase();
    if (!nGame)
        return false;

    const auto nPlayer = nGame + game::g.nEntities;
    const auto nClient = *reinterpret_cast<uintptr_t*>(nPlayer + game::g.nEntityClient);
    if (!nClient)
        return false;

    const auto nHint = *reinterpret_cast<uint16_t*>(nClient + game::g.nClientHint);
    if (nHint >= game::nEntityNone)
        return false;

    const auto nEntity = nPlayer + nHint * game::g.nEntitySize;
    if (*reinterpret_cast<uint8_t*>(nEntity) != game::nTypeItem)
        return false;

    const auto nItem = *reinterpret_cast<uintptr_t*>(nEntity + game::g.nEntityItem);
    return nItem && *reinterpret_cast<int32_t*>(nItem + game::nItemKind) == game::nItemWeapon;
}

// Use and reload share one button on console. The engine ignores the reload when a door or a mounted
// gun takes the use instead. Over a weapon the reload waits for a tap, since a hold picks it up.
static void UpdateUse(uint16_t nPressed, uint16_t nReleased, uint64_t nNow)
{
    if (nPressed & (1 << BTN_X))
    {
        Exec("+activate\n");
        nUsePressedAt = nNow;
        bReloadOnTap = IsLookingAtWeapon();
        if (!bReloadOnTap)
            Exec("+reload\n");
    }

    if (nReleased & (1 << BTN_X))
    {
        if (bReloadOnTap && nNow - nUsePressedAt < nUseHoldMilliseconds)
            Exec("+reload\n");
        ReleaseUse();
    }
}

static void TickGame(const PadState& state, uint16_t nButtons, uint64_t nNow)
{
    // Held out of a menu, ignored until let go, so the Start that closes the pause menu does not reopen it.
    const auto nPressed = static_cast<uint16_t>(nButtons & ~nHeldButtons);
    const auto nReleased = static_cast<uint16_t>(nHeldGameButtons & ~nButtons);
    nHeldGameButtons = (nHeldGameButtons | nPressed) & nButtons;

    // The mouse's aim toggle is cl_run 0, which turns +speed the other way round.
    if (nPressed & (1 << BTN_LT))
        Exec("set cl_run 1\n");

    for (const auto& action : aActions)
    {
        if (nPressed & (1 << action.nButton))
            Exec(action.szPress);
        else if (action.szRelease && (nReleased & (1 << action.nButton)))
            Exec(action.szRelease);
    }

    UpdateStance(nPressed, nReleased, nNow);
    UpdateUse(nPressed, nReleased, nNow);

    if (nPressed & (1 << BTN_START))
        Tap(engine::nKeyEscape);

    const auto sticks = SplitSticks(state);
    fMoveRight = sticks.fMoveX;
    fMoveForward = sticks.fMoveY;
    fLookX = sticks.fLookX;
    fLookY = sticks.fLookY;

    bAdsHeld = (nHeldGameButtons & (1 << BTN_LT)) != 0;
}

// Menus read the same key codes the keyboard sends, so the pad goes in through the event queue and
// nothing in the ui dll has to be touched.
// The click to start page is a full screen button with no focus, so only the left mouse button
// reaches it. Nothing else in the menus gets a synthetic click.
static bool IsPregame()
{
    if (!nUiBase || !ui::g.nActiveMenu)
        return false;

    const auto nMenu = *reinterpret_cast<int32_t*>(nUiBase + ui::g.nActiveMenu);
    return nMenu == ui::nMenuPregame || nMenu == ui::nMenuBriefing;
}

static uint16_t AddStickNav(const Sticks& sticks, uint16_t nButtons)
{
    if (sticks.fMoveY > 0.5f)
        nButtons |= 1 << BTN_UP;
    if (sticks.fMoveY < -0.5f)
        nButtons |= 1 << BTN_DOWN;
    if (sticks.fMoveX < -0.5f)
        nButtons |= 1 << BTN_LEFT;
    if (sticks.fMoveX > 0.5f)
        nButtons |= 1 << BTN_RIGHT;
    return nButtons;
}

// A held direction steps once, then repeats after a delay like a held key.
static void UpdateNav(uint16_t nButtons, int32_t nButton, int32_t nKey, uint64_t nNow)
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

    Tap(nKey);
}

static bool UpdateMenuFocus();
static void EnterPage();
static bool LeavePage();

static bool bClickPlaying = false;

static void TickMenu(const PadState& state, uint16_t nButtons, uint64_t nNow)
{
    if (IsPregame())
    {
        if ((nButtons & ~nHeldButtons) & nSkipButtons)
            Tap(engine::nKeyMouse1);

        nHeldButtons = nButtons;
        return;
    }

    const auto sticks = SplitSticks(state);
    nButtons = AddStickNav(sticks, nButtons);

    if (UpdateMenuFocus())
    {
        nHeldButtons = nButtons;
        return;
    }

    UpdateNav(nButtons, BTN_UP, engine::nKeyPadUp, nNow);
    UpdateNav(nButtons, BTN_DOWN, engine::nKeyPadDown, nNow);
    UpdateNav(nButtons, BTN_LEFT, engine::nKeyPadLeft, nNow);
    UpdateNav(nButtons, BTN_RIGHT, engine::nKeyPadRight, nNow);

    const auto nPressed = static_cast<uint16_t>(nButtons & ~nHeldButtons);
    if (nPressed)
        bClickPlaying = nPressed & (1 << BTN_A);

    if (nPressed & (1 << BTN_A))
    {
        EnterPage();
        Tap(engine::nKeyPadAccept);
    }

    if ((nPressed & ((1 << BTN_B) | (1 << BTN_START))) && !LeavePage())
        Tap(engine::nKeyEscape);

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
    if (*reinterpret_cast<uint16_t*>(pState + cgame::g.nStateNumber) !=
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

static std::span<const uintptr_t> MenuItems(void* pMenu)
{
    const auto nMenu = reinterpret_cast<uintptr_t>(pMenu);
    const auto nCount = *reinterpret_cast<int32_t*>(nMenu + ui::g.nMenuItemCount);
    const auto* pItems = reinterpret_cast<const uintptr_t*>(nMenu + ui::g.nMenuItems);
    return { pItems, static_cast<size_t>((std::max)(nCount, 0)) };
}

static int32_t ItemType(uintptr_t nItem)
{
    return *reinterpret_cast<int32_t*>(nItem + ui::g.nItemType);
}

static bool IsFocused(uintptr_t nItem)
{
    return (*reinterpret_cast<int32_t*>(nItem + ui::g.nItemFlags) & ui::nFlagFocus) != 0;
}

static void* FindListBox(void* pMenu)
{
    for (const auto nItem : MenuItems(pMenu))
        if (nItem && ItemType(nItem) == ui::nTypeListBox)
            return reinterpret_cast<void*>(nItem);

    return nullptr;
}

static bool HasFocusedItem(void* pMenu)
{
    for (const auto nItem : MenuItems(pMenu))
        if (nItem && IsFocused(nItem) && ItemType(nItem) != ui::nTypeListBox)
            return true;

    return false;
}

static void ListBoxKey(void* pItem, int32_t nKey)
{
    const uintptr_t pFunction = nUiBase + ui::g.nListBoxHandleKey;

    if (ui::g.eListBoxCall == ui::ListBoxCall::DownAndForce)
    {
        __asm
        {
            mov ecx, pItem
            mov eax, nKey
            push 1
            push 1
            call pFunction
            add esp, 8
        }
        return;
    }

    if (ui::g.eListBoxCall == ui::ListBoxCall::ForceOnly)
    {
        __asm
        {
            mov ecx, pItem
            mov eax, nKey
            push 1
            call pFunction
            add esp, 4
        }
        return;
    }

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

static void RunItemScript(void* pItem, const char* pScript)
{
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

static void RunDoubleClick(void* pItem)
{
    const auto pData = *reinterpret_cast<void**>(reinterpret_cast<uintptr_t>(pItem) + ui::g.nItemTypeData);
    if (!pData)
        return;

    RunItemScript(pItem, *reinterpret_cast<const char**>(reinterpret_cast<uintptr_t>(pData) + ui::g.nListDoubleClick));
}

static uintptr_t FocusedOption(void* pMenu)
{
    if (!pMenu)
        return 0;

    for (const auto nItem : MenuItems(pMenu))
    {
        if (!nItem || !IsFocused(nItem))
            continue;

        const auto nType = ItemType(nItem);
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

    const bool bMulti = ItemType(nItem) == ui::nTypeMulti;
    const auto nMulti = bMulti ? *reinterpret_cast<uintptr_t*>(nItem + ui::g.nItemTypeData) : 0;
    const auto nCount = nMulti ? *reinterpret_cast<int32_t*>(nMulti + ui::nMultiCount) : 0;
    const auto Flip = [&]()
    {
        auto* pStrings = reinterpret_cast<const char**>(nMulti + ui::nMultiStrings);
        auto* pLabels = reinterpret_cast<const char**>(nMulti + ui::nMultiLabels);
        auto* pValues = reinterpret_cast<float*>(nMulti + ui::nMultiValues);
        std::reverse(pStrings, pStrings + nCount);
        std::reverse(pLabels, pLabels + nCount);
        std::reverse(pValues, pValues + nCount);
    };

    if (bBack && nCount > 0)
        Flip();

    pMenuKeyHook->ccall<void>(pMenu, engine::nKeyEnter, 1);

    if (bBack && nCount > 0)
        Flip();

    std::memcpy(pRect, aRect, sizeof(aRect));
}

static uintptr_t FocusedItem(void* pMenu)
{
    for (const auto nItem : MenuItems(pMenu))
        if (nItem && IsFocused(nItem))
            return nItem;

    return 0;
}

static int32_t& ItemFlags(uintptr_t nItem)
{
    return *reinterpret_cast<int32_t*>(nItem + ui::g.nItemFlags);
}

// A bind row takes every key while it has focus, Escape and the arrows with it, so the menu could not be
// left. It lets go first, unless it is capturing.
static void ReleaseBind(void* pMenu)
{
    const auto nItem = FocusedItem(pMenu);
    const auto bCapturing = *reinterpret_cast<int32_t*>(nUiBase + ui::g.nWaitingForKey) != 0;
    if (nItem && ItemType(nItem) == ui::nTypeBind && !bCapturing)
        ItemFlags(nItem) &= ~ui::nFlagFocus;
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

    const auto bArrow = nKey >= engine::nKeyUpArrow && nKey <= engine::nKeyRightArrow;
    if (pMenu && nDown && (bArrow || nKey == engine::nKeyEscape))
        ReleaseBind(pMenu);

    pMenuKeyHook->ccall<void>(pMenu, nKey, nDown);
}

static void RunItemScriptAt(uintptr_t nItem, size_t nScript)
{
    RunItemScript(reinterpret_cast<void*>(nItem), *reinterpret_cast<const char**>(nItem + nScript));
}

static int32_t& MenuFlags(void* pMenu)
{
    return ItemFlags(reinterpret_cast<uintptr_t>(pMenu));
}

static constexpr std::string_view szHoverSound = "\"play\" \"mouse_over\"";

static void* pHoverMenu = nullptr;
static uintptr_t nHoverItem = 0;

// The hover sound shares a channel with the click and would cut it off when A opens a menu.
static void RunMouseEnter(uintptr_t nItem)
{
    const auto* szScript = *reinterpret_cast<const char**>(nItem + ui::g.nItemMouseEnter);
    std::string script = szScript ? szScript : "";
    if (const auto n = script.find(szHoverSound); bClickPlaying && n != std::string::npos)
        script.erase(n, szHoverSound.size());

    RunItemScript(reinterpret_cast<void*>(nItem), script.c_str());
}

// Pad focus runs the mouse hover scripts, so the hover sound and colour come with it.
static void UpdatePadHover(void* pMenu)
{
    const auto nItem = FocusedItem(pMenu);
    if (nItem == nHoverItem)
        return;

    const auto bOpen = pHoverMenu && (MenuFlags(pHoverMenu) & ui::nFlagVisible);
    if (nHoverItem && bOpen && (ItemFlags(nHoverItem) & ui::nFlagMouseOver))
    {
        RunItemScriptAt(nHoverItem, ui::g.nItemMouseExit);
        ItemFlags(nHoverItem) &= ~ui::nFlagMouseOver;
    }

    pHoverMenu = pMenu;
    nHoverItem = nItem;
    if (nItem && !(ItemFlags(nItem) & ui::nFlagMouseOver))
    {
        RunMouseEnter(nItem);
        ItemFlags(nItem) |= ui::nFlagMouseOver;
    }
}

static void* FocusedMenu()
{
    return reinterpret_cast<void*(__cdecl*)()>(nUiBase + ui::g.nMenuGetFocused)();
}

// The options are two menus, the list on the right and over it the page it opened on the left. Opening a
// page gives it the focus, and the list opens with the Look page up. For the pad the list keeps the focus
// until A goes into a page, and B comes back out of it. Its Controls links are for the keyboard and mouse.
static constexpr std::string_view szOptionsList = "options_menu";
static constexpr std::string_view aPagePrefixes[] = { "options_", "pavlovfix_" };
static constexpr std::string_view aControlsPages[] =
{
    "options_look", "options_move", "options_shoot", "options_misc", "options_control_defaults"
};

static bool bInPage = false;
static bool bControlsSkipped = false;
static void* pLeftPage = nullptr;

static std::string_view MenuName(void* pMenu)
{
    const auto* szName = *reinterpret_cast<const char**>(reinterpret_cast<uintptr_t>(pMenu) + ui::nWindowName);
    return szName ? szName : "";
}

static void* FindOptionsList()
{
    const auto nCount = *reinterpret_cast<int32_t*>(nUiBase + ui::g.nOpenMenuCount);
    auto* const* ppMenus = reinterpret_cast<void**>(nUiBase + ui::g.nOpenMenus);
    for (int32_t i = 0; i < nCount; ++i)
        if (MenuName(ppMenus[i]) == szOptionsList)
            return ppMenus[i];

    return nullptr;
}

static bool IsPage(void* pMenu)
{
    const auto name = MenuName(pMenu);
    const auto StartsName = [name](std::string_view prefix) { return name.starts_with(prefix); };
    return name != szOptionsList && std::ranges::any_of(aPagePrefixes, StartsName);
}

static bool IsControlsPage(void* pMenu)
{
    return std::ranges::find(aControlsPages, MenuName(pMenu)) != std::end(aControlsPages);
}

// Scripts are stored a quoted word at a time.
static bool OpensControls(uintptr_t nItem)
{
    const auto* szAction = *reinterpret_cast<const char**>(nItem + ui::g.nItemAction);
    const std::string_view action = szAction ? szAction : "";
    const auto IsOpened = [action](std::string_view page)
    {
        return action.find(std::format("\"open\" \"{}\"", page)) != std::string_view::npos;
    };
    return std::ranges::any_of(aControlsPages, IsOpened);
}

static void SkipControls(void* pList, bool bSkip)
{
    if (bSkip == bControlsSkipped)
        return;

    bControlsSkipped = bSkip;
    for (const auto nItem : MenuItems(pList))
    {
        if (!nItem || !OpensControls(nItem))
            continue;

        ItemFlags(nItem) &= ~(ui::nFlagDecoration | ui::nFlagFocus);
        if (bSkip)
            ItemFlags(nItem) |= ui::nFlagDecoration;
    }
}

static void ClearRow(void* pMenu)
{
    if (const auto nItem = FocusedItem(pMenu))
        ItemFlags(nItem) &= ~ui::nFlagFocus;
}

static void MoveFocus(void* pFrom, void* pTo)
{
    MenuFlags(pFrom) &= ~ui::nFlagFocus;
    MenuFlags(pTo) |= ui::nFlagFocus;
}

// The mouse gets the focus back where it expects it, on the page, or its rows would not take a click.
static void RestorePageFocus(void* pList)
{
    bInPage = false;
    if (pLeftPage && (MenuFlags(pLeftPage) & ui::nFlagVisible) && FocusedMenu() == pList)
        MoveFocus(pList, pLeftPage);
    pLeftPage = nullptr;
}

static void SyncOptions()
{
    auto* pList = FindOptionsList();
    if (!pList)
    {
        bInPage = false;
        pLeftPage = nullptr;
        return;
    }

    SkipControls(pList, bPadActive);
    if (!bPadActive)
        return RestorePageFocus(pList);

    auto* pPage = FocusedMenu();
    if (!pPage || !IsPage(pPage))
        return;

    // Turning down a reset opens the Look page again.
    const auto bControls = IsControlsPage(pPage);
    if (bInPage && !bControls)
        return ClearRow(pList);

    bInPage = false;
    ClearRow(pPage);
    MoveFocus(pPage, pList);
    pLeftPage = pPage;

    if (bControls)
        MenuFlags(pPage) &= ~ui::nFlagVisible;
}

static void EnterPage()
{
    if (!nUiBase || !ui::g.nMenuGetFocused)
        return;

    auto* pMenu = FocusedMenu();
    if (pMenu && MenuName(pMenu) == szOptionsList)
        bInPage = true;
}

// SyncOptions does the rest. False outside a page, where B is Escape.
static bool LeavePage()
{
    if (!nUiBase || !ui::g.nMenuGetFocused || !bInPage)
        return false;

    auto* pMenu = FocusedMenu();
    if (!pMenu || !IsPage(pMenu))
        return false;

    bInPage = false;
    return true;
}

static void* pSeenMenu = nullptr;

// Whether the pad can step back onto the row used last.
static bool HasLastItem(void* pMenu)
{
    const auto items = MenuItems(pMenu);
    const auto nLast = *reinterpret_cast<int32_t*>(reinterpret_cast<uintptr_t>(pMenu) + ui::g.nMenuCursorItem);
    if (nLast < 0 || nLast >= static_cast<int32_t>(items.size()))
        return false;

    return items[nLast] && !(ItemFlags(items[nLast]) & ui::nFlagDecoration);
}

// A menu starts highlighted once the pad is in use. The menu's own arrows pick the first item, or step
// off the last one used and back. True when it acted, so the press that woke it does nothing else.
static bool UpdateMenuFocus()
{
    if (!nUiBase || !ui::g.nMenuGetFocused)
        return false;

    SyncOptions();
    if (!bPadActive)
    {
        pSeenMenu = nullptr;
        nHoverItem = 0;
        return false;
    }

    auto* pMenu = FocusedMenu();
    if (pMenu == pSeenMenu)
        return false;

    pSeenMenu = pMenu;
    if (!pMenu || FocusedItem(pMenu))
        return false;

    Tap(engine::nKeyDownArrow);
    if (HasLastItem(pMenu))
        Tap(engine::nKeyUpArrow);
    return true;
}

static constexpr const char* szClickPrompt = "Click to Start the Mission";
static const char szPadPrompt[] = "Press START";

// The click to start page asks for the button while the pad is in use. The width is measured once, so
// it is cleared for the new text to centre. English only.
static void UpdateStartPrompt(void* pMenu)
{
    static const char* szStock = nullptr;

    for (const auto nItem : MenuItems(pMenu))
    {
        if (!nItem)
            continue;

        auto& szText = *reinterpret_cast<const char**>(nItem + ui::g.nItemText);
        const auto bClick = szText && !_stricmp(szText, szClickPrompt);
        if (bPadActive ? !bClick : szText != szPadPrompt)
            continue;

        if (bClick)
            szStock = szText;
        szText = bClick ? szPadPrompt : szStock;
        *reinterpret_cast<float*>(nItem + ui::g.nItemType - ui::nTextWidthBeforeType) = 0.0f;
    }
}

// The cursor hides while the pad is in use, until the mouse moves. Hover scripts call into the engine,
// which only takes ui calls while it is running the ui, as here.
static void CursorDraw_Hook(SafetyHookContext& ctx)
{
    SyncOptions();

    auto* pMenu = FocusedMenu();
    if (pMenu && IsPregame())
        UpdateStartPrompt(pMenu);

    if (!bPadActive)
        return;

    if (pMenu)
        UpdatePadHover(pMenu);

    ctx.eip = nUiBase + ui::g.nCursorDrawEnd;
}

// The arrows call this after moving focus, and it drops any focus the cursor is not over. The click to
// start page still needs it, since only the cursor's hover lets the click through.
static SafetyHookInline* pMenuMouseMoveHook = nullptr;

static int32_t __cdecl MenuMouseMove_Hook(void* pMenu, float fX, float fY)
{
    if (bPadActive && !IsPregame())
        return 0;

    return pMenuMouseMoveHook->ccall<int32_t>(pMenu, fX, fY);
}

// Item_SetFocus gives a text item focus only under the cursor. The pad takes the branch other items use.
static void TextFocus_Hook(SafetyHookContext& ctx)
{
    if (bPadActive)
        ctx.eip = nUiBase + ui::g.nTextFocusEnd;
}

static SafetyHookInline InFrameHook{};
static SafetyHookInline JoystickMoveHook{};
static SafetyHookMid SysQueEventHook{};

static void __cdecl InFrame_Hook()
{
    InFrameHook.call<void>();
    PavlovFix::onFrameEvent().executeAll();
    UpdateUseHoldTime();

    PadState state{};
    {
        std::scoped_lock lock(mutexPad);
        state = padShared;
    }

    if (GameInputBlocked())
    {
        if (nHeldGameButtons)
            ReleaseGameButtons();

        nHeldButtons = ApplyLayout(state.nButtons);
        return;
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
    if (nState == engine::g.nStateVideo || nState == engine::g.nStateBriefing)
    {
        if ((nButtons & ~nHeldButtons) & nSkipButtons)
            Tap(engine::nKeyMouse1);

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

// The stick adds to the keyboard's move, both clamped to a signed byte like the engine's own.
static void AddMove(uint8_t* pCmd, size_t nOffset, float fValue)
{
    auto* pMove = reinterpret_cast<int8_t*>(pCmd) + nOffset;
    const auto nTotal = static_cast<int32_t>(*pMove) + static_cast<int32_t>(fValue * 127.0f);
    *pMove = static_cast<int8_t>(std::clamp(nTotal, -127, 127));
}

// Stretches the stick's circle to the keyboard's square, so a full diagonal gives both axes in full like
// two keys do. Without it the engine's diagonal runs at 0.707.
static float SquareScale(float fX, float fY)
{
    const auto fMajor = (std::max)(std::abs(fX), std::abs(fY));
    if (fMajor == 0.0f)
        return 1.0f;

    const auto fRatio = (std::min)(std::abs(fX), std::abs(fY)) / fMajor;
    return std::sqrt(1.0f + fRatio * fRatio);
}

// Zoom slows the look with the view, so scopes and binoculars stay steady. Multiplayer's fov is not
// read, so there the ads fraction scales it.
static float ZoomLookScale()
{
    if (!IsMultiplayer())
        return (std::min)(ViewZoom(), 1.0f);

    if (!nCgameBase)
        return 1.0f;

    const auto fAds = *reinterpret_cast<float*>(nCgameBase + cgame::g.nPlayerState + cgame::g.nPsAds);
    return 1.0f - std::clamp(fAds, 0.0f, 1.0f) * (1.0f - fAdsSensitivity);
}

static void ApplyStickLook(float* pAngles, float fDelta, const AimAssist& assist)
{
    const auto pYawSpeed = *reinterpret_cast<uintptr_t*>(engine::g.nYawSpeedCvar);
    const auto pPitchSpeed = *reinterpret_cast<uintptr_t*>(engine::g.nPitchSpeedCvar);

    if (!pYawSpeed || !pPitchSpeed)
        return;

    // A cubic response keeps the middle of the stick fine and the edge fast, and the 1 to 10 slider
    // lands on the same range the console version used, with pitch a little slower than yaw.
    const auto fScale = 0.1875f * (fSensitivity.load() - 1.0f) + 0.5f;
    const auto fYawRate = *reinterpret_cast<float*>(pYawSpeed + engine::nCvarValue);
    const auto fPitchRate = *reinterpret_cast<float*>(pPitchSpeed + engine::nCvarValue);
    const auto fZoomScale = ZoomLookScale();

    // The curve goes on the stick's distance from centre, then splits back over the two axes. Cubing
    // each axis by itself costs a diagonal most of its speed.
    const auto fLook = (std::min)(std::sqrt(fLookX * fLookX + fLookY * fLookY), 1.0f);
    const auto fCurve = fLook * fLook;

    const auto fYaw = fLookX * fCurve * fScale * fZoomScale * (bInvertX ? -1.0f : 1.0f);
    const auto fPitch = fLookY * fCurve * fScale * fZoomScale * 0.7f * (bInvertY ? -1.0f : 1.0f);

    pAngles[1] -= fYawRate * fDelta * fYaw * assist.fYawScale;
    pAngles[0] -= fPitchRate * fDelta * fPitch * assist.fPitchScale;
}

// Runs inside CL_CreateCmd with the angles still in floats and the keyboard's move already applied,
// so the stick is added on top and CL_FinishMove packs the result.
static void __fastcall JoystickMove_Hook(uint8_t* pCmd, void*)
{
    JoystickMoveHook.fastcall<void>(pCmd, nullptr);

    const auto pAngles = reinterpret_cast<float*>(engine::g.nViewAngles);
    const auto fDelta = *reinterpret_cast<int32_t*>(engine::g.nFrameTime) * 0.001f;

    // Zero delta gives a neutral result, so the mouse gets no assist.
    const auto& assist = AimAssistFrame(bPadActive ? fDelta : 0.0f, bAdsHeld);

    pAngles[1] += assist.fYawAdjust * fDelta + assist.fYawSnap;
    pAngles[0] += assist.fPitchSnap;

    if (fMoveForward == 0.0f && fMoveRight == 0.0f && fLookX == 0.0f && fLookY == 0.0f)
        return;

    const auto fSquare = SquareScale(fMoveRight, fMoveForward);
    AddMove(pCmd, engine::nCmdForward, fMoveForward * fSquare);
    AddMove(pCmd, engine::nCmdRight, fMoveRight * fSquare);
    ApplyStickLook(pAngles, fDelta, assist);
}

static void InstallHooks()
{
    // Cbuf_ExecuteText is only called, and the settings menu hooks it, so its bytes are not checked.
    if (!WaitUntil([]() { return Matches(engine::g.nInFrame, engine::g.bInFrame, sizeof(engine::g.bInFrame)) &&
        Matches(engine::g.nJoystickMove, engine::g.bJoystickMove, sizeof(engine::g.bJoystickMove)) &&
        Matches(engine::g.nSysQueEvent, engine::g.bSysQueEvent, sizeof(engine::g.bSysQueEvent)); }))
        return LogWarn("Controller: engine code not found, no controller");

    StartPadThread();

    InFrameHook = safetyhook::create_inline(reinterpret_cast<void*>(engine::g.nInFrame), InFrame_Hook);
    JoystickMoveHook = safetyhook::create_inline(reinterpret_cast<void*>(engine::g.nJoystickMove), JoystickMove_Hook);
    SysQueEventHook = safetyhook::create_mid(reinterpret_cast<void*>(engine::g.nSysQueEvent), SysQueEvent_Hook);
}

static void HookUi()
{
    nUiBase = reinterpret_cast<uintptr_t>(GetModuleHandleW(UiDll()));
    if (!nUiBase)
        return;

    const auto pMenuKey = reinterpret_cast<void*>(nUiBase + ui::g.nMenuHandleKey);
    pMenuKeyHook = new SafetyHookInline(safetyhook::create_inline(pMenuKey, MenuHandleKey_Hook));

    pSeenMenu = pHoverMenu = pLeftPage = nullptr;
    nHoverItem = 0;
    bInPage = bControlsSkipped = false;
    if (!ui::g.nMenuMouseMove)
        return;

    const auto pCursorDraw = reinterpret_cast<void*>(nUiBase + ui::g.nCursorDraw);
    new SafetyHookMid(safetyhook::create_mid(pCursorDraw, CursorDraw_Hook));

    const auto pMouseMove = reinterpret_cast<void*>(nUiBase + ui::g.nMenuMouseMove);
    pMenuMouseMoveHook = new SafetyHookInline(safetyhook::create_inline(pMouseMove, MenuMouseMove_Hook));

    const auto pTextFocus = reinterpret_cast<void*>(nUiBase + ui::g.nTextFocus);
    new SafetyHookMid(safetyhook::create_mid(pTextFocus, TextFocus_Hook));
}

static void HookCgame()
{
    nCgameBase = reinterpret_cast<uintptr_t>(GetModuleHandleW(CgameDll()));
    if (!nCgameBase)
        return;

    const auto nDamage = nCgameBase + cgame::g.nDamageFeedback;
    if (Matches(nDamage, cgame::g.bDamageFeedback, sizeof(cgame::g.bDamageFeedback)))
    {
        const auto pDamage = reinterpret_cast<void*>(nDamage);
        pDamageHook = new SafetyHookInline(safetyhook::create_inline(pDamage, DamageFeedback_Hook));
    }

    const auto nEvent = nCgameBase + cgame::g.nEntityEvent;
    if (Matches(nEvent, cgame::g.bEntityEvent, cgame::g.nEntityEventSize))
    {
        const auto pEvent = reinterpret_cast<void*>(nEvent);
        pEventHook = new SafetyHookMid(safetyhook::create_mid(pEvent, EntityEvent_Hook));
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
            BindInt(nVibration, PREF_VIBRATION);

            std::thread(InstallHooks).detach();

            // Both dlls are reloaded on every vid_restart, each time at a new base.
            CallbackHandler::RegisterCallback(UiDll(), HookUi);
            CallbackHandler::RegisterCallback(CgameDll(), HookCgame);
        };

        PavlovFix::onShutdownEvent() += []() { StopRumble(); };
    }
} Controller;
