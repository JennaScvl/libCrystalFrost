"""Re-runnable: Firestorm's environment (EEP) into port/ verbatim: LLEnvironment, LLSettingsVO*, LLSky, LLVOSky,
LLAtmospherics, LLVOWLSky, the LLWL handlers, LLRegionInfoModel, LLEstateInfoModel. Include cuts, hand cuts
(env_cuts.py), then per-file auto stubs (env_autostub_<file>.txt, filled by file_autostub.py from compile errors)."""
import os, shutil, sys
SP = r"R:\Temp\claude\9dd8c3c3ee72e7d7\5f7212dc-4628-46fa-944e-efd8a7730271\scratchpad"
sys.path.insert(0, SP)
from fixlib import FixFile, auto_stub_function
from portlib import FS, LIB, read, write

BASES = ["llenvironment", "llsettingsvo", "llsky", "llvosky", "lllegacyatmospherics", "llvowlsky",
         "llwlhandlers", "llregioninfomodel", "llestateinfomodel", "lldrawpoolwlsky"]
OLD = "M:/Projects/libCrystalFrost_step5_removed/llenvironment_seam/"
if os.path.exists(LIB + "port/seams/llenvironment.h"):
    os.makedirs(OLD, exist_ok=True)
    shutil.move(LIB + "port/seams/llenvironment.h", OLD + "llenvironment.h")
new_h = {b + ".h" for b in BASES}
have = set(open(SP + "/have_h.txt").read().split()) | new_h
files = {}
for b in BASES:
    for ext in (".cpp", ".h"):
        write(LIB + "port/" + b + ext, read(FS + b + ext))
        F = FixFile(LIB + "port/" + b + ext)
        F.cut_includes(have, "ENVIRONMENT")
        files[b + ext] = F
for b in BASES:
    F = files[b + ".cpp"]
    F.rep(f'#include "{b}.h"\n', f'#include "{b}.h"\n#include "cf_menu_unported.h"    // libcrystalfrost: the not-ported stubs\n', 1)
if os.path.exists(SP + "/env_cuts.py"):
    exec(open(SP + "/env_cuts.py").read())
for b in BASES:
    try:
        autos = [l.strip() for l in open(SP + f"/env_autostub_{b}.txt") if l.strip()]
    except FileNotFoundError:
        autos = []
    for sym in autos:
        auto_stub_function(files[b + ".cpp"], sym, "ENVIRONMENT", None)
for F in files.values():
    F.save()
hv = open(SP + "/have_h.txt").read().split()
with open(SP + "/have_h.txt", "a") as h:
    for n in sorted(new_h):
        if n not in hv:
            h.write(n + "\n")
c = FixFile(LIB + "CMakeLists.txt")
if "port/llenvironment.cpp" not in c.s:
    c.rep("    port/llviewerthrottle.cpp\n", "    port/llviewerthrottle.cpp\n" + "".join(f"    port/{b}.cpp\n" for b in BASES))
c.save()
print("ok")
