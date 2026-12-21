module;

#include <common.hxx>
#include <gl/GL.h>
#include <atomic>
#include <cstring>

#pragma comment(lib, "opengl32.lib")

export module internalres;

import common;
import settings;
import logging;
import smaa;

// Everything the engine draws is sized from glConfig, so the internal size goes in there once the
// real window exists: the 3D pass, the 2D layer and the scissor rects all follow it. The frame then
// lands in a framebuffer object of that size and GLimp_EndFrame scales it out into the window.
namespace engine
{
    struct Addresses
    {
        // GLW_CreateWindow(hinstance, width, height, colorbits, fullscreen). The GL context is created
        // and made current inside it, so it returns 1 with one ready to build against. United Offensive
        // keeps fullscreen off the stack in single and multiplayer and takes it in EAX instead.
        uintptr_t nCreateWindow;
        uint8_t bCreateWindow[14];

        // GLimp_EndFrame, past the last draw and ahead of SwapBuffers.
        uintptr_t nEndFrame;
        uint8_t bEndFrame[8];

        // glConfig vidWidth, vidHeight, windowAspect.
        uintptr_t nVidWidth;
        uintptr_t nVidHeight;
        uintptr_t nWindowAspect;
    };

    constexpr Addresses kBase
    {
        0x004FD810, { 0xA1, 0xE0, 0x9C, 0x3F, 0x01, 0x83, 0xEC, 0x38, 0x53, 0x55, 0x56, 0x33, 0xF6, 0x3B },
        0x004FFB40, { 0xA1, 0xF8, 0x46, 0x53, 0x01, 0x8B, 0x48, 0x14 },
        0x015347C4, 0x015347C8, 0x015347CC,
    };

    constexpr Addresses kUO
    {
        0x00502EA0, { 0x83, 0xEC, 0x38, 0x53, 0x55, 0x56, 0x57, 0x8B, 0xF0, 0xA1, 0x8C, 0x08, 0x7C, 0x03 },
        0x00505090, { 0xA1, 0x38, 0xE0, 0x7B, 0x04, 0x8B, 0x48, 0x14 },
        0x047BE104, 0x047BE108, 0x047BE10C,
    };

    constexpr Addresses kBaseMP
    {
        0x004EEB00, { 0xA1, 0x80, 0x01, 0x46, 0x01, 0x83, 0xEC, 0x38, 0x53, 0x55, 0x56, 0x33, 0xF6, 0x3B },
        0x004F0E30, { 0xA1, 0xF8, 0xBB, 0x99, 0x01, 0x8B, 0x48, 0x14 },
        0x0199BCC4, 0x0199BCC8, 0x0199BCCC,
    };

    constexpr Addresses kUOMP
    {
        0x004F44C0, { 0x83, 0xEC, 0x38, 0x53, 0x55, 0x56, 0x57, 0x8B, 0xF0, 0xA1, 0xBC, 0xFE, 0x89, 0x03 },
        0x004F66C0, { 0xA1, 0xD8, 0x9F, 0x89, 0x04, 0x8B, 0x48, 0x14 },
        0x0489A0A4, 0x0489A0A8, 0x0489A0AC,
    };
}

static const auto& g = ForGame(engine::kBase, engine::kUO, engine::kBaseMP, engine::kUOMP);

static constexpr GLenum nFramebuffer         = 0x8D40;
static constexpr GLenum nReadFramebuffer     = 0x8CA8;
static constexpr GLenum nDrawFramebuffer     = 0x8CA9;
static constexpr GLenum nRenderbuffer        = 0x8D41;
static constexpr GLenum nColorAttachment0    = 0x8CE0;
static constexpr GLenum nDepthStencilAttach  = 0x821A;
static constexpr GLenum nDepth24Stencil8     = 0x88F0;
static constexpr GLenum nFramebufferComplete = 0x8CD5;
static constexpr GLenum nMaxSamples          = 0x8D57;
static constexpr GLenum nSampleBuffers       = 0x80A8;
static constexpr GLenum nRGBA8               = 0x8058;
static constexpr GLenum nFirstWindowBuffer   = 0x0400;
static constexpr GLenum nLastWindowBuffer    = 0x0408;

using fnGen          = void(APIENTRY*)(GLsizei, GLuint*);
using fnDelete       = void(APIENTRY*)(GLsizei, const GLuint*);
using fnBind         = void(APIENTRY*)(GLenum, GLuint);
using fnStorage      = void(APIENTRY*)(GLenum, GLenum, GLsizei, GLsizei);
using fnStorageMS    = void(APIENTRY*)(GLenum, GLsizei, GLenum, GLsizei, GLsizei);
using fnAttach       = void(APIENTRY*)(GLenum, GLenum, GLenum, GLuint);
using fnCheck        = GLenum(APIENTRY*)(GLenum);
using fnBlit         = void(APIENTRY*)(GLint, GLint, GLint, GLint, GLint, GLint, GLint, GLint, GLbitfield, GLenum);
using fnBuffer       = void(APIENTRY*)(GLenum);
using fnCreateWindow = int32_t(__cdecl*)(void*, int32_t, int32_t, int32_t, int32_t);
using fnEndFrame     = void(__cdecl*)();

static SafetyHookInline CreateWindowHook{};
static SafetyHookInline EndFrameHook{};
static SafetyHookInline DrawBufferHook{};
static SafetyHookInline ReadBufferHook{};
static SafetyHookInline ReadPixelsHook{};
static SafetyHookInline CopyTexSubImageHook{};

static fnGen glGenFramebuffers{};
static fnGen glGenRenderbuffers{};
static fnDelete glDeleteFramebuffers{};
static fnDelete glDeleteRenderbuffers{};
static fnBind glBindFramebuffer{};
static fnBind glBindRenderbuffer{};
static fnStorage glRenderbufferStorage{};
static fnStorageMS glRenderbufferStorageMultisample{};
static fnAttach glFramebufferRenderbuffer{};
static fnCheck glCheckFramebufferStatus{};
static fnBlit glBlitFramebuffer{};

static std::atomic<int32_t> nWantX{};
static std::atomic<int32_t> nWantY{};
static std::atomic<int32_t> nWantFilter{ 1 };
static std::atomic<int32_t> nWantSamples{};

static HGLRC hContext{};
static GLuint nFrame = 0;
static GLuint nColor = 0;
static GLuint nDepth = 0;
static GLuint nResolveFrame = 0;
static GLuint nResolveColor = 0;
static GLuint nResolveDepth = 0;
static int32_t nRenderX = 0;
static int32_t nRenderY = 0;
static int32_t nSamples = 0;
static bool bActive = false;
static bool bBound = false;

// The framebuffer the scene is being drawn into, for passes that run in the middle of it.
export GLuint SceneFramebuffer()
{
    return bBound ? nFrame : 0;
}

template<class T>
static T Get(const char* szName, const char* szAlt)
{
    const auto p = wglGetProcAddress(szName);
    return reinterpret_cast<T>(p ? p : wglGetProcAddress(szAlt));
}

static bool Load()
{
    glGenFramebuffers = Get<fnGen>("glGenFramebuffers", "glGenFramebuffersEXT");
    glGenRenderbuffers = Get<fnGen>("glGenRenderbuffers", "glGenRenderbuffersEXT");
    glDeleteFramebuffers = Get<fnDelete>("glDeleteFramebuffers", "glDeleteFramebuffersEXT");
    glDeleteRenderbuffers = Get<fnDelete>("glDeleteRenderbuffers", "glDeleteRenderbuffersEXT");
    glBindFramebuffer = Get<fnBind>("glBindFramebuffer", "glBindFramebufferEXT");
    glBindRenderbuffer = Get<fnBind>("glBindRenderbuffer", "glBindRenderbufferEXT");
    glRenderbufferStorage = Get<fnStorage>("glRenderbufferStorage", "glRenderbufferStorageEXT");
    glRenderbufferStorageMultisample =
        Get<fnStorageMS>("glRenderbufferStorageMultisample", "glRenderbufferStorageMultisampleEXT");
    glFramebufferRenderbuffer = Get<fnAttach>("glFramebufferRenderbuffer", "glFramebufferRenderbufferEXT");
    glCheckFramebufferStatus = Get<fnCheck>("glCheckFramebufferStatus", "glCheckFramebufferStatusEXT");
    glBlitFramebuffer = Get<fnBlit>("glBlitFramebuffer", "glBlitFramebufferEXT");

    return glGenFramebuffers && glGenRenderbuffers && glDeleteFramebuffers && glDeleteRenderbuffers &&
        glBindFramebuffer && glBindRenderbuffer && glRenderbufferStorage && glFramebufferRenderbuffer &&
        glCheckFramebufferStatus && glBlitFramebuffer;
}

static void Forget()
{
    nFrame = nResolveFrame = nColor = nDepth = nResolveColor = nResolveDepth = 0;
    bActive = false;
    bBound = false;
}

static void Destroy()
{
    // vid_restart takes the context and everything in it, so the names are dropped rather than deleted.
    if (hContext != wglGetCurrentContext())
        return Forget();

    if (glDeleteFramebuffers && nFrame)
        glDeleteFramebuffers(1, &nFrame);
    if (glDeleteFramebuffers && nResolveFrame)
        glDeleteFramebuffers(1, &nResolveFrame);
    if (glDeleteRenderbuffers && nColor)
        glDeleteRenderbuffers(1, &nColor);
    if (glDeleteRenderbuffers && nDepth)
        glDeleteRenderbuffers(1, &nDepth);
    if (glDeleteRenderbuffers && nResolveColor)
        glDeleteRenderbuffers(1, &nResolveColor);
    if (glDeleteRenderbuffers && nResolveDepth)
        glDeleteRenderbuffers(1, &nResolveDepth);

    Forget();
}

static bool Build(int32_t nX, int32_t nY)
{
    Destroy();

    glGenFramebuffers(1, &nFrame);
    glBindFramebuffer(nFramebuffer, nFrame);

    const std::pair<GLuint*, GLenum> attachments[] =
    {
        { &nColor, nRGBA8 },
        { &nDepth, nDepth24Stencil8 },
    };

    for (const auto& [pName, nFormat] : attachments)
    {
        glGenRenderbuffers(1, pName);
        glBindRenderbuffer(nRenderbuffer, *pName);

        if (nSamples > 1)
            glRenderbufferStorageMultisample(nRenderbuffer, nSamples, nFormat, nX, nY);
        else
            glRenderbufferStorage(nRenderbuffer, nFormat, nX, nY);

        const auto nAttachment = nFormat == nRGBA8 ? nColorAttachment0 : nDepthStencilAttach;
        glFramebufferRenderbuffer(nFramebuffer, nAttachment, nRenderbuffer, *pName);
    }

    auto bOk = glCheckFramebufferStatus(nFramebuffer) == nFramebufferComplete;

    // A multisampled frame can neither be scaled into the window nor read back, it resolves into this first.
    if (bOk && nSamples > 1)
    {
        glGenFramebuffers(1, &nResolveFrame);
        glBindFramebuffer(nFramebuffer, nResolveFrame);
        glGenRenderbuffers(1, &nResolveColor);
        glBindRenderbuffer(nRenderbuffer, nResolveColor);
        glRenderbufferStorage(nRenderbuffer, nRGBA8, nX, nY);
        glFramebufferRenderbuffer(nFramebuffer, nColorAttachment0, nRenderbuffer, nResolveColor);
        glGenRenderbuffers(1, &nResolveDepth);
        glBindRenderbuffer(nRenderbuffer, nResolveDepth);
        glRenderbufferStorage(nRenderbuffer, nDepth24Stencil8, nX, nY);
        glFramebufferRenderbuffer(nFramebuffer, nDepthStencilAttach, nRenderbuffer, nResolveDepth);

        bOk = glCheckFramebufferStatus(nFramebuffer) == nFramebufferComplete;
    }

    glBindFramebuffer(nFramebuffer, 0);

    if (!bOk)
    {
        Destroy();
        return false;
    }

    nRenderX = nX;
    nRenderY = nY;
    return true;
}

static void Bind()
{
    if (!bActive)
        return;

    glBindFramebuffer(nFramebuffer, nFrame);
    bBound = true;
}

struct Fit
{
    int32_t nX;
    int32_t nY;
    int32_t nW;
    int32_t nH;
    bool bBars;
};

// The frame keeps its own shape inside the window, the rest is bars.
static Fit FitToWindow(int32_t nWindowW, int32_t nWindowH)
{
    Fit fit{ 0, 0, nWindowW, nWindowH, false };
    const auto nFrameCross = static_cast<int64_t>(nRenderX) * nWindowH;
    const auto nWindowCross = static_cast<int64_t>(nWindowW) * nRenderY;
    fit.bBars = nFrameCross != nWindowCross;
    if (!fit.bBars)
        return fit;

    if (nFrameCross > nWindowCross)
        fit.nH = (std::max)(1, static_cast<int32_t>((nWindowCross + nRenderX / 2) / nRenderX));
    else
        fit.nW = (std::max)(1, static_cast<int32_t>((nFrameCross + nRenderY / 2) / nRenderY));

    fit.nX = (nWindowW - fit.nW) / 2;
    fit.nY = (nWindowH - fit.nH) / 2;
    return fit;
}

static void Present()
{
    if (!bActive)
        return;

    bBound = false;

    RECT rc{};
    if (!GetClientRect(WindowFromDC(wglGetCurrentDC()), &rc) || rc.right <= 0 || rc.bottom <= 0)
        return;

    const auto fit = FitToWindow(static_cast<int32_t>(rc.right), static_cast<int32_t>(rc.bottom));

    const auto bScissor = glIsEnabled(GL_SCISSOR_TEST);
    if (bScissor)
        glDisable(GL_SCISSOR_TEST);

    if (nSamples > 1)
    {
        glBindFramebuffer(nReadFramebuffer, nFrame);
        glBindFramebuffer(nDrawFramebuffer, nResolveFrame);
        glBlitFramebuffer(0, 0, nRenderX, nRenderY, 0, 0, nRenderX, nRenderY, GL_COLOR_BUFFER_BIT, GL_NEAREST);
    }

    const auto nShown = nSamples > 1 ? nResolveFrame : nFrame;
    ApplySmaa(nShown, nRenderX, nRenderY);

    glBindFramebuffer(nReadFramebuffer, nShown);
    glBindFramebuffer(nDrawFramebuffer, 0);

    if (fit.bBars)
    {
        glClearColor(0.0f, 0.0f, 0.0f, 1.0f);
        glClear(GL_COLOR_BUFFER_BIT);
    }

    const GLenum nFilter = nWantFilter == 0 ? GL_NEAREST : GL_LINEAR;
    const auto nRight = fit.nX + fit.nW;
    const auto nTop = fit.nY + fit.nH;
    glBlitFramebuffer(0, 0, nRenderX, nRenderY, fit.nX, fit.nY, nRight, nTop, GL_COLOR_BUFFER_BIT, nFilter);

    glBindFramebuffer(nFramebuffer, 0);

    if (bScissor)
        glEnable(GL_SCISSOR_TEST);
}

// The engine asks for the window's buffers by name, which an attachment does not answer to.
static GLenum Translate(GLenum nBuffer)
{
    return bBound && nBuffer >= nFirstWindowBuffer && nBuffer <= nLastWindowBuffer ? nColorAttachment0 : nBuffer;
}

static void APIENTRY DrawBuffer_Hook(GLenum nBuffer)
{
    DrawBufferHook.stdcall<void>(Translate(nBuffer));
}

static void APIENTRY ReadBuffer_Hook(GLenum nBuffer)
{
    ReadBufferHook.stdcall<void>(Translate(nBuffer));
}

// The engine reads the scene for the sun's visibility, screenshots and the shellshock blur.
template<class F>
static void ReadScene(GLint nX, GLint nY, GLsizei nW, GLsizei nH, GLbitfield nMask, F read)
{
    if (!bBound || nSamples < 2)
        return read();

    const auto bScissor = glIsEnabled(GL_SCISSOR_TEST);
    if (bScissor)
        glDisable(GL_SCISSOR_TEST);

    glBindFramebuffer(nDrawFramebuffer, nResolveFrame);
    glBlitFramebuffer(nX, nY, nX + nW, nY + nH, nX, nY, nX + nW, nY + nH, nMask, GL_NEAREST);
    glBindFramebuffer(nReadFramebuffer, nResolveFrame);
    read();
    glBindFramebuffer(nFramebuffer, nFrame);

    if (bScissor)
        glEnable(GL_SCISSOR_TEST);
}

static void APIENTRY ReadPixels_Hook(GLint nX, GLint nY, GLsizei nW, GLsizei nH, GLenum nFormat, GLenum nType,
    void* pData)
{
    const GLbitfield nMask = nFormat == GL_DEPTH_COMPONENT ? GL_DEPTH_BUFFER_BIT : GL_COLOR_BUFFER_BIT;
    ReadScene(nX, nY, nW, nH, nMask, [&]()
    {
        ReadPixelsHook.stdcall<void>(nX, nY, nW, nH, nFormat, nType, pData);
    });
}

static void APIENTRY CopyTexSubImage_Hook(GLenum nTarget, GLint nLevel, GLint nToX, GLint nToY, GLint nX, GLint nY,
    GLsizei nW, GLsizei nH)
{
    ReadScene(nX, nY, nW, nH, GL_COLOR_BUFFER_BIT, [&]()
    {
        CopyTexSubImageHook.stdcall<void>(nTarget, nLevel, nToX, nToY, nX, nY, nW, nH);
    });
}

// Runs on the way back out of the engine's window code, with the context current.
static int32_t Setup(int32_t nResult, int32_t nWidth, int32_t nHeight)
{
    Destroy();
    hContext = wglGetCurrentContext();

    const auto nX = nWantX.load();
    const auto nY = nWantY.load();
    if (nResult != 1 || !hContext || nX < 1 || nY < 1)
        return nResult;

    if (!Load())
    {
        LogWarn("InternalRes: driver has no framebuffer objects, internal resolution is off");
        return nResult;
    }

    // A multisampled window cannot take a scaled frame, so the samples live on the framebuffer
    // object instead and msaa leaves the window alone while this is on.
    GLint nWindowSamples = 0;
    glGetIntegerv(nSampleBuffers, &nWindowSamples);
    if (nWindowSamples > 0)
    {
        LogWarn("InternalRes: the window is multisampled, internal resolution is off");
        return nResult;
    }

    GLint nDeviceMax = 0;
    glGetIntegerv(nMaxSamples, &nDeviceMax);
    nSamples = glRenderbufferStorageMultisample ? std::clamp(nWantSamples.load(), 0, nDeviceMax) : 0;

    if (!Build(nX, nY))
    {
        LogWarn("InternalRes: the driver refused a {}x{} framebuffer, internal resolution is off", nX, nY);
        return nResult;
    }

    *reinterpret_cast<int32_t*>(g.nVidWidth) = nX;
    *reinterpret_cast<int32_t*>(g.nVidHeight) = nY;
    *reinterpret_cast<float*>(g.nWindowAspect) = static_cast<float>(nX) / static_cast<float>(nY);

    bActive = true;
    Bind();

    return nResult;
}

static int32_t __cdecl CreateWindow_Hook(void* hInstance, int32_t nWidth, int32_t nHeight, int32_t nColorBits,
    int32_t nFullscreen)
{
    const auto nResult = CreateWindowHook.ccall<int32_t>(hInstance, nWidth, nHeight, nColorBits, nFullscreen);
    return Setup(nResult, nWidth, nHeight);
}

static uintptr_t nCreateWindowTrampoline = 0;

// United Offensive carries fullscreen in EAX, which a C hook would overwrite before the original ever
// sees it, so the four stack arguments and EAX are handed over untouched and the work follows on the
// way back. Arguments sit at ebp+8 through ebp+0x14.
__declspec(naked) static int32_t __cdecl CreateWindowUO_Hook()
{
    __asm
    {
        push ebp
        mov ebp, esp
        push esi
        mov esi, eax
        push dword ptr [ebp + 0x14]
        push dword ptr [ebp + 0x10]
        push dword ptr [ebp + 0x0C]
        push dword ptr [ebp + 0x08]
        mov eax, esi
        call nCreateWindowTrampoline
        add esp, 0x10
        push dword ptr [ebp + 0x10]
        push dword ptr [ebp + 0x0C]
        push eax
        call Setup
        add esp, 0xC
        pop esi
        pop ebp
        ret
    }
}

static void __cdecl EndFrame_Hook()
{
    // The gamma pass and the hud fixes run inside SwapBuffers against the window, so the frame is
    // already scaled out by then.
    if (bActive && hContext != wglGetCurrentContext())
        Destroy();

    if (!bActive)
        ApplySmaa(0, *reinterpret_cast<int32_t*>(g.nVidWidth), *reinterpret_cast<int32_t*>(g.nVidHeight));

    Present();
    EndFrameHook.ccall<void>();
    Bind();
}

static bool EngineReady()
{
    if (!Matches(g.nCreateWindow, g.bCreateWindow, sizeof(g.bCreateWindow)))
        return false;
    return Matches(g.nEndFrame, g.bEndFrame, sizeof(g.bEndFrame));
}

static void HookEngine()
{
    if (!WaitUntil(EngineReady))
        return LogWarn("InternalRes: the engine's window and frame code was not found, internal resolution is off");

    const auto pBaseHook = reinterpret_cast<void*>(&CreateWindow_Hook);
    const auto pUOHook = reinterpret_cast<void*>(&CreateWindowUO_Hook);
    const auto pHook = IsUnitedOffensive() ? pUOHook : pBaseHook;
    CreateWindowHook = safetyhook::create_inline(reinterpret_cast<void*>(g.nCreateWindow), pHook);
    nCreateWindowTrampoline = reinterpret_cast<uintptr_t>(CreateWindowHook.original<void*>());
    EndFrameHook = safetyhook::create_inline(reinterpret_cast<void*>(g.nEndFrame), EndFrame_Hook);
}

class InternalResolution
{
public:
    InternalResolution()
    {
        PavlovFix::onInitEvent() += []()
        {
            BindInt(nWantX, PREF_INTERNALRESOLUTIONX);
            BindInt(nWantY, PREF_INTERNALRESOLUTIONY);
            BindInt(nWantFilter, PREF_SCALINGFILTER);
            BindInt(nWantSamples, PREF_MSAA);

            CallbackHandler::RegisterCallback(L"opengl32.dll", []()
            {
                const auto hOpenGL = GetModuleHandleW(L"opengl32.dll");
                const auto pDraw = hOpenGL ? GetProcAddress(hOpenGL, "glDrawBuffer") : nullptr;
                const auto pRead = hOpenGL ? GetProcAddress(hOpenGL, "glReadBuffer") : nullptr;
                const auto pPixels = hOpenGL ? GetProcAddress(hOpenGL, "glReadPixels") : nullptr;
                const auto pCopy = hOpenGL ? GetProcAddress(hOpenGL, "glCopyTexSubImage2D") : nullptr;

                if (pDraw && pRead && pPixels && pCopy)
                {
                    DrawBufferHook = safetyhook::create_inline(pDraw, DrawBuffer_Hook);
                    ReadBufferHook = safetyhook::create_inline(pRead, ReadBuffer_Hook);
                    ReadPixelsHook = safetyhook::create_inline(pPixels, ReadPixels_Hook);
                    CopyTexSubImageHook = safetyhook::create_inline(pCopy, CopyTexSubImage_Hook);
                }
            });

            std::thread(HookEngine).detach();
        };
    }
} InternalResolution;
