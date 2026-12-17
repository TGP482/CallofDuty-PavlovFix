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
            if (IsUnitedOffensive() && !IsMultiplayer())
                std::thread(HookVideoStart).detach();
        };
    }
} Cinematics;
