module;

#include <common.hxx>
#include <vector>

export module aimassist;

import common;
import settings;

// Call of Duty 2's console aim assist, rebuilt for this game. Four parts, all client side: the look
// slows down over a target, the view drifts with a moving one, aiming down the sight snaps to the
// nearest, and strafing is compensated for. The numbers are CoD2's shipped defaults.
namespace cgame
{
    constexpr size_t nRefdefFovX    = 0x10;
    constexpr size_t nRefdefFovY    = 0x14;
    constexpr size_t nRefdefOrigin  = 0x18;
    constexpr size_t nRefdefAxis    = 0x24;

    constexpr size_t nPsVelocity    = 0x20;
}

namespace engine
{
    constexpr int32_t nBoxTrace = 0x27;
    constexpr int32_t nMaskSolid = 1;
}

// Single player runs the server in the same process, so the only place that knows who is on which
// side is readable here. Live AI keep a sentient record; it is freed the moment they die, and the
// pool is 36 slots, so walking it beats scanning two thousand entities.
namespace game
{
    constexpr size_t nEntityType   = 0x000;
    constexpr size_t nEntityNumber = 0x006;

    constexpr size_t nSentientEntity = 0x00;
    constexpr size_t nSentientTeam   = 0x04;
    constexpr int32_t nSentientCount = 36;

    constexpr uint8_t nTypeActor = 11;

    // Actor_UpdateEyeInformation writes the BIP01 HEAD position here every frame, so it follows the
    // stance. The collision box never does, it stays 0 to 72 standing, crouched or prone.
    constexpr size_t nActorEye = 0x1A8;
    constexpr float fEyeToChest = 12.0f;
    constexpr float fEyeMin = 4.0f;
    constexpr float fEyeMax = 80.0f;
    constexpr float fChestFallback = 40.0f;

    // Axis and allies are hostile to each other, neutral to nobody, which is the table the AI's own
    // enemy search uses.
    constexpr int32_t aEnemyOf[] = { 0, 2, 1, 0, 0 };
}

// Everything United Offensive moved. Its gentity is eight bytes bigger than the base game's, so
// most of the entity fields shift, and its globals sit at their own addresses.
struct Offsets
{
    uintptr_t nRefdef;
    uintptr_t nPlayerState;
    size_t nPsAds;

    // CL_CgameSystemCalls takes one pointer to an argument array. The pointer cgame itself holds
    // goes through the vm wrapper instead, which needs a vm to be running and faults without one.
    uintptr_t nSystemCalls;

    uintptr_t nEntities;
    uintptr_t nSentientPool;
    size_t nEntityOrigin;
    size_t nEntityActor;
    size_t nEntitySentient;
    size_t nEntityInuse;
    size_t nEntityTakeDamage;
    size_t nEntityHealth;
    size_t nSentientStride;
    size_t nSentientAlloc;
};

static constexpr Offsets BaseGame =
{
    0x00125724, 0x0011E0B4, 0xA8,
    0x00401A50,
    0x0012FA80, 0x002DB238, 0x0E0, 0x108, 0x10C, 0x118, 0x129, 0x1D8, 0x60, 0x5C,
};

static constexpr Offsets UnitedOffensive =
{
    0x00275EB0, 0x0026D9E4, 0xD0,
    0x00401B80,
    0x001549C0, 0x00107F18, 0x0E4, 0x10C, 0x110, 0x11C, 0x12D, 0x1E0, 0x64, 0x60,
};

static const Offsets* pOffsets = &BaseGame;

// CoD2 defaults, in 640x480 virtual pixels for the regions and degrees per second elsewhere.
static constexpr float fSlowdownWidth = 120.0f;
static constexpr float fSlowdownHeight = 90.0f;
static constexpr float fSlowdownPitch = 0.5f;
static constexpr float fSlowdownYawHip = 0.4f;
static constexpr float fSlowdownYawAds = 0.5f;
static constexpr float fSlowdownLerp = 20.0f;

static constexpr float fLockonWidth = 120.0f;
static constexpr float fLockonHeight = 90.0f;
static constexpr float fLockonStrength = 0.6f;
static constexpr float fLockonDeflection = 0.05f;

static constexpr float fAutoAimWidth = 160.0f;
static constexpr float fAutoAimHeight = 120.0f;
static constexpr float fAutoAimLerp = 40.0f;
static constexpr float fAutoAimDone = 0.1f;

static constexpr float fStrafeWidth = 120.0f;
static constexpr float fStrafeHeight = 90.0f;
static constexpr float fStrafeStrength = 0.5f;
static constexpr float fVelocityLerp = 8.0f;

static constexpr float fRange = 2500.0f;
static constexpr float fCrosshairRegion = 8.0f;
static constexpr float fPi = 3.14159265f;

export struct AimAssist
{
    float fPitchScale = 1.0f;
    float fYawScale = 1.0f;
    float fYawAdjust = 0.0f;   // degrees per second
    float fPitchSnap = 0.0f;   // degrees this frame
    float fYawSnap = 0.0f;
};

static AimAssist Result;
static bool bAimAssist = true;

using fnSystemCalls = int32_t(__cdecl*)(int32_t*);

struct Vec3 { float x, y, z; };

static Vec3 Sub(const Vec3& a, const Vec3& b) { return { a.x - b.x, a.y - b.y, a.z - b.z }; }
static float Dot(const Vec3& a, const Vec3& b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
static float Length(const Vec3& a) { return std::sqrt(Dot(a, a)); }

struct Target
{
    int32_t nEntity;
    Vec3 vPosition;
    float fDistance;
    float fTanX, fTanY;
    float fOffset;
};

static uintptr_t CgameBase()
{
    return reinterpret_cast<uintptr_t>(GetModuleHandleW(CgameDll()));
}

// World only trace. Fraction lands at the front of trace_t.
static bool IsVisible(const Vec3& vStart, const Vec3& vEnd)
{
    float aTrace[12]{};
    Vec3 vZero{};

    const int32_t aArgs[] =
    {
        engine::nBoxTrace,
        reinterpret_cast<int32_t>(aTrace),
        reinterpret_cast<int32_t>(&vStart),
        reinterpret_cast<int32_t>(&vEnd),
        reinterpret_cast<int32_t>(&vZero),
        reinterpret_cast<int32_t>(&vZero),
        0,
        engine::nMaskSolid,
    };

    reinterpret_cast<fnSystemCalls>(pOffsets->nSystemCalls)(const_cast<int32_t*>(aArgs));
    return aTrace[0] > 0.99f;
}

static bool InRegion(const Target& target, float fWidth, float fHeight, float fTanHalfX, float fTanHalfY)
{
    return std::fabs(target.fTanX) <= fWidth / 640.0f * fTanHalfX &&
           std::fabs(target.fTanY) <= fHeight / 480.0f * fTanHalfY;
}

static std::vector<Target> Targets;
static int32_t nSnapTarget = -1;
static bool bSnapUsed = false;
static int32_t nTrackedEntity = -1;
static Vec3 vTrackedPrevious{};
static Vec3 vTrackedVelocity{};

static void Update(float fDelta, float fYawDeflection, bool bSnapPressed)
{
    Result.fYawAdjust = Result.fPitchSnap = Result.fYawSnap = 0.0f;

    const auto nBase = CgameBase();
    if (!bAimAssist || !nBase || fDelta <= 0.0f)
    {
        Result.fPitchScale = Result.fYawScale = 1.0f;
        nSnapTarget = -1;
        return;
    }

    const auto nGame = reinterpret_cast<uintptr_t>(GetModuleHandleW(GameDll()));
    const auto nRefdef = nBase + pOffsets->nRefdef;
    const auto nPlayer = nBase + pOffsets->nPlayerState;

    if (!nGame)
        return;

    const auto nEntities = nGame + pOffsets->nEntities;
    const auto pPlayerSentient = *reinterpret_cast<uint8_t**>(nEntities + pOffsets->nEntitySentient);
    if (!pPlayerSentient)
        return;

    const auto nPlayerTeam = *reinterpret_cast<int32_t*>(pPlayerSentient + game::nSentientTeam);
    if (nPlayerTeam < 0 || nPlayerTeam >= static_cast<int32_t>(std::size(game::aEnemyOf)))
        return;

    const auto nEnemyTeam = game::aEnemyOf[nPlayerTeam];
    if (!nEnemyTeam)
        return;

    const auto vOrigin = *reinterpret_cast<Vec3*>(nRefdef + cgame::nRefdefOrigin);
    const auto pAxis = reinterpret_cast<Vec3*>(nRefdef + cgame::nRefdefAxis);
    const auto vForward = pAxis[0];
    const auto vLeft = pAxis[1];
    const auto vUp = pAxis[2];

    const auto fTanHalfX = std::tan(*reinterpret_cast<float*>(nRefdef + cgame::nRefdefFovX) * 0.5f * fPi / 180.0f);
    const auto fTanHalfY = std::tan(*reinterpret_cast<float*>(nRefdef + cgame::nRefdefFovY) * 0.5f * fPi / 180.0f);
    const auto fAds = std::clamp(*reinterpret_cast<float*>(nPlayer + pOffsets->nPsAds), 0.0f, 1.0f);

    const auto pPool = *reinterpret_cast<uint8_t**>(nGame + pOffsets->nSentientPool);
    if (!pPool)
        return;

    Targets.clear();

    for (int32_t i = 0; i < game::nSentientCount; i++)
    {
        const auto pSentient = pPool + i * pOffsets->nSentientStride;

        if (*reinterpret_cast<int32_t*>(pSentient + pOffsets->nSentientAlloc) < 0)
            continue;
        if (*reinterpret_cast<int32_t*>(pSentient + game::nSentientTeam) != nEnemyTeam)
            continue;

        const auto pEntity = *reinterpret_cast<uint8_t**>(pSentient + game::nSentientEntity);
        if (!pEntity || pEntity == reinterpret_cast<uint8_t*>(nEntities))
            continue;

        if (!*reinterpret_cast<uint8_t*>(pEntity + pOffsets->nEntityInuse) ||
            !*reinterpret_cast<uint8_t*>(pEntity + pOffsets->nEntityTakeDamage) ||
            *reinterpret_cast<uint8_t*>(pEntity + game::nEntityType) != game::nTypeActor ||
            *reinterpret_cast<int32_t*>(pEntity + pOffsets->nEntityHealth) <= 0)
            continue;

        auto vPosition = *reinterpret_cast<Vec3*>(pEntity + pOffsets->nEntityOrigin);
        const auto pActor = *reinterpret_cast<uint8_t**>(pEntity + pOffsets->nEntityActor);
        const auto fEyeZ = pActor ? reinterpret_cast<Vec3*>(pActor + game::nActorEye)->z - vPosition.z : 0.0f;

        // Chest is a fixed drop below the head. The floor keeps prone out of the ground, and anything
        // outside the plausible range means the eye was never filled in for this one.
        vPosition.z += fEyeZ > game::fEyeMin && fEyeZ < game::fEyeMax
            ? (std::max)(fEyeZ - game::fEyeToChest, game::fEyeMin + 2.0f)
            : game::fChestFallback;

        const auto vDelta = Sub(vPosition, vOrigin);
        const auto fAhead = Dot(vDelta, vForward);
        if (fAhead <= 1.0f)
            continue;

        const auto fDistance = Length(vDelta);
        if (fDistance > fRange)
            continue;

        Target target{};
        target.nEntity = *reinterpret_cast<uint16_t*>(pEntity + game::nEntityNumber);
        target.vPosition = vPosition;
        target.fDistance = fDistance;
        target.fTanX = -Dot(vDelta, vLeft) / fAhead;
        target.fTanY = Dot(vDelta, vUp) / fAhead;
        target.fOffset = std::sqrt(target.fTanX * target.fTanX + target.fTanY * target.fTanY);

        Targets.push_back(target);
    }

    std::sort(Targets.begin(), Targets.end(), [](const Target& a, const Target& b) { return a.fOffset < b.fOffset; });

    const Target* pBest = nullptr;
    for (const auto& target : Targets)
    {
        if (IsVisible(vOrigin, target.vPosition))
        {
            pBest = &target;
            break;
        }
    }

    // Velocity comes from the target's own movement between frames, which is what the drift uses.
    if (pBest && pBest->nEntity == nTrackedEntity)
    {
        // The server moves the target in steps, so a raw per frame difference is mostly zero with a
        // spike on each update. Smoothed, or the drift stutters.
        const auto vStep = Sub(pBest->vPosition, vTrackedPrevious);
        const auto fBlend = (std::min)(fVelocityLerp * fDelta, 1.0f);

        vTrackedVelocity.x += (vStep.x / fDelta - vTrackedVelocity.x) * fBlend;
        vTrackedVelocity.y += (vStep.y / fDelta - vTrackedVelocity.y) * fBlend;
        vTrackedVelocity.z += (vStep.z / fDelta - vTrackedVelocity.z) * fBlend;
    }
    else
    {
        vTrackedVelocity = {};
    }

    nTrackedEntity = pBest ? pBest->nEntity : -1;
    vTrackedPrevious = pBest ? pBest->vPosition : Vec3{};

    const Vec3 vRight{ -vLeft.x, -vLeft.y, -vLeft.z };

    // Slowdown, eased toward its target so the edge of the region is not a step.
    const auto bSlow = pBest && InRegion(*pBest, fSlowdownWidth, fSlowdownHeight, fTanHalfX, fTanHalfY);
    const auto fWantPitch = bSlow ? fSlowdownPitch : 1.0f;
    const auto fWantYaw = bSlow ? (fAds > 0.5f ? fSlowdownYawAds : fSlowdownYawHip) : 1.0f;

    const auto Ease = [fDelta](float fCurrent, float fWanted)
    {
        const auto fStep = fSlowdownLerp * fDelta * (fWanted - fCurrent);
        return std::fabs(fWanted - fCurrent) > 0.001f ? fCurrent + fStep : fWanted;
    };

    Result.fPitchScale = Ease(Result.fPitchScale, fWantPitch);
    Result.fYawScale = Ease(Result.fYawScale, fWantYaw);

    // Drift with a moving target, and cancel the drift the player's own strafing causes. Yaw counts up
    // to the left, which is why the target term is subtracted and the strafe term added.
    if (pBest && pBest->fDistance > 1.0f)
    {
        // The drift is there to hold the crosshair on a moving target while the player is not turning.
        // Past the deflection threshold the player is aiming themselves and it gets out of the way.
        if (std::fabs(fYawDeflection) <= fLockonDeflection &&
            InRegion(*pBest, fLockonWidth, fLockonHeight, fTanHalfX, fTanHalfY))
        {
            Result.fYawAdjust -= fLockonStrength * (Dot(vTrackedVelocity, vRight) / (pBest->fDistance * fPi)) * 180.0f;
        }

        if (InRegion(*pBest, fStrafeWidth, fStrafeHeight, fTanHalfX, fTanHalfY))
        {
            const auto vVelocity = *reinterpret_cast<Vec3*>(nPlayer + cgame::nPsVelocity);
            Result.fYawAdjust += fStrafeStrength * (Dot(vVelocity, vRight) / (pBest->fDistance * fPi)) * 180.0f;
        }
    }

    // One target per press. Without the latch the snap reacquires the moment the first one dies or
    // the shot pushes the crosshair off, and the view jumps to whoever is nearest next.
    if (!bSnapPressed)
    {
        nSnapTarget = -1;
        bSnapUsed = false;
    }
    else if (!bSnapUsed && pBest && pBest->fOffset > fCrosshairRegion / 640.0f * fTanHalfX &&
             InRegion(*pBest, fAutoAimWidth, fAutoAimHeight, fTanHalfX, fTanHalfY))
    {
        nSnapTarget = pBest->nEntity;
        bSnapUsed = true;
    }

    if (nSnapTarget == -1)
        return;

    for (const auto& target : Targets)
    {
        if (target.nEntity != nSnapTarget)
            continue;

        const auto fYawWanted = std::atan(target.fTanX) * 180.0f / fPi;
        const auto fPitchWanted = -std::atan(target.fTanY) * 180.0f / fPi;
        const auto fLerp = (std::min)(fAutoAimLerp * fDelta, 1.0f);

        Result.fYawSnap = -fYawWanted * fLerp;
        Result.fPitchSnap = fPitchWanted * fLerp;

        if (std::fabs(fYawWanted) < fAutoAimDone && std::fabs(fPitchWanted) < fAutoAimDone)
            nSnapTarget = -1;

        return;
    }

    nSnapTarget = -1;
}

export const AimAssist& AimAssistFrame(float fDelta, float fYawDeflection, bool bSnapPressed)
{
    Update(fDelta, fYawDeflection, bSnapPressed);
    return Result;
}

class AimAssistSetting
{
public:
    AimAssistSetting()
    {
        PavlovFix::onInitEvent() += []()
        {
            BindBool(bAimAssist, PREF_AIMASSIST);
            pOffsets = &ForGame(BaseGame, UnitedOffensive);
        };
    }
} AimAssistSetting;
