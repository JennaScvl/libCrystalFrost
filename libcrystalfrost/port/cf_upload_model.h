/**
 * libcrystalfrost - the upload floaters' model: the channel "upload".
 *
 * The File menu's and the inventory's uploads (port/llviewermenufile.cpp, upload_single_file) open Firestorm's upload
 * floaters: "upload_image" (LLFloaterImagePreview, floater_image_preview.xml), "upload_anim_bvh" (LLFloaterBvhPreview),
 * "upload_anim_anim" (LLFloaterAnimPreview), "upload_sound" (LLFloaterSoundPreview) and "upload_script"
 * (LLFloaterScriptPreview).
 *
 * While the renderer owns the channel, the renderer runs the upload window: it builds it from the same XUI and keeps
 * what the user enters, and it draws the preview and runs its camera. The library builds Firestorm's floater without
 * showing it (LLFloaterReg::getInstance: never drawn, no mouse) as the worker the renderer's window stands for: it
 * loads the file as Firestorm does (postBuild: the image scaled for upload, the animation converted), tells the window
 * what Firestorm shows (its widgets, the preview's data), and when the user presses Upload it takes what the user
 * entered and runs Firestorm's own upload for the asset type (the floater's Upload button: onBtnOK, upload_new_resource).
 *
 * Messages (published):
 *   "open"  {id, file, title}             an upload window to open (id: "<instance>:<key>", file: its XUI)
 *   "close" {id}                          the floater is gone (uploaded or closed)
 *   "state" {id, title?, widgets?, preview?, image?, pose?, mesh?}
 *       widgets: cf_view_mirror's, by XUI name: what Firestorm's floater shows (the default name, the cost on the
 *                Upload button, the image's size and alpha, the animation's frames...), when it changes.
 *       preview: what the floater's preview area shows (LLFloaterImagePreview::draw, LLFloaterBvhPreview::draw):
 *           {rect: [left, bottom, width, height] (floater coordinates),
 *            kind: "none" | "image" | "avatar" | "sculpt",
 *            parts: [body part names] or "all" ("avatar": the parts drawn, CF_EVENT_AVATAR_MESHES names),
 *            hidden: [body part names] (with "all": the parts not drawn),
 *            textured: bool ("avatar": the parts show the image, else the default body),
 *            camera: {target, frame, distance, zoom_min, zoom_max, fov} (the camera render() would set up, run by the
 *                     renderer: on the joint `target` (none: the origin), turned with the joint `frame` (none: not),
 *                     `distance` away along +x, rotated by yaw and pitch, panned, the default FOV over the zoom),
 *            scale: the sculpt's draw scale}
 *       image: {file, version}: the image the floater loaded (mRawImagep) as a PNG file, when it changed.
 *       pose: the preview avatar ("avatar"): {joints: [[px, py, pz, qx, qy, qz, qw, sx, sy, sz], ...] in
 *             CF_EVENT_AVATAR_SKELETON order (local, Unity axes), weights: [[morph weights], ...] per body part in
 *             CF_EVENT_AVATAR_MESHES order}, when it changed (every frame while an animation plays).
 *       mesh: the sculpted prim ("sculpt"): {version, positions: [x, y, z, ...], normals, uvs: [u, v, ...], indices}
 *             (Unity axes), when it changed.
 *
 * Actions (received):
 *   "own" {owns}                            the renderer runs the upload windows (or stops: llui shows the floaters)
 *   "close" {id}                            the user closed the window: the floater closes, nothing is uploaded
 *   "upload" {id}                           the user pressed Upload: what the window sent so far is applied to the
 *                                           floater, then its Upload button is pressed
 *   cf_view_mirror's actions {id, name, ...}: the widgets' input. Kept until "upload", except what drives the preview
 *       ("clothing_type_combo"), and on the animation floater everything (its preview plays the animation there:
 *       play, pause, stop, the frame slider, priority, loop, hand pose, expression, ease, base pose).
 *
 * Library thread only.
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#ifndef CF_UPLOAD_MODEL_H
#define CF_UPLOAD_MODEL_H

#include "llsd.h"

#include <string>

class LLFloater;
class LLVOAvatar;

namespace cf
{
namespace upload
{
    void init();

    // upload_single_file: while the renderer owns the channel, builds the floater `name` for `args` without showing
    // it and opens the renderer's window for it. False when the renderer doesn't: show it as Firestorm does.
    bool show(const std::string& name, const LLSD& args);

    // The renderer runs this upload floater: llui draws nothing of it and gives it no mouse.
    bool rendererOwns(const LLFloater* floater);
    // Kept for the floaters' mouse guards: the renderer never sends their mouse now (it runs the preview's camera).
    bool fromRenderer();

    // The preview avatar's pose and shape (see "pose" above).
    LLSD avatarPose(LLVOAvatar* avatar);
    // The preview camera's parameters (see "camera" above).
    LLSD cameraParams(const std::string& target, const std::string& frame, F32 distance, F32 zoom_min, F32 zoom_max);
    // An avatar mesh joint's name (LLViewerJointMesh: "mUpperBodyMesh0") as a body part name ("upperBodyMesh").
    std::string partName(const std::string& mesh_joint);
}
}

#endif // CF_UPLOAD_MODEL_H
