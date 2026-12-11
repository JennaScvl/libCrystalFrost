/**
 * libcrystalfrost seam standing in for newview/llviewermedia.h.
 *
 * LLViewerMedia and LLViewerMediaImpl run in the C# media code (unity/Runtime/Media). These are mirrors for the native
 * code that still reads them (the Nearby Media panel, port/llpanelnearbymedia.cpp): the impl list the C# publishes
 * (media bridge op media_impls, MediaImplsBridge.cs), with Firestorm's accessor names, and the impl calls that code
 * makes sent back as media bridge "input" events (op "impl"). The accessors answer from the last published list, so
 * a call's effect shows up after the C# ran it (one media tick).
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#ifndef LLVIEWERMEDIA_H
#define LLVIEWERMEDIA_H

#include <list>
#include <map>
#include <string>
#include "llpointer.h"
#include "llrefcount.h"
#include "llsd.h"
#include "llsingleton.h"
#include "lluuid.h"
#include "stdtypes.h"

class LLVOVolume;

class LLViewerMediaImpl : public LLRefCount
{
public:
    explicit LLViewerMediaImpl(const LLUUID& texture_id) : mTextureId(texture_id) {}

    // The C#'s row for this impl (MediaImplsBridge.Publish)
    void setInfo(const LLSD& info) { mInfo = info; }

    LLUUID getMediaTextureID() const { return mTextureId; }
    bool isParcelMedia() const { return mInfo["parcel"].asBoolean(); }
    S32 getProximity() const { return mInfo["proximity"].asInteger(); }
    F64 getProximityDistance() const { return mInfo["proximity_distance"].asReal(); }
    F64 getInterest() const { return mInfo["interest"].asReal(); }
    F64 getApproximateTextureInterest() const { return mInfo["approx_interest"].asReal(); }
    bool isMediaDisabled() const { return mInfo["disabled"].asBoolean(); }
    bool isMediaPlaying() const { return mInfo["playing"].asBoolean(); }
    bool isMediaPaused() const { return mInfo["paused"].asBoolean(); }
    bool isMediaTimeBased() const { return mInfo["time_based"].asBoolean(); }
    bool hasMedia() const { return mInfo["has_media"].asBoolean(); }
    bool isPlayable() const { return mInfo["playable"].asBoolean(); }
    bool isForcedUnloaded() const { return mInfo["forced_unloaded"].asBoolean(); }
    bool hasFocus() const { return mInfo["has_focus"].asBoolean(); }
    F32 getVolume() const { return (F32)mInfo["volume"].asReal(); }
    std::string getMediaURL() const { return mInfo["url"].asString(); }
    std::string getCurrentMediaURL() const { return mInfo["current_url"].asString(); }
    std::string getHomeURL() const { return mInfo["home_url"].asString(); }
    std::string getMediaEntryURL() const { return mInfo["entry_url"].asString(); }
    std::string getName() const { return mInfo["name"].asString(); }
    std::string getMimeType() const { return mInfo["mime_type"].asString(); }
    bool getUsedInUI() const { return mInfo["used_in_ui"].asBoolean(); }
    bool isAttachedToHUD() const { return mInfo["hud"].asBoolean(); }
    bool isAttachedToAnotherAvatar() const { return mInfo["other_avatar"].asBoolean(); }
    bool isInAgentParcel() const { return mInfo["in_agent_parcel"].asBoolean(); }
    S32 getPriority() const { return mInfo["priority"].asInteger(); }   // LLPluginClassMedia::EPriority
    F64 getCPUUsage() const { return mInfo["cpu"].asReal(); }
    LLVOVolume* getSomeObject() const;

    // The panel's own flag (Firestorm keeps it on the impl)
    void setInNearbyMediaList(bool in_list) { mInNearbyMediaList = in_list; }
    bool getInNearbyMediaList() const { return mInNearbyMediaList; }

    // Impl calls: sent to the C#
    void setDisabled(bool disabled, bool forcePlayOnEnable = false);
    void play();
    void stop();
    void pause();
    void start();
    void setVolume(F32 volume);
    void setMute(bool mute);
    void navigateHome();
    // CF-DEVIATION: LLViewerMediaFocus::focusZoomOnMedia(media_id) needs the impl's object and face, which the C#
    // finds (impl->getSomeObject, getFaceIndexWithMediaImpl): sent as impl cmd focus_zoom, answered by op focus_zoom.
    void requestFocusZoom();

private:
    LLUUID mTextureId;
    LLSD mInfo;
    bool mInNearbyMediaList = false;
};

typedef LLPointer<LLViewerMediaImpl> viewer_media_t;

class LLViewerMedia : public LLSingleton<LLViewerMedia>
{
    LLSINGLETON_EMPTY_CTOR(LLViewerMedia);
public:
    static const char* AUTO_PLAY_MEDIA_SETTING;
    static const char* SHOW_MEDIA_ON_OTHERS_SETTING;
    static const char* SHOW_MEDIA_WITHIN_PARCEL_SETTING;
    static const char* SHOW_MEDIA_OUTSIDE_PARCEL_SETTING;

    typedef std::list<LLViewerMediaImpl*> impl_list;

    impl_list& getPriorityList() { return mPriorityList; }
    LLViewerMediaImpl* getMediaImplFromTextureID(const LLUUID& texture_id);

    bool isAnyMediaShowing() const { return mAnyShowing; }
    bool isAnyMediaPlaying() const { return mAnyPlaying; }
    bool hasParcelMedia() const { return mHasParcelMedia; }
    bool isParcelMediaPlaying() const { return mParcelMediaPlaying; }
    // Parcel audio is the C# parcel music's (the teleport bridge knows it)
    bool hasParcelAudio() const;
    bool isParcelAudioPlaying() const;
    std::string getParcelAudioURL() const;

    // The parcel media impl / URL (the C#'s LLViewerParcelMedia, unity/Runtime/Media/LLViewerParcelMedia.cs)
    LLUUID getParcelMediaID() const { return mParcelMediaID; }
    const std::string& getParcelMediaURL() const { return mParcelMediaURL; }

    void setAllMediaEnabled(bool val);
    void setAllMediaPaused(bool val);

    // The media bridge's op media_impls
    void applyImpls(const LLSD& op);

private:
    std::map<LLUUID, LLPointer<LLViewerMediaImpl>> mImpls;
    impl_list mPriorityList;
    bool mAnyShowing = false;
    bool mAnyPlaying = false;
    bool mHasParcelMedia = false;
    bool mParcelMediaPlaying = false;
    LLUUID mParcelMediaID;
    std::string mParcelMediaURL;
};

class LLParcel;

// Mirror of the C# LLViewerParcelMedia for the Nearby Media panel: the parcel media impl and URL from the last
// published impl list; play / filterMediaUrl / stop / pause sent as impl commands (the C# uses its own agent parcel,
// so the parcel argument is ignored).
class LLViewerParcelMedia : public LLSingleton<LLViewerParcelMedia>
{
    LLSINGLETON_EMPTY_CTOR(LLViewerParcelMedia);
public:
    LLViewerMediaImpl* getParcelMedia();
    std::string getURL();
    void play(LLParcel* parcel);
    void filterMediaUrl(LLParcel* parcel);
    void stop();
    void pause();
};

#endif // LLVIEWERMEDIA_H
