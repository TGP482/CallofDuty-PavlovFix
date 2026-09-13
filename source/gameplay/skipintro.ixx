module;

#include <common.hxx>

export module skipintro;

import common;
import settings;
import logging;

// The engine plays the startup logos unless com_introplayed is 1.
class SkipIntro
{
public:
    SkipIntro()
    {
        PavlovFix::onInitEvent() += []()
        {
            if (!PavlovFixSettings.GetInt(PREF_SKIPINTRO))
                return;

            // A hand written launch option wins.
            if (CommandLineHas("com_introplayed"))
                return;

            AppendCommandLineSwitch("+set com_introplayed 1");
            LogInfo("SkipIntro: com_introplayed forced on");
        };
    }
} SkipIntro;
