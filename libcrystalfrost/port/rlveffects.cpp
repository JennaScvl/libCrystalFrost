/**
 *
 * Copyright (c) 2021, Kitty Barnett
 *
 * The source code in this file is provided to you under the terms of the
 * GNU Lesser General Public License, version 2.1, but WITHOUT ANY WARRANTY;
 * without even the implied warranty of MERCHANTABILITY or FITNESS FOR A
 * PARTICULAR PURPOSE. Terms of the LGPL can be found in doc/LGPL-licence.txt
 * in this distribution, or online at http://www.gnu.org/licenses/lgpl-2.1.txt
 *
 * By copying, modifying or distributing this software, you acknowledge that
 * you have read and understood your obligations described above, and agree to
 * abide by those obligations.
 *
 */

#include "llviewerprecompiledheaders.h"

// libcrystalfrost: llviewershadermgr.h, pipeline.h: the effects' GL drawing is cut (CF-PORT-NEXT(VFX))

#include "llagent.h"
#include "llfasttimer.h"
#include "llviewertexturelist.h"
#include "llviewerwindow.h"
#include "llvoavatarself.h"

#include "rlveffects.h"
#include "rlvhandler.h"

// ====================================================================================
// RlvOverlayEffect class
//

const float c_DefaultAlpha = 1.0f;
const float c_DefaultColor[3] = { 1.0f, 1.0f, 1.0f };

RlvOverlayEffect::RlvOverlayEffect(const LLUUID& idRlvObj)
    : LLVisualEffect(idRlvObj, EVisualEffect::RlvOverlay, EVisualEffectType::Custom)
    , m_nAlpha(c_DefaultAlpha)
    , m_fBlockTouch(false)
    , m_Color(LLColor3(c_DefaultColor))
{
    m_fEnabled = false;
}

RlvOverlayEffect::~RlvOverlayEffect()
{
    clearImage();
}

// static
ERlvCmdRet RlvOverlayEffect::onAlphaValueChanged(const LLUUID& idRlvObj, const boost::optional<RlvBehaviourModifierValue> newValue)
{
    if (RlvOverlayEffect* pEffect = LLVfxManager::instance().getEffect<RlvOverlayEffect>(idRlvObj))
    {
        pEffect->m_nAlpha = (newValue) ? boost::get<float>(newValue.value()) : c_DefaultAlpha;
    }
    return RLV_RET_SUCCESS;
}

// static
ERlvCmdRet RlvOverlayEffect::onColorValueChanged(const LLUUID& idRlvObj, const boost::optional<RlvBehaviourModifierValue> newValue)
{
    if (RlvOverlayEffect* pEffect = LLVfxManager::instance().getEffect<RlvOverlayEffect>(idRlvObj))
    {
        pEffect->m_Color = LLColor3( (newValue) ? boost::get<LLVector3>(newValue.value()).mV : c_DefaultColor);
    }
    return RLV_RET_SUCCESS;
}

// static
ERlvCmdRet RlvOverlayEffect::onTextureChanged(const LLUUID& idRlvObj, const boost::optional<RlvBehaviourModifierValue> newValue)
{
    if (RlvOverlayEffect* pEffect = LLVfxManager::instance().getEffect<RlvOverlayEffect>(idRlvObj))
    {
        if (newValue)
            pEffect->setImage(boost::get<LLUUID>(newValue.value()));
        else
            pEffect->clearImage();
    }
    return RLV_RET_SUCCESS;
}

void RlvOverlayEffect::clearImage()
{
    if (m_pImage)
    {
        m_pImage->setBoostLevel(m_nImageOrigBoost);
        m_pImage = nullptr;
    }
}

LLUUID RlvOverlayEffect::getImageId() const
{
    return (m_pImage) ? m_pImage->getID() : LLUUID::null;
}

bool RlvOverlayEffect::hitTest(const LLCoordGL& ptMouse) const
{
    if (!m_pImage)
        return false;

    // libcrystalfrost: m_pImage->getMask() reads the GL image's pick mask (llimagegl.cpp updatePickMask()); here the same
    // test runs on the saved raw image (setImage() asks for it). Until it arrives there is no GL image to test either.
    LLImageRaw* pRaw = const_cast<LLViewerFetchedTexture*>(m_pImage.get())->getSavedRawImage();
    if ( (!pRaw) || (!pRaw->getData()) || (pRaw->getWidth() <= 0) || (pRaw->getHeight() <= 0) )
        return false;
    return (m_fBlockTouch) && (imageMask(pRaw, LLVector2((float)ptMouse.mX / gViewerWindow->getWorldViewWidthScaled(), (float)ptMouse.mY / gViewerWindow->getWorldViewHeightScaled())));
}

// libcrystalfrost: llimagegl.cpp LLImageGL::getMask() over the pick mask updatePickMask() builds: every other texel of
// every other row, set where alpha > 32; an image without an alpha channel has no pick mask, and getMask() is then true.
// static
bool RlvOverlayEffect::imageMask(const LLImageRaw* pRaw, const LLVector2& tc)
{
    const S32 nWidth = pRaw->getWidth(), nHeight = pRaw->getHeight();
    if (pRaw->getComponents() != 4)
        return true;

    F32 u = 0.f, v = 0.f;
    if (LL_LIKELY(tc.isFinite()))
    {
        u = tc.mV[0] - floorf(tc.mV[0]);
        v = tc.mV[1] - floorf(tc.mV[1]);
    }
    if (LL_UNLIKELY(u < 0.f || u > 1.f || v < 0.f || v > 1.f))
    {
        u = v = 0.f;
    }

    // createPickMask(): (size / 2 + 1) bits a row, of which getMask() reads size / 2 + 1 (x, y <= mPickMaskWidth)
    const S32 nPickWidth = nWidth / 2, nPickHeight = nHeight / 2;
    const S32 x = llmin(llfloor(u * nPickWidth), nPickWidth), y = llmin(llfloor(v * nPickHeight), nPickHeight);
    const S32 px = llmin(x * 2, nWidth - 1), py = llmin(y * 2, nHeight - 1);
    return pRaw->getData()[(py * nWidth + px) * 4 + 3] > 32;
}

void RlvOverlayEffect::setImage(const LLUUID& idTexture)
{
    if ( (m_pImage) && (m_pImage->getID() == idTexture) )
        return;

    clearImage();
    m_pImage = LLViewerTextureManager::getFetchedTexture(idTexture, FTT_DEFAULT, MIPMAP_YES, LLGLTexture::BOOST_NONE, LLViewerTexture::LOD_TEXTURE);
    m_nImageOrigBoost = m_pImage->getBoostLevel();
    m_pImage->setBoostLevel(LLGLTexture::BOOST_PREVIEW);
    m_pImage->forceToSaveRawImage(0);
    // libcrystalfrost: Firestorm's fetcher already works on every texture it was asked for; here the image hitTest()
    // reads is requested now (as setForSculpt() does). The renderer gets the texture from client/cf_rlv_overlay.cpp.
    if ( (!m_pImage->getSavedRawImage()) && (!m_pImage->isMissingAsset()) )
    {
        if (cf::TextureSource* pSource = cf::textureSource())
            pSource->requestImage(m_pImage);
    }
}

void RlvOverlayEffect::run(const LLVisualEffectParams*)
{
    // libcrystalfrost: the renderer draws the overlay (the image over the world view, m_Color and m_nAlpha): it reads
    // them through client/cf_rlv_overlay.cpp (cf_rlv_overlay_get_frame)
}

// ====================================================================================
// RlvSphereEffect class
//

const int   c_SphereDefaultMode = 0;
const int   c_SphereDefaultOrigin = 0;
const float c_SphereDefaultColor[4] = { 0.0, 0.f, 0.f, 0.f };
const float c_SphereDefaultDistance = 0.0f;
const int   c_SphereDefaultDistanceExtend = 1;
const float c_SphereDefaultAlpha = 1.0f;

RlvSphereEffect::RlvSphereEffect(const LLUUID& idRlvObj)
    : LLVisualEffect(idRlvObj, EVisualEffect::RlvSphere, EVisualEffectType::PostProcessShader)
    , m_eMode((ESphereMode)c_SphereDefaultMode)
    , m_eOrigin((ESphereOrigin)c_SphereDefaultOrigin)
    , m_Params(LLVector4(c_SphereDefaultColor))
    , m_nDistanceMin(c_SphereDefaultDistance), m_nDistanceMax(c_SphereDefaultDistance)
    , m_eDistExtend((ESphereDistExtend)c_SphereDefaultDistanceExtend)
    , m_nValueMin(c_SphereDefaultAlpha), m_nValueMax(c_SphereDefaultAlpha)
    , m_nTweenDuration(0.f)
{
}

RlvSphereEffect::~RlvSphereEffect()
{
}

// static
ERlvCmdRet RlvSphereEffect::onModeChanged(const LLUUID& idRlvObj, const boost::optional<RlvBehaviourModifierValue> newValue)
{
    if (RlvSphereEffect* pEffect = LLVfxManager::instance().getEffect<RlvSphereEffect>(idRlvObj))
    {
        pEffect->m_eMode = (ESphereMode)((newValue) ? boost::get<int>(newValue.value()) : c_SphereDefaultMode);
    }
    return RLV_RET_SUCCESS;
}

// static
ERlvCmdRet RlvSphereEffect::onOriginChanged(const LLUUID& idRlvObj, const boost::optional<RlvBehaviourModifierValue> newValue)
{
    if (RlvSphereEffect* pEffect = LLVfxManager::instance().getEffect<RlvSphereEffect>(idRlvObj))
    {
        pEffect->m_eOrigin = (ESphereOrigin)((newValue) ? boost::get<int>(newValue.value()) : c_SphereDefaultOrigin);
    }
    return RLV_RET_SUCCESS;
}

// static
ERlvCmdRet RlvSphereEffect::onColorChanged(const LLUUID& idRlvObj, const boost::optional<RlvBehaviourModifierValue> newValue)
{
    if (RlvSphereEffect* pEffect = LLVfxManager::instance().getEffect<RlvSphereEffect>(idRlvObj))
    {
        LLVector4 vecColor = (newValue) ? LLVector4(boost::get<LLVector3>(newValue.value()), 1.0f) : LLVector4(c_SphereDefaultColor);
        if (!pEffect->m_nTweenDuration)
            pEffect->m_Params = vecColor;
        else
            pEffect->m_Params.start(vecColor, pEffect->m_nTweenDuration);
    }
    return RLV_RET_SUCCESS;
}

// static
ERlvCmdRet RlvSphereEffect::onDistMinChanged(const LLUUID& idRlvObj, const boost::optional<RlvBehaviourModifierValue> newValue)
{
    if (RlvSphereEffect* pEffect = LLVfxManager::instance().getEffect<RlvSphereEffect>(idRlvObj))
    {
        float nDistanceMin = (newValue) ? boost::get<float>(newValue.value()) : c_SphereDefaultDistance;
        if (!pEffect->m_nTweenDuration)
            pEffect->m_nDistanceMin = nDistanceMin;
        else
            pEffect->m_nDistanceMin.start(nDistanceMin, pEffect->m_nTweenDuration);
    }
    return RLV_RET_SUCCESS;
}

// static
ERlvCmdRet RlvSphereEffect::onDistMaxChanged(const LLUUID& idRlvObj, const boost::optional<RlvBehaviourModifierValue> newValue)
{
    if (RlvSphereEffect* pEffect = LLVfxManager::instance().getEffect<RlvSphereEffect>(idRlvObj))
    {
        float nDistanceMax = (newValue) ? boost::get<float>(newValue.value()) : c_SphereDefaultDistance;
        if (!pEffect->m_nTweenDuration)
            pEffect->m_nDistanceMax = nDistanceMax;
        else
            pEffect->m_nDistanceMax.start(nDistanceMax, pEffect->m_nTweenDuration);
    }
    return RLV_RET_SUCCESS;
}

// static
ERlvCmdRet RlvSphereEffect::onDistExtendChanged(const LLUUID& idRlvObj, const boost::optional<RlvBehaviourModifierValue> newValue)
{
    if (RlvSphereEffect* pEffect = LLVfxManager::instance().getEffect<RlvSphereEffect>(idRlvObj))
    {
        pEffect->m_eDistExtend = (ESphereDistExtend)((newValue) ? boost::get<int>(newValue.value()) : c_SphereDefaultDistanceExtend);
    }
    return RLV_RET_SUCCESS;
}

// static
ERlvCmdRet RlvSphereEffect::onParamsChanged(const LLUUID& idRlvObj, const boost::optional<RlvBehaviourModifierValue> newValue)
{
    if (RlvSphereEffect* pEffect = LLVfxManager::instance().getEffect<RlvSphereEffect>(idRlvObj))
    {
        LLVector4 params = LLVector4((newValue) ? boost::get<LLVector4>(newValue.value()).mV : c_SphereDefaultColor);
        if (!pEffect->m_nTweenDuration)
            pEffect->m_Params = params;
        else
            pEffect->m_Params.start(params, pEffect->m_nTweenDuration);
    }
    return RLV_RET_SUCCESS;
}

// static
ERlvCmdRet RlvSphereEffect::onTweenDurationChanged(const LLUUID& idRlvObj, const boost::optional<RlvBehaviourModifierValue> newValue)
{
    if (RlvSphereEffect* pEffect = LLVfxManager::instance().getEffect<RlvSphereEffect>(idRlvObj))
    {
        pEffect->m_nTweenDuration = (newValue) ? boost::get<float>(newValue.value()) : 0;
    }
    return RLV_RET_SUCCESS;
}

// static
ERlvCmdRet RlvSphereEffect::onValueMinChanged(const LLUUID& idRlvObj, const boost::optional<RlvBehaviourModifierValue> newValue)
{
    if (RlvSphereEffect* pEffect = LLVfxManager::instance().getEffect<RlvSphereEffect>(idRlvObj))
    {
        float nValueMin = (newValue) ? boost::get<float>(newValue.value()) : c_SphereDefaultAlpha;;
        if (!pEffect->m_nTweenDuration)
            pEffect->m_nValueMin = nValueMin;
        else
            pEffect->m_nValueMin.start(nValueMin, pEffect->m_nTweenDuration);
    }
    return RLV_RET_SUCCESS;
}

// static
ERlvCmdRet RlvSphereEffect::onValueMaxChanged(const LLUUID& idRlvObj, const boost::optional<RlvBehaviourModifierValue> newValue)
{
    if (RlvSphereEffect* pEffect = LLVfxManager::instance().getEffect<RlvSphereEffect>(idRlvObj))
    {
        float nValueMax = (newValue) ? boost::get<float>(newValue.value()) : c_SphereDefaultAlpha;
        if (!pEffect->m_nTweenDuration)
            pEffect->m_nValueMax = nValueMax;
        else
            pEffect->m_nValueMax.start(nValueMax, pEffect->m_nTweenDuration);
    }
    return RLV_RET_SUCCESS;
}

void RlvSphereEffect::setShaderUniforms(LLGLSLShader* pShader)
{
    // CF-PORT-NEXT(VFX): the sphere shader's uniforms (the renderer draws the sphere)
}

void RlvSphereEffect::renderPass(LLGLSLShader* pShader, const LLShaderEffectParams* pParams) const
{
    // CF-PORT-NEXT(VFX): the sphere's post-process pass (the renderer draws the sphere)
}


void RlvSphereEffect::run(const LLVisualEffectParams* pParams)
{
    // CF-PORT-NEXT(VFX): the renderer draws the sphere (gRlvSphereProgram passes)
}

// ====================================================================================
