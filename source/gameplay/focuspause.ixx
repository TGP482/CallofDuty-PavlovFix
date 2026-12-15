module;

#include <common.hxx>
#include <atomic>

export module focuspause;

import common;
import settings;

// The game's own pause, as its menus use it: with cl_paused set the server stops running frames and the
// sound pauses. Set while the game is in the background, and cleared on the way back only if it was set
// here, so a menu that paused the game first keeps its pause. Single player only.
struct GameAddresses
{
    uintptr_t nPausedCvar;
    uintptr_t nClientState;
};

static constexpr GameAddresses kBase{ 0x014E440C, 0x01439260 };
static constexpr GameAddresses kUO{ 0x04805EE8, 0x04842100 };
static constexpr GameAddresses kNone{};

static const auto& g = ForGame(kBase, kUO, kNone, kNone);

static constexpr int32_t nStateActive = 2;
static constexpr size_t nCvarInteger = 0x20;

// Keeps the paused game from spinning a core while nothing changes on screen.
static constexpr DWORD nPausedSleepMs = 10;

static std::atomic<bool> bPauseOnFocusLoss = true;
static bool bPausedHere = false;

static bool IsInBackground()
{
    return *reinterpret_cast<int32_t*>(g.nClientState) == nStateActive && !IsForeground();
}

static void UpdatePause()
{
    const auto nCvar = *reinterpret_cast<uintptr_t*>(g.nPausedCvar);
    if (!nCvar)
        return;

    auto& nPaused = *reinterpret_cast<int32_t*>(nCvar + nCvarInteger);
    const auto bWanted = bPauseOnFocusLoss && IsInBackground();
    if (bWanted && !bPausedHere && nPaused == 0)
    {
        nPaused = 1;
        bPausedHere = true;
    }
    else if (!bWanted && bPausedHere)
    {
        nPaused = 0;
        bPausedHere = false;
    }

    if (bPausedHere)
        Sleep(nPausedSleepMs);
}

class FocusPause
{
public:
    FocusPause()
    {
        PavlovFix::onInitEvent() += []()
        {
            if (IsMultiplayer())
                return;

            BindBool(bPauseOnFocusLoss, PREF_PAUSEONFOCUSLOSS);
            PavlovFix::onFrameEvent() += UpdatePause;
        };
    }
} FocusPause;
