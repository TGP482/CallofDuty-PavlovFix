module;

#include <common.hxx>
#include <span>

export module achievementlist;

// The names and descriptions of the Xbox 360 version, in the five languages it has them in. The game's fonts are
// Windows-1252, so premake5.lua has this file's UTF-8 text compiled to that.
static_assert(sizeof("é") == 2);

namespace engine
{
    // cl_language, base game single player.
    constexpr uintptr_t nLanguageCvar = 0x014BD624;
    constexpr size_t nCvarInteger = 0x20;
}

// In the order of cl_language.
static constexpr size_t nLanguages = 5;

export struct AchievementText
{
    const char* szName;
    const char* szDescription;
};

export struct Achievement
{
    const char* szId;
    std::array<AchievementText, nLanguages> aTexts;
    bool bUnlocked = false;
};

static constexpr const char* aUnlockedTitles[nLanguages]
{
    "Achievement Unlocked", "Succès déverrouillé", "Erfolg freigeschaltet", "Obiettivo sbloccato", "Logro desbloqueado"
};

// Not in the console's texts, which its dashboard showed.
export struct PageText
{
    const char* szTitle;
    const char* szUnlocked;
    const char* szLocked;
    const char* szReset;
    const char* szAskReset;
};

static constexpr PageText aPageTexts[nLanguages]
{
    { "Achievements", "Unlocked", "Locked", "Reset Achievements",
        "Are you sure you want to reset every achievement?" },
    { "Succès", "Déverrouillé", "Verrouillé", "Réinitialiser les succès",
        "Voulez-vous vraiment réinitialiser tous les succès ?" },
    { "Erfolge", "Freigeschaltet", "Gesperrt", "Erfolge zurücksetzen", "Wirklich alle Erfolge zurücksetzen?" },
    { "Obiettivi", "Sbloccato", "Bloccato", "Azzera obiettivi", "Vuoi davvero azzerare tutti gli obiettivi?" },
    { "Logros", "Desbloqueado", "Bloqueado", "Restablecer logros",
        "¿Seguro que quieres restablecer todos los logros?" },
};

export std::span<Achievement> AchievementList()
{
    static Achievement aAchievements[]
    {
        { "first_termer",
            {{
                { "First Termer", "Complete Training." },
                { "Petit nouveau", "Terminer l'entraînement." },
                { "Frischling", "Beenden Sie das Training." },
                { "Recluta", "Completa l'addestramento." },
                { "Novato", "Completa Training." },
            }} },
        { "old_glory",
            {{
                { "Old Glory", "Complete the American missions." },
                { "Gloire d'antan", "Terminer les missions américaines." },
                { "Stars and Stripes", "Beenden Sie die amerikanischen Missionen." },
                { "Vecchia gloria", "Completa le missioni americane." },
                { "Vieja gloria", "Completa las misiones americanas." },
            }} },
        { "union_jack",
            {{
                { "Union Jack", "Complete the British missions." },
                { "Union Jack", "Terminer les missions britanniques." },
                { "Union Jack", "Beenden Sie die britischen Missionen." },
                { "Union Jack", "Completa le missioni britanniche." },
                { "Bandera británica", "Completa las misiones británicas." },
            }} },
        { "victory_banner",
            {{
                { "Victory Banner", "Complete the Russian missions." },
                { "Bannière de la victoire", "Terminer les missions russes." },
                { "Siegesbanner", "Beenden Sie die russischen Missionen." },
                { "Stendardo della vittoria", "Completa le missioni russe." },
                { "Bandera de la victoria", "Completa las misiones rusas." },
            }} },
        { "tank_breaker",
            {{
                { "Tank Breaker", "Finish Hurtgen." },
                { "Ennemi des chars", "Terminer Hurtgen." },
                { "Panzerbrecher", "Beenden Sie 'Hurtgen'." },
                { "Distruttore di carri", "Completa Hurtgen." },
                { "Rompetanques", "Acaba Hurtgen." },
            }} },
        { "rockets_red_glare",
            {{
                { "Rocket's Red Glare", "Finish Rocket." },
                { "Lumière sur Rocket", "Terminer Rocket." },
                { "Raketenfeuer", "Beenden Sie 'Rocket'." },
                { "Il bagliore rosso del razzo", "Completa Rocket." },
                { "Rocket's Red Glare", "Acaba Rocket." },
            }} },
        { "flag_over_the_reichstag",
            {{
                { "Flag over the Reichstag", "Finish Berlin." },
                { "Le Reichstag est à nous !", "Terminer Berlin." },
                { "Flagge auf dem Reichstag", "Beenden Sie 'Berlin'." },
                { "Bandiera sul Reichstag", "Completa Berlin." },
                { "Bandera sobre el Reichstag", "Acaba Berlin." },
            }} },
        { "war_hero",
            {{
                { "War Hero", "Complete the game on the hardest difficulty." },
                { "Héros de guerre", "Terminer le jeu à la difficulté la plus haute." },
                { "Kriegsheld", "Beenden Sie das Spiel auf der schwierigsten Stufe." },
                { "Eroe di guerra", "Completa il gioco alla massima difficoltà." },
                { "Héroe de guerra", "Completa el juego en la dificultad mayor." },
            }} },
        { "gunslinger",
            {{
                { "Gunslinger",
                    "Get kills using a pistol, rifle, submachine gun, and grenade in a mission without dying." },
                { "Cowboy",
                    "Éliminer vos ennemis avec un pistolet, un fusil, une mitrailleuse et une grenade sans mourir." },
                { "Revolverheld",
                    "Erledigen Sie in einer Mission Gegner mit Pistole, Gewehr, MP und Granate, ohne zu sterben." },
                { "Pistolero",
                    "Finisci una missione senza morire usando una pistola, un fucile, una mitragliatrice e una granata." },
                { "Pistolero",
                    "Causa bajas con una pistola, un fusil, un subfusil y una granada en una misión sin morir." },
            }} },
        { "pea_shooter",
            {{
                { "Pea Shooter", "Complete a mission using only a pistol and no melee attacks." },
                { "Lance-pierres", "Termine une mission en utilisant uniquement un pistolet." },
                { "Bleispritze", "Beenden Sie eine Mission nur mit der Pistole." },
                { "Pistola giocattolo", "Completa una missione usando solo la pistola." },
                { "Tirachinas", "Completa una misión usando solo una pistola." },
            }} },
        { "survivor",
            {{
                { "Survivor", "Complete a mission without dying or loading a checkpoint." },
                { "Question de survie", "Terminer une mission sans mourir." },
                { "Überlebenskünstler", "Beenden Sie eine Mission ohne zu sterben." },
                { "Sopravvissuto", "Completa una missione senza mai morire." },
                { "Superviviente", "Completa una misión sin morir." },
            }} },
        { "won_the_war",
            {{
                { "Won The War", "Complete the game." },
                { "Victoire !", "Terminer le jeu." },
                { "Siegertyp", "Beenden Sie das Spiel." },
                { "Vincitore assoluto", "Completa il gioco." },
                { "Ganaste la guerra", "Completa el juego." },
            }} },
    };
    return aAchievements;
}

// The languages the console has no texts for read English.
static size_t Language()
{
    const auto nCvar = *reinterpret_cast<const uintptr_t*>(engine::nLanguageCvar);
    const auto nLanguage = nCvar ? *reinterpret_cast<const uint32_t*>(nCvar + engine::nCvarInteger) : 0;
    return nLanguage < nLanguages ? nLanguage : 0;
}

export const AchievementText& TextOf(const Achievement& achievement)
{
    return achievement.aTexts[Language()];
}

export const char* UnlockedTitle()
{
    return aUnlockedTitles[Language()];
}

export const PageText& AchievementPageText()
{
    return aPageTexts[Language()];
}
