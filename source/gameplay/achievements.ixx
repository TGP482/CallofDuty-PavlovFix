module;

#include <common.hxx>
#include <deque>
#include <span>

export module achievements;

import achievementlist;
import common;
import logging;

// The Xbox 360 version's single player achievements, awarded where its game code did. The PC's has no trace of
// them, so the rules are redone here.

// gamex86.dll
namespace game
{
    struct Hook
    {
        uintptr_t nOffset;
        uint8_t bCode[5];
    };

    constexpr Hook InitGame{ 0x1E110, { 0x8B, 0x44, 0x24, 0x08, 0x53 } };
    constexpr Hook SaveGameDone{ 0x1CE42, { 0x83, 0xC4, 0x0C, 0x8B, 0xF8 } };
    constexpr Hook TakeHealth{ 0x18B63, { 0x29, 0xB5, 0xD8, 0x01, 0x00 } };
    // The script functions. Both start with an address that moves with the dll, so there is nothing to check.
    constexpr uintptr_t nMissionSuccess = 0x35B00;
    constexpr uintptr_t nCinematic = 0x35B60;

    constexpr uintptr_t nSyscall = 0xA4834;
    constexpr int32_t nCvarString = 0x0B;

    constexpr uintptr_t nPlayer = 0x12FA80;
    constexpr size_t nEntityWeapon = 0x003;
    constexpr size_t nEntityDie = 0x1C0;
    constexpr size_t nEntityHealth = 0x1D8;

    constexpr uintptr_t nWeaponDefs = 0x125650;
    constexpr size_t nWeaponClass = 0x74;
    constexpr int32_t nClassRifle = 0;
    constexpr int32_t nClassSmg = 2;
    constexpr int32_t nClassPistol = 3;

    constexpr int32_t nModPistolBullet = 1;
    constexpr int32_t nModRifleBullet = 2;
    constexpr int32_t nModGrenade = 3;
    constexpr int32_t nModGrenadeSplash = 4;
}

static constexpr auto szUnlocks = "Achievements";
static constexpr auto szSaves = "Saves";
static constexpr auto szVeteran = "3";

// What the player did in the mission so far. A save keeps it, as the console's do.
enum Deeds : uint32_t
{
    KILL_PISTOL = 1 << 0,
    KILL_RIFLE = 1 << 1,
    KILL_SMG = 1 << 2,
    KILL_GRENADE = 1 << 3,
    KILL_OTHER = 1 << 4,
    HURT_WITHOUT_PISTOL = 1 << 5,
};

static constexpr uint32_t nKillsOfAllKinds = KILL_PISTOL | KILL_RIFLE | KILL_SMG | KILL_GRENADE;
static constexpr uint32_t nAnyKill = nKillsOfAllKinds | KILL_OTHER;

struct MissionAward
{
    const char* szMap;
    const char* szId;
};

static constexpr MissionAward aMissionAwards[]
{
    { "training", "first_termer" },
    { "powcamp", "old_glory" },
    { "ship", "union_jack" },
    { "tankdrivetown", "victory_banner" },
    { "hurtgen", "tank_breaker" },
    { "rocket", "rockets_red_glare" },
    { "berlin", "flag_over_the_reichstag" },
};

// Too short to count as missions on the console.
static constexpr std::string_view aNoMissions[]
{
    "training", "us_intro", "us_mid", "uk_6ab", "uk_sas", "ru_stalingrad", "allied_start", "credits"
};

static uintptr_t nGame = 0;
static uint32_t nDeeds = 0;
// Neither restarted nor loaded from a save.
static bool bUninterrupted = false;
static std::deque<const Achievement*> unlockedQueue;

// United Offensive and multiplayer never reached the Xbox 360.
export bool HasAchievements()
{
    return !IsUnitedOffensive() && !IsMultiplayer();
}

// Next to the settings.
static std::string FilePath()
{
    auto path = CIniReader("").GetIniPath();
    return path.replace_extension("achievements.ini").string();
}

static void LoadUnlocks()
{
    const auto file = FilePath();
    for (auto& achievement : AchievementList())
        achievement.bUnlocked = GetPrivateProfileIntA(szUnlocks, achievement.szId, 0, file.c_str()) != 0;
}

export std::span<const Achievement> Achievements()
{
    return AchievementList();
}

export void ResetAchievements()
{
    for (auto& achievement : AchievementList())
        achievement.bUnlocked = false;

    unlockedQueue.clear();
    // No key and no value deletes the whole section.
    WritePrivateProfileStringA(szUnlocks, nullptr, nullptr, FilePath().c_str());
}

// The oldest unlock not handed out yet, or null. Main thread only.
export const Achievement* TakeUnlocked()
{
    if (unlockedQueue.empty())
        return nullptr;

    const auto* pAchievement = unlockedQueue.front();
    unlockedQueue.pop_front();
    return pAchievement;
}

// Missions can be replayed, so only the first time counts.
static void Unlock(std::string_view szId)
{
    const auto achievements = AchievementList();
    const auto it = std::ranges::find(achievements, szId, &Achievement::szId);
    if (it == achievements.end() || it->bUnlocked)
        return;

    it->bUnlocked = true;
    unlockedQueue.push_back(&*it);

    const auto file = FilePath();
    if (!WritePrivateProfileStringA(szUnlocks, it->szId, "1", file.c_str()))
        LogWarn("Achievements: {} could not be written", file);
}

static std::string CvarText(const char* szName)
{
    using Syscall_t = intptr_t(__cdecl*)(intptr_t, ...);
    char szText[256]{};
    const auto Syscall = *reinterpret_cast<Syscall_t*>(nGame + game::nSyscall);
    Syscall(game::nCvarString, szName, szText, sizeof(szText));
    return szText;
}

static void AwardMission(const std::string& map)
{
    for (const auto& [szMap, szId] : aMissionAwards)
    {
        if (map == szMap)
            Unlock(szId);
    }

    if (std::ranges::contains(aNoMissions, map))
        return;

    if ((nDeeds & nAnyKill) && !(nDeeds & HURT_WITHOUT_PISTOL))
        Unlock("pea_shooter");
    if (bUninterrupted)
        Unlock("survivor");
}

static void MissionSuccess_Hook(SafetyHookContext&)
{
    AwardMission(CvarText("mapname"));
}

// Berlin ends the game with a video instead of missionSuccess.
static void Cinematic_Hook(SafetyHookContext&)
{
    const auto map = CvarText("mapname");
    if (map != "berlin")
        return;

    AwardMission(map);
    Unlock("won_the_war");
    if (CvarText("g_gameskill") == szVeteran)
        Unlock("war_hero");
}

static uint32_t KillKind(int32_t nClass, int32_t nMod)
{
    using namespace game;
    if (nClass == nClassPistol && nMod == nModPistolBullet)
        return KILL_PISTOL;
    if (nClass == nClassRifle && nMod == nModRifleBullet)
        return KILL_RIFLE;
    if (nClass == nClassSmg && (nMod == nModPistolBullet || nMod == nModRifleBullet))
        return KILL_SMG;
    return nMod == nModGrenade || nMod == nModGrenadeSplash ? KILL_GRENADE : KILL_OTHER;
}

// G_Damage, about to take the damage in ESI from the target in EBP. The attacker is in EDI.
static void TakeHealth_Hook(SafetyHookContext& ctx)
{
    if (ctx.edi != nGame + game::nPlayer)
        return;

    const auto nInflictor = *reinterpret_cast<const uintptr_t*>(ctx.esp + 0x30);
    const auto nMod = *reinterpret_cast<const int32_t*>(ctx.esp + 0x48);
    const auto nWeapon = *reinterpret_cast<const uint8_t*>(nInflictor + game::nEntityWeapon);
    const auto nWeaponDef = (*reinterpret_cast<const uintptr_t* const*>(nGame + game::nWeaponDefs))[nWeapon];
    const auto nClass = nWeaponDef ? *reinterpret_cast<const int32_t*>(nWeaponDef + game::nWeaponClass) : -1;

    const auto bPistol = nMod == game::nModPistolBullet && (!nWeaponDef || nClass == game::nClassPistol);
    if (!bPistol)
        nDeeds |= HURT_WITHOUT_PISTOL;

    const auto nHealth = *reinterpret_cast<const int32_t*>(ctx.ebp + game::nEntityHealth);
    const auto bCanDie = *reinterpret_cast<const int32_t*>(ctx.ebp + game::nEntityDie) != 0;
    if (!bCanDie || nHealth > static_cast<int32_t>(ctx.esi))
        return;

    nDeeds |= KillKind(nClass, nMod);
    if ((nDeeds & nKillsOfAllKinds) == nKillsOfAllKinds)
        Unlock("gunslinger");
}

// Set only by the save and load around a vid_restart, which are no doing of the player's.
static bool IsInternalSave()
{
    return !CvarText("g_internalSaveGame").empty();
}

// G_InitGame(levelTime, restart, loadGame, checksum), at its start.
static void InitGame_Hook(SafetyHookContext& ctx)
{
    const auto* pArguments = reinterpret_cast<const int32_t*>(ctx.esp + 4);
    const auto bRestart = pArguments[1] != 0;
    const auto bLoad = pArguments[2] != 0;
    if (bLoad && IsInternalSave())
        return;

    bUninterrupted = !bRestart && !bLoad;
    nDeeds = 0;
    // A save from before the fix says nothing about the weapons used.
    if (bLoad)
        nDeeds = GetPrivateProfileIntA(szSaves, CvarText("g_lastSaveGame").c_str(), HURT_WITHOUT_PISTOL,
            FilePath().c_str());
}

// G_SaveGame's result is in EAX, and the save's name in the cvar the next load reads.
static void SaveGameDone_Hook(SafetyHookContext& ctx)
{
    if (ctx.eax && !IsInternalSave())
        WritePrivateProfileStringA(szSaves, CvarText("g_lastSaveGame").c_str(), std::to_string(nDeeds).c_str(),
            FilePath().c_str());
}

// The dll comes back at a new base on every map, so the old hooks are left behind.
static void HookGame()
{
    nGame = reinterpret_cast<uintptr_t>(GetModuleHandleW(GameDll()));
    if (!nGame)
        return;

    for (const auto& hook : { game::InitGame, game::SaveGameDone, game::TakeHealth })
    {
        if (!Matches(nGame + hook.nOffset, hook.bCode, sizeof(hook.bCode)))
            return LogWarn("Achievements: unknown gamex86.dll, none can be unlocked");
    }

    const auto HookAt = [](uintptr_t nOffset, safetyhook::MidHookFn pHook)
    {
        new SafetyHookMid(safetyhook::create_mid(reinterpret_cast<void*>(nGame + nOffset), pHook));
    };
    HookAt(game::InitGame.nOffset, InitGame_Hook);
    HookAt(game::SaveGameDone.nOffset, SaveGameDone_Hook);
    HookAt(game::TakeHealth.nOffset, TakeHealth_Hook);
    HookAt(game::nMissionSuccess, MissionSuccess_Hook);
    HookAt(game::nCinematic, Cinematic_Hook);
}

class AchievementAwards
{
public:
    AchievementAwards()
    {
        PavlovFix::onInitEvent() += []()
        {
            if (!HasAchievements())
                return;

            LoadUnlocks();
            CallbackHandler::RegisterCallback(GameDll(), HookGame);
        };
    }
} AchievementAwards;
