/**
 * @file llviewerpartsim.cpp
 * @brief LLViewerPart class implementation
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

// libcrystalfrost: Firestorm's llviewerpartsim.cpp, the particle sources' half. The particles (LLViewerPart),
// their groups (LLViewerPartGroup) and the counts and throttles that depend on them are the renderer's
// (CF-CUT(PARTICLES-GPU) below); the sources stay here, run in Firestorm's order, and client/cf_particles.cpp hands
// them to the renderer each frame.

#include "llviewerprecompiledheaders.h"

#include "llviewerpartsim.h"

#include "llviewercontrol.h"

#include "llagent.h"
#include "llviewercamera.h"
#include "llviewerobjectlist.h"
#include "llviewerpartsource.h"
#include "llviewerregion.h"
// CF-CUT(PARTICLES-GPU): #include "llvopartgroup.h"
#include "llworld.h"
#include "llmutelist.h"
#include "pipeline.h"
// CF-CUT(PARTICLES-GPU): #include "llspatialpartition.h"
#include "llvoavatarself.h"
#include "llvovolume.h"

// CF-CUT(PARTICLES-GPU): PART_SIM_BOX_SIDE, calc_desired_size(), LLViewerPart, LLViewerPartGroup,
// LLViewerPartSim::checkParticleCount() and the particle count statics and constants.

//static
S32 LLViewerPartSim::sMaxParticleCount = 0;

LLViewerPartSim::LLViewerPartSim()
{
    sMaxParticleCount = llmin(gSavedSettings.getS32("RenderMaxPartCount"), LL_MAX_PARTICLE_COUNT);
    static U32 id_seed = 0;
    mID = ++id_seed;
}

//enable/disable particle system
void LLViewerPartSim::enable(bool enabled)
{
    if(!enabled && sMaxParticleCount > 0)
    {
        sMaxParticleCount = 0; //disable
    }
    else if(enabled && sMaxParticleCount < 1)
    {
        sMaxParticleCount = llmin(gSavedSettings.getS32("RenderMaxPartCount"), LL_MAX_PARTICLE_COUNT);
    }

    return;
}

void LLViewerPartSim::destroyClass()
{
    // CF-CUT(PARTICLES-GPU): Kill all of the groups (and particles)

    // Kill all of the sources
    mViewerPartSources.clear();
}

// CF-CUT(PARTICLES-GPU): shouldAddPart(), addPart(), put(), createViewerPartGroup()

void LLViewerPartSim::shift(const LLVector3 &offset)
{
    S32 i;
    S32 count;

    count = (S32) mViewerPartSources.size();
    for (i = 0; i < count; i++)
    {
        mViewerPartSources[i]->mPosAgent += offset;
        mViewerPartSources[i]->mTargetPosAgent += offset;
        mViewerPartSources[i]->mLastUpdatePosAgent += offset;
    }

    // CF-CUT(PARTICLES-GPU): mViewerPartGroups[i]->shift(offset) for each group; the renderer moves its particles
    mRendererChanges.shift += offset;
}

static LLTrace::BlockTimerStatHandle FTM_SIMULATE_PARTICLES("Simulate Particles");

void LLViewerPartSim::updateSimulation()
{
    static LLFrameTimer update_timer;

    const F32 dt = llmin(update_timer.getElapsedTimeAndResetF32(), 0.1f);

    // <FS:LO> Dont suspend partical processing while particles are hidden, just skip over drawing them
    /*if (!(gPipeline.hasRenderType(LLPipeline::RENDER_TYPE_PARTICLES)))
    {
        return;
    }*/
    // </FS:LO>

    LL_RECORD_BLOCK_TIME(FTM_SIMULATE_PARTICLES);

    // Start at a random particle system so the same
    // particle system doesn't always get first pick at the
    // particles.  Theoretically we'd want to do this in distance
    // order or something, but sorting particle sources will be a big
    // pain.
    S32 i;
    S32 count = (S32) mViewerPartSources.size();
    S32 start = (S32)ll_frand((F32)count);
    S32 dir = 1;
    S32 deldir = 0;
    if (ll_frand() > 0.5f)
    {
        dir = -1;
        deldir = -1;
    }

    S32 num_updates = 0;
    for (i = start; num_updates < count;)
    {
        if (i >= count)
        {
            i = 0;
        }
        if (i < 0)
        {
            i = count - 1;
        }

        if (!mViewerPartSources[i]->isDead())
        {
            bool upd = true;
            LLViewerObject* vobj = mViewerPartSources[i]->mSourceObjectp;

            if (vobj && vobj->isAvatar() && ((LLVOAvatar*)vobj)->isInMuteList())
            {
                upd = false;
            }

            if(vobj && vobj->isOwnerInMuteList(mViewerPartSources[i]->getOwnerUUID()))
            {
                upd = false;
            }

            if (upd && vobj && (vobj->getPCode() == LL_PCODE_VOLUME))
            {
                if(vobj->getAvatar() && vobj->getAvatar()->isTooComplex() && vobj->getAvatar()->isTooSlow())
                {
                    upd = false;
                }

                LLVOVolume* vvo = (LLVOVolume *)vobj;
                if (!LLPipeline::sRenderAttachedParticles && vvo && vvo->isAttachment())
                {
                    upd = false;
                }
            }

            mViewerPartSources[i]->mUpdated = upd;     // libcrystalfrost: the renderer emits only while this holds
            if (upd)
            {
                mViewerPartSources[i]->update(dt);
            }
        }

        if (mViewerPartSources[i]->isDead())
        {
            mViewerPartSources.erase(mViewerPartSources.begin() + i);
            count--;
            i+=deldir;
        }
        else
        {
             i += dir;
        }
        num_updates++;
    }

    // CF-CUT(PARTICLES-GPU): the particle groups' update (LLViewerPartGroup::updateParticles(), every 8th frame for
    // groups out of view), the adaptive rate (sParticleAdaptiveRate, every 16th frame) and updatePartBurstRate(): the
    // renderer runs them on its particles every rendered frame (CrystalFrostParticles.compute).

    //LL_INFOS() << "Particles: " << sParticleCount << " Adaptive Rate: " << sParticleAdaptiveRate << LL_ENDL;
}

// CF-CUT(PARTICLES-GPU): updatePartBurstRate()

void LLViewerPartSim::addPartSource(LLPointer<LLViewerPartSource> sourcep)
{
    if (!sourcep)
    {
        LL_WARNS() << "Null part source!" << LL_ENDL;
        return;
    }
    sourcep->setStart() ;
    mViewerPartSources.push_back(sourcep);
}

void LLViewerPartSim::removeLastCreatedSource()
{
    mViewerPartSources.pop_back();
}

void LLViewerPartSim::cleanupRegion(LLViewerRegion *regionp)
{
    // CF-CUT(PARTICLES-GPU): the region's particle groups are deleted; the renderer drops the particles in its bounds
    if (regionp)
    {
        LLVector3 origin = regionp->getOriginAgent();
        F32 width = regionp->getWidth();
        mRendererChanges.clearedRegions.push_back(regionp);
        mRendererChanges.clearedRegionBounds.emplace_back(origin, origin + LLVector3(width, width, 0.f));
    }
}

void LLViewerPartSim::clearParticlesByID(const U32 system_id)
{
    // CF-CUT(PARTICLES-GPU): (*g)->removeParticlesByID(system_id) for each group; the renderer kills the source's particles
    mRendererChanges.killedSources.push_back(system_id);
    for (source_list_t::iterator i = mViewerPartSources.begin(); i != mViewerPartSources.end(); ++i)
    {
        if ((*i)->getID() == system_id)
        {
            (*i)->setDead();
            break;
        }
    }

}

void LLViewerPartSim::clearParticlesByOwnerID(const LLUUID& task_id)
{
    for (source_list_t::iterator iter = mViewerPartSources.begin(); iter != mViewerPartSources.end(); ++iter)
    {
        if ((*iter)->getOwnerUUID() == task_id)
        {
            clearParticlesByID((*iter)->getID());
        }
    }
}

// libcrystalfrost
LLViewerPartSim::RendererChanges LLViewerPartSim::takeRendererChanges()
{
    RendererChanges changes = std::move(mRendererChanges);
    mRendererChanges = RendererChanges();
    return changes;
}
