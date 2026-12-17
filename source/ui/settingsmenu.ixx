module;

#include <common.hxx>
#include <format>
#include <cstring>

export module settingsmenu;

import common;
import settings;
import logging;
import achievementlist;
import achievements;

// Every menu file reaches the engine's precompiler through LoadScriptFile. Ours is served from
// memory, the stock ones are edited on the way through.
struct GameAddresses
{
    uintptr_t nLoadScriptFile;
    uintptr_t nLoadScriptMemory; // length in EAX
    uintptr_t nFreeScript;       // script in ESI
    uintptr_t nCbufExecuteText;
    uintptr_t nUiCvarSet;
    uintptr_t nUiCvarVariableValue;
    uintptr_t nUiMultiSetting;   // in Item_Multi_Setting, the text a list shows, once the item is in EAX
    size_t nItemCvar;
    size_t nItemTypeData;
};

static constexpr GameAddresses kBase
{
    0x0043BF40, 0x0043C0E0, 0x0043C1C0, 0x00420AC0, 0x17F20, 0x17F40, 0x10BB1, 0x118, 0x254
};
static constexpr GameAddresses kUO
{
    0x0043DF30, 0x0043E090, 0x0043E180, 0x00421FB0, 0x18600, 0x18620, 0x110DA, 0x11C, 0x258
};
static constexpr GameAddresses kBaseMP
{
    0x00446810, 0x004469A0, 0x00446A80, 0x0042A180, 0x19CA0, 0x19CC0, 0x12DE1, 0x118, 0x254
};
static constexpr GameAddresses kUOMP
{
    0x00448950, 0x00448AB0, 0x00448BA0, 0x0042BCF0, 0x1D2C0, 0x1D2E0, 0x1577A, 0x118, 0x254
};

static const auto& g = ForGame(kBase, kUO, kBaseMP, kUOMP);

// The stock menu files, and where the section sits in the options list: under System in single
// player, after Credits in multiplayer, where the rows close up to keep Back on screen.
struct MenuLayout
{
    const char* szMenus;
    const char* szOptions;
    const char* szMain;
    const char* szBackground;
    int32_t nSectionY;
    int32_t nRowStep;
    int32_t nBackY;
};

static constexpr MenuLayout kMenusSP
{
    "ui/menus.txt", "ui/options.menu", "ui/main.menu", "#include \"ui/menu_background.menu\"", 325, 15, 425
};

static constexpr MenuLayout kMenusMP
{
    "ui_mp/menus.txt", "ui_mp/options.menu", "ui_mp/main.menu", "#include \"ui_mp/menu_background.menu\"", 378, 13, 462
};

static const auto& menus = ForGame(kMenusSP, kMenusSP, kMenusMP, kMenusMP);

static constexpr uint8_t bLoadScriptFile[] = { 0x83, 0xEC, 0x48, 0xA1 };
static constexpr uint8_t bCbufExecuteText[] = { 0x8B, 0x44, 0x24, 0x04, 0x83, 0xE8, 0x00 };
static constexpr size_t nScriptBuffer = 0x104;

static constexpr auto szMenuFile = "ui/pavlovfix.menu";

// The engine takes no more in a cvarFloatList. A longer list gets this many of its choices at a time,
// see SlideList.
static constexpr size_t nMaxChoices = 31;

struct MultiDef
{
    const char* aLabels[32];
    const char* aStrings[32];
    float aValues[32];
    int32_t nCount;
};

enum class Kind { YesNo, List, Scale };

using Choices = std::vector<std::pair<std::string, float>>;

struct Row
{
    const char* szLabel;
    const char* szSection;
    const char* szKey;
    Pref ePref;
    Kind eKind;
    Choices aChoices{};
    bool bRestart = false;
    float fLoaded = 0.0f;
};

struct Page
{
    const char* szMenu;
    const char* szTitle;
    std::vector<Row> aRows;
};

// Whole steps, each worth 1 / nDivisor, so 0.1 steps do not drift.
static Choices Steps(int32_t nFirst, int32_t nLast, int32_t nStep, const char* szSuffix = "", int32_t nDivisor = 1)
{
    Choices a;
    for (auto i = nFirst; i <= nLast; i += nStep)
    {
        const auto fValue = static_cast<float>(i) / nDivisor;
        a.emplace_back(std::format("{}{}", fValue, szSuffix), fValue);
    }
    return a;
}

static std::vector<Page> aPages =
{
    { "pavlovfix_display", "Display", {
        { "Render Resolution:", "Display", "InternalResolutionX", PREF_INTERNALRESOLUTIONX, Kind::Scale, {}, true },
        { "Scaling Filter:", "Display", "ScalingFilter", PREF_SCALINGFILTER, Kind::List, { { "Point", 0 }, { "Bilinear", 1 } }, true },
        { "Max Frame Rate:", "Display", "MaxFrameRate", PREF_MAXFRAMERATE, Kind::List,
            { { "Unlocked", 0 }, { "Screen Refresh", 1 }, { "30Hz", 30 }, { "60Hz", 60 }, { "75Hz", 75 }, { "90Hz", 90 },
              { "100Hz", 100 }, { "120Hz", 120 }, { "144Hz", 144 }, { "165Hz", 165 }, { "240Hz", 240 }, { "360Hz", 360 } } },
        { "FPS Counter:", "Display", "FPSCounter", PREF_FPSCOUNTER, Kind::YesNo },
        { "HUD Scale:", "Display", "HudScale", PREF_HUDSCALE, Kind::List, { { "PC", 0 }, { "Console", 1 } } },
        { "Hit Indicator:", "Display", "HitIndicator", PREF_HITINDICATOR, Kind::YesNo },
    } },
    { "pavlovfix_graphics", "Graphics", {
        { "Anti Aliasing:", "Graphics", "MSAA", PREF_MSAA, Kind::List, { { "Off", 0 }, { "2x MSAA", 2 }, { "4x MSAA", 4 }, { "8x MSAA", 8 } }, true },
        { "SMAA:", "Graphics", "SMAA", PREF_SMAA, Kind::YesNo },
        { "Anisotropic Filtering:", "Graphics", "AnisotropicFiltering", PREF_ANISOTROPICFILTERING, Kind::List,
            { { "Game default", 0 }, { "2x", 2 }, { "4x", 4 }, { "8x", 8 }, { "16x", 16 } }, true },
        { "Xbox 360 Gamma:", "Graphics", "Xbox360Gamma", PREF_XBOX360GAMMA, Kind::YesNo },
        { "Ambient Occlusion:", "Graphics", "SSAO", PREF_SSAO, Kind::YesNo },
        { "Shadows:", "Graphics", "Shadows", PREF_SHADOWS, Kind::YesNo },
        { "Draw Distance:", "Graphics", "DrawDistance", PREF_DRAWDISTANCE, Kind::List, { { "Default", 1 }, { "2x", 2 }, { "4x", 4 }, { "6x", 6 }, { "8x", 8 } } },
        { "Pickup Glow:", "Graphics", "PickupGlow", PREF_PICKUPGLOW, Kind::YesNo, {}, true },
        { "Objective Glow:", "Graphics", "ObjectiveGlow", PREF_OBJECTIVEGLOW, Kind::YesNo, {}, true },
    } },
    { "pavlovfix_fov", "Field of View", {
        { "Field of View:", "FieldOfView", "FieldOfView", PREF_FIELDOFVIEW, Kind::List, Steps(45, 140, 1) },
        { "Viewmodel FOV:", "FieldOfView", "ViewmodelFieldOfView", PREF_VIEWMODELFIELDOFVIEW, Kind::List, Steps(45, 140, 1) },
    } },
    { "pavlovfix_controller", "Controller", {
        { "Stick Layout:", "Controller", "StickLayout", PREF_STICKLAYOUT, Kind::List, { { "Default", 0 }, { "Southpaw", 1 } } },
        { "Button Layout:", "Controller", "ButtonLayout", PREF_BUTTONLAYOUT, Kind::List, { { "Default", 0 }, { "Swapped", 1 } } },
        { "Look Sensitivity:", "Controller", "LookSensitivity", PREF_LOOKSENSITIVITY, Kind::List, Steps(1, 200, 1, "", 10) },
        { "Invert X Axis:", "Controller", "InvertXAxis", PREF_INVERTXAXIS, Kind::YesNo },
        { "Invert Y Axis:", "Controller", "InvertYAxis", PREF_INVERTYAXIS, Kind::YesNo },
        { "Vibration Strength:", "Controller", "Vibration", PREF_VIBRATION, Kind::List, Steps(0, 200, 10, "%") },
        { "Aim Assist:", "Controller", "AimAssist", PREF_AIMASSIST, Kind::YesNo },
    } },
    { "pavlovfix_general", "General", {
        { "Skip Intro:", "General", "SkipIntro", PREF_SKIPINTRO, Kind::YesNo },
        { "Pause On Focus Loss:", "General", "PauseOnFocusLoss", PREF_PAUSEONFOCUSLOSS, Kind::YesNo },
    } },
};

static constexpr auto szCloseStock = "close options_look; close options_move; close options_shoot; close options_misc; "
    "close options_graphics; close options_sound; close options_performance; close options_view; close options_defaults; "
    "close options_driverinfo; close options_credits; close options_multi; close options_graphics_defaults; close options_control_defaults; ";

static constexpr auto szAchievementsMenu = "pavlovfix_achievements";

static std::string Number(float f) { return std::format("{}", f); }
static std::string Cvar(const Row& r) { return std::string("pf_") + r.szKey; }

static std::string CloseOurs()
{
    std::string s;
    for (const auto& p : aPages)
        s += std::format("close {}; ", p.szMenu);
    if (HasAchievements())
        s += std::format("close {}; ", szAchievementsMenu);
    return s;
}

// Internal resolution is shown as a percentage of the window, which only exists once the renderer is up.
static int32_t nWindowW = 0, nWindowH = 0;

static int32_t ScalePixels(int32_t n, float fPercent)
{
    return static_cast<int32_t>(std::lround(n * fPercent / 100.0f));
}

static std::string ScaleLabel(float fPercent)
{
    if (nWindowW <= 0)
        return Number(fPercent) + "%";
    return std::format("{}% ({}x{})", fPercent, ScalePixels(nWindowW, fPercent), ScalePixels(nWindowH, fPercent));
}

static Choices ScaleChoices()
{
    Choices a;
    for (auto f = 20.0f; f <= 200.0f; f += 5.0f)
    {
        const auto nX = ScalePixels(nWindowW, f), nY = ScalePixels(nWindowH, f);
        if (nWindowW <= 0 || (nX >= 320 && nY >= 240 && nX <= 8192 && nY <= 8192))
            a.emplace_back(ScaleLabel(f), f);
    }
    return a;
}

static float Current(const Row& r)
{
    if (r.eKind != Kind::Scale)
        return PavlovFixSettings.GetNumber(r.ePref);

    const auto nX = PavlovFixSettings.GetInt(PREF_INTERNALRESOLUTIONX);
    if (nX <= 0 || nWindowW <= 0)
        return 100.0f;

    return std::round(nX * 100.0f / nWindowW);
}

// An ini value off the list still gets a slot, or the arrows would show a blank.
static void EnsureChoice(Row& r, float f)
{
    const auto AtOrPast = [f](const auto& c) { return c.second >= f - 0.001f; };
    const auto it = std::find_if(r.aChoices.begin(), r.aChoices.end(), AtOrPast);
    if (it == r.aChoices.end() || std::fabs(it->second - f) > 0.001f)
        r.aChoices.insert(it, { r.eKind == Kind::Scale ? ScaleLabel(f) : Number(f), f });
}

static constexpr auto szRowStyle =
    "textalign ITEM_ALIGN_RIGHT textalignx OPTIONS_CONTROL_XALIGN textaligny OPTIONS_CONTROL_YALIGN "
    "textscale OPTIONS_CONTROL_TXTSCALE style WINDOW_STYLE_FILLED backcolor OPTIONS_CONTROL_BACKCOLOR "
    "forecolor OPTIONS_CONTROL_FORECOLOR visible 1 mouseEnter { play \"mouse_over\"; }\n";

static std::string RowItem(const Row& r, int32_t nY)
{
    auto s = std::format("itemDef {{ name pf_row type {} text \"{}\" cvar \"{}\" ",
        r.eKind == Kind::YesNo ? "ITEM_TYPE_YESNO" : "ITEM_TYPE_MULTI", r.szLabel, Cvar(r));

    if (r.eKind != Kind::YesNo)
    {
        s += "cvarFloatList {";
        for (size_t i = 0; i < (std::min)(r.aChoices.size(), nMaxChoices); ++i)
            s += std::format(" \"{}\" {}", r.aChoices[i].first, Number(r.aChoices[i].second));
        s += " } ";
    }

    s += std::format("rect 5 {} OPTIONS_CONTROL_SIZE ", nY);
    s += szRowStyle;
    s += r.bRestart ? "action { play \"mouse_click\"; show pf_apply; } }\n" : "action { play \"mouse_click\"; } }\n";
    return s;
}

// Laid out like the stock options pages.
static std::string MenuStart(const char* szMenu, const char* szTitle, const char* szOnOpen, const char* szOnClose)
{
    return std::format(R"(menuDef {{ name {} fullScreen 0 rect OPTIONS_WINDOW_POS OPTIONS_WINDOW_SIZE focusColor UI_FOCUS_COLOR soundloop ""
onOpen {{ {} }}
onClose {{ {} }}
onESC {{ open main; close options_menu; }}
itemDef {{ name pf_window rect 0 0 OPTIONS_WINDOW_SIZE style WINDOW_STYLE_FILLED border 1 bordercolor .5 .5 .5 .5 forecolor 1 1 1 1 backcolor OPTIONS_WINDOW_BACKCOLOR visible 1 decoration }}
itemDef {{ name pf_header rect 80 2 190 32 style WINDOW_STYLE_FILLED border 0 backcolor OPTIONS_CONTROL_BACKCOLOR visible 1 decoration }}
itemDef {{ name pf_title text "Options - Pavlov Fix" type ITEM_TYPE_BUTTON textscale .23 style 0 rect 112.5 5 120 10 textalign 1 textalignx 60 textaligny 10 forecolor .75 .75 .75 1 visible 1 decoration }}
itemDef {{ name pf_page text "{}" type ITEM_TYPE_BUTTON textscale .23 style 0 rect 112.5 20 120 10 textalign 1 textalignx 60 textaligny 10 forecolor 1 1 1 .9 visible 1 decoration }}
)", szMenu, szOnOpen, szOnClose, szTitle);
}

// Hidden until its group is shown.
static std::string ButtonItem(const char* szName, const char* szGroup, const char* szText, float fX, int32_t nWidth, const char* szAction)
{
    return std::format(R"(itemDef {{ name {0} group {1} text "{2}" type ITEM_TYPE_BUTTON textscale .25 style UI_BUTTON_STYLE textstyle UI_BUTTON_TEXT_STYLE rect {3} 295 {4} 20 textalign 1 textalignx {5} textaligny 14 forecolor UI_BUTTON_TEXT_COLOR backcolor UI_BUTTON_BACK_COLOR visible 0 border UI_BUTTON_BORDER bordercolor UI_BUTTON_BORDER_COLOR
action {{ play "mouse_click"; {6} }}
mouseEnter {{ setitemcolor {0} backcolor UI_BUTTON_BACK_COLOR_HOVER play "mouse_over" }}
mouseExit {{ setitemcolor {0} backcolor UI_BUTTON_BACK_COLOR }} }}
)", szName, szGroup, szText, fX, nWidth, nWidth / 2, szAction);
}

static std::string PageMenu(const Page& p)
{
    auto s = MenuStart(p.szMenu, p.szTitle, "hide pf_apply; exec \"pavlovfix_load\"", "exec \"pavlovfix_save\"");

    for (size_t i = 0; i < p.aRows.size(); ++i)
        s += RowItem(p.aRows[i], 40 + static_cast<int32_t>(i) * 15);

    return s + ButtonItem("pf_apply", "pf_apply", "@MENU_APPLY", 112.5f, 100, "exec \"pavlovfix_save\"; exec \"vid_restart\"") + "}\n";
}

static std::string TextItem(const std::string& szContent, int32_t nX, int32_t nY)
{
    return std::format("itemDef {{ name pf_text type ITEM_TYPE_TEXT {} rect 5 {} 335 13 textalign ITEM_ALIGN_LEFT textalignx {} "
        "textaligny OPTIONS_CONTROL_YALIGN textscale OPTIONS_CONTROL_TXTSCALE forecolor OPTIONS_CONTROL_FORECOLOR visible 1 decoration }}\n",
        szContent, nY, nX);
}

// The states, the count and the description under the list are cvars.
static std::string AchievementsMenu()
{
    static constexpr int32_t nValueX = 173;
    const auto& text = AchievementPageText();
    auto s = MenuStart(szAchievementsMenu, text.szTitle,
        "hide pf_confirm; show pf_reset; exec \"pavlovfix_achievements\"", "");
    s += TextItem("cvar \"pf_achievements\"", nValueX, 40);

    int32_t nY = 55;
    const auto aAchievements = Achievements();
    for (size_t i = 0; i < aAchievements.size(); ++i)
    {
        const auto& [szName, szDescription] = TextOf(aAchievements[i]);
        const auto szDescribe = std::format("setcvar pf_achievement_text \"{}\";", szDescription);
        // The mouse runs mouseEnter, the arrow keys onFocus.
        s += std::format("itemDef {{ name pf_row type ITEM_TYPE_BUTTON text \"{}\" rect 5 {} OPTIONS_CONTROL_SIZE {}"
            "mouseEnter {{ play \"mouse_over\"; {} }} onFocus {{ {} }} }}\n", szName, nY, szRowStyle, szDescribe, szDescribe);
        s += TextItem(std::format("cvar \"pf_achievement_{}\"", i), nValueX, nY);
        nY += 15;
    }

    s += TextItem("autowrapped cvar \"pf_achievement_text\"", 8, nY + 4);
    s += ButtonItem("pf_reset", "pf_reset", text.szReset, 92.5f, 140, "hide pf_reset; show pf_confirm; setfocus pf_no;");
    s += std::format("itemDef {{ name pf_ask group pf_confirm type ITEM_TYPE_BUTTON text \"{}\" textscale .23 style 0 rect 112.5 275 120 10 "
        "textalign 1 textalignx 60 textaligny 10 forecolor 1 1 1 .9 visible 0 decoration }}\n", text.szAskReset);
    s += ButtonItem("pf_yes", "pf_confirm", "@MENU_YES", 52.5f, 100, "hide pf_confirm; show pf_reset; exec \"pavlovfix_reset\"; setfocus pf_reset;");
    s += ButtonItem("pf_no", "pf_confirm", "@MENU_NO", 172.5f, 100, "hide pf_confirm; show pf_reset; setfocus pf_reset;");
    return s + "}\n";
}

static std::string BuildMenu()
{
    RECT rc{};
    if (GetClientRect(WindowFromDC(wglGetCurrentDC()), &rc))
    {
        nWindowW = rc.right;
        nWindowH = rc.bottom;
    }

    std::string s = "#include \"ui/menudef.h\"\n{\n";
    for (auto& p : aPages)
    {
        for (auto& r : p.aRows)
        {
            if (r.eKind == Kind::Scale)
                r.aChoices = ScaleChoices();
            if (r.eKind != Kind::YesNo)
                EnsureChoice(r, Current(r));
        }
        s += PageMenu(p);
    }
    if (HasAchievements())
        s += AchievementsMenu();
    return s + "}\n";
}

static std::string LinkItem(const char* szTitle, const char* szMenu, int32_t nY)
{
    return std::format("itemDef {{ name resume text \"{}\" type ITEM_TYPE_BUTTON style WINDOW_STYLE_EMPTY textstyle 3 rect 400 {} 130 13 "
        "textalign 0 textscale .3 textalignx 0 textaligny 12 forecolor .9 .9 .9 1 visible 1 textfont UI_FONT_NORMAL "
        "mouseEnter {{ play \"mouse_over\"; }} action {{ play \"mouse_click\"; {}{}open {}; }} }}\n",
        szTitle, nY, szCloseStock, CloseOurs(), szMenu);
}

// The section and its links, styled like the stock System block above them.
static std::string SectionItems(int32_t nShift)
{
    std::string s = std::format("itemDef {{ name pf_section text \"Pavlov Fix Settings\" type ITEM_TYPE_BUTTON style WINDOW_STYLE_EMPTY textstyle 3 "
        "rect 385 {} 130 13 textalign 0 textscale .35 textalignx 0 textaligny 12 forecolor .9 .9 .9 1 visible 1 textfont UI_FONT_NORMAL decoration }}\n", menus.nSectionY + nShift);

    int32_t nY = menus.nSectionY + 15 + nShift;
    for (const auto& p : aPages)
    {
        s += LinkItem(p.szTitle, p.szMenu, nY);
        nY += menus.nRowStep;
    }
    if (HasAchievements())
        s += LinkItem(AchievementPageText().szTitle, szAchievementsMenu, nY);
    return s;
}

static bool ReplaceFirst(std::string& s, std::string_view from, std::string_view to, size_t nStart = 0)
{
    const auto n = s.find(from, nStart);
    if (n == std::string::npos)
        return false;
    s.replace(n, from.size(), to);
    return true;
}

static void PatchOptions(std::string& s)
{
    // Every stock tab closes the credits page, so our pages close alongside it.
    const std::string_view szCredits = "close options_credits;";
    const auto szCloses = "close options_credits; " + CloseOurs();
    for (auto n = s.find(szCredits); n != std::string::npos; n = s.find(szCredits, n + szCloses.size()))
        s.replace(n, szCredits.size(), szCloses);

    const auto nBack = s.find("\"@MENU_BACK\"");
    const auto nItem = nBack == std::string::npos ? std::string::npos : s.rfind("itemDef", nBack);
    if (nItem == std::string::npos)
        return LogWarn("SettingsMenu: options.menu has no Back button, section left out");

    // United Fronts adds its own block above Controls, pushing System down two rows.
    const int32_t nShift = s.find("@UF_MENU_UNITED_FRONTS") != std::string::npos ? 30 : 0;

    // Back makes room for the section, and in single player the developer only driver info too.
    const auto nBackShift = nShift + (HasAchievements() ? menus.nRowStep : 0);
    ReplaceFirst(s, "rect 385 380", std::format("rect 385 {}", menus.nBackY + nBackShift), nItem);
    if (!IsMultiplayer())
        ReplaceFirst(s, nShift ? "rect 400 355" : "rect 400 320", std::format("rect 400 {}", 440 + nBackShift));
    s.insert(nItem, SectionItems(nShift));
}

static bool PatchStock(const char* szName, std::string& s)
{
    if (!_stricmp(szName, menus.szMenus))
    {
        const auto n = s.rfind('}');
        if (n == std::string::npos)
            return false;
        s.insert(n, std::format("loadMenu {{ \"{}\" }}\n", szMenuFile));
        return true;
    }

    if (!_stricmp(szName, menus.szOptions))
        return PatchOptions(s), true;

    if (!_stricmp(szName, menus.szMain))
    {
        // Mirrors the version number in the opposite corner.
        const std::string_view szAnchor = menus.szBackground;
        const auto n = s.find(szAnchor);
        if (n == std::string::npos)
            return false;
        s.insert(n + szAnchor.size(), "\nitemDef { name pf_watermark rect 10 472 0 0 visible 1 decoration type 1 text \"Pavlov Fix "
            rsc_Version "\" textscale .23 textalign ITEM_ALIGN_LEFT textalignx 0 textaligny 0 }\n");
        return true;
    }

    return false;
}

static void* ScriptFromText(const std::string& text, const char* szName)
{
    const auto pLoad = g.nLoadScriptMemory;
    const auto pText = text.c_str();
    const auto nLength = text.size();
    void* pScript = nullptr;

    __asm
    {
        mov eax, nLength
        push szName
        push pText
        call pLoad
        add esp, 8
        mov pScript, eax
    }

    return pScript;
}

static void FreeScript(void* pScript)
{
    const auto pFree = g.nFreeScript;

    __asm
    {
        push esi
        mov esi, pScript
        call pFree
        pop esi
    }
}

static SafetyHookInline LoadScriptFileHook{};

static void* __cdecl LoadScriptFile_Hook(const char* szName)
{
    if (!_stricmp(szName, szMenuFile))
        return ScriptFromText(BuildMenu(), szName);

    const auto pScript = LoadScriptFileHook.ccall<uint8_t*>(szName);
    if (!pScript)
        return nullptr;

    // The engine has already stripped the comments out of this buffer.
    std::string text = *reinterpret_cast<const char**>(pScript + nScriptBuffer);
    if (!PatchStock(szName, text))
        return pScript;

    FreeScript(pScript);
    return ScriptFromText(text, szName);
}

static void CvarSet(const std::string& szName, const std::string& szValue)
{
    if (const auto nUi = reinterpret_cast<uintptr_t>(GetModuleHandleW(UiDll())))
        reinterpret_cast<void(__cdecl*)(const char*, const char*)>(nUi + g.nUiCvarSet)(szName.c_str(), szValue.c_str());
}

static float CvarValue(const std::string& szName)
{
    const auto nUi = reinterpret_cast<uintptr_t>(GetModuleHandleW(UiDll()));
    return nUi ? reinterpret_cast<float(__cdecl*)(const char*)>(nUi + g.nUiCvarVariableValue)(szName.c_str()) : 0.0f;
}

static const Row* FindLongRow(std::string_view cvar)
{
    for (const auto& p : aPages)
        for (const auto& r : p.aRows)
            if (r.aChoices.size() > nMaxChoices && cvar == Cvar(r))
                return &r;

    return nullptr;
}

static size_t NearestChoice(const Choices& a, float f)
{
    const auto Distance = [f](const auto& c) { return std::fabs(c.second - f); };
    const auto IsNearer = [Distance](const auto& x, const auto& y) { return Distance(x) < Distance(y); };
    return std::min_element(a.begin(), a.end(), IsNearer) - a.begin();
}

// Keeps the current value in the middle of what the list holds, with the ends joined, so it steps and
// wraps as if it held every choice.
static void SlideList(MultiDef& multi, const Row& r)
{
    constexpr auto nMiddle = nMaxChoices / 2;
    const auto& a = r.aChoices;
    const auto nCurrent = NearestChoice(a, CvarValue(Cvar(r)));
    if (multi.aValues[nMiddle] == a[nCurrent].second)
        return;

    for (size_t i = 0; i < nMaxChoices; ++i)
    {
        const auto& [szLabel, fValue] = a[(nCurrent + a.size() - nMiddle + i) % a.size()];
        multi.aLabels[i] = szLabel.c_str();
        multi.aValues[i] = fValue;
    }
}

// Runs for every list drawn, so it is in place before a key can step it.
static void MultiSetting_Hook(SafetyHookContext& ctx)
{
    const auto* szCvar = *reinterpret_cast<const char**>(ctx.eax + g.nItemCvar);
    auto* pMulti = *reinterpret_cast<MultiDef**>(ctx.eax + g.nItemTypeData);
    if (!szCvar || !pMulti)
        return;

    if (const auto* pRow = FindLongRow(szCvar))
        SlideList(*pMulti, *pRow);
}

// The ui dll is reloaded on every vid_restart at a new base, so the old hook is left behind.
static void HookUi()
{
    if (const auto nUi = reinterpret_cast<uintptr_t>(GetModuleHandleW(UiDll())))
        new SafetyHookMid(safetyhook::create_mid(reinterpret_cast<void*>(nUi + g.nUiMultiSetting), MultiSetting_Hook));
}

static void Load()
{
    for (auto& p : aPages)
    {
        for (auto& r : p.aRows)
        {
            r.fLoaded = Current(r);
            CvarSet(Cvar(r), Number(r.fLoaded));
        }
    }
}

static void ShowAchievements()
{
    const auto& text = AchievementPageText();
    const auto aAchievements = Achievements();
    for (size_t i = 0; i < aAchievements.size(); ++i)
        CvarSet(std::format("pf_achievement_{}", i), aAchievements[i].bUnlocked ? text.szUnlocked : text.szLocked);

    const size_t nUnlocked = std::ranges::count_if(aAchievements, &Achievement::bUnlocked);
    const auto nPercent = nUnlocked * 100 / aAchievements.size();
    CvarSet("pf_achievement_text", "");
    CvarSet("pf_achievements", std::format("{} / {} ({}%)", nUnlocked, aAchievements.size(), nPercent));
}

static void Save()
{
    std::map<std::string, std::string> changes;

    for (auto& p : aPages)
    {
        for (auto& r : p.aRows)
        {
            const auto f = CvarValue(Cvar(r));
            if (std::fabs(f - r.fLoaded) < 0.001f)
                continue;

            r.fLoaded = f;

            if (r.eKind != Kind::Scale)
            {
                changes[std::string(r.szSection) + "/" + r.szKey] = Number(f);
                continue;
            }

            // 100% is the window itself.
            const auto bWindow = f == 100.0f || nWindowW <= 0;
            changes["Display/InternalResolutionX"] = bWindow ? "0" : std::to_string(ScalePixels(nWindowW, f));
            changes["Display/InternalResolutionY"] = bWindow ? "0" : std::to_string(ScalePixels(nWindowH, f));
        }
    }

    if (changes.empty())
        return;

    SaveIniValues(changes);

    std::string szSaved;
    for (const auto& [szKey, szValue] : changes)
        szSaved += std::format(" {}={}", szKey, szValue);
    LogInfo("SettingsMenu: saved{}", szSaved);
}

static SafetyHookInline CbufExecuteTextHook{};

static void __cdecl CbufExecuteText_Hook(int32_t nWhen, const char* szText)
{
    if (szText && !strncmp(szText, "pavlovfix_save", 14))
        return Save();

    if (szText && !strncmp(szText, "pavlovfix_load", 14))
        return Load();

    if (szText && !strncmp(szText, "pavlovfix_achievements", 22))
        return ShowAchievements();

    if (szText && !strncmp(szText, "pavlovfix_reset", 15))
    {
        ResetAchievements();
        return ShowAchievements();
    }

    CbufExecuteTextHook.ccall<void>(nWhen, szText);
}

static void HookEngine()
{
    if (!WaitForCode(g.nLoadScriptFile, bLoadScriptFile) ||
        !Matches(g.nCbufExecuteText, bCbufExecuteText, sizeof(bCbufExecuteText)))
        return LogWarn("SettingsMenu: engine menu loader not found, menus left stock");

    LoadScriptFileHook = safetyhook::create_inline(reinterpret_cast<void*>(g.nLoadScriptFile), LoadScriptFile_Hook);
    CbufExecuteTextHook = safetyhook::create_inline(reinterpret_cast<void*>(g.nCbufExecuteText), CbufExecuteText_Hook);
    LogInfo("SettingsMenu: hooks {} {}", LoadScriptFileHook.enabled(), CbufExecuteTextHook.enabled());
}

class SettingsMenu
{
public:
    SettingsMenu()
    {
        PavlovFix::onInitEvent() += []()
        {
            if (HasAchievements())
                aPages.back().aRows.push_back({ "Achievement Notification:", "General", "AchievementNotification",
                    PREF_ACHIEVEMENTNOTIFICATION, Kind::YesNo });

            std::thread(HookEngine).detach();
            CallbackHandler::RegisterCallback(UiDll(), HookUi);
        };
    }
} SettingsMenu;
