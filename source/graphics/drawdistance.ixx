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
    uintptr_t nAddStaticModel;
    uint8_t bAddCheck[5];
    uintptr_t nDrawBatch;
    uintptr_t nIndexCount;
};

static constexpr GameAddresses kBase
{
    0x004DF1BF, { 0x8B, 0x15, 0x84, 0x44, 0x53, 0x01 }, 0xBA,
    0x004FABD0, { 0xA1, 0x04, 0x47, 0x53, 0x01 }, 0x004F7C30, 0x01830C94,
};

static constexpr GameAddresses kUO
{
    0x004EA467, { 0x8B, 0x0D, 0xD0, 0xDD, 0x7B, 0x04 }, 0xB9,
    0x004FFDA0, { 0xA1, 0x44, 0xE0, 0x7B, 0x04 }, 0x004FCD70, 0x046D9854,
};

static constexpr GameAddresses kBaseMP
{
    0x004E0D7A, { 0x8B, 0x0D, 0x84, 0xB9, 0x99, 0x01 }, 0xB9,
    0x00514150, { 0xA1, 0x04, 0xBC, 0x99, 0x01 }, 0x004E91D0, 0x01BC8C34,
};

static constexpr GameAddresses kUOMP
{
    0x004E6617, { 0x8B, 0x0D, 0x70, 0x9D, 0x89, 0x04 }, 0xB9,
    0x0051A190, { 0xA1, 0xE4, 0x9F, 0x89, 0x04 }, 0x004EEAD0, 0x04884D94,
};

static const auto& g = ForGame(kBase, kUO, kBaseMP, kUOMP);

// Read as a cvar, value at +0x1C.
static float fLodScale[8] = {};

static constexpr int32_t nMaxIndexes = 0x20000;
static SafetyHookInline AddStaticModelHook{};

// The engine never checks for room here, and far models at full detail overflow the batch.
static void __cdecl AddStaticModel_Hook(const uint8_t* pSurface)
{
    const auto* pModel = *reinterpret_cast<const uint8_t* const*>(pSurface + 0x04);
    const auto nIndexes = *reinterpret_cast<const uint16_t*>(pModel + 0x10);

    // Draws what is waiting and empties the batch.
    if (*reinterpret_cast<const int32_t*>(g.nIndexCount) + nIndexes > nMaxIndexes)
        reinterpret_cast<void(__cdecl*)()>(g.nDrawBatch)();

    AddStaticModelHook.ccall<void>(pSurface);
}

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
                if (!WaitForCode(g.nLodScaleLoad, g.bCheck) || !WaitForCode(g.nAddStaticModel, g.bAddCheck))
                    return LogWarn("DrawDistance: r_lodscale load or static model batch not found");

                AddStaticModelHook = safetyhook::create_inline(reinterpret_cast<void*>(g.nAddStaticModel), AddStaticModel_Hook);
                if (!AddStaticModelHook)
                    return LogWarn("DrawDistance: static model hook failed, left at default");

                uint8_t bPatch[6] = { g.nMovImm, 0, 0, 0, 0, 0x90 };
                *reinterpret_cast<float**>(bPatch + 1) = fLodScale;
                injector::WriteMemoryRaw(g.nLodScaleLoad, bPatch, sizeof(bPatch), true);
                LogInfo("DrawDistance: {}x, lod scale {}", PavlovFixSettings.GetInt(PREF_DRAWDISTANCE), fLodScale[7]);
            }).detach();
        };
    }
} DrawDistance;
