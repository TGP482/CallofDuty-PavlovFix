module;

#include <common.hxx>
#include <gl/GL.h>
#include <vector>
#include <tuple>

#pragma comment(lib, "opengl32.lib")

export module postprocess;

import common;
import settings;
import shadows;
import internalres;

// Ambient occlusion and sun shadows. Both run inside RB_RenderDrawSurfList once the last depth writing
// sort (banner) is drawn, so smoke, glass and water land on top. The view weapon sits in a depth range
// below 0.5 and is left alone.
namespace engine
{
    struct Addresses
    {
        // Past RB_EndSurface on a shader change: EBP new shader, [esp+14] old shader.
        uintptr_t nCut;
        // Past the list's final RB_EndSurface, [esp+14] last shader or null.
        uintptr_t nEnd;
        uint8_t bEnd[5];
        // backEnd.viewParms viewport and projection, backEnd.refdef rdflags.
        uintptr_t nViewport;
        uintptr_t nProjection;
        uintptr_t nRdFlags;
        // glState glStateBits, which is followed by the engine's record of what GL fog is set to.
        uintptr_t nGlState;
        // glState.currenttmu and currenttextures, the engine's own record of what is bound (GL_SelectTexture 0x4F3810).
        uintptr_t nActiveTmu;
        uintptr_t nTextures;
        // Just before each surface is submitted; [esp+1C] holds its entity number, [esp+20] points at its surface.
        uintptr_t nSurface;
        // The surface list's world entity number, ENTITYNUM_WORLD.
        uint32_t nWorldEntity;
    };

    constexpr Addresses kBase{ 0x004CC779, 0x004CCB3B, { 0xA1, 0x48, 0x95, 0x54, 0x01 }, 0x01549950, 0x01549970, 0x015496EC,
        0x01534630, 0x015345A0, 0x015345A8, 0x004CCAFD, 0x7FE };
    constexpr Addresses kUO{ 0x004D78C9, 0x004D7C96, { 0xA1, 0xAC, 0xCB, 0x7B, 0x04 }, 0x047A7690, 0x047A76B0, 0x047A742C,
        0x047BDF70, 0x047BDEE0, 0x047BDEE8, 0x004D7C58, 0x7FE };
    constexpr Addresses kBaseMP{ 0x004B9399, 0x004B975B, { 0xA1, 0x48, 0x0A, 0x9B, 0x01 }, 0x0199A0F0, 0x0199A110, 0x01999E8C,
        0x0199BB30, 0x0199BAA0, 0x0199BAA8, 0x004B971D, 0x3FE };
    constexpr Addresses kUOMP{ 0x004BED79, 0x004BF146, { 0xA1, 0x4C, 0x8B, 0x89, 0x04 }, 0x0489A3B0, 0x0489A3D0, 0x0489A14C,
        0x04899F10, 0x04899E80, 0x04899E88, 0x004BF108, 0x3FE };

    constexpr uint32_t nFogBit = 0x200000;
    constexpr uintptr_t nFogMode = 0x08;
    constexpr uintptr_t nFogStart = 0x20;
    constexpr uintptr_t nFogEnd = 0x24;
    constexpr uintptr_t nFogDensity = 0x28;

    constexpr uint8_t bCut[] = { 0x8B, 0x4C, 0x24, 0x14, 0x8B, 0x51, 0x4C, 0x8B, 0x45, 0x4C };
    constexpr uint8_t bSurface[] = { 0x8B, 0x54, 0x24, 0x20, 0x8B, 0x02, 0x8B, 0x08, 0x50 };
    constexpr uintptr_t nEntityLocal = 0x1C;
    constexpr uintptr_t nSurfaceLocal = 0x20;
    // Animated, rigid and static model surface types. Polys sit below, the world above (0x4D6982).
    constexpr int32_t nFirstModelSurface = 4;
    constexpr int32_t nLastModelSurface = 0x17;
    constexpr uintptr_t nShaderSort = 0x58;
    constexpr float fLastOpaqueSort = 8.0f;
    constexpr int32_t nNoWorldModel = 1;
}

static const auto& g = ForGame(engine::kBase, engine::kUO, engine::kBaseMP, engine::kUOMP);

static constexpr GLenum nFragmentShader   = 0x8B30;
static constexpr GLenum nVertexShader     = 0x8B31;
static constexpr GLenum nLinkStatus       = 0x8B82;
static constexpr GLenum nCurrentProgram   = 0x8B8D;
static constexpr GLenum nTexture0         = 0x84C0;
static constexpr GLenum nClampToEdge      = 0x812F;
static constexpr GLenum nFramebuffer      = 0x8D40;
static constexpr GLenum nReadFramebuffer  = 0x8CA8;
static constexpr GLenum nDrawFramebuffer  = 0x8CA9;
static constexpr GLenum nColorAttachment0 = 0x8CE0;
static constexpr GLenum nDepthStencilAtt  = 0x821A;
static constexpr GLenum nComplete         = 0x8CD5;
static constexpr GLenum nDepth24          = 0x81A6;
static constexpr GLenum nDepth24Stencil8  = 0x88F0;
static constexpr GLenum nDepthStencil     = 0x84F9;
static constexpr GLenum nUnsigned248      = 0x84FA;
static constexpr GLenum nRGBA8            = 0x8058;

static const char* szVertex = "void main() { gl_Position = gl_Vertex; }";

// SAO with 16 spiral taps. k maps texture uv to view xy per unit distance, s is texel, znear, radius.
static const char* szAO =
    "uniform sampler2D d;"
    "uniform vec4 k;"
    "uniform vec4 s;"
    "float Z(vec2 t) { return min(texture2D(d, t).r, 0.99999); }"
    "uniform vec2 j;"
    "vec3 P(vec2 t) { return vec3(t * k.xy + k.zw, 1.0) * (j.y / (2.0 * Z(t) - 1.0 + j.x)); }"
    "void main()"
    "{"
    "    vec2 u = gl_FragCoord.xy * s.xy;"
    "    float z = Z(u);"
    "    if (z < 0.5 || z > 0.99998) { gl_FragColor = vec4(1.0); return; }"
    "    vec3 c = P(u);"
    "    vec3 l = P(u - vec2(s.x, 0.0)); vec3 r = P(u + vec2(s.x, 0.0));"
    "    vec3 b = P(u - vec2(0.0, s.y)); vec3 t = P(u + vec2(0.0, s.y));"
    "    vec3 dx = abs(r.z - c.z) < abs(c.z - l.z) ? r - c : c - l;"
    "    vec3 dy = abs(t.z - c.z) < abs(c.z - b.z) ? t - c : c - b;"
    "    vec3 n = normalize(cross(dy, dx));"
    "    vec2 rad = s.w / (c.z * k.xy);"
    "    float m = max(rad.x, rad.y);"
    "    float sc = min(1.0, 0.2 / m);"
    "    rad *= sc;"
    "    float R = s.w * sc;"
    "    float phi = 6.2831853 * fract(52.9829189 * fract(dot(gl_FragCoord.xy, vec2(0.06711056, 0.00583715))));"
    "    float a = 0.0;"
    "    for (int i = 0; i < 16; i++)"
    "    {"
    "        float f = (float(i) + 0.5) / 16.0;"
    "        float g = f * 43.982297 + phi;"
    "        vec2 q = u + vec2(cos(g), sin(g)) * rad * f;"
    "        if (Z(q) < 0.5) continue;"
    "        vec3 v = (P(q) - c) / R;"
    "        float vv = dot(v, v);"
    "        float w = max(1.0 - vv, 0.0);"
    "        a += w * w * w * max((dot(v, n) - 0.05) / (vv + 0.01), 0.0);"
    "    }"
    "    gl_FragColor = vec4(max(0.0, 1.0 - a * 0.25));"
    "}";

// Depth aware 9 tap blur. s is step, znear, strength, f is fog mode, start, end, density.
static const char* szBlur =
    "uniform sampler2D a;"
    "uniform sampler2D d;"
    "uniform vec4 s;"
    "uniform vec2 px;"
    "uniform vec4 f;"
    "uniform vec2 j;"
    "float L(vec2 t) { return j.y / (2.0 * min(texture2D(d, t).r, 0.99999) - 1.0 + j.x); }"
    "void main()"
    "{"
    "    vec2 u = gl_FragCoord.xy * px;"
    "    float c = L(u);"
    "    float sum = 0.0;"
    "    float w = 0.0;"
    "    for (int i = -4; i <= 4; i++)"
    "    {"
    "        vec2 t = u + s.xy * float(i);"
    "        float q = exp(-float(i * i) * 0.08) * max(0.0, 1.0 - abs(L(t) - c) / (c * 0.05));"
    "        sum += texture2D(a, t).r * q;"
    "        w += q;"
    "    }"
    "    float fg = 1.0;"
    "    if (f.x == 1.0) fg = clamp((f.z - c) / (f.z - f.y), 0.0, 1.0);"
    "    else if (f.x == 2.0) fg = exp(-f.w * c);"
    "    else if (f.x == 3.0) fg = exp(-f.w * f.w * c * c);"
    "    gl_FragColor = vec4(mix(1.0, sum / w, fg * s.w));"
    "}";

using fnCreateShader  = GLuint(APIENTRY*)(GLenum);
using fnShaderSource  = void(APIENTRY*)(GLuint, GLsizei, const char**, const GLint*);
using fnUint          = void(APIENTRY*)(GLuint);
using fnCreateProgram = GLuint(APIENTRY*)();
using fnAttachShader  = void(APIENTRY*)(GLuint, GLuint);
using fnGetProgramiv  = void(APIENTRY*)(GLuint, GLenum, GLint*);
using fnEnum          = void(APIENTRY*)(GLenum);
using fnUniformLoc    = GLint(APIENTRY*)(GLuint, const char*);
using fnUniform1i     = void(APIENTRY*)(GLint, GLint);
using fnUniform2f     = void(APIENTRY*)(GLint, GLfloat, GLfloat);
using fnUniform3f     = void(APIENTRY*)(GLint, GLfloat, GLfloat, GLfloat);
using fnUniform4f     = void(APIENTRY*)(GLint, GLfloat, GLfloat, GLfloat, GLfloat);
using fnGen           = void(APIENTRY*)(GLsizei, GLuint*);
using fnBind          = void(APIENTRY*)(GLenum, GLuint);
using fnAttachTex     = void(APIENTRY*)(GLenum, GLenum, GLenum, GLuint, GLint);
using fnCheck         = GLenum(APIENTRY*)(GLenum);
using fnBlit          = void(APIENTRY*)(GLint, GLint, GLint, GLint, GLint, GLint, GLint, GLint, GLbitfield, GLenum);

static fnCreateShader glCreateShader{};
static fnShaderSource glShaderSource{};
static fnUint glCompileShader{};
static fnCreateProgram glCreateProgram{};
static fnAttachShader glAttachShader{};
static fnUint glLinkProgram{};
static fnGetProgramiv glGetProgramiv{};
static fnUint glUseProgram{};
static fnEnum glActiveTexture{};
static fnUniformLoc glGetUniformLocation{};
static fnUniform1i glUniform1i{};
static fnUniform2f glUniform2f{};
static fnUniform3f glUniform3f{};
static fnUniform4f glUniform4f{};
static fnGen glGenFramebuffers{};
static fnBind glBindFramebuffer{};
static fnAttachTex glFramebufferTexture2D{};
static fnCheck glCheckFramebufferStatus{};
static fnBlit glBlitFramebuffer{};

// Looked up once per program; asking the driver every frame stalls its worker thread.
static std::vector<std::tuple<GLuint, const char*, GLint>> aUniforms;

static SafetyHookMid CutHook{};
static SafetyHookMid EndHook{};
static SafetyHookMid SurfaceHook{};

static bool bAO = false;
static bool bDone = false;
static bool bMarking = false;
static GLuint nMarked = 0;
static constexpr GLuint nModelBit = 0x80;
static constexpr GLuint nMarkBits = nModelBit | nNoReceiveBit;
static bool bUsable = false;
static HGLRC hContext{};
static GLuint nAO = 0;
static GLuint nBlur = 0;
static GLuint nCopyDepth = 0;
static GLuint nBlitDepth = 0;
static GLuint nDepthFrame = 0;
static GLuint aTex[2]{};
static GLuint aFrame[2]{};
static GLsizei nTexW = 0;
static GLsizei nTexH = 0;

template<class T>
static T Get(const char* szName, const char* szAlt = nullptr)
{
    const auto p = wglGetProcAddress(szName);
    return reinterpret_cast<T>(p || !szAlt ? p : wglGetProcAddress(szAlt));
}

static GLuint Link(const char* szFragment)
{
    const auto nProgram = glCreateProgram();
    for (const auto& [nType, szSource] : { std::pair{ nVertexShader, szVertex }, std::pair{ nFragmentShader, szFragment } })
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
    return nLinked ? nProgram : 0;
}

static bool Build()
{
    glCreateShader = Get<fnCreateShader>("glCreateShader");
    glShaderSource = Get<fnShaderSource>("glShaderSource");
    glCompileShader = Get<fnUint>("glCompileShader");
    glCreateProgram = Get<fnCreateProgram>("glCreateProgram");
    glAttachShader = Get<fnAttachShader>("glAttachShader");
    glLinkProgram = Get<fnUint>("glLinkProgram");
    glGetProgramiv = Get<fnGetProgramiv>("glGetProgramiv");
    glUseProgram = Get<fnUint>("glUseProgram");
    glActiveTexture = Get<fnEnum>("glActiveTexture");
    glGetUniformLocation = Get<fnUniformLoc>("glGetUniformLocation");
    glUniform1i = Get<fnUniform1i>("glUniform1i");
    glUniform2f = Get<fnUniform2f>("glUniform2f");
    glUniform3f = Get<fnUniform3f>("glUniform3f");
    glUniform4f = Get<fnUniform4f>("glUniform4f");
    glGenFramebuffers = Get<fnGen>("glGenFramebuffers", "glGenFramebuffersEXT");
    glBindFramebuffer = Get<fnBind>("glBindFramebuffer", "glBindFramebufferEXT");
    glFramebufferTexture2D = Get<fnAttachTex>("glFramebufferTexture2D", "glFramebufferTexture2DEXT");
    glCheckFramebufferStatus = Get<fnCheck>("glCheckFramebufferStatus", "glCheckFramebufferStatusEXT");
    glBlitFramebuffer = Get<fnBlit>("glBlitFramebuffer", "glBlitFramebufferEXT");

    if (!glCreateShader || !glShaderSource || !glCompileShader || !glCreateProgram || !glAttachShader || !glLinkProgram ||
        !glGetProgramiv || !glUseProgram || !glActiveTexture || !glGetUniformLocation ||
        !glUniform1i || !glUniform2f || !glUniform3f || !glUniform4f || !glGenFramebuffers || !glBindFramebuffer ||
        !glFramebufferTexture2D || !glCheckFramebufferStatus || !glBlitFramebuffer)
        return false;

    nAO = Link(szAO);
    nBlur = Link(szBlur);
    if (!nAO || !nBlur)
        return false;

    GLint nPrevious = 0;
    glGetIntegerv(nCurrentProgram, &nPrevious);
    for (const auto nProgram : { nAO, nBlur })
    {
        glUseProgram(nProgram);
        glUniform1i(glGetUniformLocation(nProgram, "a"), 0);
        glUniform1i(glGetUniformLocation(nProgram, "d"), 1);
    }
    glUseProgram(nPrevious);
    aUniforms.clear();

    glGenTextures(1, &nCopyDepth);
    glGenTextures(1, &nBlitDepth);
    glGenTextures(2, aTex);
    glGenFramebuffers(1, &nDepthFrame);
    glGenFramebuffers(2, aFrame);
    nTexW = nTexH = 0;
    return true;
}

static void Allocate(GLuint nTexture, GLint nInternal, GLenum nFormat, GLenum nType, GLint nFilter = GL_NEAREST)
{
    glBindTexture(GL_TEXTURE_2D, nTexture);
    glTexImage2D(GL_TEXTURE_2D, 0, nInternal, nTexW, nTexH, 0, nFormat, nType, nullptr);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, nFilter);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, nFilter);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, nClampToEdge);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, nClampToEdge);
}

// Textures cover the render target up to the view's far corner so every pass shares its pixel grid.
static bool Resize(GLsizei nW, GLsizei nH)
{
    nTexW = nW;
    nTexH = nH;

    Allocate(nCopyDepth, nDepth24, GL_DEPTH_COMPONENT, GL_UNSIGNED_INT);
    Allocate(nBlitDepth, nDepth24Stencil8, nDepthStencil, nUnsigned248);

    glBindFramebuffer(nFramebuffer, nDepthFrame);
    glFramebufferTexture2D(nFramebuffer, nDepthStencilAtt, GL_TEXTURE_2D, nBlitDepth, 0);
    glDrawBuffer(GL_NONE);
    glReadBuffer(GL_NONE);
    auto bOk = glCheckFramebufferStatus(nFramebuffer) == nComplete;

    for (int32_t i = 0; i < 2; ++i)
    {
        Allocate(aTex[i], nRGBA8, GL_RGBA, GL_UNSIGNED_BYTE, GL_LINEAR);
        glBindFramebuffer(nFramebuffer, aFrame[i]);
        glFramebufferTexture2D(nFramebuffer, nColorAttachment0, GL_TEXTURE_2D, aTex[i], 0);
        bOk = bOk && glCheckFramebufferStatus(nFramebuffer) == nComplete;
    }
    return bOk;
}

static void Quad()
{
    glBegin(GL_TRIANGLE_STRIP);
    glVertex2f(-1.0f, -1.0f);
    glVertex2f(1.0f, -1.0f);
    glVertex2f(-1.0f, 1.0f);
    glVertex2f(1.0f, 1.0f);
    glEnd();
}

static GLint Uniform(GLuint nProgram, const char* szName)
{
    for (const auto& [nId, szKey, nLocation] : aUniforms)
        if (nId == nProgram && szKey == szName)
            return nLocation;
    const auto nLocation = glGetUniformLocation(nProgram, szName);
    aUniforms.emplace_back(nProgram, szName, nLocation);
    return nLocation;
}

// Share of the occlusion that darkens the scene.
static constexpr float fAoStrength = 0.6f;

static void AmbientOcclusionPass(GLint nDraw, float fNear, const float* pProj, float fPxX, float fPxY, float fAx, float fAy, float fBx, float fBy)
{
    const auto nMode = *reinterpret_cast<const int32_t*>(g.nGlState + engine::nFogMode);
    const auto fMode = !(*reinterpret_cast<const uint32_t*>(g.nGlState) & engine::nFogBit) ? 0.0f :
        nMode == GL_LINEAR ? 1.0f : nMode == GL_EXP ? 2.0f : nMode == GL_EXP2 ? 3.0f : 0.0f;
    const auto fStart = *reinterpret_cast<const float*>(g.nGlState + engine::nFogStart);
    const auto fEnd = *reinterpret_cast<const float*>(g.nGlState + engine::nFogEnd);
    const auto fDensity = *reinterpret_cast<const float*>(g.nGlState + engine::nFogDensity);

    glBindFramebuffer(nFramebuffer, aFrame[0]);
    glUseProgram(nAO);
    glUniform4f(Uniform(nAO, "k"), fAx / pProj[0], fAy / pProj[5], fBx / pProj[0], fBy / pProj[5]);
    glUniform4f(Uniform(nAO, "s"), fPxX, fPxY, fNear, 32.0f);
    glUniform2f(Uniform(nAO, "j"), pProj[10], pProj[14]);
    Quad();

    glUseProgram(nBlur);
    const auto nStep = Uniform(nBlur, "s");
    const auto nFog = Uniform(nBlur, "f");
    glUniform2f(Uniform(nBlur, "px"), fPxX, fPxY);
    glUniform2f(Uniform(nBlur, "j"), pProj[10], pProj[14]);

    glBindFramebuffer(nFramebuffer, aFrame[1]);
    glBindTexture(GL_TEXTURE_2D, aTex[0]);
    glUniform4f(nStep, fPxX, 0.0f, fNear, 1.0f);
    glUniform4f(nFog, 0.0f, 0.0f, 1.0f, 0.0f);
    Quad();

    glBindFramebuffer(nFramebuffer, nDraw);
    glBindTexture(GL_TEXTURE_2D, aTex[1]);
    glUniform4f(nStep, 0.0f, fPxY, fNear, fAoStrength);
    glUniform4f(nFog, fMode, fStart, fEnd, fDensity);
    glEnable(GL_STENCIL_TEST);
    glStencilFunc(GL_NOTEQUAL, nModelBit, nModelBit);
    glStencilOp(GL_KEEP, GL_KEEP, GL_KEEP);
    glStencilMask(0);
    glEnable(GL_BLEND);
    glBlendFunc(GL_ZERO, GL_SRC_COLOR);
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_FALSE);
    Quad();
    glDisable(GL_BLEND);
    glDisable(GL_STENCIL_TEST);
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
}

static void Apply()
{
    if ((!bAO && !ShadowsPending()) || (*reinterpret_cast<int32_t*>(g.nRdFlags) & engine::nNoWorldModel))
        return;

    if (hContext != wglGetCurrentContext())
    {
        hContext = wglGetCurrentContext();
        bUsable = hContext && Build();
    }

    const auto* pView = reinterpret_cast<const int32_t*>(g.nViewport);
    const auto* pProj = reinterpret_cast<const float*>(g.nProjection);
    const auto nX = pView[0], nY = pView[1], nW = pView[2], nH = pView[3];
    const auto fNear = -0.5f * pProj[14];
    const auto bDoAO = bAO && nAO;
    const auto bDoShadows = ShadowsPending();
    if (!bUsable || (!bDoAO && !bDoShadows) || nW < 1 || nH < 1 || fNear <= 0.0f)
        return;

    // Taken from the engine's and internalres' own records; asking the driver waits for its worker thread every frame.
    // The engine draws with no program bound.
    const auto nDraw = static_cast<GLint>(SceneFramebuffer());
    const auto nActive = *reinterpret_cast<const int32_t*>(g.nActiveTmu);
    const auto* pBound = reinterpret_cast<const GLuint*>(g.nTextures);

    glPushAttrib(GL_ALL_ATTRIB_BITS);

    if ((nX + nW != nTexW || nY + nH != nTexH) && !Resize(nX + nW, nY + nH))
        bUsable = false;

    if (bUsable)
    {
        glDisable(GL_SCISSOR_TEST);
        glDisable(GL_DEPTH_TEST);
        glDisable(GL_STENCIL_TEST);
        glDisable(GL_ALPHA_TEST);
        glDisable(GL_CULL_FACE);
        glDisable(GL_BLEND);
        glDisable(GL_POLYGON_OFFSET_FILL);
        glDepthMask(GL_FALSE);
        glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
        glPolygonMode(GL_FRONT_AND_BACK, GL_FILL);

        // A framebuffer object may be multisampled, which only a blit can read depth out of.
        auto nDepth = nCopyDepth;
        glActiveTexture(nTexture0 + 1);
        if (nDraw)
        {
            nDepth = nBlitDepth;
            glBindFramebuffer(nReadFramebuffer, nDraw);
            glBindFramebuffer(nDrawFramebuffer, nDepthFrame);
            glBlitFramebuffer(nX, nY, nX + nW, nY + nH, nX, nY, nX + nW, nY + nH, GL_DEPTH_BUFFER_BIT, GL_NEAREST);
        }
        else
        {
            glBindTexture(GL_TEXTURE_2D, nCopyDepth);
            glCopyTexSubImage2D(GL_TEXTURE_2D, 0, nX, nY, nX, nY, nW, nH);
        }
        glBindTexture(GL_TEXTURE_2D, nDepth);
        glActiveTexture(nTexture0);

        const auto fPxX = 1.0f / static_cast<float>(nTexW);
        const auto fPxY = 1.0f / static_cast<float>(nTexH);
        const auto fAx = 2.0f * static_cast<float>(nTexW) / static_cast<float>(nW);
        const auto fAy = 2.0f * static_cast<float>(nTexH) / static_cast<float>(nH);
        const auto fBx = -2.0f * static_cast<float>(nX) / static_cast<float>(nW) - 1.0f;
        const auto fBy = -2.0f * static_cast<float>(nY) / static_cast<float>(nH) - 1.0f;

        glViewport(nX, nY, nW, nH);

        if (bDoShadows)
        {
            DrawShadows(nDraw, pProj, nX, nY, nW, nH, fPxX, fPxY, fAx, fAy, fBx, fBy);
            glViewport(nX, nY, nW, nH);
        }
        if (bDoAO)
            AmbientOcclusionPass(nDraw, fNear, pProj, fPxX, fPxY, fAx, fAy, fBx, fBy);
    }

    glUseProgram(0);
    glBindFramebuffer(nFramebuffer, nDraw);
    glPopAttrib();

    for (int32_t i = 0; i < 2; ++i)
    {
        glActiveTexture(nTexture0 + i);
        glBindTexture(GL_TEXTURE_2D, pBound[i]);
    }
    glActiveTexture(nTexture0 + nActive);
}

static float Sort(uintptr_t nShader)
{
    return *reinterpret_cast<const float*>(nShader + engine::nShaderSort);
}

static void Cut_Hook(SafetyHookContext& ctx)
{
    const auto nOld = *reinterpret_cast<uintptr_t*>(ctx.esp + 0x14);
    if (!bDone && Sort(nOld) <= engine::fLastOpaqueSort && Sort(ctx.ebp) > engine::fLastOpaqueSort)
    {
        bDone = true;
        Apply();
    }
}

// World surfaces write their mark too, or a wall drawn over a model would keep the model's.
static void Surface_Hook(SafetyHookContext& ctx)
{
    if (!bAO && !ShadowsEnabled())
        return;

    const bool bModel = *reinterpret_cast<const uint32_t*>(ctx.esp + engine::nEntityLocal) != g.nWorldEntity;
    const auto* pSurface = **reinterpret_cast<const int32_t***>(ctx.esp + engine::nSurfaceLocal);
    const bool bModelSurface = *pSurface >= engine::nFirstModelSurface && *pSurface <= engine::nLastModelSurface;
    const GLuint nMark = (bModel ? nModelBit : 0) | (bModelSurface ? nNoReceiveBit : 0);
    if (nMark == nMarked)
        return;

    if (!bMarking)
    {
        bMarking = true;
        glEnable(GL_STENCIL_TEST);
        glStencilOp(GL_KEEP, GL_KEEP, GL_REPLACE);
        glStencilMask(nMarkBits);
    }
    glStencilFunc(GL_ALWAYS, nMark, nMarkBits);
    nMarked = nMark;
}

static void End_Hook(SafetyHookContext& ctx)
{
    const auto nLast = *reinterpret_cast<uintptr_t*>(ctx.esp + 0x14);
    if (!bDone && nLast && Sort(nLast) <= engine::fLastOpaqueSort)
        Apply();

    if (bMarking)
    {
        bMarking = false;
        nMarked = 0;
        glDisable(GL_STENCIL_TEST);
        glPushAttrib(GL_SCISSOR_BIT | GL_STENCIL_BUFFER_BIT);
        glDisable(GL_SCISSOR_TEST);
        glClearStencil(0);
        glClear(GL_STENCIL_BUFFER_BIT);
        glPopAttrib();
        glStencilMask(0xFF);
    }
    bDone = false;
    EndShadowFrame();
}

static void InstallHooks()
{
    if (!WaitUntil([]() { return Matches(g.nCut, engine::bCut, sizeof(engine::bCut)) && Matches(g.nEnd, g.bEnd, sizeof(g.bEnd)) &&
        Matches(g.nSurface, engine::bSurface, sizeof(engine::bSurface)); }))
        return;

    CutHook = safetyhook::create_mid(reinterpret_cast<void*>(g.nCut), Cut_Hook);
    EndHook = safetyhook::create_mid(reinterpret_cast<void*>(g.nEnd), End_Hook);
    SurfaceHook = safetyhook::create_mid(reinterpret_cast<void*>(g.nSurface), Surface_Hook);
}

class PostProcess
{
public:
    PostProcess()
    {
        PavlovFix::onInitEvent() += []()
        {
            BindBool(bAO, PREF_SSAO);
            std::thread(InstallHooks).detach();
        };
    }
} PostProcess;
