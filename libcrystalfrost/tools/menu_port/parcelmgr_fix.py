"""Re-runnable: Firestorm's llviewerparcelmgr.cpp/.h and llagentui.cpp/.h into port/, with the marked cuts."""
import sys
SP = r"R:\Temp\claude\9dd8c3c3ee72e7d7\5f7212dc-4628-46fa-944e-efd8a7730271\scratchpad"
sys.path.insert(0, SP)
from fixlib import FixFile
from portlib import FS, LIB, read, write

have = set(open(SP + '/have_h.txt').read().split()) | {"llparcelselection.h", "llagentui.h"}
for name in ("llviewerparcelmgr.cpp", "llviewerparcelmgr.h", "llagentui.cpp", "llagentui.h"):
    write(LIB + "port/" + name, read(FS + name))

H = FixFile(LIB + "port/llviewerparcelmgr.h"); H.cut_includes(have, "PARCELS"); H.save()
C = FixFile(LIB + "port/llviewerparcelmgr.cpp"); C.cut_includes(have, "PARCELS")
C.rep("""            if ((LLEnvironment::instance().isExtendedEnvironmentEnabled() && environment_changed))
            {
                LL_DEBUGS("ENVIRONMENT") << "Parcel environment version is " << parcel->getParcelEnvironmentVersion() << LL_ENDL;
                LLEnvironment::instance().requestParcel(local_id);
            }""", """            // CF-PORT-NEXT(ENVIRONMENT): request the parcel's environment when its version changed
            // (LLEnvironment::isExtendedEnvironmentEnabled() / requestParcel(local_id))
            (void)environment_changed;""")
C.cut_line("LLViewerParcelMedia::getInstance()->update(parcel);", "MEDIA")
C.stub("void LLViewerParcelMgr::onStartMusicResponse(const LLUUID &region_id, const S32 &parcel_id, const std::string &url, const bool &play)", "AUDIO", None, None, "parcel music (LLViewerAudio) is not ported")
C.stub("void LLViewerParcelMgr::optionallyStartMusic(const std::string &music_url, const S32 &local_id, const LLUUID &region_id, bool switched_parcel)", "AUDIO", None, None, "parcel music (LLViewerAudio) is not ported")
C.comment_out("    LLVector3 parcel_coord = parcel->getCenterpoint();", "            return false;\n        }\n    }", "ACCESS",
              "the agent's maturity preferences (LLAgentAccess) against the region's rating")
C.comment_out("        // Then check for music", "        }//if gAudiop", "AUDIO", "parcel music (gAudiop, LLViewerAudio, LLViewerParcelAskPlay) is not ported")
C.stub("void LLViewerParcelMgr::startBuyLand(bool is_for_group)", "BUY", None, "Land: buy")
C.stub("void LLViewerParcelMgr::startSellLand()", "BUY", None, "Land: sell")
C.rep('#include "llviewerparcelmgr.h"\n', '#include "llviewerparcelmgr.h"\n#include "cf_menu_unported.h"    // libcrystalfrost: the not-ported stubs\n', 1)
C.stub("void LLViewerParcelMgr::render()", "GL", None, None, "the selected land's outline (renderHighlightSegments, llglsandbox.cpp) is drawn by GL")
C.stub("void LLViewerParcelMgr::renderParcelCollision()", "GL", None, None, "the ban lines (renderCollisionSegments, llglsandbox.cpp) are drawn by GL")
C.s += """
// llglsandbox.cpp, verbatim (the ban line timer; the drawing is CF-PORT-NEXT(GL))
void LLViewerParcelMgr::resetCollisionTimer()
{
    mCollisionTimer.reset();
    mRenderCollision = true;
}
"""
C.save()
A = FixFile(LIB + "port/llagentui.cpp"); A.cut_includes(have, "UI")
A.save()
print("ok")
