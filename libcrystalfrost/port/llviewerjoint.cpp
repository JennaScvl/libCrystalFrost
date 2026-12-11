/**
 * @file llviewerjoint.cpp
 * @brief Implementation of LLViewerJoint class
 *
 * $LicenseInfo:firstyear=2001&license=viewerlgpl$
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

//-----------------------------------------------------------------------------
// Header Files
//-----------------------------------------------------------------------------
#include "llviewerprecompiledheaders.h"

#include "llviewerjoint.h"

// CF-CUT(GL): #include "llgl.h"
// CF-CUT(GL): #include "llrender.h"
#include "llmath.h"
// CF-CUT(GL): #include "llglheaders.h"
#include "llvoavatar.h"
#include "pipeline.h"

static constexpr S32 MIN_PIXEL_AREA_3PASS_HAIR = 64*64;

//-----------------------------------------------------------------------------
// LLViewerJoint()
// Class Constructors
//-----------------------------------------------------------------------------
LLViewerJoint::LLViewerJoint() :
    LLAvatarJoint()
{ }

LLViewerJoint::LLViewerJoint(S32 joint_num) :
    LLAvatarJoint(joint_num)
{ }

LLViewerJoint::LLViewerJoint(const std::string &name, LLJoint *parent) :
    LLAvatarJoint(name, parent)
{ }

//-----------------------------------------------------------------------------
// ~LLViewerJoint()
// Class Destructor
//-----------------------------------------------------------------------------
LLViewerJoint::~LLViewerJoint()
{
}

//--------------------------------------------------------------------
// render()
//--------------------------------------------------------------------
// CF-CUT(GL): render() draws the joint's shapes with GL state (the three-pass hair/skirt path) and recurses into
//             the children that pass the LOD test. Unity draws the avatar; LLAvatarJoint::render() is pure
//             virtual, so the override stays and draws nothing.
U32 LLViewerJoint::render( F32 pixelArea, bool first_pass, bool is_dummy )
{
    return 0;
}

//--------------------------------------------------------------------
// drawShape()
//--------------------------------------------------------------------
U32 LLViewerJoint::drawShape( F32 pixelArea, bool first_pass, bool is_dummy )
{
    return 0;
}

// End
