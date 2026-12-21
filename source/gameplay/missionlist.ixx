module;

#include <common.hxx>
#include <span>

export module missionlist;

import common;

// Named as the game's own loading screens name them. The game's fonts are Windows-1252, so premake5.lua
// has this file's UTF-8 text compiled to that.
static_assert(sizeof("é") == 2);

export struct Mission
{
    const char* szMap;
    const char* szName;
    // The map holding the briefing shown first, where there is one.
    const char* szBriefing = nullptr;
};

// In the order the campaign plays them.
static constexpr Mission aBase[]
{
    { "training", "Camp Toccoa" },
    { "pathfinder", "Pathfinder", "us_intro" },
    { "burnville", "Ste. Mère Eglise" },
    { "dawnville", "Ste. Mère Eglise - Day" },
    { "carride", "Normandy Route N13" },
    { "brecourt", "Brecourt Manor" },
    { "chateau", "Alps Chateau", "us_mid" },
    { "powcamp", "Dulag IIIA" },
    { "pegasusnight", "Pegasus Bridge", "uk_6ab" },
    { "pegasusday", "Pegasus Bridge - Day" },
    { "dam", "The Eder Dam", "uk_sas" },
    { "truckride", "Eder Dam Getaway" },
    { "airfield", "Airfield Escape" },
    { "ship", "Battleship Tirpitz" },
    { "stalingrad", "Stalingrad", "ru_stalingrad" },
    { "redsquare", "Red Square" },
    { "trainstation", "Trainstation" },
    { "sewer", "Stalingrad Sewers" },
    { "pavlov", "Pavlov's House" },
    { "factory", "Warsaw Factory" },
    { "railyard", "Warsaw Railyards" },
    { "tankdrivecountry", "Oder River Country" },
    { "tankdrivetown", "Oder River Town" },
    { "hurtgen", "Festung Recogne", "allied_start" },
    { "rocket", "V-2 Rocket Site" },
    { "berlin", "The Reichstag" },
};

static constexpr Mission aUO[]
{
    { "bastogne1", "Bois Jacques" },
    { "bastogne2", "Crossroads" },
    { "foy", "Foy" },
    { "noville", "Noville" },
    { "bomber", "Bomber", "gmi_uk_intro" },
    { "trainbridge", "Train Bridge" },
    { "sicily1", "Sicily 1", "gmi_uk_mid" },
    { "sicily2", "Sicily Chase" },
    { "trenches", "Trenches", "gmi_ru_intro" },
    { "ponyri", "Ponyri" },
    { "kursk", "Kursk" },
    { "kharkov1", "Kharkov Outskirts" },
    { "kharkov2", "Kharkov Station" },
};

export std::span<const Mission> Missions()
{
    if (IsUnitedOffensive())
        return aUO;
    return aBase;
}

// The game has no texts for these.
export struct MissionPageText
{
    const char* szTitle;
    const char* szLocked;
    const char* szCompleted;
};

// In the order of cl_language.
static constexpr MissionPageText aPageTexts[]
{
    { "Mission Select", "Locked", "Completed" },
    { "Sélection de mission", "Verrouillée", "Terminée" },
    { "Missionsauswahl", "Gesperrt", "Abgeschlossen" },
    { "Selezione missione", "Bloccata", "Completata" },
    { "Selección de misión", "Bloqueada", "Completada" },
};

// Any other language reads English.
export const MissionPageText& MissionTexts(size_t nLanguage)
{
    return aPageTexts[nLanguage < std::size(aPageTexts) ? nLanguage : 0];
}
