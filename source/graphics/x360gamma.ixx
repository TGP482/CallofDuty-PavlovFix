module;

#include <common.hxx>
#include <gl/GL.h>

#pragma comment(lib, "opengl32.lib")

export module gamma;

import common;
import settings;
import logging;

// The 360's D3D ramp at device creation: sRGB decoded, then BT.709 encoded for the TV.
static constexpr GLenum nFragmentShader = 0x8B30;
static constexpr GLenum nVertexShader   = 0x8B31;
static constexpr GLenum nLinkStatus     = 0x8B82;
static constexpr GLenum nTexture0       = 0x84C0;
static constexpr GLenum nActiveTexture  = 0x84E0;
static constexpr GLenum nClampToEdge    = 0x812F;

static const char* szVertex =
    "varying vec2 uv;"
    "void main() { gl_Position = gl_Vertex; uv = gl_Vertex.xy * 0.5 + 0.5; }";

static const char* szFragment =
    "uniform sampler2D t;"
    "varying vec2 uv;"
    "void main()"
    "{"
    "    vec3 c = texture2D(t, uv).rgb;"
    "    vec3 l = mix(c / 12.92, pow((c + 0.055) / 1.055, vec3(2.4)), step(0.04045, c));"
    "    gl_FragColor = vec4(mix(l * 4.5, 1.099 * pow(l, vec3(0.45)) - 0.099, step(0.018, l)), 1.0);"
    "}";

using fnCreateShader  = GLuint(APIENTRY*)(GLenum);
using fnShaderSource  = void(APIENTRY*)(GLuint, GLsizei, const char**, const GLint*);
using fnUint          = void(APIENTRY*)(GLuint);
using fnCreateProgram = GLuint(APIENTRY*)();
using fnAttachShader  = void(APIENTRY*)(GLuint, GLuint);
using fnGetProgramiv  = void(APIENTRY*)(GLuint, GLenum, GLint*);
using fnActiveTexture = void(APIENTRY*)(GLenum);

static SafetyHookInline WglSwapBuffersHook{};
static fnUint glUseProgram{};
static fnActiveTexture glActiveTexture{};

static bool bEnabled = false;
static HGLRC hContext{};
static GLuint nProgram = 0;
static GLuint nTexture = 0;
static LONG nWidth = 0;
static LONG nHeight = 0;

template<class T>
static T Get(const char* szName)
{
    return reinterpret_cast<T>(wglGetProcAddress(szName));
}

// vid_restart makes a new context.
static bool Build()
{
    const auto glCreateShader = Get<fnCreateShader>("glCreateShader");
    const auto glShaderSource = Get<fnShaderSource>("glShaderSource");
    const auto glCompileShader = Get<fnUint>("glCompileShader");
    const auto glCreateProgram = Get<fnCreateProgram>("glCreateProgram");
    const auto glAttachShader = Get<fnAttachShader>("glAttachShader");
    const auto glLinkProgram = Get<fnUint>("glLinkProgram");
    const auto glGetProgramiv = Get<fnGetProgramiv>("glGetProgramiv");
    glUseProgram = Get<fnUint>("glUseProgram");
    glActiveTexture = Get<fnActiveTexture>("glActiveTexture");

    if (!glCreateShader || !glShaderSource || !glCompileShader || !glCreateProgram || !glAttachShader ||
        !glLinkProgram || !glGetProgramiv || !glUseProgram || !glActiveTexture)
    {
        LogWarn("Xbox360Gamma: driver has no OpenGL 2.0 shaders");
        return false;
    }

    nProgram = glCreateProgram();
    const std::pair<GLenum, const char*> aStages[] =
    {
        { nVertexShader, szVertex },
        { nFragmentShader, szFragment },
    };
    for (const auto& [nType, szSource] : aStages)
    {
        const auto nShader = glCreateShader(nType);
        const char* p = szSource;
        glShaderSource(nShader, 1, &p, nullptr);
        glCompileShader(nShader);
        glAttachShader(nProgram, nShader);
    }
    glLinkProgram(nProgram);

    GLint nLinked = 0;
    glGetProgramiv(nProgram, nLinkStatus, &nLinked);
    if (!nLinked)
    {
        LogWarn("Xbox360Gamma: shader failed to link");
        return false;
    }

    glGenTextures(1, &nTexture);
    nWidth = nHeight = 0;
    LogInfo("Xbox360Gamma: ready");
    return true;
}

static void Apply(HDC hDC)
{
    static bool bUsable = false;
    if (hContext != wglGetCurrentContext())
    {
        hContext = wglGetCurrentContext();
        bUsable = hContext && Build();
    }

    RECT rc{};
    if (!bUsable || !GetClientRect(WindowFromDC(hDC), &rc) || rc.right <= 0 || rc.bottom <= 0)
        return;

    GLint nActive = 0;
    GLint nBound = 0;
    glGetIntegerv(nActiveTexture, &nActive);
    glActiveTexture(nTexture0);
    glGetIntegerv(GL_TEXTURE_BINDING_2D, &nBound);
    glPushAttrib(GL_ENABLE_BIT | GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT | GL_VIEWPORT_BIT | GL_POLYGON_BIT);

    glBindTexture(GL_TEXTURE_2D, nTexture);
    if (rc.right != nWidth || rc.bottom != nHeight)
    {
        nWidth = rc.right;
        nHeight = rc.bottom;
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGB8, nWidth, nHeight, 0, GL_RGB, GL_UNSIGNED_BYTE, nullptr);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, nClampToEdge);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, nClampToEdge);
    }
    glCopyTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, 0, 0, nWidth, nHeight);

    glDisable(GL_DEPTH_TEST);
    glDisable(GL_BLEND);
    glDisable(GL_ALPHA_TEST);
    glDisable(GL_CULL_FACE);
    glDisable(GL_SCISSOR_TEST);
    glDisable(GL_STENCIL_TEST);
    glDepthMask(GL_FALSE);
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    glPolygonMode(GL_FRONT_AND_BACK, GL_FILL);
    glViewport(0, 0, nWidth, nHeight);

    glUseProgram(nProgram);
    glBegin(GL_TRIANGLE_STRIP);
    glVertex2f(-1.0f, -1.0f);
    glVertex2f(1.0f, -1.0f);
    glVertex2f(-1.0f, 1.0f);
    glVertex2f(1.0f, 1.0f);
    glEnd();
    glUseProgram(0);

    glPopAttrib();
    glBindTexture(GL_TEXTURE_2D, nBound);
    glActiveTexture(nActive);
}

static BOOL WINAPI WglSwapBuffers_Hook(HDC hDC)
{
    if (bEnabled)
        Apply(hDC);

    // After the gamma pass, so it leaves the F10 panel alone.
    PavlovFix::onPresentEvent().executeAll();
    return WglSwapBuffersHook.stdcall<BOOL>(hDC);
}

class Xbox360Gamma
{
public:
    Xbox360Gamma()
    {
        PavlovFix::onInitEvent() += []()
        {
            BindBool(bEnabled, PREF_XBOX360GAMMA);

            // gdi32 SwapBuffers lands here too.
            const auto hOpenGL = LoadLibraryW(L"opengl32.dll");
            if (const auto p = hOpenGL ? GetProcAddress(hOpenGL, "wglSwapBuffers") : nullptr)
                WglSwapBuffersHook = safetyhook::create_inline(p, WglSwapBuffers_Hook);
        };
    }
} Xbox360Gamma;
