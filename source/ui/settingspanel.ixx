module;

#include <common.hxx>
#include <gl/GL.h>
#include <atomic>
#include <format>
#include <span>
#include <vector>
#include <imgui.h>
#include <backends/imgui_impl_opengl2.h>

#pragma comment(lib, "opengl32.lib")

export module settingspanel;

import common;
import settings;
import logging;
import controller;
import rawmouse;
import cheats;
import hudfixes;
import achievements;

struct GameAddresses
{
    uintptr_t nCbufExecuteText;
};

static constexpr GameAddresses kBase{ 0x00420AC0 };
static constexpr GameAddresses kUO{ 0x00421FB0 };
static constexpr GameAddresses kBaseMP{ 0x0042A180 };
static constexpr GameAddresses kUOMP{ 0x0042BCF0 };

static const auto& g = ForGame(kBase, kUO, kBaseMP, kUOMP);

static constexpr int32_t nExecAppend = 2;
static constexpr int nToggleKey = VK_F10;

// Call of Duty 3's menu: cream text and gold lines, dark text on gold for what is selected.
static constexpr ImVec4 PanelBg{ 0.047f, 0.039f, 0.031f, 0.94f };
static constexpr ImVec4 Border{ 0.682f, 0.557f, 0.365f, 0.80f };
static constexpr ImVec4 Text{ 0.667f, 0.616f, 0.529f, 1.0f };
static constexpr ImVec4 LitText{ 0.047f, 0.039f, 0.031f, 1.0f };
static constexpr ImVec4 Highlight{ 0.682f, 0.557f, 0.365f, 1.0f };
static constexpr ImVec4 Heading{ 0.682f, 0.557f, 0.365f, 1.0f };
static constexpr ImVec4 Dim{ 0.502f, 0.455f, 0.388f, 1.0f };
static constexpr ImVec4 Tab{ 0.282f, 0.227f, 0.082f, 1.0f };
static constexpr ImVec4 TabHovered{ 0.482f, 0.392f, 0.224f, 1.0f };
static constexpr ImVec4 ButtonFill{ 0.282f, 0.227f, 0.082f, 1.0f };
static constexpr ImVec4 ButtonHovered{ 0.482f, 0.392f, 0.224f, 1.0f };
static constexpr ImVec4 Line{ 0.682f, 0.557f, 0.365f, 0.35f };

static constexpr std::pair<ImGuiCol, ImVec4> PanelColors[]
{
    { ImGuiCol_WindowBg, PanelBg }, { ImGuiCol_Border, Border }, { ImGuiCol_Text, Text },
    { ImGuiCol_Header, Highlight }, { ImGuiCol_HeaderHovered, Highlight }, { ImGuiCol_HeaderActive, Highlight },
    { ImGuiCol_Button, ButtonFill }, { ImGuiCol_ButtonHovered, ButtonHovered }, { ImGuiCol_ButtonActive, ButtonHovered },
    { ImGuiCol_FrameBg, Tab }, { ImGuiCol_FrameBgHovered, TabHovered }, { ImGuiCol_FrameBgActive, Highlight },
    { ImGuiCol_ScrollbarGrab, Highlight }, { ImGuiCol_ScrollbarGrabHovered, ButtonHovered },
    { ImGuiCol_ScrollbarGrabActive, Heading }, { ImGuiCol_Separator, Line }, { ImGuiCol_NavHighlight, Text },
};

// Keyboard keys the panel reads, polled rather than taken from window messages: the game owns those.
static constexpr std::pair<int, ImGuiKey> PanelKeys[]
{
    { VK_UP, ImGuiKey_UpArrow }, { VK_DOWN, ImGuiKey_DownArrow },
    { VK_LEFT, ImGuiKey_LeftArrow }, { VK_RIGHT, ImGuiKey_RightArrow },
    { VK_PRIOR, ImGuiKey_PageUp }, { VK_NEXT, ImGuiKey_PageDown },
    { VK_HOME, ImGuiKey_Home }, { VK_END, ImGuiKey_End },
    { VK_RETURN, ImGuiKey_Enter }, { VK_SPACE, ImGuiKey_Space },
    { VK_ESCAPE, ImGuiKey_Escape }, { VK_TAB, ImGuiKey_Tab },
};

static constexpr std::pair<int32_t, ImGuiKey> PadButtons[]
{
    { BTN_UP, ImGuiKey_GamepadDpadUp }, { BTN_DOWN, ImGuiKey_GamepadDpadDown },
    { BTN_LEFT, ImGuiKey_GamepadDpadLeft }, { BTN_RIGHT, ImGuiKey_GamepadDpadRight },
    { BTN_A, ImGuiKey_GamepadFaceDown }, { BTN_B, ImGuiKey_GamepadFaceRight },
    { BTN_LB, ImGuiKey_GamepadL1 }, { BTN_RB, ImGuiKey_GamepadR1 },
};

struct Choice
{
    const char* szText;
    float fValue;
};

static constexpr Choice aOnOff[] = { { "OFF", 0 }, { "ON", 1 } };
static constexpr Choice aHudScales[] = { { "PC", 0 }, { "CONSOLE", 1 } };
static constexpr Choice aScalingFilters[] = { { "POINT", 0 }, { "BILINEAR", 1 } };
static constexpr Choice aAmbientOcclusion[] = { { "OFF", 0 }, { "SSAO", 1 } };
static constexpr Choice aAntiAliasing[] = { { "OFF", 0 }, { "2X MSAA", 2 }, { "4X MSAA", 4 }, { "8X MSAA", 8 } };
static constexpr Choice aAnisotropic[] = { { "OFF", 0 }, { "2X", 2 }, { "4X", 4 }, { "8X", 8 }, { "16X", 16 } };
static constexpr Choice aDrawDistances[] = { { "1X (DEFAULT)", 1 }, { "2X", 2 }, { "4X", 4 }, { "6X", 6 }, { "8X", 8 } };
static constexpr Choice aStickLayouts[] = { { "DEFAULT", 0 }, { "SOUTHPAW", 1 } };
static constexpr Choice aButtonLayouts[] = { { "DEFAULT", 0 }, { "SWAPPED", 1 } };

// The ini keeps 1 for the refresh rate and 0 for unlocked.
static constexpr Choice aMaxFrameRates[] =
{
    { "30", 30 }, { "60", 60 }, { "75", 75 }, { "90", 90 }, { "100", 100 }, { "120", 120 }, { "144", 144 }, { "165", 165 },
    { "240", 240 }, { "360", 360 }, { "REFRESH RATE", 1 }, { "UNLIMITED", 0 },
};

// Whole steps from nMin to nMax, each worth 1 / nDivisor.
struct Range
{
    int32_t nMin;
    int32_t nMax;
    int32_t nStep;
    int32_t nDivisor;
    bool bShowDefault;
    const char* szSuffix = "";
};

static constexpr Range FovRange{ 1, 160, 1, 1, true };
static constexpr Range SensitivityRange{ 1, 200, 1, 10, false };
static constexpr Range ScaleRange{ 20, 200, 5, 1, false };
static constexpr Range VibrationRange{ 0, 200, 10, 1, true, "%" };

struct IniKey
{
    const char* szSection;
    const char* szKey;
};

enum class Kind
{
    Heading,
    Choices,
    Range,
    Scale,
};

struct Row
{
    Kind eKind;
    const char* szLabel;
    IniKey ini{};
    Pref ePref{};
    float fDefault = 0.0f;
    std::span<const Choice> aChoices{};
    Range range{};
    bool bRestart = false;
};

// The last one is for the achievements, see SettingsRows.
static const Row aSettingsRows[] =
{
    { .eKind = Kind::Heading, .szLabel = "DISPLAY" },
    { .eKind = Kind::Scale, .szLabel = "RENDER RESOLUTION", .fDefault = 100, .range = ScaleRange, .bRestart = true },
    { .eKind = Kind::Choices, .szLabel = "SCALING FILTER", .ini = { "Display", "ScalingFilter" },
      .ePref = PREF_SCALINGFILTER, .fDefault = 1, .aChoices = aScalingFilters, .bRestart = true },
    { .eKind = Kind::Choices, .szLabel = "MAX FRAME RATE", .ini = { "Display", "MaxFrameRate" },
      .ePref = PREF_MAXFRAMERATE, .fDefault = 1, .aChoices = aMaxFrameRates },
    { .eKind = Kind::Choices, .szLabel = "FPS COUNTER", .ini = { "Display", "FPSCounter" },
      .ePref = PREF_FPSCOUNTER, .fDefault = 0, .aChoices = aOnOff },
    { .eKind = Kind::Choices, .szLabel = "HUD SCALE", .ini = { "Display", "HudScale" },
      .ePref = PREF_HUDSCALE, .fDefault = 0, .aChoices = aHudScales },
    { .eKind = Kind::Choices, .szLabel = "HIT INDICATOR", .ini = { "Display", "HitIndicator" },
      .ePref = PREF_HITINDICATOR, .fDefault = 1, .aChoices = aOnOff },

    { .eKind = Kind::Heading, .szLabel = "GRAPHICS" },
    { .eKind = Kind::Choices, .szLabel = "ANTI ALIASING", .ini = { "Graphics", "MSAA" },
      .ePref = PREF_MSAA, .fDefault = 0, .aChoices = aAntiAliasing, .bRestart = true },
    { .eKind = Kind::Choices, .szLabel = "SMAA", .ini = { "Graphics", "SMAA" },
      .ePref = PREF_SMAA, .fDefault = 0, .aChoices = aOnOff },
    { .eKind = Kind::Choices, .szLabel = "ANISOTROPIC FILTERING", .ini = { "Graphics", "AnisotropicFiltering" },
      .ePref = PREF_ANISOTROPICFILTERING, .fDefault = 16, .aChoices = aAnisotropic, .bRestart = true },
    { .eKind = Kind::Choices, .szLabel = "XBOX 360 GAMMA", .ini = { "Graphics", "Xbox360Gamma" },
      .ePref = PREF_XBOX360GAMMA, .fDefault = 0, .aChoices = aOnOff },
    { .eKind = Kind::Choices, .szLabel = "AMBIENT OCCLUSION", .ini = { "Graphics", "SSAO" },
      .ePref = PREF_SSAO, .fDefault = 0, .aChoices = aAmbientOcclusion },
    { .eKind = Kind::Choices, .szLabel = "SHADOWS", .ini = { "Graphics", "Shadows" },
      .ePref = PREF_SHADOWS, .fDefault = 0, .aChoices = aOnOff },
    { .eKind = Kind::Choices, .szLabel = "DRAW DISTANCE", .ini = { "Graphics", "DrawDistance" },
      .ePref = PREF_DRAWDISTANCE, .fDefault = 1, .aChoices = aDrawDistances },
    { .eKind = Kind::Choices, .szLabel = "PICKUP GLOW", .ini = { "Graphics", "PickupGlow" },
      .ePref = PREF_PICKUPGLOW, .fDefault = 1, .aChoices = aOnOff, .bRestart = true },
    { .eKind = Kind::Choices, .szLabel = "OBJECTIVE GLOW", .ini = { "Graphics", "ObjectiveGlow" },
      .ePref = PREF_OBJECTIVEGLOW, .fDefault = 1, .aChoices = aOnOff, .bRestart = true },

    { .eKind = Kind::Heading, .szLabel = "FIELD OF VIEW" },
    { .eKind = Kind::Range, .szLabel = "FIELD OF VIEW", .ini = { "FieldOfView", "FieldOfView" },
      .ePref = PREF_FIELDOFVIEW, .fDefault = 91.31f, .range = FovRange },
    { .eKind = Kind::Range, .szLabel = "VIEWMODEL FIELD OF VIEW", .ini = { "FieldOfView", "ViewmodelFieldOfView" },
      .ePref = PREF_VIEWMODELFIELDOFVIEW, .fDefault = 80, .range = FovRange },

    { .eKind = Kind::Heading, .szLabel = "GENERAL" },
    { .eKind = Kind::Choices, .szLabel = "SKIP INTROS", .ini = { "General", "SkipIntro" },
      .ePref = PREF_SKIPINTRO, .fDefault = 1, .aChoices = aOnOff },
    { .eKind = Kind::Choices, .szLabel = "PAUSE ON FOCUS LOSS", .ini = { "General", "PauseOnFocusLoss" },
      .ePref = PREF_PAUSEONFOCUSLOSS, .fDefault = 1, .aChoices = aOnOff },
    { .eKind = Kind::Choices, .szLabel = "ACHIEVEMENT NOTIFICATION", .ini = { "General", "AchievementNotification" },
      .ePref = PREF_ACHIEVEMENTNOTIFICATION, .fDefault = 1, .aChoices = aOnOff },
};

static std::span<const Row> SettingsRows()
{
    const std::span<const Row> aRows = aSettingsRows;
    return HasAchievements() ? aRows : aRows.first(aRows.size() - 1);
}

static const Row aControllerRows[] =
{
    { .eKind = Kind::Heading, .szLabel = "GENERAL" },
    { .eKind = Kind::Choices, .szLabel = "STICK LAYOUT", .ini = { "Controller", "StickLayout" },
      .ePref = PREF_STICKLAYOUT, .fDefault = 0, .aChoices = aStickLayouts },
    { .eKind = Kind::Choices, .szLabel = "BUTTON LAYOUT", .ini = { "Controller", "ButtonLayout" },
      .ePref = PREF_BUTTONLAYOUT, .fDefault = 0, .aChoices = aButtonLayouts },
    { .eKind = Kind::Range, .szLabel = "SENSITIVITY", .ini = { "Controller", "LookSensitivity" },
      .ePref = PREF_LOOKSENSITIVITY, .fDefault = 5, .range = SensitivityRange },
    { .eKind = Kind::Choices, .szLabel = "INVERT X AXIS", .ini = { "Controller", "InvertXAxis" },
      .ePref = PREF_INVERTXAXIS, .fDefault = 0, .aChoices = aOnOff },
    { .eKind = Kind::Choices, .szLabel = "INVERT Y AXIS", .ini = { "Controller", "InvertYAxis" },
      .ePref = PREF_INVERTYAXIS, .fDefault = 0, .aChoices = aOnOff },
    { .eKind = Kind::Range, .szLabel = "VIBRATION STRENGTH", .ini = { "Controller", "Vibration" },
      .ePref = PREF_VIBRATION, .fDefault = 100, .range = VibrationRange },
    { .eKind = Kind::Choices, .szLabel = "AIM ASSIST", .ini = { "Controller", "AimAssist" },
      .ePref = PREF_AIMASSIST, .fDefault = 1, .aChoices = aOnOff },
};

struct Page
{
    const char* szTitle;
    std::span<const Row> aRows;
    void (*pDraw)() = nullptr;
};

static bool bOpen = false;
static bool bToggleWasDown = false;
static bool bReleasePending = false;
static bool bCentreMouse = false;
static bool bRestartPending = false;
static int32_t nPage = 0;
static HGLRC hContext = nullptr;
static LARGE_INTEGER LastFrame{};

// The game window's client area, which the render resolution is a percentage of.
static int32_t nWindowW = 0;
static int32_t nWindowH = 0;

static int32_t WrapIndex(int32_t nIndex, int32_t nStep, int32_t nCount)
{
    nIndex = (nIndex + nStep) % nCount;
    return nIndex < 0 ? nIndex + nCount : nIndex;
}

static int32_t NearestChoice(std::span<const Choice> aChoices, float fValue)
{
    size_t nBest = 0;
    for (size_t i = 1; i < aChoices.size(); i++)
    {
        if (std::fabs(aChoices[i].fValue - fValue) < std::fabs(aChoices[nBest].fValue - fValue))
            nBest = i;
    }
    return static_cast<int32_t>(nBest);
}

// Clamped into the range first, and wrapping round at either end.
static int32_t StepRange(const Range& range, int32_t nValue, int32_t nStep)
{
    const auto nCount = (range.nMax - range.nMin) / range.nStep + 1;
    const auto nIndex = (std::clamp(nValue, range.nMin, range.nMax) - range.nMin) / range.nStep;
    return range.nMin + range.nStep * WrapIndex(nIndex, nStep, nCount);
}

static int32_t ScalePixels(int32_t n, int32_t nPercent)
{
    return static_cast<int32_t>(std::lround(n * nPercent / 100.0f));
}

static int32_t ScalePercent()
{
    const auto nX = PavlovFixSettings.GetInt(PREF_INTERNALRESOLUTIONX);
    if (nX <= 0 || nWindowW <= 0)
        return 100;

    return static_cast<int32_t>(std::lround(nX * 100.0f / nWindowW));
}

static float RowValue(const Row& row)
{
    if (row.eKind == Kind::Scale)
        return static_cast<float>(ScalePercent());

    return PavlovFixSettings.GetNumber(row.ePref);
}

static std::string RangeText(const Row& row, float fValue)
{
    auto text = row.range.nDivisor > 1 ? std::format("{:.1f}", fValue) : std::format("{}", fValue);
    text += row.range.szSuffix;
    if (row.range.bShowDefault && fValue == row.fDefault)
        text += " (DEFAULT)";

    return text;
}

static std::string RowText(const Row& row)
{
    const auto fValue = RowValue(row);
    const auto nPercent = static_cast<int32_t>(fValue);

    switch (row.eKind)
    {
    case Kind::Choices:
        return row.aChoices[NearestChoice(row.aChoices, fValue)].szText;
    case Kind::Range:
        return RangeText(row, fValue);
    case Kind::Scale:
        return std::format("{}% ({}X{})", nPercent, ScalePixels(nWindowW, nPercent), ScalePixels(nWindowH, nPercent));
    default:
        return {};
    }
}

static std::string IniName(const Row& row)
{
    return std::format("{}/{}", row.ini.szSection, row.ini.szKey);
}

static void SaveScale(int32_t nPercent)
{
    // 100% is the window itself.
    const auto szX = nPercent == 100 ? "0" : std::to_string(ScalePixels(nWindowW, nPercent));
    const auto szY = nPercent == 100 ? "0" : std::to_string(ScalePixels(nWindowH, nPercent));
    SaveIniValues({ { "Display/InternalResolutionX", szX }, { "Display/InternalResolutionY", szY } });
}

static float NextValue(const Row& row, float fValue, int32_t nStep)
{
    if (row.eKind == Kind::Choices)
    {
        const auto nCount = static_cast<int32_t>(row.aChoices.size());
        const auto nIndex = WrapIndex(NearestChoice(row.aChoices, fValue), nStep, nCount);
        return row.aChoices[nIndex].fValue;
    }

    const auto nUnits = static_cast<int32_t>(std::lround(fValue * row.range.nDivisor));
    return static_cast<float>(StepRange(row.range, nUnits, nStep)) / row.range.nDivisor;
}

static void StepRow(const Row& row, int32_t nStep)
{
    const auto fValue = RowValue(row);

    if (row.eKind == Kind::Scale)
        SaveScale(StepRange(row.range, static_cast<int32_t>(fValue), nStep));
    else
        SaveIniValues({ { IniName(row), std::format("{}", NextValue(row, fValue, nStep)) } });

    bRestartPending |= row.bRestart;
}

static void RestoreDefaults(const Page& page)
{
    std::map<std::string, std::string> changes;

    for (const auto& row : page.aRows)
    {
        if (row.eKind == Kind::Heading)
            continue;

        bRestartPending |= row.bRestart && RowValue(row) != row.fDefault;

        if (row.eKind == Kind::Scale)
        {
            changes["Display/InternalResolutionX"] = "0";
            changes["Display/InternalResolutionY"] = "0";
        }
        else
        {
            changes[IniName(row)] = std::format("{}", row.fDefault);
        }
    }

    SaveIniValues(changes);
}

static void ApplyRestart()
{
    using fnCbufExecuteText = void(__cdecl*)(int32_t, const char*);
    reinterpret_cast<fnCbufExecuteText>(g.nCbufExecuteText)(nExecAppend, "vid_restart\n");
    bRestartPending = false;
}

static bool IsKeyHeld(int nKey)
{
    return (GetAsyncKeyState(nKey) & 0x8000) != 0;
}

static bool IsClosingInputHeld()
{
    const auto bKeys = IsKeyHeld(VK_ESCAPE) || IsKeyHeld(nToggleKey) || IsKeyHeld(VK_RETURN) || IsKeyHeld(VK_SPACE);
    return bKeys || IsKeyHeld(VK_LBUTTON) || LatestPad().nButtons != 0;
}

static void UpdateToggle()
{
    const auto bDown = IsForeground() && IsKeyHeld(nToggleKey);
    if (bDown && !bToggleWasDown)
    {
        bOpen = !bOpen;
        bCentreMouse = bOpen;
        // Notches from before the open belong to the game.
        TakeMouseWheel();
    }

    bToggleWasDown = bDown;
}

// Kept blocked after closing until the keys and buttons that closed it are up.
static void UpdateInputBlock()
{
    if (bOpen)
        bReleasePending = true;
    else if (bReleasePending && !IsClosingInputHeld())
        bReleasePending = false;

    GameInputBlocked() = bOpen || bReleasePending;
}

static float FrameSeconds()
{
    LARGE_INTEGER now{};
    LARGE_INTEGER frequency{};
    QueryPerformanceCounter(&now);
    QueryPerformanceFrequency(&frequency);

    auto fSeconds = LastFrame.QuadPart != 0
        ? static_cast<float>(now.QuadPart - LastFrame.QuadPart) / static_cast<float>(frequency.QuadPart)
        : 1.0f / 60.0f;

    LastFrame = now;
    return std::clamp(fSeconds, 0.0001f, 0.25f);
}

static void FeedKeyboard(ImGuiIO& io, bool bForeground)
{
    for (const auto& [nVirtualKey, key] : PanelKeys)
        io.AddKeyEvent(key, bForeground && IsKeyHeld(nVirtualKey));
}

static void FeedPad(ImGuiIO& io)
{
    const auto pad = LatestPad();
    for (const auto& [nButton, key] : PadButtons)
        io.AddKeyEvent(key, (pad.nButtons & (1 << nButton)) != 0);

    io.AddKeyAnalogEvent(ImGuiKey_GamepadLStickLeft, pad.fLeftX < 0.0f, (std::max)(-pad.fLeftX, 0.0f));
    io.AddKeyAnalogEvent(ImGuiKey_GamepadLStickRight, pad.fLeftX > 0.0f, (std::max)(pad.fLeftX, 0.0f));
    io.AddKeyAnalogEvent(ImGuiKey_GamepadLStickUp, pad.fLeftY > 0.0f, (std::max)(pad.fLeftY, 0.0f));
    io.AddKeyAnalogEvent(ImGuiKey_GamepadLStickDown, pad.fLeftY < 0.0f, (std::max)(-pad.fLeftY, 0.0f));
}

// The game stops centring the pointer while the panel is open, so the Windows cursor is free to read.
static void FeedMouse(ImGuiIO& io, HWND hWnd, bool bForeground)
{
    if (bCentreMouse)
    {
        POINT centre{ nWindowW / 2, nWindowH / 2 };
        ClientToScreen(hWnd, &centre);
        SetCursorPos(centre.x, centre.y);
        bCentreMouse = false;
    }

    POINT cursor{};
    GetCursorPos(&cursor);
    ScreenToClient(hWnd, &cursor);
    io.AddMousePosEvent(static_cast<float>(cursor.x), static_cast<float>(cursor.y));

    static constexpr int aButtons[] = { VK_LBUTTON, VK_RBUTTON, VK_MBUTTON };
    for (int i = 0; i < 3; i++)
        io.AddMouseButtonEvent(i, bForeground && IsKeyHeld(aButtons[i]));

    if (const auto nWheel = TakeMouseWheel())
        io.AddMouseWheelEvent(0.0f, nWheel / 120.0f);
}

static void Section(const char* szTitle)
{
    const auto fEm = ImGui::GetFontSize();
    ImGui::Dummy(ImVec2(0, fEm * 0.5f));
    ImGui::PushStyleColor(ImGuiCol_Text, Heading);
    ImGui::TextUnformatted(szTitle);
    ImGui::PopStyleColor();
    ImGui::Separator();
    ImGui::Dummy(ImVec2(0, fEm * 0.2f));
}

// The value column's width.
static constexpr float fValueEms = 12.0f;

// A row's place and size: the label left, the value block (an arrow each side of the value) right.
struct RowBox
{
    float fRowW;
    float fRowH;
    float fValueW;
    float fBlockW;
    float fRowX;
    float fRowY;
};

static RowBox MeasureRow()
{
    const auto& style = ImGui::GetStyle();
    RowBox box{};
    box.fRowW = ImGui::GetContentRegionAvail().x;
    box.fRowH = ImGui::GetFrameHeight();
    box.fValueW = ImGui::GetFontSize() * fValueEms;
    box.fBlockW = box.fRowH * 2 + box.fValueW + style.ItemSpacing.x * 2;
    box.fRowX = ImGui::GetCursorPosX();
    box.fRowY = ImGui::GetCursorPosY();
    return box;
}

// For the row just submitted, which is gold while focused or under the mouse.
static const ImVec4& RowTextColor()
{
    return ImGui::IsItemFocused() || ImGui::IsItemHovered() ? LitText : Text;
}

static int32_t ArrowsWhenFocused()
{
    if (!ImGui::IsItemFocused())
        return 0;

    ImGui::GetWindowDrawList()->AddRectFilled(ImGui::GetItemRectMin(), ImGui::GetItemRectMax(),
                                              ImGui::GetColorU32(ImGuiCol_Header));

    if (ImGui::IsKeyPressed(ImGuiKey_LeftArrow) || ImGui::IsKeyPressed(ImGuiKey_GamepadDpadLeft))
        return -1;
    if (ImGui::IsKeyPressed(ImGuiKey_RightArrow) || ImGui::IsKeyPressed(ImGuiKey_GamepadDpadRight))
        return 1;
    return 0;
}

// Label left, arrows and value right; the row is the only nav stop. Returns the step asked for.
static int32_t OptionRow(const char* szLabel, const char* szValue)
{
    const auto& style = ImGui::GetStyle();
    const auto box = MeasureRow();
    ImGui::PushID(szLabel);

    ImGui::Selectable("##row", false, ImGuiSelectableFlags_AllowOverlap, ImVec2(box.fRowW, box.fRowH));
    const auto& textColor = RowTextColor();
    auto nStep = ArrowsWhenFocused();

    ImGui::SetCursorPos(ImVec2(box.fRowX + style.ItemInnerSpacing.x, box.fRowY));
    ImGui::AlignTextToFramePadding();
    ImGui::TextColored(textColor, "%s", szLabel);

    // Held arrows keep stepping.
    ImGui::PushItemFlag(ImGuiItemFlags_NoNav | ImGuiItemFlags_ButtonRepeat, true);
    const auto fBlockX = box.fRowX + box.fRowW - box.fBlockW;
    ImGui::SetCursorPos(ImVec2(fBlockX, box.fRowY));
    if (ImGui::ArrowButton("##dec", ImGuiDir_Left))
        nStep = -1;

    const auto fValueX = fBlockX + box.fRowH + style.ItemSpacing.x;
    const auto fPad = (box.fValueW - ImGui::CalcTextSize(szValue).x) * 0.5f;
    ImGui::SetCursorPos(ImVec2(fValueX + (std::max)(fPad, 0.0f), box.fRowY));
    ImGui::AlignTextToFramePadding();
    ImGui::TextColored(textColor, "%s", szValue);

    ImGui::SetCursorPos(ImVec2(fValueX + box.fValueW + style.ItemSpacing.x, box.fRowY));
    if (ImGui::ArrowButton("##inc", ImGuiDir_Right))
        nStep = 1;
    ImGui::PopItemFlag();

    ImGui::PopID();
    ImGui::SetCursorPos(ImVec2(box.fRowX, box.fRowY));
    ImGui::Dummy(ImVec2(box.fRowW, box.fRowH));
    return nStep;
}

static void DrawRows(const Page& page)
{
    for (const auto& row : page.aRows)
    {
        if (row.eKind == Kind::Heading)
        {
            Section(row.szLabel);
            continue;
        }

        if (const auto nStep = OptionRow(row.szLabel, RowText(row).c_str()))
            StepRow(row, nStep);
    }
}

// A row that runs something on Enter, A or a click.
static bool ActionRow(const char* szLabel)
{
    const auto& style = ImGui::GetStyle();
    const auto box = MeasureRow();
    ImGui::PushID(szLabel);

    const auto bPressed = ImGui::Selectable("##row", false, 0, ImVec2(box.fRowW, box.fRowH));
    const auto& textColor = RowTextColor();
    // Only for the focus highlight.
    ArrowsWhenFocused();

    ImGui::SetCursorPos(ImVec2(box.fRowX + style.ItemInnerSpacing.x, box.fRowY));
    ImGui::AlignTextToFramePadding();
    ImGui::TextColored(textColor, "%s", szLabel);

    ImGui::PopID();
    ImGui::SetCursorPos(ImVec2(box.fRowX, box.fRowY));
    ImGui::Dummy(ImVec2(box.fRowW, box.fRowH));
    return bPressed;
}

static void ToggleRow(const char* szLabel, std::atomic<bool>& bValue)
{
    if (OptionRow(szLabel, aOnOff[bValue ? 1 : 0].szText))
        bValue = !bValue;
}

static std::vector<std::string> aLevels;
static bool bLevelsListed = false;

// Session only, nothing here goes to the ini. Player first, the level list can be long.
static void DrawDebug()
{
    if (!bLevelsListed)
    {
        aLevels = ListLevels();
        bLevelsListed = true;
    }

    Section("PLAYER");
    ToggleRow("INVINCIBILITY", Invincibility());
    ToggleRow("INFINITE AMMO", InfiniteAmmo());

    Section("HUD");
    ToggleRow("WIDESCREEN HUD", WidescreenHud());

    Section("LEVELS");
    for (const auto& level : aLevels)
    {
        if (ActionRow(level.c_str()))
        {
            LoadLevel(level);
            bOpen = false;
        }
    }
}

static const Page aPages[] =
{
    { "SETTINGS", SettingsRows() },
    { "CONTROLLER", aControllerRows },
    { "DEBUG", {}, DrawDebug },
};

// Debug is last and single player only.
static int32_t PageCount()
{
    const auto nCount = static_cast<int32_t>(std::size(aPages));
    return IsMultiplayer() ? nCount - 1 : nCount;
}

static void DrawTitle()
{
    static constexpr auto szTitle = "PAVLOV FIX";
    const auto fPad = (ImGui::GetContentRegionAvail().x - ImGui::CalcTextSize(szTitle).x) * 0.5f;
    ImGui::SetCursorPosX(ImGui::GetCursorPosX() + (std::max)(fPad, 0.0f));
    ImGui::TextUnformatted(szTitle);
}

// One tab a page, sharing the line; LB and RB step through them.
static void DrawTabs()
{
    const auto nCount = PageCount();
    const auto nStep = ImGui::IsKeyPressed(ImGuiKey_GamepadR1, false) - ImGui::IsKeyPressed(ImGuiKey_GamepadL1, false);
    // A tab picked here only shows as selected from the next frame.
    const auto bSet = nStep != 0;
    if (bSet)
        nPage = WrapIndex(nPage, nStep, nCount);

    ImGui::PushStyleColor(ImGuiCol_Tab, Tab);
    ImGui::PushStyleColor(ImGuiCol_TabHovered, TabHovered);
    ImGui::PushStyleColor(ImGuiCol_TabSelected, Highlight);
    ImGui::PushStyleColor(ImGuiCol_TabSelectedOverline, Heading);
    ImGui::PushStyleVar(ImGuiStyleVar_TabRounding, 0.0f);

    if (ImGui::BeginTabBar("##pages"))
    {
        const auto fGaps = ImGui::GetStyle().ItemInnerSpacing.x * (nCount - 1);
        const auto fTabW = (ImGui::GetContentRegionAvail().x - fGaps) / nCount;

        for (int32_t i = 0; i < nCount; i++)
        {
            ImGui::SetNextItemWidth(fTabW);
            const auto nFlags = bSet && i == nPage ? ImGuiTabItemFlags_SetSelected : 0;
            ImGui::PushStyleColor(ImGuiCol_Text, i == nPage ? LitText : Text);
            if (ImGui::BeginTabItem(aPages[i].szTitle, nullptr, nFlags))
            {
                if (!bSet)
                    nPage = i;
                ImGui::EndTabItem();
            }
            ImGui::PopStyleColor();
        }

        ImGui::EndTabBar();
    }

    ImGui::PopStyleVar();
    ImGui::PopStyleColor(4);
}

// A hint line, then Back, Defaults and Apply on the right.
static void DrawFooter(float fEm)
{
    ImGui::Separator();
    ImGui::PushStyleColor(ImGuiCol_Text, Dim);
    ImGui::TextUnformatted(bRestartPending ? "Apply restarts the renderer to use the changed settings" : "");
    ImGui::PopStyleColor();

    const auto fButtonW = fEm * 8;
    const auto fPad = ImGui::GetContentRegionAvail().x - fButtonW * 3 - ImGui::GetStyle().ItemSpacing.x * 2;
    ImGui::SetCursorPosX(ImGui::GetCursorPosX() + (std::max)(fPad, 0.0f));

    if (ImGui::Button("Back", ImVec2(fButtonW, 0)))
        bOpen = false;

    ImGui::SameLine();
    ImGui::BeginDisabled(aPages[nPage].aRows.empty());
    if (ImGui::Button("Defaults", ImVec2(fButtonW, 0)))
        RestoreDefaults(aPages[nPage]);
    ImGui::EndDisabled();

    ImGui::SameLine();
    ImGui::BeginDisabled(!bRestartPending);
    if (ImGui::Button("Apply", ImVec2(fButtonW, 0)))
        ApplyRestart();
    ImGui::EndDisabled();
}

static void DrawPanel()
{
    const auto* pViewport = ImGui::GetMainViewport();
    const auto fEm = ImGui::GetFontSize();
    ImGui::SetNextWindowPos(pViewport->GetCenter(), ImGuiCond_Always, ImVec2(0.5f, 0.5f));
    ImGui::SetNextWindowSize(ImVec2(fEm * 50, fEm * 32), ImGuiCond_Always);

    for (const auto& [col, color] : PanelColors)
        ImGui::PushStyleColor(col, color);

    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 2.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 0.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 0.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(fEm * 1.6f, fEm * 1.2f));

    constexpr ImGuiWindowFlags nFlags = ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoCollapse
                                      | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoTitleBar;
    if (ImGui::Begin("##pavlovfix", nullptr, nFlags))
    {
        DrawTitle();
        DrawTabs();
        const auto fFooter = ImGui::GetTextLineHeightWithSpacing() + ImGui::GetFrameHeightWithSpacing() + fEm;
        ImGui::BeginChild("##rows", ImVec2(0, -fFooter), ImGuiChildFlags_NavFlattened);
        if (const auto pDraw = aPages[nPage].pDraw)
            pDraw();
        else
            DrawRows(aPages[nPage]);
        ImGui::EndChild();
        DrawFooter(fEm);
    }
    ImGui::End();

    ImGui::PopStyleVar(4);
    ImGui::PopStyleColor(static_cast<int>(std::size(PanelColors)));
}

// A vid_restart makes a new context, and the old font texture goes with the old one.
static bool EnsureBackend()
{
    const auto hCurrent = wglGetCurrentContext();
    if (!hCurrent)
        return false;

    if (hCurrent == hContext)
        return true;

    if (ImGui::GetCurrentContext() == nullptr)
    {
        ImGui::CreateContext();
        auto& io = ImGui::GetIO();
        io.IniFilename = nullptr;
        io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard | ImGuiConfigFlags_NavEnableGamepad;
        io.BackendFlags |= ImGuiBackendFlags_HasGamepad;
        // Held arrows step ten times a second, ImGui's twenty is too fast for settings.
        io.KeyRepeatRate = 0.1f;
        ImGui_ImplOpenGL2_Init();
        LogInfo("SettingsPanel: ready");
    }
    else
    {
        ImGui_ImplOpenGL2_CreateFontsTexture();
    }

    hContext = hCurrent;
    return true;
}

static void BuildFrame(HWND hWnd)
{
    auto& io = ImGui::GetIO();
    io.DisplaySize = ImVec2(static_cast<float>(nWindowW), static_cast<float>(nWindowH));
    io.DeltaTime = FrameSeconds();
    io.MouseDrawCursor = true;
    // Scale the font with the output height.
    io.FontGlobalScale = (std::max)(1.0f, nWindowH / 720.0f);

    const auto bForeground = IsForeground();
    FeedKeyboard(io, bForeground);
    FeedPad(io);
    FeedMouse(io, hWnd, bForeground);

    ImGui_ImplOpenGL2_NewFrame();
    ImGui::NewFrame();
    DrawPanel();

    if (ImGui::IsKeyPressed(ImGuiKey_Escape, false) || ImGui::IsKeyPressed(ImGuiKey_GamepadFaceRight, false))
        bOpen = false;

    ImGui::Render();
}

// The engine keeps its vertex array enabled across frames and leaves alpha testing on, so both are
// put back around the backend.
static void DrawToWindow()
{
    glPushClientAttrib(GL_CLIENT_VERTEX_ARRAY_BIT);
    glPushAttrib(GL_ENABLE_BIT);
    glDisable(GL_ALPHA_TEST);
    ImGui_ImplOpenGL2_RenderDrawData(ImGui::GetDrawData());
    glPopAttrib();
    glPopClientAttrib();
}

static void Present()
{
    UpdateToggle();
    UpdateInputBlock();
    if (!bOpen)
        return;

    const auto hWnd = WindowFromDC(wglGetCurrentDC());
    RECT rc{};
    if (!hWnd || !GetClientRect(hWnd, &rc) || rc.right <= 0 || rc.bottom <= 0 || !EnsureBackend())
        return;

    nWindowW = rc.right;
    nWindowH = rc.bottom;
    BuildFrame(hWnd);
    DrawToWindow();
}

class SettingsPanel
{
public:
    SettingsPanel()
    {
        PavlovFix::onPresentEvent() += Present;
    }
} SettingsPanel;
