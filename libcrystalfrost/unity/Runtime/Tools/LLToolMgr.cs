// Part of libcrystalfrost (LGPL 2.1). The tool manager, translated from:
//   port/lltoolmgr.cpp     LLToolMgr (base / override / transient tool, the toolsets, build mode) and LLToolset
//   port/lltool.cpp        LLTool::getOverrideTool (ALT -> LLToolCamera with EnableAltZoom)
//   port/lltoolpie.cpp     LLToolPie::getOverrideTool (CTRL, CTRL+SHIFT -> LLToolGrab with EnableGrab)
//   port/lltoolcomp.cpp    LLToolCompTranslate / Scale / Rotate::getOverrideTool, LLToolCompGun's (none)
// The renderer owns this on its main thread, with its own keyboard's modifiers: the library never picks or changes a
// tool. It mirrors what this decides (port/cf_tool_model.h, channel "tools") so its own readers of getCurrentTool()
// (the build floater, LLSelectMgr, the input dispatch of the tools not yet ported) answer the same.
// The tools are named, not objects: a tool that is still the library's is only its id here.

using System;
using System.Collections.Generic;

namespace CrystalFrost.Runtime.Tools
{
    /// <summary>The tools LLToolMgr knows (Firestorm's singletons). The names are the mirror's (cf_tool_model.cpp).</summary>
    public enum ToolId
    {
        Null,           // gToolNull
        Pie,            // LLToolPie
        Camera,         // LLToolCamera
        Grab,           // LLToolGrab
        Translate,      // LLToolCompTranslate
        Rotate,         // LLToolCompRotate
        Scale,          // LLToolCompScale
        Create,         // LLToolCompCreate
        BrushLand,      // LLToolBrushLand
        SelectLand,     // LLToolSelectLand
        Inspect,        // LLToolCompInspect
        Gun,            // LLToolCompGun
        Face,           // LLToolFace
        Align,          // QToolAlign
        Pipette,        // LLToolPipette
        DragAndDrop,    // LLToolDragAndDrop
    }

    /// <summary>The toolsets (gBasicToolset, gCameraToolset, gMouselookToolset, gFaceEditToolset, gPoserToolset).</summary>
    public enum ToolsetId
    {
        None,
        Basic,
        Camera,
        Mouselook,
        FaceEdit,
        Poser,
    }

    /// <summary>What LLToolMgr reads from outside itself.</summary>
    public interface IToolMgrHost
    {
        /// <summary>gKeyboard->currentMask(true): the renderer's own keyboard, this frame.</summary>
        uint KeyboardMask { get; }
        /// <summary>tool->hasMouseCapture(): gFocusMgr's mouse captor is that tool.</summary>
        bool HasMouseCapture(ToolId tool);
        /// <summary>The EnableAltZoom setting.</summary>
        bool EnableAltZoom { get; }
        /// <summary>The EnableGrab setting.</summary>
        bool EnableGrab { get; }
        /// <summary>LLViewerJoystick::getInstance()->getOverrideCamera() (flycam).</summary>
        bool JoystickOverrideCamera { get; }
        /// <summary>gAgentCamera.cameraMouselook().</summary>
        bool CameraMouselook { get; }
        /// <summary>LLToolMgr::canEdit(): LLViewerParcelMgr::allowAgentBuild() &amp;&amp; RlvActions::canBuild() (the
        /// library's answer, published with the mirror).</summary>
        bool CanEdit { get; }
    }

    /// <summary>lltoolmgr.h LLToolset.</summary>
    public sealed class LLToolset
    {
        private readonly LLToolMgr mMgr;
        private readonly List<ToolId> mToolList = new List<ToolId>();
        private ToolId? mSelectedTool;

        public readonly ToolsetId Id;
        public bool IsShowFloaterTools { get; set; } = true;

        internal LLToolset(LLToolMgr mgr, ToolsetId id)
        {
            mMgr = mgr;
            Id = id;
        }

        public ToolId? getSelectedTool() => mSelectedTool;

        public void addTool(ToolId tool)
        {
            mToolList.Add(tool);
            if (mSelectedTool == null)
            {
                mSelectedTool = tool;
            }
        }

        public void selectTool(ToolId tool)
        {
            mSelectedTool = tool;
            mMgr.setCurrentTool(mSelectedTool);
        }

        public void selectToolByIndex(int index)
        {
            if (index >= 0 && index < mToolList.Count)
            {
                ToolId tool = mToolList[index];
                mSelectedTool = tool;
                mMgr.setCurrentTool(tool);
            }
        }

        public bool isToolSelected(int index) =>
            index >= 0 && index < mToolList.Count && mToolList[index] == mSelectedTool;

        public void selectFirstTool()
        {
            mSelectedTool = mToolList.Count > 0 ? mToolList[0] : (ToolId?)null;
            mMgr.setCurrentTool(mSelectedTool);
        }

        public void selectNextTool()
        {
            int i = mSelectedTool == null ? -1 : mToolList.IndexOf(mSelectedTool.Value);
            if (i >= 0 && i + 1 < mToolList.Count)
            {
                mSelectedTool = mToolList[i + 1];
                mMgr.setCurrentTool(mSelectedTool);
            }
            else
            {
                selectFirstTool();
            }
        }

        public void selectPrevTool()
        {
            int i = mSelectedTool == null ? -1 : mToolList.IndexOf(mSelectedTool.Value);
            if (i > 0)
            {
                mSelectedTool = mToolList[i - 1];
                mMgr.setCurrentTool(mSelectedTool);
            }
            else if (mToolList.Count > 0)
            {
                selectToolByIndex(mToolList.Count - 1);
            }
        }
    }

    /// <summary>lltoolmgr.h LLToolMgr.</summary>
    public sealed class LLToolMgr
    {
        // indra_constants.h
        public const uint MASK_NONE = 0x0000;
        public const uint MASK_CONTROL = 0x0001;
        public const uint MASK_ALT = 0x0002;
        public const uint MASK_SHIFT = 0x0004;
        // lltoolpie.h DEFAULT_GRAB_MASK
        public const uint DEFAULT_GRAB_MASK = MASK_CONTROL;

        private readonly IToolMgrHost mHost;

        private ToolId? mBaseTool;
        private ToolId? mTransientTool;
        private ToolId? mOverrideTool;     // Tool triggered by keyboard override
        private ToolId? mSelectedTool;     // last known active tool
        private LLToolset mCurrentToolset;

        public readonly LLToolset gBasicToolset;
        public readonly LLToolset gCameraToolset;
        public readonly LLToolset gMouselookToolset;
        public readonly LLToolset gFaceEditToolset;
        public readonly LLToolset gPoserToolset;

        /// <summary>LLTool::handleSelect / handleDeselect of the tool that became (stopped being) current.</summary>
        public event Action<ToolId> ToolSelected;
        public event Action<ToolId> ToolDeselected;

        /// <summary>The state the library mirrors changed (toolset, base, transient or current tool).</summary>
        public event Action StateChanged;

        /// <summary>Build mode was entered (true) or left (false): the renderer shows / hides its build window and the
        /// library does the rest of enterBuildMode / leaveBuildMode (the floater, the camera).</summary>
        public event Action<bool> BuildModeRequested;

        private bool mBuildMode;

        public LLToolMgr(IToolMgrHost host)
        {
            mHost = host ?? throw new ArgumentNullException(nameof(host));
            setCurrentTool(ToolId.Null);

            gBasicToolset = new LLToolset(this, ToolsetId.Basic);
            gCameraToolset = new LLToolset(this, ToolsetId.Camera);
            gMouselookToolset = new LLToolset(this, ToolsetId.Mouselook);
            gFaceEditToolset = new LLToolset(this, ToolsetId.FaceEdit);
            gPoserToolset = new LLToolset(this, ToolsetId.Poser);
            gPoserToolset.IsShowFloaterTools = false;
            gMouselookToolset.IsShowFloaterTools = false;
            gFaceEditToolset.IsShowFloaterTools = false;
        }

        /// <summary>LLToolMgr::initTools().</summary>
        public void initTools()
        {
            if (mInitialized)
            {
                return;
            }
            mInitialized = true;
            gBasicToolset.addTool(ToolId.Pie);
            gBasicToolset.addTool(ToolId.Camera);
            gCameraToolset.addTool(ToolId.Camera);
            gBasicToolset.addTool(ToolId.Grab);
            gBasicToolset.addTool(ToolId.Translate);
            gBasicToolset.addTool(ToolId.Create);
            gBasicToolset.addTool(ToolId.BrushLand);
            gMouselookToolset.addTool(ToolId.Gun);
            gBasicToolset.addTool(ToolId.Inspect);
            gFaceEditToolset.addTool(ToolId.Camera);
            // CF-PORT-NEXT(POSER): gPoserToolset FSToolCompPose, FSToolCompPoseTranslate

            // On startup, use "select" tool
            setCurrentToolset(gBasicToolset);

            gBasicToolset.selectTool(ToolId.Pie);
        }

        private bool mInitialized;

        public bool usingTransientTool() => mTransientTool != null;

        public void setCurrentToolset(LLToolset current)
        {
            if (current == null)
            {
                return;
            }

            // switching toolsets?
            if (current != mCurrentToolset)
            {
                // deselect current tool
                if (mSelectedTool != null)
                {
                    ToolDeselected?.Invoke(mSelectedTool.Value);
                }
                mCurrentToolset = current;
                // select first tool of new toolset only if toolset changed
                mCurrentToolset.selectFirstTool();
            }

            // update current tool based on new toolset
            setCurrentTool(mCurrentToolset.getSelectedTool());
        }

        public LLToolset getCurrentToolset() => mCurrentToolset;

        internal void setCurrentTool(ToolId? tool)
        {
            mTransientTool = null;
            mBaseTool = tool;
            updateToolStatus();
        }

        /// <summary>LLToolMgr::getCurrentTool(): the active tool, taking into account keyboard state.</summary>
        public ToolId? getCurrentTool()
        {
            uint override_mask = mHost.KeyboardMask;

            ToolId? cur_tool;
            // always use transient tools if available
            if (mTransientTool != null)
            {
                mOverrideTool = null;
                cur_tool = mTransientTool;
            }
            // tools currently grabbing mouse input will stay active
            else if (mSelectedTool != null && mHost.HasMouseCapture(mSelectedTool.Value))
            {
                cur_tool = mSelectedTool;
            }
            else
            {
                mOverrideTool = mBaseTool != null ? getOverrideTool(mBaseTool.Value, override_mask) : null;

                // use override tool if available otherwise drop back to base tool
                cur_tool = mOverrideTool ?? mBaseTool;
            }

            ToolId? prev_tool = mSelectedTool;
            // Set the selected tool to avoid infinite recursion
            mSelectedTool = cur_tool;

            //update tool selection status
            if (prev_tool != cur_tool)
            {
                if (prev_tool != null)
                {
                    ToolDeselected?.Invoke(prev_tool.Value);
                }
                if (cur_tool != null)
                {
                    // CF-PORT-NEXT(INSPECT): LLToolCompInspect::isToolCameraActive() && prev == Camera && cur == Pie
                    // with the inspect floater visible -> setTransientTool(LLToolCompInspect) (no inspect floater yet)
                    ToolSelected?.Invoke(cur_tool.Value);
                }
            }

            NoteState();
            return mSelectedTool;
        }

        public ToolId? getBaseTool() => mBaseTool;

        public ToolId? getTransientTool() => mTransientTool;

        private void updateToolStatus()
        {
            // call getcurrenttool() to calculate active tool and call handleSelect() and handleDeselect() immediately
            // when active tool changes
            getCurrentTool();
        }

        /// <summary>LLTool::getOverrideTool and its overrides.</summary>
        private ToolId? getOverrideTool(ToolId tool, uint mask)
        {
            switch (tool)
            {
                case ToolId.Pie:
                    // LLToolPie::getOverrideTool
                    if (mHost.EnableGrab)
                    {
                        if (mask == DEFAULT_GRAB_MASK)
                        {
                            return ToolId.Grab;
                        }
                        else if (mask == (MASK_CONTROL | MASK_SHIFT))
                        {
                            return ToolId.Grab;
                        }
                    }
                    return baseOverride(mask);
                case ToolId.Translate:
                    if (mask == MASK_CONTROL)
                    {
                        return ToolId.Rotate;
                    }
                    else if (mask == (MASK_CONTROL | MASK_SHIFT))
                    {
                        return ToolId.Scale;
                    }
                    return baseOverride(mask);
                case ToolId.Scale:
                    if (mask == MASK_CONTROL)
                    {
                        return ToolId.Rotate;
                    }
                    return baseOverride(mask);
                case ToolId.Rotate:
                    if (mask == (MASK_CONTROL | MASK_SHIFT))
                    {
                        return ToolId.Scale;
                    }
                    return baseOverride(mask);
                case ToolId.Camera:   // LLToolCamera::getOverrideTool
                case ToolId.Gun:      // LLToolCompGun::getOverrideTool
                    return null;
                default:
                    return baseOverride(mask);
            }
        }

        /// <summary>lltool.cpp LLTool::getOverrideTool.</summary>
        private ToolId? baseOverride(uint mask)
        {
            // NOTE: if in flycam mode, ALT-ZOOM camera should be disabled
            if (mHost.JoystickOverrideCamera)
            {
                return null;
            }
            if (mHost.EnableAltZoom && (mask & MASK_ALT) != 0)
            {
                return ToolId.Camera;
            }
            return null;
        }

        /// <summary>LLToolMgr::inEdit().</summary>
        public bool inEdit() => mBaseTool != ToolId.Pie && mBaseTool != ToolId.Null;

        /// <summary>LLToolMgr::inBuildMode(): when entering mouselook inEdit() immediately returns true before
        /// cameraMouselook() actually starts returning true. Also, appearance edit sets build mode to true, so it is
        /// excluded.</summary>
        public bool inBuildMode() => inEdit() && !mHost.CameraMouselook && mCurrentToolset != gFaceEditToolset;

        /// <summary>The build window is shown (gFloaterTools->isShown()): the renderer's own record.</summary>
        public bool BuildWindowShown => mBuildMode;

        /// <summary>LLToolMgr::toggleBuildMode (Build.Toggle).</summary>
        public void toggleBuildMode(string param)
        {
            if (mBuildMode)
            {
                leaveBuildMode();
            }
            else
            {
                enterBuildMode(param == "build");
            }
        }

        /// <summary>LLToolMgr::enterBuildMode: the tools' part. The window and the camera are the requesters'
        /// (BuildModeRequested).</summary>
        public void enterBuildMode(bool verify_canedit = false)
        {
            bool was = mBuildMode;
            mBuildMode = true;
            if (!was)
            {
                BuildModeRequested?.Invoke(true);
            }

            if (verify_canedit && !mHost.CanEdit)
            {
                return;
            }

            setCurrentToolset(gBasicToolset);
            getCurrentToolset().selectTool(ToolId.Create);
        }

        /// <summary>LLToolMgr::leaveBuildMode, with LLFloaterTools::onClose's tool reset (<FS:Ansariel> context / pie
        /// menu in mouselook).</summary>
        public void leaveBuildMode()
        {
            if (!mBuildMode)
            {
                return;
            }
            mBuildMode = false;
            BuildModeRequested?.Invoke(false);
            onBuildWindowClosed();
        }

        /// <summary>LLFloaterTools::onClose: the build window closed (by its close button, Esc, or leaveBuildMode).</summary>
        public void onBuildWindowClosed()
        {
            mBuildMode = false;
            if (!mHost.CameraMouselook)
            {
                setCurrentToolset(gBasicToolset);
                getCurrentToolset().selectFirstTool();
            }
            else
            {
                // Switch back to mouselook toolset
                setCurrentToolset(gMouselookToolset);
            }
        }

        /// <summary>The build window opened by itself (LLFloaterReg::showInstance("build") on the library's side).</summary>
        public void onBuildWindowOpened()
        {
            mBuildMode = true;
        }

        /// <summary>LLFloaterTools::onFocusReceived.</summary>
        public void onBuildWindowFocused()
        {
            setCurrentToolset(gBasicToolset);
        }

        public void setTransientTool(ToolId? tool)
        {
            if (tool == null)
            {
                clearTransientTool();
            }
            else
            {
                mTransientTool = tool;
            }
            updateToolStatus();
        }

        public void clearTransientTool()
        {
            mTransientTool = null;
            updateToolStatus();
        }

        public void onAppFocusLost()
        {
            if (mSelectedTool != null)
            {
                ToolDeselected?.Invoke(mSelectedTool.Value);
            }
            updateToolStatus();
        }

        public void onAppFocusGained()
        {
            if (mSelectedTool != null)
            {
                ToolSelected?.Invoke(mSelectedTool.Value);
            }
            updateToolStatus();
        }

        // ---- the mirror -------------------------------------------------------------------------------------------

        private ToolsetId mSentToolset = (ToolsetId)(-1);
        private ToolId? mSentBase = (ToolId)(-1), mSentTransient = (ToolId)(-1), mSentCurrent = (ToolId)(-1);
        private bool mSentBuild;

        private void NoteState()
        {
            ToolsetId ts = mCurrentToolset?.Id ?? ToolsetId.None;
            if (ts == mSentToolset && mBaseTool == mSentBase && mTransientTool == mSentTransient &&
                mSelectedTool == mSentCurrent && mBuildMode == mSentBuild)
            {
                return;
            }
            mSentToolset = ts;
            mSentBase = mBaseTool;
            mSentTransient = mTransientTool;
            mSentCurrent = mSelectedTool;
            mSentBuild = mBuildMode;
            StateChanged?.Invoke();
        }

        /// <summary>Name of a tool as the mirror has it ("" for none).</summary>
        public static string Name(ToolId? tool) => tool switch
        {
            null => "",
            ToolId.Null => "null",
            ToolId.Pie => "pie",
            ToolId.Camera => "camera",
            ToolId.Grab => "grab",
            ToolId.Translate => "translate",
            ToolId.Rotate => "rotate",
            ToolId.Scale => "scale",
            ToolId.Create => "create",
            ToolId.BrushLand => "brush_land",
            ToolId.SelectLand => "select_land",
            ToolId.Inspect => "inspect",
            ToolId.Gun => "gun",
            ToolId.Face => "face",
            ToolId.Align => "align",
            ToolId.Pipette => "pipette",
            ToolId.DragAndDrop => "drag_and_drop",
            _ => "",
        };

        public static string Name(ToolsetId set) => set switch
        {
            ToolsetId.Basic => "basic",
            ToolsetId.Camera => "camera",
            ToolsetId.Mouselook => "mouselook",
            ToolsetId.FaceEdit => "face_edit",
            ToolsetId.Poser => "poser",
            _ => "",
        };

        /// <summary>The mirror's fields (cf_tool_model.cpp "state"): toolset, base, transient, current, build.</summary>
        public void Export(out string toolset, out string base_tool, out string transient, out string current,
                           out bool build)
        {
            toolset = Name(mCurrentToolset?.Id ?? ToolsetId.None);
            base_tool = Name(mBaseTool);
            transient = Name(mTransientTool);
            current = Name(mSelectedTool);
            build = mBuildMode;
        }

        public LLToolset Toolset(ToolsetId id) => id switch
        {
            ToolsetId.Basic => gBasicToolset,
            ToolsetId.Camera => gCameraToolset,
            ToolsetId.Mouselook => gMouselookToolset,
            ToolsetId.FaceEdit => gFaceEditToolset,
            ToolsetId.Poser => gPoserToolset,
            _ => null,
        };
    }
}
