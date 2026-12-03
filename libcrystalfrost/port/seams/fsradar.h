/*
 * libcrystalfrost - seam for Firestorm's fsradar.h (FSRadar).
 *
 * The radar (nearby avatars list) isn't ported: it has no entries.
 * CF-PORT-NEXT(RADAR): port fsradar.cpp and fsradarentry.cpp.
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#ifndef FS_RADAR_H
#define FS_RADAR_H

#include <string_view>

#include "llsingleton.h"
#include "lluuid.h"
#include "v3dmath.h"

#include <memory>

class FSRadarEntry
{
public:
    bool getIsLinden() const { return mIsLinden; }
    F32 getRange() const { return mRange; }
    LLVector3d getGlobalPos() const { return mGlobalPos; }
private:
    bool mIsLinden = false;
    F32  mRange = -1.f;
    LLVector3d mGlobalPos;
};

class FSRadar : public LLSingleton<FSRadar>
{
    LLSINGLETON_EMPTY_CTOR(FSRadar);
public:
    std::shared_ptr<FSRadarEntry> getEntry(const LLUUID& avatar_id) { return nullptr; }
    void updateNames() { }
    void updateNotes(const LLUUID& avatar_id, std::string_view notes) { }
};

#endif // FS_RADAR_H
