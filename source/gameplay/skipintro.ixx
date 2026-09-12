module;

#include <common.hxx>

export module skipintro;

import common;
import settings;
import logging;

// The engine plays the startup logos unless com_introplayed is 1, and takes cvars off the command
// line as +set lines after config.cfg is read, so those win over whatever the config holds.
static const char* const szIntroSwitch = "+set com_introplayed 1";

static SafetyHookInline GetCommandLineAHook{};

static bool HasSwitch(std::string_view cmdLine, std::string_view name)
{
    const auto it = std::search(cmdLine.begin(), cmdLine.end(), name.begin(), name.end(),
        [](char a, char b) { return std::tolower((unsigned char)a) == std::tolower((unsigned char)b); });

    return it != cmdLine.end();
}

static LPSTR WINAPI GetCommandLineA_Hook()
{
    auto* pOriginal = GetCommandLineAHook.stdcall<LPSTR>();

    if (!PavlovFixSettings.GetInt(PREF_SKIPINTRO))
        return pOriginal;

    // Kept alive for the process; the engine holds the pointer it was handed.
    static std::string cmdLine;

    if (cmdLine.empty())
    {
        cmdLine = pOriginal ? pOriginal : "";

        // A hand written launch option wins.
        if (!HasSwitch(cmdLine, "com_introplayed"))
        {
            cmdLine += ' ';
            cmdLine += szIntroSwitch;
        }

        LogInfo("SkipIntro: command line is {}", cmdLine);
    }

    return cmdLine.data();
}

class SkipIntro
{
public:
    SkipIntro()
    {
        PavlovFix::onInitEvent() += []()
        {
            // Before the CRT startup of a Steam wrapped exe parses it, and before WinMain.
            GetCommandLineAHook = safetyhook::create_inline(&GetCommandLineA, GetCommandLineA_Hook);
        };
    }
} SkipIntro;
