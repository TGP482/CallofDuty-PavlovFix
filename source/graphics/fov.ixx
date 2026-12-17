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
    struct Pattern
    {
        const uint8_t* pBytes;
        const char* szMask;
        size_t nLength;
    };

    // push ecx, fld cg_fov, fcom: CG_CalcFov. The cvar address comes out of the fld.
    constexpr uint8_t bCalcFov[] = { 0x51, 0xD9, 0x05, 0, 0, 0, 0, 0xD8, 0x15 };
    constexpr char szCalcFovMask[] = "xxx????xx";

    // United Offensive loads a global between the fld and the fcom.
    constexpr uint8_t bCalcFovUO[] = { 0x51, 0xD9, 0x05, 0, 0, 0, 0, 0xA1, 0, 0, 0, 0, 0xD8, 0x15 };
    constexpr char szCalcFovMaskUO[] = "xxx????x????xx";

    // lea eax,[esp+18], push eax, push 3e, call: the view weapon handed to R_AddRefEntityToScene.
    constexpr uint8_t bSubmitWeapon[] = { 0x8D, 0x44, 0x24, 0x18, 0x50, 0x6A, 0x3E, 0xFF, 0x15 };
    constexpr char szSubmitWeaponMask[] = "xxxxxxxxx";

    // The same call with the entity further down the frame: lea ecx,[esp+a8], push ecx, push 3e.
    constexpr uint8_t bSubmitWeaponUO[] = { 0x8D, 0x8C, 0x24, 0xA8, 0x00, 0x00, 0x00, 0x51, 0x6A, 0x3E, 0xFF, 0x15 };
    constexpr char szSubmitWeaponMaskUO[] = "xxxxxxxxxxxx";

    // United Offensive's CG_CalcFov is not a pure read: it keeps a zoom blend record and the zoom
    // state of the last call in these, and writes them every time it runs.
    constexpr uintptr_t aCalcFovStateUO[] =
    {
        0x2767A0, 0x2767A4, 0x2767A8, 0x2767AC, 0xE528C, 0xE5300, 0xE5314, 0xE5318
    };

    struct GameAddresses
    {
        Pattern CalcFov;
        Pattern SubmitWeapon;
        uintptr_t nViewOrigin;
        uintptr_t nViewAxis;
        uintptr_t nWeaponStackSlot;
        const uintptr_t* pCalcFovState;
        size_t nCalcFovStateCount;
    };

    constexpr GameAddresses kBase
    {
        { bCalcFov, szCalcFovMask, sizeof(bCalcFov) },
        { bSubmitWeapon, szSubmitWeaponMask, sizeof(bSubmitWeapon) },
        0x12573C,
        0x125748,
        0x18,
        nullptr,
        0,
    };

    constexpr GameAddresses kUO
    {
        { bCalcFovUO, szCalcFovMaskUO, sizeof(bCalcFovUO) },
        { bSubmitWeaponUO, szSubmitWeaponMaskUO, sizeof(bSubmitWeaponUO) },
        0x275EC8,
        0x275ED4,
        0xA8,
        aCalcFovStateUO,
        std::size(aCalcFovStateUO),
    };

    // Multiplayer registers cg_fov as a cheat protected cvar, so its fov stays the server's call.
    constexpr GameAddresses kNone{};

    // glConfig vidWidth and vidHeight, in the engine rather than the dll.
    struct Screen
    {
        uintptr_t nVidWidth;
        uintptr_t nVidHeight;
    };

    constexpr Screen kScreenBase{ 0x015347C4, 0x015347C8 };
    constexpr Screen kScreenUO{ 0x047BE104, 0x047BE108 };
    constexpr Screen kScreenNone{};

    // refEntity, unchanged between the two.
    constexpr uintptr_t nEntAxis       = 0x1C;
    constexpr uintptr_t nEntScaledAxes = 0x40;
    constexpr uintptr_t nEntOrigin     = 0x44;
}

static constexpr float fHalfDegToRad = 0.0087266462f;

static float fFieldOfView = 91.31f;
static float fViewmodelFieldOfView = 80.0f;
static uintptr_t nCgameBase = 0;
static float* pFovCvar = nullptr;
static float(__cdecl* CalcFov)() = nullptr;
static bool bWantGunFov = false;

// How far sights, scopes and binoculars zoom the view in: 1 at the hip, smaller the closer.
static float fViewZoom = 1.0f;

// What the look speed divides the view's fov by, in place of cg_fov. Widened by as much as the view, so a wide
// screen turns at the 16:9 speed.
static float fLookDivisor = 80.0f;

export float ViewZoom()
{
    return fViewZoom;
}

// How the view weapon was last stretched, for the muzzle flash that hangs off it.
export struct WeaponStretch
{
    float fScale = 1.0f;
    float vRight[3]{};
    float vUp[3]{};
};

static WeaponStretch lastStretch;

export const WeaponStretch& LastWeaponStretch()
{
    return lastStretch;
}

static const auto& g = ForGame(cgame::kBase, cgame::kUO, cgame::kNone, cgame::kNone);
// cgame is reloaded at a new base every map and every vid_restart, and a hook that is destroyed
// writes its saved bytes back to the address it patched, which by then belongs to whatever the
// engine allocated in the freed range. These are abandoned instead of destroyed.
static SafetyHookInline* pCalcFovHook = nullptr;
static SafetyHookMid* pSubmitHook = nullptr;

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

// The engine holds the horizontal fov and derives the vertical one from the aspect, so anything
// wider than 16:9 loses height instead of gaining width. Past that the width is added back.
static float Widen(float fFov)
{
    const auto& screen = ForGame(cgame::kScreenBase, cgame::kScreenUO, cgame::kScreenNone, cgame::kScreenNone);
    const auto nWidth = *reinterpret_cast<int32_t*>(screen.nVidWidth);
    const auto nHeight = *reinterpret_cast<int32_t*>(screen.nVidHeight);

    if (fFov <= 0.0f || nWidth <= 0 || nHeight <= 0)
        return fFov;

    const auto fAspect = static_cast<float>(nWidth) / static_cast<float>(nHeight);
    constexpr auto fReference = 16.0f / 9.0f;

    if (fAspect <= fReference)
        return fFov;

    // 160 is the engine's own ceiling.
    return (std::min)(std::atan(std::tan(fFov * fHalfDegToRad) * (fAspect / fReference)) / fHalfDegToRad, 160.0f);
}

// The engine syncs the cvar back every frame, so it is written on the way into every read of it.
static float __cdecl CalcFov_Hook()
{
    if (pFovCvar)
        *pFovCvar = bWantGunFov ? fViewmodelFieldOfView : fFieldOfView;

    const auto fFov = pCalcFovHook->ccall<float>();
    const auto fWide = Widen(fFov);
    if (!bWantGunFov)
    {
        fViewZoom = std::tan(fFov * fHalfDegToRad) / std::tan(fFieldOfView * fHalfDegToRad);
        fLookDivisor = fFieldOfView * fWide / fFov;
    }

    return fWide;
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

    // The United Offensive one writes its zoom state on every call, so the pair of calls below is
    // undone on the way out and the frame keeps what the game's own call left.
    uint32_t aState[std::size(cgame::aCalcFovStateUO)]{};
    for (size_t i = 0; i < g.nCalcFovStateCount; ++i)
        aState[i] = *reinterpret_cast<uint32_t*>(nCgameBase + g.pCalcFovState[i]);

    const float fWorld = CalcFov();

    bWantGunFov = true;
    const float fGun = CalcFov();
    bWantGunFov = false;

    for (size_t i = 0; i < g.nCalcFovStateCount; ++i)
        *reinterpret_cast<uint32_t*>(nCgameBase + g.pCalcFovState[i]) = aState[i];

    bBusy = false;

    if (fGun <= 0.0f)
        return 1.0f;

    return std::tan(fWorld * fHalfDegToRad) / std::tan(fGun * fHalfDegToRad);
}

// Stretches the right and up components, leaves depth: what a narrower projection does to this model.
export void ScaleAcrossView(float* pVec, const float* pRight, const float* pUp, float fScale)
{
    const float fRight = pVec[0] * pRight[0] + pVec[1] * pRight[1] + pVec[2] * pRight[2];
    const float fUp = pVec[0] * pUp[0] + pVec[1] * pUp[1] + pVec[2] * pUp[2];

    for (int32_t i = 0; i < 3; ++i)
        pVec[i] += (fScale - 1.0f) * (fRight * pRight[i] + fUp * pUp[i]);
}

// Built fresh on the stack every call, so scaling it never compounds.
static void SubmitWeapon_Hook(SafetyHookContext& ctx)
{
    const float fScale = Scale();
    lastStretch.fScale = fScale;
    const uintptr_t nEntity = ctx.esp + g.nWeaponStackSlot;

    if (fScale != 1.0f)
    {
        const auto* pViewOrigin = reinterpret_cast<const float*>(nCgameBase + g.nViewOrigin);
        const auto* pRight = reinterpret_cast<const float*>(nCgameBase + g.nViewAxis + 12);
        const auto* pUp = reinterpret_cast<const float*>(nCgameBase + g.nViewAxis + 24);
        std::copy_n(pRight, 3, lastStretch.vRight);
        std::copy_n(pUp, 3, lastStretch.vUp);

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
}

static uint8_t* FindInModule(HMODULE hModule, const cgame::Pattern& pattern)
{
    return FindInModule(hModule, pattern.pBytes, pattern.szMask, pattern.nLength);
}

// The one fdiv by cg_fov, just after the CG_CalcFov call.
static void PatchLookSpeed(HMODULE hCgame)
{
    uint8_t bDivide[] = { 0xD8, 0x35, 0, 0, 0, 0 };
    std::memcpy(bDivide + 2, &pFovCvar, sizeof(pFovCvar));

    auto* pDivide = FindInModule(hCgame, bDivide, "xxxxxx", sizeof(bDivide));
    if (!pDivide)
        return LogWarn("Fov: look speed not found, it rises past 16:9");

    injector::WriteMemory(pDivide + 2, &fLookDivisor, true);
}

static void HookCgame()
{
    const auto hCgame = GetModuleHandleW(CgameDll());
    if (!hCgame)
        return;

    nCgameBase = reinterpret_cast<uintptr_t>(hCgame);

    auto* pCalcFov = FindInModule(hCgame, g.CalcFov);
    auto* pSubmit = FindInModule(hCgame, g.SubmitWeapon);

    if (!pCalcFov || !pSubmit)
        return LogWarn("Fov: cgame signatures not found, CG_CalcFov {}, view weapon {}",
            static_cast<void*>(pCalcFov), static_cast<void*>(pSubmit));

    // The cvar address is the operand of the fld after push ecx.
    pFovCvar = *reinterpret_cast<float**>(pCalcFov + 3);
    CalcFov = reinterpret_cast<float(__cdecl*)()>(pCalcFov);
    PatchLookSpeed(hCgame);

    pCalcFovHook = new SafetyHookInline(safetyhook::create_inline(pCalcFov, CalcFov_Hook));
    pSubmitHook = new SafetyHookMid(safetyhook::create_mid(pSubmit, SubmitWeapon_Hook));

    LogInfo("Fov: {:g} gameplay, {:g} viewmodel, CG_CalcFov {} cvar {} weapon {}, hooks {} {}",
        fFieldOfView, fViewmodelFieldOfView, static_cast<void*>(pCalcFov), static_cast<void*>(pFovCvar),
        static_cast<void*>(pSubmit), pCalcFovHook->enabled(), pSubmitHook->enabled());
}

class FieldOfView
{
public:
    FieldOfView()
    {
        PavlovFix::onInitEvent() += []()
        {
            if (IsMultiplayer())
                return LogInfo("Fov: multiplayer keeps the game's own, cg_fov is cheat protected there");

            BindFloat(fFieldOfView, PREF_FIELDOFVIEW);
            BindFloat(fViewmodelFieldOfView, PREF_VIEWMODELFIELDOFVIEW);

            CallbackHandler::RegisterCallback(CgameDll(), HookCgame);
        };
    }
} FieldOfView;
