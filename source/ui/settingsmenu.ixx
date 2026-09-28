module;

#include <common.hxx>
#include <format>
#include <fstream>
#include <cstring>

export module settingsmenu;

import common;
import settings;
import logging;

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
};

static constexpr GameAddresses kBase{ 0x0043BF40, 0x0043C0E0, 0x0043C1C0, 0x00420AC0, 0x17F20, 0x17F40 };
static constexpr GameAddresses kUO{ 0x0043DF30, 0x0043E090, 0x0043E180, 0x00421FB0, 0x18600, 0x18620 };

static const auto& g = ForGame(kBase, kUO);

static constexpr uint8_t bLoadScriptFile[] = { 0x83, 0xEC, 0x48, 0xA1 };
static constexpr uint8_t bCbufExecuteText[] = { 0x8B, 0x44, 0x24, 0x04, 0x83, 0xE8, 0x00 };
static constexpr size_t nScriptBuffer = 0x104;

static constexpr auto szMenuFile = "ui/pavlovfix.menu";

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

static Choices Steps(int32_t nFirst, int32_t nLast, int32_t nStep)
{
    Choices a;
    for (auto i = nFirst; i <= nLast; i += nStep)
        a.emplace_back(std::to_string(i), static_cast<float>(i));
    return a;
}

static std::vector<Page> aPages =
{
    { "pavlovfix_display", "Display", {
        { "Frame Rate Limit:", "Display", "MaxFrameRate", PREF_MAXFRAMERATE, Kind::List,
            { { "Unlimited", 0 }, { "Refresh Rate", 1 }, { "30", 30 }, { "60", 60 }, { "75", 75 }, { "120", 120 }, { "144", 144 }, { "165", 165 }, { "240", 240 } } },
        { "Internal Resolution:", "Display", "InternalResolutionX", PREF_INTERNALRESOLUTIONX, Kind::Scale, {}, true },
        { "Scaling Filter:", "Display", "ScalingFilter", PREF_SCALINGFILTER, Kind::List, { { "Point", 0 }, { "Bilinear", 1 } }, true },
        { "Console HUD:", "Display", "ConsoleHud", PREF_CONSOLEHUD, Kind::YesNo },
        { "Hit Indicator:", "Display", "HitIndicator", PREF_HITINDICATOR, Kind::YesNo },
    } },
    { "pavlovfix_graphics", "Graphics", {
        { "Anti Aliasing:", "Graphics", "MSAA", PREF_MSAA, Kind::List, { { "Off", 0 }, { "2x MSAA", 2 }, { "4x MSAA", 4 }, { "8x MSAA", 8 } }, true },
        { "Anisotropic Filtering:", "Graphics", "AnisotropicFiltering", PREF_ANISOTROPICFILTERING, Kind::List,
            { { "Off", 0 }, { "2x", 2 }, { "4x", 4 }, { "8x", 8 }, { "16x", 16 } }, true },
        { "Xbox 360 Gamma:", "Graphics", "Xbox360Gamma", PREF_XBOX360GAMMA, Kind::YesNo },
        { "Ambient Occlusion:", "Graphics", "SSAO", PREF_SSAO, Kind::YesNo },
        { "Volumetric Fog:", "Graphics", "VolumetricFog", PREF_VOLUMETRICFOG, Kind::YesNo },
        { "Shadows:", "Graphics", "Shadows", PREF_SHADOWS, Kind::YesNo },
        { "Draw Distance:", "Graphics", "DrawDistance", PREF_DRAWDISTANCE, Kind::List, { { "Default", 1 }, { "2x", 2 }, { "4x", 4 }, { "6x", 6 }, { "8x", 8 } } },
        { "Pickup Glow:", "Graphics", "PickupGlow", PREF_PICKUPGLOW, Kind::YesNo, {}, true },
    } },
    { "pavlovfix_fov", "Field of View", {
        { "Field of View:", "FieldOfView", "FieldOfView", PREF_FIELDOFVIEW, Kind::List, Steps(60, 120, 5) },
        { "Viewmodel Field of View:", "FieldOfView", "ViewmodelFieldOfView", PREF_VIEWMODELFIELDOFVIEW, Kind::List, Steps(50, 120, 5) },
    } },
    { "pavlovfix_controller", "Controller", {
        { "Stick Layout:", "Controller", "StickLayout", PREF_STICKLAYOUT, Kind::List, { { "Default", 0 }, { "Southpaw", 1 } } },
        { "Button Layout:", "Controller", "ButtonLayout", PREF_BUTTONLAYOUT, Kind::List, { { "Default", 0 }, { "Swapped", 1 } } },
        { "Look Sensitivity:", "Controller", "LookSensitivity", PREF_LOOKSENSITIVITY, Kind::List, Steps(1, 10, 1) },
        { "Invert X Axis:", "Controller", "InvertXAxis", PREF_INVERTXAXIS, Kind::YesNo },
        { "Invert Y Axis:", "Controller", "InvertYAxis", PREF_INVERTYAXIS, Kind::YesNo },
        { "Vibration:", "Controller", "Vibration", PREF_VIBRATION, Kind::YesNo },
        { "Aim Assist:", "Controller", "AimAssist", PREF_AIMASSIST, Kind::YesNo },
    } },
    { "pavlovfix_general", "General", {
        { "Skip Intro:", "General", "SkipIntro", PREF_SKIPINTRO, Kind::YesNo },
    } },
};

static constexpr auto szCloseStock = "close options_look; close options_move; close options_shoot; close options_misc; "
    "close options_graphics; close options_sound; close options_performance; close options_view; close options_defaults; "
    "close options_driverinfo; close options_credits; close options_multi; close options_graphics_defaults; close options_control_defaults; ";

static std::string Number(float f) { return std::format("{}", f); }
static std::string Cvar(const Row& r) { return std::string("pf_") + r.szKey; }

static std::string CloseOurs()
{
    std::string s;
    for (const auto& p : aPages)
        s += std::format("close {}; ", p.szMenu);
    return s;
}

// Internal resolution is shown as a percentage of the window, which only exists once the renderer is up.
static int32_t nWindowW = 0, nWindowH = 0;

static int32_t ScalePixels(int32_t n, float fPercent) { return static_cast<int32_t>(std::lround(n * fPercent / 100.0f)); }

static std::string ScaleLabel(float fPercent)
{
    if (nWindowW <= 0)
        return Number(fPercent) + "%";
    return std::format("{}% ({}x{})", fPercent, ScalePixels(nWindowW, fPercent), ScalePixels(nWindowH, fPercent));
}

static Choices ScaleChoices()
{
    Choices a;
    for (auto f = 50.0f; f <= 200.0f; f += 25.0f)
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

    return std::round(nX * 100.0f / nWindowW / 25.0f) * 25.0f;
}

// An ini value off the list still gets a slot, or the arrows would show a blank.
static void EnsureChoice(Row& r, float f)
{
    const auto it = std::find_if(r.aChoices.begin(), r.aChoices.end(), [f](const auto& c) { return c.second >= f - 0.001f; });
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
        for (const auto& [szLabel, fValue] : r.aChoices)
            s += std::format(" \"{}\" {}", szLabel, Number(fValue));
        s += " } ";
    }

    s += std::format("rect 5 {} OPTIONS_CONTROL_SIZE ", nY);
    s += szRowStyle;
    s += r.bRestart ? "action { play \"mouse_click\"; show pf_apply; } }\n" : "action { play \"mouse_click\"; } }\n";
    return s;
}

// Laid out like the stock options pages.
static std::string PageMenu(const Page& p)
{
    auto s = std::format(R"(menuDef {{ name {} fullScreen 0 rect OPTIONS_WINDOW_POS OPTIONS_WINDOW_SIZE focusColor UI_FOCUS_COLOR soundloop ""
onOpen {{ hide pf_apply; exec "pavlovfix_load" }}
onClose {{ exec "pavlovfix_save" }}
onESC {{ open main; close options_menu; }}
itemDef {{ name pf_window rect 0 0 OPTIONS_WINDOW_SIZE style WINDOW_STYLE_FILLED border 1 bordercolor .5 .5 .5 .5 forecolor 1 1 1 1 backcolor OPTIONS_WINDOW_BACKCOLOR visible 1 decoration }}
itemDef {{ name pf_header rect 80 2 190 32 style WINDOW_STYLE_FILLED border 0 backcolor OPTIONS_CONTROL_BACKCOLOR visible 1 decoration }}
itemDef {{ name pf_title text "Options - Pavlov Fix" type ITEM_TYPE_BUTTON textscale .23 style 0 rect 112.5 5 120 10 textalign 1 textalignx 60 textaligny 10 forecolor .75 .75 .75 1 visible 1 decoration }}
itemDef {{ name pf_page text "{}" type ITEM_TYPE_BUTTON textscale .23 style 0 rect 112.5 20 120 10 textalign 1 textalignx 60 textaligny 10 forecolor 1 1 1 .9 visible 1 decoration }}
)", p.szMenu, p.szTitle);

    for (size_t i = 0; i < p.aRows.size(); ++i)
        s += RowItem(p.aRows[i], 40 + static_cast<int32_t>(i) * 15);

    s += R"(itemDef { name pf_apply text "@MENU_APPLY" type ITEM_TYPE_BUTTON textscale .25 style UI_BUTTON_STYLE textstyle UI_BUTTON_TEXT_STYLE rect 112.5 295 100 20 textalign 1 textalignx 50 textaligny 14 forecolor UI_BUTTON_TEXT_COLOR backcolor UI_BUTTON_BACK_COLOR visible 0 border UI_BUTTON_BORDER bordercolor UI_BUTTON_BORDER_COLOR
action { play "mouse_click"; exec "pavlovfix_save"; exec "vid_restart" }
mouseEnter { setitemcolor pf_apply backcolor UI_BUTTON_BACK_COLOR_HOVER play "mouse_over" }
mouseExit { setitemcolor pf_apply backcolor UI_BUTTON_BACK_COLOR } }
}
)";
    return s;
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
    return s + "}\n";
}

// The section and its links, styled like the stock System block above them.
static std::string SectionItems(int32_t nShift)
{
    std::string s = std::format("itemDef {{ name pf_section text \"Pavlov Fix Settings\" type ITEM_TYPE_BUTTON style WINDOW_STYLE_EMPTY textstyle 3 "
        "rect 385 {} 130 13 textalign 0 textscale .35 textalignx 0 textaligny 12 forecolor .9 .9 .9 1 visible 1 textfont UI_FONT_NORMAL decoration }}\n", 325 + nShift);

    int32_t nY = 340 + nShift;
    for (const auto& p : aPages)
    {
        s += std::format("itemDef {{ name resume text \"{}\" type ITEM_TYPE_BUTTON style WINDOW_STYLE_EMPTY textstyle 3 rect 400 {} 130 13 "
            "textalign 0 textscale .3 textalignx 0 textaligny 12 forecolor .9 .9 .9 1 visible 1 textfont UI_FONT_NORMAL "
            "mouseEnter {{ play \"mouse_over\"; }} action {{ play \"mouse_click\"; {}{}open {}; }} }}\n",
            p.szTitle, nY, szCloseStock, CloseOurs(), p.szMenu);
        nY += 15;
    }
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
    const auto szCloses = "close options_credits; " + CloseOurs();
    for (auto n = s.find("close options_credits;"); n != std::string::npos; n = s.find("close options_credits;", n + szCloses.size()))
        s.replace(n, sizeof("close options_credits;") - 1, szCloses);

    const auto nBack = s.find("\"@MENU_BACK\"");
    const auto nItem = nBack == std::string::npos ? std::string::npos : s.rfind("itemDef", nBack);
    if (nItem == std::string::npos)
        return LogWarn("SettingsMenu: options.menu has no Back button, section left out");

    // United Fronts adds its own block above Controls, pushing System down two rows.
    const int32_t nShift = s.find("@UF_MENU_UNITED_FRONTS") != std::string::npos ? 30 : 0;

    // Back and the developer only driver info make room for the section.
    ReplaceFirst(s, "rect 385 380", std::format("rect 385 {}", 425 + nShift), nItem);
    ReplaceFirst(s, nShift ? "rect 400 355" : "rect 400 320", std::format("rect 400 {}", 440 + nShift));
    s.insert(nItem, SectionItems(nShift));
}

static bool PatchStock(const char* szName, std::string& s)
{
    if (!_stricmp(szName, "ui/menus.txt"))
    {
        const auto n = s.rfind('}');
        if (n == std::string::npos)
            return false;
        s.insert(n, std::format("loadMenu {{ \"{}\" }}\n", szMenuFile));
        return true;
    }

    if (!_stricmp(szName, "ui/options.menu"))
        return PatchOptions(s), true;

    if (!_stricmp(szName, "ui/main.menu"))
    {
        // Mirrors the version number in the opposite corner.
        const std::string_view szAnchor = "#include \"ui/menu_background.menu\"";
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

// Only the number is swapped, so each line keeps its comment.
static void WriteIni(const std::map<std::string, std::string>& changes)
{
    const auto path = CIniReader("").GetIniPath();
    std::ifstream in(path);
    if (!in)
        return LogWarn("SettingsMenu: {} could not be read", path.string());

    std::vector<std::string> aLines;
    std::string line, section;

    while (std::getline(in, line))
    {
        const auto nEquals = line.find('=');

        if (line.starts_with('['))
            section = line.substr(1, line.find(']') - 1);
        else if (nEquals != std::string::npos)
        {
            auto key = line.substr(0, nEquals);
            key.erase(key.find_last_not_of(" \t") + 1);

            if (const auto it = changes.find(section + "/" + key); it != changes.end())
            {
                const auto nComment = line.find("//", nEquals);
                auto head = line.substr(0, nEquals + 1) + " " + it->second;

                if (nComment != std::string::npos)
                {
                    head.resize((std::max)(head.size() + 1, nComment), ' ');
                    head += line.substr(nComment);
                }

                line = head;
            }
        }

        aLines.push_back(line);
    }

    in.close();

    std::ofstream out(path, std::ios::trunc);
    for (const auto& l : aLines)
        out << l << '\n';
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

    WriteIni(changes);

    // Ahead of the file watcher, so an Apply's vid_restart already sees the new values.
    PavlovFixSettings.ReadIniSettings();
    PavlovFix::onIniFileChange().executeAll();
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

    CbufExecuteTextHook.ccall<void>(nWhen, szText);
}

static void HookEngine()
{
    if (!WaitForCode(g.nLoadScriptFile, bLoadScriptFile) ||
        memcmp(reinterpret_cast<void*>(g.nCbufExecuteText), bCbufExecuteText, sizeof(bCbufExecuteText)) != 0)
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
        PavlovFix::onInitEvent() += []() { std::thread(HookEngine).detach(); };
    }
} SettingsMenu;
