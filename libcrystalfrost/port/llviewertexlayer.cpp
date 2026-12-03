/**
 * @file llviewertexlayer.cpp
 * @brief Viewer texture layer. Used for avatars.
 *
 * $LicenseInfo:firstyear=2012&license=viewerlgpl$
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

#include "llviewertexlayer.h"

#include "llagent.h"
#include "llviewerregion.h"
#include "llvoavatarself.h"
#include "pipeline.h"
#include "llviewercontrol.h"

#include "llsdutil.h"


//-----------------------------------------------------------------------------
// LLViewerTexLayerSetBuffer
// The composite image that a LLViewerTexLayerSet writes to.  Each LLViewerTexLayerSet has one.
//-----------------------------------------------------------------------------

// static
S32 LLViewerTexLayerSetBuffer::sGLByteCount = 0;

LLViewerTexLayerSetBuffer::LLViewerTexLayerSetBuffer(LLTexLayerSet* const owner,
                                         S32 width, S32 height) :
    // ORDER_LAST => must render these after the hints are created.
    LLTexLayerSetBuffer(owner),
    LLViewerTexture(false),
    // <FS:Ansariel> [Legacy Bake]
    mUploadPending(false), // Not used for any logic here, just to sync sending of updates
    mNeedsUpload(false),
    mNumLowresUploads(0),
    mUploadFailCount(0),
    // </FS:Ansariel> [Legacy Bake]
    mNeedsUpdate(true),
    mNumLowresUpdates(0)
{
    mFullWidth = width;
    mFullHeight = height;
    mComponents = 4;
    setTexelsPerImage();
    // <FS:Ansariel> [Legacy Bake]
    mNeedsUploadTimer.start();
    mNeedsUpdateTimer.start();
}

LLViewerTexLayerSetBuffer::~LLViewerTexLayerSetBuffer()
{
}

//virtual
S8 LLViewerTexLayerSetBuffer::getType() const
{
    return LLViewerTexture::INVALID_TEXTURE_TYPE + 1;
}

// static
void LLViewerTexLayerSetBuffer::dumpTotalByteCount()
{
    LL_INFOS() << "Composite System GL Buffers: " << (LLViewerTexLayerSetBuffer::sGLByteCount/1024) << "KB" << LL_ENDL;
}

void LLViewerTexLayerSetBuffer::requestUpdate()
{
    restartUpdateTimer();
    mNeedsUpdate = true;
    mNumLowresUpdates = 0;
    // <FS:Ansariel> [Legacy Bake]
    // If we're in the middle of uploading a baked texture, we don't care about it any more.
    // When it's downloaded, ignore it.
    mUploadID.setNull();
    // </FS:Ansariel> [Legacy Bake]
}

void LLViewerTexLayerSetBuffer::restartUpdateTimer()
{
    mNeedsUpdateTimer.reset();
    mNeedsUpdateTimer.start();
}


bool LLViewerTexLayerSetBuffer::isInitialized(void) const
{
    return false;
}


bool LLViewerTexLayerSetBuffer::requestUpdateImmediate()
{
    mNeedsUpdate = true;
    bool result = false;


    return result;
}


//-----------------------------------------------------------------------------
// LLViewerTexLayerSet
// An ordered set of texture layers that get composited into a single texture.
//-----------------------------------------------------------------------------

LLViewerTexLayerSet::LLViewerTexLayerSet(LLAvatarAppearance* const appearance) :
    LLTexLayerSet(appearance),
    mUpdatesEnabled( false )
{
}

// virtual
LLViewerTexLayerSet::~LLViewerTexLayerSet()
{
}

// Returns true if at least one packet of data has been received for each of the textures that this layerset depends on.
bool LLViewerTexLayerSet::isLocalTextureDataAvailable() const
{
    if (!mAvatarAppearance->isSelf()) return false;
    return getAvatar()->isLocalTextureDataAvailable(this);
}


// Returns true if all of the data for the textures that this layerset depends on have arrived.
bool LLViewerTexLayerSet::isLocalTextureDataFinal() const
{
    if (!mAvatarAppearance->isSelf()) return false;
    return getAvatar()->isLocalTextureDataFinal(this);
}

// virtual
void LLViewerTexLayerSet::requestUpdate()
{
    if( mUpdatesEnabled )
    {
        createComposite();
        getViewerComposite()->requestUpdate();
    }
}

void LLViewerTexLayerSet::updateComposite()
{
    createComposite();
    getViewerComposite()->requestUpdateImmediate();
}

// virtual
void LLViewerTexLayerSet::createComposite()
{
    if(!mComposite)
    {
        S32 width = mInfo->getWidth();
        S32 height = mInfo->getHeight();
        // Composite other avatars at reduced resolution
        if( !mAvatarAppearance->isSelf() )
        {
            LL_ERRS() << "composites should not be created for non-self avatars!" << LL_ENDL;
        }
        mComposite = new LLViewerTexLayerSetBuffer( this, width, height );
    }
}

void LLViewerTexLayerSet::setUpdatesEnabled( bool b )
{
    mUpdatesEnabled = b;
}

LLVOAvatarSelf* LLViewerTexLayerSet::getAvatar()
{
    return dynamic_cast<LLVOAvatarSelf*> (mAvatarAppearance);
}

const LLVOAvatarSelf* LLViewerTexLayerSet::getAvatar() const
{
    return dynamic_cast<const LLVOAvatarSelf*> (mAvatarAppearance);
}

LLViewerTexLayerSetBuffer* LLViewerTexLayerSet::getViewerComposite()
{
    return dynamic_cast<LLViewerTexLayerSetBuffer*> (getComposite());
}

const LLViewerTexLayerSetBuffer* LLViewerTexLayerSet::getViewerComposite() const
{
    return dynamic_cast<const LLViewerTexLayerSetBuffer*> (getComposite());
}




// <FS:Ansariel> [Legacy Bake]
//-----------------------------------------------------------------------------
// Legacy baking
//-----------------------------------------------------------------------------

void LLViewerTexLayerSetBuffer::requestUpload()
{
    conditionalRestartUploadTimer();
    mNeedsUpload = true;
    mNumLowresUploads = 0;
    mUploadPending = true;
}

void LLViewerTexLayerSetBuffer::conditionalRestartUploadTimer()
{
    // If we requested a new upload but haven't even uploaded
    // a low res version of our last upload request, then
    // keep the timer ticking instead of resetting it.
    if (mNeedsUpload && (mNumLowresUploads == 0))
    {
        mNeedsUploadTimer.unpause();
    }
    else
    {
        mNeedsUploadTimer.reset();
        mNeedsUploadTimer.start();
    }
}

void LLViewerTexLayerSetBuffer::cancelUpload()
{
    mNeedsUpload = false;
    mUploadPending = false;
    mNeedsUploadTimer.pause();
    mUploadRetryTimer.reset();
}

bool LLViewerTexLayerSetBuffer::uploadPending() const
{
    return mUploadPending;
}

bool LLViewerTexLayerSetBuffer::uploadNeeded() const
{
    return mNeedsUpload;
}

bool LLViewerTexLayerSetBuffer::uploadInProgress() const
{
    return !mUploadID.isNull();
}


void LLViewerTexLayerSet::requestUpload()
{
    createComposite();
    getViewerComposite()->requestUpload();
}

void LLViewerTexLayerSet::cancelUpload()
{
    if(mComposite)
    {
        getViewerComposite()->cancelUpload();
    }
}
// </FS:Ansariel> [Legacy Bake]



