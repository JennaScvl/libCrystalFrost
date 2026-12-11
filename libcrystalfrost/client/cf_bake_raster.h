/*
 * libcrystalfrost - the CPU raster that stands in for GL while the agent's
 * avatar textures are composited (legacy bakes).
 *
 * Firestorm composites the agent's bakes with GL (LLTexLayerSet::render()
 * into the bake render target, then glReadPixels() for the morph masks and
 * the upload). libcrystalfrost has no GL, and the library's frame must never
 * wait on pixel work, so a composite takes two cheap passes of llappearance's
 * unmodified compositing on the library thread with the pixels done between
 * them on a worker:
 *
 *   record  (beginRecord .. endRecord): the llrender calls the compositor makes
 *           (immediate mode, texture binds, colour mask, blend function,
 *           gAlphaMaskProgram's minimum alpha, glReadPixels) are recorded as a
 *           draw list with the textures' pixels referenced. Readbacks answer
 *           zeros; the caller holds back their effects. endRecord() hands the
 *           list to a worker, which rasterizes it (each draw a screen-aligned
 *           rectangle shaded as interface/alphamaskF.glsl and blended into an
 *           RGBA8 target as GL would) and keeps every readback's pixels.
 *   replay  (beginReplay .. endReplay), once the job is done: the same render
 *           again; draws are ignored and each readback answers the worker's
 *           pixels, in order, so the morph masks and the upload get them.
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#pragma once

#include "stdtypes.h"
#include "llrender.h"

#include <memory>
#include <vector>

class LLGLTexture;
class LLImageRaw;
class LLTexture;

namespace cf::bake_raster
{
    struct Job;
    using JobPtr = std::shared_ptr<Job>;

    // The record pass. endRecord() starts the worker, or returns null when a texture had no pixels yet (they were
    // asked for: render again later).
    void   beginRecord(S32 width, S32 height);
    JobPtr endRecord();
    // The worker is done with the job.
    bool   jobReady(const JobPtr& job);
    // API 71: a finished job's whole target (RGBA8, width x height, GL's row order: bottom row first), the composite
    // the appearance editor shows (cf_wearable_bridge.h); null until the job is done.
    const std::vector<U8>* finalPixels(const JobPtr& job, S32& width, S32& height);
    // The replay pass. endReplay() is false when the render did not read back what was recorded (it changed
    // between the passes): its readbacks were not all the worker's.
    void   beginReplay(const JobPtr& job);
    bool   endReplay();

    bool active();      // either pass: the llrender entry points come here
    bool recording();
    bool replaying();

    // llrender state
    void setColorMask(bool write_color, bool write_alpha);
    void setSceneBlendType(LLRender::eBlendType type);
    void blendFunc(LLRender::eBlendFactor sfactor, LLRender::eBlendFactor dfactor);
    void setMinimumAlpha(F32 minimum);
    void bind(LLTexture* texture);
    void unbind();
    void color(F32 r, F32 g, F32 b, F32 a);
    void texCoord(F32 u, F32 v);
    void beginPrimitive();
    void vertex(F32 x, F32 y);
    void endPrimitive();

    // glReadPixels() of the target (GL_RGBA or GL_ALPHA, GL_UNSIGNED_BYTE; GL's default pack alignment of 4).
    void readPixels(S32 x, S32 y, S32 width, S32 height, U32 format, U32 type, void* data);

    // The pixels of a texture made from a raw image (LLGLTexture::createGLTexture(), the static images and alpha
    // params' processed masks), and whether it was given GL_ALPHA as its format (setExplicitFormat()).
    void storePixels(const LLGLTexture* texture, const LLImageRaw* raw);
    void setAlphaFormat(const LLGLTexture* texture, bool alpha);
    void forget(const LLGLTexture* texture);

    // Whether a fetched texture's pixels are kept for compositing; if not, they are asked for (kept from now on).
    bool ensurePixels(LLGLTexture* texture);
}
