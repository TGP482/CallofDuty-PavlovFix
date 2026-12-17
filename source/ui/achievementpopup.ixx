module;

#include <common.hxx>
#include <chrono>

export module achievementpopup;

import achievementlist;
import achievements;
import common;
import fpscounter;
import settings;

// A new achievement at the top of the screen, one at a time, on the soft bar of the game's own menus.

using Color = std::array<float, 4>;
using Clock = std::chrono::steady_clock;

// CoDSP.exe. The renderer's exports are pointers.
namespace engine
{
    constexpr uintptr_t nClientState = 0x01439260;
    constexpr int32_t nStateLoading = 1;

    constexpr uintptr_t nScreenWidth = 0x0143942C;
    constexpr uintptr_t nScreenHeight = 0x01439430;

    constexpr uintptr_t nRegisterShader = 0x01426D70;
    constexpr uintptr_t nSetColor = 0x01426DCC;
    constexpr uintptr_t nStretchPic = 0x01426DD0;

    // As the menus register their pictures.
    constexpr int32_t nImageUi = 2;

    using RegisterShader_t = int32_t(__cdecl*)(const char* szName, int32_t nImageType);
    using SetColor_t = void(__cdecl*)(const float* pColor);
    using StretchPic_t = void(__cdecl*)(float fX, float fY, float fWidth, float fHeight, float fS0, float fT0,
        float fS1, float fT1, int32_t nShader);
}

static constexpr auto szBackground = "ui/assets/gradientbar2.tga";
static constexpr float fBackgroundAlpha = 0.85f;

// The bar fades out toward both ends, so it runs on well past the text.
static constexpr float fBackgroundScale = 2.3f;

static constexpr float fShowSeconds = 7.0f;
static constexpr float fFadeSeconds = 0.5f;

// The first frame after a level load comes seconds after the last one, so none counts for more than this.
static constexpr float fMaxFrameSeconds = 0.1f;

// In the 640x480 space.
static constexpr float fCentreX = 320.0f;
static constexpr float fTop = 18.0f;
static constexpr float fPadding = 7.5f;
static constexpr float fLineGap = 4.5f;

struct Line
{
    const char* szText;
    float fSize;
    Color color;
};

static constexpr float fTitleSize = 12.0f;
static constexpr float fNameSize = 15.0f;
static constexpr float fDescriptionSize = 10.5f;
static constexpr Color TitleColor{ 0.96f, 0.66f, 0.04f, 0.9f };
static constexpr Color NameColor{ 1.0f, 1.0f, 1.0f, 1.0f };
static constexpr Color DescriptionColor{ 0.9f, 0.9f, 0.9f, 1.0f };

static const Achievement* pShown = nullptr;
static float fAge = 0.0f;

// Pictures go in as pixels, text in the 640x480 space.
static void DrawBackground(float fWidth, float fY, float fHeight, float fAlpha)
{
    const auto fScaleX = *reinterpret_cast<const int32_t*>(engine::nScreenWidth) / 640.0f;
    const auto fScaleY = *reinterpret_cast<const int32_t*>(engine::nScreenHeight) / 480.0f;
    const auto RegisterShader = *reinterpret_cast<engine::RegisterShader_t*>(engine::nRegisterShader);
    const auto SetColor = *reinterpret_cast<engine::SetColor_t*>(engine::nSetColor);
    const auto StretchPic = *reinterpret_cast<engine::StretchPic_t*>(engine::nStretchPic);

    const float aBlack[4] = { 0.0f, 0.0f, 0.0f, fBackgroundAlpha * fAlpha };
    const auto nShader = RegisterShader(szBackground, engine::nImageUi);
    SetColor(aBlack);
    StretchPic((fCentreX - fWidth / 2) * fScaleX, fY * fScaleY, fWidth * fScaleX, fHeight * fScaleY, 0, 0, 1, 1, nShader);
    SetColor(nullptr);
}

static void DrawLineCentred(const Line& line, float fY, float fAlpha)
{
    auto color = line.color;
    color[3] *= fAlpha;
    DrawHudText(line.szText, fCentreX - HudTextWidth(line.szText, line.fSize) / 2, fY, line.fSize, color.data());
}

static void DrawPopup(const Achievement& achievement, float fAlpha)
{
    const auto& text = TextOf(achievement);
    const Line title{ UnlockedTitle(), fTitleSize, TitleColor };
    const Line name{ text.szName, fNameSize, NameColor };
    const Line description{ text.szDescription, fDescriptionSize, DescriptionColor };
    const auto fNameY = fTop + title.fSize + fLineGap;
    const auto fDescriptionY = fNameY + name.fSize + fLineGap;

    auto fTextWidth = 0.0f;
    for (const auto& line : { title, name, description })
        fTextWidth = (std::max)(fTextWidth, HudTextWidth(line.szText, line.fSize));
    const auto fHeight = fDescriptionY + description.fSize - fTop + 2 * fPadding;
    DrawBackground(fTextWidth * fBackgroundScale, fTop - fPadding, fHeight, fAlpha);

    DrawLineCentred(title, fTop, fAlpha);
    DrawLineCentred(name, fNameY, fAlpha);
    DrawLineCentred(description, fDescriptionY, fAlpha);
}

static float FrameSeconds()
{
    static auto last = Clock::now();
    const auto now = Clock::now();
    const std::chrono::duration<float> elapsed = now - last;
    last = now;
    return (std::min)(elapsed.count(), fMaxFrameSeconds);
}

static void Show(const Achievement* pAchievement)
{
    pShown = pAchievement;
    fAge = 0.0f;
}

static void Update()
{
    // An unlock ends the level. Its popup waits out the load.
    if (*reinterpret_cast<const int32_t*>(engine::nClientState) == engine::nStateLoading)
        return;

    fAge += FrameSeconds();
    if (!pShown || fAge >= fShowSeconds)
        Show(TakeUnlocked());

    // Off, an unlock is dropped instead of waiting for the setting to come back on.
    if (!PavlovFixSettings.GetInt(PREF_ACHIEVEMENTNOTIFICATION))
        pShown = nullptr;

    if (pShown)
        DrawPopup(*pShown, std::clamp((std::min)(fAge, fShowSeconds - fAge) / fFadeSeconds, 0.0f, 1.0f));
}

class AchievementPopup
{
public:
    AchievementPopup()
    {
        if (HasAchievements())
            PavlovFix::onOverlayEvent() += Update;
    }
} AchievementPopup;
