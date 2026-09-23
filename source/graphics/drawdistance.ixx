module;

#include <common.hxx>

export module drawdistance;

import common;
import settings;
import logging;

// RE_RenderScene builds the view's LOD scale from r_lodscale, and every xmodel (characters, trees,
// foliage, props) picks its LOD and its cull distance from distance times that scale. The cvar load
// is pointed at our own block instead, so 1/N pushes every LOD step and the cull N times further.
struct GameAddresses
{
    uintptr_t nLodScaleLoad;
    uint8_t bCheck[6];
    uint8_t nMovImm;
};

static constexpr GameAddresses kBase{ 0x004DF1BF, { 0x8B, 0x15, 0x84, 0x44, 0x53, 0x01 }, 0xBA };
static constexpr GameAddresses kUO{ 0x004EA467, { 0x8B, 0x0D, 0xD0, 0xDD, 0x7B, 0x04 }, 0xB9 };

static const auto& g = ForGame(kBase, kUO);

// Read as a cvar, value at +0x1C.
static float fLodScale[8] = {};

class DrawDistance
{
public:
    DrawDistance()
    {
        PavlovFix::onInitEvent() += []()
        {
            ApplyAndWatch([]() { fLodScale[7] = 1.0f / PavlovFixSettings.GetInt(PREF_DRAWDISTANCE); });

            std::thread([]()
            {
                if (!WaitForCode(g.nLodScaleLoad, g.bCheck))
                    return LogWarn("DrawDistance: r_lodscale load not found");

                uint8_t bPatch[6] = { g.nMovImm, 0, 0, 0, 0, 0x90 };
                *reinterpret_cast<float**>(bPatch + 1) = fLodScale;
                injector::WriteMemoryRaw(g.nLodScaleLoad, bPatch, sizeof(bPatch), true);
                LogInfo("DrawDistance: {}x, lod scale {}", PavlovFixSettings.GetInt(PREF_DRAWDISTANCE), fLodScale[7]);
            }).detach();
        };
    }
} DrawDistance;
