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
    PREF_VOLUMETRICFOG,
    PREF_SHADOWS,
    PREF_DRAWDISTANCE,
    PREF_PICKUPGLOW,
    PREF_MAXFRAMERATE,
    PREF_INTERNALRESOLUTIONX,
    PREF_INTERNALRESOLUTIONY,
    PREF_SCALINGFILTER,
    PREF_CONSOLEHUD,
    PREF_HITINDICATOR,
    PREF_SPRINT,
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
    using PrefValue = std::variant<int32_t, float, std::string>;

    static inline std::array<PrefValue, static_cast<size_t>(Pref::COUNT)> mPrefs;

public:
    static inline void ReadIniSettings()
    {
        CIniReader iniReader("");
        mPrefs[PREF_SKIPINTRO] = std::clamp(iniReader.ReadInteger("General", "SkipIntro", 1), 0, 1);
        mPrefs[PREF_ANISOTROPICFILTERING] = std::clamp(iniReader.ReadInteger("Graphics", "AnisotropicFiltering", 16), 0, 16);
        mPrefs[PREF_MSAA] = std::clamp(iniReader.ReadInteger("Graphics", "MSAA", 4), 0, 8);
        mPrefs[PREF_XBOX360GAMMA] = std::clamp(iniReader.ReadInteger("Graphics", "Xbox360Gamma", 0), 0, 1);
        mPrefs[PREF_SSAO] = std::clamp(iniReader.ReadInteger("Graphics", "SSAO", 0), 0, 1);
        mPrefs[PREF_VOLUMETRICFOG] = std::clamp(iniReader.ReadInteger("Graphics", "VolumetricFog", 0), 0, 1);
        mPrefs[PREF_SHADOWS] = std::clamp(iniReader.ReadInteger("Graphics", "Shadows", 0), 0, 1);
        mPrefs[PREF_DRAWDISTANCE] = std::clamp(iniReader.ReadInteger("Graphics", "DrawDistance", 1), 1, 8);
        mPrefs[PREF_PICKUPGLOW] = std::clamp(iniReader.ReadInteger("Graphics", "PickupGlow", 1), 0, 1);
        mPrefs[PREF_MAXFRAMERATE] = (std::max)(iniReader.ReadInteger("Display", "MaxFrameRate", 1), 0);
        mPrefs[PREF_INTERNALRESOLUTIONX] = std::clamp(iniReader.ReadInteger("Display", "InternalResolutionX", 0), 0, 8192);
        mPrefs[PREF_INTERNALRESOLUTIONY] = std::clamp(iniReader.ReadInteger("Display", "InternalResolutionY", 0), 0, 8192);
        mPrefs[PREF_SCALINGFILTER] = std::clamp(iniReader.ReadInteger("Display", "ScalingFilter", 1), 0, 1);
        mPrefs[PREF_CONSOLEHUD] = std::clamp(iniReader.ReadInteger("Display", "ConsoleHud", 0), 0, 1);
        mPrefs[PREF_HITINDICATOR] = std::clamp(iniReader.ReadInteger("Display", "HitIndicator", 1), 0, 1);
        mPrefs[PREF_SPRINT] = std::clamp(iniReader.ReadInteger("Gameplay", "Sprint", 1), 0, 1);
        mPrefs[PREF_FIELDOFVIEW] = std::clamp(iniReader.ReadFloat("FieldOfView", "FieldOfView", 91.31f), 1.0f, 160.0f);
        mPrefs[PREF_VIEWMODELFIELDOFVIEW] = std::clamp(iniReader.ReadFloat("FieldOfView", "ViewmodelFieldOfView", 80.0f), 1.0f, 160.0f);
        mPrefs[PREF_STICKLAYOUT] = std::clamp(iniReader.ReadInteger("Controller", "StickLayout", 0), 0, 1);
        mPrefs[PREF_BUTTONLAYOUT] = std::clamp(iniReader.ReadInteger("Controller", "ButtonLayout", 0), 0, 1);
        mPrefs[PREF_LOOKSENSITIVITY] = std::clamp(iniReader.ReadFloat("Controller", "LookSensitivity", 5.0f), 1.0f, 10.0f);
        mPrefs[PREF_INVERTXAXIS] = std::clamp(iniReader.ReadInteger("Controller", "InvertXAxis", 0), 0, 1);
        mPrefs[PREF_INVERTYAXIS] = std::clamp(iniReader.ReadInteger("Controller", "InvertYAxis", 0), 0, 1);
        mPrefs[PREF_VIBRATION] = std::clamp(iniReader.ReadInteger("Controller", "Vibration", 1), 0, 1);
        mPrefs[PREF_AIMASSIST] = std::clamp(iniReader.ReadInteger("Controller", "AimAssist", 1), 0, 1);

        static std::once_flag flag;
        std::call_once(flag, [&]()
        {
            if (std::filesystem::exists(iniReader.GetIniPath()))
            {
                static filewatch::FileWatch<std::string> watch(iniReader.GetIniPath().string(), [](const std::string&, const filewatch::Event change_type)
                {
                    if (change_type == filewatch::Event::modified)
                    {
                        ReadIniSettings();
                        PavlovFix::onIniFileChange().executeAll();
                    }
                });
            }
        });
    }

public:
    int32_t GetInt(Pref name) { return std::get<int32_t>(mPrefs[name]); }
    float GetFloat(Pref name) { return std::get<float>(mPrefs[name]); }
    float GetNumber(Pref name) { return std::holds_alternative<float>(mPrefs[name]) ? GetFloat(name) : static_cast<float>(GetInt(name)); }
    std::string GetString(Pref name) { return std::get<std::string>(mPrefs[name]); }
    void SetInt(Pref name, int32_t value) { mPrefs[name] = value; }
    void SetFloat(Pref name, float value) { mPrefs[name] = value; }
    void SetString(Pref name, std::string value) { mPrefs[name] = value; }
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

// Byte patch written while the setting is on, restored while it is off.
export void BindPatch(raw_mem& patch, Pref pref)
{
    ApplyAndWatch([&patch, pref]() { patch.Set(PavlovFixSettings.GetInt(pref) != 0); });
}
