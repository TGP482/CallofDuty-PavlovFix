module;

#include <common.hxx>

export module cinematics;

import common;
import logging;

// SCR_DrawScreenField blacks out the screen above 4:3 in every state but in game, and RE_StretchRaw
// draws the video before that queued quad, so it lands on top. Quake 3 skips cinematics too:
// CMP EAX,2 becomes SHR EAX,1 / DEC EAX, so states 2 and 3 both take the JZ. Multiplayer is in game
// at 6 and plays videos at 7, which takes the ADD ESP,4 ahead as well: POP ECX, AND AL,FE, CMP AL,6.
struct GameAddresses
{
    uintptr_t nSideClear;
    uint8_t bCheck[6];
    uint8_t bPatch[6];
    size_t nPatchSize;
};

static constexpr GameAddresses kBase{ 0x0041041F, { 0x83, 0xF8, 0x02, 0x74, 0x63, 0x8B }, { 0xD1, 0xE8, 0x48 }, 3 };
static constexpr GameAddresses kUO{ 0x00411602, { 0x83, 0xF8, 0x02, 0x0F, 0x84, 0x81 }, { 0xD1, 0xE8, 0x48 }, 3 };
static constexpr GameAddresses kBaseMP
{
    0x004188DF, { 0x83, 0xC4, 0x04, 0x83, 0xF8, 0x06 }, { 0x59, 0x24, 0xFE, 0x3C, 0x06, 0x90 }, 6
};
static constexpr GameAddresses kUOMP
{
    0x00419D8F, { 0x83, 0xC4, 0x04, 0x83, 0xF8, 0x06 }, { 0x59, 0x24, 0xFE, 0x3C, 0x06, 0x90 }, 6
};

static const auto& g = ForGame(kBase, kUO, kBaseMP, kUOMP);

// The RoQ player keeps the last video's target frame. It is only worked out again if the clock ticks while
// the header loads, so on a fast PC the next video races to that frame and ends at once.
namespace roq
{
    struct Addresses
    {
        uintptr_t nInit;            // RoQ_init setting the read position, the video's offset in ECX
        uint8_t bInit[6];
        uintptr_t nTargetFrame;
    };

    constexpr Addresses kBase{ 0x00406E2B, { 0xC7, 0x81, 0xF8, 0xA5, 0x86, 0x00 }, 0x0086A5F4 };
    constexpr Addresses kUO{ 0x004075A9, { 0xC7, 0x81, 0xA8, 0x76, 0x87, 0x00 }, 0x008776A4 };
    constexpr Addresses kBaseMP{ 0x0040792B, { 0xC7, 0x81, 0xA8, 0x92, 0x8B, 0x00 }, 0x008B92A4 };
    constexpr Addresses kUOMP{ 0x00407F69, { 0xC7, 0x81, 0x48, 0xB6, 0x8C, 0x00 }, 0x008CB644 };

    const auto& g = ForGame(kBase, kUO, kBaseMP, kUOMP);
}

static SafetyHookMid RoqInitHook{};

static void RoqInit_Hook(SafetyHookContext& ctx)
{
    *reinterpret_cast<int32_t*>(roq::g.nTargetFrame + ctx.ecx) = 0;
}

static void HookRoqInit()
{
    if (WaitForCode(roq::g.nInit, roq::g.bInit))
        RoqInitHook = safetyhook::create_mid(roq::g.nInit, RoqInit_Hook);
}

// United Offensive's videos are Bink and play at full volume: the exe never calls BinkSetVolume. The
// menu's volume is set as each video starts. Single player only.
namespace bink
{
    constexpr uintptr_t nSoundOn = 0x00408051;      // the BinkSetSoundOnOff call, the video in EDX
    constexpr uintptr_t nVolumeCvar = 0x04801D14;   // mss_volume
    constexpr size_t nCvarValue = 0x1C;
    constexpr float fFullVolume = 32768.0f;

    constexpr uint8_t bSoundOn[] = { 0x51, 0x52, 0xFF, 0x15, 0x3C, 0xF3, 0x53, 0x00 };

    // Later dlls take a track id ahead of the volume.
    using fnSetVolume = void(__stdcall*)(void* pVideo, int32_t nVolume);
    using fnSetTrackVolume = void(__stdcall*)(void* pVideo, uint32_t nTrack, int32_t nVolume);
}

static SafetyHookMid VideoStartHook{};

static void VideoStart_Hook(SafetyHookContext& ctx)
{
    const auto nCvar = *reinterpret_cast<uintptr_t*>(bink::nVolumeCvar);
    if (!nCvar)
        return;

    const auto fVolume = std::clamp(*reinterpret_cast<float*>(nCvar + bink::nCvarValue), 0.0f, 1.0f);
    const auto nVolume = static_cast<int32_t>(fVolume * bink::fFullVolume);

    const auto hBink = GetModuleHandleW(L"binkw32.dll");
    auto* pVideo = reinterpret_cast<void*>(ctx.edx);

    if (const auto pSetTrack = GetProcAddress(hBink, "_BinkSetVolume@12"))
        reinterpret_cast<bink::fnSetTrackVolume>(pSetTrack)(pVideo, 0, nVolume);
    else if (const auto pSet = GetProcAddress(hBink, "_BinkSetVolume@8"))
        reinterpret_cast<bink::fnSetVolume>(pSet)(pVideo, nVolume);
    else
        LogWarn("Cinematics: no BinkSetVolume in binkw32.dll");
}

static void HookVideoStart()
{
    if (WaitForCode(bink::nSoundOn, bink::bSoundOn))
        VideoStartHook = safetyhook::create_mid(bink::nSoundOn, VideoStart_Hook);
}

static void PatchSideClear()
{
    if (WaitForCode(g.nSideClear, g.bCheck))
        injector::WriteMemoryRaw(g.nSideClear, (void*)g.bPatch, g.nPatchSize, true);
}

class Cinematics
{
public:
    Cinematics()
    {
        PavlovFix::onInitEvent() += []()
        {
            std::thread(PatchSideClear).detach();
            std::thread(HookRoqInit).detach();
            if (IsUnitedOffensive() && !IsMultiplayer())
                std::thread(HookVideoStart).detach();
        };
    }
} Cinematics;
