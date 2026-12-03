/**
 * libcrystalfrost seam standing in for newview/fsavatarrenderpersistence.h.
 *
 * CF-PORT-NEXT(mutes): Firestorm keeps the per-avatar "render normally /
 * do not render / always render" choice (the render mute list) in
 * avatar_render_settings.xml. It is not ported: every avatar is rendered
 * normally and setting a choice is not remembered.
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#ifndef FS_AVATARRENDERPERSISTENCE_H
#define FS_AVATARRENDERPERSISTENCE_H

#include "llsingleton.h"
#include "llvoavatar.h"

class FSAvatarRenderPersistence
    : public LLSingleton<FSAvatarRenderPersistence>
{
    LLSINGLETON_EMPTY_CTOR(FSAvatarRenderPersistence);

public:
    LLVOAvatar::VisualMuteSettings getAvatarRenderSettings(const LLUUID& avatar_id) { return LLVOAvatar::AV_RENDER_NORMALLY; }
    void setAvatarRenderSettings(const LLUUID& avatar_id, LLVOAvatar::VisualMuteSettings render_settings) {}
};

#endif // FS_AVATARRENDERPERSISTENCE_H
