/*
 * libcrystalfrost - FSData's support info request for the FSData seam (see fsdata.h).
 *
 * The support/developer/QA lists (FSData's downloaded data) aren't loaded, so no request is ever honoured.
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#include "llviewerprecompiledheaders.h"
#include "fsdata.h"

#include "llnotifications.h"
#include "lltrans.h"

// fsdata.cpp, verbatim
std::string FSData::processRequestForInfo(const LLUUID& requester, const std::string& message, const std::string& name, const LLUUID& sessionid)
{
    const std::string detectstring = "/reqsysinfo";
    if (message.find(detectstring) != 0)
    {
        return message;
    }

    if (!isSupport(requester) && !isDeveloper(requester) && !isQA(requester))
    {
        return message;
    }

    std::string outmessage = LLTrans::getString("Reqsysinfo_Chat_NoReason");
    std::string reason("");
    if (message.length() > detectstring.length())
    {
        //there is more to it!
        reason = message.substr(detectstring.length());
        LLStringUtil::format_map_t reason_args;
        reason_args["REASON"] = reason;
        outmessage = LLTrans::getString("Reqsysinfo_Chat_Reason", reason_args);
        reason = LLTrans::getString("Reqsysinfo_Reason", reason_args);
    }

    LLSD args;
    args["REASON"] = reason;
    args["NAME"] = name;
    LLNotifications::instance().add("FireStormReqInfo", args, LLSD().with("from_id", requester).with("session_id", sessionid), callbackReqInfo);

    return outmessage;
}

// CF-PORT-NEXT(FSDATA): fsdata.cpp sends the system information (getSystemInfo()) as an IM to the requester when
// the user agrees. Never reached: nobody is support, developer or QA here.
//static
void FSData::callbackReqInfo(const LLSD &notification, const LLSD &response)
{
}

// CF-PORT-NEXT(FSDATA): fsdata.cpp gathers the viewer, OS, CPU, GPU and settings summary (LLAppViewer::getViewerInfo())
// into "Part1"/"Part2" text. Not ported: both parts are empty.
//static
LLSD FSData::getSystemInfo()
{
    LLSD sysinfo;
    sysinfo["Part1"] = "";
    sysinfo["Part2"] = "";
    return sysinfo;
}
