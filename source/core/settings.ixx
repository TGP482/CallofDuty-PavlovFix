module;

#include <common.hxx>
#include <FileWatch.hpp>
#include <variant>
#include <fstream>

export module settings;

import common;
import logging;

export enum Pref
{
    PREF_SKIPINTRO,
    PREF_PAUSEONFOCUSLOSS,
    PREF_LARGEADDRESSAWARE,
    PREF_ACHIEVEMENTNOTIFICATION,
    PREF_ANISOTROPICFILTERING,
    PREF_MSAA,
    PREF_SMAA,
    PREF_XBOX360GAMMA,
    PREF_SSAO,
    PREF_SHADOWS,
    PREF_DRAWDISTANCE,
    PREF_PICKUPGLOW,
    PREF_OBJECTIVEGLOW,
    PREF_MAXFRAMERATE,
    PREF_FPSCOUNTER,
    PREF_INTERNALRESOLUTIONX,
    PREF_INTERNALRESOLUTIONY,
    PREF_SCALINGFILTER,
    PREF_HUDSCALE,
    PREF_HITINDICATOR,
    PREF_FIELDOFVIEW,
    PREF_VIEWMODELFIELDOFVIEW,
    PREF_STICKLAYOUT,
    PREF_BUTTONLAYOUT,
    PREF_LOOKSENSITIVITY,
    PREF_INVERTXAXIS,
    PREF_INVERTYAXIS,
    PREF_VIBRATION,
    PREF_AIMASSIST,

    COUNT,
};

export class CSettings
{
private:
    using PrefValue = std::variant<int32_t, float>;

    static inline std::array<PrefValue, static_cast<size_t>(Pref::COUNT)> mPrefs;

    static void OnIniChanged(const std::string&, const filewatch::Event change_type)
    {
        if (change_type != filewatch::Event::modified)
            return;

        ReadIniSettings();
        PavlovFix::onIniFileChange().executeAll();
    }

public:
    static inline void ReadIniSettings()
    {
        CIniReader ini("");
        mPrefs[PREF_SKIPINTRO] = std::clamp(ini.ReadInteger("General", "SkipIntro", 1), 0, 1);
        mPrefs[PREF_PAUSEONFOCUSLOSS] = std::clamp(ini.ReadInteger("General", "PauseOnFocusLoss", 1), 0, 1);
        mPrefs[PREF_LARGEADDRESSAWARE] = std::clamp(ini.ReadInteger("General", "LargeAddressAware", 1), 0, 1);
        mPrefs[PREF_ACHIEVEMENTNOTIFICATION] =
            std::clamp(ini.ReadInteger("General", "AchievementNotification", 1), 0, 1);
        mPrefs[PREF_ANISOTROPICFILTERING] = std::clamp(ini.ReadInteger("Graphics", "AnisotropicFiltering", 16), 0, 16);
        mPrefs[PREF_MSAA] = std::clamp(ini.ReadInteger("Graphics", "MSAA", 4), 0, 8);
        mPrefs[PREF_SMAA] = std::clamp(ini.ReadInteger("Graphics", "SMAA", 0), 0, 1);
        mPrefs[PREF_XBOX360GAMMA] = std::clamp(ini.ReadInteger("Graphics", "Xbox360Gamma", 0), 0, 1);
        mPrefs[PREF_SSAO] = std::clamp(ini.ReadInteger("Graphics", "SSAO", 0), 0, 1);
        mPrefs[PREF_SHADOWS] = std::clamp(ini.ReadInteger("Graphics", "Shadows", 0), 0, 1);
        mPrefs[PREF_DRAWDISTANCE] = std::clamp(ini.ReadInteger("Graphics", "DrawDistance", 1), 1, 8);
        mPrefs[PREF_PICKUPGLOW] = std::clamp(ini.ReadInteger("Graphics", "PickupGlow", 1), 0, 1);
        mPrefs[PREF_OBJECTIVEGLOW] = std::clamp(ini.ReadInteger("Graphics", "ObjectiveGlow", 1), 0, 1);
        mPrefs[PREF_MAXFRAMERATE] = (std::max)(ini.ReadInteger("Display", "MaxFrameRate", 1), 0);
        mPrefs[PREF_FPSCOUNTER] = std::clamp(ini.ReadInteger("Display", "FPSCounter", 0), 0, 1);
        mPrefs[PREF_INTERNALRESOLUTIONX] = std::clamp(ini.ReadInteger("Display", "InternalResolutionX", 0), 0, 8192);
        mPrefs[PREF_INTERNALRESOLUTIONY] = std::clamp(ini.ReadInteger("Display", "InternalResolutionY", 0), 0, 8192);
        mPrefs[PREF_SCALINGFILTER] = std::clamp(ini.ReadInteger("Display", "ScalingFilter", 1), 0, 1);
        mPrefs[PREF_HUDSCALE] = std::clamp(ini.ReadInteger("Display", "HudScale", 0), 0, 1);
        mPrefs[PREF_HITINDICATOR] = std::clamp(ini.ReadInteger("Display", "HitIndicator", 1), 0, 1);
        mPrefs[PREF_FIELDOFVIEW] = std::clamp(ini.ReadFloat("FieldOfView", "FieldOfView", 91.31f), 1.0f, 160.0f);
        mPrefs[PREF_VIEWMODELFIELDOFVIEW] =
            std::clamp(ini.ReadFloat("FieldOfView", "ViewmodelFieldOfView", 80.0f), 1.0f, 160.0f);
        mPrefs[PREF_STICKLAYOUT] = std::clamp(ini.ReadInteger("Controller", "StickLayout", 0), 0, 1);
        mPrefs[PREF_BUTTONLAYOUT] = std::clamp(ini.ReadInteger("Controller", "ButtonLayout", 0), 0, 1);
        mPrefs[PREF_LOOKSENSITIVITY] = std::clamp(ini.ReadFloat("Controller", "LookSensitivity", 5.0f), 0.1f, 20.0f);
        mPrefs[PREF_INVERTXAXIS] = std::clamp(ini.ReadInteger("Controller", "InvertXAxis", 0), 0, 1);
        mPrefs[PREF_INVERTYAXIS] = std::clamp(ini.ReadInteger("Controller", "InvertYAxis", 0), 0, 1);
        mPrefs[PREF_VIBRATION] = std::clamp(ini.ReadInteger("Controller", "Vibration", 100), 0, 200);
        mPrefs[PREF_AIMASSIST] = std::clamp(ini.ReadInteger("Controller", "AimAssist", 1), 0, 1);

        static std::once_flag flag;
        std::call_once(flag, [&]()
        {
            if (std::filesystem::exists(ini.GetIniPath()))
            {
                static filewatch::FileWatch<std::string> watch(ini.GetIniPath().string(), OnIniChanged);
            }
        });
    }

public:
    int32_t GetInt(Pref name) { return std::get<int32_t>(mPrefs[name]); }
    float GetFloat(Pref name) { return std::get<float>(mPrefs[name]); }
    float GetNumber(Pref name)
    {
        return std::holds_alternative<float>(mPrefs[name]) ? GetFloat(name) : static_cast<float>(GetInt(name));
    }
} PavlovFixSettings;

// Reads a setting into a variable now and on every ini re-read; T covers atomics too.
export template<class T>
void BindBool(T& target, Pref pref)
{
    ApplyAndWatch([&target, pref]() { target = PavlovFixSettings.GetInt(pref) != 0; });
}

export template<class T>
void BindInt(T& target, Pref pref)
{
    ApplyAndWatch([&target, pref]() { target = PavlovFixSettings.GetInt(pref); });
}

export template<class T>
void BindFloat(T& target, Pref pref)
{
    ApplyAndWatch([&target, pref]() { target = PavlovFixSettings.GetFloat(pref); });
}

// Only the number is swapped, so the line keeps its comment.
static std::string WithValue(const std::string& line, size_t nEquals, const std::string& value)
{
    const auto nComment = line.find("//", nEquals);
    auto head = line.substr(0, nEquals + 1) + " " + value;

    if (nComment != std::string::npos)
    {
        head.resize((std::max)(head.size() + 1, nComment), ' ');
        head += line.substr(nComment);
    }

    return head;
}

// Keys are "Section/Key". Applied ahead of the file watcher, so a vid_restart right after already sees them.
export void SaveIniValues(const std::map<std::string, std::string>& changes)
{
    const auto path = CIniReader("").GetIniPath();
    std::ifstream in(path);
    if (!in)
        return LogWarn("Settings: {} could not be read", path.string());

    std::vector<std::string> aLines;
    std::string line, section;
    // Each section's last key or header line.
    std::map<std::string, size_t> lastLine;
    auto missing = changes;

    while (std::getline(in, line))
    {
        const auto nEquals = line.find('=');

        if (line.starts_with('['))
        {
            section = line.substr(1, line.find(']') - 1);
            lastLine[section] = aLines.size();
        }
        else if (nEquals != std::string::npos)
        {
            auto key = line.substr(0, nEquals);
            key.erase(key.find_last_not_of(" \t") + 1);
            lastLine[section] = aLines.size();
            missing.erase(section + "/" + key);

            if (const auto it = changes.find(section + "/" + key); it != changes.end())
                line = WithValue(line, nEquals, it->second);
        }

        aLines.push_back(line);
    }

    in.close();

    // An ini from an older version lacks newer keys, they go after the last key of their section.
    for (const auto& [name, value] : missing)
    {
        const auto nSlash = name.find('/');
        const auto szSection = name.substr(0, nSlash);
        const auto szLine = name.substr(nSlash + 1) + " = " + value;
        const auto it = lastLine.find(szSection);

        if (it == lastLine.end())
        {
            aLines.push_back("[" + szSection + "]");
            aLines.push_back(szLine);
            lastLine[szSection] = aLines.size() - 1;
            continue;
        }

        const auto nAt = it->second + 1;
        aLines.insert(aLines.begin() + nAt, szLine);
        for (auto& [szOther, nLast] : lastLine)
        {
            if (nLast >= nAt)
                ++nLast;
        }
        it->second = nAt;
    }

    std::ofstream out(path, std::ios::trunc);
    for (const auto& l : aLines)
        out << l << '\n';
    out.close();

    PavlovFixSettings.ReadIniSettings();
    PavlovFix::onIniFileChange().executeAll();
}
