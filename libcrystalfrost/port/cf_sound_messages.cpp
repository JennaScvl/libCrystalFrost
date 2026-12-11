/**
 * @file cf_sound_messages.cpp
 * @brief The sound message handlers from newview/llviewermessage.cpp
 *        (process_sound_trigger, process_preload_sound, process_attached_sound,
 *        process_attached_sound_gain_change) and the postponed attached sounds
 *        (update_attached_sounds) the object update handlers flush.
 *
 * libcrystalfrost port: bodies are copied verbatim from Firestorm's
 * llviewermessage.cpp; removed code is marked CF-CUT. The handlers are
 * declared in seams/llviewermessage.h; client/cf_session.cpp registers them
 * as llstartup.cpp does (STATE_STARTED).
 *
 * $LicenseInfo:firstyear=2002&license=viewerlgpl$
 * Second Life Viewer Source Code
 * Copyright (C) 2010, Linden Research, Inc.
 *
 * This library is free software; you can redistribute it and/or
 * modify it under the terms of the GNU Lesser General Public
 * License as published by the Free Software Foundation;
 * version 2.1 of the License only.
 *
 * This library is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
 * Lesser General Public License for more details.
 *
 * You should have received a copy of the GNU Lesser General Public
 * License along with this library; if not, write to the Free Software
 * Foundation, Inc., 51 Franklin Street, Fifth Floor, Boston, MA  02110-1301  USA
 *
 * Linden Research, Inc., 945 Battery Street, San Francisco, CA  94111  USA
 * $/LicenseInfo$
 */

#include "llviewerprecompiledheaders.h"
#include "llviewermessage.h"

#include "llagent.h"
#include "llaudioengine.h"
#include "llframetimer.h"
#include "llmaterialtable.h"
#include "llmutelist.h"
#include "llregionhandle.h"
#include "llviewercontrol.h"
#include "llviewerobject.h"
#include "llviewerobjectlist.h"
#include "llviewerparcelmgr.h"
#include "message.h"
#include "NACLantispam.h"

#include <map>

// CF-CUT(MISC): <FS> Sound blacklist: is_sound_blacklisted() (FSAssetBlacklist is not ported)

// sounds can arrive before objects, store them for a short time
// Note: this is a workaround for MAINT-4743, real fix would be to make
// server send sound along with object update that creates (rezes) the object
class PostponedSoundData
{
public:
    PostponedSoundData() :
        mExpirationTime(0)
    {}
    PostponedSoundData(const LLUUID &object_id, const LLUUID &sound_id, const LLUUID& owner_id, const F32 gain, const U8 flags);
    bool hasExpired() { return LLFrameTimer::getTotalSeconds() > mExpirationTime; }

    LLUUID mObjectId;
    LLUUID mSoundId;
    LLUUID mOwnerId;
    F32 mGain;
    U8 mFlags;
    static const F64 MAXIMUM_PLAY_DELAY;

private:
    F64 mExpirationTime; //seconds since epoch
};
const F64 PostponedSoundData::MAXIMUM_PLAY_DELAY = 15.0;
static F64 postponed_sounds_update_expiration = 0.0;
static std::map<LLUUID, PostponedSoundData> postponed_sounds;

void set_attached_sound(LLViewerObject *objectp, const LLUUID &object_id, const LLUUID &sound_id, const LLUUID& owner_id, const F32 gain, const U8 flags)
{
    if (LLMuteList::getInstance()->isMuted(object_id)) return;

    if (LLMuteList::getInstance()->isMuted(owner_id, LLMute::flagObjectSounds)) return;

    // Don't play sounds from a region with maturity above current agent maturity
    LLVector3d pos = objectp->getPositionGlobal();
    if (!gAgent.canAccessMaturityAtGlobal(pos))
    {
        return;
    }

    objectp->setAttachedSound(sound_id, owner_id, gain, flags);
}

PostponedSoundData::PostponedSoundData(const LLUUID &object_id, const LLUUID &sound_id, const LLUUID& owner_id, const F32 gain, const U8 flags)
    :
    mObjectId(object_id),
    mSoundId(sound_id),
    mOwnerId(owner_id),
    mGain(gain),
    mFlags(flags),
    mExpirationTime(LLFrameTimer::getTotalSeconds() + MAXIMUM_PLAY_DELAY)
{
}

// static
void update_attached_sounds()
{
    if (postponed_sounds.empty())
    {
        return;
    }

    std::map<LLUUID, PostponedSoundData>::iterator iter = postponed_sounds.begin();
    std::map<LLUUID, PostponedSoundData>::iterator end = postponed_sounds.end();
    while (iter != end)
    {
        std::map<LLUUID, PostponedSoundData>::iterator cur_iter = iter++;
        PostponedSoundData* data = &cur_iter->second;
        if (data->hasExpired())
        {
            postponed_sounds.erase(cur_iter);
        }
        else
        {
            LLViewerObject *objectp = gObjectList.findObject(data->mObjectId);
            if (objectp)
            {
                set_attached_sound(objectp, data->mObjectId, data->mSoundId, data->mOwnerId, data->mGain, data->mFlags);
                postponed_sounds.erase(cur_iter);
            }
        }
    }
    postponed_sounds_update_expiration = LLFrameTimer::getTotalSeconds() + 2 * PostponedSoundData::MAXIMUM_PLAY_DELAY;
}

//static
void clear_expired_postponed_sounds()
{
    if (postponed_sounds_update_expiration > LLFrameTimer::getTotalSeconds())
    {
        return;
    }
    std::map<LLUUID, PostponedSoundData>::iterator iter = postponed_sounds.begin();
    std::map<LLUUID, PostponedSoundData>::iterator end = postponed_sounds.end();
    while (iter != end)
    {
        std::map<LLUUID, PostponedSoundData>::iterator cur_iter = iter++;
        PostponedSoundData* data = &cur_iter->second;
        if (data->hasExpired())
        {
            postponed_sounds.erase(cur_iter);
        }
    }
    postponed_sounds_update_expiration = LLFrameTimer::getTotalSeconds() + 2 * PostponedSoundData::MAXIMUM_PLAY_DELAY;
}

void process_sound_trigger(LLMessageSystem *msg, void **)
{
    if (!gAudiop)
    {
        LL_WARNS("AudioEngine") << "LLAudioEngine instance doesn't exist!" << LL_ENDL;
        return;
    }

    U64     region_handle = 0;
    F32     gain = 0.f;
    LLUUID  sound_id;
    LLUUID  owner_id;
    LLUUID  object_id;
    LLUUID  parent_id;
    LLVector3   pos_local;

    msg->getUUIDFast(_PREHASH_SoundData, _PREHASH_SoundID, sound_id);
    msg->getUUIDFast(_PREHASH_SoundData, _PREHASH_OwnerID, owner_id);
    msg->getUUIDFast(_PREHASH_SoundData, _PREHASH_ObjectID, object_id);

    // <FS:ND> Protect against corrupted sounds
    if (gAudiop && gAudiop->isCorruptSound(sound_id))
        return;
    // </FS:ND>

    // CF-CUT(MISC): <FS> Asset blacklist: if (is_sound_blacklisted(sound_id, object_id, owner_id)) return;

    // NaCl - Antispam Registry
    static LLCachedControl<U32> _NACL_AntiSpamSoundMulti(gSavedSettings, "_NACL_AntiSpamSoundMulti");
    static LLCachedControl<bool> EnableCollisionSounds(gSavedSettings, "EnableCollisionSounds");
    if (LLMaterialTable::basic.isCollisionSound(sound_id))
    {
        if (!EnableCollisionSounds)
        {
            return;
        }
    }
    else
    {
        if (NACLAntiSpamRegistry::instance().checkQueue(ANTISPAM_QUEUE_SOUND, object_id, ANTISPAM_SOURCE_OBJECT, _NACL_AntiSpamSoundMulti) ||
            NACLAntiSpamRegistry::instance().checkQueue(ANTISPAM_QUEUE_SOUND, owner_id, ANTISPAM_SOURCE_AGENT, _NACL_AntiSpamSoundMulti))
        {
            return;
        }
    }
    // NaCl End

    msg->getUUIDFast(_PREHASH_SoundData, _PREHASH_ParentID, parent_id);
    msg->getU64Fast(_PREHASH_SoundData, _PREHASH_Handle, region_handle);
    msg->getVector3Fast(_PREHASH_SoundData, _PREHASH_Position, pos_local);
    msg->getF32Fast(_PREHASH_SoundData, _PREHASH_Gain, gain);
    gain = llclampf(gain); // <FS> INT-141: Clamp gain to valid range

    // adjust sound location to true global coords
    LLVector3d  pos_global = from_region_handle(region_handle);
    pos_global.mdV[VX] += pos_local.mV[VX];
    pos_global.mdV[VY] += pos_local.mV[VY];
    pos_global.mdV[VZ] += pos_local.mV[VZ];

    // Don't play a trigger sound if you can't hear it due
    // to parcel "local audio only" settings.
    if (!LLViewerParcelMgr::getInstance()->canHearSound(pos_global)) return;

    // Don't play sounds triggered by someone you muted.
    if (LLMuteList::getInstance()->isMuted(owner_id, LLMute::flagObjectSounds)) return;

    // Don't play sounds from an object you muted
    if (LLMuteList::getInstance()->isMuted(object_id)) return;

    // Don't play sounds from an object whose parent you muted
    if (parent_id.notNull()
        && LLMuteList::getInstance()->isMuted(parent_id))
    {
        return;
    }

    // Don't play sounds from a region with maturity above current agent maturity
    if( !gAgent.canAccessMaturityInRegion( region_handle ) )
    {
        return;
    }

    // <FS:AO> Hack for legacy radar script interface compatibility. Interpret certain
    // sound assets as a request for a full radar update to a channel
    // CF-CUT(MISC): the legacy radar channel alert refresh (RadarLegacyChannelAlertRefreshUUID ->
    //               FSRadar::requestRadarChannelAlertSync(); the radar's channel alerts are not ported)

    // Do play sounds triggered by avatar, since muting your own
    // gesture sounds and your own sounds played inworld from
    // Inventory can cause confusion.
    if (object_id == owner_id
        && owner_id != gAgentID
        && !gSavedSettings.getBOOL("EnableGestureSounds"))
    {
        return;
    }

    // NaCl - Antispam Registry
    //if (LLMaterialTable::basic.isCollisionSound(sound_id) && !gSavedSettings.getBOOL("EnableCollisionSounds"))
    //{
    //  return;
    //}
    // NaCl End

    // NaCl - Sound Explorer
    gAudiop->triggerSound(sound_id, owner_id, gain, LLAudioEngine::AUDIO_TYPE_SFX, pos_global, object_id);
    // NaCl End
}

void process_preload_sound(LLMessageSystem *msg, void **user_data)
{
    if (!gAudiop)
    {
        LL_WARNS("AudioEngine") << "LLAudioEngine instance doesn't exist!" << LL_ENDL;
        return;
    }

    LLUUID sound_id;
    LLUUID object_id;
    LLUUID owner_id;

    msg->getUUIDFast(_PREHASH_DataBlock, _PREHASH_SoundID, sound_id);
    msg->getUUIDFast(_PREHASH_DataBlock, _PREHASH_ObjectID, object_id);
    msg->getUUIDFast(_PREHASH_DataBlock, _PREHASH_OwnerID, owner_id);

    // <FS:ND> Protect against corrupted sounds
    if (gAudiop && gAudiop->isCorruptSound(sound_id))
        return;
    // </FS:ND>

    // CF-CUT(MISC): <FS> Asset blacklist: if (is_sound_blacklisted(sound_id, object_id, owner_id)) return;

    // NaCl - Antispam Registry
    static LLCachedControl<U32> _NACL_AntiSpamSoundPreloadMulti(gSavedSettings, "_NACL_AntiSpamSoundPreloadMulti");
    if (NACLAntiSpamRegistry::instance().checkQueue(ANTISPAM_QUEUE_SOUND_PRELOAD, object_id, ANTISPAM_SOURCE_OBJECT, _NACL_AntiSpamSoundPreloadMulti) ||
        NACLAntiSpamRegistry::instance().checkQueue(ANTISPAM_QUEUE_SOUND_PRELOAD, owner_id, ANTISPAM_SOURCE_AGENT, _NACL_AntiSpamSoundPreloadMulti))
    {
        return;
    }
    // NaCl End

    LLViewerObject* objectp = gObjectList.findObject(object_id);
    if (!objectp) return;

    if (LLMuteList::getInstance()->isMuted(object_id)) return;
    if (LLMuteList::getInstance()->isMuted(owner_id, LLMute::flagObjectSounds)) return;

    LLAudioSource *sourcep = objectp->getAudioSource(owner_id);
    if (!sourcep) return;

    LLAudioData *datap = gAudiop->getAudioData(sound_id);

    // Note that I don't actually do any loading of the
    // audio data into a buffer at this point, as it won't actually
    // help us out.

    // Don't play sounds from a region with maturity above current agent maturity
    LLVector3d pos_global = objectp->getPositionGlobal();
    if (gAgent.canAccessMaturityAtGlobal(pos_global))
    {
        // Add audioData starts a transfer internally.
        sourcep->addAudioData(datap, false);
    }
}

void process_attached_sound(LLMessageSystem *msg, void **user_data)
{
    F32 gain = 0;
    LLUUID sound_id;
    LLUUID object_id;
    LLUUID owner_id;
    U8 flags;

    msg->getUUIDFast(_PREHASH_DataBlock, _PREHASH_SoundID, sound_id);
    msg->getUUIDFast(_PREHASH_DataBlock, _PREHASH_ObjectID, object_id);
    msg->getUUIDFast(_PREHASH_DataBlock, _PREHASH_OwnerID, owner_id);

    // <FS:ND> Protect against corrupted sounds
    if (gAudiop && gAudiop->isCorruptSound(sound_id))
        return;
    // </FS:ND>

    // CF-CUT(MISC): <FS> Asset blacklist: if (is_sound_blacklisted(sound_id, object_id, owner_id)) return;

    // NaCl - Antispam Registry
    static LLCachedControl<U32> _NACL_AntiSpamSoundMulti(gSavedSettings, "_NACL_AntiSpamSoundMulti");
    if (NACLAntiSpamRegistry::instance().checkQueue(ANTISPAM_QUEUE_SOUND, object_id, ANTISPAM_SOURCE_OBJECT, _NACL_AntiSpamSoundMulti) ||
        NACLAntiSpamRegistry::instance().checkQueue(ANTISPAM_QUEUE_SOUND, owner_id, ANTISPAM_SOURCE_AGENT,_NACL_AntiSpamSoundMulti))
    {
        return;
    }
    // NaCl End

    msg->getF32Fast(_PREHASH_DataBlock, _PREHASH_Gain, gain);
    msg->getU8Fast(_PREHASH_DataBlock, _PREHASH_Flags, flags);
    gain = llclampf(gain); // <FS> INT-141: Clamp gain to valid range

    LLViewerObject *objectp = gObjectList.findObject(object_id);
    if (objectp)
    {
        set_attached_sound(objectp, object_id, sound_id, owner_id, gain, flags);
    }
    else if (sound_id.notNull())
    {
        // we don't know about this object yet, probably it has yet to arrive
        // std::map for dupplicate prevention.
        postponed_sounds[object_id] = (PostponedSoundData(object_id, sound_id, owner_id, gain, flags));
        clear_expired_postponed_sounds();
    }
    else
    {
        std::map<LLUUID, PostponedSoundData>::iterator iter = postponed_sounds.find(object_id);
        if (iter != postponed_sounds.end())
        {
            postponed_sounds.erase(iter);
        }
    }
}

void process_attached_sound_gain_change(LLMessageSystem *mesgsys, void **user_data)
{
    F32 gain = 0;
    LLUUID object_guid;
    LLViewerObject *objectp = NULL;

    mesgsys->getUUIDFast(_PREHASH_DataBlock, _PREHASH_ObjectID, object_guid);

    if (!((objectp = gObjectList.findObject(object_guid))))
    {
        // we don't know about this object, just bail
        return;
    }

    mesgsys->getF32Fast(_PREHASH_DataBlock, _PREHASH_Gain, gain);
    gain = llclampf(gain); // <FS> INT-141: Clamp gain to valid range

    objectp->adjustAudioGain(gain);
}
