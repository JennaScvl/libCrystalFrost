"""Generates libcrystalfrost port/llreflectionmap.{h,cpp} and port/llreflectionmapmanager.{h,cpp} from Firestorm's,
verbatim except the GL (CF-CUT markers) and the libcrystalfrost additions (render serials, the published frame).
Re-run to regenerate (overwrites)."""
FS = "M:/Projects/phoenix-firestorm/indra/newview/"
LIB = "M:/Projects/libCrystalFrost/libcrystalfrost/port/"

HEADER_NOTE = """/**
 * libcrystalfrost: {name}, ported from Firestorm (newview/{name}). Verbatim except where marked CF-CUT (GL: the cube
 * map arrays, render targets, mip chain, filter shaders, occlusion queries, the UBO, debug rendering, the HDRI
 * preview, hero probes) and "libcrystalfrost:" (the renderer captures the probes: a probe's render serial bumps when
 * the manager starts a full update of it; the manager's data are published by cf_probe_get_frame()).
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
"""


def rd(name):
    s = open(FS + name, "rb").read().decode("utf-8-sig").replace("\r\n", "\n")
    return s


def rep(s, a, b, n=1):
    assert s.count(a) == n, (a[:100], s.count(a))
    return s.replace(a, b)


def func_span(s, signature):
    i = s.index(signature)
    j = s.index("{", i)
    depth = 0
    k = j
    while True:
        c = s[k]
        if c == "{":
            depth += 1
        elif c == "}":
            depth -= 1
            if depth == 0:
                return i, k + 1
        k += 1


def replace_func(s, signature, new):
    i, k = func_span(s, signature)
    return s[:i] + new + s[k:]


def cut_func(s, signature, why):
    i, k = func_span(s, signature)
    body = s[i:k]
    commented = "\n".join("// " + l if l else "//" for l in body.split("\n"))
    return s[:i] + "// CF-CUT(GL): " + why + "\n" + commented + s[k:]


# ------------------------------------------------------------------ llreflectionmap.h
h = rd("llreflectionmap.h")
h = h.replace("/**\n * @file llreflectionmap.h", HEADER_NOTE.format(name="llreflectionmap.h") + "/**\n * @file llreflectionmap.h", 1)
h = rep(h, '#include "llcubemaparray.h"\n', """// CF-CUT(GL): #include "llcubemaparray.h". The cube map arrays are the renderer's; the manager keeps Firestorm's
// slot bookkeeping (a probe's mCubeArray is non-null while it holds a slot), so a stand-in keeps the members verbatim.
#ifndef LL_LLCUBEMAPARRAY_H
class LLCubeMapArray : public LLRefCount
{
public:
    LLCubeMapArray() = default;
};
#endif
#include "llplane.h"
#include "v4math.h"
#include "llvector4a.h"
#include "m4math.h"
#include "llpointer.h"
""")
h = rep(h, """    ProbeType mType;
};""", """    ProbeType mType;

    // libcrystalfrost: the renderer captures the probe. mRenderSerial bumps when the manager starts a full update of
    // it (LLReflectionMapManager::updateProbeFace(), face 0 of the irradiance pass; the realtime probe every frame):
    // the renderer renders it again then. mId never changes and is never reused in a session.
    U32 mRenderSerial = 0;
    U32 mId = 0;
};""")
import re as _re0
h = _re0.sub(r"GLuint", "U32", h)
open(LIB + "llreflectionmap.h", "w", encoding="utf-8").write(h)

# ------------------------------------------------------------------ llreflectionmap.cpp
c = rd("llreflectionmap.cpp")
c = c.replace("/**\n * @file llreflectionmap.cpp", HEADER_NOTE.format(name="llreflectionmap.cpp") + "/**\n * @file llreflectionmap.cpp", 1)
c = rep(c, '#include "llshadermgr.h"\n', '// CF-CUT(GL): #include "llshadermgr.h" (the occlusion query box)\n#include "llspatialpartition.h"\n#include "llvovolume.h"\n#include "llviewercontrol.h"\n#include "llreflectionmapmanager.h"\n#include "glm/gtc/type_ptr.hpp"\n#include "glm/gtc/matrix_transform.hpp"\n')
c = rep(c, "extern U32 get_box_fan_indices(LLCamera* camera, const LLVector4a& center);\n",
        "// CF-CUT(GL): extern U32 get_box_fan_indices(LLCamera* camera, const LLVector4a& center); (occlusion query box)\n")
c = replace_func(c, "LLReflectionMap::LLReflectionMap()", """LLReflectionMap::LLReflectionMap()
{
    // libcrystalfrost: the probe's id for the renderer (never reused in a session)
    static U32 sNextId = 0;
    mId = ++sNextId;
}""")
c = replace_func(c, "LLReflectionMap::~LLReflectionMap()", """LLReflectionMap::~LLReflectionMap()
{
    // CF-CUT(GL): recycle mOcclusionQuery (no occlusion queries)
}""")
c = replace_func(c, "void LLReflectionMap::update(", """void LLReflectionMap::update(U32 resolution, U32 face, bool force_dynamic, F32 near_clip, bool useClipPlane, LLPlane clipPlane)
{
    LL_PROFILE_ZONE_SCOPED_CATEGORY_DISPLAY;
    if (!mCubeArray.notNull())
        return;

    mLastUpdateTime = gFrameTimeSeconds;
    llassert(mCubeArray.notNull());
    llassert(mCubeIndex != -1);

    // CF-CUT(GL): halve the resolution to fit the deferred screen, then gViewerWindow->cubeSnapshot(mOrigin,
    //             mCubeArray, mCubeIndex, face, clip, dynamic, ...): the renderer captures the probe (see mRenderSerial)
    (void)resolution, (void)face, (void)force_dynamic, (void)near_clip, (void)useClipPlane, (void)clipPlane;
}""")
# getBox: the camera space Firestorm's shaders work in is gGLModelView (get_current_modelview() at updateUniforms())
c = rep(c, "            glm::mat4 mv(get_current_modelview());\n",
        "            // libcrystalfrost: get_current_modelview() is gGLModelView while updateUniforms() runs in Firestorm; the\n"
        "            // library's GL matrix stack is a stub, so read gGLModelView itself (the manager sets it, see updateUniforms)\n"
        "            glm::mat4 mv(glm::make_mat4(gGLModelView));\n")
c = replace_func(c, "void LLReflectionMap::doOcclusion(const LLVector4a& eye)", """void LLReflectionMap::doOcclusion(const LLVector4a& eye)
{
    // CF-CUT(GL): the occlusion query against the probe's bounding cube. CF-PORT-NEXT(PROBES): run it through the
    //             renderer's occlusion bridge (cf_render_bridge.h) like the octree groups; until then no probe is
    //             ever occluded.
    (void)eye;
    mOccluded = false;
}""")
if "extern F32 gGLModelView[16];" not in c:
    c = rep(c, "extern F32SecondsImplicit gFrameTimeSeconds;\n", "extern F32SecondsImplicit gFrameTimeSeconds;\nextern F32 gGLModelView[16];\n")
open(LIB + "llreflectionmap.cpp", "w", encoding="utf-8").write(c)

# ------------------------------------------------------------------ llreflectionmapmanager.h
mh = rd("llreflectionmapmanager.h")
mh = mh.replace("/**\n * @file llreflectionmapmanager.h", HEADER_NOTE.format(name="llreflectionmapmanager.h") + "/**\n * @file llreflectionmapmanager.h", 1)
mh = rep(mh, '#include "llrendertarget.h"\n#include "llcubemaparray.h"\n#include "llcubemap.h"\n',
         '// CF-CUT(GL): #include "llrendertarget.h", "llcubemaparray.h", "llcubemap.h"\n#include <deque>\n#include <list>\n#include <vector>\n')
mh = rep(mh, "void renderReflectionProbe(LLReflectionMap* probe,", "// CF-CUT(GL): void renderReflectionProbe(LLReflectionMap* probe,")
mh = rep(mh, """    // render target for cube snapshots
    // used to generate mipmaps without doing a copy-to-texture
    LLRenderTarget mRenderTarget;

    std::vector<LLRenderTarget> mMipChain;
""", """    // CF-CUT(GL): LLRenderTarget mRenderTarget (render target for cube snapshots), std::vector<LLRenderTarget> mMipChain
""")
mh = rep(mh, """    // vertex buffer for pushing verts to filter shaders
    LLPointer<LLVertexBuffer> mVertexBuffer;
""", """    // CF-CUT(GL): LLPointer<LLVertexBuffer> mVertexBuffer (vertex buffer for pushing verts to filter shaders)
""")
mh = rep(mh, """    ReflectionProbeData mProbeData;
};""", """    ReflectionProbeData mProbeData;

public:
    // libcrystalfrost: what the renderer reads (cf_probe_get_frame)
    const ReflectionProbeData& getProbeData() const { return mProbeData; }
    const std::vector<LLPointer<LLReflectionMap> >& getProbes() const { return mProbes; }
    LLReflectionMap* getDefaultProbe() const { return mDefaultProbe; }
    LLReflectionMap* getRealtimeProbe() const { return mRealtimeProbe; }
    U32 getProbeResolution() const { return mProbeResolution; }
    U32 getReflectionProbeCount() const { return mReflectionProbeCount; }
    F32 getMaxProbeLOD() const { return mMaxProbeLOD; }
    // libcrystalfrost: updateUniforms() is private (LLPipeline calls it while rendering); the session calls it once a
    // frame with gGLModelView set to the world camera's modelview
    void updateUniformsForRenderer() { updateUniforms(); }

private:
    // libcrystalfrost: the probe update() updated every frame this frame (REALTIME detail's closest dynamic probe)
    LLReflectionMap* mRealtimeProbe = nullptr;
};""")
mh = mh.replace("        GLint refIndex[LL_MAX_REFLECTION_PROBE_COUNT][4];", "        S32 refIndex[LL_MAX_REFLECTION_PROBE_COUNT][4];   // CF-CUT(GL): GLint (no GL headers here)")
mh = mh.replace("        GLint refNeighbor[4096];", "        S32 refNeighbor[4096];")
mh = mh.replace("        GLint refBucket[256][4]; // lookup table", "        S32 refBucket[256][4]; // lookup table")
mh = mh.replace("        GLint refmapCount;", "        S32 refmapCount;")
mh = mh.replace("        GLint heroShape;", "        S32 heroShape;")
mh = mh.replace("        GLint heroMipCount;", "        S32 heroMipCount;")
mh = mh.replace("        GLint heroProbeCount;", "        S32 heroProbeCount;")
mh = mh.replace("    GLuint allocateQuery();", "    U32 allocateQuery();    // CF-CUT(GL): GLuint")
mh = mh.replace("    void recycleQuery(GLuint query);", "    void recycleQuery(U32 query);")
mh = mh.replace("    std::deque<GLuint>                                    mQueryPool;", "    std::deque<U32>                                       mQueryPool;")
import re as _re
mh = _re.sub(r"GLint", "S32", mh)
mh = _re.sub(r"GLuint", "U32", mh)
mh = mh.replace("    ReflectionProbeData mProbeData;\n", "    ReflectionProbeData mProbeData;    // libcrystalfrost: GLint / GLuint are S32 / U32 here (no GL headers)\n", 1)
open(LIB + "llreflectionmapmanager.h", "w", encoding="utf-8").write(mh)

# ------------------------------------------------------------------ llreflectionmapmanager.cpp
m = rd("llreflectionmapmanager.cpp")
m = m.replace("/**\n * @file llreflectionmapmanager.cpp", HEADER_NOTE.format(name="llreflectionmapmanager.cpp") + "/**\n * @file llreflectionmapmanager.cpp", 1)
m = rep(m, '#include "llviewermenufile.h"\n#include "llnotificationsutil.h"\n',
        '// CF-CUT(GL): #include "llviewermenufile.h", "llnotificationsutil.h" (the HDRI preview)\n#include "llvovolume.h"\n#include "llappviewer.h"\n')
# tinyexr + load_exr + hdri_preview
i = m.index("#if LL_WINDOWS\n#pragma warning (push)")
j = m.index("extern bool gCubeSnapshot;")
m = m[:i] + """// CF-CUT(GL): tinyexr, gEXRImage (the pipeline seam defines it: always null), load_exr() and hdri_preview() (the HDRI
//             preview, a debug feature)

""" + m[j:]
m = rep(m, """// get the next highest power of two of v (or v if v is already a power of two)
//defined in llvertexbuffer.cpp
extern U32 nhpo2(U32 v);
""", """// get the next highest power of two of v (or v if v is already a power of two)
//defined in llvertexbuffer.cpp
extern U32 nhpo2(U32 v);
extern LLPointer<LLImageGL> gEXRImage;  // pipeline seam (always null: the HDRI preview is not ported)
""")
# update(): the scratch render target and mip chain
m = rep(m, """    static LLCachedControl<bool> render_hdr(gSavedSettings, "RenderHDREnabled", true);

    if (!mRenderTarget.isComplete())
    {
        U32 color_fmt = render_hdr ? GL_R11F_G11F_B10F : GL_RGB8;
        U32 targetRes = mProbeResolution * 4; // super sample
        mRenderTarget.allocate(targetRes, targetRes, color_fmt, true);
    }

    if (mMipChain.empty())
    {
        U32 res = mProbeResolution;
        U32 count = (U32)(log2((F32)res) + 0.5f);

        mMipChain.resize(count);
        for (U32 i = 0; i < count; ++i)
        {
            mMipChain[i].allocate(res, res, render_hdr ? GL_R11F_G11F_B10F : GL_RGB8);
            res /= 2;
        }
    }
""", """    // CF-CUT(GL): allocate mRenderTarget (4x super sampled) and mMipChain (the renderer captures the probes)
""")
m = rep(m, """    LLReflectionMap* closestDynamic = nullptr;
""", """    LLReflectionMap* closestDynamic = nullptr;
    mRealtimeProbe = nullptr;   // libcrystalfrost
""")
m = rep(m, """    if (realtime && closestDynamic != nullptr)
    {
        LL_PROFILE_ZONE_NAMED_CATEGORY_DISPLAY("rmmu - realtime");""", """    if (realtime && closestDynamic != nullptr)
    {
        LL_PROFILE_ZONE_NAMED_CATEGORY_DISPLAY("rmmu - realtime");
        mRealtimeProbe = closestDynamic;    // libcrystalfrost""")
m = rep(m, """    if (gGLManager.mGLVersion < 4.05f || !LLPipeline::sReflectionProbesEnabled)""",
        """    if (/* CF-CUT(GL): gGLManager.mGLVersion < 4.05f || */ !LLPipeline::sReflectionProbesEnabled)""")
m = replace_func(m, "GLuint LLReflectionMapManager::allocateQuery()", """U32 LLReflectionMapManager::allocateQuery()
{
    // CF-CUT(GL): glGenQueries (no occlusion queries)
    return 0;
}""")
m = replace_func(m, "void LLReflectionMapManager::recycleQuery(GLuint query)", """void LLReflectionMapManager::recycleQuery(U32 query)
{
    // CF-CUT(GL): no occlusion queries
    (void)query;
}""")
# updateProbeFace: the renderer captures; keep the light scale, the default probe's placement and the bookkeeping
m = replace_func(m, "void LLReflectionMapManager::updateProbeFace(LLReflectionMap* probe, U32 face)", """void LLReflectionMapManager::updateProbeFace(LLReflectionMap* probe, U32 face)
{
    LL_PROFILE_ZONE_SCOPED_CATEGORY_DISPLAY;
    // CF-CUT(GL): hacky hot-swap of camera specific render targets (gPipeline.mRT = &gPipeline.mAuxillaryRT)

    mLightScale = 1.f;
    static LLCachedControl<F32> max_local_light_ambiance(gSavedSettings, "RenderReflectionProbeMaxLocalLightAmbiance", 8.f);
    if (!isRadiancePass() && probe->getAmbiance() > max_local_light_ambiance)
    {
        mLightScale = max_local_light_ambiance / probe->getAmbiance();
    }

    // libcrystalfrost: a full update of the probe starts with face 0 of its irradiance pass (the realtime probe, which
    // is not mUpdatingProbe, updates all six faces every frame): the renderer captures it again then
    if (face == 0 && (probe != mUpdatingProbe || !isRadiancePass()))
    {
        ++probe->mRenderSerial;
    }

    if (probe == mDefaultProbe)
    {
        touch_default_probe(probe);

        // CF-CUT(GL): push the render type mask down to sky, water, terrain and clouds (the renderer's capture)
        probe->update(mProbeResolution * 4, face);
    }
    else
    {
        llassert(mRenderReflectionProbeLevel > 0); // should never update a probe that's not the default probe if reflection coverage is none
        probe->update(mProbeResolution * 4, face);
    }

    // CF-CUT(GL): gPipeline.mRT = &gPipeline.mMainRT; the gaussian blur, the mip chain copy into the cube map array and,
    //             on face 5, the radiance (gRadianceGenProgram) or irradiance (gIrradianceGenProgram) map generation
}""")
# updateUniforms: no UBO, no hero probes
m = rep(m, """    gPipeline.mHeroProbeManager.updateUniforms();

    // Get the hero data.

    mProbeData.heroBox = gPipeline.mHeroProbeManager.mHeroData.heroBox;
    mProbeData.heroSphere = gPipeline.mHeroProbeManager.mHeroData.heroSphere;
    mProbeData.heroShape  = gPipeline.mHeroProbeManager.mHeroData.heroShape;
    mProbeData.heroMipCount   = gPipeline.mHeroProbeManager.mHeroData.heroMipCount;
    mProbeData.heroProbeCount = gPipeline.mHeroProbeManager.mHeroData.heroProbeCount;

    //copy mProbeData into uniform buffer object
    if (mUBO == 0)
    {
        glGenBuffers(1, &mUBO);
    }

    {
        LL_PROFILE_ZONE_NAMED_CATEGORY_DISPLAY("rmmsu - update buffer");
        glBindBuffer(GL_UNIFORM_BUFFER, mUBO);
        glBufferData(GL_UNIFORM_BUFFER, sizeof(ReflectionProbeData), &mProbeData, GL_STREAM_DRAW);
        glBindBuffer(GL_UNIFORM_BUFFER, 0);
    }
""", """    // CF-CUT(MIRRORS): gPipeline.mHeroProbeManager.updateUniforms() and the hero data (no hero probes)
    mProbeData.heroProbeCount = 0;

    // CF-CUT(GL): copy mProbeData into the uniform buffer object (the renderer reads it: cf_probe_get_frame)
""")
m = replace_func(m, "void LLReflectionMapManager::setUniforms()", """void LLReflectionMapManager::setUniforms()
{
    // CF-CUT(GL): bind the UBO (glBindBufferBase)
}""")
m = cut_func(m, "void renderReflectionProbe(LLReflectionMap* probe,", "debug rendering of a probe")
m = replace_func(m, "void LLReflectionMapManager::renderDebug()", """void LLReflectionMapManager::renderDebug()
{
    // CF-CUT(GL): debug rendering of the probes
}""")
# initReflectionMaps: slot bookkeeping only
m = rep(m, """        if(mProbeResolution != probe_resolution)
        {
            mRenderTarget.release();
            mMipChain.clear();
        }
""", """        // CF-CUT(GL): release mRenderTarget and mMipChain when the resolution changes
""")
i = m.index("""        if (mTexture.isNull() ||
            mTexture->getWidth() != mProbeResolution ||""")
j = m.index("        // reset probe state\n", i)
m = m[:i] + """        // CF-CUT(GL): (re)allocate the radiance (mReflectionProbeCount + 2 cubes) and irradiance
        //             (LL_IRRADIANCE_MAP_RESOLUTION) cube map arrays. The renderer holds them; the stand-in marks the
        //             slots as allocated.
        if (mTexture.isNull())
        {
            mTexture = new LLCubeMapArray();
            mIrradianceMaps = new LLCubeMapArray();
        }

""" + m[j:]
i = m.index("    if (mVertexBuffer.isNull())\n    {\n        U32 mask = LLVertexBuffer::MAP_VERTEX;")
j = m.index("        mVertexBuffer = buff;\n    }\n", i) + len("        mVertexBuffer = buff;\n    }\n")
m = m[:i] + "    // CF-CUT(GL): the filter shaders' vertex buffer\n" + m[j:]
m = rep(m, """    mVertexBuffer = nullptr;
    mRenderTarget.release();

    mMipChain.clear();
""", """    // CF-CUT(GL): mVertexBuffer, mRenderTarget, mMipChain
""")
m = rep(m, """    glDeleteBuffers(1, &mUBO);
    mUBO = 0;
""", """    // CF-CUT(GL): glDeleteBuffers(1, &mUBO)
    mUBO = 0;
    mRealtimeProbe = nullptr;   // libcrystalfrost
""")
m = replace_func(m, "void LLReflectionMapManager::cleanupQueryPool()", """void LLReflectionMapManager::cleanupQueryPool()
{
    // CF-CUT(GL): glDeleteQueries (no occlusion queries)
    mQueryPool.clear();
}""")
m = m.replace("                GLint idx = neighbor->mProbeIndex;", "                S32 idx = neighbor->mProbeIndex;    // libcrystalfrost: GLint (no GL headers here)")
open(LIB + "llreflectionmapmanager.cpp", "w", encoding="utf-8").write(m)
print("ok")

# ---- second pass fixes on the generated files
def fix(path, pairs):
    s = open(LIB + path, encoding="utf-8").read()
    for a, b in pairs:
        assert s.count(a) == 1, (path, a[:80], s.count(a))
        s = s.replace(a, b)
    open(LIB + path, "w", encoding="utf-8").write(s)

fix("llreflectionmap.h", [("#ifndef LL_LLCUBEMAPARRAY_H\n", '#include "llrefcount.h"\n#ifndef LL_LLCUBEMAPARRAY_H\n')])
fix("llreflectionmapmanager.cpp", [
    ("    bool debug_updates = gPipeline.hasRenderDebugMask(LLPipeline::RENDER_DEBUG_PROBE_UPDATES) && mUpdatingProbe->mViewerObject;\n",
     "    // CF-CUT(HUD): the probe update debug text (RENDER_DEBUG_PROBE_UPDATES, LLViewerObject::setDebugText)\n    bool debug_updates = false;\n"),
    ("""        if (debug_updates)
        {
            mUpdatingProbe->mViewerObject->setDebugText(llformat("%.1f", (F32)gFrameTimeSeconds), LLColor4(1, 1, 1, 1));
        }
""", """        (void)debug_updates;    // CF-CUT(HUD): setDebugText()
"""),
    ("""    else if (debug_updates)
    {
        mUpdatingProbe->mViewerObject->setDebugText(llformat("%.1f", (F32)gFrameTimeSeconds), LLColor4(1, 1, 0, 1));
    }
""", """    // CF-CUT(HUD): else if (debug_updates) setDebugText()
"""),
])
print("fixed")
