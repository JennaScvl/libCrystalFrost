/*
 * libcrystalfrost - the renderer camera (cf_set_camera_control(2)). See cf_camera_mirror.h and "Renderer camera" in
 * include/libcrystalfrost.h.
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#include "llviewerprecompiledheaders.h"

#include "cf_camera_mirror.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstring>
#include <functional>
#include <map>
#include <vector>

#include "cf_event_queue.h"
#include "cf_json.h"
#include "cf_latest.h"
#include "cf_object_keys.h"
#include "cf_render_emit.h"
#include "cf_renderer_camera.h"

#include "aoengine.h"
#include "llagent.h"
#include "llagentcamera.h"
#include "llanimationstates.h"
#include "llappviewer.h"        // gDisconnected
#include "lldrawable.h"
#include "lldrawpoolalpha.h"
#include "llfloaterreg.h"
#include "llfocusmgr.h"
#include "llfollowcam.h"
#include "llfollowcamparams.h"
#include "llkeyboard.h"
#include "llmemory.h"
#include "llmenugl.h"
#include "llmorphview.h"
#include "llmotion.h"
#include "llmoveview.h"         // LLPanelStandStopFlying
#include "llselectmgr.h"
#include "lltool.h"
#include "lltoolfocus.h"
#include "lltoolmgr.h"
#include "llui.h"
#include "llviewercamera.h"
#include "llviewercontrol.h"
#include "llviewerdisplay.h"    // gTeleportDisplay
#include "llviewerinput.h"
#include "llviewerjointattachment.h"
#include "llviewermenu.h"       // gMenuHolder
#include "llviewerobject.h"
#include "llviewerobjectlist.h"
#include "llviewerregion.h"
#include "llviewerwindow.h"
#include "llvoavatarself.h"
#include "llwindow.h"
#include "llworld.h"
#include "pipeline.h"
#include "rlvactions.h"
#include "rlvhandler.h"

static_assert(sizeof(cf_camera_state) == 608, "cf_camera_state is 608 bytes (libcrystalfrost.h)");
static_assert(sizeof(cf_camera_object) == 136, "cf_camera_object is 136 bytes (libcrystalfrost.h)");
static_assert(sizeof(cf_camera_world) == 272, "cf_camera_world is 272 bytes (libcrystalfrost.h)");
static_assert(sizeof(cf_follow_cam_params) == 112, "cf_follow_cam_params is 112 bytes (libcrystalfrost.h)");
static_assert(CF_CAMERA_FIELD_COUNT <= 64, "cf_camera_state.changed has a bit per field");
static_assert(NUM_FOLLOWCAM_ATTRIBUTES == sizeof(cf_follow_cam_params::values) / sizeof(float),
              "cf_follow_cam_params.values has an entry per FOLLOWCAM_* attribute");
static_assert(TOTAL_CONTROLS == 32, "cf_camera_world.control_grabs has a bit per control");

namespace cf
{
    uint64_t objectKey(const LLViewerObject* object)
    {
        return object ? objectKey(object->getID()) : 0;
    }

    namespace
    {
        constexpr int32_t RENDERER_CAMERA = 2;     // cf_set_camera_control(2)

        // How long the library keeps a field it changed when the renderer does not acknowledge the event
        // (cf_camera_state.adopted_serial), seconds.
        constexpr F64 ACK_TIMEOUT = 0.5;

        // animation_timer_start is converted between clocks (see clockOffset()): changes smaller than this are noise.
        constexpr F64 TIMER_TOLERANCE = 1e-4;

        // mFrameAgent: LLAgent::updateAgentPosition()'s rotate(yaw) re-orthonormalizes the axes every frame (even
        // by 0), which moves the renderer's axes by a few float steps. Smaller changes are not the library's.
        constexpr F32 FRAME_AGENT_TOLERANCE = 1e-5f;

        // CF_CAMERA_* flags the renderer owns (CF_CAMERA_FIELD_FLAGS: DISCRETE except these).
        constexpr uint32_t CONTINUOUS_FLAGS = CF_CAMERA_ANIMATING | CF_CAMERA_SMOOTHING_STOP
                                            | CF_CAMERA_RLV_MAX_DIST | CF_CAMERA_RLV_MIN_DIST | CF_CAMERA_SHOW_AVATAR;
        // The flags the renderer may change (all but CF_CAMERA_INITIALIZED, the library's).
        constexpr uint32_t ADOPTABLE_FLAGS = CONTINUOUS_FLAGS | CF_CAMERA_FORCE_MOUSELOOK | CF_CAMERA_SIT_CAMERA_ENABLED
                                           | CF_CAMERA_FOCUS_ON_AVATAR | CF_CAMERA_ALLOW_CHANGE_TO_FOLLOW
                                           | CF_CAMERA_TRACK_FOCUS_OBJECT;
        // Requests in cf_set_camera_state()'s flags (not state).
        constexpr uint32_t REQUEST_FLAGS = CF_CAMERA_RESET_VIEW | CF_CAMERA_RESET_VIEW_CHANGE_CAMERA;

        constexpr uint64_t bit(int field)
        {
            return uint64_t(1) << field;
        }

        // CONTINUOUS and MIXED fields: adopted from every state (FLAGS: CONTINUOUS_FLAGS only).
        constexpr uint64_t CONTINUOUS_FIELDS =
              bit(CF_CAMERA_FIELD_FOCUS_OFFSET) | bit(CF_CAMERA_FIELD_FOCUS_OFFSET_TARGET)
            | bit(CF_CAMERA_FIELD_FOCUS_GLOBAL) | bit(CF_CAMERA_FIELD_FOCUS_TARGET_GLOBAL)
            | bit(CF_CAMERA_FIELD_SMOOTHING_GLOBAL) | bit(CF_CAMERA_FIELD_SMOOTHING_AGENT)
            | bit(CF_CAMERA_FIELD_ANIMATION_CAMERA_START) | bit(CF_CAMERA_FIELD_ANIMATION_FOCUS_START)
            | bit(CF_CAMERA_FIELD_PAN_FOCUS_DIFF) | bit(CF_CAMERA_FIELD_RLV_REF_GLOBAL)
            | bit(CF_CAMERA_FIELD_ANIMATION_TIMER_START) | bit(CF_CAMERA_FIELD_VIRTUAL_POSITION)
            | bit(CF_CAMERA_FIELD_LAG) | bit(CF_CAMERA_FIELD_UP_VECTOR) | bit(CF_CAMERA_FIELD_FOCUS_OBJECT_OFFSET)
            | bit(CF_CAMERA_FIELD_HUD_TARGET_ZOOM) | bit(CF_CAMERA_FIELD_ANIMATION_DURATION)
            | bit(CF_CAMERA_FIELD_FOV_ZOOM_FACTOR) | bit(CF_CAMERA_FIELD_CURRENT_FOV_ZOOM_FACTOR)
            | bit(CF_CAMERA_FIELD_CURRENT_DISTANCE) | bit(CF_CAMERA_FIELD_TARGET_DISTANCE)
            | bit(CF_CAMERA_FIELD_ZOOM_FRACTION) | bit(CF_CAMERA_FIELD_FOCUS_OBJECT_DIST)
            | bit(CF_CAMERA_FIELD_ORBIT_AROUND) | bit(CF_CAMERA_FIELD_ORBIT_OVER) | bit(CF_CAMERA_FIELD_ROLL_ANGLE)
            | bit(CF_CAMERA_FIELD_FLAGS) | bit(CF_CAMERA_FIELD_FRAME_AGENT) | bit(CF_CAMERA_FIELD_VIEW);

        constexpr uint64_t ALL_FIELDS = bit(CF_CAMERA_FIELD_COUNT) - 1;

        // The fields the renderer may change through `changed` (everything but the library's PICK).
        constexpr uint64_t ADOPTABLE_FIELDS = ALL_FIELDS & ~bit(CF_CAMERA_FIELD_PICK);

        // Motion clock (cf_frame.time): QueryPerformanceCounter seconds (as cf_session.cpp's motionClock()).
        F64 motionClock()
        {
            return std::chrono::duration<F64>(std::chrono::steady_clock::now().time_since_epoch()).count();
        }

        // LLFrameTimer::mStartTime (protected): a pointer to it formed through a derived class.
        struct FrameTimerStart : LLFrameTimer
        {
            static F64 LLFrameTimer::* member() { return &FrameTimerStart::mStartTime; }
        };

        // cf_frame clock seconds minus LLFrameTimer seconds (both QueryPerformanceCounter), measured once so that
        // a timer converted there and back is unchanged.
        F64 clockOffset()
        {
            static const F64 offset = motionClock()
                                    - (LLFrameTimer::getElapsedSeconds().value() + LLFrameTimer::getCurrentFrameTime());
            return offset;
        }

        template <class V> void put3(float out[3], const V& v)
        {
            out[0] = (float)v.mV[0]; out[1] = (float)v.mV[1]; out[2] = (float)v.mV[2];
        }
        void put3d(double out[3], const LLVector3d& v)
        {
            out[0] = v.mdV[0]; out[1] = v.mdV[1]; out[2] = v.mdV[2];
        }
        LLVector3 get3(const float in[3])
        {
            return LLVector3(in[0], in[1], in[2]);
        }
        LLVector3d get3d(const double in[3])
        {
            return LLVector3d(in[0], in[1], in[2]);
        }

        template <class T, size_t N> bool allFinite(const T (&values)[N])
        {
            for (size_t i = 0; i < N; ++i)
            {
                if (!std::isfinite(values[i]))
                {
                    return false;
                }
            }
            return true;
        }

        // Every number in a state from the renderer is finite (LLCoordFrame and the camera math assert on NaN).
        bool finiteState(const cf_camera_state& s)
        {
            return allFinite(s.camera_focus_offset) && allFinite(s.camera_focus_offset_target) && allFinite(s.focus_global)
                && allFinite(s.focus_target_global) && allFinite(s.camera_smoothing_last_position_global)
                && allFinite(s.camera_smoothing_last_position_agent) && allFinite(s.animation_camera_start_global)
                && allFinite(s.animation_focus_start_global) && allFinite(s.pan_focus_diff) && allFinite(s.rlv_ref_global)
                && std::isfinite(s.animation_timer_start) && allFinite(s.camera_collide_plane) && allFinite(s.init_sit_rot)
                && allFinite(s.third_person_head_offset) && allFinite(s.camera_virtual_position_agent) && allFinite(s.camera_lag)
                && allFinite(s.camera_up_vector) && allFinite(s.sit_camera_pos) && allFinite(s.sit_camera_focus)
                && allFinite(s.focus_object_offset) && std::isfinite(s.draw_distance) && std::isfinite(s.hud_target_zoom)
                && std::isfinite(s.hud_cur_zoom) && std::isfinite(s.animation_duration)
                && std::isfinite(s.camera_fov_zoom_factor) && std::isfinite(s.camera_current_fov_zoom_factor)
                && std::isfinite(s.current_camera_distance) && std::isfinite(s.target_camera_distance)
                && std::isfinite(s.camera_zoom_fraction) && std::isfinite(s.focus_object_dist)
                && std::isfinite(s.orbit_around_radians) && std::isfinite(s.orbit_over_angle)
                && std::isfinite(s.roll_angle) && allFinite(s.frame_agent_origin) && allFinite(s.frame_agent_at)
                && allFinite(s.frame_agent_left) && allFinite(s.frame_agent_up) && allFinite(s.camera_origin)
                && allFinite(s.camera_at) && allFinite(s.camera_up) && std::isfinite(s.camera_view)
                && std::isfinite(s.camera_near) && std::isfinite(s.camera_far)
                && allFinite(s.camera_offset_rear_view) && allFinite(s.focus_offset_rear_view);
        }

        template <class T, size_t N> bool same(const T (&a)[N], const T (&b)[N])
        {
            return std::equal(a, a + N, b);
        }

        template <size_t N> bool within(const float (&a)[N], const float (&b)[N], float tolerance)
        {
            for (size_t i = 0; i < N; ++i)
            {
                if (std::fabs(a[i] - b[i]) > tolerance)
                {
                    return false;
                }
            }
            return true;
        }

        // The fields that differ between two states (CF_CAMERA_FIELD_VIEW is never compared: the library no
        // longer computes the view).
        uint64_t differences(const cf_camera_state& a, const cf_camera_state& b)
        {
            uint64_t changed = 0;
            auto mark = [&](int field, bool equal) { if (!equal) changed |= bit(field); };
            mark(CF_CAMERA_FIELD_FOCUS_OFFSET, same(a.camera_focus_offset, b.camera_focus_offset));
            mark(CF_CAMERA_FIELD_FOCUS_OFFSET_TARGET, same(a.camera_focus_offset_target, b.camera_focus_offset_target));
            mark(CF_CAMERA_FIELD_FOCUS_GLOBAL, same(a.focus_global, b.focus_global));
            mark(CF_CAMERA_FIELD_FOCUS_TARGET_GLOBAL, same(a.focus_target_global, b.focus_target_global));
            mark(CF_CAMERA_FIELD_SMOOTHING_GLOBAL,
                 same(a.camera_smoothing_last_position_global, b.camera_smoothing_last_position_global));
            mark(CF_CAMERA_FIELD_SMOOTHING_AGENT,
                 same(a.camera_smoothing_last_position_agent, b.camera_smoothing_last_position_agent));
            mark(CF_CAMERA_FIELD_ANIMATION_CAMERA_START,
                 same(a.animation_camera_start_global, b.animation_camera_start_global));
            mark(CF_CAMERA_FIELD_ANIMATION_FOCUS_START,
                 same(a.animation_focus_start_global, b.animation_focus_start_global));
            mark(CF_CAMERA_FIELD_PAN_FOCUS_DIFF, same(a.pan_focus_diff, b.pan_focus_diff));
            mark(CF_CAMERA_FIELD_RLV_REF_GLOBAL, same(a.rlv_ref_global, b.rlv_ref_global));
            mark(CF_CAMERA_FIELD_ANIMATION_TIMER_START,
                 std::fabs(a.animation_timer_start - b.animation_timer_start) <= TIMER_TOLERANCE);
            mark(CF_CAMERA_FIELD_FOCUS_OBJECT, a.focus_object == b.focus_object);
            mark(CF_CAMERA_FIELD_SIT_CAMERA_REFERENCE, a.sit_camera_reference_object == b.sit_camera_reference_object);
            mark(CF_CAMERA_FIELD_COLLIDE_PLANE, same(a.camera_collide_plane, b.camera_collide_plane));
            mark(CF_CAMERA_FIELD_INIT_SIT_ROT, same(a.init_sit_rot, b.init_sit_rot));
            mark(CF_CAMERA_FIELD_THIRD_PERSON_HEAD_OFFSET, same(a.third_person_head_offset, b.third_person_head_offset));
            mark(CF_CAMERA_FIELD_VIRTUAL_POSITION,
                 same(a.camera_virtual_position_agent, b.camera_virtual_position_agent));
            mark(CF_CAMERA_FIELD_LAG, same(a.camera_lag, b.camera_lag));
            mark(CF_CAMERA_FIELD_UP_VECTOR, same(a.camera_up_vector, b.camera_up_vector));
            mark(CF_CAMERA_FIELD_SIT_CAMERA_POS, same(a.sit_camera_pos, b.sit_camera_pos));
            mark(CF_CAMERA_FIELD_SIT_CAMERA_FOCUS, same(a.sit_camera_focus, b.sit_camera_focus));
            mark(CF_CAMERA_FIELD_FOCUS_OBJECT_OFFSET, same(a.focus_object_offset, b.focus_object_offset));
            mark(CF_CAMERA_FIELD_DRAW_DISTANCE, a.draw_distance == b.draw_distance);
            mark(CF_CAMERA_FIELD_HUD_TARGET_ZOOM, a.hud_target_zoom == b.hud_target_zoom);
            mark(CF_CAMERA_FIELD_HUD_CUR_ZOOM, a.hud_cur_zoom == b.hud_cur_zoom);
            mark(CF_CAMERA_FIELD_ANIMATION_DURATION, a.animation_duration == b.animation_duration);
            mark(CF_CAMERA_FIELD_FOV_ZOOM_FACTOR, a.camera_fov_zoom_factor == b.camera_fov_zoom_factor);
            mark(CF_CAMERA_FIELD_CURRENT_FOV_ZOOM_FACTOR,
                 a.camera_current_fov_zoom_factor == b.camera_current_fov_zoom_factor);
            mark(CF_CAMERA_FIELD_CURRENT_DISTANCE, a.current_camera_distance == b.current_camera_distance);
            mark(CF_CAMERA_FIELD_TARGET_DISTANCE, a.target_camera_distance == b.target_camera_distance);
            mark(CF_CAMERA_FIELD_ZOOM_FRACTION, a.camera_zoom_fraction == b.camera_zoom_fraction);
            mark(CF_CAMERA_FIELD_FOCUS_OBJECT_DIST, a.focus_object_dist == b.focus_object_dist);
            mark(CF_CAMERA_FIELD_ORBIT_AROUND, a.orbit_around_radians == b.orbit_around_radians);
            mark(CF_CAMERA_FIELD_ORBIT_OVER, a.orbit_over_angle == b.orbit_over_angle);
            mark(CF_CAMERA_FIELD_ROLL_ANGLE, a.roll_angle == b.roll_angle);
            mark(CF_CAMERA_FIELD_CAMERA_MODE, a.camera_mode == b.camera_mode);
            mark(CF_CAMERA_FIELD_LAST_CAMERA_MODE, a.last_camera_mode == b.last_camera_mode);
            mark(CF_CAMERA_FIELD_CAMERA_PRESET, a.camera_preset == b.camera_preset);
            mark(CF_CAMERA_FIELD_FLAGS, a.flags == b.flags);
            // The axes only: the origin is the agent's position, the library's own.
            mark(CF_CAMERA_FIELD_FRAME_AGENT, within(a.frame_agent_at, b.frame_agent_at, FRAME_AGENT_TOLERANCE)
                                              && within(a.frame_agent_left, b.frame_agent_left, FRAME_AGENT_TOLERANCE)
                                              && within(a.frame_agent_up, b.frame_agent_up, FRAME_AGENT_TOLERANCE));
            mark(CF_CAMERA_FIELD_REAR_VIEW_OFFSETS, same(a.camera_offset_rear_view, b.camera_offset_rear_view)
                                                    && same(a.focus_offset_rear_view, b.focus_offset_rear_view));
            mark(CF_CAMERA_FIELD_PICK, a.pick_serial == b.pick_serial && a.pick_valid == b.pick_valid
                                       && a.pick_object == b.pick_object);
            return changed;
        }

        // Copies one field (or field group) of `from` into `to`.
        void copyField(cf_camera_state& to, const cf_camera_state& from, int field)
        {
            switch (field)
            {
            case CF_CAMERA_FIELD_FOCUS_OFFSET: std::copy_n(from.camera_focus_offset, 3, to.camera_focus_offset); break;
            case CF_CAMERA_FIELD_FOCUS_OFFSET_TARGET:
                std::copy_n(from.camera_focus_offset_target, 3, to.camera_focus_offset_target); break;
            case CF_CAMERA_FIELD_FOCUS_GLOBAL: std::copy_n(from.focus_global, 3, to.focus_global); break;
            case CF_CAMERA_FIELD_FOCUS_TARGET_GLOBAL: std::copy_n(from.focus_target_global, 3, to.focus_target_global); break;
            case CF_CAMERA_FIELD_SMOOTHING_GLOBAL:
                std::copy_n(from.camera_smoothing_last_position_global, 3, to.camera_smoothing_last_position_global); break;
            case CF_CAMERA_FIELD_SMOOTHING_AGENT:
                std::copy_n(from.camera_smoothing_last_position_agent, 3, to.camera_smoothing_last_position_agent); break;
            case CF_CAMERA_FIELD_ANIMATION_CAMERA_START:
                std::copy_n(from.animation_camera_start_global, 3, to.animation_camera_start_global); break;
            case CF_CAMERA_FIELD_ANIMATION_FOCUS_START:
                std::copy_n(from.animation_focus_start_global, 3, to.animation_focus_start_global); break;
            case CF_CAMERA_FIELD_PAN_FOCUS_DIFF: std::copy_n(from.pan_focus_diff, 3, to.pan_focus_diff); break;
            case CF_CAMERA_FIELD_RLV_REF_GLOBAL: std::copy_n(from.rlv_ref_global, 3, to.rlv_ref_global); break;
            case CF_CAMERA_FIELD_ANIMATION_TIMER_START: to.animation_timer_start = from.animation_timer_start; break;
            case CF_CAMERA_FIELD_FOCUS_OBJECT: to.focus_object = from.focus_object; break;
            case CF_CAMERA_FIELD_SIT_CAMERA_REFERENCE: to.sit_camera_reference_object = from.sit_camera_reference_object; break;
            case CF_CAMERA_FIELD_COLLIDE_PLANE: std::copy_n(from.camera_collide_plane, 4, to.camera_collide_plane); break;
            case CF_CAMERA_FIELD_INIT_SIT_ROT: std::copy_n(from.init_sit_rot, 4, to.init_sit_rot); break;
            case CF_CAMERA_FIELD_THIRD_PERSON_HEAD_OFFSET:
                std::copy_n(from.third_person_head_offset, 3, to.third_person_head_offset); break;
            case CF_CAMERA_FIELD_VIRTUAL_POSITION:
                std::copy_n(from.camera_virtual_position_agent, 3, to.camera_virtual_position_agent); break;
            case CF_CAMERA_FIELD_LAG: std::copy_n(from.camera_lag, 3, to.camera_lag); break;
            case CF_CAMERA_FIELD_UP_VECTOR: std::copy_n(from.camera_up_vector, 3, to.camera_up_vector); break;
            case CF_CAMERA_FIELD_SIT_CAMERA_POS: std::copy_n(from.sit_camera_pos, 3, to.sit_camera_pos); break;
            case CF_CAMERA_FIELD_SIT_CAMERA_FOCUS: std::copy_n(from.sit_camera_focus, 3, to.sit_camera_focus); break;
            case CF_CAMERA_FIELD_FOCUS_OBJECT_OFFSET: std::copy_n(from.focus_object_offset, 3, to.focus_object_offset); break;
            case CF_CAMERA_FIELD_DRAW_DISTANCE: to.draw_distance = from.draw_distance; break;
            case CF_CAMERA_FIELD_HUD_TARGET_ZOOM: to.hud_target_zoom = from.hud_target_zoom; break;
            case CF_CAMERA_FIELD_HUD_CUR_ZOOM: to.hud_cur_zoom = from.hud_cur_zoom; break;
            case CF_CAMERA_FIELD_ANIMATION_DURATION: to.animation_duration = from.animation_duration; break;
            case CF_CAMERA_FIELD_FOV_ZOOM_FACTOR: to.camera_fov_zoom_factor = from.camera_fov_zoom_factor; break;
            case CF_CAMERA_FIELD_CURRENT_FOV_ZOOM_FACTOR:
                to.camera_current_fov_zoom_factor = from.camera_current_fov_zoom_factor; break;
            case CF_CAMERA_FIELD_CURRENT_DISTANCE: to.current_camera_distance = from.current_camera_distance; break;
            case CF_CAMERA_FIELD_TARGET_DISTANCE: to.target_camera_distance = from.target_camera_distance; break;
            case CF_CAMERA_FIELD_ZOOM_FRACTION: to.camera_zoom_fraction = from.camera_zoom_fraction; break;
            case CF_CAMERA_FIELD_FOCUS_OBJECT_DIST: to.focus_object_dist = from.focus_object_dist; break;
            case CF_CAMERA_FIELD_ORBIT_AROUND: to.orbit_around_radians = from.orbit_around_radians; break;
            case CF_CAMERA_FIELD_ORBIT_OVER: to.orbit_over_angle = from.orbit_over_angle; break;
            case CF_CAMERA_FIELD_ROLL_ANGLE: to.roll_angle = from.roll_angle; break;
            case CF_CAMERA_FIELD_CAMERA_MODE: to.camera_mode = from.camera_mode; break;
            case CF_CAMERA_FIELD_LAST_CAMERA_MODE: to.last_camera_mode = from.last_camera_mode; break;
            case CF_CAMERA_FIELD_CAMERA_PRESET: to.camera_preset = from.camera_preset; break;
            case CF_CAMERA_FIELD_FLAGS: to.flags = from.flags; break;
            case CF_CAMERA_FIELD_FRAME_AGENT:
                std::copy_n(from.frame_agent_origin, 3, to.frame_agent_origin);
                std::copy_n(from.frame_agent_at, 3, to.frame_agent_at);
                std::copy_n(from.frame_agent_left, 3, to.frame_agent_left);
                std::copy_n(from.frame_agent_up, 3, to.frame_agent_up);
                break;
            case CF_CAMERA_FIELD_VIEW:
                std::copy_n(from.camera_origin, 3, to.camera_origin);
                std::copy_n(from.camera_at, 3, to.camera_at);
                std::copy_n(from.camera_up, 3, to.camera_up);
                to.camera_view = from.camera_view;
                to.camera_near = from.camera_near;
                to.camera_far = from.camera_far;
                break;
            case CF_CAMERA_FIELD_REAR_VIEW_OFFSETS:
                std::copy_n(from.camera_offset_rear_view, 3, to.camera_offset_rear_view);
                std::copy_n(from.focus_offset_rear_view, 3, to.focus_offset_rear_view);
                break;
            case CF_CAMERA_FIELD_PICK:
                to.pick_serial = from.pick_serial;
                to.pick_valid = from.pick_valid;
                to.pick_object = from.pick_object;
                break;
            default:
                break;
            }
        }

        void pushData(int32_t type, const void* data, size_t size)
        {
            Event event;
            event.type = type;
            event.data.resize(size);
            std::memcpy(event.data.data(), data, size);
            events().push(std::move(event));
        }

        // cf_set_camera_state()'s hand-off: the newest state, with the `changed` bits, control flags and requests of
        // every state the library has not picked up yet ORed in (the triple buffer only keeps the newest).
        struct Incoming
        {
            cf_camera_state state{};
            uint64_t        seq = 0;        // the writer's count, so the writer knows what the reader took
            uint64_t        changed = 0;
            uint32_t        control = 0;
            uint32_t        requests = 0;
        };

        // Everything the mirror keeps. The renderer's thread only touches `requested` and the writer side (incoming's
        // back slot, unconsumed, writerSeq); everything else is the network thread's.
        struct Mirror
        {
            Mirror() { unconsumed.reserve(MAX_UNCONSUMED + 1); }

            std::atomic<int32_t>  requested{ 0 };
            LatestValue<Incoming> incoming;
            std::atomic<uint64_t> consumedSeq{ 0 };     // the reader's: the newest seq it acquired

            // writer (renderer thread)
            struct Unconsumed
            {
                uint64_t seq;
                uint64_t changed;
                uint32_t control;
                uint32_t requests;
            };
            static constexpr size_t MAX_UNCONSUMED = 64;
            std::vector<Unconsumed> unconsumed;         // published, maybe not yet acquired
            uint64_t                writerSeq = 0;

            // network thread
            int32_t          mode = 0;
            bool             haveBaseline = false;
            cf_camera_state  baseline{};                // the camera as the renderer is known to have it
            uint32_t         serial = 0;                // CF_EVENT_CAMERA_STATE serial
            uint32_t         pendingSerial[CF_CAMERA_FIELD_COUNT] = {};
            F64              pendingSince[CF_CAMERA_FIELD_COUNT] = {};
            bool             warnedNotFinite = false;

            // cf_camera_pick()'s answers (the hit object, for findObject())
            LLPointer<LLViewerObject> pickObject;

            std::vector<uint8_t> lastWorld;
            std::map<LLUUID, cf_follow_cam_params> lastFollowCams;
            std::vector<LLUUID>  lastFollowStack;
            std::atomic<bool>    keyBindingsDirty{ true };
        };

        Mirror& mirror()
        {
            static Mirror instance;
            return instance;
        }

        // The object with an fs object key: the ones the camera reads first, then every object.
        LLViewerObject* findObject(uint64_t key)
        {
            if (key == 0)
            {
                return nullptr;
            }
            std::vector<LLViewerObject*> candidates;
            if (isAgentAvatarValid())
            {
                candidates.push_back(gAgentAvatarp);
                if (LLViewerObject* seat = static_cast<LLViewerObject*>(gAgentAvatarp->getParent()))
                {
                    candidates.push_back(seat);
                    candidates.push_back(seat->getRootEdit());
                }
            }
            candidates.push_back(gAgentCamera.getFocusObject().get());
            candidates.push_back(mirror().pickObject.get());
            if (gViewerWindow)
            {
                candidates.push_back(gViewerWindow->getLastPick().getObject());
            }
            for (LLViewerObject* object : candidates)
            {
                if (object && objectKey(object) == key)
                {
                    return object;
                }
            }
            for (S32 i = 0; i < gObjectList.getNumObjects(); ++i)
            {
                LLViewerObject* object = gObjectList.getObject(i);
                if (object && !object->isDead() && objectKey(object) == key)
                {
                    return object;
                }
            }
            return nullptr;
        }

        // cf_camera_pick's answer (libcrystalfrost): LLPickInfo as fetchResults() left it, for the renderer's
        // LLToolCamera::pickCallback(), which sets the focus. The library sets nothing.
        std::function<void(const cf_camera_pick_result&)> sPickAnswer;
        uint32_t sPickRequestId = 0;

        void cameraPickCallback(const LLPickInfo& pick_info)
        {
            Mirror& m = mirror();
            m.pickObject = pick_info.getObject();   // findObject() looks here first for the focus the renderer sets

            cf_camera_pick_result result{};
            result.request_id = sPickRequestId;
            result.pick_type = (int32_t)pick_info.mPickType;
            result.x = pick_info.mMousePt.mX;
            result.y = pick_info.mMousePt.mY;
            result.mask = (uint32_t)pick_info.mKeyMask;
            result.object_key = objectKey(pick_info.getObject());
            put3d(result.pos_global, pick_info.mPosGlobal);
            put3(result.object_offset, pick_info.mObjectOffset);
            if (sPickAnswer)
            {
                sPickAnswer(result);
            }
        }
    }

    // The private camera state of LLAgentCamera, LLAgent and LLFollowCamMgr (their headers befriend this).
    struct CameraMirrorAccess
    {
        // The library's camera as an cf_camera_state (serial, adopted_serial, changed and control_flags 0).
        static void read(cf_camera_state& s)
        {
            const LLAgentCamera& c = gAgentCamera;
            s = cf_camera_state{};
            put3d(s.camera_focus_offset, c.mCameraFocusOffset);
            put3d(s.camera_focus_offset_target, c.mCameraFocusOffsetTarget);
            put3d(s.focus_global, c.mFocusGlobal);
            put3d(s.focus_target_global, c.mFocusTargetGlobal);
            put3d(s.camera_smoothing_last_position_global, c.mCameraSmoothingLastPositionGlobal);
            put3d(s.camera_smoothing_last_position_agent, c.mCameraSmoothingLastPositionAgent);
            put3d(s.animation_camera_start_global, c.mAnimationCameraStartGlobal);
            put3d(s.animation_focus_start_global, c.mAnimationFocusStartGlobal);
            put3d(s.pan_focus_diff, c.mPanFocusDiff);
            put3d(s.rlv_ref_global, c.m_posRlvRefGlobal);
            s.animation_timer_start = c.mAnimationTimer.*FrameTimerStart::member() + clockOffset();
            s.focus_object = objectKey(c.mFocusObject.get());
            s.sit_camera_reference_object = objectKey(c.mSitCameraReferenceObject.get());
            for (S32 i = 0; i < 4; ++i)
            {
                s.camera_collide_plane[i] = c.mCameraCollidePlane.mV[i];
                s.init_sit_rot[i] = c.mInitSitRot.mQ[i];
            }
            put3(s.third_person_head_offset, c.mThirdPersonHeadOffset);
            put3(s.camera_virtual_position_agent, c.mCameraVirtualPositionAgent);
            put3(s.camera_lag, c.mCameraLag);
            put3(s.camera_up_vector, c.mCameraUpVector);
            put3(s.sit_camera_pos, c.mSitCameraPos);
            put3(s.sit_camera_focus, c.mSitCameraFocus);
            put3(s.focus_object_offset, c.mFocusObjectOffset);
            s.draw_distance = c.mDrawDistance;
            s.hud_target_zoom = c.mHUDTargetZoom;
            s.hud_cur_zoom = c.mHUDCurZoom;
            s.animation_duration = c.mAnimationDuration;
            s.camera_fov_zoom_factor = c.mCameraFOVZoomFactor;
            s.camera_current_fov_zoom_factor = c.mCameraCurrentFOVZoomFactor;
            s.current_camera_distance = c.mCurrentCameraDistance;
            s.target_camera_distance = c.mTargetCameraDistance;
            s.camera_zoom_fraction = c.mCameraZoomFraction;
            s.focus_object_dist = c.mFocusObjectDist;
            s.orbit_around_radians = c.mOrbitAroundRadians;
            s.orbit_over_angle = c.mOrbitOverAngle;
            s.roll_angle = c.mRollAngle;
            s.camera_mode = (int32_t)c.mCameraMode;
            s.last_camera_mode = (int32_t)c.mLastCameraMode;
            s.camera_preset = (int32_t)c.mCameraPreset;
            uint32_t flags = 0;
            if (c.mInitialized)         flags |= CF_CAMERA_INITIALIZED;
            if (c.mForceMouselook)      flags |= CF_CAMERA_FORCE_MOUSELOOK;
            if (c.mCameraAnimating)     flags |= CF_CAMERA_ANIMATING;
            if (c.mCameraSmoothingStop) flags |= CF_CAMERA_SMOOTHING_STOP;
            if (c.mSitCameraEnabled)    flags |= CF_CAMERA_SIT_CAMERA_ENABLED;
            if (c.mFocusOnAvatar)       flags |= CF_CAMERA_FOCUS_ON_AVATAR;
            if (c.mAllowChangeToFollow) flags |= CF_CAMERA_ALLOW_CHANGE_TO_FOLLOW;
            if (c.mTrackFocusObject)    flags |= CF_CAMERA_TRACK_FOCUS_OBJECT;
            if (c.m_fRlvMaxDist)        flags |= CF_CAMERA_RLV_MAX_DIST;
            if (c.m_fRlvMinDist)        flags |= CF_CAMERA_RLV_MIN_DIST;
            if (gAgent.mShowAvatar)     flags |= CF_CAMERA_SHOW_AVATAR;
            s.flags = flags;

            const LLCoordFrame& frame = gAgent.mFrameAgent;
            put3(s.frame_agent_origin, frame.getOrigin());
            put3(s.frame_agent_at, frame.getAtAxis());
            put3(s.frame_agent_left, frame.getLeftAxis());
            put3(s.frame_agent_up, frame.getUpAxis());

            if (LLViewerCamera::instanceExists())
            {
                const LLViewerCamera* camera = LLViewerCamera::getInstance();
                put3(s.camera_origin, camera->getOrigin());
                put3(s.camera_at, camera->getAtAxis());
                put3(s.camera_up, camera->getUpAxis());
                s.camera_view = camera->getView();
                s.camera_near = camera->getNear();
                s.camera_far = camera->getFar();
            }

            // pick_serial / pick_valid / pick_object: unused since API 63 (CF_EVENT_CAMERA_PICK answers), 0

            static LLCachedControl<LLVector3> camera_offset_rear_view(gSavedSettings, "CameraOffsetRearView");
            static LLCachedControl<LLVector3d> focus_offset_rear_view(gSavedSettings, "FocusOffsetRearView");
            put3(s.camera_offset_rear_view, (LLVector3)camera_offset_rear_view);
            put3(s.focus_offset_rear_view, LLVector3((LLVector3d)focus_offset_rear_view));
        }

        // The renderer's values of `fields` into the library's camera, except CAMERA_MODE and LAST_CAMERA_MODE
        // (adoptModes()). For FLAGS, `discrete_flags` says whether the renderer changed them (else only the
        // CONTINUOUS_FLAGS are adopted).
        static void adopt(const cf_camera_state& s, uint64_t fields, bool discrete_flags)
        {
            LLAgentCamera& c = gAgentCamera;
            auto has = [fields](int field) { return (fields & bit(field)) != 0; };
            if (has(CF_CAMERA_FIELD_FOCUS_OFFSET))           c.mCameraFocusOffset = get3d(s.camera_focus_offset);
            if (has(CF_CAMERA_FIELD_FOCUS_OFFSET_TARGET))    c.mCameraFocusOffsetTarget = get3d(s.camera_focus_offset_target);
            if (has(CF_CAMERA_FIELD_FOCUS_GLOBAL))           c.mFocusGlobal = get3d(s.focus_global);
            if (has(CF_CAMERA_FIELD_FOCUS_TARGET_GLOBAL))    c.mFocusTargetGlobal = get3d(s.focus_target_global);
            if (has(CF_CAMERA_FIELD_SMOOTHING_GLOBAL))
            {
                c.mCameraSmoothingLastPositionGlobal = get3d(s.camera_smoothing_last_position_global);
            }
            if (has(CF_CAMERA_FIELD_SMOOTHING_AGENT))
            {
                c.mCameraSmoothingLastPositionAgent = get3d(s.camera_smoothing_last_position_agent);
            }
            if (has(CF_CAMERA_FIELD_ANIMATION_CAMERA_START))
            {
                c.mAnimationCameraStartGlobal = get3d(s.animation_camera_start_global);
            }
            if (has(CF_CAMERA_FIELD_ANIMATION_FOCUS_START))
            {
                c.mAnimationFocusStartGlobal = get3d(s.animation_focus_start_global);
            }
            if (has(CF_CAMERA_FIELD_PAN_FOCUS_DIFF))         c.mPanFocusDiff = get3d(s.pan_focus_diff);
            if (has(CF_CAMERA_FIELD_RLV_REF_GLOBAL))         c.m_posRlvRefGlobal = get3d(s.rlv_ref_global);
            if (has(CF_CAMERA_FIELD_ANIMATION_TIMER_START))
            {
                c.mAnimationTimer.*FrameTimerStart::member() = s.animation_timer_start - clockOffset();
            }
            if (has(CF_CAMERA_FIELD_FOCUS_OBJECT))           c.mFocusObject = findObject(s.focus_object);
            if (has(CF_CAMERA_FIELD_SIT_CAMERA_REFERENCE))
            {
                c.mSitCameraReferenceObject = findObject(s.sit_camera_reference_object);
            }
            if (has(CF_CAMERA_FIELD_COLLIDE_PLANE))
            {
                c.mCameraCollidePlane.set(s.camera_collide_plane[0], s.camera_collide_plane[1],
                                          s.camera_collide_plane[2], s.camera_collide_plane[3]);
            }
            if (has(CF_CAMERA_FIELD_INIT_SIT_ROT))
            {
                c.mInitSitRot.set(s.init_sit_rot[0], s.init_sit_rot[1], s.init_sit_rot[2], s.init_sit_rot[3]);
            }
            if (has(CF_CAMERA_FIELD_THIRD_PERSON_HEAD_OFFSET)) c.mThirdPersonHeadOffset = get3(s.third_person_head_offset);
            if (has(CF_CAMERA_FIELD_VIRTUAL_POSITION))       c.mCameraVirtualPositionAgent = get3(s.camera_virtual_position_agent);
            if (has(CF_CAMERA_FIELD_LAG))                    c.mCameraLag = get3(s.camera_lag);
            if (has(CF_CAMERA_FIELD_UP_VECTOR))              c.mCameraUpVector = get3(s.camera_up_vector);
            if (has(CF_CAMERA_FIELD_SIT_CAMERA_POS))         c.mSitCameraPos = get3(s.sit_camera_pos);
            if (has(CF_CAMERA_FIELD_SIT_CAMERA_FOCUS))       c.mSitCameraFocus = get3(s.sit_camera_focus);
            if (has(CF_CAMERA_FIELD_FOCUS_OBJECT_OFFSET))    c.mFocusObjectOffset = get3(s.focus_object_offset);
            if (has(CF_CAMERA_FIELD_DRAW_DISTANCE))          c.mDrawDistance = s.draw_distance;
            if (has(CF_CAMERA_FIELD_HUD_TARGET_ZOOM))        c.mHUDTargetZoom = s.hud_target_zoom;
            if (has(CF_CAMERA_FIELD_HUD_CUR_ZOOM))           c.mHUDCurZoom = s.hud_cur_zoom;
            if (has(CF_CAMERA_FIELD_ANIMATION_DURATION))     c.mAnimationDuration = s.animation_duration;
            if (has(CF_CAMERA_FIELD_FOV_ZOOM_FACTOR))        c.mCameraFOVZoomFactor = s.camera_fov_zoom_factor;
            if (has(CF_CAMERA_FIELD_CURRENT_FOV_ZOOM_FACTOR))
            {
                c.mCameraCurrentFOVZoomFactor = s.camera_current_fov_zoom_factor;
            }
            if (has(CF_CAMERA_FIELD_CURRENT_DISTANCE))       c.mCurrentCameraDistance = s.current_camera_distance;
            if (has(CF_CAMERA_FIELD_TARGET_DISTANCE))        c.mTargetCameraDistance = s.target_camera_distance;
            if (has(CF_CAMERA_FIELD_ZOOM_FRACTION))          c.mCameraZoomFraction = s.camera_zoom_fraction;
            if (has(CF_CAMERA_FIELD_FOCUS_OBJECT_DIST))      c.mFocusObjectDist = s.focus_object_dist;
            if (has(CF_CAMERA_FIELD_ORBIT_AROUND))           c.mOrbitAroundRadians = s.orbit_around_radians;
            if (has(CF_CAMERA_FIELD_ORBIT_OVER))             c.mOrbitOverAngle = s.orbit_over_angle;
            if (has(CF_CAMERA_FIELD_ROLL_ANGLE))             c.mRollAngle = s.roll_angle;
            if (has(CF_CAMERA_FIELD_CAMERA_PRESET) && s.camera_preset != (int32_t)c.mCameraPreset)
            {
                // llagentcamera.cpp switchCameraPreset(): the preset is saved (the camera math is the renderer's)
                c.mCameraPreset = (ECameraPreset)s.camera_preset;
                gSavedSettings.setU32("CameraPresetType", c.mCameraPreset);
            }
            if (has(CF_CAMERA_FIELD_FLAGS))
            {
                const uint32_t flags = s.flags & (discrete_flags ? ADOPTABLE_FLAGS : CONTINUOUS_FLAGS);
                c.mCameraAnimating = (flags & CF_CAMERA_ANIMATING) != 0;
                c.mCameraSmoothingStop = (flags & CF_CAMERA_SMOOTHING_STOP) != 0;
                c.m_fRlvMaxDist = (flags & CF_CAMERA_RLV_MAX_DIST) != 0;
                c.m_fRlvMinDist = (flags & CF_CAMERA_RLV_MIN_DIST) != 0;
                gAgent.setShowAvatar((flags & CF_CAMERA_SHOW_AVATAR) != 0);
                if (discrete_flags)
                {
                    c.mForceMouselook = (flags & CF_CAMERA_FORCE_MOUSELOOK) != 0;
                    c.mSitCameraEnabled = (flags & CF_CAMERA_SIT_CAMERA_ENABLED) != 0;
                    c.mFocusOnAvatar = (flags & CF_CAMERA_FOCUS_ON_AVATAR) != 0;
                    c.mAllowChangeToFollow = (flags & CF_CAMERA_ALLOW_CHANGE_TO_FOLLOW) != 0;
                    c.mTrackFocusObject = (flags & CF_CAMERA_TRACK_FOCUS_OBJECT) != 0;
                }
            }
            if (has(CF_CAMERA_FIELD_FRAME_AGENT))
            {
                // The facing only: the frame's origin is the agent's position (the library's).
                const LLVector3 at = get3(s.frame_agent_at);
                const LLVector3 left = get3(s.frame_agent_left);
                const LLVector3 up = get3(s.frame_agent_up);
                if (!at.isNull() && !left.isNull() && !up.isNull())
                {
                    gAgent.mFrameAgent.setAxes(at, left, up);
                }
            }
            if (has(CF_CAMERA_FIELD_VIEW) && LLViewerCamera::instanceExists())
            {
                // llagentcamera.cpp updateCamera(): updateCameraLocation(), then setView(getDefaultFOV() / (1 + zoom));
                // the renderer computed both. The default FOV stays the CameraAngle setting's.
                LLViewerCamera* camera = LLViewerCamera::getInstance();
                if (s.camera_view > 0.f)
                {
                    camera->setView(s.camera_view);
                }
                if (s.camera_near > 0.f)
                {
                    camera->setNear(s.camera_near);
                }
                camera->setFromRenderer(get3(s.camera_origin), get3(s.camera_at), get3(s.camera_up), 0.f,
                                        camera->getAspect(), camera->getViewHeightInPixels(),
                                        s.camera_far > 0.f ? s.camera_far : camera->getFar());
            }
            if (has(CF_CAMERA_FIELD_REAR_VIEW_OFFSETS))
            {
                // llagentcamera.cpp handleScrollWheel(): shift / ctrl + wheel move these settings
                const LLVector3 camera_offset = get3(s.camera_offset_rear_view);
                const LLVector3 focus_offset = get3(s.focus_offset_rear_view);
                if (gSavedSettings.getVector3("CameraOffsetRearView") != camera_offset)
                {
                    gSavedSettings.setVector3("CameraOffsetRearView", camera_offset);
                }
                if (LLVector3(gSavedSettings.getVector3d("FocusOffsetRearView")) != focus_offset)
                {
                    gSavedSettings.setVector3d("FocusOffsetRearView", LLVector3d(focus_offset));
                }
            }
        }

        // The renderer changed the camera mode (and / or finished a transition): the mode is adopted, then what the
        // changeCameraTo*() functions do besides the camera math, and endAnimationUpdateUI() for a finished
        // transition. A last mode for another mode than the library's (a mode change of the library's the renderer
        // has not adopted yet) is not taken.
        static void adoptModes(const cf_camera_state& s, bool mode_changed, bool last_changed)
        {
            LLAgentCamera& c = gAgentCamera;
            const ECameraMode new_mode = (ECameraMode)llclamp(s.camera_mode, (S32)CAMERA_MODE_THIRD_PERSON, (S32)CAMERA_MODE_FOLLOW);
            const ECameraMode new_last = (ECameraMode)llclamp(s.last_camera_mode, (S32)CAMERA_MODE_THIRD_PERSON, (S32)CAMERA_MODE_FOLLOW);
            if (mode_changed && new_mode != c.mCameraMode)
            {
                // updateLastCamera(); mCameraMode = new mode;
                c.mLastCameraMode = c.mCameraMode;
                c.mCameraMode = new_mode;
                modeChanged(new_mode);
            }
            if (last_changed && c.mCameraMode == new_mode)
            {
                if (new_last == new_mode && c.mLastCameraMode != c.mCameraMode)
                {
                    // the renderer finished the transition (updateCamera(): ...animation complete)
                    gAgent.endAnimationUpdateUI();
                    if (c.mLastCameraMode != c.mCameraMode)
                    {
                        c.mLastCameraMode = new_last;   // endAnimationUpdateUI() bailed out (no UI yet)
                    }
                }
                else
                {
                    c.mLastCameraMode = new_last;
                }
            }
        }

        // llagentcamera.cpp changeCameraToMouselook / Follow / ThirdPerson / CustomizeAvatar, the parts that are not
        // the camera math (which the renderer ran), verbatim, for a mode the renderer switched to.
        static void modeChanged(ECameraMode mode)
        {
            switch (mode)
            {
            case CAMERA_MODE_MOUSELOOK:
                // visibility changes at end of animation
                gViewerWindow->getWindow()->resetBusyCount();

                // Menus should not remain open on switching to mouselook...
                LLMenuGL::sMenuContainer->hideMenus();
                LLUI::getInstance()->clearPopups();

                // unpause avatar animation
                gAgent.unpauseAnimation();

                // CF-CUT(TOOLS) the camera mode's toolset is the renderer's (unity/Runtime/Tools/LLToolMgr.cs, ToolManager): LLToolMgr::getInstance()->setCurrentToolset(gMouselookToolset);
                if (isAgentAvatarValid())
                {
                    gAgentAvatarp->stopMotion(ANIM_AGENT_BODY_NOISE);
                    gAgentAvatarp->stopMotion(ANIM_AGENT_BREATHE_ROT);
                }

                LLSelectMgr::getInstance()->deselectAll();

                gFocusMgr.setKeyboardFocus(NULL);
                // <FS:Zi> Animation Overrider
                AOEngine::getInstance()->inMouselook(true);
                gAgent.setControlFlags(AGENT_CONTROL_MOUSELOOK);
                break;

            case CAMERA_MODE_FOLLOW:
                // <FS:Zi> Animation Overrider
                AOEngine::getInstance()->inMouselook(false);

                if (gBasicToolset)
                {
                    // CF-CUT(TOOLS) the camera mode's toolset is the renderer's (unity/Runtime/Tools/LLToolMgr.cs, ToolManager): LLToolMgr::getInstance()->setCurrentToolset(gBasicToolset);
                }

                if (isAgentAvatarValid())
                {
                    // SL-315
                    gAgentAvatarp->mPelvisp->setPosition(LLVector3::zero);
                    gAgentAvatarp->startMotion( ANIM_AGENT_BODY_NOISE );
                    gAgentAvatarp->startMotion( ANIM_AGENT_BREATHE_ROT );
                }

                // unpause avatar animation
                gAgent.unpauseAnimation();

                gAgent.clearControlFlags(AGENT_CONTROL_MOUSELOOK);
                break;

            case CAMERA_MODE_THIRD_PERSON:
                gViewerWindow->getWindow()->resetBusyCount();

                if (isAgentAvatarValid())
                {
                    if (!gAgentAvatarp->isSitting())
                    {
                        // SL-315
                        gAgentAvatarp->mPelvisp->setPosition(LLVector3::zero);
                    }
                    gAgentAvatarp->startMotion(ANIM_AGENT_BODY_NOISE);
                    gAgentAvatarp->startMotion(ANIM_AGENT_BREATHE_ROT);
                }

                // unpause avatar animation
                gAgent.unpauseAnimation();

                if (gBasicToolset)
                {
                    // CF-CUT(TOOLS) the camera mode's toolset is the renderer's (unity/Runtime/Tools/LLToolMgr.cs, ToolManager): LLToolMgr::getInstance()->setCurrentToolset(gBasicToolset);
                }
                // <FS:Zi> Animation Overrider
                AOEngine::getInstance()->inMouselook(false);
                gAgent.clearControlFlags(AGENT_CONTROL_MOUSELOOK);
                break;

            case CAMERA_MODE_CUSTOMIZE_AVATAR:
                gAgent.standUp(); // force stand up
                gViewerWindow->getWindow()->resetBusyCount();

                if (LLSelectMgr::getInstance()->getSelection()->isAttachment())
                {
                    LLSelectMgr::getInstance()->deselectAll();
                }

                if (gFaceEditToolset)
                {
                    // CF-CUT(TOOLS) the camera mode's toolset is the renderer's (unity/Runtime/Tools/LLToolMgr.cs, ToolManager): LLToolMgr::getInstance()->setCurrentToolset(gFaceEditToolset);
                }

                gAgent.clearControlFlags(AGENT_CONTROL_MOUSELOOK);

                gFocusMgr.setKeyboardFocus( NULL );
                gFocusMgr.setMouseCapture( NULL );
                if( gMorphView )
                {
                    gMorphView->setVisible( true );
                }

                if (isAgentAvatarValid())
                {
                    gAgent.sendAnimationRequest(ANIM_AGENT_CUSTOMIZE, ANIM_REQUEST_START);
                    gAgent.setCustomAnim(true);
                    gAgentAvatarp->startMotion(ANIM_AGENT_CUSTOMIZE);
                }
                break;
            }
        }

        // llagentcamera.cpp resetView(), the parts that are not the camera (the renderer ran resetView()).
        static void resetViewRan(bool change_camera)
        {
            if (gDisconnected)
            {
                return;
            }

            if (gAgent.getAutoPilot())
            {
                gAgent.stopAutoPilot(true);
            }

            LLSelectMgr::getInstance()->unhighlightAll();

            // force deselect when walking and attachment is selected
            // this is so people don't wig out when their avatar moves without animating
            if (LLSelectMgr::getInstance()->getSelection()->isAttachment())
            {
                LLSelectMgr::getInstance()->deselectAll();
            }

            if (gMenuHolder != NULL)
            {
                // Hide all popup menus
                gMenuHolder->hideMenus();
            }

            if (change_camera)
            {
                // changeCameraToDefault(): HideUIControls
                if (gSavedSettings.getBOOL("HideUIControls"))
                {
                    gViewerWindow->setUIVisibility(false);
                    LLPanelStandStopFlying::getInstance()->setVisible(false);
                }

                {
                    LLFloaterReg::hideInstance("build");

                    // Switch back to basic toolset
                    // CF-CUT(TOOLS) the camera mode's toolset is the renderer's (unity/Runtime/Tools/LLToolMgr.cs, ToolManager): LLToolMgr::getInstance()->setCurrentToolset(gBasicToolset);
                }

                gViewerWindow->showCursor();
            }

            if (LLSelectMgr::getInstance()->mAllowSelectAvatar)
            {
                // resetting camera also resets position overrides in debug mode 'AllowSelectAvatar'
                LLObjectSelectionHandle selected_handle = LLSelectMgr::getInstance()->getSelection();
                if (selected_handle->getObjectCount() == 1
                    && selected_handle->getFirstObject() != NULL
                    && selected_handle->getFirstObject()->isAvatar())
                {
                    LLSelectMgr::getInstance()->resetObjectOverrides(selected_handle);
                }
            }
        }

        // llagentcamera.cpp LLAgentCamera::updateCamera(), the parts that are not the camera, verbatim: in renderer
        // camera mode the renderer runs updateCamera() (its mode transitions included, reported in its states).
        static void updateTransitions()
        {
            LLAgentCamera& c = gAgentCamera;

            if (c.mCameraAnimating)
            {
                if (isAgentAvatarValid() && (c.mCameraMode != CAMERA_MODE_MOUSELOOK))
                {
                    gAgentAvatarp->updateAttachmentVisibility(c.mCameraMode);
                }
            }
            else
            {
                // ...animation complete (libcrystalfrost: a transition the renderer ended without reporting
                // last_camera_mode; endAnimationUpdateUI() does nothing once mLastCameraMode == mCameraMode)
                gAgent.endAnimationUpdateUI();
            }

            if (!LLViewerCamera::instanceExists())
            {
                return;
            }
            // libcrystalfrost: the camera's position is the renderer's (adopted at the frame's start)
            const LLVector3 position_agent = LLViewerCamera::getInstance()->getOrigin();

            // follow camera when in customize mode
            if (c.cameraCustomizeAvatar())
            {
                c.setLookAt(LOOKAT_TARGET_FOCUS, NULL, position_agent);
            }

            // update the travel distance stat
            // this isn't directly related to the camera
            // but this seemed like the best place to do this
            LLVector3d global_pos = gAgent.getPositionGlobal();
            if (!gAgent.getLastPositionGlobal().isExactlyZero())
            {
                LLVector3d delta = global_pos - gAgent.getLastPositionGlobal();
                gAgent.setDistanceTraveled(gAgent.getDistanceTraveled() + delta.magVec());
            }
            gAgent.setLastPositionGlobal(global_pos);

            if (LLVOAvatar::sVisibleInFirstPerson && isAgentAvatarValid() && !gAgentAvatarp->isSitting() && c.cameraMouselook())
            {
                LLVector3 head_pos = gAgentAvatarp->mHeadp->getWorldPosition() +
                    LLVector3(0.08f, 0.f, 0.05f) * gAgentAvatarp->mHeadp->getWorldRotation() +
                    LLVector3(0.1f, 0.f, 0.f) * gAgentAvatarp->mPelvisp->getWorldRotation();
                LLVector3 diff = position_agent - head_pos;
                diff *= ~gAgentAvatarp->mRoot->getWorldRotation();

                LLJoint* torso_joint = gAgentAvatarp->mTorsop;
                LLJoint* chest_joint = gAgentAvatarp->mChestp;
                LLVector3 torso_scale = torso_joint->getScale();
                LLVector3 chest_scale = chest_joint->getScale();

                // SL-315
                gAgentAvatarp->mPelvisp->setPosition(gAgentAvatarp->mPelvisp->getPosition() + diff);

                gAgentAvatarp->mRoot->updateWorldMatrixChildren();

                for (LLVOAvatar::attachment_map_t::iterator iter = gAgentAvatarp->mAttachmentPoints.begin();
                     iter != gAgentAvatarp->mAttachmentPoints.end(); )
                {
                    LLVOAvatar::attachment_map_t::iterator curiter = iter++;
                    LLViewerJointAttachment* attachment = curiter->second;
                    for (LLViewerJointAttachment::attachedobjs_vec_t::iterator attachment_iter = attachment->mAttachedObjects.begin();
                         attachment_iter != attachment->mAttachedObjects.end();
                         ++attachment_iter)
                    {
                        LLViewerObject *attached_object = attachment_iter->get();
                        if (attached_object && !attached_object->isDead() && attached_object->mDrawable.notNull())
                        {
                            // clear any existing "early" movements of attachment
                            attached_object->mDrawable->clearState(LLDrawable::EARLY_MOVE);
                            gPipeline.updateMoveNormalAsync(attached_object->mDrawable);
                        }
                    }
                }

                torso_joint->setScale(torso_scale);
                chest_joint->setScale(chest_scale);
            }
        }

        // LLFollowCamMgr's parameters per object (cf_follow_cam_params) and its active stack, bottom to top.
        static void followCams(std::map<LLUUID, cf_follow_cam_params>& params, std::vector<LLUUID>& stack)
        {
            params.clear();
            stack.clear();
            if (!LLFollowCamMgr::instanceExists())
            {
                return;
            }
            const LLFollowCamMgr* manager = LLFollowCamMgr::getInstance();
            std::map<const LLFollowCamParams*, LLUUID> ids;
            for (const auto& entry : manager->mParamMap)
            {
                ids[entry.second] = entry.first;
            }
            for (const LLFollowCamParams* on_stack : manager->mParamStack)
            {
                auto it = ids.find(on_stack);
                if (it != ids.end())
                {
                    stack.push_back(it->second);
                }
            }
            for (const auto& entry : manager->mParamMap)
            {
                const LLFollowCamParams* p = entry.second;
                if (!p)
                {
                    continue;
                }
                cf_follow_cam_params out{};
                out.object = objectKey(entry.first);
                out.active = 1;
                float* v = out.values;
                v[FOLLOWCAM_PITCH] = p->getPitch();
                const LLVector3 focus_offset = p->getFocusOffset();
                v[FOLLOWCAM_FOCUS_OFFSET_X] = focus_offset.mV[VX];
                v[FOLLOWCAM_FOCUS_OFFSET_Y] = focus_offset.mV[VY];
                v[FOLLOWCAM_FOCUS_OFFSET_Z] = focus_offset.mV[VZ];
                v[FOLLOWCAM_POSITION_LAG] = p->getPositionLag();
                v[FOLLOWCAM_FOCUS_LAG] = p->getFocusLag();
                v[FOLLOWCAM_DISTANCE] = p->getDistance();
                v[FOLLOWCAM_BEHINDNESS_ANGLE] = p->getBehindnessAngle();
                v[FOLLOWCAM_BEHINDNESS_LAG] = p->getBehindnessLag();
                v[FOLLOWCAM_POSITION_THRESHOLD] = p->getPositionThreshold();
                v[FOLLOWCAM_FOCUS_THRESHOLD] = p->getFocusThreshold();
                v[FOLLOWCAM_ACTIVE] = std::find(stack.begin(), stack.end(), entry.first) != stack.end() ? 1.f : 0.f;
                const LLVector3 position = p->getPosition();
                v[FOLLOWCAM_POSITION_X] = position.mV[VX];
                v[FOLLOWCAM_POSITION_Y] = position.mV[VY];
                v[FOLLOWCAM_POSITION_Z] = position.mV[VZ];
                const LLVector3 focus = p->getFocus();
                v[FOLLOWCAM_FOCUS_X] = focus.mV[VX];
                v[FOLLOWCAM_FOCUS_Y] = focus.mV[VY];
                v[FOLLOWCAM_FOCUS_Z] = focus.mV[VZ];
                v[FOLLOWCAM_POSITION_LOCKED] = p->getPositionLocked() ? 1.f : 0.f;
                v[FOLLOWCAM_FOCUS_LOCKED] = p->getFocusLocked() ? 1.f : 0.f;
                uint32_t used = (uint32_t(1) << NUM_FOLLOWCAM_ATTRIBUTES) - 1;
                if (!p->getUsePosition())
                {
                    used &= ~((1u << FOLLOWCAM_POSITION) | (1u << FOLLOWCAM_POSITION_X) | (1u << FOLLOWCAM_POSITION_Y)
                              | (1u << FOLLOWCAM_POSITION_Z));
                }
                if (!p->getUseFocus())
                {
                    used &= ~((1u << FOLLOWCAM_FOCUS) | (1u << FOLLOWCAM_FOCUS_X) | (1u << FOLLOWCAM_FOCUS_Y)
                              | (1u << FOLLOWCAM_FOCUS_Z));
                }
                out.used = used;
                params[entry.first] = out;
            }
        }
    };

    namespace
    {
        // A field the library changed and reported is kept until the renderer acknowledges that event (or does
        // not within ACK_TIMEOUT): its states from before it would undo the change.
        bool pendingField(Mirror& m, int field, uint32_t adopted_serial, F64 now)
        {
            const uint32_t serial = m.pendingSerial[field];
            if (serial == 0)
            {
                return false;
            }
            if ((int32_t)(adopted_serial - serial) >= 0 || now - m.pendingSince[field] > ACK_TIMEOUT)
            {
                m.pendingSerial[field] = 0;
                return false;
            }
            return true;
        }

        void emitState(Mirror& m, const cf_camera_state& current, uint64_t changed)
        {
            cf_camera_state out = current;
            out.serial = ++m.serial;
            if (out.serial == 0)
            {
                out.serial = ++m.serial;   // 0 means "none" in adopted_serial
            }
            out.adopted_serial = 0;
            out.changed = changed;
            out.control_flags = 0;
            const F64 now = motionClock();
            for (int field = 0; field < CF_CAMERA_FIELD_COUNT; ++field)
            {
                if (changed & bit(field))
                {
                    m.pendingSerial[field] = out.serial;
                    m.pendingSince[field] = now;
                }
            }
            pushData(CF_EVENT_CAMERA_STATE, &out, sizeof(out));
        }

        // CF_EVENT_KEY_BINDINGS: {"modes":[[{"key","mask","action"}...] per EKeyboardMode]}
        void emitKeyBindings()
        {
            LLSD modes = LLSD::emptyArray();
            for (S32 mode = 0; mode < MODE_COUNT; ++mode)
            {
                LLSD bindings = LLSD::emptyArray();
                for (const LLKeyboardBinding& binding : gViewerInput.getKeyBindings(mode))
                {
                    LLSD entry;
                    entry["key"] = LLKeyboard::stringFromKey(binding.mKey, false);
                    entry["mask"] = (LLSD::Integer)binding.mMask;
                    entry["action"] = binding.mFunctionName;
                    bindings.append(entry);
                }
                modes.append(bindings);
            }
            LLSD body;
            body["modes"] = modes;
            events().push(CF_EVENT_KEY_BINDINGS, 0, std::string(), to_json(body));
        }

        void emitFollowCams(Mirror& m, bool everything)
        {
            std::map<LLUUID, cf_follow_cam_params> params;
            std::vector<LLUUID> stack;
            CameraMirrorAccess::followCams(params, stack);

            bool replay_stack = everything || stack != m.lastFollowStack;
            // Ended follow cams (removeFollowCamParams).
            for (const auto& entry : m.lastFollowCams)
            {
                if (params.find(entry.first) == params.end())
                {
                    cf_follow_cam_params ended{};
                    ended.object = objectKey(entry.first);
                    pushData(CF_EVENT_FOLLOW_CAM, &ended, sizeof(ended));
                }
            }
            // Changed ones off the stack; a change on the stack replays the whole stack, bottom to top.
            for (const auto& entry : params)
            {
                auto last = m.lastFollowCams.find(entry.first);
                const bool changed = everything || last == m.lastFollowCams.end()
                                  || std::memcmp(&last->second, &entry.second, sizeof(cf_follow_cam_params)) != 0;
                if (!changed)
                {
                    continue;
                }
                if (entry.second.values[FOLLOWCAM_ACTIVE] != 0.f)
                {
                    replay_stack = true;
                }
                else
                {
                    pushData(CF_EVENT_FOLLOW_CAM, &entry.second, sizeof(entry.second));
                }
            }
            if (replay_stack)
            {
                for (const LLUUID& id : stack)
                {
                    auto it = params.find(id);
                    if (it != params.end())
                    {
                        pushData(CF_EVENT_FOLLOW_CAM, &it->second, sizeof(it->second));
                    }
                }
            }
            m.lastFollowCams = std::move(params);
            m.lastFollowStack = std::move(stack);
        }

        // cf_camera_object for one object.
        cf_camera_object cameraObject(LLViewerObject* object, const RenderEmitter& emitter)
        {
            cf_camera_object out{};
            out.key = objectKey(object);
            LLViewerObject* parent = static_cast<LLViewerObject*>(object->getParent());
            out.parent = objectKey(parent);
            out.motion_key = emitter.motionKey(object);
            put3d(out.position_global, object->getPositionGlobal());
            put3(out.position_agent, object->getPositionAgent());
            put3(out.render_position, object->getRenderPosition());
            const LLQuaternion rotation = object->getRenderRotation();
            for (S32 i = 0; i < 4; ++i)
            {
                out.render_rotation[i] = rotation.mQ[i];
            }
            put3(out.scale, object->getScale());
            // The pose relative to the linkset root (RenderEmitter::motionKey()'s drawable): a child prim's
            // parent-relative one; a root, an attachment's root and an avatar are the root.
            LLQuaternion local_rotation;
            if (!object->isAvatar() && parent && !parent->isAvatar())
            {
                put3(out.local_position, object->getPosition());
                local_rotation = object->getRotation();
            }
            for (S32 i = 0; i < 4; ++i)
            {
                out.local_rotation[i] = local_rotation.mQ[i];
            }
            uint32_t flags = 0;
            if (object->isDead())               flags |= CF_CAMERA_OBJECT_DEAD;
            if (object->isMesh())               flags |= CF_CAMERA_OBJECT_MESH;
            if (object->mDrawable.notNull())
            {
                flags |= CF_CAMERA_OBJECT_HAS_DRAWABLE;
                if (object->mDrawable->isActive())
                {
                    flags |= CF_CAMERA_OBJECT_ACTIVE;
                }
            }
            if (object->isAvatar())             flags |= CF_CAMERA_OBJECT_AVATAR;
            if (object->isAttachment())
            {
                flags |= CF_CAMERA_OBJECT_ATTACHMENT;
                LLVOAvatar* wearer = LLVOAvatar::findAvatarFromAttachment(object);
                if (wearer && wearer->isSelf())
                {
                    flags |= CF_CAMERA_OBJECT_SELF_ATTACHMENT;
                }
            }
            if (object->isHUDAttachment())      flags |= CF_CAMERA_OBJECT_HUD_ATTACHMENT;
            if (object->permYouOwner())         flags |= CF_CAMERA_OBJECT_YOU_OWN;
            if (object->flagCameraDecoupled())  flags |= CF_CAMERA_OBJECT_CAMERA_DECOUPLED;
            out.flags = flags;
            return out;
        }

        void emitWorld(Mirror& m, const RenderEmitter& emitter, float autopilot_yaw_rate, bool force)
        {
            cf_camera_world world{};
            std::vector<cf_camera_object> objects;
            auto add = [&](LLViewerObject* object)
            {
                if (!object)
                {
                    return;
                }
                const uint64_t key = objectKey(object);
                for (const cf_camera_object& known : objects)
                {
                    if (known.key == key)
                    {
                        return;
                    }
                }
                objects.push_back(cameraObject(object, emitter));
            };

            uint32_t flags = 0;
            if (gDisconnected)      flags |= CF_CAMERA_WORLD_DISCONNECTED;
            if (gTeleportDisplay)   flags |= CF_CAMERA_WORLD_TELEPORT_DISPLAY;
            if (gAgent.isGodlike()) flags |= CF_CAMERA_WORLD_GODLIKE;
            if (isAgentAvatarValid())
            {
                flags |= CF_CAMERA_WORLD_AVATAR_VALID;
                LLVOAvatarSelf* avatar = gAgentAvatarp;
                if (avatar->mDrawable.notNull()) flags |= CF_CAMERA_WORLD_AVATAR_HAS_DRAWABLE;
                if (avatar->isSitting())         flags |= CF_CAMERA_WORLD_AVATAR_SITTING;
                if (avatar->mInAir)              flags |= CF_CAMERA_WORLD_AVATAR_IN_AIR;
                world.agent_avatar = objectKey(avatar);
                LLViewerObject* seat = static_cast<LLViewerObject*>(avatar->getParent());
                world.avatar_parent = objectKey(seat);
                put3(world.avatar_head_offset, avatar->mHeadOffset);
                if (avatar->mHeadp && avatar->mRoot)
                {
                    const LLVector3 head_from_root = (avatar->mHeadp->getWorldPosition() - avatar->mRoot->getWorldPosition())
                                                   * ~avatar->mRoot->getWorldRotation();
                    put3(world.avatar_head_from_root, head_from_root);
                }
                put3(world.avatar_hover_offset, avatar->getHoverOffset());
                F32 fixup = 0.f;
                world.avatar_pelvis_fixup = avatar->hasPelvisFixup(fixup) ? fixup : 0.f;
                world.avatar_time_in_air = avatar->mTimeInAir.getElapsedTimeF32();
                if (LLMotion* turn_motion = avatar->findMotion(ANIM_AGENT_CUSTOMIZE))
                {
                    world.customize_turn_motion_duration = turn_motion->getDuration();
                }
                add(avatar);
                if (seat)
                {
                    add(seat);
                    add(seat->getRootEdit());
                }
            }
            if (LLVOAvatar::sVisibleInFirstPerson) flags |= CF_CAMERA_WORLD_VISIBLE_IN_FIRST_PERSON;
            if (LLSelectMgr::instanceExists())
            {
                LLObjectSelectionHandle selection = LLSelectMgr::getInstance()->getSelection();
                if (selection->getObjectCount() && selection->getSelectType() == SELECT_TYPE_HUD)
                {
                    flags |= CF_CAMERA_WORLD_HUD_SELECTION;
                }
            }
            LLToolMgr* tools = LLToolMgr::getInstance();
            if (tools->inBuildMode())                             flags |= CF_CAMERA_WORLD_BUILD_MODE;
            if (tools->getBaseTool() == LLToolCamera::getInstance()) flags |= CF_CAMERA_WORLD_BASE_TOOL_IS_CAMERA;
            if (gFocusMgr.getKeyboardFocus())                     flags |= CF_CAMERA_WORLD_KEYBOARD_FOCUS;
            if (LLToolCamera::getInstance()->mouseSteerMode())    flags |= CF_CAMERA_WORLD_MOUSE_STEER;
            if (gAgent.isMovementLocked())                        flags |= CF_CAMERA_WORLD_MOVEMENT_LOCKED;
            if (gAgent.getRegion() && gAgent.getRegion()->canManageEstate()) flags |= CF_CAMERA_WORLD_CAN_MANAGE_ESTATE;
            if (RlvActions::isRlvEnabled())
            {
                flags |= CF_CAMERA_WORLD_RLV_ENABLED;
                if (gRlvHandler.hasBehaviour(RLV_BHVR_SETCAM_UNLOCK)) flags |= CF_CAMERA_WORLD_RLV_SETCAM_UNLOCK;
                if (RlvActions::isCameraDistanceClamped())             flags |= CF_CAMERA_WORLD_RLV_DISTANCE_CLAMPED;
                if (RlvActions::canChangeToMouselook())                flags |= CF_CAMERA_WORLD_RLV_CAN_MOUSELOOK;
                if (RlvActions::canStand())                            flags |= CF_CAMERA_WORLD_RLV_CAN_STAND;
                if (RlvActions::getCameraAvatarDistanceLimits(world.rlv_avatar_distance[0], world.rlv_avatar_distance[1]))
                {
                    flags |= CF_CAMERA_WORLD_RLV_AVATAR_DISTANCE_LIMITED;
                }
                if (RlvActions::getCameraOriginDistanceLimits(world.rlv_origin_distance[0], world.rlv_origin_distance[1]))
                {
                    flags |= CF_CAMERA_WORLD_RLV_ORIGIN_DISTANCE_LIMITED;
                }
                if (RlvActions::getCameraFOVLimits(world.rlv_fov[0], world.rlv_fov[1]))
                {
                    flags |= CF_CAMERA_WORLD_RLV_FOV_LIMITED;
                }
            }
            else
            {
                flags |= CF_CAMERA_WORLD_RLV_CAN_MOUSELOOK | CF_CAMERA_WORLD_RLV_CAN_STAND;
            }
            if (gAgent.rotateGrabbed()) flags |= CF_CAMERA_WORLD_ROTATE_GRABBED;
            if (gAgent.getRunning())    flags |= CF_CAMERA_WORLD_RUNNING;
            if (gAgent.getAlwaysRun())  flags |= CF_CAMERA_WORLD_ALWAYS_RUN;
            if (gAgent.getTempRun())    flags |= CF_CAMERA_WORLD_TEMP_RUN;
            world.flags = flags;

            uint32_t grabs = 0;
            for (S32 control = 0; control < (S32)TOTAL_CONTROLS; ++control)
            {
                if (gAgent.isControlGrabbed(control))
                {
                    grabs |= 1u << control;
                }
            }
            world.control_grabs = grabs;
            world.double_tap_run_mode = (int32_t)gAgent.mDoubleTapRunMode;
            world.double_tap_run_time = gAgent.mDoubleTapRunTimer.getElapsedTimeF32();

            const LLVector3d origin = gAgent.getPosGlobalFromAgent(LLVector3::zero);
            put3d(world.agent_origin_global, origin);
            world.region_width = LLWorld::instanceExists() ? LLWorld::getInstance()->getRegionWidthInMeters() : 256.f;
            world.water_height = gAgent.getRegion() ? gAgent.getRegion()->getWaterHeight() : 0.f;
            world.locked_draw_distance = 0.f;   // CF-CUT(MISC): LLWorld::getLockedDrawDistance() (OpenSim)
            world.memory_budget_factor = LLMemory::getSystemMemoryBudgetFactor();
            world.autopilot_yaw_rate = autopilot_yaw_rate;

            // The settings Firestorm's camera reads (llagentcamera.cpp, llfollowcam.cpp, lltoolfocus.cpp,
            // lltoolgun.cpp, llviewerdisplay.cpp, lltoolcomp.cpp).
            static LLCachedControl<bool> disable_constraints(gSavedSettings, "DisableCameraConstraints");
            static LLCachedControl<bool> reset_on_movement(gSavedSettings, "FSResetCameraOnMovement");
            static LLCachedControl<bool> freeze_time(gSavedSettings, "FreezeTime");
            static LLCachedControl<bool> hover_affects_camera(gSavedSettings, "HoverHeightAffectsCamera");
            static LLCachedControl<bool> no_wheel_zoom(gSavedSettings, "FSDisableMouseWheelCameraZoom");
            static LLCachedControl<bool> enable_mouselook(gSavedSettings, "EnableMouselook");
            static LLCachedControl<bool> track_focus_object(gSavedSettings, "TrackFocusObject");
            static LLCachedControl<bool> invert_mouse(gSavedSettings, "InvertMouse");
            static LLCachedControl<bool> vram_draw_distance(gSavedSettings, "FSDrawDistanceVRAMOptimization");
            static LLCachedControl<bool> enable_alt_zoom(gSavedSettings, "EnableAltZoom");
            static LLCachedControl<F32> camera_position_smoothing(gSavedSettings, "CameraPositionSmoothing");
            static LLCachedControl<F32> dynamic_camera_strength(gSavedSettings, "DynamicCameraStrength");
            static LLCachedControl<F32> zoom_time(gSavedSettings, "ZoomTime");
            static LLCachedControl<F32> camera_offset_scale(gSavedSettings, "CameraOffsetScale");
            static LLCachedControl<LLVector3> camera_offset_rear_view(gSavedSettings, "CameraOffsetRearView");
            static LLCachedControl<LLVector3d> focus_offset_rear_view(gSavedSettings, "FocusOffsetRearView");
            static LLCachedControl<LLVector3> camera_offset_build(gSavedSettings, "CameraOffsetBuild");
            static LLCachedControl<LLVector3> rlv_camera_offset(gSavedSettings, "CameraOffsetRLVaView");
            static LLCachedControl<LLVector3d> rlv_focus_offset(gSavedSettings, "FocusOffsetRLVaView");
            static LLCachedControl<F32> rlv_camera_offset_scale(gSavedSettings, "CameraOffsetScaleRLVa");
            static LLCachedControl<U32> camera_preset_type(gSavedSettings, "CameraPresetType");
            static LLCachedControl<F32> render_far_clip(gSavedSettings, "RenderFarClip");
            static LLCachedControl<F32> hud_scale_factor(gSavedSettings, "HUDScaleFactor");
            static LLCachedControl<F32> mouse_sensitivity(gSavedSettings, "MouseSensitivity");
            static LLCachedControl<F32> camera_angle(gSavedSettings, "CameraAngle");

            uint32_t settings = 0;
            if (disable_constraints)    settings |= CF_CAMERA_SETTING_DISABLE_CONSTRAINTS;
            if (reset_on_movement)      settings |= CF_CAMERA_SETTING_RESET_ON_MOVEMENT;
            if (freeze_time)            settings |= CF_CAMERA_SETTING_FREEZE_TIME;
            if (hover_affects_camera)   settings |= CF_CAMERA_SETTING_HOVER_AFFECTS_CAMERA;
            if (no_wheel_zoom)          settings |= CF_CAMERA_SETTING_NO_WHEEL_ZOOM;
            if (enable_mouselook)       settings |= CF_CAMERA_SETTING_ENABLE_MOUSELOOK;
            if (track_focus_object)     settings |= CF_CAMERA_SETTING_TRACK_FOCUS_OBJECT;
            if (invert_mouse)           settings |= CF_CAMERA_SETTING_INVERT_MOUSE;
            if (vram_draw_distance)     settings |= CF_CAMERA_SETTING_VRAM_DRAW_DISTANCE;
            if (enable_alt_zoom)        settings |= CF_CAMERA_SETTING_ENABLE_ALT_ZOOM;
            world.setting_flags = settings;
            world.camera_position_smoothing = camera_position_smoothing;
            world.dynamic_camera_strength = dynamic_camera_strength;
            world.zoom_time = zoom_time;
            world.camera_offset_scale = camera_offset_scale;
            put3(world.camera_offset_rear_view, (LLVector3)camera_offset_rear_view);
            put3(world.focus_offset_rear_view, LLVector3((LLVector3d)focus_offset_rear_view));
            put3(world.camera_offset_build, (LLVector3)camera_offset_build);
            put3(world.rlv_camera_offset, (LLVector3)rlv_camera_offset);
            put3(world.rlv_focus_offset, LLVector3((LLVector3d)rlv_focus_offset));
            world.rlv_camera_offset_scale = rlv_camera_offset_scale;
            world.camera_preset_type = (int32_t)(U32)camera_preset_type;
            world.render_far_clip = render_far_clip;
            world.hud_scale_factor = hud_scale_factor;
            world.mouse_sensitivity = mouse_sensitivity;
            world.camera_angle = camera_angle;
            world.near_plane = MIN_NEAR_PLANE;

            // The objects the camera may read.
            add(gAgentCamera.getFocusObject().get());
            if (gViewerWindow)
            {
                LLViewerObject* last_pick = gViewerWindow->getLastPick().getObject();
                world.last_pick_object = objectKey(last_pick);
                add(last_pick);
            }
            add(m.pickObject.get());
            for (const LLUUID& id : m.lastFollowStack)
            {
                add(gObjectList.findObject(id));
            }
            world.object_count = (int32_t)objects.size();

            std::vector<uint8_t> bytes(sizeof(world) + objects.size() * sizeof(cf_camera_object));
            std::memcpy(bytes.data(), &world, sizeof(world));
            if (!objects.empty())
            {
                std::memcpy(bytes.data() + sizeof(world), objects.data(), objects.size() * sizeof(cf_camera_object));
            }
            if (force || bytes != m.lastWorld)
            {
                pushData(CF_EVENT_CAMERA_WORLD, bytes.data(), bytes.size());
                m.lastWorld = std::move(bytes);
            }
        }
    }

    // ---- port/cf_renderer_camera.h --------------------------------------------------------------------------

    namespace renderer_camera
    {
        bool active()
        {
            return mirror().mode == RENDERER_CAMERA;
        }

        void keyBindingsChanged()
        {
            mirror().keyBindingsDirty = true;
        }
    }

    // ---- cf_camera_mirror.h -----------------------------------------------------------------------------------

    namespace camera_mirror
    {
        void requestMode(int32_t mode)
        {
            mirror().requested.store(mode);
        }

        void setState(const cf_camera_state& state)
        {
            Mirror& m = mirror();
            // Forget what the reader has taken (it took everything up to the newest slot it acquired), remember this
            // state's one-shot parts, and publish the newest state with all of them ORed in.
            const uint64_t consumed = m.consumedSeq.load(std::memory_order_acquire);
            auto& pending = m.unconsumed;
            pending.erase(std::remove_if(pending.begin(), pending.end(),
                                         [consumed](const Mirror::Unconsumed& u) { return u.seq <= consumed; }),
                          pending.end());
            pending.push_back({ ++m.writerSeq, state.changed, state.control_flags, state.flags & REQUEST_FLAGS });
            if (pending.size() > Mirror::MAX_UNCONSUMED)
            {
                // The library is not taking states (stalled): fold the oldest into the next (taken with it).
                pending[1].changed |= pending[0].changed;
                pending[1].control |= pending[0].control;
                pending[1].requests |= pending[0].requests;
                pending.erase(pending.begin());
            }
            Incoming& slot = m.incoming.back();
            slot.state = state;
            slot.seq = m.writerSeq;
            slot.changed = 0;
            slot.control = 0;
            slot.requests = 0;
            for (const Mirror::Unconsumed& u : pending)
            {
                slot.changed |= u.changed;
                slot.control |= u.control;
                slot.requests |= u.requests;
            }
            m.incoming.publish();
        }

        int32_t mode()
        {
            return mirror().mode;
        }

        void beginFrame(const RenderEmitter& emitter, float autopilot_yaw_rate)
        {
            Mirror& m = mirror();
            const int32_t requested = m.requested.load();
            if (requested != m.mode)
            {
                m.mode = requested;
                m.haveBaseline = false;
                std::fill(std::begin(m.pendingSerial), std::end(m.pendingSerial), 0u);
                m.lastWorld.clear();
                m.lastFollowCams.clear();
                m.lastFollowStack.clear();
            }
            if (m.mode != RENDERER_CAMERA || !gAgentCamera.isInitialized())
            {
                return;
            }

            if (!m.haveBaseline)
            {
                // Mode 2 starts: the renderer gets the library's whole camera and the facts it reads at once, before
                // the library adopts any of its states (they are about a camera it has not seen yet).
                CameraMirrorAccess::read(m.baseline);
                m.haveBaseline = true;
                if (const Incoming* stale = m.incoming.acquire())
                {
                    m.consumedSeq.store(stale->seq, std::memory_order_release);
                }
                emitState(m, m.baseline, ALL_FIELDS);
                m.keyBindingsDirty = false;
                emitKeyBindings();
                emitFollowCams(m, true);
                emitWorld(m, emitter, autopilot_yaw_rate, true);
                return;
            }

            const Incoming* in = m.incoming.acquire();
            if (!in)
            {
                return;
            }
            m.consumedSeq.store(in->seq, std::memory_order_release);
            const cf_camera_state& state = in->state;
            if (!finiteState(state))
            {
                if (!m.warnedNotFinite)
                {
                    m.warnedNotFinite = true;
                    LL_WARNS("libcrystalfrost") << "cf_set_camera_state: a state with non-finite numbers was ignored" << LL_ENDL;
                }
                return;
            }

            // The renderer's camera code's control flags (its turning), for this frame's AgentUpdate.
            if (in->control)
            {
                gAgent.setControlFlags(in->control);
            }

            // CONTINUOUS and MIXED fields, and the DISCRETE ones the renderer changed, except the ones the library
            // changed and the renderer has not adopted yet.
            const F64 now = motionClock();
            uint64_t fields = CONTINUOUS_FIELDS | (in->changed & ADOPTABLE_FIELDS);
            for (int field = 0; field < CF_CAMERA_FIELD_COUNT; ++field)
            {
                if ((fields & bit(field)) && pendingField(m, field, state.adopted_serial, now))
                {
                    fields &= ~bit(field);
                }
            }
            const bool discrete_flags = (fields & in->changed & bit(CF_CAMERA_FIELD_FLAGS)) != 0;
            const bool mode_changed = (fields & bit(CF_CAMERA_FIELD_CAMERA_MODE)) != 0;
            const bool last_changed = (fields & bit(CF_CAMERA_FIELD_LAST_CAMERA_MODE)) != 0;
            CameraMirrorAccess::adopt(state, fields, discrete_flags);

            // The copy of what the renderer has: the camera as adopted, read back (the object keys and the modes
            // as the renderer has them, so that what the library could not take, or takes in steps, is reported).
            cf_camera_state adopted;
            CameraMirrorAccess::read(adopted);
            const uint32_t baseline_flags = m.baseline.flags;
            for (int field = 0; field < CF_CAMERA_FIELD_COUNT; ++field)
            {
                if (fields & bit(field))
                {
                    copyField(m.baseline, adopted, field);
                }
            }
            if (fields & bit(CF_CAMERA_FIELD_FLAGS))
            {
                const uint32_t taken = discrete_flags ? ADOPTABLE_FLAGS : CONTINUOUS_FLAGS;
                m.baseline.flags = (baseline_flags & ~taken) | (adopted.flags & taken);
            }
            if (fields & bit(CF_CAMERA_FIELD_FOCUS_OBJECT))
            {
                m.baseline.focus_object = state.focus_object;
            }
            if (fields & bit(CF_CAMERA_FIELD_SIT_CAMERA_REFERENCE))
            {
                m.baseline.sit_camera_reference_object = state.sit_camera_reference_object;
            }
            if (mode_changed)
            {
                m.baseline.camera_mode = state.camera_mode;
            }
            if (last_changed)
            {
                m.baseline.last_camera_mode = state.last_camera_mode;
            }

            // What the renderer's mode changes and resetView()s do outside the camera (the library's parts).
            if (mode_changed || last_changed)
            {
                CameraMirrorAccess::adoptModes(state, mode_changed, last_changed);
            }
            if (in->requests & CF_CAMERA_RESET_VIEW)
            {
                CameraMirrorAccess::resetViewRan((in->requests & CF_CAMERA_RESET_VIEW_CHANGE_CAMERA) != 0);
            }
        }

        void updateTransitions()
        {
            if (mirror().mode == RENDERER_CAMERA && gAgentCamera.isInitialized())
            {
                CameraMirrorAccess::updateTransitions();
            }
        }

        void endFrame(const RenderEmitter& emitter, float autopilot_yaw_rate)
        {
            Mirror& m = mirror();
            if (m.mode != RENDERER_CAMERA || !m.haveBaseline)
            {
                return;
            }

            // What library code changed this frame (CF_EVENT_CAMERA_STATE): the full state, with the bits of the
            // fields that differ from what the renderer has.
            cf_camera_state current;
            CameraMirrorAccess::read(current);
            const uint64_t changed = differences(current, m.baseline);
            if (changed)
            {
                emitState(m, current, changed);
                for (int field = 0; field < CF_CAMERA_FIELD_COUNT; ++field)
                {
                    if (changed & bit(field))
                    {
                        copyField(m.baseline, current, field);
                    }
                }
            }

            if (m.keyBindingsDirty.exchange(false))
            {
                emitKeyBindings();
            }
            emitFollowCams(m, false);
            emitWorld(m, emitter, autopilot_yaw_rate, false);
        }

        void pick(const cf_camera_pick_request& request, const std::function<void(const cf_camera_pick_result&)>& answer)
        {
            if (mirror().mode != RENDERER_CAMERA || !gViewerWindow || !gAgent.getRegion() || !LLSelectMgr::instanceExists()
                || !LLViewerCamera::instanceExists())
            {
                return;
            }
            // The renderer's camera for the frame the click was made in (libcrystalfrost): the ray is built from it,
            // as Firestorm's pick reads the camera it drew that frame with.
            LLViewerCamera* camera = LLViewerCamera::getInstance();
            if (request.camera_view > 0.f)
            {
                camera->setView(request.camera_view);
            }
            if (request.camera_near > 0.f)
            {
                camera->setNear(request.camera_near);
            }
            camera->setFromRenderer(get3(request.camera_origin), get3(request.camera_at), get3(request.camera_up), 0.f,
                                    camera->getAspect(), camera->getViewHeightInPixels(), camera->getFar());

            // LLToolCamera::handleMouseDown(): pickAsync(x, y, mask, pickCallback, false, false, true), fetched now
            // (llviewerwindow.cpp pickAsync(): the pick_transparent override, then the frame's performPick()).
            bool pick_transparent = false;
            static LLCachedControl<bool> select_invisible_objects(gSavedSettings, "SelectInvisibleObjects");
            bool in_build_mode = LLFloaterReg::instanceVisible("build");
            if (LLDrawPoolAlpha::sShowDebugAlpha || (in_build_mode && select_invisible_objects))
            {
                pick_transparent = true;
            }
            LLPickInfo pick_info(LLCoordGL(request.x, request.y), (MASK)request.mask, pick_transparent,
                                 /*bool pick_rigged*/ false, /*bool pick_particle*/ false, /*bool pick_reflection_probe*/ false,
                                 /*bool pick_surface_info*/ true, /*bool pick_unselectable*/ true, cameraPickCallback);
            sPickAnswer = answer;
            sPickRequestId = request.request_id;
            pick_info.fetchResults();
            sPickAnswer = nullptr;
        }
    }
}
