/**
 * @file llhudobject.cpp
 * @brief LLHUDObject class implementation
 *
 * $LicenseInfo:firstyear=2002&license=viewerlgpl$
 * Second Life Viewer Source Code
 * Copyright (C) 2002-2010, Linden Research, Inc.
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

#include "llhudobject.h"
#include "llviewerobject.h"

// libcrystalfrost: the HUD effects whose particles the renderer draws (LLHUDEffectSpiral: beams, points, spheres,
// spirals, edits). The text, icons, name tags, look-at / point-at, blob, reset-skeleton and voice effects are not
// ported (CF-CUT / CF-PORT-NEXT below).
// CF-CUT(HUD): #include "llhudtext.h", "llhudicon.h", "llhudnametag.h" (world text and icons)
// CF-CUT(HUD): #include "llhudeffectbeam.h" (unused by the factory upstream too)
// CF-PORT-NEXT(LOOKAT): #include "llhudeffectblob.h", "llhudeffectlookat.h", "llhudeffectpointat.h",
//                       "llhudeffectresetskeleton.h"
// CF-CUT(AUDIO): #include "llvoicevisualizer.h"
#include "llhudeffecttrail.h"

#include "llagent.h"

// statics
std::list<LLPointer<LLHUDObject> > LLHUDObject::sHUDObjects;

struct hud_object_further_away
{
    bool operator()(const LLPointer<LLHUDObject>& lhs, const LLPointer<LLHUDObject>& rhs) const;
};


bool hud_object_further_away::operator()(const LLPointer<LLHUDObject>& lhs, const LLPointer<LLHUDObject>& rhs) const
{
    // <FS:minerjr> [FIRE-35019] Add LLHUDNameTag background to floating text and hover highlights
    // This overrides distance comparision if either of the objects is highlighted.
    // Get the FSHudTextUseHoverHighlight value from the saved settings and if it is enabled, then check if either object is highlighed	
    static LLCachedControl<bool> mbUseHoverHighlight(*LLControlGroup::getInstance("Global"), "FSHudTextUseHoverHighlight");
    if (mbUseHoverHighlight)
    {
        // If the left object is highlighted then return false to force it be closer to the screen.
        if (lhs->getIsHighlighted())
        {
            return false;
        }
        // Else if the right object is highlighted, then return true to force it to be closer to the screen.
        else if (rhs->getIsHighlighted())
        {
            return true;
        }
    }
    // Otherwise, neither object is heighlighted, so fall back to the normal distance comparison.
    // </FS:minerjr> [FIRE-35019] 
    return lhs->getDistance() > rhs->getDistance();
}


LLHUDObject::LLHUDObject(const U8 type) :
    mPositionGlobal(),
    mSourceObject(NULL),
    mTargetObject(NULL)
{
    mVisible = true;
    mType = type;
    mDead = false;
    // <FS:minerjr> [FIRE-35019] Add LLHUDNameTag background to floating text and hover highlights
    mbIsHighlighted = false; // Default is off 
    // </FS:minerjr> [FIRE-35019] 
}

LLHUDObject::~LLHUDObject()
{
}

void LLHUDObject::markDead()
{
    mVisible = false;
    mDead = true;
    mSourceObject = NULL;
    mTargetObject = NULL;
}

F32 LLHUDObject::getDistance() const
{
    return 0.f;
}

void LLHUDObject::setSourceObject(LLViewerObject* objectp)
{
    if (objectp == mSourceObject)
    {
        return;
    }

    mSourceObject = objectp;
}

void LLHUDObject::setTargetObject(LLViewerObject* objectp)
{
    if (objectp == mTargetObject)
    {
        return;
    }

    mTargetObject = objectp;
}

void LLHUDObject::setPositionGlobal(const LLVector3d &position_global)
{
    mPositionGlobal = position_global;
}

void LLHUDObject::setPositionAgent(const LLVector3 &position_agent)
{
    mPositionGlobal = gAgent.getPosGlobalFromAgent(position_agent);
}

// static
void LLHUDObject::cleanupHUDObjects()
{
    // CF-CUT(HUD): LLHUDIcon::cleanupDeadIcons();
    hud_object_list_t::iterator object_it;
    for (object_it = sHUDObjects.begin(); object_it != sHUDObjects.end(); ++object_it)
    {
        (*object_it)->markDead();
        if ((*object_it)->getNumRefs() > 1)
        {
            LL_INFOS() << "LLHUDObject " << (LLHUDObject *)(*object_it) << " type " << (S32)(*object_it)->getType() << " has " << (*object_it)->getNumRefs() << " refs!" << LL_ENDL;
        }
    }
    sHUDObjects.clear();
}

// static
LLHUDObject *LLHUDObject::addHUDObject(const U8 type)
{
    LLHUDObject *hud_objectp = NULL;

    switch (type)
    {
    // CF-CUT(HUD): LL_HUD_TEXT (LLHUDText), LL_HUD_ICON (LLHUDIcon), LL_HUD_NAME_TAG (LLHUDNameTag)
    default:
        LL_WARNS() << "Unknown type of hud object:" << (U32) type << LL_ENDL;
    }

    if (hud_objectp)
    {
        sHUDObjects.push_back(hud_objectp);
    }
    return hud_objectp;
}

LLHUDEffect *LLHUDObject::addHUDEffect(const U8 type)
{
    LLHUDEffect *hud_objectp = NULL;

    switch (type)
    {
    case LL_HUD_EFFECT_BEAM:
        hud_objectp = new LLHUDEffectSpiral(type);
        ((LLHUDEffectSpiral *)hud_objectp)->setDuration(0.7f);
        ((LLHUDEffectSpiral *)hud_objectp)->setVMag(0.f);
        ((LLHUDEffectSpiral *)hud_objectp)->setVOffset(0.f);
        ((LLHUDEffectSpiral *)hud_objectp)->setInitialRadius(0.1f);
        ((LLHUDEffectSpiral *)hud_objectp)->setFinalRadius(0.2f);
        ((LLHUDEffectSpiral *)hud_objectp)->setSpinRate(10.f);
        ((LLHUDEffectSpiral *)hud_objectp)->setFlickerRate(0.f);
        ((LLHUDEffectSpiral *)hud_objectp)->setScaleBase(0.05f);
        ((LLHUDEffectSpiral *)hud_objectp)->setScaleVar(0.02f);
        ((LLHUDEffectSpiral *)hud_objectp)->setColor(LLColor4U(255, 255, 255, 255));
        break;
    case LL_HUD_EFFECT_GLOW:
        // deprecated
        break;
    case LL_HUD_EFFECT_POINT:
        hud_objectp = new LLHUDEffectSpiral(type);
        ((LLHUDEffectSpiral *)hud_objectp)->setDuration(0.5f);
        ((LLHUDEffectSpiral *)hud_objectp)->setVMag(1.f);
        ((LLHUDEffectSpiral *)hud_objectp)->setVOffset(0.f);
        ((LLHUDEffectSpiral *)hud_objectp)->setInitialRadius(0.5f);
        ((LLHUDEffectSpiral *)hud_objectp)->setFinalRadius(1.f);
        ((LLHUDEffectSpiral *)hud_objectp)->setSpinRate(10.f);
        ((LLHUDEffectSpiral *)hud_objectp)->setFlickerRate(0.f);
        ((LLHUDEffectSpiral *)hud_objectp)->setScaleBase(0.1f);
        ((LLHUDEffectSpiral *)hud_objectp)->setScaleVar(0.1f);
        ((LLHUDEffectSpiral *)hud_objectp)->setColor(LLColor4U(255, 255, 255, 255));
        break;
    case LL_HUD_EFFECT_SPHERE:
        hud_objectp = new LLHUDEffectSpiral(type);
        ((LLHUDEffectSpiral *)hud_objectp)->setDuration(0.5f);
        ((LLHUDEffectSpiral *)hud_objectp)->setVMag(1.f);
        ((LLHUDEffectSpiral *)hud_objectp)->setVOffset(0.f);
        ((LLHUDEffectSpiral *)hud_objectp)->setInitialRadius(0.5f);
        ((LLHUDEffectSpiral *)hud_objectp)->setFinalRadius(0.5f);
        ((LLHUDEffectSpiral *)hud_objectp)->setSpinRate(20.f);
        ((LLHUDEffectSpiral *)hud_objectp)->setFlickerRate(0.f);
        ((LLHUDEffectSpiral *)hud_objectp)->setScaleBase(0.1f);
        ((LLHUDEffectSpiral *)hud_objectp)->setScaleVar(0.1f);
        ((LLHUDEffectSpiral *)hud_objectp)->setColor(LLColor4U(255, 255, 255, 255));
        break;
    case LL_HUD_EFFECT_SPIRAL:
        hud_objectp = new LLHUDEffectSpiral(type);
        ((LLHUDEffectSpiral *)hud_objectp)->setDuration(2.f);
        ((LLHUDEffectSpiral *)hud_objectp)->setVMag(-2.f);
        ((LLHUDEffectSpiral *)hud_objectp)->setVOffset(0.5f);
        ((LLHUDEffectSpiral *)hud_objectp)->setInitialRadius(1.f);
        ((LLHUDEffectSpiral *)hud_objectp)->setFinalRadius(0.5f);
        ((LLHUDEffectSpiral *)hud_objectp)->setSpinRate(10.f);
        ((LLHUDEffectSpiral *)hud_objectp)->setFlickerRate(20.f);
        ((LLHUDEffectSpiral *)hud_objectp)->setScaleBase(0.02f);
        ((LLHUDEffectSpiral *)hud_objectp)->setScaleVar(0.02f);
        ((LLHUDEffectSpiral *)hud_objectp)->setColor(LLColor4U(255, 255, 255, 255));
        break;
    case LL_HUD_EFFECT_EDIT:
        hud_objectp = new LLHUDEffectSpiral(type);
        ((LLHUDEffectSpiral *)hud_objectp)->setDuration(2.f);
        ((LLHUDEffectSpiral *)hud_objectp)->setVMag(2.f);
        ((LLHUDEffectSpiral *)hud_objectp)->setVOffset(-1.f);
        ((LLHUDEffectSpiral *)hud_objectp)->setInitialRadius(1.5f);
        ((LLHUDEffectSpiral *)hud_objectp)->setFinalRadius(1.f);
        ((LLHUDEffectSpiral *)hud_objectp)->setSpinRate(4.f);
        ((LLHUDEffectSpiral *)hud_objectp)->setFlickerRate(200.f);
        ((LLHUDEffectSpiral *)hud_objectp)->setScaleBase(0.1f);
        ((LLHUDEffectSpiral *)hud_objectp)->setScaleVar(0.1f);
        ((LLHUDEffectSpiral *)hud_objectp)->setColor(LLColor4U(255, 255, 255, 255));
        break;
    // CF-PORT-NEXT(LOOKAT): case LL_HUD_EFFECT_LOOKAT: new LLHUDEffectLookAt(type)
    // CF-CUT(AUDIO): case LL_HUD_EFFECT_VOICE_VISUALIZER: new LLVoiceVisualizer(type)
    // CF-PORT-NEXT(LOOKAT): case LL_HUD_EFFECT_POINTAT: new LLHUDEffectPointAt(type)
    // CF-PORT-NEXT(LOOKAT): case LL_HUD_EFFECT_BLOB: new LLHUDEffectBlob(type)
    // CF-PORT-NEXT(HUDEFFECTS): case LL_HUD_EFFECT_RESET_SKELETON: new LLHUDEffectResetSkeleton(type)
    case LL_HUD_EFFECT_LOOKAT:
    case LL_HUD_EFFECT_POINTAT:
    case LL_HUD_EFFECT_VOICE_VISUALIZER:
    case LL_HUD_EFFECT_BLOB:
    case LL_HUD_EFFECT_RESET_SKELETON:
        // Known types not ported yet: every avatar sends look-at/point-at constantly,
        // so drop them quietly instead of warning per packet.
        break;
    default:
        LL_WARNS() << "Unknown type of hud effect:" << (U32) type << LL_ENDL;
    }

    if (hud_objectp)
    {
        sHUDObjects.push_back(hud_objectp);
    }
    return hud_objectp;
}

static LLTrace::BlockTimerStatHandle FTM_HUD_UPDATE("Update Hud");

// static
void LLHUDObject::updateAll()
{
    LL_RECORD_BLOCK_TIME(FTM_HUD_UPDATE);
    // CF-CUT(HUD): LLHUDText::updateAll(); LLHUDIcon::updateAll(); LLHUDNameTag::updateAll();
    sortObjects();
}

// static
void LLHUDObject::renderAll()
{
    // CF-CUT(GL): LLGLSUIDefault, gUIProgram, gGL.color4f, LLGLDepthTest, LLVertexBuffer::unbind(). libcrystalfrost: no
    // HUD object draws anything here; render() is where an effect's life ends (LLHUDEffectSpiral::render()), so the
    // loop runs every display frame as Firestorm's does.
    LLHUDObject *hud_objp;

    hud_object_list_t::iterator object_it;
    for (object_it = sHUDObjects.begin(); object_it != sHUDObjects.end(); )
    {
        hud_object_list_t::iterator cur_it = object_it++;
        hud_objp = (*cur_it);
        if (hud_objp->getNumRefs() == 1)
        {
            sHUDObjects.erase(cur_it);
        }
        else if (hud_objp->isVisible())
        {
            hud_objp->render();
        }
    }
}

// CF-CUT(GL): renderAllForTimer(), reshapeAll() (LLHUDText / LLHUDNameTag)

// static
void LLHUDObject::sortObjects()
{
    sHUDObjects.sort(hud_object_further_away());
}
