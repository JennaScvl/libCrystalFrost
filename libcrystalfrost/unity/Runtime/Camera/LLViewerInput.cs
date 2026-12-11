// Part of libcrystalfrost (LGPL 2.1). The camera and turning key actions, dispatched on the renderer's frames, translated
// from port/llviewerinput.cpp:
//   LLViewerInput::getMode, scanKey (binding match: key, mask subset, down / up / level), the action functions
//   agent_turn_left/right, agent_look_up/down, camera_spin_*, camera_move_*, camera_pan_*, camera_roll_*,
//   edit_avatar_*, get_orbit_rate and the NUDGE constants (LLFloaterMove::getYawRate is LLAgent.getYawRate)
// and from llwindow/llkeyboard.cpp: the key level / edge state and its timer (handleTranslatedKeyDown / Up,
// scanKeyboard, getCurKeyElapsedTime).
// The bindings are the library's (CF_EVENT_KEY_BINDINGS); every other action stays the library's, which gets the same
// keys (and skips exactly these actions while the renderer runs the camera).

using System;
using System.Collections.Generic;
using System.Globalization;
using System.Text;

namespace CrystalFrost.Runtime.Camera
{
    /// <summary>What the key actions read or trigger outside the camera port (the library's agent and tools).</summary>
    public interface IViewerInputHost
    {
        /// <summary>gAgent.isMovementLocked().</summary>
        bool IsMovementLocked { get; }
        /// <summary>LLToolCamera::getInstance()->mouseSteerMode() (the library's tool: its pick decides it).</summary>
        bool MouseSteerMode { get; }
        /// <summary>gAgent.getRunning().</summary>
        bool GetRunning { get; }
        /// <summary>gAgent.getAlwaysRun().</summary>
        bool GetAlwaysRun { get; }
        /// <summary>gAgent.forwardGrabbed() / backwardGrabbed() / upGrabbed() / downGrabbed().</summary>
        bool ForwardGrabbed { get; }
        bool BackwardGrabbed { get; }
        bool UpGrabbed { get; }
        bool DownGrabbed { get; }
        /// <summary>gAgent.mDoubleTapRunMode.</summary>
        LLViewerInput.EDoubleTapRunMode DoubleTapRunMode { get; }
        /// <summary>
        /// A library action a camera action falls through to (agent_push_forward / _backward, agent_jump,
        /// agent_push_down, agent_slide_left / _right, agent_check_temporary_run): the agent's movement is the library's.
        /// </summary>
        void LibraryKeyAction(string action, EKeystate state);
    }

    public sealed class LLViewerInput
    {
        /// <summary>llviewerinput.h EKeyboardMode.</summary>
        public enum EKeyboardMode
        {
            MODE_FIRST_PERSON,
            MODE_THIRD_PERSON,
            MODE_EDIT_AVATAR,
            MODE_SITTING,
            MODE_COUNT
        }

        /// <summary>llagent.h LLAgent::EDoubleTapRunMode.</summary>
        public enum EDoubleTapRunMode
        {
            DOUBLETAP_NONE,
            DOUBLETAP_FORWARD,
            DOUBLETAP_BACKWARD,
            DOUBLETAP_SLIDELEFT,
            DOUBLETAP_SLIDERIGHT
        }

        // Constants
        public const float NUDGE_TIME = 0.25f;  // in seconds
        public const int NUDGE_FRAMES = 2;
        public const float ORBIT_NUDGE_RATE = 0.05f;  // fraction of normal speed

        /// <summary>LLKeyboardBinding. mKey is an LLKeyboard key name (see NormalizeKey).</summary>
        public struct LLKeyboardBinding
        {
            public string mKey;
            public uint mMask;
            public string mFunctionName;
            public Func<EKeystate, bool> mFunction;   // null: an action that is not the camera's (the library runs it)
        }

        // LLKeyboard's per-key state
        private sealed class KeyState
        {
            public bool Level;
            public bool Down;
            public bool Up;
            public bool Repeated;
            public double LevelStart;     // mKeyLevelTimer's reset time
            public int LevelFrameCount;
        }

        private readonly CameraSystem sys;
        private readonly IViewerInputHost host;
        private readonly Dictionary<string, Func<EKeystate, bool>> mRegistry;
        private readonly List<LLKeyboardBinding>[] mKeyBindings = new List<LLKeyboardBinding>[(int)EKeyboardMode.MODE_COUNT];
        private readonly Dictionary<string, KeyState> mKeys = new Dictionary<string, KeyState>(StringComparer.Ordinal);
        private readonly List<string> mKeyOrder = new List<string>();
        private string mCurScanKey;
        private double mScanTime;

        public LLViewerInput(CameraSystem system, IViewerInputHost input_host)
        {
            sys = system;
            host = input_host;
            for (int i = 0; i < mKeyBindings.Length; ++i)
            {
                mKeyBindings[i] = new List<LLKeyboardBinding>();
            }
            // REGISTER_KEYBOARD_ACTION: the camera's actions only
            mRegistry = new Dictionary<string, Func<EKeystate, bool>>(StringComparer.Ordinal)
            {
                ["look_up"] = agent_look_up,
                ["look_down"] = agent_look_down,
                ["turn_left"] = agent_turn_left,
                ["turn_right"] = agent_turn_right,
                ["spin_around_ccw"] = camera_spin_around_ccw,
                ["spin_around_cw"] = camera_spin_around_cw,
                ["spin_around_ccw_sitting"] = camera_spin_around_ccw_sitting,
                ["spin_around_cw_sitting"] = camera_spin_around_cw_sitting,
                ["spin_over"] = camera_spin_over,
                ["spin_under"] = camera_spin_under,
                ["spin_over_sitting"] = camera_spin_over_sitting,
                ["spin_under_sitting"] = camera_spin_under_sitting,
                ["move_forward"] = camera_move_forward,
                ["move_backward"] = camera_move_backward,
                ["move_forward_sitting"] = camera_move_forward_sitting,
                ["move_backward_sitting"] = camera_move_backward_sitting,
                ["pan_up"] = camera_pan_up,
                ["pan_down"] = camera_pan_down,
                ["pan_left"] = camera_pan_left,
                ["pan_right"] = camera_pan_right,
                ["pan_in"] = camera_pan_in,
                ["pan_out"] = camera_pan_out,
                ["roll_left"] = camera_roll_left,
                ["roll_right"] = camera_roll_right,
                ["move_forward_fast"] = camera_move_forward_fast,
                ["move_backward_fast"] = camera_move_backward_fast,
                ["edit_avatar_spin_ccw"] = edit_avatar_spin_ccw,
                ["edit_avatar_spin_cw"] = edit_avatar_spin_cw,
                ["edit_avatar_spin_over"] = edit_avatar_spin_over,
                ["edit_avatar_spin_under"] = edit_avatar_spin_under,
                ["edit_avatar_move_forward"] = edit_avatar_move_forward,
                ["edit_avatar_move_backward"] = edit_avatar_move_backward,
            };
        }

        public IReadOnlyList<LLKeyboardBinding> GetBindings(EKeyboardMode mode) => mKeyBindings[(int)mode];

        // ---- bindings ----------------------------------------------------------------------------------------------

        /// <summary>
        /// CF_EVENT_KEY_BINDINGS: {"modes":[[{"key":name,"mask":int,"action":name},...],...]} in EKeyboardMode order, each
        /// mode's bindings in LLViewerInput's order (the first match wins). Returns false (bindings unchanged) if malformed.
        /// </summary>
        public bool setBindingsJson(string json)
        {
            object root;
            try
            {
                root = MiniJson.Parse(json);
            }
            catch (FormatException)
            {
                return false;
            }
            if (!(root is Dictionary<string, object> obj) || !obj.TryGetValue("modes", out object modes_value) ||
                !(modes_value is List<object> modes))
            {
                return false;
            }
            var parsed = new List<LLKeyboardBinding>[(int)EKeyboardMode.MODE_COUNT];
            for (int mode = 0; mode < parsed.Length; ++mode)
            {
                parsed[mode] = new List<LLKeyboardBinding>();
                if (mode >= modes.Count || !(modes[mode] is List<object> list))
                {
                    continue;
                }
                foreach (object entry in list)
                {
                    if (!(entry is Dictionary<string, object> b) ||
                        !b.TryGetValue("key", out object key) || !(key is string key_name) ||
                        !b.TryGetValue("action", out object action) || !(action is string action_name))
                    {
                        continue;
                    }
                    uint mask = b.TryGetValue("mask", out object m) && m is double d ? (uint)d : 0u;
                    mRegistry.TryGetValue(action_name, out Func<EKeystate, bool> function);
                    parsed[mode].Add(new LLKeyboardBinding
                    {
                        mKey = NormalizeKey(key_name),
                        mMask = mask,
                        mFunctionName = action_name,
                        mFunction = function,
                    });
                }
            }
            for (int mode = 0; mode < parsed.Length; ++mode)
            {
                mKeyBindings[mode] = parsed[mode];
            }
            return true;
        }

        /// <summary>
        /// LLKeyboard::keyFromString(): a single character is that key, upper-cased; anything longer is a key name
        /// ("Left", "PgUp", "PAD_UP", ...).
        /// </summary>
        public static string NormalizeKey(string name)
        {
            if (string.IsNullOrEmpty(name))
            {
                return string.Empty;
            }
            return name.Length == 1 ? char.ToUpperInvariant(name[0]).ToString() : name;
        }

        // ---- LLKeyboard ----------------------------------------------------------------------------------------------

        private KeyState getKey(string key)
        {
            if (!mKeys.TryGetValue(key, out KeyState state))
            {
                state = new KeyState();
                mKeys[key] = state;
                mKeyOrder.Add(key);
            }
            return state;
        }

        /// <summary>LLKeyboard::handleTranslatedKeyDown (the level and its timer; the UI's handling is the library's).</summary>
        public void handleTranslatedKeyDown(string key_name, double time_seconds)
        {
            KeyState key = getKey(NormalizeKey(key_name));
            // is this the first time the key went down?
            if (!key.Level)
            {
                key.Level = true;
                key.LevelStart = time_seconds;
                key.LevelFrameCount = 0;
                key.Repeated = false;
            }
            else
            {
                // Level is already down, assume it's repeated.
                key.Repeated = true;
            }
            key.Down = true;
        }

        /// <summary>LLKeyboard::handleTranslatedKeyUp.</summary>
        public void handleTranslatedKeyUp(string key_name)
        {
            KeyState key = getKey(NormalizeKey(key_name));
            if (key.Level)
            {
                key.Level = false;
                // Only generate key up events if the key is thought to be down.
                key.Up = true;
            }
        }

        /// <summary>LLKeyboard::resetKeys(): every held key goes up (focus lost).</summary>
        public void resetKeys()
        {
            foreach (string key in mKeyOrder)
            {
                KeyState state = mKeys[key];
                if (state.Level)
                {
                    state.Level = false;
                    state.Up = true;
                }
            }
        }

        /// <summary>LLKeyboard::getCurKeyElapsedTime(): how long the key being scanned has been held.</summary>
        public float getCurKeyElapsedTime() =>
            mCurScanKey != null && mKeys.TryGetValue(mCurScanKey, out KeyState state) && state.Level
                ? (float)(mScanTime - state.LevelStart)
                : 0.0f;

        /// <summary>LLKeyboard::getCurKeyElapsedFrameCount().</summary>
        public float getCurKeyElapsedFrameCount() =>
            mCurScanKey != null && mKeys.TryGetValue(mCurScanKey, out KeyState state) ? state.LevelFrameCount : 0.0f;

        /// <summary>
        /// LLKeyboard::scanKeyboard(): every key that went down, up or is held calls LLViewerInput::scanKey with mask
        /// gKeyboard->currentMask(false); then the edges reset. With dispatch false (a UI control has keyboard focus,
        /// mKeyHandledByUI) the actions are skipped but the key state still advances.
        /// </summary>
        public void scanKeyboard(double time_seconds, uint mask, bool dispatch)
        {
            mScanTime = time_seconds;
            foreach (string key in mKeyOrder)
            {
                KeyState state = mKeys[key];
                // Generate callback if any event has occurred on this key this frame.
                // Can't just test mKeyLevel, because this could be a slow frame and
                // key might have gone down then up. JC
                if (dispatch && (state.Level || state.Down || state.Up))
                {
                    mCurScanKey = key;
                    scanKey(key, mask, state.Down, state.Up, state.Level, state.Repeated);
                }
            }
            mCurScanKey = null;

            // Reset edges for next frame
            foreach (string key in mKeyOrder)
            {
                KeyState state = mKeys[key];
                state.Up = false;
                state.Down = false;
                if (state.Level)
                {
                    state.LevelFrameCount++;
                }
            }
        }

        // ---- LLViewerInput ---------------------------------------------------------------------------------------------

        public EKeyboardMode getMode()
        {
            LLAgentCamera gAgentCamera = sys.gAgentCamera;
            if (gAgentCamera.cameraMouselook())
            {
                return EKeyboardMode.MODE_FIRST_PERSON;
            }
            // CF-DEVIATION: gMorphView->getVisible() (the appearance editor's morph view, library UI): the customize
            // avatar camera, which is what shows it
            else if (gAgentCamera.cameraCustomizeAvatar())
            {
                return EKeyboardMode.MODE_EDIT_AVATAR;
            }
            else if (sys.Host.IsAgentAvatarValid && sys.Host.AvatarIsSitting)
            {
                return EKeyboardMode.MODE_SITTING;
            }
            else
            {
                return EKeyboardMode.MODE_THIRD_PERSON;
            }
        }

        // Called from scanKeyboard.
        private bool scanKey(string key, uint mask, bool key_down, bool key_up, bool key_level, bool repeat)
        {
            // CF-CUT(LIBRARY): LLApp::isExiting(), mKeyHandledByUI[key] (the caller passes dispatch = false instead)
            List<LLKeyboardBinding> binding = mKeyBindings[(int)getMode()];
            return scanKey(binding, binding.Count, key, mask, key_down, key_up, key_level, repeat);
        }

        private static bool scanKey(List<LLKeyboardBinding> binding, int binding_count, string key, uint mask,
                                    bool key_down, bool key_up, bool key_level, bool repeat)
        {
            for (int i = 0; i < binding_count; i++)
            {
                if (binding[i].mKey == key)
                {
                    if ((binding[i].mMask & mask) == binding[i].mMask)
                    {
                        // Not the camera's: the library runs it (Key+Mask combinations are unique, nothing else matches)
                        Func<EKeystate, bool> function = binding[i].mFunction;
                        if (function == null)
                        {
                            return false;
                        }
                        bool res = false;
                        if (key_down && !repeat)
                        {
                            // ...key went down this frame, call function
                            res = function(EKeystate.KEYSTATE_DOWN);
                            return true;
                        }
                        else if (key_up)
                        {
                            // ...key went down this frame, call function
                            res = function(EKeystate.KEYSTATE_UP);
                        }
                        else if (key_level)
                        {
                            // ...key held down from previous frame
                            // Not windows, just call the function.
                            res = function(EKeystate.KEYSTATE_LEVEL);
                        }
                        // Key+Mask combinations are supposed to be unique, so we won't find anything else
                        return res;
                    }
                }
            }
            return false;
        }

        // ---- actions -----------------------------------------------------------------------------------------------------

        private bool agent_turn_left(EKeystate s)
        {
            // CF-CUT(UI): LLFloaterCamera::inFreeCameraMode() (camera_spin_around_cw): no free camera floater here

            if (host.IsMovementLocked) return false;

            if (host.MouseSteerMode)
            {
                // agent_slide_left(s): the library's (it keeps turn_left while mouse steering)
            }
            else
            {
                if (EKeystate.KEYSTATE_UP == s)
                {
                    // Check temporary running. In case user released 'left' key with shift already released.
                    host.LibraryKeyAction("agent_check_temporary_run_slideleft", s);
                    return true;
                }
                float time = getCurKeyElapsedTime();
                sys.gAgent.moveYaw(LLAgent.getYawRate(time));
            }
            return true;
        }

        private bool agent_turn_right(EKeystate s)
        {
            // CF-CUT(UI): LLFloaterCamera::inFreeCameraMode() (camera_spin_around_ccw)

            if (host.IsMovementLocked) return false;

            if (host.MouseSteerMode)
            {
                // agent_slide_right(s): the library's
            }
            else
            {
                if (EKeystate.KEYSTATE_UP == s)
                {
                    // Check temporary running. In case user released 'right' key with shift already released.
                    host.LibraryKeyAction("agent_check_temporary_run_slideright", s);
                    return true;
                }
                float time = getCurKeyElapsedTime();
                sys.gAgent.moveYaw(-LLAgent.getYawRate(time));
            }
            return true;
        }

        private bool agent_look_up(EKeystate s)
        {
            if (EKeystate.KEYSTATE_UP == s) return true;
            sys.gAgent.movePitch(-1);
            //gAgent.rotate(-2.f * DEG_TO_RAD, gAgent.getFrame().getLeftAxis() );
            return true;
        }

        private bool agent_look_down(EKeystate s)
        {
            if (EKeystate.KEYSTATE_UP == s) return true;
            sys.gAgent.movePitch(1);
            //gAgent.rotate(2.f * DEG_TO_RAD, gAgent.getFrame().getLeftAxis() );
            return true;
        }

        public float get_orbit_rate()
        {
            float time = getCurKeyElapsedTime();
            if (time < NUDGE_TIME)
            {
                float rate = ORBIT_NUDGE_RATE + time * (1 - ORBIT_NUDGE_RATE) / NUDGE_TIME;
                return rate;
            }
            else
            {
                return 1;
            }
        }

        private bool camera_spin_around_ccw(EKeystate s)
        {
            if (EKeystate.KEYSTATE_UP == s) return true;
            sys.gAgentCamera.unlockView();
            sys.gAgentCamera.setOrbitLeftKey(get_orbit_rate());
            return true;
        }

        private bool camera_spin_around_cw(EKeystate s)
        {
            if (EKeystate.KEYSTATE_UP == s) return true;
            sys.gAgentCamera.unlockView();
            sys.gAgentCamera.setOrbitRightKey(get_orbit_rate());
            return true;
        }

        private bool camera_spin_around_ccw_sitting(EKeystate s)
        {
            if (EKeystate.KEYSTATE_UP == s && host.DoubleTapRunMode != EDoubleTapRunMode.DOUBLETAP_SLIDERIGHT) return true;
            if (sys.Host.RotateGrabbed || sys.gAgentCamera.sitCameraEnabled() || host.GetRunning)
            {
                //send keystrokes, but do not change camera
                agent_turn_right(s);
            }
            else
            {
                //change camera but do not send keystrokes
                sys.gAgentCamera.unlockView();
                sys.gAgentCamera.setOrbitLeftKey(get_orbit_rate());
            }
            return true;
        }

        private bool camera_spin_around_cw_sitting(EKeystate s)
        {
            if (EKeystate.KEYSTATE_UP == s && host.DoubleTapRunMode != EDoubleTapRunMode.DOUBLETAP_SLIDELEFT) return true;
            if (sys.Host.RotateGrabbed || sys.gAgentCamera.sitCameraEnabled() || host.GetRunning)
            {
                //send keystrokes, but do not change camera
                agent_turn_left(s);
            }
            else
            {
                //change camera but do not send keystrokes
                sys.gAgentCamera.unlockView();
                sys.gAgentCamera.setOrbitRightKey(get_orbit_rate());
            }
            return true;
        }

        private bool camera_spin_over(EKeystate s)
        {
            if (EKeystate.KEYSTATE_UP == s) return true;
            sys.gAgentCamera.unlockView();
            sys.gAgentCamera.setOrbitUpKey(get_orbit_rate());
            return true;
        }

        private bool camera_spin_under(EKeystate s)
        {
            if (EKeystate.KEYSTATE_UP == s) return true;
            sys.gAgentCamera.unlockView();
            sys.gAgentCamera.setOrbitDownKey(get_orbit_rate());
            return true;
        }

        private bool camera_spin_over_sitting(EKeystate s)
        {
            if (EKeystate.KEYSTATE_UP == s) return true;
            if (host.UpGrabbed || sys.gAgentCamera.sitCameraEnabled())
            {
                //send keystrokes, but do not change camera
                host.LibraryKeyAction("jump", s);
            }
            else
            {
                //change camera but do not send keystrokes
                sys.gAgentCamera.setOrbitUpKey(get_orbit_rate());
            }
            return true;
        }

        private bool camera_spin_under_sitting(EKeystate s)
        {
            if (EKeystate.KEYSTATE_UP == s) return true;
            if (host.DownGrabbed || sys.gAgentCamera.sitCameraEnabled())
            {
                //send keystrokes, but do not change camera
                host.LibraryKeyAction("push_down", s);
            }
            else
            {
                //change camera but do not send keystrokes
                sys.gAgentCamera.setOrbitDownKey(get_orbit_rate());
            }
            return true;
        }

        private bool camera_move_forward(EKeystate s)
        {
            if (EKeystate.KEYSTATE_UP == s) return true;
            sys.gAgentCamera.unlockView();
            sys.gAgentCamera.setOrbitInKey(get_orbit_rate());
            return true;
        }

        private bool camera_move_backward(EKeystate s)
        {
            if (EKeystate.KEYSTATE_UP == s) return true;
            sys.gAgentCamera.unlockView();
            sys.gAgentCamera.setOrbitOutKey(get_orbit_rate());
            return true;
        }

        private bool camera_move_forward_sitting(EKeystate s)
        {
            if (EKeystate.KEYSTATE_UP == s && host.DoubleTapRunMode != EDoubleTapRunMode.DOUBLETAP_FORWARD) return true;
            if (host.ForwardGrabbed || sys.gAgentCamera.sitCameraEnabled() || (host.GetRunning && !host.GetAlwaysRun))
            {
                host.LibraryKeyAction("push_forward", s);
            }
            else
            {
                sys.gAgentCamera.setOrbitInKey(get_orbit_rate());
            }
            return true;
        }

        private bool camera_move_backward_sitting(EKeystate s)
        {
            if (EKeystate.KEYSTATE_UP == s && host.DoubleTapRunMode != EDoubleTapRunMode.DOUBLETAP_BACKWARD) return true;

            if (host.BackwardGrabbed || sys.gAgentCamera.sitCameraEnabled() || (host.GetRunning && !host.GetAlwaysRun))
            {
                host.LibraryKeyAction("push_backward", s);
            }
            else
            {
                sys.gAgentCamera.setOrbitOutKey(get_orbit_rate());
            }
            return true;
        }

        private bool camera_pan_up(EKeystate s)
        {
            if (EKeystate.KEYSTATE_UP == s) return true;
            sys.gAgentCamera.unlockView();
            sys.gAgentCamera.setPanUpKey(get_orbit_rate());
            return true;
        }

        private bool camera_pan_down(EKeystate s)
        {
            if (EKeystate.KEYSTATE_UP == s) return true;
            sys.gAgentCamera.unlockView();
            sys.gAgentCamera.setPanDownKey(get_orbit_rate());
            return true;
        }

        private bool camera_pan_left(EKeystate s)
        {
            if (EKeystate.KEYSTATE_UP == s) return true;
            sys.gAgentCamera.unlockView();
            sys.gAgentCamera.setPanLeftKey(get_orbit_rate());
            return true;
        }

        private bool camera_pan_right(EKeystate s)
        {
            if (EKeystate.KEYSTATE_UP == s) return true;
            sys.gAgentCamera.unlockView();
            sys.gAgentCamera.setPanRightKey(get_orbit_rate());
            return true;
        }

        private bool camera_pan_in(EKeystate s)
        {
            if (EKeystate.KEYSTATE_UP == s) return true;
            sys.gAgentCamera.unlockView();
            sys.gAgentCamera.setPanInKey(get_orbit_rate());
            return true;
        }

        private bool camera_pan_out(EKeystate s)
        {
            if (EKeystate.KEYSTATE_UP == s) return true;
            sys.gAgentCamera.unlockView();
            sys.gAgentCamera.setPanOutKey(get_orbit_rate());
            return true;
        }

        // <FS:Chanayane> Camera roll key bindings
        private bool camera_roll_left(EKeystate s)
        {
            if (EKeystate.KEYSTATE_UP == s) return true;
            sys.gAgentCamera.unlockView();
            sys.gAgentCamera.setRollLeftKey(get_orbit_rate());
            return true;
        }

        private bool camera_roll_right(EKeystate s)
        {
            if (EKeystate.KEYSTATE_UP == s) return true;
            sys.gAgentCamera.unlockView();
            sys.gAgentCamera.setRollRightKey(get_orbit_rate());
            return true;
        }
        // </FS:Chanayane>

        private bool camera_move_forward_fast(EKeystate s)
        {
            if (EKeystate.KEYSTATE_UP == s) return true;
            sys.gAgentCamera.unlockView();
            sys.gAgentCamera.setOrbitInKey(2.5f);
            return true;
        }

        private bool camera_move_backward_fast(EKeystate s)
        {
            if (EKeystate.KEYSTATE_UP == s) return true;
            sys.gAgentCamera.unlockView();
            sys.gAgentCamera.setOrbitOutKey(2.5f);
            return true;
        }

        // CF-CUT(UI): gMorphView->setCameraDrivenByKeys(true) in each edit_avatar_* (the appearance editor's view)

        private bool edit_avatar_spin_ccw(EKeystate s)
        {
            if (EKeystate.KEYSTATE_UP == s) return true;
            sys.gAgentCamera.setOrbitLeftKey(get_orbit_rate());
            //gMorphView->orbitLeft( get_orbit_rate() );
            return true;
        }

        private bool edit_avatar_spin_cw(EKeystate s)
        {
            if (EKeystate.KEYSTATE_UP == s) return true;
            sys.gAgentCamera.setOrbitRightKey(get_orbit_rate());
            //gMorphView->orbitRight( get_orbit_rate() );
            return true;
        }

        private bool edit_avatar_spin_over(EKeystate s)
        {
            if (EKeystate.KEYSTATE_UP == s) return true;
            sys.gAgentCamera.setOrbitUpKey(get_orbit_rate());
            //gMorphView->orbitUp( get_orbit_rate() );
            return true;
        }

        private bool edit_avatar_spin_under(EKeystate s)
        {
            if (EKeystate.KEYSTATE_UP == s) return true;
            sys.gAgentCamera.setOrbitDownKey(get_orbit_rate());
            //gMorphView->orbitDown( get_orbit_rate() );
            return true;
        }

        private bool edit_avatar_move_forward(EKeystate s)
        {
            if (EKeystate.KEYSTATE_UP == s) return true;
            sys.gAgentCamera.setOrbitInKey(get_orbit_rate());
            //gMorphView->orbitIn();
            return true;
        }

        private bool edit_avatar_move_backward(EKeystate s)
        {
            if (EKeystate.KEYSTATE_UP == s) return true;
            sys.gAgentCamera.setOrbitOutKey(get_orbit_rate());
            //gMorphView->orbitOut();
            return true;
        }
    }

    /// <summary>
    /// Not Firestorm: a minimal JSON reader for the library's small JSON payloads (objects, arrays, strings, numbers as
    /// double, true / false / null). Throws FormatException on malformed input.
    /// </summary>
    public static class MiniJson
    {
        public static object Parse(string json)
        {
            if (json == null)
            {
                throw new FormatException("null");
            }
            int i = 0;
            object value = ParseValue(json, ref i);
            SkipWhite(json, ref i);
            if (i != json.Length)
            {
                throw new FormatException("trailing characters");
            }
            return value;
        }

        private static void SkipWhite(string s, ref int i)
        {
            while (i < s.Length && char.IsWhiteSpace(s[i]))
            {
                ++i;
            }
        }

        private static object ParseValue(string s, ref int i)
        {
            SkipWhite(s, ref i);
            if (i >= s.Length)
            {
                throw new FormatException("unexpected end");
            }
            char c = s[i];
            if (c == '{')
            {
                ++i;
                var obj = new Dictionary<string, object>(StringComparer.Ordinal);
                SkipWhite(s, ref i);
                if (i < s.Length && s[i] == '}')
                {
                    ++i;
                    return obj;
                }
                while (true)
                {
                    SkipWhite(s, ref i);
                    string key = ParseString(s, ref i);
                    SkipWhite(s, ref i);
                    Expect(s, ref i, ':');
                    obj[key] = ParseValue(s, ref i);
                    SkipWhite(s, ref i);
                    if (i < s.Length && s[i] == ',')
                    {
                        ++i;
                        continue;
                    }
                    Expect(s, ref i, '}');
                    return obj;
                }
            }
            if (c == '[')
            {
                ++i;
                var list = new List<object>();
                SkipWhite(s, ref i);
                if (i < s.Length && s[i] == ']')
                {
                    ++i;
                    return list;
                }
                while (true)
                {
                    list.Add(ParseValue(s, ref i));
                    SkipWhite(s, ref i);
                    if (i < s.Length && s[i] == ',')
                    {
                        ++i;
                        continue;
                    }
                    Expect(s, ref i, ']');
                    return list;
                }
            }
            if (c == '"')
            {
                return ParseString(s, ref i);
            }
            if (Literal(s, ref i, "true")) return true;
            if (Literal(s, ref i, "false")) return false;
            if (Literal(s, ref i, "null")) return null;
            int start = i;
            while (i < s.Length && (char.IsDigit(s[i]) || s[i] == '-' || s[i] == '+' || s[i] == '.' || s[i] == 'e' || s[i] == 'E'))
            {
                ++i;
            }
            if (i == start || !double.TryParse(s.Substring(start, i - start), NumberStyles.Float, CultureInfo.InvariantCulture, out double number))
            {
                throw new FormatException("bad value at " + start);
            }
            return number;
        }

        private static bool Literal(string s, ref int i, string word)
        {
            if (string.CompareOrdinal(s, i, word, 0, word.Length) == 0)
            {
                i += word.Length;
                return true;
            }
            return false;
        }

        private static void Expect(string s, ref int i, char c)
        {
            if (i >= s.Length || s[i] != c)
            {
                throw new FormatException("expected '" + c + "' at " + i);
            }
            ++i;
        }

        private static string ParseString(string s, ref int i)
        {
            Expect(s, ref i, '"');
            var sb = new StringBuilder();
            while (true)
            {
                if (i >= s.Length)
                {
                    throw new FormatException("unterminated string");
                }
                char c = s[i++];
                if (c == '"')
                {
                    return sb.ToString();
                }
                if (c != '\\')
                {
                    sb.Append(c);
                    continue;
                }
                if (i >= s.Length)
                {
                    throw new FormatException("bad escape");
                }
                char e = s[i++];
                switch (e)
                {
                    case '"': sb.Append('"'); break;
                    case '\\': sb.Append('\\'); break;
                    case '/': sb.Append('/'); break;
                    case 'b': sb.Append('\b'); break;
                    case 'f': sb.Append('\f'); break;
                    case 'n': sb.Append('\n'); break;
                    case 'r': sb.Append('\r'); break;
                    case 't': sb.Append('\t'); break;
                    case 'u':
                        if (i + 4 > s.Length || !int.TryParse(s.Substring(i, 4), NumberStyles.HexNumber, CultureInfo.InvariantCulture, out int code))
                        {
                            throw new FormatException("bad \\u escape");
                        }
                        sb.Append((char)code);
                        i += 4;
                        break;
                    default:
                        throw new FormatException("bad escape");
                }
            }
        }
    }
}
