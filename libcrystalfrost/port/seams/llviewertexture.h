/**
 * libcrystalfrost seam standing in for newview/llviewertexture.h.
 *
 * Firestorm's LLViewerTexture/LLViewerFetchedTexture are GL textures with a
 * fetch pipeline. In libcrystalfrost textures are fetched and decoded by
 * client/cf_textures.cpp and uploaded by Unity, so these are lightweight
 * stand-ins that only hold what the ported object code reads and writes:
 * the texture UUID, its boost level (with store/restore) and the virtual
 * size it was requested at. LLViewerTextureManager::getFetchedTexture keeps
 * one stand-in per UUID, like gTextureList does.
 *
 * LLGLTexture: as in Firestorm, LLViewerTexture derives from llrender's
 * LLGLTexture. llappearance (compiled unmodified as cf_llappearance) hands
 * avatar textures around as LLGLTexture: LLAvatarJointMesh::setTexture()
 * (LLVOAvatar::updateMeshTextures/useBakedTexture pass the baked textures),
 * LLLocalTextureObject, LLWearable and LLTexLayer through gTextureManagerBridgep.
 * Deriving keeps that code and the ported avatar code verbatim. LLGLTexture's
 * methods are defined in port/stubs/cf_llrender_stubs.cpp: the boost level and
 * the full size (mFullWidth/mFullHeight) are real state; everything that
 * touches a GL texture (LLImageGL) is a no-op that reports "no GL texture yet".
 * hasGLTexture() reports whether the full size is known, i.e. whether the
 * decoded image has been handed over (setRawImage() sets the size), which is
 * what LLAvatarJointMesh::hasGLTexture() / LLVOAvatar::isFullyTextured() ask.
 * The texture state accessors the viewer code calls through
 * LLViewerFetchedTexture* (getDiscardLevel(), getMaxDiscardLevel()) are
 * shadowed here with the levels cf_textures reports.
 * LLViewerTextureManager::init() installs gTextureManagerBridgep (Firestorm's
 * LLViewerTextureManagerBridge); the session calls it at startup.
 *
 * Fetch priority: cf_textures orders its download queue by the stand-ins'
 * boost level and getMaxVirtualSize() (addTextureStats()), read through the
 * priority function client/cf_port_services.cpp installs. CF-PORT-NEXT(textures):
 * Firestorm resets the virtual sizes every frame (LLViewerTextureList::updateImages)
 * and picks discard levels from them; here sizes only grow and every texture is
 * fetched whole (up to the configured max size).
 *
 * Sculpted prims (LLVOVolume::sculpt()) read the decoded sculpt map from the
 * texture: the stand-ins keep Firestorm's volume lists (addVolume/removeVolume,
 * verbatim) and the raw/saved raw image accessors. cf::TextureSource (below)
 * fetches the image when a texture becomes a sculpt map or gets loaded
 * callbacks, and hands it over with setRawImage(), which also does what
 * LLViewerFetchedTexture::postCreateTexture() does for sculpts and runs the
 * loaded callbacks (doLoadedCallbacks()); a failed fetch reports
 * setIsMissingAsset(true).
 *
 * Loaded callbacks (LLVOAvatar's baked textures): setLoadedCallback(),
 * pauseLoadedCallbacks(), unpauseLoadedCallbacks(), deleteCallbackEntry() and
 * LLLoadedCallbackEntry are Firestorm's; doLoadedCallbacks() runs them against
 * the levels cf_textures delivered instead of GL readbacks.
 *
 * Enum values (FTType, LOD_TEXTURE etc.) are copied from Firestorm; the boost
 * levels are Firestorm's own LLGLTexture::EBoostLevel.
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#ifndef LL_LLVIEWERTEXTURE_H
#define LL_LLVIEWERTEXTURE_H
#include <map>

#include <list>
#include <set>
#include <string>
#include <vector>

#include "llgltexture.h"
#include "llframetimer.h"
#include "llhost.h"
#include "llimage.h"
#include "llpointer.h"
#include "llrefcount.h"
#include "llrender.h"
#include "lluuid.h"

class LLViewerFetchedTexture;
class LLFace;
class LLVOVolume;

enum FTType
{
    FTT_UNKNOWN = -1,
    FTT_DEFAULT = 0, // standard texture fetched by id.
    FTT_SERVER_BAKE, // texture produced by appearance service and fetched from there.
    FTT_HOST_BAKE, // old-style baked texture uploaded by viewer and fetched from avatar's host.
    FTT_MAP_TILE, // tiles are fetched from map server directly.
    FTT_LOCAL_FILE // fetch directly from a local file.
};

enum ETexListType
{
    TEX_LIST_STANDARD = 0,
    TEX_LIST_SCALE
};

struct LLTextureKey
{
    LLTextureKey();
    LLTextureKey(LLUUID id, ETexListType tex_type);
    LLUUID textureId;
    ETexListType textureType;

    friend bool operator<(const LLTextureKey& key1, const LLTextureKey& key2)
    {
        if (key1.textureId != key2.textureId)
        {
            return key1.textureId < key2.textureId;
        }
        else
        {
            return key1.textureType < key2.textureType;
        }
    }
};

typedef void    (*loaded_callback_func)( bool success, LLViewerFetchedTexture *src_vi, LLImageRaw* src, LLImageRaw* src_aux, S32 discard_level, bool final, void* userdata );

class LLLoadedCallbackEntry
{
public:
    typedef std::set< LLTextureKey > source_callback_list_t;

public:
    LLLoadedCallbackEntry(loaded_callback_func cb,
                          S32 discard_level,
                          bool need_imageraw, // Needs image raw for the callback
                          void* userdata,
                          source_callback_list_t* src_callback_list,
                          LLViewerFetchedTexture* target,
                          bool pause);
    ~LLLoadedCallbackEntry();
    void removeTexture(LLViewerFetchedTexture* tex) ;

    loaded_callback_func    mCallback;
    S32                     mLastUsedDiscard;
    S32                     mDesiredDiscard;
    bool                    mNeedsImageRaw;
    bool                    mPaused;
    void*                   mUserData;
    source_callback_list_t* mSourceCallbackList;

public:
    static void cleanUpCallbackList(LLLoadedCallbackEntry::source_callback_list_t* callback_list) ;
};

constexpr F32 MIN_VRAM_BUDGET = 768.f;

class LLViewerTexture : public LLGLTexture
{
public:
    enum
    {
        LOCAL_TEXTURE,
        MEDIA_TEXTURE,
        DYNAMIC_TEXTURE,
        FETCHED_TEXTURE,
        LOD_TEXTURE,
        INVALID_TEXTURE_TYPE
    };

    typedef LLGLTexture::EBoostLevel EBoostLevel;
    typedef std::vector<LLVOVolume*> ll_volume_list_t;

    LLViewerTexture(const LLUUID& id);
    LLViewerTexture(bool usemipmaps = true);
    LLViewerTexture(const LLImageRaw* raw, bool usemipmaps);

    /*virtual*/ S8          getType() const override;
    /*virtual*/ const LLUUID& getID() const override { return mID; }

    virtual void    setBoostLevel(S32 level);

    void            addTextureStats(F32 virtual_size, bool needs_gltexture = true) const;
    void            resetTextureStats();
    F32             getMaxVirtualSize() const   { return mMaxVirtualSize; }

    virtual bool    isMissingAsset() const      { return false; }

    /*virtual*/ void setKnownDrawSize(S32 width, S32 height) override;

    virtual void addFace(U32 channel, LLFace* facep) { }
    virtual void removeFace(U32 channel, LLFace* facep) { }

    bool isLargeImage() { return (S32)mTexelsPerImage > (S32)LLViewerTexture::sMinLargeImageSize; }
    static U32 sMinLargeImageSize;
    static U32 sMaxSmallImageSize;
    bool hasParcelMedia() const { return false; }

    virtual void addVolume(U32 channel, LLVOVolume* volumep);
    virtual void removeVolume(U32 channel, LLVOVolume* volumep);
    S32 getNumVolumes(U32 channel) const;
    const ll_volume_list_t* getVolumeList(U32 channel) const { return &mVolumeList[channel]; }

protected:
    virtual ~LLViewerTexture();

    LLUUID          mID;
    mutable F32     mMaxVirtualSize;

    ll_volume_list_t  mVolumeList[LLRender::NUM_VOLUME_TEXTURE_CHANNELS];
    U32                 mNumVolumes[LLRender::NUM_VOLUME_TEXTURE_CHANNELS];
    LLFrameTimer      mLastVolumeListUpdateTimer;
};

class LLViewerFetchedTexture : public LLViewerTexture
{
public:
    LLViewerFetchedTexture(const LLUUID& id, FTType f_type);

    /*virtual*/ S8  getType() const override    { return LLViewerTexture::FETCHED_TEXTURE; }
    FTType          getFTType() const           { return mFTType; }
    S32 getOriginalWidth() { return mOrigWidth; }
    S32 getOriginalHeight() { return mOrigHeight; }
    bool            isMissingAsset() const override { return mIsMissingAsset; }
    void            setIsMissingAsset(bool missing);

    const std::string& getUrl() const           { return mUrl; }
    const LLHost&   getTargetHost() const       { return mTargetHost; }
    void            setUrl(const std::string& url) { mUrl = url; }
    void            setLocalFileImage(LLImageRaw* raw)
    {
        mOrigWidth = raw->getWidth();
        mOrigHeight = raw->getHeight();
        setRawImage(raw, 0, 0);
    }
    void            setTargetHost(const LLHost& host) { mTargetHost = host; }
    S32             getTextureListType()        { return TEX_LIST_STANDARD; }

    S32             getDiscardLevel() const     { return mDiscardLevel; }
    S32             getDesiredDiscardLevel() const { return mDesiredDiscardLevel; }
    void            setMinDiscardLevel(S32 discard)    { mMinDesiredDiscardLevel = llmin(mMinDesiredDiscardLevel,(S8)discard); }
    void            setMaxVirtualSizeResetInterval(S32 interval) const { mMaxVirtualSizeResetInterval = interval; }
    void            resetMaxVirtualSizeResetCounter() const { mMaxVirtualSizeResetCounter = mMaxVirtualSizeResetInterval; }

    void setLoadedCallback(loaded_callback_func cb,
                           S32 discard_level, bool keep_imageraw, bool needs_aux, void* userdata,
                           LLLoadedCallbackEntry::source_callback_list_t* src_callback_list, bool pause = false);
    bool hasCallbacks() { return !mLoadedCallbackList.empty(); }
    void pauseLoadedCallbacks(const LLLoadedCallbackEntry::source_callback_list_t* callback_list);
    void unpauseLoadedCallbacks(const LLLoadedCallbackEntry::source_callback_list_t* callback_list);
    bool doLoadedCallbacks();
    void deleteCallbackEntry(const LLLoadedCallbackEntry::source_callback_list_t* callback_list);
    void clearCallbackEntryList() ;

    /*virtual*/ void setKnownDrawSize(S32 width, S32 height) override;
    void        setForSculpt();
    bool        forSculpt() const {return mForSculpt;}
    LLImageRaw* getRawImage()const { return mRawImage ;}
    S32         getRawImageLevel() const {return mRawDiscardLevel;}
    void        forceToSaveRawImage(S32 desired_discard = 0, F32 kept_time = 0.f) ;
    LLImageRaw* getSavedRawImage() ;
    S32         getSavedRawImageLevel() const {return mSavedRawDiscardLevel; }
    S32         getMaxDiscardLevel() const  { return mMaxDiscardLevel; }

    void        setRawImage(LLImageRaw* raw_image, S32 discard_level, S32 max_discard_level, LLImageRaw* aux_image = NULL);
    void        destroyRawImage();

    static LLPointer<LLViewerFetchedTexture> sDefaultImagep;
    static LLPointer<LLViewerFetchedTexture> sDefaultDiffuseImagep;
    static LLPointer<LLViewerFetchedTexture> sDefaultParticleImagep;

protected:
    FTType          mFTType;
    bool            mIsMissingAsset;
    S32             mOrigWidth = 0;
    S32             mOrigHeight = 0;
    std::string     mUrl;
    LLHost          mTargetHost;
    S32             mDiscardLevel = -1;
    S32             mDesiredDiscardLevel = MAX_DISCARD_LEVEL + 1;
    S8              mMinDesiredDiscardLevel = MAX_DISCARD_LEVEL + 1;
    mutable S32     mMaxVirtualSizeResetInterval = 1;
    mutable S32     mMaxVirtualSizeResetCounter = 1;

    typedef std::list<LLLoadedCallbackEntry*> callback_list_t;
    S8              mLoadedCallbackDesiredDiscardLevel = S8_MAX;
    bool            mPauseLoadedCallBacks = false;
    callback_list_t mLoadedCallbackList;
    bool            mNeedsAux = false;
    LLPointer<LLImageRaw> mAuxRawImage;

    S32             mKnownDrawWidth = 0;
    S32             mKnownDrawHeight = 0;
    bool            mForSculpt = false;
    LLPointer<LLImageRaw> mRawImage;
    S32             mRawDiscardLevel = -1;
    LLPointer<LLImageRaw> mSavedRawImage;
    S32             mSavedRawDiscardLevel = -1;
    S32             mDesiredSavedRawDiscardLevel = -1;
    bool            mForceToSaveRawImage = false;
    S32             mMaxDiscardLevel = MAX_DISCARD_LEVEL;
};

namespace cf
{
    class TextureSource
    {
    public:
        virtual ~TextureSource() = default;
        virtual void requestImage(LLViewerFetchedTexture* tex) = 0;
    };
    void setTextureSource(TextureSource* source);
    TextureSource* textureSource();
}

class LLViewerMediaTexture : public LLViewerTexture
{
public:
    explicit LLViewerMediaTexture(const LLUUID& id) : LLViewerTexture(id) {}

    /*virtual*/ S8 getType() const override { return LLViewerTexture::MEDIA_TEXTURE; }

    static LLViewerMediaTexture* findMediaTexture(const LLUUID& media_id);
    static LLViewerMediaTexture* getMediaTexture(const LLUUID& media_id);
    static void removeMediaTexture(const LLUUID& media_id);
    static void cleanUpClass();

protected:
    ~LLViewerMediaTexture() override = default;

private:
    typedef std::map<LLUUID, LLPointer<LLViewerMediaTexture>> media_map_t;
    static media_map_t sMediaMap;
};

class LLViewerTextureManager
{
public:
    static LLViewerFetchedTexture* getFetchedTexture(const LLUUID &image_id,
                                     FTType f_type = FTT_DEFAULT,
                                     bool usemipmap = true,
                                     LLViewerTexture::EBoostLevel boost_priority = LLGLTexture::BOOST_NONE,     // Get the requested level immediately upon creation.
                                     S8 texture_type = LLViewerTexture::FETCHED_TEXTURE,
                                     LLGLint internal_format = 0,
                                     LLGLenum primary_format = 0,
                                     LLHost request_from_host = LLHost()
                                     );

    static LLViewerFetchedTexture* getFetchedTextureFromHost(const LLUUID& image_id, FTType f_type, LLHost host);

    static LLPointer<LLViewerTexture> getLocalTexture(const LLImageRaw* raw, bool usemipmaps);

    static LLViewerFetchedTexture* getFetchedTextureFromUrl(const std::string& url,
                                     FTType f_type,
                                     bool usemipmap = true,
                                     LLViewerTexture::EBoostLevel boost_priority = LLGLTexture::BOOST_NONE,
                                     S8 texture_type = LLViewerTexture::FETCHED_TEXTURE,
                                     LLGLint internal_format = 0,
                                     LLGLenum primary_format = 0,
                                     const LLUUID& force_id = LLUUID::null
                                     );

    static LLViewerFetchedTexture* getFetchedTextureFromFile(const std::string& filename,
                                     FTType f_type = FTT_LOCAL_FILE,
                                     bool usemipmap = true,
                                     LLViewerTexture::EBoostLevel boost_priority = LLGLTexture::BOOST_NONE,
                                     S8 texture_type = LLViewerTexture::FETCHED_TEXTURE,
                                     LLGLint internal_format = 0,
                                     LLGLenum primary_format = 0,
                                     const LLUUID& force_id = LLUUID::null
                                     );

    static LLViewerFetchedTexture* findFetchedTexture(const LLUUID& id);

    static LLViewerFetchedTexture* staticCastToFetchedTexture(LLTexture* tex, bool report_error = false) ;

    static void init();

    static void cleanup();
};

#endif
