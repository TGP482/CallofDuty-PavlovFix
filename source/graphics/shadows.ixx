module;

#include <common.hxx>
#include <gl/GL.h>
#include <cstring>
#include <vector>
#include <tuple>
#include <optional>

#pragma comment(lib, "opengl32.lib")

export module shadows;

import common;
import settings;

// Sun shadows built like Call of Duty 2's shadow cookies. Each model surface's opaque triangles are copied out of tess
// or read from the model, the nearest are rendered from the sun into small blurred tiles, and the scene behind each is
// darkened by its tile.
namespace engine
{
    struct Addresses
    {
        // backEnd.viewParms or.origin and or.axis, backEnd.refdef rdflags, tr.sunDirection, tr.world.
        uintptr_t nView;
        uintptr_t nRdFlags;
        uintptr_t nSunDir;
        uintptr_t nWorld;
        // Blended fog state.
        uintptr_t nFog;
        // backEnd.currentEntity, refdef entities, or.modelMatrix, viewParms.world.modelMatrix, tess.shader.
        uintptr_t nCurrentEntity;
        uintptr_t nEntities;
        uintptr_t nModelMatrix;
        uintptr_t nViewMatrix;
        uintptr_t nTessShader;
        // tr.worldEntity, then RB_EndSurface and the tess xyz, component count, index and vertex counts, indexes.
        uintptr_t nWorldEntity;
        // The two surface calls in RB_RenderDrawSurfList and the instructions after them, then glState.currenttextures.
        uintptr_t aSurfaceCall[2];
        uintptr_t aSurfaceReturn[2];
        uintptr_t nTextureCache;
        uintptr_t nTessXyz;
        uintptr_t nTessComponents;
        uintptr_t nTessIndexCount;
        uintptr_t nTessVertexCount;
        uintptr_t nTessIndexes;
        // Byte per model part naming the bone its rigid surfaces ride on (0x506DD0, UO 0x50C370).
        uintptr_t nPartBone;
        // Model field holding the bounds, as the entity cull reads them (0x4D8910, UO 0x4E3B60).
        uintptr_t nModelInfo;
        // The refdef entity ceiling, MAX_REFENTITIES.
        uintptr_t nMaxEntities;
        // RE_LoadWorldMap setting tr.world, its last step.
        uintptr_t nWorldStore;
    };

    // tess.indexes is where the surface functions append (0x5070E0 writes 0x01618C40 + numIndexes * 2, UO 0x50C6B0).
    constexpr Addresses kBase
    {
        0x01549828, 0x015496EC, 0x015364B0, 0x01535A34,
        0x01535920,
        0x01549B3C, 0x015497F8, 0x01549AC4, 0x015498E0, 0x017F0C70,
        0x01535D6C,
        { 0x004CC6EC, 0x004CCB06 }, { 0x004CC6F3, 0x004CCB0D }, 0x015345A8,
        0x01630C40, 0x017F0C60, 0x017F0C84, 0x017F0C88, 0x01618C40,
        0x50,
        0x18,
        0x800,
        0x004D3998,
    };

    constexpr Addresses kUO
    {
        0x047A7568, 0x047A742C, 0x047A9B10, 0x047A9094,
        0x047A8F80,
        0x047A787C, 0x047A7538, 0x047A7804, 0x047A7620, 0x04699830,
        0x047A93CC,
        { 0x004D783C, 0x004D7C61 }, { 0x004D7843, 0x004D7C68 }, 0x047BDEE8,
        0x03899800, 0x04699820, 0x04699844, 0x04699848, 0x037D9800,
        0x54,
        0x1C,
        0x800,
        0x004DE9C9,
    };

    // Multiplayer's renderer carries United Offensive's model layout and half the entities.
    constexpr Addresses kBaseMP
    {
        0x01999FC8, 0x01999E8C, 0x0199D9B0, 0x0199CF34,
        0x0199CE20,
        0x0199A2DC, 0x01999F98, 0x0199A264, 0x0199A080, 0x01B88C10,
        0x0199D26C,
        { 0x004B930C, 0x004B9726 }, { 0x004B9313, 0x004B972D }, 0x0199BAA8,
        0x019C8BE0, 0x01B88C00, 0x01B88C24, 0x01B88C28, 0x019B0BE0,
        0x54,
        0x1C,
        0x400,
        0x005020B2,
    };

    constexpr Addresses kUOMP
    {
        0x0489A288, 0x0489A14C, 0x04885AB0, 0x04885034,
        0x04884F20,
        0x0489A59C, 0x0489A258, 0x0489A524, 0x0489A340, 0x04844D70,
        0x0488536C,
        { 0x004BECEC, 0x004BF111 }, { 0x004BECF3, 0x004BF118 }, 0x04899E88,
        0x03A44D40, 0x04844D60, 0x04844D84, 0x04844D88, 0x03984D40,
        0x54,
        0x1C,
        0x400,
        0x0050E729,
    };

    constexpr uintptr_t nShaderSort = 0x58;
    // Shader owned vertex buffer. Its iterators draw tess.indexes out of it and leave tess.xyz stale.
    constexpr uintptr_t nShaderBuffer = 0x18C;
    constexpr float fLastOpaqueSort = 8.0f;
    constexpr int32_t nNoWorldModel = 1;
    // Stage count, stages and each stage's GL state bits; 0x70000000 is the alpha test GL_State (0x4CB710) turns on.
    // Leaf cards and fences would cast solid quads, so alpha tested surfaces cast nothing.
    constexpr uintptr_t nShaderStages = 0x150;
    constexpr uintptr_t nShaderStage = 0x154;
    constexpr uintptr_t nStageState = 0x684;
    constexpr uint32_t nAlphaTest = 0x70000000;

    // trRefEntity_t size and renderfx; depth hack and first person models cast nothing.
    constexpr uintptr_t nEntitySize = 0x2B8;
    constexpr uintptr_t nRenderFx = 0x04;
    constexpr uint32_t nNoShadowFx = 0x1C;
    // refdef num_entities sits just before the entities pointer.
    constexpr uintptr_t nEntityCount = 4;
    // refdef time in milliseconds sits just before rdflags.
    constexpr uintptr_t nSceneTime = 4;

    // An xmodel entity's axis and origin, model, and the cull result 0x4D8D80 leaves (2 is culled, 0x5069C2 skips it).
    // Its box is the model bounds scaled by the longest axis and moved to the origin, nothing rotated.
    constexpr int32_t nXModel = 1;
    constexpr uintptr_t nEntityAxis = 0x1C;
    constexpr uintptr_t nEntityOrigin = 0x44;
    constexpr uintptr_t nEntityModel = 0x90;
    constexpr uintptr_t nEntityCull = 0x2B4;
    constexpr int32_t nCulled = 2;
    constexpr uintptr_t nInfoBounds = 0x04;
    constexpr uintptr_t nBoundsMin = 0x4C;
    constexpr uintptr_t nBoundsMax = 0x58;

    // Model surfaces are { type, model, xsurface, part }. Types 6, 7 and 8 (picked at 0x506070) draw a rigid xsurface
    // from its vertex buffer, ATI array object or client array under bone * or.modelMatrix and never touch tess.
    constexpr int32_t nFirstRigid = 6;
    constexpr int32_t nLastRigid = 8;
    constexpr uintptr_t nSurfaceModel = 0x04;
    constexpr uintptr_t nSurfaceX = 0x08;
    constexpr uintptr_t nSurfacePart = 0x0C;
    // xsurface vertex and triangle counts, bone byte offset, uint16 indexes, and six float vertices ending in the position.
    constexpr uintptr_t nXVertices = 0x02;
    constexpr uintptr_t nXTriangles = 0x04;
    constexpr uintptr_t nXBoneOffset = 0x06;
    constexpr uintptr_t nXIndexes = 0x1C;
    constexpr uintptr_t nXPositions = 0x20;
    constexpr int32_t nXStride = 6;
    constexpr int32_t nXPosition = 3;
    // Model's bone matrices, 4x4 rows from +0x30.
    constexpr uintptr_t nModelBones = 0x04;
    constexpr uintptr_t nBoneBase = 0x30;
    constexpr uintptr_t nBoneSize = 0x40;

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

    // world_t ambient, direct sun and diffuse sun colours from the worldspawn keys.
    constexpr uintptr_t nAmbient = 0xD8;
    constexpr uintptr_t nSunDirect = 0xE8;
    constexpr uintptr_t nSunDiffuse = 0xF8;
}

static const auto& g = ForGame(engine::kBase, engine::kUO, engine::kBaseMP, engine::kUOMP);

static constexpr GLenum nFragmentShader   = 0x8B30;
static constexpr GLenum nVertexShader     = 0x8B31;
static constexpr GLenum nLinkStatus       = 0x8B82;
static constexpr GLenum nTexture0         = 0x84C0;
static constexpr GLenum nClampToEdge      = 0x812F;
static constexpr GLenum nFramebuffer      = 0x8D40;
static constexpr GLenum nColorAttachment0 = 0x8CE0;
static constexpr GLenum nDepthAttachment  = 0x8D00;
static constexpr GLenum nComplete         = 0x8CD5;
static constexpr GLenum nDepth24          = 0x81A6;
static constexpr GLenum nRGBA8            = 0x8058;
static constexpr GLenum nArrayBuffer      = 0x8892;
static constexpr GLenum nElementBuffer    = 0x8893;
static constexpr GLenum nMaxTexCoords     = 0x8871;
static constexpr GLenum nSecondaryArray   = 0x845E;
static constexpr GLenum nFogCoordArray    = 0x8457;
static constexpr GLenum nStreamDraw       = 0x88E0;

static const char* szVertex = "void main() { gl_Position = gl_Vertex; }";

// World position into the cookie's clip space; the fourth row is the depth along the sun that receivers compare against.
static const char* szCasterVertex =
    "uniform vec4 r[4];"
    "varying float c;"
    "void main()"
    "{"
    "    vec4 p = vec4(gl_Vertex.xyz, 1.0);"
    "    gl_Position = vec4(dot(r[0], p), dot(r[1], p), dot(r[2], p), 1.0);"
    "    c = dot(r[3], p);"
    "}";

static const char* szCaster = "varying float c; void main() { gl_FragColor = vec4(c, c, c, 1.0); }";

// Four tap cross over the atlas, shifted half a texel so bilinear filtering widens it. The ring round each tile stays clear.
static const char* szCookieBlur =
    "uniform sampler2D a;"
    "uniform vec4 s;"
    "void main()"
    "{"
    "    vec2 q = mod(gl_FragCoord.xy - 0.5, 128.0);"
    "    if (q.x < 0.5 || q.y < 0.5 || q.x > 126.5 || q.y > 126.5) discard;"
    "    vec2 u = (gl_FragCoord.xy + s.z) * s.xy;"
    "    gl_FragColor = 0.25 * (texture2D(a, u - vec2(s.x, 0.0)) + texture2D(a, u + vec2(s.x, 0.0)) +"
    "        texture2D(a, u - vec2(0.0, s.y)) + texture2D(a, u + vec2(0.0, s.y)));"
    "}";

// Rebuilds the world position, then darkens it by every cookie it falls behind. m holds three rows per cookie
// (tile u, tile v, depth along the sun), t the tile origin and strength; q names the caster seen at this pixel.
static const char* szReceiver =
    "uniform sampler2D a;"
    "uniform sampler2D d;"
    "uniform vec2 px;"
    "uniform vec4 k;"
    "uniform vec2 z;"
    "uniform vec3 o;"
    "uniform vec3 f;"
    "uniform vec3 l;"
    "uniform vec3 h;"
    "uniform vec2 ts;"
    "uniform int n;"
    "uniform vec4 m[72];"
    "uniform vec4 t[24];"
    "uniform sampler2D q;"
    "uniform vec4 fg;"
    "uniform vec3 sl;"
    "uniform vec2 sh;"
    "void main()"
    "{"
    "    vec2 u = gl_FragCoord.xy * px;"
    "    float dd = texture2D(d, u).r;"
    "    if (dd < 0.5 || dd > 0.99998) discard;"
    "    vec2 v = u * k.xy + k.zw;"
    "    float D = z.y / (2.0 * dd - 1.0 + z.x);"
    "    vec4 p = vec4(o + (f - l * v.x + h * v.y) * D, 1.0);"
    "    vec3 nr = normalize(cross(dFdx(p.xyz), dFdy(p.xyz)));"
    "    if (dot(nr, o - p.xyz) < 0.0) nr = -nr;"
    "    float dl = sh.x * max(dot(nr, sl), 0.0);"
    "    float fv = 1.0;"
    "    if (fg.x == 1.0) fv = clamp((fg.z - D) / (fg.z - fg.y), 0.0, 1.0);"
    "    else if (fg.x == 2.0) fv = exp(-fg.w * D);"
    "    else if (fg.x == 3.0) fv = exp(-fg.w * fg.w * D * D);"
    "    float w = fv * dl / (dl + sh.y + 0.0001);"
    "    if (w < 0.00196) discard;"
    "    float self = floor(texture2D(q, u).r * 255.0 + 0.5);"
    "    float lit = 1.0;"
    "    for (int i = 0; i < 24; i++)"
    "    {"
    "        if (i >= n) break;"
    "        if (float(i + 1) == self) continue;"
    "        vec2 c = vec2(dot(m[3 * i], p), dot(m[3 * i + 1], p));"
    "        if (c.x < 0.0 || c.y < 0.0 || c.x > 1.0 || c.y > 1.0) continue;"
    "        vec4 e = texture2D(a, t[i].xy + c * ts);"
    "        lit *= 1.0 - e.a * t[i].z * clamp((dot(m[3 * i + 2], p) - e.r) * 64.0 + 0.5, 0.0, 1.0);"
    "    }"
    "    gl_FragColor = vec4((1.0 - lit) * w);"
    "}";

// Writes a caster's number wherever its own surface is the visible one, matched against the scene depth.
static const char* szMaskVertex = "void main() { gl_Position = ftransform(); }";

static const char* szMask =
    "uniform sampler2D d;"
    "uniform vec2 px;"
    "uniform vec2 z;"
    "uniform vec4 c;"
    "void main()"
    "{"
    "    float s = z.y / (2.0 * texture2D(d, gl_FragCoord.xy * px).r - 1.0 + z.x);"
    "    float m = z.y / (2.0 * gl_FragCoord.z - 1.0 + z.x);"
    "    if (abs(s - m) > 1.0 + m * 0.01) discard;"
    "    gl_FragColor = c;"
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
using fnUniform4fv    = void(APIENTRY*)(GLint, GLsizei, const GLfloat*);
using fnGen           = void(APIENTRY*)(GLsizei, GLuint*);
using fnBind          = void(APIENTRY*)(GLenum, GLuint);
using fnAttachTex     = void(APIENTRY*)(GLenum, GLenum, GLenum, GLuint, GLint);
using fnCheck         = GLenum(APIENTRY*)(GLenum);
using fnMultiDraw     = void(APIENTRY*)(GLenum, const GLsizei*, GLenum, const void* const*, GLsizei, const GLint*);
using fnBufferData    = void(APIENTRY*)(GLenum, ptrdiff_t, const void*, GLenum);

static fnCreateShader glCreateShader{};
static fnShaderSource glShaderSource{};
static fnUint glCompileShader{};
static fnCreateProgram glCreateProgram{};
static fnAttachShader glAttachShader{};
static fnUint glLinkProgram{};
static fnGetProgramiv glGetProgramiv{};
static fnUint glUseProgram{};
static fnUniformLoc glGetUniformLocation{};
static fnUniform1i glUniform1i{};
static fnUniform2f glUniform2f{};
static fnUniform3f glUniform3f{};
static fnUniform4f glUniform4f{};
static fnUniform4fv glUniform4fv{};
static fnBind glBindBuffer{};
static fnEnum glClientActiveTexture{};
static fnGen glGenFramebuffers{};
static fnBind glBindFramebuffer{};
static fnAttachTex glFramebufferTexture2D{};
static fnCheck glCheckFramebufferStatus{};
static fnEnum glActiveTexture{};
static fnMultiDraw glMultiDrawElementsBaseVertex{};
static fnBufferData glBufferData{};

static constexpr int32_t nCookie = 128;
static constexpr int32_t nCookieColumns = 16;
static constexpr int32_t nMaxCookies = 24;
static constexpr GLsizei nAtlasW = nCookie * nCookieColumns;
static constexpr GLsizei nAtlasH = nCookie * nMaxCookies / nCookieColumns;

// Call of Duty 2's sc_wantCount, sc_wantCountMargin and sc_count, with its fade and blur tuning.
static constexpr size_t nWantCookies = 12;
static constexpr size_t nWantMargin = 1;
static constexpr float fFadeRange = 0.25f;
static constexpr float fShrinkRate = 2.0f;
static constexpr float fGrowRate = 5.0f;
static constexpr float fCookieLength = 400.0f;
static constexpr int32_t nBlurPasses = 2;

// One surface: model to world matrix and its vertices and indexes. Tess copies live in the caster's
// arrays at nRaw and nIndex with tess numbering from nBase; rigid surfaces point straight into the model.
struct Batch
{
    float W[12];
    const float* pXyz;
    const uint16_t* pIndexes;
    size_t nRaw;
    size_t nIndex;
    int32_t nStride;
    int32_t nBase;
    int32_t nVertices;
    int32_t nIndexes;
};

struct Caster
{
    uintptr_t nEntity;
    std::vector<Batch> aBatches;
    std::vector<float> aRaw;
    std::vector<uint16_t> aIndexes;
};

static GLuint nCaster = 0;
static GLuint nCookieBlur = 0;
static GLuint nReceiver = 0;
static GLuint aCookieTex[2]{};
static GLuint nCookieDepth = 0;
static GLuint aCookieFrame[2]{};
static bool bCookies = false;
static GLuint nMask = 0;
static GLuint nMaskTex = 0;
static GLuint nMaskFrame = 0;
static GLsizei nMaskW = 0;
static GLsizei nMaskH = 0;
static GLint nTexCoordUnits = 1;
// The engine numbers its own buffers from 1 up without asking GL, so ours stay far above them.
static constexpr GLuint aBuffers[2]{ 0x50460001, 0x50460002 };
static std::vector<Caster> aCasters;
static size_t nCasters = 0;
static bool bShadows = false;
static bool bReady = false;
static HGLRC hContext{};
static std::vector<std::tuple<GLuint, const char*, GLint>> aCache;
static SafetyHookMid aSurfaceHooks[4]{};
static SafetyHookMid WorldStoreHook{};
static uintptr_t nSurface = 0;
static int32_t nSurfaceVertices = 0;
static int32_t nSurfaceIndexes = 0;

template<class T>
static T Get(const char* szName, const char* szAlt = nullptr)
{
    const auto p = wglGetProcAddress(szName);
    return reinterpret_cast<T>(p || !szAlt ? p : wglGetProcAddress(szAlt));
}

static GLuint Link(const char* szFragment, const char* szVertexSource = szVertex)
{
    const auto nProgram = glCreateProgram();
    const std::pair<GLenum, const char*> aStages[] =
    {
        { nVertexShader, szVertexSource },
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
    glGetUniformLocation = Get<fnUniformLoc>("glGetUniformLocation");
    glUniform1i = Get<fnUniform1i>("glUniform1i");
    glUniform2f = Get<fnUniform2f>("glUniform2f");
    glUniform3f = Get<fnUniform3f>("glUniform3f");
    glUniform4f = Get<fnUniform4f>("glUniform4f");
    glUniform4fv = Get<fnUniform4fv>("glUniform4fv");
    glBindBuffer = Get<fnBind>("glBindBuffer", "glBindBufferARB");
    glClientActiveTexture = Get<fnEnum>("glClientActiveTexture", "glClientActiveTextureARB");
    glGenFramebuffers = Get<fnGen>("glGenFramebuffers", "glGenFramebuffersEXT");
    glBindFramebuffer = Get<fnBind>("glBindFramebuffer", "glBindFramebufferEXT");
    glFramebufferTexture2D = Get<fnAttachTex>("glFramebufferTexture2D", "glFramebufferTexture2DEXT");
    glCheckFramebufferStatus = Get<fnCheck>("glCheckFramebufferStatus", "glCheckFramebufferStatusEXT");
    glActiveTexture = Get<fnEnum>("glActiveTexture", "glActiveTextureARB");
    glMultiDrawElementsBaseVertex = Get<fnMultiDraw>("glMultiDrawElementsBaseVertex");
    glBufferData = Get<fnBufferData>("glBufferData", "glBufferDataARB");

    const bool bShaders = glCreateShader && glShaderSource && glCompileShader && glCreateProgram && glAttachShader &&
        glLinkProgram && glGetProgramiv && glUseProgram && glGetUniformLocation;
    const bool bUniforms = glUniform1i && glUniform2f && glUniform3f && glUniform4f && glUniform4fv;
    const bool bTargets = glGenFramebuffers && glBindFramebuffer && glFramebufferTexture2D && glCheckFramebufferStatus;
    const bool bArrays = glBindBuffer && glClientActiveTexture && glActiveTexture && glMultiDrawElementsBaseVertex &&
        glBufferData;
    if (!bShaders || !bUniforms || !bTargets || !bArrays)
        return false;

    nCaster = Link(szCaster, szCasterVertex);
    nCookieBlur = Link(szCookieBlur);
    nReceiver = Link(szReceiver);
    nMask = Link(szMask, szMaskVertex);
    if (!nCaster || !nCookieBlur || !nReceiver || !nMask)
        return false;

    glUseProgram(nCookieBlur);
    glUniform1i(glGetUniformLocation(nCookieBlur, "a"), 0);
    glUseProgram(nReceiver);
    glUniform1i(glGetUniformLocation(nReceiver, "a"), 0);
    glUniform1i(glGetUniformLocation(nReceiver, "d"), 1);
    glUniform1i(glGetUniformLocation(nReceiver, "q"), 2);
    glUseProgram(nMask);
    glUniform1i(glGetUniformLocation(nMask, "d"), 1);
    bCookies = false;
    nMaskW = nMaskH = 0;
    aCache.clear();
    glGetIntegerv(nMaxTexCoords, &nTexCoordUnits);
    return true;
}

// Looked up once per program; asking the driver every frame stalls it.
static GLint Uniform(GLuint nProgram, const char* szName)
{
    for (const auto& [nId, szKey, nLocation] : aCache)
        if (nId == nProgram && szKey == szName)
            return nLocation;
    const auto nLocation = glGetUniformLocation(nProgram, szName);
    aCache.emplace_back(nProgram, szName, nLocation);
    return nLocation;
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

static void Cross(const float* a, const float* b, float* r)
{
    r[0] = a[1] * b[2] - a[2] * b[1];
    r[1] = a[2] * b[0] - a[0] * b[2];
    r[2] = a[0] * b[1] - a[1] * b[0];
    const auto f = 1.0f / (std::max)(std::sqrt(Dot(r, r)), 1e-6f);
    r[0] *= f;
    r[1] *= f;
    r[2] *= f;
}

static float Luma(const float* p) { return p[0] * 0.299f + p[1] * 0.587f + p[2] * 0.114f; }

struct SunLight
{
    float fDirect;
    float fRest;
};

// Like Call of Duty 2, a shadow takes away the direct sun only; ambient and the sky's diffuse share stay lit.
static SunLight ReadSunLight(uintptr_t nWorld)
{
    const auto fAmbient = (std::max)(Luma(reinterpret_cast<const float*>(nWorld + engine::nAmbient)), 0.0f);
    const auto fDiffuse = (std::max)(Luma(reinterpret_cast<const float*>(nWorld + engine::nSunDiffuse)), 0.0f);

    SunLight light{};
    light.fDirect = (std::max)(Luma(reinterpret_cast<const float*>(nWorld + engine::nSunDirect)), 0.0f);
    light.fRest = fAmbient + fDiffuse;
    return light;
}

static bool MakeCookies()
{
    glGenTextures(2, aCookieTex);
    glGenTextures(1, &nCookieDepth);
    glGenFramebuffers(2, aCookieFrame);

    for (const auto nTexture : { aCookieTex[0], aCookieTex[1], nCookieDepth })
    {
        const auto bDepth = nTexture == nCookieDepth;
        const GLint nInternal = bDepth ? nDepth24 : nRGBA8;
        const GLenum nFormat = bDepth ? GL_DEPTH_COMPONENT : GL_RGBA;
        const GLenum nType = bDepth ? GL_UNSIGNED_INT : GL_UNSIGNED_BYTE;
        const GLint nFilter = bDepth ? GL_NEAREST : GL_LINEAR;
        glBindTexture(GL_TEXTURE_2D, nTexture);
        glTexImage2D(GL_TEXTURE_2D, 0, nInternal, nAtlasW, nAtlasH, 0, nFormat, nType, nullptr);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, nFilter);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, nFilter);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, nClampToEdge);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, nClampToEdge);
    }

    auto bOk = true;
    for (int32_t i = 0; i < 2; ++i)
    {
        glBindFramebuffer(nFramebuffer, aCookieFrame[i]);
        glFramebufferTexture2D(nFramebuffer, nColorAttachment0, GL_TEXTURE_2D, aCookieTex[i], 0);
        if (i == 0)
            glFramebufferTexture2D(nFramebuffer, nDepthAttachment, GL_TEXTURE_2D, nCookieDepth, 0);
        bOk = bOk && glCheckFramebufferStatus(nFramebuffer) == nComplete;
    }
    return bOk;
}

// Like Call of Duty 2, casters are chosen from their model bounds before any of them draws: nearest relative to size
// first, the cutoff easing so about ninety six get a cookie and those near it fading. Only these have triangles copied.
static uintptr_t aPicks[nMaxCookies];
static float aBoxes[nMaxCookies][6];
static float aFades[nMaxCookies];
static int32_t nPicks = 0;
static bool bPicked = false;
// Call of Duty 2 starts every level from these, so shadows are there on the first frame.
static constexpr float fStartCutoff = 10.0f;
static constexpr int32_t nNoTime = -1;
static float fCutoff = fStartCutoff;
static int32_t nLastTime = nNoTime;

static void ResetCutoff()
{
    fCutoff = fStartCutoff;
    nLastTime = nNoTime;
}

struct Rank
{
    uintptr_t nEntity;
    float fPriority;
    float aBox[6];
};

static std::vector<Rank> aRank;

// Sun too faint to move a pixel one 8 bit step, so nothing is copied or drawn.
static bool SunCastsShadows()
{
    const auto nWorld = *reinterpret_cast<const uintptr_t*>(g.nWorld);
    if (!nWorld)
        return false;

    const auto* pSun = reinterpret_cast<const float*>(g.nSunDir);
    const auto light = ReadSunLight(nWorld);
    const bool bNoSun = Dot(pSun, pSun) < 1e-8f;
    const bool bTooFaint = light.fDirect * 510.0f <= light.fDirect + light.fRest;
    return !bNoSun && !bTooFaint;
}

// The engine's own cull box, which holds the model in any pose.
static std::optional<Rank> RankEntity(uintptr_t e, const float* pEye)
{
    const auto nModel = *reinterpret_cast<const uintptr_t*>(e + engine::nEntityModel);
    const bool bXModel = *reinterpret_cast<const int32_t*>(e) == engine::nXModel;
    const bool bCulled = *reinterpret_cast<const int32_t*>(e + engine::nEntityCull) == engine::nCulled;
    const bool bNoShadow = (*reinterpret_cast<const uint32_t*>(e + engine::nRenderFx) & engine::nNoShadowFx) != 0;
    if (!bXModel || bCulled || bNoShadow || !nModel)
        return std::nullopt;

    const auto nInfo = *reinterpret_cast<const uintptr_t*>(nModel + g.nModelInfo);
    const auto nBounds = nInfo ? *reinterpret_cast<const uintptr_t*>(nInfo + engine::nInfoBounds) : 0;
    if (!nBounds)
        return std::nullopt;

    const auto* A = reinterpret_cast<const float*>(e + engine::nEntityAxis);
    const auto* o = reinterpret_cast<const float*>(e + engine::nEntityOrigin);
    const auto* pMin = reinterpret_cast<const float*>(nBounds + engine::nBoundsMin);
    const auto* pMax = reinterpret_cast<const float*>(nBounds + engine::nBoundsMax);
    const auto fScale = std::sqrt((std::max)({ Dot(A, A), Dot(A + 3, A + 3), Dot(A + 6, A + 6) }));
    const auto fSize = (std::max)({ pMax[0] - pMin[0], pMax[1] - pMin[1], pMax[2] - pMin[2] }) * fScale;
    if (!(fSize > 0.0f))
        return std::nullopt;

    Rank r{ e };
    float d[3];
    for (int32_t a = 0; a < 3; ++a)
    {
        r.aBox[a] = o[a] + pMin[a] * fScale;
        r.aBox[3 + a] = o[a] + pMax[a] * fScale;
        d[a] = (r.aBox[a] + r.aBox[3 + a]) * 0.5f - pEye[a];
    }
    r.fPriority = std::sqrt(Dot(d, d)) / fSize;
    return r;
}

static void RankCasters()
{
    aRank.clear();

    const auto nFirst = *reinterpret_cast<const uintptr_t*>(g.nEntities);
    const auto nListed = *reinterpret_cast<const int32_t*>(g.nEntities - engine::nEntityCount);
    const auto nCount = (std::min)(nListed, static_cast<int32_t>(g.nMaxEntities));
    const auto* pEye = reinterpret_cast<const float*>(g.nView);
    for (int32_t i = 0; nFirst && i < nCount; ++i)
    {
        if (const auto rank = RankEntity(nFirst + i * engine::nEntitySize, pEye))
            aRank.push_back(*rank);
    }

    std::sort(aRank.begin(), aRank.end(), [](const Rank& a, const Rank& b) { return a.fPriority < b.fPriority; });
    if (aRank.size() > static_cast<size_t>(nMaxCookies))
        aRank.resize(nMaxCookies);
}

// Which way the cutoff moves when the first caster past it sits at this rank.
static int32_t TrendAt(size_t nIndex)
{
    if (nIndex > nWantCookies + nWantMargin)
        return -1;
    if (nIndex < nWantCookies - nWantMargin)
        return 1;
    return 0;
}

static float Fade(float fPriority)
{
    if (fPriority <= fCutoff * (1.0f - fFadeRange))
        return 1.0f;
    return (fCutoff - fPriority) / (fCutoff * fFadeRange);
}

static void LatchPicks(float fStep)
{
    auto nTrend = aRank.size() == static_cast<size_t>(nMaxCookies) ? -1 : 0;
    for (size_t i = 0; i < aRank.size(); ++i)
    {
        const auto& r = aRank[i];
        if (r.fPriority > fCutoff)
        {
            nTrend = TrendAt(i);
            break;
        }
        aPicks[nPicks] = r.nEntity;
        std::copy(r.aBox, r.aBox + 6, aBoxes[nPicks]);
        aFades[nPicks] = Fade(r.fPriority);
        ++nPicks;
    }

    auto fChange = 0.0f;
    if (nTrend > 0)
        fChange = fStep * fGrowRate;
    else if (nTrend < 0)
        fChange = -fStep * fShrinkRate;
    fCutoff = (std::max)(fCutoff + fChange, 0.0001f);
}

static void Pick()
{
    bPicked = true;
    nPicks = 0;

    if (!SunCastsShadows())
        return;

    RankCasters();

    const auto nNow = *reinterpret_cast<const int32_t*>(g.nRdFlags - engine::nSceneTime);
    const auto fStep = nLastTime == nNoTime ? 0.0f : static_cast<float>(nNow - nLastTime) * 0.001f;
    nLastTime = nNow;

    LatchPicks((std::max)(fStep, 0.0f));
}

static bool Picked(uintptr_t nEntity)
{
    for (int32_t i = 0; i < nPicks; ++i)
        if (aPicks[i] == nEntity)
            return true;
    return false;
}

// Surfaces go up untouched and the GPU moves them into the cookie and onto the screen. A run is a stretch of one
// caster's surfaces sharing a matrix and stride, drawn in one call.
struct Run
{
    float W[12];
    uintptr_t nOffset;
    int32_t nStride;
    int32_t nFirst;
    int32_t nCount;
};

static std::vector<float> aUpload;
static std::vector<uint16_t> aUploadIndexes;
static std::vector<Run> aRuns;
static std::vector<GLsizei> aRunCounts;
static std::vector<const void*> aRunOffsets;
static std::vector<GLint> aRunBases;

static void Stage(const Caster& c, size_t nRunStart)
{
    for (const auto& b : c.aBatches)
    {
        const auto nTriangles = b.nIndexes / 3;
        if (nTriangles <= 0)
            continue;
        const auto* x = b.pXyz ? b.pXyz : c.aRaw.data() + b.nRaw;
        const auto* pIndex = b.pIndexes ? b.pIndexes : c.aIndexes.data() + b.nIndex;

        const auto nAt = aUpload.size();
        aUpload.resize(nAt + static_cast<size_t>(b.nVertices) * b.nStride);
        std::memcpy(aUpload.data() + nAt, x, ((b.nVertices - 1) * b.nStride + 3) * sizeof(float));
        const auto nIndexAt = aUploadIndexes.size();
        aUploadIndexes.resize(nIndexAt + nTriangles * 3);
        std::memcpy(aUploadIndexes.data() + nIndexAt, pIndex, nTriangles * 3 * sizeof(uint16_t));

        if (aRuns.size() == nRunStart || aRuns.back().nStride != b.nStride || memcmp(aRuns.back().W, b.W, sizeof(b.W)))
        {
            Run r{};
            std::copy(b.W, b.W + 12, r.W);
            r.nOffset = nAt * sizeof(float);
            r.nStride = b.nStride;
            r.nFirst = static_cast<int32_t>(aRunCounts.size());
            aRuns.push_back(r);
        }
        auto& r = aRuns.back();
        ++r.nCount;
        aRunCounts.push_back(nTriangles * 3);
        aRunOffsets.push_back(reinterpret_cast<const void*>(nIndexAt * sizeof(uint16_t)));
        const auto nFirstVertex = (nAt * sizeof(float) - r.nOffset) / (b.nStride * sizeof(float));
        aRunBases.push_back(static_cast<GLint>(nFirstVertex) - b.nBase);
    }
}

// The sun's frame: F is the way the light travels, R and U span the cookie.
struct SunFrame
{
    float F[3];
    float R[3];
    float U[3];
};

static SunFrame MakeSunFrame(const float* pSun, float fSunLength)
{
    SunFrame s{};
    for (int32_t a = 0; a < 3; ++a)
        s.F[a] = -pSun[a] / fSunLength;

    const float aUp[3] = { 0.0f, 0.0f, 1.0f };
    const float aSide[3] = { 1.0f, 0.0f, 0.0f };
    const bool bSteep = s.F[0] * s.F[0] + s.F[1] * s.F[1] < 0.1f;
    Cross(bSteep ? aSide : aUp, s.F, s.R);
    Cross(s.F, s.R, s.U);
    return s;
}

// A caster's world box measured along R, U and F.
struct Extent
{
    float aLow[3];
    float aHigh[3];
};

// Like Call of Duty 2, the box along the sun is fitted to the caster's world box corners.
static Extent FitExtent(const float* B, const SunFrame& s)
{
    Extent e{ { 1e30f, 1e30f, 1e30f }, { -1e30f, -1e30f, -1e30f } };
    for (int32_t nCorner = 0; nCorner < 8; ++nCorner)
    {
        const float w[3] = { B[(nCorner & 1) ? 3 : 0], B[(nCorner & 2) ? 4 : 1], B[(nCorner & 4) ? 5 : 2] };
        const float l[3] = { Dot(w, s.R), Dot(w, s.U), Dot(w, s.F) };
        for (int32_t a = 0; a < 3; ++a)
        {
            e.aLow[a] = l[a] < e.aLow[a] ? l[a] : e.aLow[a];
            e.aHigh[a] = l[a] > e.aHigh[a] ? l[a] : e.aHigh[a];
        }
    }
    return e;
}

// Per cookie: three receiver rows, the caster clip matrix, the tile origin and strength, and its first run.
static float aRows[nMaxCookies * 12];
static float aClip[nMaxCookies * 16];
static float aTiles[nMaxCookies * 4];
static size_t aRunFirst[nMaxCookies + 1];

// Silhouette fills 15/16 of the tile so the blur has room. Depth is stored as 0.5 plus the distance past the
// box middle over the cookie length, so the cleared 0.5 reads as the middle like Call of Duty 2.
static void StoreCookie(int32_t nIndex, const Extent& e, const SunFrame& s, float fFade)
{
    const auto fScaleX = 1.875f / (std::max)(e.aHigh[0] - e.aLow[0], 1e-3f);
    const auto fScaleY = 1.875f / (std::max)(e.aHigh[1] - e.aLow[1], 1e-3f);
    const auto fCenterX = (e.aLow[0] + e.aHigh[0]) * 0.5f;
    const auto fCenterY = (e.aLow[1] + e.aHigh[1]) * 0.5f;
    const auto fMid = (e.aLow[2] + e.aHigh[2]) * 0.5f;
    const auto fHalf = (e.aHigh[2] - e.aLow[2]) * 0.5f + 1.0f;
    const auto* R = s.R;
    const auto* U = s.U;
    const auto* F = s.F;

    auto* m = aRows + nIndex * 12;
    for (int32_t a = 0; a < 3; ++a)
    {
        m[a] = R[a] * fScaleX * 0.5f;
        m[4 + a] = U[a] * fScaleY * 0.5f;
        m[8 + a] = F[a] / fCookieLength;
    }
    m[3] = 0.5f - fCenterX * fScaleX * 0.5f;
    m[7] = 0.5f - fCenterY * fScaleY * 0.5f;
    m[11] = 0.5f - fMid / fCookieLength;

    const float C[16] = {
        R[0] * fScaleX, R[1] * fScaleX, R[2] * fScaleX, -fCenterX * fScaleX,
        U[0] * fScaleY, U[1] * fScaleY, U[2] * fScaleY, -fCenterY * fScaleY,
        F[0] / fHalf, F[1] / fHalf, F[2] / fHalf, -fMid / fHalf,
        F[0] / fCookieLength, F[1] / fCookieLength, F[2] / fCookieLength, 0.5f - fMid / fCookieLength };
    std::copy(C, C + 16, aClip + nIndex * 16);

    const auto nTileX = nIndex % nCookieColumns;
    const auto nTileY = nIndex / nCookieColumns;
    auto* t = aTiles + nIndex * 4;
    t[0] = static_cast<float>(nTileX * nCookie + 1) / nAtlasW;
    t[1] = static_cast<float>(nTileY * nCookie + 1) / nAtlasH;
    t[2] = fFade;
    t[3] = 0.0f;
}

static const Caster* FindCaster(uintptr_t nEntity)
{
    for (size_t i = 0; i < nCasters; ++i)
        if (aCasters[i].nEntity == nEntity && !aCasters[i].aBatches.empty())
            return &aCasters[i];
    return nullptr;
}

static void ResetUpload()
{
    aUpload.clear();
    aUploadIndexes.clear();
    aRuns.clear();
    aRunCounts.clear();
    aRunOffsets.clear();
    aRunBases.clear();
}

// Stages every picked caster that copied triangles this frame and returns how many cookies there are.
static int32_t FitCookies(const SunFrame& s)
{
    ResetUpload();

    int32_t nCookies = 0;
    for (int32_t k = 0; k < nPicks; ++k)
    {
        const auto* pCaster = FindCaster(aPicks[k]);
        if (!pCaster)
            continue;

        const auto extent = FitExtent(aBoxes[k], s);
        aRunFirst[nCookies] = aRuns.size();
        Stage(*pCaster, aRuns.size());
        StoreCookie(nCookies, extent, s, aFades[k]);
        ++nCookies;
    }
    aRunFirst[nCookies] = aRuns.size();
    return nCookies;
}

// Cookie atlas once, and a caster mask matching the render target.
static bool EnsureTargets(int32_t nTexW, int32_t nTexH)
{
    if (!bCookies)
        bCookies = MakeCookies();
    if (!bCookies || (nMaskW == nTexW && nMaskH == nTexH))
        return bCookies;

    if (!nMaskTex)
    {
        glGenTextures(1, &nMaskTex);
        glGenFramebuffers(1, &nMaskFrame);
    }
    glBindTexture(GL_TEXTURE_2D, nMaskTex);
    glTexImage2D(GL_TEXTURE_2D, 0, nRGBA8, nTexW, nTexH, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glBindFramebuffer(nFramebuffer, nMaskFrame);
    glFramebufferTexture2D(nFramebuffer, nColorAttachment0, GL_TEXTURE_2D, nMaskTex, 0);
    nMaskW = nTexW;
    nMaskH = nTexH;
    bCookies = glCheckFramebufferStatus(nFramebuffer) == nComplete;
    return bCookies;
}

template<class F>
static void DrawRuns(int32_t nIndex, F&& SetMatrix)
{
    for (auto n = aRunFirst[nIndex]; n < aRunFirst[nIndex + 1]; ++n)
    {
        const auto& r = aRuns[n];
        const auto nStride = r.nStride * static_cast<GLsizei>(sizeof(float));
        SetMatrix(r.W);
        glVertexPointer(3, GL_FLOAT, nStride, reinterpret_cast<const void*>(r.nOffset));
        glMultiDrawElementsBaseVertex(GL_TRIANGLES, aRunCounts.data() + r.nFirst, GL_UNSIGNED_SHORT,
            aRunOffsets.data() + r.nFirst, r.nCount, aRunBases.data() + r.nFirst);
    }
}

// Cookie rows times the surface matrix.
static void CookieTimesSurface(const float* C, const float* W, float* K)
{
    for (int32_t r = 0; r < 4; ++r)
    {
        for (int32_t j = 0; j < 4; ++j)
        {
            const auto fOrigin = j == 3 ? C[r * 4 + 3] : 0.0f;
            K[r * 4 + j] = C[r * 4] * W[j] + C[r * 4 + 1] * W[4 + j] + C[r * 4 + 2] * W[8 + j] + fOrigin;
        }
    }
}

// View times the surface matrix, column major.
static void ViewTimesSurface(const float* V, const float* W, float* M)
{
    for (int32_t j = 0; j < 4; ++j)
    {
        for (int32_t r = 0; r < 4; ++r)
        {
            const auto fOrigin = j == 3 ? V[12 + r] : 0.0f;
            M[j * 4 + r] = V[r] * W[j] + V[4 + r] * W[4 + j] + V[8 + r] * W[8 + j] + fOrigin;
        }
    }
}

static void BeginCookies()
{
    glViewport(0, 0, nAtlasW, nAtlasH);
    glClearColor(0.5f, 0.5f, 0.5f, 0.0f);
    glClearDepth(1.0);
    glDepthMask(GL_TRUE);
    glBindFramebuffer(nFramebuffer, aCookieFrame[1]);
    glClear(GL_COLOR_BUFFER_BIT);
    glBindFramebuffer(nFramebuffer, aCookieFrame[0]);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);

    glEnable(GL_DEPTH_TEST);
    glDepthFunc(GL_LEQUAL);
    glUseProgram(nCaster);
}

// Uploads the staged surfaces and leaves only the vertex array enabled.
static void BeginCasterArrays()
{
    const GLenum aUnused[] =
    {
        GL_COLOR_ARRAY, GL_NORMAL_ARRAY, GL_INDEX_ARRAY, GL_EDGE_FLAG_ARRAY, nSecondaryArray, nFogCoordArray,
    };

    glPushClientAttrib(GL_CLIENT_VERTEX_ARRAY_BIT);
    glBindBuffer(nArrayBuffer, aBuffers[0]);
    glBufferData(nArrayBuffer, aUpload.size() * sizeof(float), aUpload.data(), nStreamDraw);
    glBindBuffer(nElementBuffer, aBuffers[1]);
    glBufferData(nElementBuffer, aUploadIndexes.size() * sizeof(uint16_t), aUploadIndexes.data(), nStreamDraw);
    for (const auto nArray : aUnused)
        glDisableClientState(nArray);
    for (GLint i = 0; i < (std::min)(nTexCoordUnits, 8); ++i)
    {
        glClientActiveTexture(nTexture0 + i);
        glDisableClientState(GL_TEXTURE_COORD_ARRAY);
    }
    glClientActiveTexture(nTexture0);
    glEnableClientState(GL_VERTEX_ARRAY);
}

static void EndCasterArrays()
{
    glBindBuffer(nArrayBuffer, 0);
    glBindBuffer(nElementBuffer, 0);
    glPopClientAttrib();
}

static void RenderCookies(int32_t nCookies)
{
    const auto nClip = Uniform(nCaster, "r");
    for (int32_t i = 0; i < nCookies; ++i)
    {
        glViewport((i % nCookieColumns) * nCookie + 1, (i / nCookieColumns) * nCookie + 1, nCookie - 2, nCookie - 2);
        const auto* C = aClip + i * 16;
        DrawRuns(i, [&](const float* W)
        {
            float K[16];
            CookieTimesSurface(C, W, K);
            glUniform4fv(nClip, 4, K);
        });
    }
    glDisable(GL_DEPTH_TEST);
    glDepthMask(GL_FALSE);
}

static void BlurCookies(int32_t nCookies)
{
    glViewport(0, 0, nAtlasW, (nCookies + nCookieColumns - 1) / nCookieColumns * nCookie);
    glUseProgram(nCookieBlur);
    const auto nShift = Uniform(nCookieBlur, "s");
    for (int32_t i = 0; i < nBlurPasses; ++i)
    {
        for (int32_t nPass = 0; nPass < 2; ++nPass)
        {
            glBindFramebuffer(nFramebuffer, aCookieFrame[1 - nPass]);
            glBindTexture(GL_TEXTURE_2D, aCookieTex[nPass]);
            glUniform4f(nShift, 1.0f / nAtlasW, 1.0f / nAtlasH, nPass ? -0.5f : 0.5f, 0.0f);
            Quad();
        }
    }
}

// The render target and the projection the scene was drawn with.
struct ScreenView
{
    GLint nDraw;
    const float* pProj;
    int32_t nX;
    int32_t nY;
    int32_t nW;
    int32_t nH;
    float fPxX;
    float fPxY;
    float fAx;
    float fAy;
    float fBx;
    float fBy;
};

// Numbers each caster where its own surface is the visible one, so it never shadows itself.
static void DrawCasterMask(int32_t nCookies, const ScreenView& v)
{
    glBindFramebuffer(nFramebuffer, nMaskFrame);
    glViewport(v.nX, v.nY, v.nW, v.nH);
    glDepthRange(0.0, 1.0);
    glClearColor(0.0f, 0.0f, 0.0f, 0.0f);
    glClear(GL_COLOR_BUFFER_BIT);
    glUseProgram(nMask);
    glUniform2f(Uniform(nMask, "px"), v.fPxX, v.fPxY);
    glUniform2f(Uniform(nMask, "z"), v.pProj[10], v.pProj[14]);
    glMatrixMode(GL_PROJECTION);
    glPushMatrix();
    glLoadMatrixf(v.pProj);
    glMatrixMode(GL_MODELVIEW);
    glPushMatrix();

    const auto* V = reinterpret_cast<const float*>(g.nViewMatrix);
    const auto nMaskId = Uniform(nMask, "c");
    for (int32_t i = 0; i < nCookies; ++i)
    {
        const auto f = static_cast<float>(i + 1) / 255.0f;
        glUniform4f(nMaskId, f, f, f, f);
        DrawRuns(i, [&](const float* W)
        {
            float M[16];
            ViewTimesSurface(V, W, M);
            glLoadMatrixf(M);
        });
    }
    glPopMatrix();
    glMatrixMode(GL_PROJECTION);
    glPopMatrix();
    glMatrixMode(GL_MODELVIEW);
}

static float FogMode(const engine::Fog& fog)
{
    if (!fog.nEnabled)
        return 0.0f;
    if (fog.nMode == GL_LINEAR)
        return 1.0f;
    if (fog.nMode == GL_EXP)
        return 2.0f;
    return 3.0f;
}

// Darkens the scene behind every cookie. The mask goes on unit 2 and the engine's binding is put back after.
static void DrawReceivers(int32_t nCookies, const ScreenView& v, const float* pSunDir, const SunLight& light)
{
    const auto& fog = *reinterpret_cast<const engine::Fog*>(g.nFog);
    const auto* pOrigin = reinterpret_cast<const float*>(g.nView);
    const auto* pProj = v.pProj;
    const auto fTileX = static_cast<float>(nCookie - 2) / nAtlasW;
    const auto fTileY = static_cast<float>(nCookie - 2) / nAtlasH;

    glActiveTexture(nTexture0 + 2);
    glBindTexture(GL_TEXTURE_2D, nMaskTex);
    glActiveTexture(nTexture0);

    glViewport(v.nX, v.nY, v.nW, v.nH);
    glBindFramebuffer(nFramebuffer, v.nDraw);
    glBindTexture(GL_TEXTURE_2D, aCookieTex[0]);
    glUseProgram(nReceiver);
    glUniform2f(Uniform(nReceiver, "px"), v.fPxX, v.fPxY);
    glUniform4f(Uniform(nReceiver, "k"), v.fAx / pProj[0], v.fAy / pProj[5], v.fBx / pProj[0], v.fBy / pProj[5]);
    glUniform2f(Uniform(nReceiver, "z"), pProj[10], pProj[14]);
    glUniform3f(Uniform(nReceiver, "o"), pOrigin[0], pOrigin[1], pOrigin[2]);
    glUniform3f(Uniform(nReceiver, "f"), pOrigin[3], pOrigin[4], pOrigin[5]);
    glUniform3f(Uniform(nReceiver, "l"), pOrigin[6], pOrigin[7], pOrigin[8]);
    glUniform3f(Uniform(nReceiver, "h"), pOrigin[9], pOrigin[10], pOrigin[11]);
    glUniform2f(Uniform(nReceiver, "ts"), fTileX, fTileY);
    glUniform1i(Uniform(nReceiver, "n"), nCookies);
    glUniform4fv(Uniform(nReceiver, "m"), nCookies * 3, aRows);
    glUniform4fv(Uniform(nReceiver, "t"), nCookies, aTiles);
    glUniform4f(Uniform(nReceiver, "fg"), FogMode(fog), fog.fStart, fog.fEnd, fog.fDensity);
    glUniform3f(Uniform(nReceiver, "sl"), pSunDir[0], pSunDir[1], pSunDir[2]);
    glUniform2f(Uniform(nReceiver, "sh"), light.fDirect, light.fRest);
    glEnable(GL_BLEND);
    glBlendFunc(GL_ZERO, GL_ONE_MINUS_SRC_COLOR);
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_FALSE);
    Quad();
    glDisable(GL_BLEND);
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);

    glActiveTexture(nTexture0 + 2);
    glBindTexture(GL_TEXTURE_2D, reinterpret_cast<const GLuint*>(g.nTextureCache)[2]);
    glActiveTexture(nTexture0);
}

// vid_restart makes a new context, so everything is built again in it.
static void EnsureContext()
{
    if (hContext == wglGetCurrentContext())
        return;

    hContext = wglGetCurrentContext();
    bReady = hContext && Build();
}

// Fits a sun facing box to each picked caster and renders its silhouette, then multiplies every receiver behind one
// by the blurred cookie. Depth is bound on unit 1.
export void DrawShadows(GLint nDraw, const float* pProj, int32_t nX, int32_t nY, int32_t nW, int32_t nH,
    float fPxX, float fPxY, float fAx, float fAy, float fBx, float fBy)
{
    EnsureContext();

    const auto* pSun = reinterpret_cast<const float*>(g.nSunDir);
    const auto fSunLength = std::sqrt(Dot(pSun, pSun));
    const auto nWorld = *reinterpret_cast<const uintptr_t*>(g.nWorld);
    if (!bReady || !nWorld || fSunLength < 1e-4f)
        return;

    const auto light = ReadSunLight(nWorld);
    const auto frame = MakeSunFrame(pSun, fSunLength);
    const auto nCookies = FitCookies(frame);
    if (!nCookies || !EnsureTargets(nX + nW, nY + nH))
        return;

    const ScreenView view{ nDraw, pProj, nX, nY, nW, nH, fPxX, fPxY, fAx, fAy, fBx, fBy };
    const float aSunDir[3] = { pSun[0] / fSunLength, pSun[1] / fSunLength, pSun[2] / fSunLength };

    BeginCookies();
    BeginCasterArrays();
    RenderCookies(nCookies);
    BlurCookies(nCookies);
    DrawCasterMask(nCookies, view);
    EndCasterArrays();
    DrawReceivers(nCookies, view, aSunDir, light);
}

// Rigid surfaces keep their vertices in the model, so only the bone goes into the batch matrix.
static void AddRigid(Caster& c, const float* W)
{
    const auto nModel = *reinterpret_cast<const uintptr_t*>(nSurface + engine::nSurfaceModel);
    const auto nX = *reinterpret_cast<const uintptr_t*>(nSurface + engine::nSurfaceX);
    if (!nModel || !nX)
        return;

    const auto nVertices = *reinterpret_cast<const int16_t*>(nX + engine::nXVertices);
    const auto nTriangles = *reinterpret_cast<const int16_t*>(nX + engine::nXTriangles);
    const auto* pVertices = *reinterpret_cast<const float* const*>(nX + engine::nXPositions);
    const auto* pIndexes = *reinterpret_cast<const uint16_t* const*>(nX + engine::nXIndexes);
    const auto nBones = *reinterpret_cast<const uintptr_t*>(nModel + engine::nModelBones);
    if (nVertices <= 0 || nTriangles <= 0 || !pVertices || !pIndexes || !nBones)
        return;

    const auto nPart = *reinterpret_cast<const int32_t*>(nSurface + engine::nSurfacePart);
    const auto nBone = *reinterpret_cast<const uint8_t*>(nModel + nPart + g.nPartBone);
    const auto nBoneOffset = *reinterpret_cast<const int16_t*>(nX + engine::nXBoneOffset);
    const auto nBoneAt = nBones + engine::nBoneBase + nBone * engine::nBoneSize + nBoneOffset;
    const auto* B = reinterpret_cast<const float*>(nBoneAt);

    // Bone rows are the axes then the origin: local = x * B0 + y * B1 + z * B2 + B3.
    Batch b{};
    for (int32_t r = 0; r < 3; ++r)
    {
        for (int32_t j = 0; j < 4; ++j)
            b.W[r * 4 + j] = W[r * 4] * B[j * 4] + W[r * 4 + 1] * B[j * 4 + 1] + W[r * 4 + 2] * B[j * 4 + 2];
        b.W[r * 4 + 3] += W[r * 4 + 3];
    }
    b.pXyz = pVertices + engine::nXPosition;
    b.pIndexes = pIndexes;
    b.nStride = engine::nXStride;
    b.nVertices = nVertices;
    b.nIndexes = nTriangles * 3;
    c.aBatches.push_back(b);
}

// The tess range one surface appended.
struct TessSpan
{
    int32_t nIndexStart;
    int32_t nVertexStart;
    int32_t nIndexes;
    int32_t nVertices;
    int32_t nComponents;
};

// A surface that overflowed tess flushed it and started again from zero.
static TessSpan ReadTessSpan()
{
    const auto nIndexEnd = *reinterpret_cast<const int32_t*>(g.nTessIndexCount);
    const auto nVertexEnd = *reinterpret_cast<const int32_t*>(g.nTessVertexCount);

    TessSpan s{};
    s.nIndexStart = nSurfaceIndexes;
    s.nVertexStart = nSurfaceVertices;
    if (nIndexEnd < s.nIndexStart || nVertexEnd < s.nVertexStart)
    {
        s.nIndexStart = 0;
        s.nVertexStart = 0;
    }
    s.nIndexes = nIndexEnd - s.nIndexStart;
    s.nVertices = nVertexEnd - s.nVertexStart;
    s.nComponents = *reinterpret_cast<const int32_t*>(g.nTessComponents);
    return s;
}

static void AddTess(Caster& c, const float* W, const TessSpan& s)
{
    Batch b{};
    std::copy(W, W + 12, b.W);
    b.nRaw = c.aRaw.size();
    b.nIndex = c.aIndexes.size();
    b.nStride = s.nComponents;
    b.nBase = s.nVertexStart;
    b.nVertices = s.nVertices;
    b.nIndexes = s.nIndexes;

    const auto* pIn = reinterpret_cast<const float*>(g.nTessXyz) + s.nVertexStart * s.nComponents;
    const auto* pIndexes = reinterpret_cast<const uint16_t*>(g.nTessIndexes) + s.nIndexStart;
    c.aRaw.insert(c.aRaw.end(), pIn, pIn + s.nVertices * s.nComponents);
    c.aIndexes.insert(c.aIndexes.end(), pIndexes, pIndexes + s.nIndexes);
    c.aBatches.push_back(b);
}

static void SurfaceCall_Hook(SafetyHookContext& ctx)
{
    nSurface = ctx.eax;
    nSurfaceVertices = *reinterpret_cast<const int32_t*>(g.nTessVertexCount);
    nSurfaceIndexes = *reinterpret_cast<const int32_t*>(g.nTessIndexCount);
}

// A refdef entity other than the world, in a scene that has a world.
static bool IsSceneEntity(uintptr_t nEntity)
{
    const auto nFirst = *reinterpret_cast<const uintptr_t*>(g.nEntities);
    const auto nEnd = nFirst + engine::nEntitySize * g.nMaxEntities;
    const bool bNoWorld = (*reinterpret_cast<const int32_t*>(g.nRdFlags) & engine::nNoWorldModel) != 0;
    return nFirst && nEntity != g.nWorldEntity && nEntity >= nFirst && nEntity < nEnd && !bNoWorld;
}

static bool IsOpaqueShader(uintptr_t nShader)
{
    if (!nShader || *reinterpret_cast<const float*>(nShader + engine::nShaderSort) > engine::fLastOpaqueSort)
        return false;

    const auto nStages = (std::min)(*reinterpret_cast<const int32_t*>(nShader + engine::nShaderStages), 8);
    for (int32_t i = 0; i < nStages; ++i)
    {
        const auto nStage = *reinterpret_cast<const uintptr_t*>(nShader + engine::nShaderStage + i * 4);
        if (nStage && (*reinterpret_cast<const uint32_t*>(nStage + engine::nStageState) & engine::nAlphaTest))
            return false;
    }
    return true;
}

static bool IsTessUsable(const TessSpan& s, uintptr_t nShader)
{
    const bool bShaderBuffer = *reinterpret_cast<const uint32_t*>(nShader + engine::nShaderBuffer) != 0;
    return s.nIndexes > 0 && s.nVertices > 0 && s.nComponents >= 3 && s.nComponents <= 4 && !bShaderBuffer;
}

// The caster for this entity, added if it is new. Null once every cookie is taken.
static size_t nCurrentCaster = 0;

static Caster* EnsureCaster(uintptr_t nEntity)
{
    if (nCurrentCaster < nCasters && aCasters[nCurrentCaster].nEntity == nEntity)
        return &aCasters[nCurrentCaster];

    nCurrentCaster = 0;
    while (nCurrentCaster < nCasters && aCasters[nCurrentCaster].nEntity != nEntity)
        ++nCurrentCaster;
    if (nCurrentCaster < nCasters)
        return &aCasters[nCurrentCaster];

    if (nCasters == static_cast<size_t>(nMaxCookies))
        return nullptr;
    if (nCasters == aCasters.size())
        aCasters.emplace_back();

    auto& c = aCasters[nCasters];
    c.nEntity = nEntity;
    c.aBatches.clear();
    c.aRaw.clear();
    c.aIndexes.clear();
    ++nCasters;
    return &c;
}

// World = inverse(view) * or.modelMatrix. The view is rigid, so its inverse is the transposed rotation.
static void ModelToWorld(float* W)
{
    const auto* V = reinterpret_cast<const float*>(g.nViewMatrix);
    const auto* M = reinterpret_cast<const float*>(g.nModelMatrix);
    for (int32_t r = 0; r < 3; ++r)
    {
        for (int32_t k = 0; k < 4; ++k)
            W[r * 4 + k] = V[r * 4] * M[k * 4] + V[r * 4 + 1] * M[k * 4 + 1] + V[r * 4 + 2] * M[k * 4 + 2];
        W[r * 4 + 3] -= V[r * 4] * V[12] + V[r * 4 + 1] * V[13] + V[r * 4 + 2] * V[14];
    }
}

// Takes what one model surface just drew. Surfaces of shaders flagged 0x4 in shader+0x4C share a tess batch across
// entities (RB_RenderDrawSurfList 0x4CC766 skips the flush), so tess is copied per surface rather than per flush.
static void SurfaceReturn_Hook(SafetyHookContext&)
{
    const auto nEntity = *reinterpret_cast<const uintptr_t*>(g.nCurrentEntity);
    const auto nShader = *reinterpret_cast<const uintptr_t*>(g.nTessShader);
    const auto nType = nSurface ? *reinterpret_cast<const int32_t*>(nSurface) : -1;
    const auto bRigid = nType >= engine::nFirstRigid && nType <= engine::nLastRigid;
    const auto span = ReadTessSpan();

    if (!bShadows || !IsSceneEntity(nEntity) || !IsOpaqueShader(nShader))
        return;
    if (!bRigid && !IsTessUsable(span, nShader))
        return;
    if (!bPicked)
        Pick();
    if (!Picked(nEntity))
        return;

    auto* pCaster = EnsureCaster(nEntity);
    if (!pCaster)
        return;

    float W[12];
    ModelToWorld(W);

    if (bRigid)
        AddRigid(*pCaster, W);
    else
        AddTess(*pCaster, W, span);
}

export bool ShadowsPending()
{
    return bShadows && nCasters;
}

// Called at the end of every draw surface list.
export void EndShadowFrame()
{
    nCasters = 0;
    bPicked = false;
    if (!bShadows)
        ResetCutoff();
}

// call [ecx*4+...] at both surface calls once the exe is unpacked.
static bool SurfaceCallsReady()
{
    static constexpr uint8_t bCall[] = { 0xFF, 0x14, 0x8D };
    return Matches(g.aSurfaceCall[0], bCall, sizeof(bCall)) && Matches(g.aSurfaceCall[1], bCall, sizeof(bCall));
}

// mov [tr.world], imm32
static bool WorldStoreReady()
{
    static constexpr uint8_t bStore[] = { 0xC7, 0x05 };
    return Matches(g.nWorldStore, bStore, sizeof(bStore)) &&
        Matches(g.nWorldStore + sizeof(bStore), &g.nWorld, sizeof(g.nWorld));
}

static void WorldStore_Hook(SafetyHookContext&)
{
    ResetCutoff();
}

class Shadows
{
public:
    Shadows()
    {
        PavlovFix::onInitEvent() += []()
        {
            BindBool(bShadows, PREF_SHADOWS);

            std::thread([]()
            {
                if (!WaitUntil([]() { return SurfaceCallsReady() && WorldStoreReady(); }))
                    return;

                WorldStoreHook = safetyhook::create_mid(reinterpret_cast<void*>(g.nWorldStore), WorldStore_Hook);
                for (int32_t i = 0; i < 2; ++i)
                {
                    const auto pCall = reinterpret_cast<void*>(g.aSurfaceCall[i]);
                    const auto pReturn = reinterpret_cast<void*>(g.aSurfaceReturn[i]);
                    aSurfaceHooks[i * 2] = safetyhook::create_mid(pCall, SurfaceCall_Hook);
                    aSurfaceHooks[i * 2 + 1] = safetyhook::create_mid(pReturn, SurfaceReturn_Hook);
                }
            }).detach();
        };
    }
} Shadows;
