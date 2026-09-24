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

// Ambient occlusion, volumetric fog and sun shadows. All run inside RB_RenderDrawSurfList once the last depth writing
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
        // backEnd.viewParms or.origin and or.axis, viewport and projection, backEnd.refdef rdflags.
        uintptr_t nView;
        uintptr_t nViewport;
        uintptr_t nProjection;
        uintptr_t nRdFlags;
        // Blended fog state, then the sky shader's sun colour and direction.
        uintptr_t nFog;
        uintptr_t nSunColor;
        uintptr_t nSunDir;
        // glState.currenttmu and currenttextures, the engine's own record of what is bound (GL_SelectTexture 0x4F3810).
        uintptr_t nActiveTmu;
        uintptr_t nTextures;
    };

    constexpr Addresses kBase{ 0x004CC779, 0x004CCB3B, { 0xA1, 0x48, 0x95, 0x54, 0x01 }, 0x01549828, 0x01549950, 0x01549970, 0x015496EC,
        0x01535920, 0x015364A4, 0x015364B0, 0x015345A0, 0x015345A8 };
    constexpr Addresses kUO{ 0x004D78C9, 0x004D7C96, { 0xA1, 0xAC, 0xCB, 0x7B, 0x04 }, 0x047A7568, 0x047A7690, 0x047A76B0, 0x047A742C,
        0x047A8F80, 0x047A9B04, 0x047A9B10, 0x047BDEE0, 0x047BDEE8 };

    struct Fog
    {
        int32_t nMode;
        int32_t aPad[3];
        float aColor[4];
        float fStart;
        float fEnd;
        float fPad;
        float fDensity;
        int32_t nEnabled;
    };

    constexpr uint8_t bCut[] = { 0x8B, 0x4C, 0x24, 0x14, 0x8B, 0x51, 0x4C, 0x8B, 0x45, 0x4C };
    constexpr uintptr_t nShaderSort = 0x58;
    constexpr float fLastOpaqueSort = 8.0f;
    constexpr int32_t nNoWorldModel = 1;
}

static const auto& g = ForGame(engine::kBase, engine::kUO);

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
    "vec3 P(vec2 t) { return vec3(t * k.xy + k.zw, 1.0) * (s.z / (1.0 - Z(t))); }"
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

// Depth aware 9 tap blur. s is step, znear, f is fog mode, start, end, density.
static const char* szBlur =
    "uniform sampler2D a;"
    "uniform sampler2D d;"
    "uniform vec4 s;"
    "uniform vec2 px;"
    "uniform vec4 f;"
    "float L(vec2 t) { return s.z / (1.0 - min(texture2D(d, t).r, 0.99999)); }"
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
    "    gl_FragColor = vec4(mix(1.0, sum / w, fg));"
    "}";

// Fraction of sky along the line from this pixel to the sun, at half resolution. s is texel, sun uv.
static const char* szShafts =
    "uniform sampler2D d;"
    "uniform vec4 s;"
    "void main()"
    "{"
    "    vec2 u = gl_FragCoord.xy * 2.0 * s.xy;"
    "    vec2 t = (s.zw - u) / 64.0;"
    "    float a = 0.0;"
    "    float n = 0.0;"
    "    float w = 1.0;"
    "    for (int i = 0; i < 64; i++)"
    "    {"
    "        a += step(0.99998, texture2D(d, u).r) * w;"
    "        n += w;"
    "        w *= 0.96;"
    "        u += t;"
    "    }"
    "    gl_FragColor = vec4(a / n);"
    "}";

// Height fog below the eye plus sun haze through the shafts, premultiplied.
// z is proj 10, proj 14, far distance, height falloff. c is fog colour and density, sc sun colour and haze density, sd sun direction and shaft weight.
static const char* szFog =
    "uniform sampler2D a;"
    "uniform sampler2D d;"
    "uniform vec2 px;"
    "uniform vec4 k;"
    "uniform vec4 z;"
    "uniform vec3 f;"
    "uniform vec3 l;"
    "uniform vec3 h;"
    "uniform vec4 c;"
    "uniform vec4 sc;"
    "uniform vec4 sd;"
    "void main()"
    "{"
    "    vec2 u = gl_FragCoord.xy * px;"
    "    float dd = texture2D(d, u).r;"
    "    if (dd < 0.5) discard;"
    "    vec2 v = u * k.xy + k.zw;"
    "    vec3 r = f - l * v.x + h * v.y;"
    "    float D = dd > 0.99998 ? z.z : clamp(z.y / (2.0 * dd - 1.0 + z.x), 0.0, z.z);"
    "    float L = D * length(r);"
    "    float he = 48.0;"
    "    float dh = r.z * D;"
    "    float hp = max(he + dh, -4000.0);"
    "    float g = abs(dh) > 1.0 ? (exp(-z.w * he) - exp(-z.w * hp)) / (z.w * (hp - he)) : exp(-z.w * he);"
    "    float aH = 1.0 - exp(-c.w * L * g);"
    "    float aS = 1.0 - exp(-sc.w * L);"
    "    float hg = 0.064 / pow(1.36 - 1.2 * dot(normalize(r), sd.xyz), 1.5);"
    "    float vis = mix(0.6, texture2D(a, gl_FragCoord.xy * 0.5 * px).r, sd.w);"
    "    gl_FragColor = vec4(min(aH * c.rgb + aS * hg * vis * sc.rgb, 1.0), aH);"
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

static bool bAO = false;
static bool bFog = false;
static bool bDone = false;
static bool bUsable = false;
static HGLRC hContext{};
static GLuint nAO = 0;
static GLuint nBlur = 0;
static GLuint nShafts = 0;
static GLuint nFogPass = 0;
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
    nShafts = Link(szShafts);
    nFogPass = Link(szFog);
    if (nAO && !nBlur)
        nAO = 0;
    if (nShafts && !nFogPass)
        nShafts = 0;
    if (!nAO && !nShafts)
        return false;

    GLint nPrevious = 0;
    glGetIntegerv(nCurrentProgram, &nPrevious);
    for (const auto nProgram : { nAO, nBlur, nShafts, nFogPass })
    {
        if (!nProgram)
            continue;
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

static float Dot(const float* a, const float* b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }

static GLint Uniform(GLuint nProgram, const char* szName)
{
    for (const auto& [nId, szKey, nLocation] : aUniforms)
        if (nId == nProgram && szKey == szName)
            return nLocation;
    const auto nLocation = glGetUniformLocation(nProgram, szName);
    aUniforms.emplace_back(nProgram, szName, nLocation);
    return nLocation;
}

static void AmbientOcclusionPass(GLint nDraw, float fNear, const float* pProj, float fPxX, float fPxY, float fAx, float fAy, float fBx, float fBy)
{
    const auto& fog = *reinterpret_cast<const engine::Fog*>(g.nFog);
    const auto fMode = !fog.nEnabled ? 0.0f : fog.nMode == GL_LINEAR ? 1.0f : fog.nMode == GL_EXP ? 2.0f : 3.0f;

    glBindFramebuffer(nFramebuffer, aFrame[0]);
    glUseProgram(nAO);
    glUniform4f(Uniform(nAO, "k"), fAx / pProj[0], fAy / pProj[5], fBx / pProj[0], fBy / pProj[5]);
    glUniform4f(Uniform(nAO, "s"), fPxX, fPxY, fNear, 32.0f);
    Quad();

    glUseProgram(nBlur);
    const auto nStep = Uniform(nBlur, "s");
    const auto nFog = Uniform(nBlur, "f");
    glUniform2f(Uniform(nBlur, "px"), fPxX, fPxY);

    glBindFramebuffer(nFramebuffer, aFrame[1]);
    glBindTexture(GL_TEXTURE_2D, aTex[0]);
    glUniform4f(nStep, fPxX, 0.0f, fNear, 0.0f);
    glUniform4f(nFog, 0.0f, 0.0f, 1.0f, 0.0f);
    Quad();

    glBindFramebuffer(nFramebuffer, nDraw);
    glBindTexture(GL_TEXTURE_2D, aTex[1]);
    glUniform4f(nStep, 0.0f, fPxY, fNear, 0.0f);
    glUniform4f(nFog, fMode, fog.fStart, fog.fEnd, fog.fDensity);
    glEnable(GL_BLEND);
    glBlendFunc(GL_ZERO, GL_SRC_COLOR);
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_FALSE);
    Quad();
    glDisable(GL_BLEND);
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
}

static void FogPass(GLint nDraw, const float* pProj, int32_t nX, int32_t nY, int32_t nW, int32_t nH,
    float fPxX, float fPxY, float fAx, float fAy, float fBx, float fBy)
{
    const auto* pOrigin = reinterpret_cast<const float*>(g.nView);
    const auto* pForward = pOrigin + 3;
    const auto* pLeft = pOrigin + 6;
    const auto* pUp = pOrigin + 9;
    const auto* pSun = reinterpret_cast<const float*>(g.nSunDir);
    const auto* pSunColor = reinterpret_cast<const float*>(g.nSunColor);
    const auto& fog = *reinterpret_cast<const engine::Fog*>(g.nFog);

    // Linear cull fog is turned into a density that is about 80% thick at its end.
    auto fSigma = 0.0f, fFar = 8192.0f;
    if (fog.nEnabled)
    {
        fSigma = fog.nMode == GL_LINEAR ? 1.5f / (std::max)(fog.fEnd, 1.0f) : fog.fDensity;
        fFar = fog.nMode == GL_LINEAR ? fog.fEnd : 3.0f / (std::max)(fog.fDensity, 1e-5f);
    }
    fFar = std::clamp(fFar, 256.0f, 16384.0f);

    const auto fBright = (std::max)({ pSunColor[0], pSunColor[1], pSunColor[2], 1e-6f });
    const auto fSunZ = Dot(pSun, pForward);
    auto fShafts = 0.0f;
    if (fSunZ > 0.01f)
    {
        const auto fNdcX = -Dot(pSun, pLeft) / fSunZ * pProj[0];
        const auto fNdcY = Dot(pSun, pUp) / fSunZ * pProj[5];
        fShafts = std::clamp(fSunZ * 4.0f, 0.0f, 1.0f) * std::clamp(2.0f - (std::max)(std::abs(fNdcX), std::abs(fNdcY)), 0.0f, 1.0f);
        if (fShafts > 0.0f)
        {
            glViewport(nX / 2, nY / 2, (nW + 1) / 2, (nH + 1) / 2);
            glBindFramebuffer(nFramebuffer, aFrame[0]);
            glUseProgram(nShafts);
            glUniform4f(Uniform(nShafts, "s"), fPxX, fPxY, (fNdcX - fBx) / fAx, (fNdcY - fBy) / fAy);
            Quad();
            glViewport(nX, nY, nW, nH);
        }
    }

    glBindFramebuffer(nFramebuffer, nDraw);
    glBindTexture(GL_TEXTURE_2D, aTex[0]);
    glUseProgram(nFogPass);
    glUniform2f(Uniform(nFogPass, "px"), fPxX, fPxY);
    glUniform4f(Uniform(nFogPass, "k"), fAx / pProj[0], fAy / pProj[5], fBx / pProj[0], fBy / pProj[5]);
    glUniform4f(Uniform(nFogPass, "z"), pProj[10], pProj[14], fFar, 1.0f / 256.0f);
    glUniform3f(Uniform(nFogPass, "f"), pForward[0], pForward[1], pForward[2]);
    glUniform3f(Uniform(nFogPass, "l"), pLeft[0], pLeft[1], pLeft[2]);
    glUniform3f(Uniform(nFogPass, "h"), pUp[0], pUp[1], pUp[2]);
    glUniform4f(Uniform(nFogPass, "c"), fog.aColor[0], fog.aColor[1], fog.aColor[2], fSigma);
    glUniform4f(Uniform(nFogPass, "sc"), pSunColor[0] / fBright, pSunColor[1] / fBright, pSunColor[2] / fBright,
        (std::max)(fSigma * 0.5f, 1.0f / 12000.0f));
    glUniform4f(Uniform(nFogPass, "sd"), pSun[0], pSun[1], pSun[2], fShafts);
    glEnable(GL_BLEND);
    glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_FALSE);
    Quad();
}

static void Apply()
{
    if ((!bAO && !bFog && !ShadowsPending()) || (*reinterpret_cast<int32_t*>(g.nRdFlags) & engine::nNoWorldModel))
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
    const auto bDoFog = bFog && nShafts;
    const auto bDoShadows = ShadowsPending();
    if (!bUsable || (!bDoAO && !bDoFog && !bDoShadows) || nW < 1 || nH < 1 || fNear <= 0.0f)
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
        if (bDoFog)
            FogPass(nDraw, pProj, nX, nY, nW, nH, fPxX, fPxY, fAx, fAy, fBx, fBy);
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

static void End_Hook(SafetyHookContext& ctx)
{
    const auto nLast = *reinterpret_cast<uintptr_t*>(ctx.esp + 0x14);
    if (!bDone && nLast && Sort(nLast) <= engine::fLastOpaqueSort)
        Apply();
    bDone = false;
    EndShadowFrame();
}

// The exe arrives packed, so the engine's code only shows up once its own stub has run.
static void InstallHooks()
{
    for (int32_t i = 0; i < 3000; ++i)
    {
        if (memcmp(reinterpret_cast<void*>(g.nCut), engine::bCut, sizeof(engine::bCut)) == 0 &&
            memcmp(reinterpret_cast<void*>(g.nEnd), g.bEnd, sizeof(g.bEnd)) == 0)
        {
            CutHook = safetyhook::create_mid(reinterpret_cast<void*>(g.nCut), Cut_Hook);
            EndHook = safetyhook::create_mid(reinterpret_cast<void*>(g.nEnd), End_Hook);
            return;
        }

        Sleep(5);
    }
}

class PostProcess
{
public:
    PostProcess()
    {
        PavlovFix::onInitEvent() += []()
        {
            BindBool(bAO, PREF_SSAO);
            BindBool(bFog, PREF_VOLUMETRICFOG);
            std::thread(InstallHooks).detach();
        };
    }
} PostProcess;
