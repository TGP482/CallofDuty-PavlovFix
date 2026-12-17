module;

#include <common.hxx>
#include <format>

export module maxdefaults;

import common;
import logging;

// The game picks its own settings on first boot, at most 1024x768.
// The resolution list always sets r_mode to -1, so any other mode means nobody has picked yet.
static constexpr uintptr_t nModeCvar = 0x01534464;
static constexpr uintptr_t nModeCvarUO = 0x047BDDB0;
static constexpr uintptr_t nModeCvarMP = 0x0199B964;
static constexpr uintptr_t nModeCvarUOMP = 0x04899D50;

static constexpr size_t nCvarInteger = 0x20;

static constexpr auto szMaxSettings =
    "set r_picmip 0;"
    "set r_picmip2 0;"
    "set r_texturemode GL_LINEAR_MIPMAP_LINEAR;"
    "set r_texturebits 32;"
    "set r_dynamiclight 1;"
    "set r_dlightQuality 1;"
    "set r_lodscale 0;"
    "set r_lodbias 0;"
    "set fx_cullscale 1;"
    "set fx_cullbias 0;"
    "set cg_brass 1;"
    "set cg_marks 1;"
    "set cg_shellshockblur 1;"
    "set cg_vehicletrails 1;"
    "set ai_corpseCount 64;"
    "set g_useGear 1;"
    "set scr_dam_spray 1;"
    // 0 is the full version of each level.
    "set scr_dawnville_fast 0;"
    "set scr_stalingrad_fast 0;"
    "set scr_redsquare_fast 0;"
    "set scr_gmi_fast 0;";

// Console commands to run before a vid_restart, empty once the player has settings of their own.
export std::string MaxDefaults()
{
    const auto pMode = *reinterpret_cast<uint8_t**>(ForGame(nModeCvar, nModeCvarUO, nModeCvarMP, nModeCvarUOMP));
    if (!pMode || *reinterpret_cast<int32_t*>(pMode + nCvarInteger) == -1)
        return {};

    DEVMODEW mode{};
    mode.dmSize = sizeof(mode);
    // The desktop's mode. The current one is the low mode the engine's first window has just set.
    if (!EnumDisplaySettingsW(nullptr, ENUM_REGISTRY_SETTINGS, &mode))
        return {};

    LogInfo("MaxDefaults: max settings at {}x{}", mode.dmPelsWidth, mode.dmPelsHeight);

    return std::format("{}set r_mode -1;set r_customwidth {};set r_customheight {};set r_customaspect 1;",
        szMaxSettings, mode.dmPelsWidth, mode.dmPelsHeight);
}
