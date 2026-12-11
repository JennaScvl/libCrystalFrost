/**
 * @file llviewerpartsim.h
 * @brief LLViewerPart class header file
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

#ifndef LL_LLVIEWERPARTSIM_H
#define LL_LLVIEWERPARTSIM_H

#include <utility>
#include <vector>

#include "llframetimer.h"
#include "llsingleton.h"
#include "llpointer.h"
#include "llpartdata.h"
#include "llviewerpartsource.h"

class LLViewerTexture;
class LLViewerPart;
class LLViewerRegion;
class LLVOPartGroup;

// libcrystalfrost: the renderer's GPU simulation takes far more particles than Firestorm's 8192 (the user's choice,
// 2026-11-23): RenderMaxPartCount goes up to this. Firestorm's throttles are unchanged.
#define LL_MAX_PARTICLE_COUNT 1048576

typedef void (*LLVPCallback)(LLViewerPart &part, const F32 dt);

// CF-CUT(PARTICLES-GPU): LLViewerPart (a particle) and LLViewerPartGroup (the spatial groups that update, cull and
// draw them, with LLVOPartGroup) live in the renderer: the Firestorm shader package's CrystalFrostParticles.compute
// simulates them every rendered frame on the GPU, from the sources client/cf_particles.cpp hands it.

class LLViewerPartSim : public LLSingleton<LLViewerPartSim>
{
    LLSINGLETON(LLViewerPartSim);
public:
    void destroyClass();

    typedef std::vector<LLPointer<LLViewerPartSource> > source_list_t;

    void enable(bool enabled);

    void shift(const LLVector3 &offset);

    void updateSimulation();

    void addPartSource(LLPointer<LLViewerPartSource> sourcep);

    void cleanupRegion(LLViewerRegion *regionp);

    // CF-CUT(PARTICLES-GPU): shouldAddPart(), maxRate(), getRefRate(), getBurstRate(), addPart(), updatePartBurstRate(),
    // aboveParticleLimit() and the particle counts (sParticleCount, sParticleAdaptiveRate, sParticleBurstRate,
    // MAX_PART_COUNT, the PART_THROTTLE_* / PART_ADAPT_* constants, checkParticleCount()) belong to the particles, which
    // the renderer simulates (CrystalFrostParticles.compute keeps them, verbatim, on the GPU).
    void clearParticlesByID(const U32 system_id);
    void clearParticlesByOwnerID(const LLUUID& task_id);
    void removeLastCreatedSource();

    const source_list_t* getParticleSystemList() const { return &mViewerPartSources; }

    static void setMaxPartCount(const S32 max_parts)    { sMaxParticleCount = max_parts; }
    static S32  getMaxPartCount()                       { return sMaxParticleCount; }

    U32 mID;

    // libcrystalfrost: what the renderer's particles need from the calls above besides the sources (client/cf_particles.cpp
    // takes them each frame): the shift() offsets, the regions cleanupRegion() emptied (their particle groups deleted),
    // and the sources clearParticlesByID() killed with their particles.
    struct RendererChanges
    {
        LLVector3                   shift;
        std::vector<LLViewerRegion*> clearedRegions;     // only compared, never dereferenced after the frame
        std::vector<std::pair<LLVector3, LLVector3>> clearedRegionBounds;   // agent space, at the time of clearing
        std::vector<U32>            killedSources;
    };
    RendererChanges takeRendererChanges();

protected:
    // CF-CUT(PARTICLES-GPU): createViewerPartGroup(), put(), mViewerPartGroups (the particle groups)
    source_list_t mViewerPartSources;
    LLFrameTimer mSimulationTimer;

    static S32 sMaxParticleCount;

    RendererChanges mRendererChanges;   // libcrystalfrost
};

#endif // LL_LLVIEWERPARTSIM_H
