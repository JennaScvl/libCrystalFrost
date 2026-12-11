/*
 * libcrystalfrost - the transforms the viewer sent for its objects (MultipleObjectUpdate), so that the simulator's echoes
 * of them don't drag an object being edited back to where it was a moment ago.
 *
 * While a manipulator drags, LLSelectMgr::sendMultipleUpdate sends the object's new position / rotation / scale every
 * few frames, and the simulator echoes each of them back in an object update a round trip later, by which time the
 * object has moved on. Applying those echoes makes the object jump back and forth (rubber-banding). Every value sent
 * is recorded here (LLSelectMgr::packMultipleUpdate); LLViewerObject::processUpdateMessage keeps the object's own value
 * for any part of an update that matches one the viewer sent recently. Anything else the simulator sends (a correction
 * because a move was refused, another agent's edit, physics) is applied as usual.
 *
 * Everything here runs on the library's thread.
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#ifndef CF_SENT_TRANSFORMS_H
#define CF_SENT_TRANSFORMS_H

#include "stdtypes.h"

class LLUUID;
class LLVector3;
class LLQuaternion;

namespace cf
{
    namespace sent_transforms
    {
        // LLSelectMgr::packMultipleUpdate: the values just packed for the object (type: the UPD_* flags; position is
        // parent-relative, as packed).
        void record(const LLUUID& id, U8 type, const LLVector3& position, const LLQuaternion& rotation,
                    const LLVector3& scale);

        // LLViewerObject::processUpdateMessage: whether each incoming value is an echo of one the viewer sent.
        bool isSentPosition(const LLUUID& id, const LLVector3& position_parent);
        bool isSentRotation(const LLUUID& id, const LLQuaternion& rotation);
        bool isSentScale(const LLUUID& id, const LLVector3& scale);
    }
}

#endif // CF_SENT_TRANSFORMS_H
