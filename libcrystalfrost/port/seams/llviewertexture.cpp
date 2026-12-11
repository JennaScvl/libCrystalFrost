/**
 * libcrystalfrost seam standing in for newview/llviewertexture.cpp
 * (see seams/llviewertexture.h).
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#include "llviewerprecompiledheaders.h"
#include "llviewertexture.h"

#include "lldir.h"

#include "lldrawable.h"
#include "cf_ui_pixels.h"
#include "lltexturemanagerbridge.h"
#include "llviewertexturelist.h"
#include "llvovolume.h"
#include "pipeline.h"

#include <unordered_map>

LLPointer<LLViewerFetchedTexture> LLViewerFetchedTexture::sDefaultImagep = NULL;
LLPointer<LLViewerFetchedTexture> LLViewerFetchedTexture::sDefaultDiffuseImagep = nullptr;   // verbatim
LLPointer<LLViewerFetchedTexture> LLViewerFetchedTexture::sDefaultParticleImagep = nullptr;  // verbatim
U32 LLViewerTexture::sMinLargeImageSize = 65536; //256 * 256.     verbatim
U32 LLViewerTexture::sMaxSmallImageSize = 64 * 64;                // verbatim (MAX_CACHED_RAW_IMAGE_AREA)

namespace
{
    // Stand-in for gTextureList's UUID map: one texture object per UUID.
    std::unordered_map<LLUUID, LLPointer<LLViewerFetchedTexture>>& fetched_textures()
    {
        static std::unordered_map<LLUUID, LLPointer<LLViewerFetchedTexture>> sTextures;
        return sTextures;
    }

    cf::TextureSource* sTextureSource = nullptr;
}

void cf::setTextureSource(cf::TextureSource* source)
{
    sTextureSource = source;
}

cf::TextureSource* cf::textureSource()
{
    return sTextureSource;
}

// llviewertexturelist.cpp
LLViewerTextureList gTextureList;

// llviewertexturelist.cpp, verbatim
LLTextureKey::LLTextureKey()
: textureId(LLUUID::null),
textureType(TEX_LIST_STANDARD)
{
}

// llviewertexturelist.cpp, verbatim
LLTextureKey::LLTextureKey(LLUUID id, ETexListType tex_type)
: textureId(id), textureType(tex_type)
{
}

// llviewertexturelist.cpp: the lookups (the UUID map above stands in for mUUIDMap)
LLViewerFetchedTexture* LLViewerTextureList::findImage(const LLUUID &image_id, ETexListType tex_type)
{
    return LLViewerTextureManager::findFetchedTexture(image_id);
}

LLViewerFetchedTexture* LLViewerTextureList::findImage(const LLTextureKey &search_key)
{
    return findImage(search_key.textureId, search_key.textureType);
}

//----------------------------------------------------------------------------------------------
// LLLoadedCallbackEntry (llviewertexture.cpp, verbatim)
//----------------------------------------------------------------------------------------------

LLLoadedCallbackEntry::LLLoadedCallbackEntry(loaded_callback_func cb,
                      S32 discard_level,
                      bool need_imageraw, // Needs image raw for the callback
                      void* userdata,
                      LLLoadedCallbackEntry::source_callback_list_t* src_callback_list,
                      LLViewerFetchedTexture* target,
                      bool pause)
    : mCallback(cb),
      mLastUsedDiscard(MAX_DISCARD_LEVEL+1),
      mDesiredDiscard(discard_level),
      mNeedsImageRaw(need_imageraw),
      mUserData(userdata),
      mSourceCallbackList(src_callback_list),
      mPaused(pause)
{
    if(mSourceCallbackList)
    {
        mSourceCallbackList->insert(LLTextureKey(target->getID(), (ETexListType)target->getTextureListType()));
    }
}

LLLoadedCallbackEntry::~LLLoadedCallbackEntry()
{
}

void LLLoadedCallbackEntry::removeTexture(LLViewerFetchedTexture* tex)
{
    if (mSourceCallbackList && tex)
    {
        mSourceCallbackList->erase(LLTextureKey(tex->getID(), (ETexListType)tex->getTextureListType()));
    }
}

//static
void LLLoadedCallbackEntry::cleanUpCallbackList(LLLoadedCallbackEntry::source_callback_list_t* callback_list)
{
    //clear texture callbacks.
    if(callback_list && !callback_list->empty())
    {
        for(LLLoadedCallbackEntry::source_callback_list_t::iterator iter = callback_list->begin();
                iter != callback_list->end(); ++iter)
        {
            LLViewerFetchedTexture* tex = gTextureList.findImage(*iter);
            if(tex)
            {
                tex->deleteCallbackEntry(callback_list);
            }
        }
        callback_list->clear();
    }
}

//----------------------------------------------------------------------------------------------
// LLViewerTexture
//----------------------------------------------------------------------------------------------

LLViewerTexture::LLViewerTexture(const LLUUID& id)
:   LLGLTexture(true),
    mID(id),
    mMaxVirtualSize(0.f)
{
    // LLViewerTexture::init()
    for (U32 i = 0; i < LLRender::NUM_VOLUME_TEXTURE_CHANNELS; ++i)
    {
        mNumVolumes[i] = 0;
    }
}

// Firestorm: LLViewerTexture::LLViewerTexture(bool usemipmaps) (a local texture; mID = LLUUID::generateNewID())
LLViewerTexture::LLViewerTexture(bool usemipmaps)
:   LLGLTexture(usemipmaps),
    mID(LLUUID::generateNewID()),
    mMaxVirtualSize(0.f)
{
    for (U32 i = 0; i < LLRender::NUM_VOLUME_TEXTURE_CHANNELS; ++i)
    {
        mNumVolumes[i] = 0;
    }
}

// Firestorm: LLViewerTexture::LLViewerTexture(const LLImageRaw* raw, bool usemipmaps) (LLGLTexture(raw, usemipmaps)
// makes the GL texture from the raw image; mID.generate())
LLViewerTexture::LLViewerTexture(const LLImageRaw* raw, bool usemipmaps)
:   LLGLTexture(raw, usemipmaps),
    mID(LLUUID::generateNewID()),
    mMaxVirtualSize(0.f)
{
    for (U32 i = 0; i < LLRender::NUM_VOLUME_TEXTURE_CHANNELS; ++i)
    {
        mNumVolumes[i] = 0;
    }
    // libcrystalfrost: the GL texture's pixels (the UI draws them through the draw list)
    cf::uipixels::set(this, raw);
}

LLViewerTexture::~LLViewerTexture()
{
    cf::uipixels::forget(this);     // libcrystalfrost: the UI pixel store (cf_ui_pixels.h)
}

// verbatim
S8 LLViewerTexture::getType() const
{
    return LLViewerTexture::LOCAL_TEXTURE;
}

void LLViewerTexture::setBoostLevel(S32 level)
{
    // libcrystalfrost: cf_textures reads the boost level as part of the fetch priority (see the header).
    // CF-PORT-NEXT(textures): Firestorm also forces the full resolution for BOOST_SELECTED/HIGH levels.
    LLGLTexture::setBoostLevel(level);
}

void LLViewerTexture::addTextureStats(F32 virtual_size, bool needs_gltexture) const
{
    // libcrystalfrost: cf_textures orders its queue by this (Firestorm also derives the discard level from it).
    if (virtual_size > mMaxVirtualSize)
    {
        mMaxVirtualSize = virtual_size;
    }
}

// llviewertexture.cpp: mMaxVirtualSize = 0.0f; mMaxVirtualSizeResetCounter = 0;
void LLViewerTexture::resetTextureStats()
{
    mMaxVirtualSize = 0.0f;
}

//virtual
void LLViewerTexture::setKnownDrawSize(S32 width, S32 height)
{
    //nothing here.
}

// verbatim
//virtual
void LLViewerTexture::addVolume(U32 ch, LLVOVolume* volumep)
{
    LL_PROFILE_ZONE_SCOPED_CATEGORY_TEXTURE;
    if (mNumVolumes[ch] >= mVolumeList[ch].size())
    {
        mVolumeList[ch].resize(2 * mNumVolumes[ch] + 1);
    }
    mVolumeList[ch][mNumVolumes[ch]] = volumep;
    volumep->setIndexInTex(ch, mNumVolumes[ch]);
    mNumVolumes[ch]++;
    mLastVolumeListUpdateTimer.reset();
}

// verbatim
//virtual
void LLViewerTexture::removeVolume(U32 ch, LLVOVolume* volumep)
{
    LL_PROFILE_ZONE_SCOPED_CATEGORY_TEXTURE;
    if (mNumVolumes[ch] > 1)
    {
        S32 index = volumep->getIndexInTex(ch);
        llassert(index < (S32)mVolumeList[ch].size());
        llassert(index < (S32)mNumVolumes[ch]);
        mVolumeList[ch][index] = mVolumeList[ch][--mNumVolumes[ch]];
        mVolumeList[ch][index]->setIndexInTex(ch, index);
    }
    else
    {
        mVolumeList[ch].clear();
        mNumVolumes[ch] = 0;
    }
    mLastVolumeListUpdateTimer.reset();
}

// verbatim
S32 LLViewerTexture::getNumVolumes(U32 ch) const
{
    return mNumVolumes[ch];
}

//----------------------------------------------------------------------------------------------
// LLViewerFetchedTexture
//----------------------------------------------------------------------------------------------

LLViewerFetchedTexture::LLViewerFetchedTexture(const LLUUID& id, FTType f_type)
:   LLViewerTexture(id),
    mFTType(f_type),
    mIsMissingAsset(false)
{
}

void LLViewerFetchedTexture::setIsMissingAsset(bool missing)
{
    mIsMissingAsset = missing;
    if (missing)
    {
        // doLoadedCallbacks(): missing assets fail every callback
        doLoadedCallbacks();
    }
}

// Call with 0,0 to turn this feature off.
//virtual
void LLViewerFetchedTexture::setKnownDrawSize(S32 width, S32 height)
{
    LL_PROFILE_ZONE_SCOPED_CATEGORY_TEXTURE;
    if(mKnownDrawWidth < width || mKnownDrawHeight < height)
    {
        mKnownDrawWidth = llmax(mKnownDrawWidth, width);
        mKnownDrawHeight = llmax(mKnownDrawHeight, height);

        // CF-CUT(GL): mKnownDrawSizeChanged = true; mFullyLoaded = false; (GL texture resize)
    }
    addTextureStats((F32)(mKnownDrawWidth * mKnownDrawHeight));
}

void LLViewerFetchedTexture::setForSculpt()
{
    forceToSaveRawImage(0, F32_MAX);

    setBoostLevel(llmax((S32)getBoostLevel(),
        (S32)LLGLTexture::BOOST_SCULPTED));

    mForSculpt = true;
    // CF-CUT(GL): free the GL texture of a sculpt-only texture that was not bound recently

    // libcrystalfrost: Firestorm's fetcher already works on every texture it was asked for; here the sculpt
    // map's pixels are requested now (LLVOVolume::sculpt() reads them from the saved raw image).
    if (sTextureSource && mSavedRawImage.isNull() && !mIsMissingAsset)
    {
        sTextureSource->requestImage(this);
    }
}

// llviewertexture.cpp destroyRawImage(), minus the GL-side bookkeeping: the raw image goes unless it is the
// saved raw image a sculpt keeps.
void LLViewerFetchedTexture::destroyRawImage()
{
    mAuxRawImage = NULL;
    mRawImage = NULL;
    mRawDiscardLevel = -1;
}

void LLViewerFetchedTexture::forceToSaveRawImage(S32 desired_discard, F32 kept_time)
{
    // CF-CUT(MISC): mKeptSavedRawImageTime / mLastReferencedSavedRawImageTime (saved raw image expiry)

    if(mSavedRawDiscardLevel > -1 && mSavedRawDiscardLevel <= desired_discard)
    {
        return; //raw imge is ready.
    }

    if(!mForceToSaveRawImage || mDesiredSavedRawDiscardLevel < 0 || mDesiredSavedRawDiscardLevel > desired_discard)
    {
        mForceToSaveRawImage = true;
        mDesiredSavedRawDiscardLevel = desired_discard;
    }
}

LLImageRaw* LLViewerFetchedTexture::getSavedRawImage()
{
    // CF-CUT(MISC): mLastReferencedSavedRawImageTime = sCurrentTime;

    return mSavedRawImage;
}

void LLViewerFetchedTexture::setRawImage(LLImageRaw* raw_image, S32 discard_level, S32 max_discard_level, LLImageRaw* aux_image)
{
    mRawImage = raw_image;
    mRawDiscardLevel = raw_image ? discard_level : -1;
    mMaxDiscardLevel = max_discard_level;
    if (raw_image)
    {
        // What Unity now has (Firestorm: the GL texture's discard level and full size).
        mDiscardLevel = discard_level;
        mFullWidth = raw_image->getWidth() << discard_level;
        mFullHeight = raw_image->getHeight() << discard_level;
        mComponents = raw_image->getComponents();
        setTexelsPerImage();
        // libcrystalfrost: Firestorm uploads it to GL (createTexture()). A map tile is drawn by the UI from the UI
        // pixel store (cf_ui_pixels.h); the renderer never gets it as a world texture.
        if (mFTType == FTT_MAP_TILE)
        {
            cf::uipixels::set(this, raw_image);
        }
    }
    if (aux_image)
    {
        mAuxRawImage = aux_image;
    }
    if (raw_image && mForceToSaveRawImage &&
        (mSavedRawDiscardLevel < 0 || discard_level <= mSavedRawDiscardLevel))
    {
        // LLViewerFetchedTexture::saveRawImage()
        mSavedRawImage = raw_image;
        mSavedRawDiscardLevel = discard_level;
    }

    // LLViewerFetchedTexture::postCreateTexture():
    // rebuild any volumes that are using this texture for sculpts in case their LoD has changed
    for (U32 i = 0; i < mNumVolumes[LLRender::SCULPT_TEX]; ++i)
    {
        LLVOVolume* volume = mVolumeList[LLRender::SCULPT_TEX][i];
        if (volume)
        {
            volume->mSculptChanged = true;
            gPipeline.markRebuild(volume->mDrawable);
        }
    }

    // Firestorm runs these from LLViewerTextureList::updateImages (gTextureList.mCallbackList).
    doLoadedCallbacks();
}

// llviewertexture.cpp, minus gTextureList.mCallbackList (callbacks run from setRawImage()/setIsMissingAsset()),
// the refetch for aux data (cf_textures decodes the aux channel with the image) and the callback activity timer.
void LLViewerFetchedTexture::setLoadedCallback( loaded_callback_func loaded_callback,
                                       S32 discard_level, bool keep_imageraw, bool needs_aux, void* userdata,
                                       LLLoadedCallbackEntry::source_callback_list_t* src_callback_list, bool pause)
{
    //
    // Don't do ANYTHING here, just add it to the global callback list
    //
    if (mLoadedCallbackList.empty())
    {
        // libcrystalfrost: gTextureList.mCallbackList.insert(this) is not needed: setRawImage() and
        // setIsMissingAsset() run doLoadedCallbacks() when cf_textures delivers.
        mLoadedCallbackDesiredDiscardLevel = (S8)discard_level;
    }
    else
    {
        mLoadedCallbackDesiredDiscardLevel = llmin(mLoadedCallbackDesiredDiscardLevel, (S8)discard_level);
    }

    if(mPauseLoadedCallBacks)
    {
        if(!pause)
        {
            unpauseLoadedCallbacks(src_callback_list);
        }
    }
    else if(pause)
    {
        pauseLoadedCallbacks(src_callback_list);
    }

    LLLoadedCallbackEntry* entryp = new LLLoadedCallbackEntry(loaded_callback, discard_level, keep_imageraw, userdata, src_callback_list, this, pause);
    mLoadedCallbackList.push_back(entryp);

    mNeedsAux |= needs_aux;
    // CF-CUT(MISC): mSaveRawImage, forceToRefetchTexture() for missing aux data, mLastCallBackActiveTime

    if (getDiscardLevel() >= 0 || isMissingAsset())
    {
        // Already loaded (or failed): Firestorm's next doLoadedCallbacks() pass would run it.
        doLoadedCallbacks();
    }

    // libcrystalfrost: have cf_textures deliver the image if nothing has been delivered yet, or a callback needs
    // the raw image and it was dropped (destroyRawImage()).
    if (sTextureSource && !isMissingAsset() && !mLoadedCallbackList.empty()
        && (getDiscardLevel() < 0 || (keep_imageraw && mRawImage.isNull() && mSavedRawImage.isNull())))
    {
        sTextureSource->requestImage(this);
    }
}

// llviewertexture.cpp, minus gTextureList.mCallbackList and the saved raw image cleanup
void LLViewerFetchedTexture::clearCallbackEntryList()
{
    if(mLoadedCallbackList.empty())
    {
        return;
    }

    for(callback_list_t::iterator iter = mLoadedCallbackList.begin();
            iter != mLoadedCallbackList.end(); )
    {
        LLLoadedCallbackEntry *entryp = *iter;

        // We never finished loading the image.  Indicate failure.
        // Note: this allows mLoadedCallbackUserData to be cleaned up.
        entryp->mCallback(false, this, NULL, NULL, 0, true, entryp->mUserData);
        iter = mLoadedCallbackList.erase(iter);
        delete entryp;
    }

    mLoadedCallbackDesiredDiscardLevel = S8_MAX;
}

// llviewertexture.cpp, minus gTextureList.mCallbackList and the saved raw image bookkeeping
void LLViewerFetchedTexture::deleteCallbackEntry(const LLLoadedCallbackEntry::source_callback_list_t* callback_list)
{
    if(mLoadedCallbackList.empty() || !callback_list)
    {
        return;
    }

    S32 desired_discard = S8_MAX;
    for(callback_list_t::iterator iter = mLoadedCallbackList.begin();
            iter != mLoadedCallbackList.end(); )
    {
        LLLoadedCallbackEntry *entryp = *iter;
        if(entryp->mSourceCallbackList == callback_list)
        {
            // We never finished loading the image.  Indicate failure.
            // Note: this allows mLoadedCallbackUserData to be cleaned up.
            entryp->mCallback(false, this, NULL, NULL, 0, true, entryp->mUserData);
            iter = mLoadedCallbackList.erase(iter);
            delete entryp;
        }
        else
        {
            ++iter;

            desired_discard = llmin(desired_discard, entryp->mDesiredDiscard);
        }
    }

    mLoadedCallbackDesiredDiscardLevel = desired_discard;
}

// llviewertexture.cpp, minus mLastCallBackActiveTime / mForceCallbackFetch / mSaveRawImage
void LLViewerFetchedTexture::unpauseLoadedCallbacks(const LLLoadedCallbackEntry::source_callback_list_t* callback_list)
{
    if(!callback_list)
{
        mPauseLoadedCallBacks = false;
        return;
    }

    for(callback_list_t::iterator iter = mLoadedCallbackList.begin();
            iter != mLoadedCallbackList.end(); )
    {
        LLLoadedCallbackEntry *entryp = *iter++;
        if(entryp->mSourceCallbackList == callback_list)
        {
            entryp->mPaused = false;
        }
    }
    mPauseLoadedCallBacks = false ;
}

// llviewertexture.cpp, minus mSaveRawImage
void LLViewerFetchedTexture::pauseLoadedCallbacks(const LLLoadedCallbackEntry::source_callback_list_t* callback_list)
{
    if(!callback_list)
{
        return;
    }

    bool paused = true;

    for(callback_list_t::iterator iter = mLoadedCallbackList.begin();
            iter != mLoadedCallbackList.end(); )
    {
        LLLoadedCallbackEntry *entryp = *iter++;
        if(entryp->mSourceCallbackList == callback_list)
        {
            entryp->mPaused = true;
        }
        else if(!entryp->mPaused)
        {
            paused = false;
        }
    }

    if(paused)
    {
        mPauseLoadedCallBacks = true;//when set, loaded callback is paused.
        resetTextureStats();
    }
}

// Firestorm's doLoadedCallbacks() against the delivered levels: the "GL" level is what cf_textures handed over
// (mDiscardLevel) and the raw image is the delivered one; there are no GL readbacks and no inactivity expiry.
bool LLViewerFetchedTexture::doLoadedCallbacks()
{
    LL_PROFILE_ZONE_SCOPED_CATEGORY_TEXTURE;

    if(mPauseLoadedCallBacks)
    {
        return false; //paused
    }

    bool res = false;

    if (isMissingAsset())
    {
        for(callback_list_t::iterator iter = mLoadedCallbackList.begin();
            iter != mLoadedCallbackList.end(); )
        {
            LLLoadedCallbackEntry *entryp = *iter++;
            entryp->mCallback(false, this, NULL, NULL, 0, true, entryp->mUserData);
            delete entryp;
        }
        mLoadedCallbackList.clear();
        return false;
    }

    S32 gl_discard = getDiscardLevel();

    if (gl_discard == -1)
    {
        gl_discard = MAX_DISCARD_LEVEL + 1;
    }

    S32 current_raw_discard = MAX_DISCARD_LEVEL + 1;
    LLImageRaw *current_raw_image = nullptr;
    if (mRawImage.notNull())
    {
        current_raw_discard = mRawDiscardLevel;
        current_raw_image = mRawImage;
    }
    else if (mSavedRawImage.notNull())
    {
        current_raw_discard = mSavedRawDiscardLevel;
        current_raw_image = mSavedRawImage;
    }

    if (current_raw_image != nullptr && (current_raw_discard <= getMaxDiscardLevel()))
    {
        for(callback_list_t::iterator iter = mLoadedCallbackList.begin();
            iter != mLoadedCallbackList.end(); )
        {
            callback_list_t::iterator curiter = iter++;
            LLLoadedCallbackEntry *entryp = *curiter;
            if (entryp->mNeedsImageRaw && (entryp->mLastUsedDiscard > current_raw_discard))
            {
                if(mNeedsAux && mAuxRawImage.isNull())
                {
                    LL_WARNS() << "Raw Image with no Aux Data for callback" << LL_ENDL;
                }
                bool final = current_raw_discard <= entryp->mDesiredDiscard;
                entryp->mLastUsedDiscard = current_raw_discard;
                entryp->mCallback(true, this, current_raw_image, mAuxRawImage, current_raw_discard, final, entryp->mUserData);
                if (final)
                {
                    iter = mLoadedCallbackList.erase(curiter);
                    delete entryp;
                }
                res = true;
            }
        }
    }

    if (gl_discard <= getMaxDiscardLevel())
    {
        for(callback_list_t::iterator iter = mLoadedCallbackList.begin();
            iter != mLoadedCallbackList.end(); )
        {
            callback_list_t::iterator curiter = iter++;
            LLLoadedCallbackEntry *entryp = *curiter;
            if (!entryp->mNeedsImageRaw && (entryp->mLastUsedDiscard > gl_discard))
            {
                bool final = gl_discard <= entryp->mDesiredDiscard;
                entryp->mLastUsedDiscard = gl_discard;
                entryp->mCallback(true, this, NULL, NULL, gl_discard, final, entryp->mUserData);
                if (final)
                {
                    iter = mLoadedCallbackList.erase(curiter);
                    delete entryp;
                }
                res = true;
            }
        }
    }

    return res;
}

//----------------------------------------------------------------------------------------------
// LLViewerTextureManager
//----------------------------------------------------------------------------------------------

// static
LLViewerFetchedTexture* LLViewerTextureManager::getFetchedTexture(const LLUUID &image_id,
                                                                  FTType f_type,
                                                                  bool usemipmap,
                                                                  LLViewerTexture::EBoostLevel boost_priority,
                                                                  S8 texture_type,
                                                                  LLGLint internal_format,
                                                                  LLGLenum primary_format,
                                                                  LLHost request_from_host)
{
    // libcrystalfrost: LLViewerTextureList::getImage() starts the fetch here. cf_textures fetches when the texture is
    // needed instead: face textures when the render bridge hands a face to Unity (client/cf_render_emit.cpp),
    // sculpt maps and textures with loaded callbacks through cf::TextureSource.
    auto& textures = fetched_textures();
    auto it = textures.find(image_id);
    if (it != textures.end())
    {
        if (boost_priority != LLGLTexture::BOOST_NONE && it->second->getBoostLevel() < boost_priority)
        {
            it->second->setBoostLevel(boost_priority);   // as LLViewerTextureList::getImage does
        }
        if (request_from_host.isOk() && !it->second->getTargetHost().isOk())
        {
            it->second->setTargetHost(request_from_host);
        }
        return it->second;
    }
    LLPointer<LLViewerFetchedTexture> tex = new LLViewerFetchedTexture(image_id, f_type);
    if (boost_priority != LLGLTexture::BOOST_NONE)
    {
        tex->setBoostLevel(boost_priority);
    }
    tex->setTargetHost(request_from_host);
    textures[image_id] = tex;
    return tex;
}

// static
// llviewertexture.cpp / llviewertexturelist.cpp getImageFromHost()
LLViewerFetchedTexture* LLViewerTextureManager::getFetchedTextureFromHost(const LLUUID& image_id, FTType f_type, LLHost host)
{
    return getFetchedTexture(image_id, f_type, true, LLGLTexture::BOOST_NONE, LLViewerTexture::LOD_TEXTURE, 0, 0, host);
}

LLViewerFetchedTexture* LLViewerTextureManager::getFetchedTextureFromUrl(const std::string& url,
                                                                         FTType f_type,
                                                                         bool usemipmap,
                                                                         LLViewerTexture::EBoostLevel boost_priority,
                                                                         S8 texture_type,
                                                                         LLGLint internal_format,
                                                                         LLGLenum primary_format,
                                                                         const LLUUID& force_id)
{
    // LLViewerTextureList::getImageFromUrl(): generate UUID based on hash of filename
    LLUUID new_id;
    if (force_id.notNull())
    {
        new_id = force_id;
    }
    else
    {
        new_id.generate(url);
    }

    // libcrystalfrost: cf_textures fetches from getUrl() (LLViewerTextureList::getImageFromUrl), see cf::TextureSource.
    LLViewerFetchedTexture* tex = getFetchedTexture(new_id, f_type, usemipmap, boost_priority, texture_type,
                                                    internal_format, primary_format);
    if (tex && !url.empty())
    {
        tex->setUrl(url);
    }
    // libcrystalfrost: Firestorm's LLViewerTextureList::updateImages() fetches every listed texture by its priority;
    // here a map tile (drawn by the mini map, LLWorldMipmap) is requested as soon as it is made.
    // CF-PORT-NEXT(textures): the fetch by virtual size / boost level for every texture.
    if (tex && f_type == FTT_MAP_TILE && sTextureSource && tex->getDiscardLevel() < 0 && !tex->isMissingAsset())
    {
        sTextureSource->requestImage(tex);
    }
    return tex;
}

// llviewertexture.cpp, verbatim
LLPointer<LLViewerTexture> LLViewerTextureManager::getLocalTexture(const LLImageRaw* raw, bool usemipmaps)
{
    LLPointer<LLViewerTexture> tex = new LLViewerTexture(raw, usemipmaps);
    tex->setCategory(LLGLTexture::LOCAL);
    return tex;
}

// static
LLViewerFetchedTexture* LLViewerTextureManager::getFetchedTextureFromFile(const std::string& filename,
                                                                          FTType f_type,
                                                                          bool usemipmap,
                                                                          LLViewerTexture::EBoostLevel boost_priority,
                                                                          S8 texture_type,
                                                                          LLGLint internal_format,
                                                                          LLGLenum primary_format,
                                                                          const LLUUID& force_id)
{
    // LLViewerTextureList::getImageFromFile() and getImageFromUrl(): the skinned file, its "file://" URL, and the
    // id generated from it.
    std::string full_path = gDirUtilp->findSkinnedFilename("textures", filename);
    if (full_path.empty())
    {
        LL_WARNS() << "Failed to find local image file: " << filename << LL_ENDL;
        LLViewerTexture::EBoostLevel priority = LLGLTexture::BOOST_UI;
        return getFetchedTexture(IMG_DEFAULT, FTT_DEFAULT, true, priority);
    }

    std::string url = "file://" + full_path;

    // generate UUID based on hash of filename
    LLUUID new_id;
    if (force_id.notNull())
    {
        new_id = force_id;
    }
    else
    {
        new_id.generate(url);
    }
    LLViewerFetchedTexture* tex = getFetchedTextureFromUrl(url, f_type, usemipmap, boost_priority, texture_type,
                                                           internal_format, primary_format, new_id);
    // libcrystalfrost: Firestorm's texture fetch reads and decodes the local file (LLTextureFetchWorker, "file://"),
    // which gives the texture its sizes and runs its loaded callbacks: for a UI image,
    // LLUIImageList::onUIImageLoaded() sets the clip and nine-slice scale regions. The renderer draws the file
    // itself, so the decoded image is not kept (destroyRawImage(), as after Firestorm's GL upload).
    if (tex && tex->getDiscardLevel() < 0)
    {
        LLPointer<LLImageFormatted> image = LLImageFormatted::createFromExtension(full_path);
        LLPointer<LLImageRaw> raw = new LLImageRaw;
        if (image.notNull() && image->load(full_path) && image->decode(raw, 0.f))
        {
            tex->setLocalFileImage(raw);
            tex->destroyRawImage();
        }
    }
    return tex;
}

// static
LLViewerFetchedTexture* LLViewerTextureManager::findFetchedTexture(const LLUUID& id)
{
    auto& textures = fetched_textures();
    auto it = textures.find(id);
    return it == textures.end() ? nullptr : it->second.get();
}

// verbatim
LLViewerFetchedTexture* LLViewerTextureManager::staticCastToFetchedTexture(LLTexture* tex, bool report_error)
{
    if(!tex)
    {
        return NULL;
    }

    S8 type = tex->getType();
    if(type == LLViewerTexture::FETCHED_TEXTURE || type == LLViewerTexture::LOD_TEXTURE)
    {
        return static_cast<LLViewerFetchedTexture*>(tex);
    }

    if(report_error)
    {
        LL_ERRS() << "not a fetched texture type: " << type << LL_ENDL;
    }

    return NULL;
}

// llviewertexture.cpp: the bridge llappearance reaches textures through.
class LLViewerTextureManagerBridge : public LLTextureManagerBridge
{
    /*virtual*/ LLPointer<LLGLTexture> getLocalTexture(bool usemipmaps = true, bool generate_gl_tex = true)
    {
        // LLViewerTextureManager::getLocalTexture(usemipmaps, generate_gl_tex)
        // CF-CUT(GL): generate_gl_tex (tex->generateGLTexture())
        return new LLViewerTexture(usemipmaps);
    }

    /*virtual*/ LLPointer<LLGLTexture> getLocalTexture(const U32 width, const U32 height, const U8 components, bool usemipmaps, bool generate_gl_tex = true)
    {
        // LLViewerTextureManager::getLocalTexture(width, height, components, usemipmaps, generate_gl_tex)
        // Only reached by local texture compositing (LLTexLayerParamAlpha's cached alpha textures).
        // CF-CUT(GL): the sized GL texture
        return new LLViewerTexture(usemipmaps);
    }

    /*virtual*/ LLGLTexture* getFetchedTexture(const LLUUID &image_id)
    {
        return LLViewerTextureManager::getFetchedTexture(image_id);
    }
};

// Firestorm's init() also creates the null/default/smoke images (GL); only the bridge is needed here.
void LLViewerTextureManager::init()
{
    // CF-CUT(GL): sNullImagep, sBlackImagep, sCheckerBoardImagep, sDefaultImagep and the other built-in GL images
    if (!gTextureManagerBridgep)
    {
        gTextureManagerBridgep = new LLViewerTextureManagerBridge;
    }
}

// static
void LLViewerTextureManager::cleanup()
{
    fetched_textures().clear();
    LLViewerFetchedTexture::sDefaultImagep = NULL;
    LLViewerFetchedTexture::sDefaultParticleImagep = NULL;
    // Firestorm's cleanup(): delete gTextureManagerBridgep;
    delete gTextureManagerBridgep;
    gTextureManagerBridgep = NULL;
}

// ---- LLViewerMediaTexture (reduced; see llviewertexture.h) ----

LLViewerMediaTexture::media_map_t LLViewerMediaTexture::sMediaMap;

LLViewerMediaTexture* LLViewerMediaTexture::findMediaTexture(const LLUUID& media_id)
{
    media_map_t::iterator iter = sMediaMap.find(media_id);
    return iter == sMediaMap.end() ? nullptr : iter->second.get();
}

LLViewerMediaTexture* LLViewerMediaTexture::getMediaTexture(const LLUUID& media_id)
{
    LLPointer<LLViewerMediaTexture>& slot = sMediaMap[media_id];
    if (slot.isNull())
    {
        slot = new LLViewerMediaTexture(media_id);
    }
    return slot.get();
}

void LLViewerMediaTexture::removeMediaTexture(const LLUUID& media_id)
{
    sMediaMap.erase(media_id);
}

void LLViewerMediaTexture::cleanUpClass()
{
    sMediaMap.clear();
}
