module;

#include <common.hxx>

#pragma comment(lib, "opengl32.lib")
#pragma comment(lib, "gdi32.lib")

export module msaa;

import common;
import settings;

static constexpr int32_t nDrawToWindow  = 0x2001;
static constexpr int32_t nSupportOpenGL = 0x2010;
static constexpr int32_t nDoubleBuffer  = 0x2011;
static constexpr int32_t nPixelType     = 0x2013;
static constexpr int32_t nColorBits     = 0x2014;
static constexpr int32_t nDepthBits     = 0x2022;
static constexpr int32_t nStencilBits   = 0x2023;
static constexpr int32_t nTypeRGBA      = 0x202B;
static constexpr int32_t nSampleBuffers = 0x2041;
static constexpr int32_t nSampleCount   = 0x2042;

namespace ui
{
    struct Addresses
    {
        uintptr_t nItemParseCvarFloatList;
        uintptr_t nCmdExecuteText;
    };

    constexpr Addresses kBase{ 0x16790, 0x17FF0 };
    constexpr Addresses kUO  { 0x16DE0, 0x186D0 };

    constexpr int32_t nExecAppend = 2;
}

static const auto& g = ForGame(ui::kBase, ui::kUO);

using fnChoosePixelFormatARB = BOOL(WINAPI*)(HDC, const int32_t*, const FLOAT*, UINT, int32_t*, UINT*);
using fnCmdExecuteText = void(__cdecl*)(int32_t, const char*);

static SafetyHookInline GdiSetPixelFormatHook{};
static SafetyHookInline WglSetPixelFormatHook{};
static SafetyHookInline* pItemParseHook{};

static uintptr_t nExecuteText = 0;
static uint32_t nMSAA = 0;
static bool bBusy = false;

// wglChoosePixelFormatARB is an extension entry point, so it needs a context of its own to be asked for.
static fnChoosePixelFormatARB ChooseARB()
{
    static fnChoosePixelFormatARB fnChoose = nullptr;
    static bool bTried = false;
    if (bTried)
        return fnChoose;
    bTried = true;

    WNDCLASSW wc{};
    wc.lpfnWndProc = DefWindowProcW;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.lpszClassName = L"PavlovFixMSAA";
    RegisterClassW(&wc);

    const auto hWnd = CreateWindowExW(0, wc.lpszClassName, L"", WS_POPUP, 0, 0, 1, 1, nullptr, nullptr, wc.hInstance, nullptr);
    const auto hDC = hWnd ? GetDC(hWnd) : nullptr;
    if (!hDC)
        return nullptr;

    PIXELFORMATDESCRIPTOR pfd{};
    pfd.nSize = sizeof(pfd);
    pfd.nVersion = 1;
    pfd.dwFlags = PFD_DRAW_TO_WINDOW | PFD_SUPPORT_OPENGL | PFD_DOUBLEBUFFER;
    pfd.iPixelType = PFD_TYPE_RGBA;
    pfd.cColorBits = 32;
    pfd.cDepthBits = 24;

    const auto hPrevRC = wglGetCurrentContext();
    const auto hPrevDC = wglGetCurrentDC();

    if (SetPixelFormat(hDC, ChoosePixelFormat(hDC, &pfd), &pfd))
    {
        if (const auto hRC = wglCreateContext(hDC))
        {
            if (wglMakeCurrent(hDC, hRC))
                fnChoose = reinterpret_cast<fnChoosePixelFormatARB>(wglGetProcAddress("wglChoosePixelFormatARB"));

            wglMakeCurrent(hPrevDC, hPrevRC);
            wglDeleteContext(hRC);
        }
    }

    ReleaseDC(hWnd, hDC);
    DestroyWindow(hWnd);
    return fnChoose;
}

// Same buffer layout the engine asked for, plus samples; steps down when the device cannot match.
static int32_t PickFormat(HDC hDC, const PIXELFORMATDESCRIPTOR* pfd)
{
    const auto fnChoose = ChooseARB();
    if (!fnChoose)
        return 0;

    for (uint32_t nWanted = nMSAA; nWanted >= 2; nWanted /= 2)
    {
        const int32_t nAttribs[] = {
            nDrawToWindow,  1,
            nSupportOpenGL, 1,
            nDoubleBuffer,  1,
            nPixelType,     nTypeRGBA,
            nColorBits,     pfd->cColorBits,
            nDepthBits,     pfd->cDepthBits,
            nStencilBits,   pfd->cStencilBits,
            nSampleBuffers, 1,
            nSampleCount,   static_cast<int32_t>(nWanted),
            0
        };

        int32_t nFormat = 0;
        UINT nFound = 0;
        if (fnChoose(hDC, nAttribs, nullptr, 1, &nFormat, &nFound) && nFound)
            return nFormat;
    }

    return 0;
}

static int32_t Substitute(HDC hDC, int32_t nFormat, const PIXELFORMATDESCRIPTOR* pfd)
{
    if (bBusy || nMSAA < 2 || !pfd)
        return nFormat;

    bBusy = true;
    const auto nNew = PickFormat(hDC, pfd);
    bBusy = false;

    return nNew ? nNew : nFormat;
}

static BOOL WINAPI GdiSetPixelFormat_Hook(HDC hDC, int32_t nFormat, const PIXELFORMATDESCRIPTOR* pfd)
{
    return GdiSetPixelFormatHook.stdcall<BOOL>(hDC, Substitute(hDC, nFormat, pfd), pfd);
}

static BOOL WINAPI WglSetPixelFormat_Hook(HDC hDC, int32_t nFormat, const PIXELFORMATDESCRIPTOR* pfd)
{
    return WglSetPixelFormatHook.stdcall<BOOL>(hDC, Substitute(hDC, nFormat, pfd), pfd);
}

// The asi loads after the renderer, so the window already has its format and only vid_restart rebuilds
// it through the hooks above. Runs whatever the setting is, so the launch state is the same either way.
// Cmd_ExecuteText is a vm trap, valid only inside a ui call, and menu parsing is the first one at boot.
// The hook object is leaked on purpose, the image it patched is gone.
static void __cdecl ItemParseCvarFloatList_Hook(void* pItem)
{
    pItemParseHook->ccall<void>(pItem);

    static bool bDone = false;
    if (bDone)
        return;
    bDone = true;

    reinterpret_cast<fnCmdExecuteText>(nExecuteText)(ui::nExecAppend, "vid_restart\n");
}

static void WaitForUI()
{
    for (int32_t i = 0; i < 1200 && !GetModuleHandleW(UiDll()); ++i)
        Sleep(20);

    const auto nBase = reinterpret_cast<uintptr_t>(GetModuleHandleW(UiDll()));
    if (!nBase)
        return;

    nExecuteText = nBase + g.nCmdExecuteText;
    pItemParseHook = new SafetyHookInline(safetyhook::create_inline(reinterpret_cast<void*>(nBase + g.nItemParseCvarFloatList), ItemParseCvarFloatList_Hook));
}

class MSAA
{
public:
    MSAA()
    {
        PavlovFix::onInitEvent() += []()
        {
            // An internal resolution renders into a framebuffer object, where the samples go instead.
            ApplyAndWatch([]()
            {
                const auto bInternal = PavlovFixSettings.GetInt(PREF_INTERNALRESOLUTIONX) > 0 && PavlovFixSettings.GetInt(PREF_INTERNALRESOLUTIONY) > 0;
                nMSAA = bInternal ? 0 : PavlovFixSettings.GetInt(PREF_MSAA);
            });

            // Loaded here rather than through a module callback: that list holds one callback per module and aniso owns opengl32.
            const auto hOpenGL = LoadLibraryW(L"opengl32.dll");

            if (const auto p = hOpenGL ? GetProcAddress(hOpenGL, "wglSetPixelFormat") : nullptr)
                WglSetPixelFormatHook = safetyhook::create_inline(p, WglSetPixelFormat_Hook);
            if (const auto p = GetProcAddress(GetModuleHandleW(L"gdi32.dll"), "SetPixelFormat"))
                GdiSetPixelFormatHook = safetyhook::create_inline(p, GdiSetPixelFormat_Hook);

            std::thread(WaitForUI).detach();
        };
    }
} MSAA;
