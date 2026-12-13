module;

#include <common.hxx>
#include <cstring>
#include <malloc.h>

export module screenshot;

import common;
import logging;

// The screenshot, levelshot and savegame shot paths read the whole frame into the temp hunk, which
// has about 18 MB spare. A 4K frame is 33 MB and the jpeg encoder takes as much again, so every
// alloc and free in those paths goes to the heap instead. The blur capture texture built at renderer
// init is the same story: it rounds the frame up to a power of two, 256 MB at 8K.
// call [ri.Hunk_AllocateTempMemory], call [ri.Hunk_FreeTempMemory]
struct GameAddresses
{
    uintptr_t aAllocCalls[8];
    uintptr_t aFreeCalls[8];
    uint8_t bAllocCall[6];
    uint8_t bFreeCall[6];
};

static constexpr GameAddresses kBase
{
    { 0x004A56F9, 0x004A5801, 0x004A5953, 0x004A5960, 0x004A5CB3, 0x004A5CE5, 0x004E290D, 0x004E5734 },
    { 0x004A57E0, 0x004A587F, 0x004A5C24, 0x004A5C2B, 0x004A5F07, 0x004A5F0E, 0x004E2AF0, 0x004E579A },
    { 0xFF, 0x15, 0x10, 0x96, 0x54, 0x01 },
    { 0xFF, 0x15, 0x1C, 0x96, 0x54, 0x01 },
};

static constexpr GameAddresses kUO
{
    { 0x004AA3F9, 0x004AA511, 0x004AA66C, 0x004AA67D, 0x004AA93B, 0x004AA987, 0x004D2FE6, 0x004D5E01 },
    { 0x004AA4F0, 0x004AA5A5, 0x004AA8BA, 0x004AA8C5, 0x004AAB37, 0x004AAB42, 0x004D3161, 0x004D5E67 },
    { 0xFF, 0x15, 0x70, 0xCC, 0x7B, 0x04 },
    { 0xFF, 0x15, 0x7C, 0xCC, 0x7B, 0x04 },
};

static constexpr GameAddresses kBaseMP
{
    { 0x004BBE49, 0x004BBF61, 0x004BC0C3, 0x004BC0D0, 0x004BC433, 0x004BC47B, 0x0050DF4D, 0x00510D74 },
    { 0x004BBF40, 0x004BBFF5, 0x004BC3A4, 0x004BC3AB, 0x004BC697, 0x004BC69E, 0x0050E130, 0x00510DDA },
    { 0xFF, 0x15, 0x10, 0x0B, 0x9B, 0x01 },
    { 0xFF, 0x15, 0x1C, 0x0B, 0x9B, 0x01 },
};

static constexpr GameAddresses kUOMP
{
    { 0x004C1819, 0x004C1931, 0x004C1A8C, 0x004C1A9D, 0x004C1D5B, 0x004C1DA7, 0x005075A6, 0x0050A3C1 },
    { 0x004C1910, 0x004C19C5, 0x004C1CDA, 0x004C1CE5, 0x004C1F57, 0x004C1F62, 0x00507721, 0x0050A427 },
    { 0xFF, 0x15, 0x10, 0x8C, 0x89, 0x04 },
    { 0xFF, 0x15, 0x1C, 0x8C, 0x89, 0x04 },
};

static const auto& g = ForGame(kBase, kUO, kBaseMP, kUOMP);

static void* __cdecl FrameAlloc(int32_t nSize)
{
    return _aligned_malloc(nSize, 16);
}

static void __cdecl FrameFree(void* pBlock)
{
    _aligned_free(pBlock);
}

static bool AllMatch(const uintptr_t* pCalls, size_t nCount, const uint8_t* pBytes)
{
    for (size_t i = 0; i < nCount; ++i)
        if (!Matches(pCalls[i], pBytes, 6))
            return false;
    return true;
}

static void Redirect(uintptr_t nCall, void* pTarget)
{
    uint8_t bCode[6] = { 0xE8, 0, 0, 0, 0, 0x90 };
    const auto nRel = reinterpret_cast<intptr_t>(pTarget) - static_cast<intptr_t>(nCall + 5);
    std::memcpy(bCode + 1, &nRel, 4);
    injector::WriteMemoryRaw(nCall, bCode, sizeof(bCode), true);
}

static void Install()
{
    // Allocs and frees move together or not at all, a heap block handed to the hunk free is fatal.
    const auto Ready = []()
    {
        return AllMatch(g.aAllocCalls, std::size(g.aAllocCalls), g.bAllocCall) &&
            AllMatch(g.aFreeCalls, std::size(g.aFreeCalls), g.bFreeCall);
    };
    if (!WaitUntil(Ready))
        return LogWarn("Screenshot: temp hunk call sites not found, left as is");

    for (const auto nCall : g.aAllocCalls)
        Redirect(nCall, reinterpret_cast<void*>(&FrameAlloc));
    for (const auto nCall : g.aFreeCalls)
        Redirect(nCall, reinterpret_cast<void*>(&FrameFree));

    LogInfo("Screenshot: {} frame buffers moved from the temp hunk to the heap", std::size(g.aAllocCalls));
}

class Screenshot
{
public:
    Screenshot()
    {
        PavlovFix::onInitEvent() += []() { std::thread(Install).detach(); };
    }
} Screenshot;
