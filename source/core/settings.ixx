module;

#include <common.hxx>
#include <FileWatch.hpp>
#include <variant>

export module settings;

import common;

export enum Pref
{
    PREF_SKIPINTRO,
    PREF_ANISOTROPICFILTERING,
    PREF_MSAA,
    PREF_XBOX360GAMMA,
    PREF_SSAO,
    PREF_SHADOWS,
    PREF_DRAWDISTANCE,
    PREF_PICKUPGLOW,
    PREF_MAXFRAMERATE,
    PREF_INTERNALRESOLUTIONX,
    PREF_INTERNALRESOLUTIONY,
    PREF_SCALINGFILTER,
    PREF_CONSOLEHUD,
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
        mPrefs[PREF_ANISOTROPICFILTERING] = std::clamp(ini.ReadInteger("Graphics", "AnisotropicFiltering", 16), 0, 16);
        mPrefs[PREF_MSAA] = std::clamp(ini.ReadInteger("Graphics", "MSAA", 4), 0, 8);
        mPrefs[PREF_XBOX360GAMMA] = std::clamp(ini.ReadInteger("Graphics", "Xbox360Gamma", 0), 0, 1);
        mPrefs[PREF_SSAO] = std::clamp(ini.ReadInteger("Graphics", "SSAO", 0), 0, 1);
        mPrefs[PREF_SHADOWS] = std::clamp(ini.ReadInteger("Graphics", "Shadows", 0), 0, 1);
        mPrefs[PREF_DRAWDISTANCE] = std::clamp(ini.ReadInteger("Graphics", "DrawDistance", 1), 1, 8);
        mPrefs[PREF_PICKUPGLOW] = std::clamp(ini.ReadInteger("Graphics", "PickupGlow", 1), 0, 1);
        mPrefs[PREF_MAXFRAMERATE] = (std::max)(ini.ReadInteger("Display", "MaxFrameRate", 1), 0);
        mPrefs[PREF_INTERNALRESOLUTIONX] = std::clamp(ini.ReadInteger("Display", "InternalResolutionX", 0), 0, 8192);
        mPrefs[PREF_INTERNALRESOLUTIONY] = std::clamp(ini.ReadInteger("Display", "InternalResolutionY", 0), 0, 8192);
        mPrefs[PREF_SCALINGFILTER] = std::clamp(ini.ReadInteger("Display", "ScalingFilter", 1), 0, 1);
        mPrefs[PREF_CONSOLEHUD] = std::clamp(ini.ReadInteger("Display", "ConsoleHud", 0), 0, 1);
        mPrefs[PREF_HITINDICATOR] = std::clamp(ini.ReadInteger("Display", "HitIndicator", 1), 0, 1);
        mPrefs[PREF_FIELDOFVIEW] = std::clamp(ini.ReadFloat("FieldOfView", "FieldOfView", 91.31f), 1.0f, 160.0f);
        mPrefs[PREF_VIEWMODELFIELDOFVIEW] =
            std::clamp(ini.ReadFloat("FieldOfView", "ViewmodelFieldOfView", 80.0f), 1.0f, 160.0f);
        mPrefs[PREF_STICKLAYOUT] = std::clamp(ini.ReadInteger("Controller", "StickLayout", 0), 0, 1);
        mPrefs[PREF_BUTTONLAYOUT] = std::clamp(ini.ReadInteger("Controller", "ButtonLayout", 0), 0, 1);
        mPrefs[PREF_LOOKSENSITIVITY] = std::clamp(ini.ReadFloat("Controller", "LookSensitivity", 5.0f), 1.0f, 10.0f);
        mPrefs[PREF_INVERTXAXIS] = std::clamp(ini.ReadInteger("Controller", "InvertXAxis", 0), 0, 1);
        mPrefs[PREF_INVERTYAXIS] = std::clamp(ini.ReadInteger("Controller", "InvertYAxis", 0), 0, 1);
        mPrefs[PREF_VIBRATION] = std::clamp(ini.ReadInteger("Controller", "Vibration", 1), 0, 1);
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
