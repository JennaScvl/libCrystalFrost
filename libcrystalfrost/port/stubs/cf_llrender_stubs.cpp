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
#include "cf_pick_mask.h"
#include "cf_ui_pixels.h"
#include "llimagegl.h"
#include "lltexturemanagerbridge.h"
#include "llgl.h"
#include "llglstates.h"
#include "llglslshader.h"
#include "llrender.h"
#include "llrender2dutils.h"
#include "llrendertarget.h"
#include "llvertexbuffer.h"

//----------------------------------------------------------------------------
//----------------------------------------------------------------------------
LLTextureManagerBridge* gTextureManagerBridgep = NULL;

//----------------------------------------------------------------------------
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
//----------------------------------------------------------------------------
LLGLTexture::LLGLTexture(bool usemipmaps)
{
    init();
    mUseMipMaps = usemipmaps;
}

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
    mFullWidth = raw ? raw->getWidth() : 0;
    mFullHeight = raw ? raw->getHeight() : 0;
    mComponents = raw ? raw->getComponents() : 0;
    setTexelsPerImage();
}

LLGLTexture::~LLGLTexture()
{
    cleanup();
}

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
}

// virtual
void LLGLTexture::dump()
{
}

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

// <FS:minerjr> [FIRE-36016] - Re-added Store/Restore boost levels of selected objects
// Changes the current boost level back to the previous value
void LLGLTexture::restoreBoostLevel()
{
    mBoostLevel = mPrevBoostLevel;
}

// Stores the current boost level in the previous boost
void LLGLTexture::storeBoostLevel()
{
    mPrevBoostLevel = mBoostLevel;
}
// </FS:minerjr> [FIRE-36016]

void LLGLTexture::forceActive()
{
    mTextureState = ACTIVE ;
}

void LLGLTexture::setActive()
{
    if(mTextureState != NO_DELETE)
    {
        mTextureState = ACTIVE ;
    }
}

//set the texture to stay in memory
void LLGLTexture::setNoDelete()
{
    mTextureState = NO_DELETE ;
}

void LLGLTexture::generateGLTexture() { }
LLImageGL* LLGLTexture::getGLTexture() const { return mGLTexturep; }
bool LLGLTexture::createGLTexture() { return false; }
bool LLGLTexture::createGLTexture(S32 discard_level, const LLImageRaw* imageraw, S32 usename, bool to_create, S32 category, bool defer_copy, LLGLuint* tex_name) { return false; }
void LLGLTexture::setExplicitFormat(LLGLint internal_format, LLGLenum primary_format, LLGLenum type_format, bool swap_bytes) { }
void LLGLTexture::setAddressMode(LLTexUnit::eTextureAddressMode mode) { }
void LLGLTexture::setFilteringOption(LLTexUnit::eTextureFilterOptions option) { }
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
S32 LLGLTexture::getDiscardLevel() const { return -1; }
S8  LLGLTexture::getComponents() const
{
    S32 components = 0;
    bool alpha_mask = false;
    if (mComponents == 0 && cf::pickmask::alphaInfo(getID(), components, alpha_mask))
    {
        return (S8)components;
    }
    return mComponents;
}
LLGLuint LLGLTexture::getTexName() const { return 0; }
bool LLGLTexture::hasGLTexture() const { return mFullWidth > 0 && mFullHeight > 0; }
bool LLGLTexture::getBoundRecently() const { return false; }
LLTexUnit::eTextureType LLGLTexture::getTarget(void) const { return LLTexUnit::TT_TEXTURE; }
LLTexUnit::eTextureAddressMode LLGLTexture::getAddressMode(void) const { return LLTexUnit::TAM_WRAP; }
S32Bytes LLGLTexture::getTextureMemory() const { return S32Bytes(0); }
LLGLenum LLGLTexture::getPrimaryFormat() const { return 0; }
bool LLGLTexture::getIsAlphaMask() const
{
    S32 components = 0;
    bool alpha_mask = false;
    return cf::pickmask::alphaInfo(getID(), components, alpha_mask) && alpha_mask;
}
// [RLVa:KB] - Checked: RLVa-2.2 (@setoverlay)
bool LLGLTexture::getMask(const LLVector2 &tc) const { return cf::pickmask::getMask(getID(), tc); }
// [/RLVa:KB]
F32 LLGLTexture::getTimePassedSinceLastBound() { return 0.f; }
bool LLGLTexture::getMissed() const { return false; }
bool LLGLTexture::isJustBound() const { return false; }
bool LLGLTexture::isGLTextureCreated() const { return false; }

void LLGLTexture::setTexelsPerImage()
{
    U32 fullwidth = llmin(mFullWidth,U32(MAX_IMAGE_SIZE_DEFAULT));
    U32 fullheight = llmin(mFullHeight,U32(MAX_IMAGE_SIZE_DEFAULT));
    mTexelsPerImage = (U32)fullwidth * fullheight;
}

static LLUUID sStubUUID;

const LLUUID& LLGLTexture::getID() const { return sStubUUID; }

//----------------------------------------------------------------------------
//----------------------------------------------------------------------------
thread_local LLRender gGL;
LLGLManager gGLManager;
LLGLSLShader gAlphaMaskProgram;
bool LLRender::sNsightDebugSupport = false;
LLRenderTarget* LLRenderTarget::sBoundTarget = NULL;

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
void LLRender::setColorMask(bool writeColor, bool writeAlpha) { }
void LLRender::setSceneBlendType(eBlendType type) { }
void LLRender::blendFunc(eBlendFactor sfactor, eBlendFactor dfactor) { }
void LLRender::ortho(F32 left, F32 right, F32 bottom, F32 top, F32 zNear, F32 zFar) { }

LLLightState::LLLightState(S32 index) { mIndex = index; }

LLGLManager::LLGLManager() { }

S32 LLGLSLShader::sIndexedTextureChannels = 4;
LLGLSLShader::LLGLSLShader() { }
LLGLSLShader::~LLGLSLShader() { }
void LLGLSLShader::setMinimumAlpha(F32 minimum) { }

void LLVertexBuffer::unbind() { }

LLGLDepthTest::LLGLDepthTest(GLboolean depth_enabled, GLboolean write_enabled, GLenum depth_func) { }
LLGLDepthTest::~LLGLDepthTest() { }

bool gNonInteractive = false;

void assert_glerror() { }

PFNGLREADPIXELSPROC                 glReadPixels = nullptr;
PFNGLGETERRORPROC                   glGetError = nullptr;
PFNGLGETTEXIMAGEPROC                glGetTexImage = nullptr;
PFNGLGETTEXLEVELPARAMETERIVPROC     glGetTexLevelParameteriv = nullptr;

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

bool LLRender::sClassicMode = false;

glm::mat4 get_current_modelview()
{
    return glm::mat4(1.f);
}

F32 gGLModelView[16];

U32 nhpo2(U32 v)
{
    U32 r = 1;
    while (r < v) {
        r *= 2;
    }
    return r;
}
