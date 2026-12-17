module;

#include <common.hxx>
#include <intrin.h>

export module muzzleflash;

import common;
import fov;
import logging;

// The flash hangs off the weapon's tag through the pose fov.ixx has already stretched. The effect system
// expects unit axes, so it stretched part offsets three times over and sprite sizes not at all. It gets
// unit axes here, and each part is stretched around the tag on its way to the renderer.
struct GameAddresses
{
    uintptr_t nBoltPoseEnd;
    uintptr_t nAddRefEntity;
    uint8_t bAddRefEntity[5];
    uintptr_t nEffectDrawStart;
    uintptr_t nEffectDrawEnd;
};

static constexpr GameAddresses kBase
{
    0x00493CD9, 0x004DEC10, { 0xA1, 0x20, 0x5A, 0x53, 0x01 }, 0x00482ED0, 0x00484A40
};
static constexpr GameAddresses kUO
{
    0x00497AB9, 0x004E9EF0, { 0xA1, 0x80, 0x90, 0x7A, 0x04 }, 0x004875B0, 0x00489540
};
static constexpr GameAddresses kNone{};

static const auto& g = ForGame(kBase, kUO, kNone, kNone);

// pop esi, mov al 1, pop edi, add esp 44, ret
static constexpr uint8_t bBoltPoseEnd[] = { 0x5E, 0xB0, 0x01, 0x5F, 0x83, 0xC4, 0x44, 0xC3 };

// Bolt pose: origin, then the axis.
static constexpr uintptr_t nPoseAxis = 0x0C;

// refEntity. An effect keeps the bolt it follows right after its own.
static constexpr uintptr_t nEntOrigin    = 0x44;
static constexpr uintptr_t nEntOldOrigin = 0x54;
static constexpr uintptr_t nEntHeight    = 0x64;
static constexpr uintptr_t nEntRadius    = 0x7C;
static constexpr size_t nEntSize         = 0x9C;

// Effect bolt
static constexpr uintptr_t nBoltOrigin = 0x08;
static constexpr uintptr_t nBoltHandle = 0x3C;

// Entities come first, view weapons from here up.
static constexpr int32_t nFirstViewWeapon = 0x800;

static SafetyHookMid BoltPoseHook{};
static SafetyHookInline AddRefEntityHook{};

// EDI is the bolt asked for, EBX the pose written out.
static void BoltPose_Hook(SafetyHookContext& ctx)
{
    const auto& stretch = LastWeaponStretch();
    if (*reinterpret_cast<int32_t*>(ctx.edi) < nFirstViewWeapon || stretch.fScale == 1.0f)
        return;

    auto* pAxis = reinterpret_cast<float*>(ctx.ebx + nPoseAxis);
    for (int32_t i = 0; i < 9; i += 3)
        ScaleAcrossView(pAxis + i, stretch.vRight, stretch.vUp, 1.0f / stretch.fScale);
}

static void StretchAroundTag(float* pPoint, const float* pTag, const WeaponStretch& stretch)
{
    float vOffset[3] = { pPoint[0] - pTag[0], pPoint[1] - pTag[1], pPoint[2] - pTag[2] };
    ScaleAcrossView(vOffset, stretch.vRight, stretch.vUp, stretch.fScale);

    for (int32_t i = 0; i < 3; ++i)
        pPoint[i] = pTag[i] + vOffset[i];
}

// The bolt of an effect that follows the view weapon, null for everything else.
static const uint8_t* ViewWeaponBolt(const uint8_t* pEntity, uintptr_t nCaller)
{
    if (nCaller < g.nEffectDrawStart || nCaller >= g.nEffectDrawEnd)
        return nullptr;

    const auto* pBolt = *reinterpret_cast<const uint8_t* const*>(pEntity + nEntSize);
    if (!pBolt || *reinterpret_cast<const int32_t*>(pBolt + nBoltHandle) < nFirstViewWeapon)
        return nullptr;

    return pBolt;
}

static void __cdecl AddRefEntity_Hook(const uint8_t* pEntity, int32_t nFlags)
{
    const auto& stretch = LastWeaponStretch();
    const auto* pBolt = ViewWeaponBolt(pEntity, reinterpret_cast<uintptr_t>(_ReturnAddress()));
    if (!pBolt || stretch.fScale == 1.0f)
        return AddRefEntityHook.ccall<void>(pEntity, nFlags);

    // A copy, since a paused effect is drawn again without being updated.
    alignas(4) uint8_t entity[nEntSize];
    std::memcpy(entity, pEntity, nEntSize);

    const auto* pTag = reinterpret_cast<const float*>(pBolt + nBoltOrigin);
    StretchAroundTag(reinterpret_cast<float*>(entity + nEntOrigin), pTag, stretch);
    StretchAroundTag(reinterpret_cast<float*>(entity + nEntOldOrigin), pTag, stretch);
    *reinterpret_cast<float*>(entity + nEntHeight) *= stretch.fScale;
    *reinterpret_cast<float*>(entity + nEntRadius) *= stretch.fScale;

    AddRefEntityHook.ccall<void>(entity, nFlags);
}

static void HookEffects()
{
    if (!WaitForCode(g.nBoltPoseEnd, bBoltPoseEnd) || !WaitForCode(g.nAddRefEntity, g.bAddRefEntity))
        return LogWarn("MuzzleFlash: effect code not found, flashes ignore the viewmodel fov");

    AddRefEntityHook = safetyhook::create_inline(g.nAddRefEntity, AddRefEntity_Hook);
    BoltPoseHook = safetyhook::create_mid(g.nBoltPoseEnd, BoltPose_Hook);

    LogInfo("MuzzleFlash: hooks {} {}", AddRefEntityHook.enabled(), BoltPoseHook.enabled());
}

class MuzzleFlash
{
public:
    MuzzleFlash()
    {
        PavlovFix::onInitEvent() += []()
        {
            // The viewmodel fov is single player only.
            if (!IsMultiplayer())
                std::thread(HookEffects).detach();
        };
    }
} MuzzleFlash;
