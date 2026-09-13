module;

#include <common.hxx>

export module fov;

import common;
import settings;
import logging;

// cg_fov exists as an archived cvar the game never exposes, so it is written straight into the cvar
// CG_CalcFov reads. The viewmodel has no fov of its own: the gun goes into the same scene as the
// world, so it is scaled in view space instead, which is what a second projection would do to it.
namespace cgame
{
    // push ecx, fld cg_fov, fcom: CG_CalcFov. The cvar address comes out of the fld.
    constexpr uint8_t bCalcFov[] = { 0x51, 0xD9, 0x05, 0, 0, 0, 0, 0xD8, 0x15 };
    constexpr char szCalcFovMask[] = "xxx????xx";

    // lea eax,[esp+18], push eax, push 3e, call: the view weapon handed to R_AddRefEntityToScene.
    constexpr uint8_t bSubmitWeapon[] = { 0x8D, 0x44, 0x24, 0x18, 0x50, 0x6A, 0x3E, 0xFF, 0x15 };
    constexpr char szSubmitWeaponMask[] = "xxxxxxxxx";

    constexpr uintptr_t nViewOrigin      = 0x12573C;
    constexpr uintptr_t nViewAxis        = 0x125748;

    constexpr uintptr_t nWeaponStackSlot = 0x18;
    constexpr uintptr_t nEntAxis         = 0x1C;
    constexpr uintptr_t nEntScaledAxes   = 0x40;
    constexpr uintptr_t nEntOrigin       = 0x44;
}

static constexpr float fHalfDegToRad = 0.0087266462f;

static float fFieldOfView = 91.31f;
static float fViewmodelFieldOfView = 80.0f;
static uintptr_t nCgameBase = 0;
static float* pFovCvar = nullptr;
static float(__cdecl* CalcFov)() = nullptr;
static bool bWantGunFov = false;
static SafetyHookMid CalcFovHook{};
static SafetyHookMid SubmitHook{};

static uint8_t* FindInModule(HMODULE hModule, const uint8_t* pBytes, const char* szMask, size_t nLength)
{
    auto* pBase = reinterpret_cast<uint8_t*>(hModule);
    const auto* pDos = reinterpret_cast<const IMAGE_DOS_HEADER*>(pBase);
    const auto* pNt = reinterpret_cast<const IMAGE_NT_HEADERS*>(pBase + pDos->e_lfanew);
    const size_t nSize = pNt->OptionalHeader.SizeOfImage;

    for (size_t i = 0; i + nLength <= nSize; ++i)
    {
        size_t j = 0;
        while (j < nLength && (szMask[j] == '?' || pBase[i + j] == pBytes[j]))
            ++j;

        if (j == nLength)
            return pBase + i;
    }

    return nullptr;
}

// The engine syncs the cvar back every frame, so it is written on the way into every read of it.
static void CalcFov_Hook(SafetyHookContext&)
{
    if (pFovCvar)
        *pFovCvar = bWantGunFov ? fViewmodelFieldOfView : fFieldOfView;
}

// CG_CalcFov also lerps toward the weapon's ironsight fov, so running it a second time off the
// viewmodel setting gives a gun fov that zooms with the world instead of a fixed ratio.
static float Scale()
{
    // Runs from the weapon submit only, where the frame is already set up. CG_CalcFov walks the
    // snapshot and faults on a half started cgame.
    static bool bBusy = false;
    if (bBusy || !CalcFov || !pFovCvar)
        return 1.0f;

    bBusy = true;
    const float fWorld = CalcFov();

    bWantGunFov = true;
    const float fGun = CalcFov();
    bWantGunFov = false;
    bBusy = false;

    if (fGun <= 0.0f)
        return 1.0f;

    return std::tan(fWorld * fHalfDegToRad) / std::tan(fGun * fHalfDegToRad);
}

// Stretches the right and up components, leaves depth: what a narrower projection does to this model.
static void ScaleAcrossView(float* pVec, const float* pRight, const float* pUp, float fScale)
{
    const float fRight = pVec[0] * pRight[0] + pVec[1] * pRight[1] + pVec[2] * pRight[2];
    const float fUp = pVec[0] * pUp[0] + pVec[1] * pUp[1] + pVec[2] * pUp[2];

    for (int32_t i = 0; i < 3; ++i)
        pVec[i] += (fScale - 1.0f) * (fRight * pRight[i] + fUp * pUp[i]);
}

static void LogEntity(std::string_view szWhich, uintptr_t nEntity, float fScale)
{
    const auto* pAxis = reinterpret_cast<const float*>(nEntity + cgame::nEntAxis);
    const auto* pOrigin = reinterpret_cast<const float*>(nEntity + cgame::nEntOrigin);

    LogInfo("Fov: {} scale {:.3f} type {} fx {:#x} origin {:.2f} {:.2f} {:.2f} right {:.3f} {:.3f} {:.3f}", szWhich, fScale,
        *reinterpret_cast<const int32_t*>(nEntity), *reinterpret_cast<const int32_t*>(nEntity + 4),
        pOrigin[0], pOrigin[1], pOrigin[2], pAxis[3], pAxis[4], pAxis[5]);
}

// Built fresh on the stack every call, so scaling it never compounds.
static void SubmitWeapon_Hook(SafetyHookContext& ctx)
{
    const float fScale = Scale();
    const uintptr_t nEntity = ctx.esp + cgame::nWeaponStackSlot;

    static int32_t nLogged = 0;
    const bool bLog = nLogged++ < 1;

    if (bLog)
        LogEntity("before", nEntity, fScale);

    if (fScale != 1.0f)
    {
        const auto* pViewOrigin = reinterpret_cast<const float*>(nCgameBase + cgame::nViewOrigin);
        const auto* pRight = reinterpret_cast<const float*>(nCgameBase + cgame::nViewAxis + 12);
        const auto* pUp = reinterpret_cast<const float*>(nCgameBase + cgame::nViewAxis + 24);

        auto* pAxis = reinterpret_cast<float*>(nEntity + cgame::nEntAxis);
        auto* pOrigin = reinterpret_cast<float*>(nEntity + cgame::nEntOrigin);

        for (int32_t i = 0; i < 9; i += 3)
            ScaleAcrossView(pAxis + i, pRight, pUp, fScale);

        float vOffset[3] = { pOrigin[0] - pViewOrigin[0], pOrigin[1] - pViewOrigin[1], pOrigin[2] - pViewOrigin[2] };
        ScaleAcrossView(vOffset, pRight, pUp, fScale);

        for (int32_t i = 0; i < 3; ++i)
            pOrigin[i] = pViewOrigin[i] + vOffset[i];

        *reinterpret_cast<int32_t*>(nEntity + cgame::nEntScaledAxes) = 1;
    }

    if (bLog)
        LogEntity("after", nEntity, fScale);
}

class FieldOfView
{
public:
    FieldOfView()
    {
        PavlovFix::onInitEvent() += []()
        {
            BindFloat(fFieldOfView, PREF_FIELDOFVIEW);
            BindFloat(fViewmodelFieldOfView, PREF_VIEWMODELFIELDOFVIEW);

            CallbackHandler::RegisterCallback(L"cgamex86.dll", []()
            {
                const auto hCgame = GetModuleHandleW(L"cgamex86.dll");
                if (!hCgame)
                    return;

                nCgameBase = reinterpret_cast<uintptr_t>(hCgame);

                auto* pCalcFov = FindInModule(hCgame, cgame::bCalcFov, cgame::szCalcFovMask, sizeof(cgame::bCalcFov));
                auto* pSubmit = FindInModule(hCgame, cgame::bSubmitWeapon, cgame::szSubmitWeaponMask, sizeof(cgame::bSubmitWeapon));

                if (!pCalcFov || !pSubmit)
                    return LogWarn("Fov: cgamex86 signatures not found, CG_CalcFov {}, view weapon {}",
                        static_cast<void*>(pCalcFov), static_cast<void*>(pSubmit));

                pFovCvar = *reinterpret_cast<float**>(pCalcFov + 3);
                CalcFov = reinterpret_cast<float(__cdecl*)()>(pCalcFov);

                // cgame reloads per map, so far always at the same base. A moved base would have the old
                // hooks restore into the new one.
                CalcFovHook = safetyhook::create_mid(pCalcFov, CalcFov_Hook);
                SubmitHook = safetyhook::create_mid(pSubmit, SubmitWeapon_Hook);

                LogInfo("Fov: {:g} gameplay, {:g} viewmodel, CG_CalcFov {} cvar {} weapon {}, hooks {} {}",
                    fFieldOfView, fViewmodelFieldOfView, static_cast<void*>(pCalcFov), static_cast<void*>(pFovCvar),
                    static_cast<void*>(pSubmit), CalcFovHook.enabled(), SubmitHook.enabled());
            });
        };
    }
} FieldOfView;
