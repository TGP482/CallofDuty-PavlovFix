module;

#include <common.hxx>
#include <atomic>
#include <cstring>

export module maxfps;

import common;
import logging;
import settings;

// com_maxfps cvar, +20h integer. Com_Frame waits whole milliseconds (144 gives 166), so it is zeroed and QPC limits instead.
static constexpr uintptr_t nComMaxFps = 0x014E55C8;
static constexpr size_t nCvarInteger = 0x20;

// WinMain's call into Com_Frame.
static constexpr uintptr_t nComFrameCall = 0x00452F06;
static constexpr uint8_t ComFrameCallBytes[] = { 0xE8, 0x85, 0xD7, 0xFD, 0xFF };

enum MaxFrameRateSetting
{
    MAXFPS_UNLOCKED = 0,
    MAXFPS_DISPLAY = 1,
};

using fnComFrame = void(__cdecl*)();

static fnComFrame ComFrame{};
static std::atomic<int32_t> nSetting{};
static std::atomic<bool> bDirty{ true };
static int64_t nPeriod = 0;
static int64_t nDeadline = 0;
static LARGE_INTEGER nFreq{};
static HANDLE hTimer{};

static int32_t DisplayRefreshRate()
{
    DEVMODEW mode{};
    mode.dmSize = sizeof(mode);

    // 0 and 1 mean the driver default.
    if (!EnumDisplaySettingsW(nullptr, ENUM_CURRENT_SETTINGS, &mode) || mode.dmDisplayFrequency <= 1)
        return 60;

    return static_cast<int32_t>(mode.dmDisplayFrequency);
}

static void Resolve()
{
    const int32_t nFps = nSetting == MAXFPS_DISPLAY ? DisplayRefreshRate() : nSetting.load();
    nPeriod = nFps > 0 ? nFreq.QuadPart / nFps : 0;
    LogInfo("MaxFrameRate: {}", nFps > 0 ? std::to_string(nFps) : "unlocked");
}

static void WaitForDeadline()
{
    LARGE_INTEGER now{};
    QueryPerformanceCounter(&now);

    // A stall such as a load resyncs instead of racing to catch up.
    if (now.QuadPart - nDeadline > nPeriod)
        nDeadline = now.QuadPart;
    nDeadline += nPeriod;

    for (;;)
    {
        QueryPerformanceCounter(&now);
        const auto nLeft = nDeadline - now.QuadPart;
        if (nLeft <= 0)
            break;

        if (hTimer && nLeft > nFreq.QuadPart / 500)
        {
            LARGE_INTEGER due{};
            due.QuadPart = -((nLeft - nFreq.QuadPart / 500) * 10000000 / nFreq.QuadPart);
            SetWaitableTimer(hTimer, &due, 0, nullptr, nullptr, FALSE);
            WaitForSingleObject(hTimer, INFINITE);
        }
        else
            YieldProcessor();
    }
}

static void __cdecl ComFrame_Hook()
{
    if (bDirty.exchange(false))
        Resolve();

    if (nSetting != MAXFPS_UNLOCKED)
    {
        if (const auto pCvar = *reinterpret_cast<uint8_t**>(nComMaxFps))
            *reinterpret_cast<int32_t*>(pCvar + nCvarInteger) = 0;

        WaitForDeadline();
    }

    ComFrame();
}

static void HookComFrame()
{
    const auto p = reinterpret_cast<uint8_t*>(nComFrameCall);
    for (int32_t i = 0; i < 3000 && memcmp(p, ComFrameCallBytes, sizeof(ComFrameCallBytes)) != 0; ++i)
        Sleep(5);

    if (memcmp(p, ComFrameCallBytes, sizeof(ComFrameCallBytes)) != 0)
        return LogWarn("MaxFrameRate: Com_Frame call not found, limiter off");

    ComFrame = reinterpret_cast<fnComFrame>(injector::GetBranchDestination(p).as_int());
    injector::MakeCALL(p, ComFrame_Hook, true);
}

class MaxFrameRate
{
public:
    MaxFrameRate()
    {
        PavlovFix::onInitEvent() += []()
        {
            QueryPerformanceFrequency(&nFreq);
            hTimer = CreateWaitableTimerExW(nullptr, nullptr, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION, TIMER_ALL_ACCESS);

            ApplyAndWatch([]()
            {
                nSetting = PavlovFixSettings.GetInt(PREF_MAXFRAMERATE);
                bDirty = true;
            });

            std::thread(HookComFrame).detach();
        };
    }
} MaxFrameRate;
