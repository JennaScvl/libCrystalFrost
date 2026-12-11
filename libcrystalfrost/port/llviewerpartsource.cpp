/**
 * @file llviewerpartsource.cpp
 * @brief LLViewerPartSource class implementation
 *
 * $LicenseInfo:firstyear=2003&license=viewerlgpl$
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
#include "llviewerpartsource.h"

#include "llviewercontrol.h"
#include "llrender.h"

#include "llagent.h"
#include "lldrawable.h"
#include "llviewercamera.h"
#include "llviewertexturelist.h"
#include "llviewerobject.h"
#include "llviewerobjectlist.h"
#include "llvoavatar.h"
#include "llworld.h"
#include "pipeline.h"


static LLVOAvatar* find_avatar(const LLUUID& id)
{
    LLViewerObject *obj = gObjectList.findObject(id);
    while (obj && obj->isAttachment())
    {
        obj = (LLViewerObject *)obj->getParent();
    }

    if (obj && obj->isAvatar())
    {
        return (LLVOAvatar*)obj;
    }
    else
    {
        return NULL;
    }
}

LLViewerPartSource::LLViewerPartSource(const U32 type) :
    mType(type),
    mOwnerUUID(LLUUID::null),
    mPartFlags(0)
{
    mLastUpdateTime = 0.f;
    mLastPartTime = 0.f;
    mIsDead = false;
    mIsSuspended = false;
    static U32 id_seed = 0;
    mID = ++id_seed;

    mLastPart = NULL;

    mDelay = 0 ;
}

void LLViewerPartSource::setDead()
{
    mIsDead = true;
}


void LLViewerPartSource::updatePart(LLViewerPart &part, const F32 dt)
{
}

void LLViewerPartSource::update(const F32 dt)
{
    LL_ERRS() << "Creating default part source!" << LL_ENDL;
}

LLUUID LLViewerPartSource::getImageUUID() const
{
    LLViewerTexture* imagep = mImagep;
    if(imagep)
    {
        return imagep->getID();
    }
    return LLUUID::null;
}
void LLViewerPartSource::setStart()
{
    //cancel delaying to start a new added particle source, because some particle source just emits for a short time.
    //however, canceling this might cause overall particle emmitting fluctuate for a while because the new added source jumps to
    //the current particle emmitting settings instantly. -->bao
    mDelay = 0 ; //99
}

LLViewerPartSourceScript::LLViewerPartSourceScript(LLViewerObject *source_objp) :
    LLViewerPartSource(LL_PART_SOURCE_SCRIPT)
{
    llassert(source_objp);
    mSourceObjectp = source_objp;
    mPosAgent = mSourceObjectp->getPositionAgent();
    mImagep = LLViewerFetchedTexture::sDefaultParticleImagep;

    mImagep->setAddressMode(LLTexUnit::TAM_CLAMP);
}


void LLViewerPartSourceScript::setDead()
{
    mIsDead = true;
    mSourceObjectp = NULL;
    mTargetObjectp = NULL;
}

void LLViewerPartSourceScript::update(const F32 dt)
{
    mUpdated = false;   // libcrystalfrost: the renderer emits only while update() gets past these returns
    if( mIsSuspended )
        return;

    if (mOwnerAvatarp.isNull() && mOwnerUUID != LLUUID::null)
    {
        mOwnerAvatarp = find_avatar(mOwnerUUID);
    }
    if (mOwnerAvatarp.notNull() && LLVOAvatar::AOA_NORMAL != mOwnerAvatarp->getOverallAppearance())
    {
        return;
    }
    mUpdated = true;

    F32 old_update_time = mLastUpdateTime;
    mLastUpdateTime += dt;

    // CF-CUT(PARTICLES-GPU): F32 ref_rate_travelspeed = llmin(LLViewerPartSim::getInstance()->getRefRate(), 1.f);
    //                        (the burst loop's, below)

    F32 dt_update = mLastUpdateTime - mLastPartTime;

    // Update this for objects which have the follow flag set...
    if (!mSourceObjectp.isNull())
    {
        if (mSourceObjectp->isDead())
        {
            mSourceObjectp = NULL;
        }
        else if (mSourceObjectp->mDrawable.notNull())
        {
            mPosAgent = mSourceObjectp->getRenderPosition();
        }
    }

    if (mTargetObjectp.isNull()
        && mPartSysData.mTargetUUID.notNull())
    {
        //
        // Hmm, missing object, let's see if we can find it...
        //

        LLViewerObject *target_objp = gObjectList.findObject(mPartSysData.mTargetUUID);
        setTargetObject(target_objp);
    }

    if (!mTargetObjectp.isNull())
    {
        if (mTargetObjectp->isDead())
        {
            mTargetObjectp = NULL;
        }
        else if (mTargetObjectp->mDrawable.notNull())
        {
            mTargetPosAgent = mTargetObjectp->getRenderPosition();
        }
    }

    if (!mTargetObjectp)
    {
        mTargetPosAgent = mPosAgent;
    }

    if (mPartSysData.mMaxAge && ((mPartSysData.mStartAge + mLastUpdateTime + dt_update) > mPartSysData.mMaxAge))
    {
        // Kill particle source because it has outlived its max age...
        setDead();
        return;
    }


    // CF-CUT(HUD): RENDER_DEBUG_PARTICLES debug text (mSourceObjectp->setDebugText(mPartSysData))

    bool first_run = false;
    if (old_update_time <= 0.f)
    {
        first_run = true;
    }

    // CF-CUT(PARTICLES-GPU): the burst loop (rotation by the angular velocity, the particle limit, the size and
    // distance throttles, then each burst's particles: pattern, velocity, ribbon chaining, the burst radius zeroed for
    // FOLLOW_SRC / TARGET_LINEAR, LLViewerPartSim::addPart()) runs in the renderer every rendered frame, on the
    // source's own clock (the Firestorm shader package's CrystalFrostParticles.compute, fed by client/cf_particles.cpp).
    // What the library keeps of it is the clock: every way out of the loop leaves mLastPartTime at mLastUpdateTime,
    // and the loop runs when a burst is due (or on the first run).
    F32 max_time = llmax(1.f, 10.f*mPartSysData.mBurstRate);
    dt_update = llmin(max_time, dt_update);
    if ((dt_update > mPartSysData.mBurstRate) || first_run)
    {
        mLastPartTime = mLastUpdateTime;
    }
}

// static
LLPointer<LLViewerPartSourceScript> LLViewerPartSourceScript::unpackPSS(LLViewerObject *source_objp, LLPointer<LLViewerPartSourceScript> pssp, const S32 block_num)
{
    if (!pssp)
    {
        if (LLPartSysData::isNullPS(block_num))
        {
            return NULL;
        }
        LLPointer<LLViewerPartSourceScript> new_pssp = new LLViewerPartSourceScript(source_objp);
        if (!new_pssp->mPartSysData.unpackBlock(block_num))
        {
            return NULL;
        }
        if (new_pssp->mPartSysData.mTargetUUID.notNull())
        {
            LLViewerObject *target_objp = gObjectList.findObject(new_pssp->mPartSysData.mTargetUUID);
            new_pssp->setTargetObject(target_objp);
        }
        return new_pssp;
    }
    else
    {
        if (LLPartSysData::isNullPS(block_num))
        {
            return NULL;
        }

        F32 prev_max_age = pssp->mPartSysData.mMaxAge;
        F32 prev_start_age = pssp->mPartSysData.mStartAge;
        if (!pssp->mPartSysData.unpackBlock(block_num))
        {
            return NULL;
        }
        else if (pssp->mPartSysData.mMaxAge
                 && (prev_max_age != pssp->mPartSysData.mMaxAge || prev_start_age != pssp->mPartSysData.mStartAge))
        {
            // reusing existing pss, so reset time to allow particles to start again
            pssp->mLastUpdateTime = 0.f;
            pssp->mLastPartTime = 0.f;
        }

        if (pssp->mPartSysData.mTargetUUID.notNull())
        {
            LLViewerObject *target_objp = gObjectList.findObject(pssp->mPartSysData.mTargetUUID);
            pssp->setTargetObject(target_objp);
        }
        return pssp;
    }
}


LLPointer<LLViewerPartSourceScript> LLViewerPartSourceScript::unpackPSS(LLViewerObject *source_objp, LLPointer<LLViewerPartSourceScript> pssp, LLDataPacker &dp, bool legacy)
{
    if (!pssp)
    {
        LLPointer<LLViewerPartSourceScript> new_pssp = new LLViewerPartSourceScript(source_objp);
        if (legacy)
        {
            if (!new_pssp->mPartSysData.unpackLegacy(dp))
            {
                return NULL;
            }
        }
        else
        {
            if (!new_pssp->mPartSysData.unpack(dp))
            {
                return NULL;
            }
        }

        if (new_pssp->mPartSysData.mTargetUUID.notNull())
        {
            LLViewerObject *target_objp = gObjectList.findObject(new_pssp->mPartSysData.mTargetUUID);
            new_pssp->setTargetObject(target_objp);
        }

        return new_pssp;
    }
    else
    {
        if (legacy)
        {
            if (!pssp->mPartSysData.unpackLegacy(dp))
            {
                return NULL;
            }
        }
        else
        {
            if (!pssp->mPartSysData.unpack(dp))
            {
                return NULL;
            }
        }

        if (pssp->mPartSysData.mTargetUUID.notNull())
        {
            LLViewerObject *target_objp = gObjectList.findObject(pssp->mPartSysData.mTargetUUID);
            pssp->setTargetObject(target_objp);
        }
        return pssp;
    }
}


/* static */
LLPointer<LLViewerPartSourceScript> LLViewerPartSourceScript::createPSS(LLViewerObject *source_objp, const LLPartSysData& particle_parameters)
{
    LLPointer<LLViewerPartSourceScript> new_pssp = new LLViewerPartSourceScript(source_objp);

    new_pssp->mPartSysData = particle_parameters;

    if (new_pssp->mPartSysData.mTargetUUID.notNull())
    {
        LLViewerObject *target_objp = gObjectList.findObject(new_pssp->mPartSysData.mTargetUUID);
        new_pssp->setTargetObject(target_objp);
    }
    return new_pssp;
}


void LLViewerPartSourceScript::setImage(LLViewerTexture *imagep)
{
    mImagep = imagep;
}

void LLViewerPartSourceScript::setTargetObject(LLViewerObject *objp)
{
    mTargetObjectp = objp;
}





LLViewerPartSourceSpiral::LLViewerPartSourceSpiral(const LLVector3 &pos) :
    LLViewerPartSource(LL_PART_SOURCE_CHAT)
{
    mPosAgent = pos;
}

void LLViewerPartSourceSpiral::setDead()
{
    mIsDead = true;
    mSourceObjectp = NULL;
}


// CF-CUT(PARTICLES-GPU): LLViewerPartSourceSpiral::updatePart() (the particle callback) runs in the renderer
// (CrystalFrostParticles.compute).


void LLViewerPartSourceSpiral::update(const F32 dt)
{
    if (!mImagep)
    {
        mImagep = LLViewerFetchedTexture::sDefaultParticleImagep;
    }

    const F32 RATE = 0.025f;

    mLastUpdateTime += dt;

    F32 dt_update = mLastUpdateTime - mLastPartTime;
    F32 max_time = llmax(1.f, 10.f*RATE);
    dt_update = llmin(max_time, dt_update);

    if (dt_update > RATE)
    {
        mLastPartTime = mLastUpdateTime;
        // CF-CUT(PARTICLES-GPU): LLViewerPartSim::shouldAddPart() and the particle itself (LLViewerPart, addPart())
        // are the renderer's (CrystalFrostParticles.compute), on its own copy of this clock.
        if (!mSourceObjectp.isNull() && !mSourceObjectp->mDrawable.isNull())
        {
            mPosAgent = mSourceObjectp->getRenderPosition();
        }
    }
}

void LLViewerPartSourceSpiral::setSourceObject(LLViewerObject *objp)
{
    mSourceObjectp = objp;
}

void LLViewerPartSourceSpiral::setColor(const LLColor4 &color)
{
    mColor = color;
}





LLViewerPartSourceBeam::LLViewerPartSourceBeam() :
    LLViewerPartSource(LL_PART_SOURCE_BEAM)
{
}

LLViewerPartSourceBeam::~LLViewerPartSourceBeam()
{
}

void LLViewerPartSourceBeam::setDead()
{
    mIsDead = true;
    mSourceObjectp = NULL;
    mTargetObjectp = NULL;
}

void LLViewerPartSourceBeam::setColor(const LLColor4 &color)
{
    mColor = color;
}


// CF-CUT(PARTICLES-GPU): LLViewerPartSourceBeam::updatePart() (the particle callback) runs in the renderer
// (CrystalFrostParticles.compute).


void LLViewerPartSourceBeam::update(const F32 dt)
{
    const F32 RATE = 0.025f;

    mLastUpdateTime += dt;

    if (!mSourceObjectp.isNull() && !mSourceObjectp->mDrawable.isNull())
    {
        if (mSourceObjectp->isAvatar())
        {
            LLViewerObject *objp = mSourceObjectp;
            LLVOAvatar *avp = (LLVOAvatar *)objp;
            mPosAgent = avp->mWristLeftp->getWorldPosition();
        }
        else
        {
            mPosAgent = mSourceObjectp->getRenderPosition();
        }
    }

    if (!mTargetObjectp.isNull() && !mTargetObjectp->mDrawable.isNull())
    {
        mTargetPosAgent = mTargetObjectp->getRenderPosition();
    }
    else if (!mLKGTargetPosGlobal.isExactlyZero())
    {
        mTargetPosAgent = gAgent.getPosAgentFromGlobal(mLKGTargetPosGlobal);
    }

    F32 dt_update = mLastUpdateTime - mLastPartTime;
    F32 max_time = llmax(1.f, 10.f*RATE);
    dt_update = llmin(max_time, dt_update);

    if (dt_update > RATE)
    {
        mLastPartTime = mLastUpdateTime;
        // CF-CUT(PARTICLES-GPU): LLViewerPartSim::shouldAddPart() and the particle itself (LLViewerPart, addPart())
        // are the renderer's (CrystalFrostParticles.compute), on its own copy of this clock.
        if (!mImagep)
        {
            mImagep = LLViewerFetchedTexture::sDefaultParticleImagep;
        }
    }
}

void LLViewerPartSourceBeam::setSourceObject(LLViewerObject* objp)
{
    mSourceObjectp = objp;
}

void LLViewerPartSourceBeam::setTargetObject(LLViewerObject* objp)
{
    mTargetObjectp = objp;
}




LLViewerPartSourceChat::LLViewerPartSourceChat(const LLVector3 &pos) :
    LLViewerPartSource(LL_PART_SOURCE_SPIRAL)
{
    mPosAgent = pos;
}

void LLViewerPartSourceChat::setDead()
{
    mIsDead = true;
    mSourceObjectp = NULL;
}


// CF-CUT(PARTICLES-GPU): LLViewerPartSourceChat::updatePart() (the particle callback) runs in the renderer
// (CrystalFrostParticles.compute).


void LLViewerPartSourceChat::update(const F32 dt)
{
    if (!mImagep)
    {
        mImagep = LLViewerFetchedTexture::sDefaultParticleImagep;
    }


    const F32 RATE = 0.025f;

    mLastUpdateTime += dt;

    if (mLastUpdateTime > 2.f)
    {
        // Kill particle source because it has outlived its max age...
        setDead();
        return;
    }

    F32 dt_update = mLastUpdateTime - mLastPartTime;

    // Clamp us to generating at most one second's worth of particles on a frame.
    F32 max_time = llmax(1.f, 10.f*RATE);
    dt_update = llmin(max_time, dt_update);

    if (dt_update > RATE)
    {
        mLastPartTime = mLastUpdateTime;
        // CF-CUT(PARTICLES-GPU): LLViewerPartSim::shouldAddPart() and the particle itself (LLViewerPart, addPart())
        // are the renderer's (CrystalFrostParticles.compute), on its own copy of this clock.
        if (!mSourceObjectp.isNull() && !mSourceObjectp->mDrawable.isNull())
        {
            mPosAgent = mSourceObjectp->getRenderPosition();
        }
    }
}

void LLViewerPartSourceChat::setSourceObject(LLViewerObject *objp)
{
    mSourceObjectp = objp;
}

void LLViewerPartSourceChat::setColor(const LLColor4 &color)
{
    mColor = color;
}


