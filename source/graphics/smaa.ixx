module;

#include <common.hxx>
#include <gl/GL.h>
#include <iterator>
#include <vector>
#include <smaa_shader.h>
#include <smaa_textures.h>

#pragma comment(lib, "opengl32.lib")

export module smaa;

import common;
import settings;
import logging;

// SMAA over the finished frame, HUD included, at the size it was rendered. Runs from GLimp_EndFrame ahead
// of the swap, so the gamma pass and the F10 panel land on top of it.
namespace engine
{
    struct Addresses
    {
        // glState.currenttmu and currenttextures, the engine's own record of what is bound.
        uintptr_t nActiveTmu;
        uintptr_t nTextures;
    };

    constexpr Addresses kBase{ 0x015345A0, 0x015345A8 };
    constexpr Addresses kUO{ 0x047BDEE0, 0x047BDEE8 };
    constexpr Addresses kBaseMP{ 0x0199BAA0, 0x0199BAA8 };
    constexpr Addresses kUOMP{ 0x04899E80, 0x04899E88 };
}

static const auto& g = ForGame(engine::kBase, engine::kUO, engine::kBaseMP, engine::kUOMP);

static constexpr GLenum nFragmentShader   = 0x8B30;
static constexpr GLenum nVertexShader     = 0x8B31;
static constexpr GLenum nCompileStatus    = 0x8B81;
static constexpr GLenum nLinkStatus       = 0x8B82;
static constexpr GLenum nTexture0         = 0x84C0;
static constexpr GLenum nClampToEdge      = 0x812F;
static constexpr GLenum nFramebuffer      = 0x8D40;
static constexpr GLenum nReadFramebuffer  = 0x8CA8;
static constexpr GLenum nColorAttachment0 = 0x8CE0;
static constexpr GLenum nComplete         = 0x8CD5;
static constexpr GLenum nRGBA8            = 0x8058;
static constexpr GLenum nRG8              = 0x822B;
static constexpr GLenum nR8               = 0x8229;
static constexpr GLenum nRG               = 0x8227;

// smaa_textures.h: area 160 x 560 in two channels, search 64 x 16 in one.
static constexpr GLsizei nAreaW = 160;
static constexpr GLsizei nAreaH = 560;
static constexpr GLsizei nSearchW = 64;
static constexpr GLsizei nSearchH = 16;
static_assert(sizeof(kSmaaArea) == nAreaW * nAreaH * 2);
static_assert(sizeof(kSmaaSearch) == nSearchW * nSearchH);

// The same settings as the recomps.
static const char* szConfig =
    "#version 130\n"
    "uniform vec4 metrics;\n"
    "#define SMAA_RT_METRICS metrics\n"
    "#define SMAA_GLSL_3\n"
    "#define SMAA_THRESHOLD 0.05\n"
    "#define SMAA_MAX_SEARCH_STEPS 16\n"
    "#define SMAA_MAX_SEARCH_STEPS_DIAG 8\n"
    "#define SMAA_CORNER_ROUNDING 25\n";

struct Pass
{
    const char* szVertex;
    const char* szFragment;
};

// Edges from the frame's luma, blend weights from the edges and both lookups, then the frame blended.
static constexpr Pass aPasses[] =
{
    {
        "out vec2 uv; out vec4 o[3];"
        "void main() { gl_Position = gl_Vertex; uv = gl_Vertex.xy * 0.5 + 0.5; SMAAEdgeDetectionVS(uv, o); }",
        "uniform sampler2D t0; in vec2 uv; in vec4 o[3];"
        "void main() { gl_FragColor = vec4(SMAALumaEdgeDetectionPS(uv, o, t0), 0.0, 0.0); }",
    },
    {
        "out vec2 uv; out vec2 pix; out vec4 o[3];"
        "void main() { gl_Position = gl_Vertex; uv = gl_Vertex.xy * 0.5 + 0.5; SMAABlendingWeightCalculationVS(uv, pix, o); }",
        "uniform sampler2D t0; uniform sampler2D t1; uniform sampler2D t2; in vec2 uv; in vec2 pix; in vec4 o[3];"
        "void main() { gl_FragColor = SMAABlendingWeightCalculationPS(uv, pix, o, t0, t1, t2, vec4(0.0)); }",
    },
    {
        "out vec2 uv; out vec4 o;"
        "void main() { gl_Position = gl_Vertex; uv = gl_Vertex.xy * 0.5 + 0.5; SMAANeighborhoodBlendingVS(uv, o); }",
        "uniform sampler2D t0; uniform sampler2D t1; in vec2 uv; in vec4 o;"
        "void main() { gl_FragColor = SMAANeighborhoodBlendingPS(uv, o, t0, t1); }",
    },
};

static constexpr const char* aSamplers[] = { "t0", "t1", "t2" };

using fnCreateShader  = GLuint(APIENTRY*)(GLenum);
using fnShaderSource  = void(APIENTRY*)(GLuint, GLsizei, const char**, const GLint*);
using fnUint          = void(APIENTRY*)(GLuint);
using fnCreateProgram = GLuint(APIENTRY*)();
using fnAttachShader  = void(APIENTRY*)(GLuint, GLuint);
using fnGetiv         = void(APIENTRY*)(GLuint, GLenum, GLint*);
using fnInfoLog       = void(APIENTRY*)(GLuint, GLsizei, GLsizei*, char*);
using fnEnum          = void(APIENTRY*)(GLenum);
using fnUniformLoc    = GLint(APIENTRY*)(GLuint, const char*);
using fnUniform1i     = void(APIENTRY*)(GLint, GLint);
using fnUniform4f     = void(APIENTRY*)(GLint, GLfloat, GLfloat, GLfloat, GLfloat);
using fnGen           = void(APIENTRY*)(GLsizei, GLuint*);
using fnBind          = void(APIENTRY*)(GLenum, GLuint);
using fnAttachTex     = void(APIENTRY*)(GLenum, GLenum, GLenum, GLuint, GLint);
using fnCheck         = GLenum(APIENTRY*)(GLenum);

static fnCreateShader glCreateShader{};
static fnShaderSource glShaderSource{};
static fnUint glCompileShader{};
static fnGetiv glGetShaderiv{};
static fnInfoLog glGetShaderInfoLog{};
static fnCreateProgram glCreateProgram{};
static fnAttachShader glAttachShader{};
static fnUint glLinkProgram{};
static fnGetiv glGetProgramiv{};
static fnUint glUseProgram{};
static fnEnum glActiveTexture{};
static fnUniformLoc glGetUniformLocation{};
static fnUniform1i glUniform1i{};
static fnUniform4f glUniform4f{};
static fnGen glGenFramebuffers{};
static fnBind glBindFramebuffer{};
static fnAttachTex glFramebufferTexture2D{};
static fnCheck glCheckFramebufferStatus{};

static bool bEnabled = false;
static bool bUsable = false;
static HGLRC hContext{};
static GLuint aPrograms[std::size(aPasses)]{};
static GLint aMetrics[std::size(aPasses)]{};
static GLuint nColor = 0;
static GLuint nEdges = 0;
static GLuint nWeights = 0;
static GLuint nArea = 0;
static GLuint nSearch = 0;
static GLuint nEdgesFrame = 0;
static GLuint nWeightsFrame = 0;
static GLsizei nWidth = 0;
static GLsizei nHeight = 0;

template<class T>
static T Get(const char* szName, const char* szAlt = nullptr)
{
    const auto p = wglGetProcAddress(szName);
    return reinterpret_cast<T>(p || !szAlt ? p : wglGetProcAddress(szAlt));
}

static bool Load()
{
    glCreateShader = Get<fnCreateShader>("glCreateShader");
    glShaderSource = Get<fnShaderSource>("glShaderSource");
    glCompileShader = Get<fnUint>("glCompileShader");
    glGetShaderiv = Get<fnGetiv>("glGetShaderiv");
    glGetShaderInfoLog = Get<fnInfoLog>("glGetShaderInfoLog");
    glCreateProgram = Get<fnCreateProgram>("glCreateProgram");
    glAttachShader = Get<fnAttachShader>("glAttachShader");
    glLinkProgram = Get<fnUint>("glLinkProgram");
    glGetProgramiv = Get<fnGetiv>("glGetProgramiv");
    glUseProgram = Get<fnUint>("glUseProgram");
    glActiveTexture = Get<fnEnum>("glActiveTexture");
    glGetUniformLocation = Get<fnUniformLoc>("glGetUniformLocation");
    glUniform1i = Get<fnUniform1i>("glUniform1i");
    glUniform4f = Get<fnUniform4f>("glUniform4f");
    glGenFramebuffers = Get<fnGen>("glGenFramebuffers", "glGenFramebuffersEXT");
    glBindFramebuffer = Get<fnBind>("glBindFramebuffer", "glBindFramebufferEXT");
    glFramebufferTexture2D = Get<fnAttachTex>("glFramebufferTexture2D", "glFramebufferTexture2DEXT");
    glCheckFramebufferStatus = Get<fnCheck>("glCheckFramebufferStatus", "glCheckFramebufferStatusEXT");

    return glCreateShader && glShaderSource && glCompileShader && glGetShaderiv && glGetShaderInfoLog &&
        glCreateProgram && glAttachShader && glLinkProgram && glGetProgramiv && glUseProgram && glActiveTexture &&
        glGetUniformLocation && glUniform1i && glUniform4f && glGenFramebuffers && glBindFramebuffer &&
        glFramebufferTexture2D && glCheckFramebufferStatus;
}

// Each stage gets the configuration, the whole reference shader with the other stage's half left out, then its main.
static GLuint Compile(GLenum nType, const char* szMain)
{
    const auto szStage = nType == nVertexShader ? "#define SMAA_INCLUDE_PS 0\n" : "#define SMAA_INCLUDE_VS 0\n";
    std::vector<const char*> aSource{ szConfig, szStage };
    aSource.insert(aSource.end(), std::begin(aSmaaShader), std::end(aSmaaShader));
    aSource.push_back(szMain);

    const auto nShader = glCreateShader(nType);
    glShaderSource(nShader, static_cast<GLsizei>(aSource.size()), aSource.data(), nullptr);
    glCompileShader(nShader);

    GLint nCompiled = 0;
    glGetShaderiv(nShader, nCompileStatus, &nCompiled);
    if (!nCompiled)
    {
        char szLog[1024]{};
        glGetShaderInfoLog(nShader, sizeof(szLog), nullptr, szLog);
        LogWarn("SMAA: shader failed to compile: {}", szLog);
    }
    return nShader;
}

static GLuint Link(const Pass& pass)
{
    const auto nProgram = glCreateProgram();
    glAttachShader(nProgram, Compile(nVertexShader, pass.szVertex));
    glAttachShader(nProgram, Compile(nFragmentShader, pass.szFragment));
    glLinkProgram(nProgram);

    GLint nLinked = 0;
    glGetProgramiv(nProgram, nLinkStatus, &nLinked);
    return nLinked ? nProgram : 0;
}

static void Allocate(GLuint nTexture, GLint nInternal, GLsizei nW, GLsizei nH, GLenum nFormat, const void* pData)
{
    glBindTexture(GL_TEXTURE_2D, nTexture);
    glTexImage2D(GL_TEXTURE_2D, 0, nInternal, nW, nH, 0, nFormat, GL_UNSIGNED_BYTE, pData);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, nClampToEdge);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, nClampToEdge);
}

// vid_restart makes a new context.
static bool Build()
{
    if (!Load())
    {
        LogWarn("SMAA: driver has no OpenGL 3.0 shaders or framebuffer objects");
        return false;
    }

    for (size_t i = 0; i < std::size(aPasses); ++i)
    {
        aPrograms[i] = Link(aPasses[i]);
        if (!aPrograms[i])
        {
            LogWarn("SMAA: pass {} failed to link", i);
            return false;
        }

        glUseProgram(aPrograms[i]);
        for (GLint nUnit = 0; nUnit < static_cast<GLint>(std::size(aSamplers)); ++nUnit)
            glUniform1i(glGetUniformLocation(aPrograms[i], aSamplers[nUnit]), nUnit);
        aMetrics[i] = glGetUniformLocation(aPrograms[i], "metrics");
    }
    glUseProgram(0);

    glGenTextures(1, &nColor);
    glGenTextures(1, &nEdges);
    glGenTextures(1, &nWeights);
    glGenTextures(1, &nArea);
    glGenTextures(1, &nSearch);
    glGenFramebuffers(1, &nEdgesFrame);
    glGenFramebuffers(1, &nWeightsFrame);
    Allocate(nArea, nRG8, nAreaW, nAreaH, nRG, kSmaaArea);
    Allocate(nSearch, nR8, nSearchW, nSearchH, GL_RED, kSmaaSearch);
    nWidth = nHeight = 0;

    LogInfo("SMAA: ready");
    return true;
}

static bool Resize(GLsizei nW, GLsizei nH)
{
    nWidth = nW;
    nHeight = nH;

    Allocate(nColor, nRGBA8, nW, nH, GL_RGBA, nullptr);
    Allocate(nEdges, nRG8, nW, nH, nRG, nullptr);
    Allocate(nWeights, nRGBA8, nW, nH, GL_RGBA, nullptr);

    auto bOk = true;
    for (const auto& [nFrame, nTexture] : { std::pair{ nEdgesFrame, nEdges }, std::pair{ nWeightsFrame, nWeights } })
    {
        glBindFramebuffer(nFramebuffer, nFrame);
        glFramebufferTexture2D(nFramebuffer, nColorAttachment0, GL_TEXTURE_2D, nTexture, 0);
        bOk = bOk && glCheckFramebufferStatus(nFramebuffer) == nComplete;
    }

    LogInfo("SMAA: {}x{}", nW, nH);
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

static void Bind(GLuint nUnit, GLuint nTexture)
{
    glActiveTexture(nTexture0 + nUnit);
    glBindTexture(GL_TEXTURE_2D, nTexture);
}

static void Draw(size_t nPass)
{
    const auto fW = static_cast<float>(nWidth);
    const auto fH = static_cast<float>(nHeight);
    glUseProgram(aPrograms[nPass]);
    glUniform4f(aMetrics[nPass], 1.0f / fW, 1.0f / fH, fW, fH);
    Quad();
}

static void DrawPasses(GLuint nFrame)
{
    glDisable(GL_SCISSOR_TEST);
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_STENCIL_TEST);
    glDisable(GL_ALPHA_TEST);
    glDisable(GL_CULL_FACE);
    glDisable(GL_BLEND);
    glDepthMask(GL_FALSE);
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    glPolygonMode(GL_FRONT_AND_BACK, GL_FILL);
    glViewport(0, 0, nWidth, nHeight);
    glClearColor(0.0f, 0.0f, 0.0f, 0.0f);

    // A multisampled window resolves as it is copied.
    glBindFramebuffer(nReadFramebuffer, nFrame);
    Bind(0, nColor);
    glCopyTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, 0, 0, nWidth, nHeight);

    glBindFramebuffer(nFramebuffer, nEdgesFrame);
    glClear(GL_COLOR_BUFFER_BIT);
    Draw(0);

    glBindFramebuffer(nFramebuffer, nWeightsFrame);
    glClear(GL_COLOR_BUFFER_BIT);
    Bind(0, nEdges);
    Bind(1, nArea);
    Bind(2, nSearch);
    Draw(1);

    glBindFramebuffer(nFramebuffer, nFrame);
    Bind(0, nColor);
    Bind(1, nWeights);
    Draw(2);
}

// nFrame holds the finished frame, 0 for the window; the result is written back into it.
export void ApplySmaa(GLuint nFrame, GLsizei nW, GLsizei nH)
{
    if (!bEnabled || nW < 1 || nH < 1)
        return;

    if (hContext != wglGetCurrentContext())
    {
        hContext = wglGetCurrentContext();
        bUsable = hContext && Build();
    }
    if (!bUsable)
        return;

    // Taken from the engine's own record; asking the driver waits for its worker thread every frame.
    const auto nActive = *reinterpret_cast<const int32_t*>(g.nActiveTmu);
    const auto* pBound = reinterpret_cast<const GLuint*>(g.nTextures);

    glPushAttrib(GL_ALL_ATTRIB_BITS);

    if ((nW != nWidth || nH != nHeight) && !Resize(nW, nH))
    {
        LogWarn("SMAA: the driver refused {}x{} targets, SMAA is off", nW, nH);
        bUsable = false;
    }

    if (bUsable)
        DrawPasses(nFrame);

    glUseProgram(0);
    glBindFramebuffer(nFramebuffer, nFrame);
    glPopAttrib();

    Bind(2, 0);
    Bind(1, pBound[1]);
    Bind(0, pBound[0]);
    glActiveTexture(nTexture0 + nActive);
}

class Smaa
{
public:
    Smaa()
    {
        PavlovFix::onInitEvent() += []()
        {
            BindBool(bEnabled, PREF_SMAA);
        };
    }
} Smaa;
