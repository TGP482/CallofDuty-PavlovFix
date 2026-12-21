module;

#include <common.hxx>
#include <fstream>

export module missions;

import missionlist;
import common;
import logging;

// Mission progress as Call of Duty 2 keeps it: finishing a mission unlocks the one after it, and the
// hardest skill it was finished on is remembered.
struct GameAddresses
{
    uintptr_t nMissionEnd;   // missionSuccess and changelevel, once the player is known to be alive
    uintptr_t nCinematicEnd; // the same spot in cinematic, which ends Berlin
};

static constexpr GameAddresses kBase{ 0x35AB9, 0x35C28 };
static constexpr GameAddresses kUO{ 0x38FC8, 0 };
static constexpr GameAddresses kNone{};

static const auto& g = ForGame(kBase, kUO, kNone, kNone);

static constexpr uint8_t bMissionEnd[] = { 0x68, 0xFF, 0x03, 0x00, 0x00, 0x56, 0x68 };

export inline constexpr int8_t nNotCompleted = -1;
static constexpr int8_t nUnknownSkill = 0;

// A byte for each mission, in list order. The file holds the same bytes and their checksum.
static std::vector<int8_t> aSkills;

// Next to the settings, one for each game.
static std::filesystem::path FilePath()
{
    auto path = CIniReader("").GetIniPath();
    return path.replace_extension(IsUnitedOffensive() ? "missions_uo.bin" : "missions.bin");
}

// FNV-1a
static uint32_t Checksum(const std::vector<int8_t>& bytes)
{
    uint32_t nHash = 2166136261;
    for (const auto nByte : bytes)
        nHash = (nHash ^ static_cast<uint8_t>(nByte)) * 16777619;
    return nHash;
}

static bool LoadProgress()
{
    std::ifstream file(FilePath(), std::ios::binary);
    if (!file)
        return false;

    auto aSaved = aSkills;
    uint32_t nChecksum = 0;
    file.read(reinterpret_cast<char*>(aSaved.data()), aSaved.size());
    file.read(reinterpret_cast<char*>(&nChecksum), sizeof(nChecksum));
    if (!file || nChecksum != Checksum(aSaved))
    {
        LogWarn("Missions: {} is damaged or was edited, going by the saves instead", FilePath().string());
        return false;
    }

    aSkills = aSaved;
    return true;
}

static void SaveProgress()
{
    const auto nChecksum = Checksum(aSkills);
    std::ofstream file(FilePath(), std::ios::binary);
    file.write(reinterpret_cast<const char*>(aSkills.data()), aSkills.size());
    file.write(reinterpret_cast<const char*>(&nChecksum), sizeof(nChecksum));
    file.close();
    if (!file)
        LogWarn("Missions: {} could not be written", FilePath().string());
}

// 1 to 4 from Greenhorn to Veteran, nUnknownSkill or nNotCompleted.
export int32_t CompletedSkill(size_t nMission)
{
    return aSkills[nMission];
}

// A mission finished out of turn, say from the console, unlocks nothing until the ones before it are done.
export size_t UnlockedMissions()
{
    const size_t nCompleted = std::ranges::find(aSkills, nNotCompleted) - aSkills.begin();
    return (std::min)(nCompleted + 1, aSkills.size());
}

// Briefings and the credits end here too, and are not in the list.
static void MissionEnd_Hook(SafetyHookContext&)
{
    const auto missions = Missions();
    const auto map = GameCvarText("mapname");
    const auto itMission = std::ranges::find_if(missions, [&map](const Mission& m) { return map == m.szMap; });
    if (itMission == missions.end())
        return;

    auto& nBest = aSkills[itMission - missions.begin()];
    const auto nSkill = static_cast<int8_t>(std::atoi(GameCvarText("g_gameskill").c_str()) + 1);
    if (nSkill <= nBest)
        return;

    nBest = nSkill;
    SaveProgress();
}

// Every mission saves on its start, so campaigns from before this feature keep their progress.
static void ImportOldSaves()
{
    const auto missions = Missions();
    const auto folder = GetExeModulePath() / (IsUnitedOffensive() ? "uo" : "Main") / "save" / "autosave";
    for (size_t i = 1; i < missions.size(); ++i)
    {
        if (!std::filesystem::exists(folder / (std::string(missions[i].szMap) + ".svg")))
            break;
        aSkills[i - 1] = nUnknownSkill;
    }

    SaveProgress();
}

// The dll comes back at a new base on every map, so the old hooks are left behind.
static void HookGame()
{
    const auto nGame = reinterpret_cast<uintptr_t>(GetModuleHandleW(GameDll()));
    if (!nGame)
        return;

    for (const auto nOffset : { g.nMissionEnd, g.nCinematicEnd })
    {
        if (!nOffset)
            continue;
        if (!Matches(nGame + nOffset, bMissionEnd, sizeof(bMissionEnd)))
            return LogWarn("Missions: unknown game dll, progress is not kept");

        new SafetyHookMid(safetyhook::create_mid(reinterpret_cast<void*>(nGame + nOffset), MissionEnd_Hook));
    }
}

class MissionProgress
{
public:
    MissionProgress()
    {
        PavlovFix::onInitEvent() += []()
        {
            if (IsMultiplayer())
                return;

            aSkills.assign(Missions().size(), nNotCompleted);
            if (!LoadProgress())
                ImportOldSaves();

            CallbackHandler::RegisterCallback(GameDll(), HookGame);
        };
    }
} MissionProgress;
