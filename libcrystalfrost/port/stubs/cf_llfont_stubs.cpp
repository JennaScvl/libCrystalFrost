/*
 * libcrystalfrost - the GL-free parts of llrender's font classes.
 *
 * llfontfreetype.cpp, llfontregistry.cpp and llfontvertexbuffer.cpp are
 * compiled unmodified and llfontgl.cpp is ported (port/llfontgl.cpp): the
 * library lays text out with Firestorm's FreeType fonts, and the renderer
 * draws the glyphs (the UI draw list, client/cf_ui_draw.h). Defined here:
 *
 *  - LLFontBitmapCache (llfontbitmapcache.cpp): verbatim. LLFontFreetype
 *    renders each glyph into the cache's images as in Firestorm; the GL
 *    image each page has is a stand-in that uploads nothing (CF-CUT(GL):
 *    LLImageGL's constructor, upload and destruction below).
 *  - LLFontFreeTypeSvgRenderer (llfontfreetypesvg.cpp): the OT-SVG hooks for
 *    the colour emoji font, verbatim but for the SVG rasterizer (nanosvg, a
 *    prebuilt the library does not have): the glyph is sized from the
 *    document's em square, Firestorm's fallback when nanosvg reports no size,
 *    and rendered empty. The renderer draws emoji itself.
 *    CF-PORT-NEXT(SVG): nanosvg, for the documents' own sizes.
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#include "linden_common.h"

#include "llgl.h"
#include "llfontbitmapcache.h"
#include "llfontfreetypesvg.h"
#include "llimagegl.h"
#include "llrender.h"

//----------------------------------------------------------------------------
// llfontbitmapcache.cpp, verbatim but for the GL images
//----------------------------------------------------------------------------
LLFontBitmapCache::LLFontBitmapCache()

{
}

LLFontBitmapCache::~LLFontBitmapCache()
{
}

void LLFontBitmapCache::init(S32 max_char_width,
                             S32 max_char_height)
{
    reset();

    mMaxCharWidth = max_char_width;
    mMaxCharHeight = max_char_height;

    S32 image_width = mMaxCharWidth * 20;
    S32 pow_iw = 2;
    while (pow_iw < image_width)
    {
        pow_iw <<= 1;
    }
    image_width = pow_iw;
    image_width = llmin(512, image_width); // Don't make bigger than 512x512, ever.

    mBitmapWidth = image_width;
    mBitmapHeight = image_width;
}

LLImageRaw *LLFontBitmapCache::getImageRaw(EFontGlyphType bitmap_type, U32 bitmap_num) const
{
    const U32 bitmap_idx = static_cast<U32>(bitmap_type);
    if (bitmap_type >= EFontGlyphType::Count || bitmap_num >= mImageRawVec[bitmap_idx].size())
        return nullptr;

    return mImageRawVec[bitmap_idx][bitmap_num];
}

LLImageGL *LLFontBitmapCache::getImageGL(EFontGlyphType bitmap_type, U32 bitmap_num) const
{
    const U32 bitmap_idx = static_cast<U32>(bitmap_type);
    if (bitmap_type >= EFontGlyphType::Count || bitmap_num >= mImageGLVec[bitmap_idx].size())
        return nullptr;

    return mImageGLVec[bitmap_idx][bitmap_num];
}


bool LLFontBitmapCache::nextOpenPos(S32 width, S32& pos_x, S32& pos_y, EFontGlyphType bitmap_type, U32& bitmap_num)
{
    if (bitmap_type >= EFontGlyphType::Count)
    {
        return false;
    }

    const U32 bitmap_idx = static_cast<U32>(bitmap_type);
    if (mImageRawVec[bitmap_idx].empty() || (mCurrentOffsetX[bitmap_idx] + width + 1) > mBitmapWidth)
    {
        if ((mImageRawVec[bitmap_idx].empty()) || (mCurrentOffsetY[bitmap_idx] + 2*mMaxCharHeight + 2) > mBitmapHeight)
        {
            // We're out of space in the current image, or no image
            // has been allocated yet.  Make a new one.

            S32 image_width = mMaxCharWidth * 20;
            S32 pow_iw = 2;
            while (pow_iw < image_width)
            {
                pow_iw *= 2;
            }
            image_width = pow_iw;
            image_width = llmin(512, image_width); // Don't make bigger than 512x512, ever.
            S32 image_height = image_width;

            mBitmapWidth = image_width;
            mBitmapHeight = image_height;

            S32 num_components = getNumComponents(bitmap_type);
            mImageRawVec[bitmap_idx].emplace_back(new LLImageRaw(mBitmapWidth, mBitmapHeight, num_components));
            bitmap_num = static_cast<U32>(mImageRawVec[bitmap_idx].size()) - 1;

            LLImageRaw* image_raw = getImageRaw(bitmap_type, bitmap_num);
            if (EFontGlyphType::Grayscale == bitmap_type)
            {
                image_raw->clear(255, 0);
            }

            // Make corresponding GL image.
            mImageGLVec[bitmap_idx].emplace_back(new LLImageGL(image_raw, false, false));
            LLImageGL* image_gl = getImageGL(bitmap_type, bitmap_num);

            // Start at beginning of the new image.
            mCurrentOffsetX[bitmap_idx] = 1;
            mCurrentOffsetY[bitmap_idx] = 1;

            // Attach corresponding GL texture. (*TODO: is this needed?)
            gGL.getTexUnit(0)->bind(image_gl);
            image_gl->setFilteringOption(LLTexUnit::TFO_POINT); // was setMipFilterNearest(true, true);
        }
        else
        {
            // Move to next row in current image.
            mCurrentOffsetX[bitmap_idx] = 1;
            mCurrentOffsetY[bitmap_idx] += mMaxCharHeight + 1;
        }
    }

    pos_x = mCurrentOffsetX[bitmap_idx];
    pos_y = mCurrentOffsetY[bitmap_idx];
    bitmap_num = getNumBitmaps(bitmap_type) - 1;

    mCurrentOffsetX[bitmap_idx] += width + 1;
    mGeneration++;

    return true;
}

void LLFontBitmapCache::destroyGL()
{
    for (U32 idx = 0, cnt = static_cast<U32>(EFontGlyphType::Count); idx < cnt; idx++)
    {
        for (LLImageGL* image_gl : mImageGLVec[idx])
        {
            image_gl->destroyGLTexture();
        }
    }
}

void LLFontBitmapCache::reset()
{
    for (U32 idx = 0, cnt = static_cast<U32>(EFontGlyphType::Count); idx < cnt; idx++)
    {
        mImageRawVec[idx].clear();
        mImageGLVec[idx].clear();
        mCurrentOffsetX[idx] = 1;
        mCurrentOffsetY[idx] = 1;
    }

    mBitmapWidth = 0;
    mBitmapHeight = 0;
    mGeneration++;
}

//static
U32 LLFontBitmapCache::getNumComponents(EFontGlyphType bitmap_type)
{
    switch (bitmap_type)
    {
        case EFontGlyphType::Grayscale:
            return 2;
        case EFontGlyphType::Color:
            return 4;
        default:
            llassert(false);
            return 2;
    }
}

//----------------------------------------------------------------------------
// llimagegl.cpp: the font pages' GL image. CF-CUT(GL): no GL texture; the glyphs stay in the page's raw image.
//----------------------------------------------------------------------------
LLImageGL::LLImageGL(const LLImageRaw* imageraw, bool usemipmaps, bool allow_compression)
{
}

LLImageGL::~LLImageGL()
{
}

void LLImageGL::destroyGLTexture() { }
void LLImageGL::dump() { }
void LLImageGL::cleanup() { }
void LLImageGL::setFilteringOption(LLTexUnit::eTextureFilterOptions option) { }
bool LLImageGL::setSubImage(const LLImageRaw* imageraw, S32 x_pos, S32 y_pos, S32 width, S32 height, bool force_fast_update, LLGLuint use_name) { return true; }
S32 LLImageGL::getWidth(S32 discard_level) const { return 0; }
S32 LLImageGL::getHeight(S32 discard_level) const { return 0; }

//----------------------------------------------------------------------------
// llfontfreetypesvg.cpp, verbatim but for nanosvg
//----------------------------------------------------------------------------
struct LLSvgRenderData
{
    FT_UInt    GlyphIndex = 0;
    FT_Error   Error = FT_Err_Ok; // FreeType currently (@2.12.1) ignores the error value returned by the preset glyph slot callback so we return it at render time
    // (See https://github.com/freetype/freetype/blob/5faa1df8b93ebecf0f8fd5fe8fda7b9082eddced/src/base/ftobjs.c#L1170)
    // CF-PORT-NEXT(SVG): NSVGimage* pNSvgImage = nullptr;
    float      Scale = 0.f;
};

// static
FT_Error LLFontFreeTypeSvgRenderer::OnInit(FT_Pointer* state)
{
    // The SVG driver hook state is shared across all callback invocations; since our state is lightweight
    // we store it in the glyph instead.
    *state = nullptr;

    return FT_Err_Ok;
}

// static
void LLFontFreeTypeSvgRenderer::OnFree(FT_Pointer* state)
{
}

// static
void LLFontFreeTypeSvgRenderer::OnDataFinalizer(void* objectp)
{
    FT_GlyphSlot glyph_slot = static_cast<FT_GlyphSlot>(objectp);

    LLSvgRenderData* pData = static_cast<LLSvgRenderData*>(glyph_slot->generic.data);
    glyph_slot->generic.data = nullptr;
    glyph_slot->generic.finalizer = nullptr;
    delete(pData);
}

//static
FT_Error LLFontFreeTypeSvgRenderer::OnPresetGlypthSlot(FT_GlyphSlot glyph_slot, FT_Bool cache, FT_Pointer*)
{
    FT_SVG_Document document = static_cast<FT_SVG_Document>(glyph_slot->other);

    llassert(!glyph_slot->generic.data || !cache || glyph_slot->glyph_index == ((LLSvgRenderData*)glyph_slot->generic.data)->GlyphIndex);
    if (!glyph_slot->generic.data)
    {
        glyph_slot->generic.data = new LLSvgRenderData();
        glyph_slot->generic.finalizer = LLFontFreeTypeSvgRenderer::OnDataFinalizer;
    }
    LLSvgRenderData* datap = static_cast<LLSvgRenderData*>(glyph_slot->generic.data);
    if (!cache)
    {
        datap->GlyphIndex = glyph_slot->glyph_index;
        datap->Error = FT_Err_Ok;
    }

    // CF-PORT-NEXT(SVG): nsvgParse() of the document (its width and height)

    // We don't (currently) support transformations so test for an identity rotation matrix + zero translation
    if (document->transform.xx != 1 << 16 || document->transform.yx != 0 ||
        document->transform.xy != 0 || document->transform.yy != 1 << 16 ||
        document->delta.x > 0 || document->delta.y > 0)
    {
        datap->Error = FT_Err_Unimplemented_Feature;
        return FT_Err_Unimplemented_Feature;
    }

    // libcrystalfrost: nanosvg's image size is not known; Firestorm's fallback for a document without one
    float svg_width = 0.f;
    float svg_height = 0.f;
    if (svg_width == 0.f || svg_height == 0.f)
    {
        svg_width = document->units_per_EM;
        svg_height = document->units_per_EM;
    }

    float svg_x_scale = (float)document->metrics.x_ppem / floorf(svg_width);
    float svg_y_scale = (float)document->metrics.y_ppem / floorf(svg_height);
    float svg_scale = llmin(svg_x_scale, svg_y_scale);
    datap->Scale = svg_scale;

    glyph_slot->bitmap.width = (unsigned int)(floorf(svg_width) * svg_scale);
    glyph_slot->bitmap.rows = (unsigned int)(floorf(svg_height) * svg_scale);
    glyph_slot->bitmap_left = (document->metrics.x_ppem - glyph_slot->bitmap.width) / 2;
    glyph_slot->bitmap_top = (FT_Int)(glyph_slot->face->size->metrics.ascender / 64.f);
    glyph_slot->bitmap.pitch = glyph_slot->bitmap.width * 4;
    glyph_slot->bitmap.pixel_mode = FT_PIXEL_MODE_BGRA;

    /* Copied as-is from fcft (MIT license) */

    // Compute all the bearings and set them correctly. The outline is scaled already, we just need to use the bounding box.
    float horiBearingX = 0.f;
    float horiBearingY = -(float)glyph_slot->bitmap_top;

    // XXX parentheses correct?
    float vertBearingX = glyph_slot->metrics.horiBearingX / 64.0f - glyph_slot->metrics.horiAdvance / 64.0f / 2;
    float vertBearingY = (glyph_slot->metrics.vertAdvance / 64.0f - glyph_slot->metrics.height / 64.0f) / 2;

    // Do conversion in two steps to avoid 'bad function cast' warning
    glyph_slot->metrics.width = glyph_slot->bitmap.width * 64;
    glyph_slot->metrics.height = glyph_slot->bitmap.rows * 64;
    glyph_slot->metrics.horiBearingX = (FT_Pos)(horiBearingX * 64);
    glyph_slot->metrics.horiBearingY = (FT_Pos)(horiBearingY * 64);
    glyph_slot->metrics.vertBearingX = (FT_Pos)(vertBearingX * 64);
    glyph_slot->metrics.vertBearingY = (FT_Pos)(vertBearingY * 64);
    if (glyph_slot->metrics.vertAdvance == 0)
    {
        glyph_slot->metrics.vertAdvance = (FT_Pos)(glyph_slot->bitmap.rows * 1.2f * 64);
    }

    return FT_Err_Ok;
}

// static
FT_Error LLFontFreeTypeSvgRenderer::OnRender(FT_GlyphSlot glyph_slot, FT_Pointer*)
{
    LLSvgRenderData* datap = static_cast<LLSvgRenderData*>(glyph_slot->generic.data);
    llassert(FT_Err_Ok == datap->Error);
    if (FT_Err_Ok != datap->Error)
    {
        return datap->Error;
    }

    // CF-PORT-NEXT(SVG): nsvgRasterize() into the glyph bitmap; the bitmap stays clear (the renderer draws emoji)
    memset(glyph_slot->bitmap.buffer, 0, (size_t)glyph_slot->bitmap.pitch * glyph_slot->bitmap.rows);

    glyph_slot->format = FT_GLYPH_FORMAT_BITMAP;
    glyph_slot->bitmap.pixel_mode = FT_PIXEL_MODE_BGRA;
    return FT_Err_Ok;
}
