"""LLViewerThrottle (verbatim) replaces the session's fixed AgentThrottle: ThrottleBandwidthKBPS works."""
import re, sys
SP = r"R:\Temp\claude\9dd8c3c3ee72e7d7\5f7212dc-4628-46fa-944e-efd8a7730271\scratchpad"
sys.path.insert(0, SP)
from fixlib import FixFile, auto_stub_function
from portlib import FS, LIB, read, write
have = set(open(SP + "/have_h.txt").read().split()) | {"llviewerthrottle.h"}
for n in ("llviewerthrottle.cpp", "llviewerthrottle.h"):
    write(LIB + "port/" + n, read(FS + n))
    x = FixFile(LIB + "port/" + n)
    x.cut_includes(have, "STATS")
    if n.endswith(".cpp"):
        x.rep('#include "llviewerthrottle.h"\n', '#include "llviewerthrottle.h"\n#include "cf_menu_unported.h"    // libcrystalfrost: the not-ported stubs\n', 1)
        try:
            for sym in [l.strip() for l in open(SP + "/throttle_autostub.txt") if l.strip()]:
                auto_stub_function(x, sym, "STATS", None)
        except FileNotFoundError:
            pass
    x.save()
with open(SP + "/have_h.txt") as h:
    if "llviewerthrottle.h" not in h.read().split():
        open(SP + "/have_h.txt", "a").write("llviewerthrottle.h\n")
c = FixFile(LIB + "CMakeLists.txt")
if "port/llviewerthrottle.cpp" not in c.s:
    c.rep("    port/llviewercontrol.cpp\n", "    port/llviewercontrol.cpp\n    port/llviewerthrottle.cpp\n")
c.save()

S = FixFile(LIB + "client/cf_session.cpp")
if "gViewerThrottle.load();" not in S.s:
    S.rep('        const std::string template_file = gDirUtilp->add(config.data_dir, "message_template.msg");\n',
          '        // llstartup.cpp (STATE_FIRST): Load the throttle settings\n'
          '        gViewerThrottle.load();\n\n'
          '        const std::string template_file = gDirUtilp->add(config.data_dir, "message_template.msg");\n')
    S.rep("        mImpl->sendAgentThrottle();\n",
          "        // process_agent_movement_complete(), verbatim\n        gViewerThrottle.sendToSim();\n")
    S.rep("        gAssetStorage->checkForTimeouts();\n",
          "        gAssetStorage->checkForTimeouts();\n"
          "        gViewerThrottle.setBufferLoadRate(gMessageSystem->getBufferLoadRate());\n"
          "        gViewerThrottle.updateDynamicThrottle();\n")
    # the fixed throttle goes
    S.rep("        constexpr F32   THROTTLE_KBPS                = 3000.f; // ThrottleBandwidthKBPS\n", "")
    S.rep("""        // BW_PRESET_1000 from llviewerthrottle.cpp, scaled to THROTTLE_KBPS.
        // Order: resend, land, wind, cloud, task, texture, asset.
        const F32 THROTTLE_PRESET_1000[7] = { 100, 100, 20, 20, 310, 310, 140 };

""", "")
    S.rep("        void sendAgentThrottle();\n", "")
    i = S.s.index("    void Session::Impl::sendAgentThrottle()\n")
    j = S.s.index("    void Session::Impl::sendAgentHeightWidth()\n")
    S.s = S.s[:i] + S.s[j:]
    S.rep('#include "llavatarpropertiesprocessor.h"\n', '#include "llavatarpropertiesprocessor.h"\n#include "llviewerthrottle.h"\n', 1)
S.save()
print("ok")
