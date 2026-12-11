import os, re, sys, json, collections
SP = r"R:\Temp\claude\9dd8c3c3ee72e7d7\5f7212dc-4628-46fa-944e-efd8a7730271\scratchpad"
sys.path.insert(0, SP)
from cppchunks import strip_code
LIB = "M:/Projects/libCrystalFrost/libcrystalfrost/"
EXCLUDE = {"llfloaterpreference.cpp", "llfloaterpreference.h", "llviewercontrol.cpp", "llviewermenu.cpp",
           "fspanelpreferenceuisounds.cpp", "llsearchableui.cpp", "cf_settings.cpp", "cf_menu_unported.cpp",
           # generated lists, not code
           "cf_prefs_wired.inc", "cf_prefs_unwired.cpp", "cf_menu_unported_list.inc", "cf_menu_floaters.inc"}
def comments_only_strip(s):
    # blank comments, keep strings
    out = []; i = 0; n = len(s)
    while i < n:
        if s.startswith("//", i):
            j = s.find("\n", i); j = n if j < 0 else j; out.append(" " * (j - i)); i = j
        elif s.startswith("/*", i):
            j = s.find("*/", i + 2); j = n if j < 0 else j + 2; out.append(re.sub(r"[^\n]", " ", s[i:j])); i = j
        elif s[i] == '"':
            j = i + 1
            while j < n and s[j] != '"':
                j += 2 if s[j] == "\\" else 1
            out.append(s[i:j + 1]); i = j + 1
        elif s[i] == "'":
            j = i + 1
            while j < n and s[j] != "'":
                j += 2 if s[j] == "\\" else 1
            out.append(s[i:j + 1]); i = j + 1
        else:
            out.append(s[i]); i += 1
    return "".join(out)
def live_reads():
    reads = collections.defaultdict(set)
    for sub in ("port", "client"):
        for root, _, fs in os.walk(LIB + sub):
            for f in fs:
                if not f.endswith((".cpp", ".h", ".inc")) or f in EXCLUDE:
                    continue
                s = comments_only_strip(open(os.path.join(root, f), encoding="utf-8", errors="ignore").read())
                rel = os.path.relpath(os.path.join(root, f), LIB).replace("\\", "/")
                for m in re.finditer(r'"([A-Za-z_][A-Za-z0-9_]*)"', s):
                    reads[m.group(1)].add(rel)
    return reads
if __name__ == "__main__":
    sv = json.load(open(SP + "/prefs_survey.json"))
    reads = live_reads()
    byfile = collections.defaultdict(list)
    for k in sv["panels"]:
        if k in reads:
            byfile[", ".join(sorted(reads[k]))].append(k)
    for f, ks in sorted(byfile.items(), key=lambda x: -len(x[1])):
        print(f"[{f}] {' '.join(ks)}")
