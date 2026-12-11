/**
 * libcrystalfrost - the LLViewerMedia / LLViewerMediaImpl mirrors of port/seams/llviewermedia.h.
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#include "llviewerprecompiledheaders.h"
#include "llviewermedia.h"

#include "../client/cf_media_bridge.h"
#include "../client/cf_teleport_bridge.h"
#include "llparcel.h"
#include "llviewerobjectlist.h"
#include "llviewerparcelmgr.h"
#include "llvovolume.h"

/*static*/ const char* LLViewerMedia::AUTO_PLAY_MEDIA_SETTING = "ParcelMediaAutoPlayEnable";
/*static*/ const char* LLViewerMedia::SHOW_MEDIA_ON_OTHERS_SETTING = "MediaShowOnOthers";
/*static*/ const char* LLViewerMedia::SHOW_MEDIA_WITHIN_PARCEL_SETTING = "MediaShowWithinParcel";
/*static*/ const char* LLViewerMedia::SHOW_MEDIA_OUTSIDE_PARCEL_SETTING = "MediaShowOutsideParcel";

namespace
{
    void implCall(const char* cmd, const LLUUID& media_id, const LLSD& extra = LLSD())
    {
        LLSD in = extra.isMap() ? extra : LLSD::emptyMap();
        in["cmd"] = cmd;
        cf::media_bridge::inputEvent("impl", media_id, in);
    }
}

LLVOVolume* LLViewerMediaImpl::getSomeObject() const
{
    LLUUID id = mInfo["object"].asUUID();
    return id.notNull() ? dynamic_cast<LLVOVolume*>(gObjectList.findObject(id)) : nullptr;
}

void LLViewerMediaImpl::setDisabled(bool disabled, bool forcePlayOnEnable)
{
    implCall("set_disabled", mTextureId, LLSD().with("value", disabled).with("force_play", forcePlayOnEnable));
}

void LLViewerMediaImpl::play()        { implCall("play", mTextureId); }
void LLViewerMediaImpl::stop()        { implCall("stop", mTextureId); }
void LLViewerMediaImpl::pause()       { implCall("pause", mTextureId); }
void LLViewerMediaImpl::start()       { implCall("start", mTextureId); }
void LLViewerMediaImpl::navigateHome() { implCall("navigate_home", mTextureId); }

void LLViewerMediaImpl::requestFocusZoom() { implCall("focus_zoom", mTextureId); }

void LLViewerMediaImpl::setVolume(F32 volume)
{
    implCall("set_volume", mTextureId, LLSD().with("value", volume));
}

void LLViewerMediaImpl::setMute(bool mute)
{
    implCall("set_mute", mTextureId, LLSD().with("value", mute));
}

LLViewerMediaImpl* LLViewerMedia::getMediaImplFromTextureID(const LLUUID& texture_id)
{
    auto it = mImpls.find(texture_id);
    return it == mImpls.end() ? nullptr : it->second.get();
}

bool LLViewerMedia::hasParcelAudio() const
{
    return cf::teleport_bridge::hasParcelAudio();
}

bool LLViewerMedia::isParcelAudioPlaying() const
{
    return cf::teleport_bridge::isParcelAudioPlaying();
}

std::string LLViewerMedia::getParcelAudioURL() const
{
    LLParcel* parcel = LLViewerParcelMgr::instanceExists() ? LLViewerParcelMgr::getInstance()->getAgentParcel() : nullptr;
    return parcel ? parcel->getMusicURL() : std::string();
}

void LLViewerMedia::setAllMediaEnabled(bool val)
{
    implCall("set_all_enabled", LLUUID::null, LLSD().with("value", val));
}

void LLViewerMedia::setAllMediaPaused(bool val)
{
    implCall("set_all_paused", LLUUID::null, LLSD().with("value", val));
}

void LLViewerMedia::applyImpls(const LLSD& op)
{
    mAnyShowing = op["any_showing"].asBoolean();
    mAnyPlaying = op["any_playing"].asBoolean();
    mHasParcelMedia = op["has_parcel_media"].asBoolean();
    mParcelMediaPlaying = op["parcel_media_playing"].asBoolean();
    mParcelMediaID = op["parcel_media_id"].asUUID();
    mParcelMediaURL = op["parcel_media_url"].asString();

    // the priority list in the C#'s order; impls keep their native flags (in the nearby list) while they exist
    std::map<LLUUID, LLPointer<LLViewerMediaImpl>> next;
    mPriorityList.clear();
    const LLSD& impls = op["impls"];
    for (LLSD::array_const_iterator it = impls.beginArray(); it != impls.endArray(); ++it)
    {
        LLUUID id = (*it)["id"].asUUID();
        if (id.isNull())
        {
            continue;
        }
        LLPointer<LLViewerMediaImpl> impl;
        auto old = mImpls.find(id);
        impl = old != mImpls.end() ? old->second : LLPointer<LLViewerMediaImpl>(new LLViewerMediaImpl(id));
        impl->setInfo(*it);
        next[id] = impl;
        mPriorityList.push_back(impl.get());
    }
    mImpls.swap(next);
}

LLViewerMediaImpl* LLViewerParcelMedia::getParcelMedia()
{
    LLViewerMedia* media = LLViewerMedia::getInstance();
    LLUUID id = media->getParcelMediaID();
    return id.notNull() ? media->getMediaImplFromTextureID(id) : nullptr;
}

std::string LLViewerParcelMedia::getURL()
{
    return LLViewerMedia::getInstance()->getParcelMediaURL();
}

void LLViewerParcelMedia::play(LLParcel*)           { implCall("parcel_play", LLUUID::null); }
void LLViewerParcelMedia::filterMediaUrl(LLParcel*) { implCall("parcel_filter", LLUUID::null); }
void LLViewerParcelMedia::stop()                    { implCall("parcel_stop", LLUUID::null); }
void LLViewerParcelMedia::pause()                   { implCall("parcel_pause", LLUUID::null); }
