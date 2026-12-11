/*
 * libcrystalfrost - the media bridge (API 67): Firestorm's shared media (LLViewerMedia, LLViewerMediaImpl,
 * LLMediaDataClient, LLVOVolume's media half, LLViewerMediaFocus) runs in C# (unity/Runtime/Media); this is the native
 * half it talks to. The library only forwards object media state and does the network transport.
 *
 * Native -> C#:
 *   cf_media_poll          events, in order (library thread pushes):
 *     {"ev":"object","id","region","te_count","media":[0|1 per TE],"url","request":"none"|"fetch"|"fetch_new",
 *      "attachment","hud","on_other_avatar","owner_you"}
 *                          LLVOVolume::processUpdateMessage's media block (llvovolume.cpp: requestMediaDataUpdate when
 *                          the media URL or the TE media flags changed, "fetch_new" = MEDIA_FLAGS_CHANGED, and
 *                          cleanUpMediaImpls: the C# drops impls for faces whose flag is 0). Only objects that have or
 *                          had media.
 *     {"ev":"dead","id"}   LLVOVolume::markDead (removeFromQueue + removeMediaImpl for each face)
 *     {"ev":"http","request_id","ok":true,"body"} | {"ev":"http","request_id","ok":false,"status","message"}
 *                          the answer to a cap_post op
 *     {"ev":"mime","request_id","ok","mime_type"}   the answer to mime_probe (Content-Type up to ';', may be empty)
 *     {"ev":"input","op":"controls","media_id","object","face","focused","normal"}  LLPanelPrimMediaControls::setMediaFace
 *     {"ev":"input","op":"controls_shape","media_id","object","face","normal","is_hud","corners":[24 floats: 8 x,y,z, the agent
 *      frame (HUD frame for a HUD attachment), empty: none],"zoom","zoom_object","zoom_face","zoomed_camera_pos_global"}
 *                          updateShape's geometry input (LLViewerMediaFocus::updateControlsShape), on change
 *     Build tools' media (FSPanelFace's media section, LLFloaterMediaSettings: unity/Runtime/Media/LLPanelFaceMedia.cs,
 *     LLFloaterMediaSettings.cs; the TE media data lives in C#):
 *     {"ev":"selection_media", ...}  FSPanelFace::refreshMedia ran: the selection as its media code reads it (see
 *                          selectionMedia below); the C# runs the media-data half of refreshMedia + updateMediaSettings
 *     {"ev":"media_settings","cmd":"create"|"show"|"hide"|"applied"}  LLFloaterMediaSettings::getInstance / LLFloaterReg::showInstance / hideInstance("media_settings")
 *     {"ev":"sync_media","id","te","data","merge","ignore_agent"}  LLVOVolume::syncMediaData (selectionSetMedia)
 *     {"ev":"send_media_update","id"}  LLSelectMgr::selectionSetMedia's "if (vo->hasMedia()) vo->sendMediaDataUpdate()"
 *   cf_media_snapshot      the per-frame state the C# reads (republished on change, at most every 50 ms):
 *     agent_id, agent_pos_global, camera_pos_global, camera_at, agent_region (handle string),
 *     has_agent_parcel, agent_parcel_obscure_moap (LLViewerMediaImpl::isObscured),
 *     agent_parcel: {local_id, media_url, media_desc, media_type, media_id, media_width, media_height,
 *                    media_auto_scale, media_loop, media_current_url, media_allow_navigate, media_url_timeout,
 *                    media_prevent_camera_zoom, music_url, name} | null   (LLViewerParcelMedia)
 *     regions: {handle: {ObjectMedia, ObjectMediaNavigate, caps_received}},
 *     objects: {id: {pixel_area, pos_global, in_agent_parcel, selected, group_if_selected,
 *              in_group_if_selected}},
 *     settings: {name: value} for every name the C# asked for (watch_settings),
 *     floater_tools_visible (gFloaterTools->getVisible(): LLPanelPrimMediaControls::updateShape hides the controls)
 *
 * C# -> native (cf_media_op, run on the library thread in order):
 *   watch_settings{names:[...]}    add these controls to the snapshot's settings
 *   cap_post{request_id, url, body}  LLCoreHttpUtil::requestPostWithLLSD (cf::http::callbackHttpPost: the library's
 *                                  User-Agent, CA bundle and policy); the body is JSON turned into LLSD
 *   face_media{id, face, texture?}  LLViewerMediaTexture::addMediaToFace (texture = the media texture id) or
 *                                  removeMediaFromFace (no texture): LLFace::setHasMedia + switchTexture; kept and
 *                                  re-applied to faces made again later (findFaces)
 *   media_faces{id, faces:[...]}  the face table (LLToolPie / LLViewerMediaFocus, see FaceMedia below)
 *   media_impls{impls:[...], any_showing, any_playing, has_parcel_media, parcel_media_playing}
 *                                  LLViewerMedia's priority list for the native mirrors (port/seams/llviewermedia.h)
 *   focus_zoom{media_id, object, face}  zoom{what: next|reset|unzoom}  clear_focus   (LLViewerMediaFocus)
 *   set_focus_face{media_id, object, face, normal}  LLViewerMediaFocus::setFocusFace (the controls' focusOnTarget)
 *   load_url{url}                  LLWeb::loadURL (LLPanelPrimMediaControls::onClickOpen)
 *   mime_probe{request_id, url}    LLViewerMediaImpl::mimeDiscoveryCoro's headers-only GET (redirects followed)
 *   selection_set_media{flags, data}  LLSelectMgr::selectionSetMedia(flags, data) (LLFloaterMediaSettings::apply), then
 *                                  a media_settings "applied" event
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#pragma once
#include <cstdint>
#include <string>
#include "llsd.h"
#include "lluuid.h"
#include "stdtypes.h"

class LLVOVolume;

namespace cf
{
namespace media_bridge
{
    // ---- library thread ----
    void init();
    void tick();

    // llvovolume.cpp seams: the end of processUpdateMessage (media_flags = the MEDIA_URL_* / MEDIA_FLAGS_CHANGED bits of
    // its return value) and markDead.
    void onObjectUpdate(LLVOVolume* vobj, U32 media_flags);
    void onObjectDead(LLVOVolume* vobj);

    // The render emitter: is this id an LLViewerMediaTexture (a face showing media)? Never fetched; drawn by the
    // renderer from the media plugin's texture.
    bool isMediaTexture(const LLUUID& id);

    // The face table the C# publishes (op media_faces): what Firestorm's LLToolPie / LLViewerMediaFocus read from a
    // face's LLMediaEntry and its LLViewerMediaImpl. Null: the face has no media entry (yet).
    struct FaceMedia
    {
        LLUUID      media_id;               // LLMediaEntry::getMediaID (the impl's media texture id)
        bool        auto_zoom = false;
        bool        first_click_interact = false;
        bool        has_impl = false;       // LLViewerMedia::getMediaImplFromTextureID(media_id) != null
        bool        impl_has_media = false; // the impl's hasMedia()
        std::string current_url;
        std::string home_url;
    };
    const FaceMedia* faceMedia(const LLUUID& object_id, S32 face);
    bool implExists(const LLUUID& media_id);

    // An impl call Firestorm makes from LLToolPie / LLViewerMediaFocus, as an event:
    // {"ev":"input","op",media_id, ...extra}. Library thread.
    void inputEvent(const char* op, const LLUUID& media_id, const LLSD& extra);

    // Build tools' media (see the header comment). Library thread.
    // selection: {nodes: [{id, num_tes, tes: [selected TE indices], last_te (the primary object's last selected TE,
    //             else -1), modify (permModify), volume}], first_ok, display_only, has_media_capability,
    //             nonpermanent_enforced, first_modify, selected_media_editable, multiple_te_selected,
    //             group_identical, group_id, group_name}
    void selectionMedia(const LLSD& selection);
    void mediaSettingsFloater(const char* cmd);
    // LLVOVolume::syncMediaData: the object's TE media flags are forwarded first (an "object" event).
    void syncMediaData(LLVOVolume* vobj, S32 te, const LLSD& media_data, bool merge, bool ignore_agent);
    void sendMediaDataUpdate(LLVOVolume* vobj);

    // ---- any thread (the C API) ----
    int32_t poll(char* buffer, int32_t capacity);
    void    op(const char* json);
    int32_t readSnapshot(char* buffer, int32_t capacity, uint32_t have_serial, uint32_t* serial);
}
}
