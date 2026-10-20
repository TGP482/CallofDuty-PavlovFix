module;

#include <common.hxx>
#include <cstring>

export module aniso;

import common;
import settings;
import logging;

static constexpr uint32_t nTexture2D         = 0x0DE1;
static constexpr uint32_t nMinFilter         = 0x2801;
static constexpr uint32_t nMaxAnisotropy     = 0x84FE;
static constexpr uint32_t nAnisotropyLimit   = 0x84FF;
static constexpr uint32_t nExtensions        = 0x1F03;
static constexpr int32_t  nNearestMipNearest = 0x2700;
static constexpr int32_t  nLinearMipLinear   = 0x2703;

using fnTexParameterf = void(__stdcall*)(uint32_t, uint32_t, float);
using fnGetFloatv     = void(__stdcall*)(uint32_t, float*);
using fnGetString     = const char*(__stdcall*)(uint32_t);

static SafetyHookInline TexParameteriHook{};
static fnTexParameterf glTexParameterf{};
static fnGetFloatv glGetFloatv{};
static fnGetString glGetString{};

static uint32_t nAnisotropicFiltering = 0;
static float fApplied = 0.0f;
static bool bResolved = false;

// Deferred: the extension string and the device ceiling only exist once a context is current.
static void Resolve()
{
    bResolved = true;
    fApplied = 0.0f;

    const auto szExtensions = glGetString(nExtensions);
    if (!szExtensions || !strstr(szExtensions, "GL_EXT_texture_filter_anisotropic"))
        return LogWarn("Aniso: driver reports no GL_EXT_texture_filter_anisotropic");

    float fDeviceMax = 1.0f;
    glGetFloatv(nAnisotropyLimit, &fDeviceMax);

    fApplied = std::clamp(static_cast<float>(nAnisotropicFiltering), 1.0f, fDeviceMax);
    LogInfo("Aniso: {}x requested, device max {}x, applying {}x", nAnisotropicFiltering,
        static_cast<int32_t>(fDeviceMax), static_cast<int32_t>(fApplied));
}

// The engine never asks for anisotropy, so it is set alongside every min filter it does set.
static void __stdcall TexParameteri_Hook(uint32_t nTarget, uint32_t nName, int32_t nParam)
{
    TexParameteriHook.stdcall<void>(nTarget, nName, nParam);

    if (nTarget != nTexture2D || nName != nMinFilter || nAnisotropicFiltering < 2)
        return;

    // Mip filters only: anisotropy is a minification filter, without mip levels there is nothing to sample.
    if (nParam < nNearestMipNearest || nParam > nLinearMipLinear)
        return;

    if (!bResolved)
        Resolve();

    if (fApplied > 1.0f)
        glTexParameterf(nTexture2D, nMaxAnisotropy, fApplied);
}

class AnisotropicFiltering
{
public:
    AnisotropicFiltering()
    {
        PavlovFix::onInitEvent() += []()
        {
            BindInt(nAnisotropicFiltering, PREF_ANISOTROPICFILTERING);

            // A changed setting reaches textures the next time the engine filters them: vid_restart.
            PavlovFix::onIniFileChange() += []()
            {
                bResolved = false;
            };

            CallbackHandler::RegisterCallback(L"opengl32.dll", []()
            {
                const auto hOpenGL = GetModuleHandleW(L"opengl32.dll");
                if (!hOpenGL)
                    return;

                glTexParameterf = reinterpret_cast<fnTexParameterf>(GetProcAddress(hOpenGL, "glTexParameterf"));
                glGetFloatv = reinterpret_cast<fnGetFloatv>(GetProcAddress(hOpenGL, "glGetFloatv"));
                glGetString = reinterpret_cast<fnGetString>(GetProcAddress(hOpenGL, "glGetString"));

                const auto pTexParameteri = GetProcAddress(hOpenGL, "glTexParameteri");
                if (!pTexParameteri || !glTexParameterf || !glGetFloatv || !glGetString)
                    return LogWarn("Aniso: opengl32 entry points missing");

                TexParameteriHook = safetyhook::create_inline(pTexParameteri, TexParameteri_Hook);
            });
        };
    }
} AnisotropicFiltering;
