/*
 * libcrystalfrost - seam for Firestorm's fsdata.h (FSData).
 *
 * FSData downloads Firestorm's support and developer lists (fsdata.xml)
 * from the Firestorm servers. That isn't ported, so the lists are empty, as
 * in Firestorm before the download arrives: no agent has a flag.
 * CF-PORT-NEXT(FSDATA): port fsdata.cpp.
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#ifndef FS_DATA_H
#define FS_DATA_H

#include "llsingleton.h"
#include "lluuid.h"
#include <string>
class LLSD;

class FSData : public LLSingleton<FSData>
{
    LLSINGLETON_EMPTY_CTOR(FSData);
public:
    enum flags_t
    {
        SUPPORT     = (1 << 0), //0x01 1
        DEVELOPER   = (1 << 1), //0x02 2
        QA          = (1 << 2), //0x04 4
        CHAT_COLOR  = (1 << 3), //0x08 8
        NO_SUPPORT  = (1 << 4), //0x10 16
        NO_USE      = (1 << 5), //0x20 32
        NO_SPAM     = (1 << 6), //0x40 64
        GATEWAY     = (1 << 7), //0x80 128
    };

    bool isAgentFlag(const LLUUID& agent_id, FSData::flags_t flag) const { return false; }
    bool isDeveloper(const LLUUID& avatar_id) const { return false; }
    bool isSupport(const LLUUID& avatar_id) const { return false; }
    bool isQA(const LLUUID& avatar_id) const { return false; }
    S32 getAgentFlags(const LLUUID& avatar_id) const { return -1; }
    bool isSupportGroup(const LLUUID& id) const { return false; }
    bool isTestingGroup(const LLUUID& id) const { return false; }
    bool isFirestormGroup(const LLUUID& id) const { return false; }
    static LLSD getSystemInfo();
    std::string processRequestForInfo(const LLUUID& requester, const std::string& message, const std::string& name, const LLUUID& sessionid);
    static void callbackReqInfo(const LLSD &notification, const LLSD &response);
    void selectNextMOTD() {}
};

#endif // FS_DATA_H
