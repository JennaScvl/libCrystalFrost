/*
 * libcrystalfrost - the build tools' manipulators' model: the channel "manip" (port/cf_manip_model.h).
 *
 * Everything here runs on the library's thread.
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#include "llviewerprecompiledheaders.h"

#include "cf_manip_model.h"

#include "cf_select_rect.h"
#include "cf_ui_model.h"

#include "llagent.h"
#include "llagentcamera.h"
#include "llbbox.h"
#include "lldrawable.h"
#include "llmanip.h"
#include "llresmgr.h"
#include "llsdserialize.h"
#include "llsdutil_math.h"
#include "llselectmgr.h"
#include "lltoolcomp.h"
#include "lltoolmgr.h"
#include "lltrans.h"
#include "llui.h"
#include "lluicolortable.h"
#include "llviewercontrol.h"
#include "llviewerobject.h"
#include "llviewerregion.h"
#include "llvoavatarself.h"
#include "llworld.h"
#include "xform.h"

#include <sstream>
#include <string>

namespace cf
{
namespace manip
{
namespace
{
    const std::string CHANNEL = "manip";

    std::string sLastState;     // the last "state" sent, serialized (sent again only when it changed)

    // The settings the C# manipulators read (llmanip*.cpp gSavedSettings / LLCachedControl).
    const char* const BOOL_SETTINGS[] = {
        "SnapEnabled", "GridSubUnit", "SnapToMouseCursor", "FSBuildPrefs_EditTextShadowing",
        "ScaleUniform", "ScaleShowAxes", "ScaleStretchTextures", "EditLinkedParts",
    };
    const char* const F32_SETTINGS[] = {
        "GridOpacity", "GridDrawSize", "FSBuildPrefs_EditHandleScaling",
        "GridResolution",  // llmanipscale.cpp renderSnapGuides()
    };
    const char* const S32_SETTINGS[] = {
        "GridSubdivision",
    };
    // llmanip.cpp getUserEditColor() / setupSnapGuideRenderPass(), and what llmaniprotate / llmanipscale read
    const char* const COLORS[] = {
        "BuildToolsXAxisColor", "BuildToolsYAxisColor", "BuildToolsZAxisColor", "BuildToolsTextBackgroundColor",
        "GridlineColor", "GridlineBGColor", "GridlineShadowColor",
    };
    // llmaniptranslate.cpp renderSnapGuides(); llmaniprotate.cpp / llmanipscale.cpp read their own
    const char* const STRINGS[] = {
        "manip_hint1", "manip_hint2", "Direction_Forward", "Direction_Left", "Direction_Right", "Direction_Back",
        "Direction_North", "Direction_South", "Direction_West", "Direction_East", "Direction_Up", "Direction_Down",
    };

    LLSD sdColor(const LLColor4& c)
    {
        LLSD out = LLSD::emptyArray();
        out.append(c.mV[VRED]);
        out.append(c.mV[VGREEN]);
        out.append(c.mV[VBLUE]);
        out.append(c.mV[VALPHA]);
        return out;
    }

    LLSD sdBBox(const LLBBox& box)
    {
        LLSD out = LLSD::emptyMap();
        out["center"] = ll_sd_from_vector3(box.getCenterAgent());
        out["extent"] = ll_sd_from_vector3(box.getExtentLocal());
        out["rotation"] = ll_sd_from_quaternion(box.getRotation());
        out["min"] = ll_sd_from_vector3(box.getMinLocal());
        out["max"] = ll_sd_from_vector3(box.getMaxLocal());
        out["position"] = ll_sd_from_vector3(box.getPositionAgent());
        return out;
    }

    LLSD settingsOf()
    {
        LLSD out = LLSD::emptyMap();
        for (const char* name : BOOL_SETTINGS)
        {
            if (gSavedSettings.controlExists(name))
            {
                out[name] = gSavedSettings.getBOOL(name);
            }
        }
        for (const char* name : F32_SETTINGS)
        {
            if (gSavedSettings.controlExists(name))
            {
                out[name] = gSavedSettings.getF32(name);
            }
        }
        for (const char* name : S32_SETTINGS)
        {
            if (gSavedSettings.controlExists(name))
            {
                out[name] = gSavedSettings.getS32(name);
            }
        }
        return out;
    }

    LLSD colorsOf()
    {
        LLSD out = LLSD::emptyMap();
        for (const char* name : COLORS)
        {
            out[name] = sdColor(LLUIColorTable::instance().getColor(name));
        }
        return out;
    }

    LLSD stringsOf()
    {
        LLSD out = LLSD::emptyMap();
        for (const char* name : STRINGS)
        {
            out[name] = LLTrans::getString(name);
        }
        return out;
    }

    // llmaniptranslate.cpp LLManipTranslate::canAffectSelection(), verbatim
    bool canMove(LLObjectSelection* selection)
    {
        bool can_move = selection->getObjectCount() != 0;
        if (can_move)
        {
            struct f : public LLSelectedObjectFunctor
            {
                virtual bool apply(LLViewerObject* objectp)
                {
                    LLViewerObject *root_object = (objectp == NULL) ? NULL : objectp->getRootEdit();
                    return objectp->permMove() && !objectp->isPermanentEnforced() &&
                        ((root_object == NULL) || !root_object->isPermanentEnforced()) &&
                        (objectp->permModify() || !gSavedSettings.getBOOL("EditLinkedParts"));
                }
            } func;
            can_move = selection->applyToObjects(&func);
        }
        return can_move;
    }

    // libcrystalfrost: the manipulators' tools (the renderer picks among them with its own keys)
    bool isManipTool(LLTool* tool)
    {
        return tool == LLToolCompTranslate::getInstance() || tool == LLToolCompRotate::getInstance()
            || tool == LLToolCompScale::getInstance();
    }

    // llviewerwindow.cpp LLViewerWindow::renderSelections(): which manipulator draws, if any.
    // libcrystalfrost: the renderer owns the tools and applies the keyboard override on its own frame
    // (unity/Runtime/Tools/LLToolMgr.cs), so the state is sent while any manipulator tool can be current (the base is
    // one, or the current one is); which tools may draw handles goes with it ("handles").
    std::string drawnTool(bool& guidelines_only, LLSD& handles)
    {
        guidelines_only = false;
        LLTool* tool = LLToolMgr::getInstance()->getCurrentTool();
        if (!isManipTool(tool) && isManipTool(LLToolMgr::getInstance()->getBaseTool()))
        {
            tool = LLToolMgr::getInstance()->getBaseTool();
        }
        std::string name;
        LLToolComposite* comp = nullptr;
        if (tool == LLToolCompTranslate::getInstance())
        {
            name = "translate";
            comp = LLToolCompTranslate::getInstance();
        }
        else if (tool == LLToolCompRotate::getInstance())
        {
            name = "rotate";
            comp = LLToolCompRotate::getInstance();
        }
        else if (tool == LLToolCompScale::getInstance())
        {
            name = "scale";
            comp = LLToolCompScale::getInstance();
        }
        if (name.empty() || LLSelectMgr::getInstance()->getSelection()->isEmpty())
        {
            return std::string();
        }
        bool all_selected_objects_move;
        bool all_selected_objects_modify;
        LLSelectMgr::getInstance()->selectGetEditMoveLinksetPermissions(all_selected_objects_move, all_selected_objects_modify);
        // libcrystalfrost: each manipulator's rule below, for the renderer's pick
        const bool movable = all_selected_objects_move || LLSelectMgr::getInstance()->isMovableAvatarSelected();
        handles["translate"] = movable;
        handles["rotate"] = movable;
        handles["scale"] = all_selected_objects_modify;
        bool draw_handles = true;
        if (tool == LLToolCompTranslate::getInstance() && !all_selected_objects_move && !LLSelectMgr::getInstance()->isMovableAvatarSelected())
        {
            draw_handles = false;
        }
        if (tool == LLToolCompRotate::getInstance() && !all_selected_objects_move && !LLSelectMgr::getInstance()->isMovableAvatarSelected())
        {
            draw_handles = false;
        }
        if ( !all_selected_objects_modify && tool == LLToolCompScale::getInstance() )
        {
            draw_handles = false;
        }
        if (!draw_handles && !handles["translate"].asBoolean() && !handles["rotate"].asBoolean()
            && !handles["scale"].asBoolean())
        {
            return std::string();
        }
        // LLToolCompTranslate::render() (and Scale's, Rotate's): mCur->render(), plus mManip->renderGuidelines() when
        // mCur != mManip; the composite's current tool is its manipulator unless it is selecting (rect select)
        guidelines_only = comp->isSelecting();
        return name;
    }

    LLSD stateOf()
    {
        LLSD s = LLSD::emptyMap();
        bool guidelines_only = false;
        LLSD handles = LLSD::emptyMap();
        const std::string tool = drawnTool(guidelines_only, handles);
        s["tool"] = tool;
        s["handles"] = handles;
        if (tool.empty())
        {
            return s;
        }
        LLSelectMgr* mgr = LLSelectMgr::getInstance();
        // LLManip::handleSelect(): mObjectSelection = LLSelectMgr::getEditSelection()
        LLObjectSelectionHandle selection = mgr->getEditSelection();
        s["guidelines_only"] = guidelines_only;
        s["select_type"] = (S32)selection->getSelectType();
        s["hud_zoom"] = gAgentCamera.mHUDCurZoom;
        s["count"] = selection->getObjectCount();
        s["root_count"] = selection->getRootObjectCount();
        s["is_attachment"] = selection->isAttachment();
        s["no_individual"] = mgr->selectGetNoIndividual();
        s["can_move"] = canMove(selection);
        s["pivot"] = ll_sd_from_vector3(pivotPoint(selection));
        s["saved_pivot"] = ll_sd_from_vector3(mgr->getSavedBBoxOfSelection().getCenterAgent());
        s["bbox"] = sdBBox(mgr->getBBoxOfSelection());
        s["saved_bbox"] = sdBBox(mgr->getSavedBBoxOfSelection());

        LLSelectNode* first_node = selection->getFirstMoveableNode(true);
        LLViewerObject* first_moveable = selection->getFirstMoveableObject(true);
        if (first_node && first_node->getObject() && first_moveable)
        {
            LLSD first = LLSD::emptyMap();
            first["position"] = ll_sd_from_vector3(first_moveable->getPositionAgent());
            first["saved_position"] = ll_sd_from_vector3(gAgent.getPosAgentFromGlobal(first_node->mSavedPositionGlobal));
            s["first_moveable"] = first;
        }
        const bool children_ok = true;
        LLViewerObject* root = selection->getFirstRootObject(children_ok);
        if (root)
        {
            s["root_position_edit"] = ll_sd_from_vector3(root->getPositionEdit());
            if (root->getRegion())
            {
                s["region_width"] = root->getRegion()->getWidth();
            }
        }

        LLVector3 grid_origin;
        LLQuaternion grid_rotation;
        LLVector3 grid_scale;
        mgr->getGrid(grid_origin, grid_rotation, grid_scale);
        LLVector3 snap_origin;
        LLQuaternion snap_rotation;
        LLVector3 snap_scale;
        mgr->getGrid(snap_origin, snap_rotation, snap_scale, true);
        LLSD grid = LLSD::emptyMap();
        grid["origin"] = ll_sd_from_vector3(grid_origin);
        grid["rotation"] = ll_sd_from_quaternion(grid_rotation);
        grid["scale"] = ll_sd_from_vector3(grid_scale);
        grid["snap_origin"] = ll_sd_from_vector3(snap_origin);
        grid["snap_rotation"] = ll_sd_from_quaternion(snap_rotation);
        grid["scale_snap"] = ll_sd_from_vector3(snap_scale);
        grid["mode"] = (S32)mgr->getGridMode();
        s["grid"] = grid;

        s["agent_position"] = ll_sd_from_vector3(gAgent.getPositionAgent());
        // llmaniptranslate.cpp handleHover(): LimitDragDistance (<FS:CR> Aurora Sim cap)
        if (gSavedSettings.getBOOL("LimitDragDistance"))
        {
            F32 max_drag_distance = gSavedSettings.getF32("MaxDragDistance");
            if (max_drag_distance > LLWorld::getInstance()->getMaxDragDistance())
                max_drag_distance = LLWorld::getInstance()->getMaxDragDistance();
            s["max_drag"] = max_drag_distance;
        }
        else
        {
            s["max_drag"] = -1.f;
        }
        // renderTranslationHandles(): LimitSelectDistance
        s["max_select"] = gSavedSettings.getBOOL("LimitSelectDistance") ? gSavedSettings.getF32("MaxSelectDistance") : -1.f;

        s["settings"] = settingsOf();
        s["colors"] = colorsOf();
        s["strings"] = stringsOf();
        s["decimal_point"] = std::string(1, LLResMgr::getInstance()->getDecimalPoint());
        s["rotate"] = rotateState();
        s["scale"] = scaleState();
        return s;
    }

    void flush()
    {
        LLSD s = stateOf();
        std::ostringstream text;
        LLSDSerialize::toNotation(s, text);
        if (text.str() == sLastState)
        {
            return;
        }
        sLastState = text.str();
        s["kind"] = "state";
        cf::uimodel::publish(CHANNEL, s);
    }

    LLVector3 vec3(const LLSD& sd)
    {
        return LLVector3((F32)sd[0].asReal(), (F32)sd[1].asReal(), (F32)sd[2].asReal());
    }

    // ---- translate ---------------------------------------------------------------------------------------------

    // LLManipTranslate::handleMouseDownOnPart(): what it does to the selection
    void beginTranslate()
    {
        LLSelectMgr::getInstance()->enableSilhouette(false);

        // we just started a drag, so save initial object positions
        LLSelectMgr::getInstance()->saveSelectedObjectTransform(SELECT_ACTION_TYPE_MOVE);

        LLSelectMgr::getInstance()->updateSelectionCenter();
    }

    // LLManipTranslate::handleHover(): the object loop, verbatim from "for (LLObjectSelection::iterator iter" to
    // dialog_refresh_all(). clamped_relative_move is the C# manipulator's (axis_magnitude * axis).
    void translate(const LLVector3& clamped_relative_move_in)
    {
        LLObjectSelectionHandle mObjectSelection = LLSelectMgr::getInstance()->getEditSelection();
        LLVector3d clamped_relative_move;
        clamped_relative_move.setVec(clamped_relative_move_in);
        LLVector3 clamped_relative_move_f = clamped_relative_move_in;

        for (LLObjectSelection::iterator iter = mObjectSelection->begin();
            iter != mObjectSelection->end(); iter++)
        {
            LLSelectNode* selectNode = *iter;
            LLViewerObject* object = selectNode->getObject();

            if (selectNode->mSelectedGLTFNode != -1)
            {
                // manipulating a GLTF node
                // CF-PORT-NEXT(GLTF-SCENE): LLViewerObject::moveGLTFNode is cut from the port
                //clamped_relative_move_f -= selectNode->mLastMoveLocal;
                //object->moveGLTFNode(selectNode->mSelectedGLTFNode, clamped_relative_move_f);
                //selectNode->mLastMoveLocal += clamped_relative_move_f;
            }
            else
            {
                // Only apply motion to root objects and objects selected
                // as "individual".
                if (!object->isRootEdit() && !selectNode->mIndividualSelection)
                {
                    continue;
                }

                if (!object->isRootEdit())
                {
                    // child objects should not update if parent is selected
                    LLViewerObject* editable_root = (LLViewerObject*)object->getParent();
                    if (editable_root->isSelected())
                    {
                        // we will be moved properly by our parent, so skip
                        continue;
                    }
                }

                LLViewerObject* root_object = (object == NULL) ? NULL : object->getRootEdit();
                if (object->permMove() && !object->isPermanentEnforced() &&
                    ((root_object == NULL) || !root_object->isPermanentEnforced()))
                {
                    // handle attachments in local space
                    if (object->isAttachment() && object->mDrawable.notNull())
                    {
                        LLXform* object_xform_parent = object->mDrawable->mXform.getParent();
                        if (object_xform_parent)
                        {
                            // calculate local version of relative move
                            LLQuaternion objWorldRotation = object_xform_parent->getWorldRotation();
                            objWorldRotation.transQuat();

                            LLVector3 old_position_local = object->getPosition();
                            LLVector3 new_position_local = selectNode->mSavedPositionLocal + (clamped_relative_move_f * objWorldRotation);

                            //RN: I forget, but we need to do this because of snapping which doesn't often result
                            // in position changes even when the mouse moves
                            object->setPosition(new_position_local);
                            LLManip::rebuild(object);
                            gAgentAvatarp->clampAttachmentPositions();
                            new_position_local = object->getPosition();

                            if (selectNode->mIndividualSelection)
                            {
                                // counter-translate child objects if we are moving the root as an individual
                                object->resetChildrenPosition(old_position_local - new_position_local, true);
                            }
                        }
                    }
                    else
                    {
                        // compute new position to send to simulators, but don't set it yet.
                        // We need the old position to know which simulator to send the move message to.
                        LLVector3d new_position_global = selectNode->mSavedPositionGlobal + clamped_relative_move;

                        // Don't let object centers go too far underground
                        F64 min_height = LLWorld::getInstance()->getMinAllowedZ(object, object->getPositionGlobal());
                        if (new_position_global.mdV[VZ] < min_height)
                        {
                            new_position_global.mdV[VZ] = min_height;
                        }
                        // For safety, cap heights where objects can be dragged
// <AW: opensim-limits>
                        if (new_position_global.mdV[VZ] > LLWorld::getInstance()->getRegionMaxHeight())
                        {
                            new_position_global.mdV[VZ] = LLWorld::getInstance()->getRegionMaxHeight();
                        }
// </AW: opensim-limits>

                        // Grass is always drawn on the ground, so clamp its position to the ground
                        if (object->getPCode() == LL_PCODE_LEGACY_GRASS)
                        {
                            new_position_global.mdV[VZ] = LLWorld::getInstance()->resolveLandHeightGlobal(new_position_global) + 1.f;
                        }

                        if (object->isRootEdit())
                        {
                            new_position_global = LLWorld::getInstance()->clipToVisibleRegions(object->getPositionGlobal(), new_position_global);
                        }

                        // PR: Only update if changed
                        LLVector3 old_position_agent = object->getPositionAgent();
                        LLVector3 new_position_agent = gAgent.getPosAgentFromGlobal(new_position_global);
                        if (object->isRootEdit())
                        {
                            // finally, move parent object after children have calculated new offsets
                            object->setPositionAgent(new_position_agent);
                            LLManip::rebuild(object);
                        }
                        else
                        {
                            LLViewerObject* root_object = object->getRootEdit();
                            new_position_agent -= root_object->getPositionAgent();
                            new_position_agent = new_position_agent * ~root_object->getRotation();
                            object->setPositionParent(new_position_agent, false);
                            LLManip::rebuild(object);
                        }

                        if (selectNode->mIndividualSelection)
                        {
                            // counter-translate child objects if we are moving the root as an individual
                            object->resetChildrenPosition(old_position_agent - new_position_agent, true);
                        }
                    }
                    selectNode->mLastPositionLocal = object->getPosition();
                }
            }
        }

        LLSelectMgr::getInstance()->updateSelectionCenter();
        gAgentCamera.clearFocusObject();
        dialog_refresh_all();       // ??? is this necessary?
    }

    // LLManipTranslate::handleMouseUp(): the drag's end
    void endTranslate()
    {
        LLSelectMgr::getInstance()->enableSilhouette(true);

        // Might have missed last update due to UPDATE_DELAY timing.
        LLSelectMgr::getInstance()->sendMultipleUpdate( UPD_POSITION );

        LLSelectMgr::getInstance()->saveSelectedObjectTransform(SELECT_ACTION_TYPE_PICK);
    }

    void onAction(const LLSD& in)
    {
        const std::string action = in["action"].asString();
        const std::string tool = in["tool"].asString();
        if (tool == "rotate")
        {
            rotateAction(in);
            return;
        }
        if (tool == "scale")
        {
            scaleAction(in);
            return;
        }
        if (tool == "select_rect")
        {
            cf::select_rect::action(in);   // port/cf_select_rect.h
            return;
        }
        if (action == "begin")
        {
            beginTranslate();
        }
        else if (action == "translate")
        {
            translate(vec3(in["move"]));
        }
        else if (action == "duplicate")
        {
            // LLManipTranslate::handleHover(): if holding down shift, leave behind a copy
            LLSelectMgr::getInstance()->selectDuplicate(LLVector3::zero, false);
        }
        else if (action == "invalid")
        {
            // <FS:Zi> Warning when trying to duplicate while in edit linked parts/select face mode
            make_ui_sound("UISndInvalidOp");
        }
        else if (action == "end")
        {
            endTranslate();
        }
    }
}

// llmanip.cpp LLManip::getPivotPoint(), verbatim (mObjectSelection = the edit selection)
LLVector3 pivotPoint(LLObjectSelection* mObjectSelection)
{
    // <FS:KC> Pivot point controls
    LLVector3 pos;
    LLVector3 scale;
    LLQuaternion rot;
    static LLCachedControl<bool> sActualRoot(gSavedSettings, "FSBuildPrefs_ActualRoot", false);
    static LLCachedControl<bool> sPivotPerc(gSavedSettings, "FSBuildPrefs_PivotIsPercent", false);
    static LLCachedControl<F32> sPivotX(gSavedSettings, "FSBuildPrefs_PivotX");
    static LLCachedControl<F32> sPivotY(gSavedSettings, "FSBuildPrefs_PivotY");
    static LLCachedControl<F32> sPivotZ(gSavedSettings, "FSBuildPrefs_PivotZ");

    const bool children_ok = true;
    LLViewerObject* root_object = mObjectSelection->getFirstRootObject(children_ok);
    if (root_object && (mObjectSelection->getObjectCount() == 1 || sActualRoot) && mObjectSelection->getSelectType() != SELECT_TYPE_HUD)
    {
        LLSelectNode* select_node = mObjectSelection->getFirstNode();
        if (select_node->mSelectedGLTFNode != -1)
        {
            // CF-PORT-NEXT(GLTF-SCENE): getGLTFNodePositionAgent is cut from the port
            pos = root_object->getPivotPositionAgent();
        }
        else
        {
            pos = root_object->getPivotPositionAgent();
        }
        scale = root_object->getScale();
        rot = root_object->getRotation();
    }
    else
    {
        LLBBox bounding_box = LLSelectMgr::getInstance()->getBBoxOfSelection();
        pos = bounding_box.getCenterAgent();
        scale = bounding_box.getExtentLocal();
        rot = bounding_box.getRotation();
    }
    if (sPivotPerc)
    {
        LLVector3 add(
            (-scale[VX] * 0.5f) + (scale[VX] * (sPivotX * 0.01f)),
            (-scale[VY] * 0.5f) + (scale[VY] * (sPivotY * 0.01f)),
            (-scale[VZ] * 0.5f) + (scale[VZ] * (sPivotZ * 0.01f)));
        add = add * rot;
        pos = pos + add;
    }
    else
    {
        LLVector3 add(sPivotX, sPivotY, sPivotZ);
        add = add * rot;
        pos = pos + add;
    }
    return pos;
    // </FS:KC> Pivot point controls
}

void init()
{
    cf::uimodel::registerHandler(CHANNEL, onAction);
    cf::uimodel::registerFlush(flush);
}
}
}
