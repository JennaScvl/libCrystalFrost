/**
 * libcrystalfrost seam standing in for newview/lldynamictexture.h.
 *
 * CF-CUT(GL): Firestorm's LLViewerDynamicTexture renders into a GL texture (the upload floaters' avatar, sculpt and
 * animation previews). The library has no GL: the interface is kept, verbatim, so the previews' classes compile and
 * keep their state, but nothing renders (render() is never asked for, needsRender() is false).
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#ifndef LL_LLDYNAMICTEXTURE_H
#define LL_LLDYNAMICTEXTURE_H

#include "llcamera.h"
#include "llcoord.h"
#include "llviewertexture.h"

class LLRenderTarget;

class LLViewerDynamicTexture : public LLViewerTexture
{
public:

    // lldynamictexture.h, verbatim
    enum
    {
        LL_VIEWER_DYNAMIC_TEXTURE = LLViewerTexture::DYNAMIC_TEXTURE,
        LL_TEX_LAYER_SET_BUFFER = LLViewerTexture::INVALID_TEXTURE_TYPE + 1,
        LL_VISUAL_PARAM_HINT,
        LL_VISUAL_PARAM_RESET,
        LL_PREVIEW_ANIMATION,
        LL_IMAGE_PREVIEW_SCULPTED,
        LL_IMAGE_PREVIEW_AVATAR,
        INVALID_DYNAMIC_TEXTURE
    };

    enum EOrder { ORDER_FIRST = 0, ORDER_MIDDLE = 1, ORDER_LAST = 2, ORDER_RESET = 3, ORDER_COUNT = 4 };

    LLViewerDynamicTexture(S32 width, S32 height, S32 components, EOrder order, bool clamp)
        : LLViewerTexture(false), mClamp(clamp), mBoundTarget(nullptr), mWidth(width), mHeight(height),
          mComponentCount(components)
    {
    }

    /*virtual*/ S8 getType() const override { return LL_VIEWER_DYNAMIC_TEXTURE; }

    S32         getOriginX() const  { return mOrigin.mX; }
    S32         getOriginY() const  { return mOrigin.mY; }

    S32         getSize()       { return mWidth * mHeight * mComponentCount; }

    // CF-CUT(GL): nothing renders
    virtual bool needsRender() { return false; }
    virtual void preRender(bool clear_depth = true) {}
    virtual bool render() { return false; }
    virtual void postRender(bool success) {}

    virtual void restoreGLTexture() {}
    virtual void destroyGLTexture() {}

    void setBoundTarget(LLRenderTarget* target) { mBoundTarget = target; }

protected:
    /*virtual*/ ~LLViewerDynamicTexture() {}

    bool mClamp;
    LLCoordGL mOrigin;
    LLCamera mCamera;

    LLRenderTarget* mBoundTarget;

    // libcrystalfrost: the size the texture would have (LLGLTexture's mFullWidth etc. stay unset without GL)
    S32 mWidth;
    S32 mHeight;
    S32 mComponentCount;
};

#endif
