/*
 * libcrystalfrost - avatar export / import (chat commands /exportavatar and /importavatar).
 *
 * Export: everything the avatar wears (attachments as Firestorm .oxp linksets, wearables as their asset text plus
 * textures) into one .oxp file under <user app dir>/exports. Import: the newest export, rezzed with Firestorm's
 * FSFloaterImport sequence (uploads, prims, link, attach) plus the wearables, created as new items and worn.
 *
 * Derived from Firestorm's fsfloaterexport.cpp / fsfloaterimport.cpp (Cinder Roxley, LGPL 2.1).
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#ifndef CF_AVATAR_EXPORT_H
#define CF_AVATAR_EXPORT_H

#include <string>
#include <string_view>

namespace cf::avatar_export
{
    // "/exportavatar [creator uuid ...]": uuids given replace CFExportAllowedCreators (saved)
    void start(std::string_view args);
    // "/importavatar": imports the newest .oxp in exportDir()
    void startImport();
    std::string exportDir();
}

#endif // CF_AVATAR_EXPORT_H
