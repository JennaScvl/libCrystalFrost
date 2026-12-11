/*
 * libcrystalfrost - llrender stand-ins for llappearance.
 *
 * llappearance is compiled unmodified with llrender's headers, but
 * libcrystalfrost has no OpenGL. The llrender symbols it references are only
 * reached by local texture compositing (LLTexLayerSet rendering), which a
 * server-baked viewer never runs. They are defined here as no-ops.
 *
 * The exception is the texture base classes. The ported LLViewerTexture
 * (port/seams/llviewertexture.h) derives from LLGLTexture as in Firestorm,
 * so LLTexture (lltexture.cpp, verbatim: it has no GL) and LLGLTexture are
 * defined here: LLGLTexture's pure state (boost level, texture state, full
 * size, texels per image) is copied verbatim from llgltexture.cpp, and every
 * method that would reach the GL texture (LLImageGL) is a no-op reporting
 * "no GL texture" (see the seam's header for what hasGLTexture() means).
 * gTextureManagerBridgep (lltexturemanagerbridge.cpp) is defined here too;
 * LLViewerTextureManager::init() installs the bridge.
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#include "linden_common.h"

#include "lltexture.h"
#include "llgltexture.h"
#include "cf_pick_mask.h"   // port/: the pick masks
#include "cf_ui_pixels.h"   // port/: the pixels of the textures the UI draws
#include "../../client/cf_bake_raster.h"   // the CPU raster the agent's avatar compositing draws into
#include "llimagegl.h"      // LLPointer<LLImageGL> mGLTexturep (always null here)
#include "lltexturemanagerbridge.h"
#include "llgl.h"
#include "llglstates.h"
#include "llglslshader.h"
#include "llrender.h"
#include "llrender2dutils.h"
#include "llrendertarget.h"
#include "llvertexbuffer.h"
#include "indra_constants.h"   // IMG_ALPHA_GRAD, IMG_ALPHA_GRAD_2D

//----------------------------------------------------------------------------
// lltexturemanagerbridge.cpp, verbatim
//----------------------------------------------------------------------------
// this is to resolve the dependence of llappearance and llrender: llappearance uses this bridge to get textures.
LLTextureManagerBridge* gTextureManagerBridgep = NULL;

//----------------------------------------------------------------------------
// lltexture.cpp, verbatim
//----------------------------------------------------------------------------
//virtual
LLTexture::~LLTexture()
{
}

S8   LLTexture::getType() const { llassert(false); return 0; }
void LLTexture::setKnownDrawSize(S32 width, S32 height) { llassert(false); }
bool LLTexture::bindDefaultImage(const S32 stage) { llassert(false); return false; }
bool LLTexture::bindDebugImage(const S32 stage) { llassert(false); return false; }
void LLTexture::forceImmediateUpdate() { llassert(false); }
void LLTexture::setActive() { llassert(false);  }
S32  LLTexture::getWidth(S32 discard_level) const { llassert(false); return 0; }
S32  LLTexture::getHeight(S32 discard_level) const { llassert(false); return 0; }
bool LLTexture::isActiveFetching() { llassert(false); return false; }
LLImageGL* LLTexture::getGLTexture() const { llassert(false); return nullptr; }
void LLTexture::updateBindStatsForTester() { }

//----------------------------------------------------------------------------
// llgltexture.cpp: state verbatim, GL texture parts no-ops
//----------------------------------------------------------------------------
// verbatim
LLGLTexture::LLGLTexture(bool usemipmaps)
{
    init();
    mUseMipMaps = usemipmaps;
}

// verbatim
LLGLTexture::LLGLTexture(const U32 width, const U32 height, const U8 components, bool usemipmaps)
{
    init();
    mFullWidth = width ;
    mFullHeight = height ;
    mUseMipMaps = usemipmaps;
    mComponents = components ;
    setTexelsPerImage();
}

LLGLTexture::LLGLTexture(const LLImageRaw* raw, bool usemipmaps)
{
    init();
    mUseMipMaps = usemipmaps ;
    // CF-CUT(GL): mGLTexturep = new LLImageGL(raw, usemipmaps); the sizes come from the raw image instead
    mFullWidth = raw ? raw->getWidth() : 0;
    mFullHeight = raw ? raw->getHeight() : 0;
    mComponents = raw ? raw->getComponents() : 0;
    setTexelsPerImage();
}

LLGLTexture::~LLGLTexture()
{
    cleanup();
    cf::bake_raster::forget(this);  // libcrystalfrost: its compositing pixels, if any
}

// verbatim
void LLGLTexture::init()
{
    mBoostLevel = LLGLTexture::BOOST_NONE;
    // <FS:minerjr> [FIRE-36016] - Re-added Store/Restore boost levels of selected objects
    // Added a previous boost level to allow for restoring boost after BOOST_SELECTED is applied
    mPrevBoostLevel = LLGLTexture::BOOST_NONE;
    // </FS:minerjr> [FIRE-36016]

    mFullWidth = 0;
    mFullHeight = 0;
    mTexelsPerImage = 0 ;
    mUseMipMaps = false ;
    mComponents = 0 ;

    mTextureState = NO_DELETE ;
    mDontDiscard = false;
    mNeedsGLTexture = false ;
}

void LLGLTexture::cleanup()
{
    // CF-CUT(GL): mGLTexturep->cleanup()
}

// virtual
void LLGLTexture::dump()
{
    // CF-CUT(GL): mGLTexturep->dump()
}

// verbatim
void LLGLTexture::setBoostLevel(S32 level)
{
    if(mBoostLevel != level)
    {
        mBoostLevel = level ;
        if(mBoostLevel != LLGLTexture::BOOST_NONE
           && mBoostLevel != LLGLTexture::BOOST_ICON
           && mBoostLevel != LLGLTexture::BOOST_THUMBNAIL
           && mBoostLevel != LLGLTexture::BOOST_TERRAIN)
        {
            setNoDelete() ;
        }
    }
}

// verbatim
// <FS:minerjr> [FIRE-36016] - Re-added Store/Restore boost levels of selected objects
// Changes the current boost level back to the previous value
void LLGLTexture::restoreBoostLevel()
{
    mBoostLevel = mPrevBoostLevel;
}

// verbatim
// Stores the current boost level in the previous boost
void LLGLTexture::storeBoostLevel()
{
    mPrevBoostLevel = mBoostLevel;
}
// </FS:minerjr> [FIRE-36016]

// verbatim
void LLGLTexture::forceActive()
{
    mTextureState = ACTIVE ;
}

// verbatim
void LLGLTexture::setActive()
{
    if(mTextureState != NO_DELETE)
    {
        mTextureState = ACTIVE ;
    }
}

// verbatim
//set the texture to stay in memory
void LLGLTexture::setNoDelete()
{
    mTextureState = NO_DELETE ;
}

// Only reached by local texture compositing (no GL texture is ever created).
void LLGLTexture::generateGLTexture() { }
LLImageGL* LLGLTexture::getGLTexture() const { return mGLTexturep; }
bool LLGLTexture::createGLTexture() { return false; }
// libcrystalfrost: while the agent's avatar composites (the static images and the alpha params' processed masks are
// created then), the raw image is kept as the texture's pixels for the CPU raster (cf_bake_raster.h) and the
// texture takes its size, as the GL texture would. Otherwise there is no GL texture to create.
bool LLGLTexture::createGLTexture(S32 discard_level, const LLImageRaw* imageraw, S32 usename, bool to_create, S32 category, bool defer_copy, LLGLuint* tex_name)
{
    if (!cf::bake_raster::active() || !imageraw || discard_level != 0)
    {
        return false;
    }
    cf::bake_raster::storePixels(this, imageraw);
    mFullWidth = imageraw->getWidth();
    mFullHeight = imageraw->getHeight();
    mComponents = imageraw->getComponents();
    setTexelsPerImage();
    return true;
}
// libcrystalfrost: a GL_ALPHA texture samples as (0, 0, 0, a) in the compositing raster.
void LLGLTexture::setExplicitFormat(LLGLint internal_format, LLGLenum primary_format, LLGLenum type_format, bool swap_bytes)
{
    if (cf::bake_raster::active())
    {
        cf::bake_raster::setAlphaFormat(this, primary_format == GL_ALPHA);
    }
}
void LLGLTexture::setAddressMode(LLTexUnit::eTextureAddressMode mode) { }
void LLGLTexture::setFilteringOption(LLTexUnit::eTextureFilterOptions option) { }
// libcrystalfrost: a texture the UI draws from the UI pixel store (cf_ui_pixels.h: a local texture made from a raw
// image) gets the sub image there; for any other texture it is a no-op.
bool LLGLTexture::setSubImage(const LLImageRaw* imageraw, S32 x_pos, S32 y_pos, S32 width, S32 height, LLGLuint use_name)
{
    if (!imageraw || !cf::uipixels::has(this))
    {
        return false;
    }
    cf::uipixels::update(this, imageraw->getData(), imageraw->getWidth(), imageraw->getHeight(),
                         imageraw->getComponents(), x_pos, y_pos, width, height);
    return true;
}
bool LLGLTexture::setSubImage(const U8* datap, S32 data_width, S32 data_height, S32 x_pos, S32 y_pos, S32 width, S32 height, LLGLuint use_name)
{
    if (!datap || !cf::uipixels::has(this))
    {
        return false;
    }
    cf::uipixels::update(this, datap, data_width, data_height, getComponents(), x_pos, y_pos, width, height);
    return true;
}
void LLGLTexture::setGLTextureCreated (bool initialized) { }
void LLGLTexture::setCategory(S32 category) { }
void LLGLTexture::setTexName(LLGLuint texName) { }
void LLGLTexture::setTarget(const LLGLenum target, const LLTexUnit::eTextureType bind_target) { }
void LLGLTexture::destroyGLTexture() { }
void LLGLTexture::forceUpdateBindStats(void) const { }

// The GL texture's sizes: the full size known for the texture (Firestorm: the LLImageGL's size at the discard).
//virtual
S32 LLGLTexture::getWidth(S32 discard_level) const
{
    return discard_level > 0 ? (S32)(mFullWidth >> discard_level) : (S32)mFullWidth;
}

//virtual
S32 LLGLTexture::getHeight(S32 discard_level) const
{
    return discard_level > 0 ? (S32)(mFullHeight >> discard_level) : (S32)mFullHeight;
}

S32 LLGLTexture::getMaxDiscardLevel() const { return MAX_DISCARD_LEVEL; }
S32 LLGLTexture::getDiscardLevel() const { return -1; }     // no GL texture: nothing loaded
// libcrystalfrost: the invisiprim gradients, which Firestorm loads as GL_ALPHA local images
// (llviewertexturelist.cpp doPreloadImages: alpha_gradient.tga / alpha_gradient_2d.j2c, GL_ALPHA8, GL_ALPHA).
static bool isGLAlphaImage(const LLUUID& id)
{
    return id == IMG_ALPHA_GRAD || id == IMG_ALPHA_GRAD_2D;
}

// libcrystalfrost: a texture the renderer uploads has no GL image here; the decoded image's components stand in
// (cf_pick_mask.h), as LLImageGL::getComponents() would report.
S8  LLGLTexture::getComponents() const
{
    if (isGLAlphaImage(getID()))
    {
        return 1;   // GL_ALPHA8 (LLImageGL::setImage's component count for it)
    }
    S32 components = 0;
    bool alpha_mask = false;
    if (mComponents == 0 && cf::pickmask::alphaInfo(getID(), components, alpha_mask))
    {
        return (S8)components;
    }
    return mComponents;
}
LLGLuint LLGLTexture::getTexName() const { return 0; }
// libcrystalfrost: "has the decoded image been handed over" (see seams/llviewertexture.h).
bool LLGLTexture::hasGLTexture() const { return mFullWidth > 0 && mFullHeight > 0; }
bool LLGLTexture::getBoundRecently() const { return false; }
LLTexUnit::eTextureType LLGLTexture::getTarget(void) const { return LLTexUnit::TT_TEXTURE; }
LLTexUnit::eTextureAddressMode LLGLTexture::getAddressMode(void) const { return LLTexUnit::TAM_WRAP; }
S32Bytes LLGLTexture::getTextureMemory() const { return S32Bytes(0); }
// libcrystalfrost: only the invisiprim gradients would answer here (LLViewerTextureList::doPreloadImages loads them
// from alpha_gradient(_2d).tga as GL_ALPHA local images; every other image's format is no LLVolumeGeometryManager
// test), so LLVolumeGeometryManager files their opaque faces in PASS_INVISIBLE (water exclusion) as Firestorm does.
LLGLenum LLGLTexture::getPrimaryFormat() const { return isGLAlphaImage(getID()) ? GL_ALPHA : 0; }
// libcrystalfrost: LLImageGL::getIsAlphaMask() (its alpha analysis) is the fetcher's (cf_pick_mask.h).
bool LLGLTexture::getIsAlphaMask() const
{
    S32 components = 0;
    bool alpha_mask = false;
    return cf::pickmask::alphaInfo(getID(), components, alpha_mask) && alpha_mask;
}
// [RLVa:KB] - Checked: RLVa-2.2 (@setoverlay)
// libcrystalfrost: LLImageGL's pick mask, built when the texture is decoded (port/cf_pick_mask.h)
bool LLGLTexture::getMask(const LLVector2 &tc) const { return cf::pickmask::getMask(getID(), tc); }
// [/RLVa:KB]
F32 LLGLTexture::getTimePassedSinceLastBound() { return 0.f; }
bool LLGLTexture::getMissed() const { return false; }
bool LLGLTexture::isJustBound() const { return false; }
bool LLGLTexture::isGLTextureCreated() const { return false; }

// verbatim
void LLGLTexture::setTexelsPerImage()
{
    U32 fullwidth = llmin(mFullWidth,U32(MAX_IMAGE_SIZE_DEFAULT));
    U32 fullheight = llmin(mFullHeight,U32(MAX_IMAGE_SIZE_DEFAULT));
    mTexelsPerImage = (U32)fullwidth * fullheight;
}

// verbatim
static LLUUID sStubUUID;

const LLUUID& LLGLTexture::getID() const { return sStubUUID; }

//----------------------------------------------------------------------------
// The rest of llrender that llappearance references. Only reached by local
// texture compositing (LLTexLayerSet::render(), LLTexLayer::render() /
// renderMorphMasks(), LLTexLayerSetBuffer::renderTexLayerSet() /
// pushProjection()), the collision volume debug draw
// (LLAvatarJointCollisionVolume::renderCollision()) and LLLocalTextureObject's
// texture bind. libcrystalfrost never composites locally (LLViewerTexLayerSetBuffer
// is never rendered), so all of these are no-ops. The globals exist so the
// references resolve; their constructors build nothing.
//----------------------------------------------------------------------------
thread_local LLRender gGL;              // llrender.cpp
LLGLManager gGLManager;                 // llgl.cpp
LLGLSLShader gAlphaMaskProgram;         // llglslshader.cpp
bool LLRender::sNsightDebugSupport = false;
LLRenderTarget* LLRenderTarget::sBoundTarget = NULL;

// Only reached by local texture compositing. The immediate mode (begin/end, vertices, colours, UVs, the UI
// matrix), the texture units, LLGLState and shader binding are defined by the UI draw list
// (client/cf_ui_draw.cpp), which records what the UI draws.
// llrender.cpp LLRender::LLRender(): the matrix stacks start as identity (the UI draw list,
// client/cf_ui_draw.cpp, applies the modelview matrix to what it records).
LLRender::LLRender()
{
    for (U32 i = 0; i < NUM_MATRIX_MODES; ++i)
    {
        for (U32 j = 0; j < LL_MATRIX_STACK_DEPTH; ++j)
        {
            mMatrix[i][j] = glm::identity<glm::mat4>();
        }
        mMatIdx[i] = 0;
        mMatHash[i] = 0;
        mCurMatHash[i] = 0xFFFFFFFF;
    }
    mMatrixMode = LLRender::MM_MODELVIEW;
}
LLRender::~LLRender() { }
void LLRender::diffuseColor3f(F32 r, F32 g, F32 b) { }
// libcrystalfrost: the agent's avatar compositing draws into the CPU raster (cf_bake_raster.h); nothing else
// reaches these.
void LLRender::setColorMask(bool writeColor, bool writeAlpha)
{
    if (cf::bake_raster::active()) cf::bake_raster::setColorMask(writeColor, writeAlpha);
}
void LLRender::setSceneBlendType(eBlendType type)
{
    if (cf::bake_raster::active()) cf::bake_raster::setSceneBlendType(type);
}
void LLRender::blendFunc(eBlendFactor sfactor, eBlendFactor dfactor)
{
    if (cf::bake_raster::active()) cf::bake_raster::blendFunc(sfactor, dfactor);
}
void LLRender::ortho(F32 left, F32 right, F32 bottom, F32 top, F32 zNear, F32 zFar) { }
// libcrystalfrost: the matrix stack (pushMatrix .. matrixMode) is defined by the UI draw list (client/cf_ui_draw.cpp).

// Only reached by local texture compositing.
LLLightState::LLLightState(S32 index) { mIndex = index; }

// Only reached by local texture compositing.
LLGLManager::LLGLManager() { }

// Only reached by local texture compositing.
// llglslshader.cpp declares it 0; llviewershadermgr.cpp sets it (Firestorm: 4, leaving GL units for shadow and
// reflection maps). libcrystalfrost: LLPipeline::init() sets it from RenderMaxTextureIndex (0 = off, 4, 8 or 16; at most
// CF_BATCH_MAX_TEXTURES, the renderer's texture slots). genDrawInfo() cuts a batch when a draw would need more.
S32 LLGLSLShader::sIndexedTextureChannels = 4;
LLGLSLShader::LLGLSLShader() { }
LLGLSLShader::~LLGLSLShader() { }
// libcrystalfrost: gAlphaMaskProgram's minimum_alpha in the compositing raster (cf_bake_raster.h)
void LLGLSLShader::setMinimumAlpha(F32 minimum)
{
    if (cf::bake_raster::active()) cf::bake_raster::setMinimumAlpha(minimum);
}

// Only reached by local texture compositing.
void LLVertexBuffer::unbind() { }

LLGLDepthTest::LLGLDepthTest(GLboolean depth_enabled, GLboolean write_enabled, GLenum depth_func) { }
LLGLDepthTest::~LLGLDepthTest() { }

// llgl.cpp: the viewer's -noninteractive mode (no window, no voice). libcrystalfrost always has a renderer.
bool gNonInteractive = false;

// llgl.cpp: stop_glerror() / LL_GL_ERRS checks. There is no GL context to query.
void assert_glerror() { }

// llglheaders.h: GL entry points the ported viewer texture layers reference. libcrystalfrost: the agent's avatar
// compositing reads back the CPU raster (cf_bake_raster.h): the bake's colour for the upload and the morph masks.
static void APIENTRY cf_glReadPixels(GLint x, GLint y, GLsizei width, GLsizei height, GLenum format, GLenum type, void* pixels)
{
    cf::bake_raster::readPixels(x, y, width, height, format, type, pixels);
}
static GLenum APIENTRY cf_glGetError()
{
    return GL_NO_ERROR;
}
PFNGLREADPIXELSPROC                 glReadPixels = cf_glReadPixels;
PFNGLGETERRORPROC                   glGetError = cf_glGetError;
PFNGLGETTEXIMAGEPROC                glGetTexImage = nullptr;
PFNGLGETTEXLEVELPARAMETERIVPROC     glGetTexLevelParameteriv = nullptr;

// llrender.cpp, verbatim (math the avatar picking uses)
glm::vec3 mul_mat4_vec3(const glm::mat4& mat, const glm::vec3& vec)
{
#if 1 // SIMD path results in strange crashes. Fall back to scalar for now.
    const float w = vec[0] * mat[0][3] + vec[1] * mat[1][3] + vec[2] * mat[2][3] + mat[3][3];
    return glm::vec3(
       (vec[0] * mat[0][0] + vec[1] * mat[1][0] + vec[2] * mat[2][0] + mat[3][0]) / w,
       (vec[0] * mat[0][1] + vec[1] * mat[1][1] + vec[2] * mat[2][1] + mat[3][1]) / w,
       (vec[0] * mat[0][2] + vec[1] * mat[1][2] + vec[2] * mat[2][2] + mat[3][2]) / w
    );
#else
    LLVector4a x, y, z, s, t, p, q;

    x.splat(vec.x);
    y.splat(vec.y);
    z.splat(vec.z);

    s.splat<3>(mat[0].data);
    t.splat<3>(mat[1].data);
    p.splat<3>(mat[2].data);
    q.splat<3>(mat[3].data);

    s.mul(x);
    t.mul(y);
    p.mul(z);
    q.add(s);
    t.add(p);
    q.add(t);

    x.mul(mat[0].data);
    y.mul(mat[1].data);
    z.mul(mat[2].data);

    x.add(y);
    z.add(mat[3].data);
    LLVector4a res;
    res.load3(glm::value_ptr(vec));
    res.setAdd(x, z);
    res.div(q);
    return glm::make_vec3(res.getF32ptr());
#endif
}

// llrender.cpp, verbatim: LLSettingsVOSky::applySpecial() sets it from the sky (the legacy "classic" lighting mode)
bool LLRender::sClassicMode = false;

// llrender.cpp get_current_modelview(): CF-CUT(GL) there is no GL matrix stack. Identity, so the uniforms
// LLSettingsVOWater::applySpecial() transforms to eye space (the water and clip planes) stay in agent space.
glm::mat4 get_current_modelview()
{
    return glm::mat4(1.f);
}

// llrender.cpp, verbatim: the GL modelview Firestorm keeps for its shaders (set_current_modelview()). Here the
// reflection probe manager reads it (getReflectionMaps(), updateUniforms(), LLReflectionMap::getBox()); the
// probe publisher (client/cf_probes.cpp) sets it to the world camera's modelview around those calls.
F32 gGLModelView[16];

// llvertexbuffer.cpp, verbatim: get the next highest power of two of v (or v if v is already a power of two)
U32 nhpo2(U32 v)
{
    U32 r = 1;
    while (r < v) {
        r *= 2;
    }
    return r;
}
