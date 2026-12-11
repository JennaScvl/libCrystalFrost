"""Generates port/seams/cf_prefs_wired.inc for cf_prefs_unwired.cpp: which preference controls are drawn red.
Re-run after porting anything that reads preference settings (see the wire-red-prefs-on-port memory)."""
import os, re, sys, json, glob, collections
SP = os.path.dirname(os.path.abspath(__file__))   # prefs_reads.py + prefs_wired_overrides.txt live beside this script
sys.path.insert(0, SP)
from prefs_reads import live_reads, comments_only_strip
LIB = "M:/Projects/libCrystalFrost/libcrystalfrost/"
FSN = "M:/Projects/libCrystalFrost/indra/newview/"
XUI = FSN + "skins/default/xui/en/"

# ---- settings that exist
def settings_names():
    names = set()
    for f in ("settings.xml", "settings_per_account.xml"):
        s = open(FSN + "app_settings/" + f, encoding="utf-8", errors="ignore").read()
        # each setting is <key>Name</key><map><key>Comment</key>... (indentation varies; an XML comment may sit
        # between the key and its map, as on the deprecated ones)
        names |= set(re.findall(r"<key>([^<]+)</key>\s*(?:<!--.*?-->\s*)*<map>\s*<key>Comment</key>", s))
    # colour swatches bind to the skin's colours (LLUIColorTable), not settings
    names |= set(re.findall(r'<color\s+name="([^"]+)"', open(FSN + "skins/default/colors.xml", encoding="utf-8", errors="ignore").read()))
    return names
SETTINGS = settings_names()

# ---- listener handlers that have a real effect here (the rest are GL / not-ported no-ops or stubs)
EFFECTIVE_LISTENERS = {
    "FSFloaterNearbyChat::handleChatHistoryStyleChanged", "LLViewerChat::signalChatFontChanged",
    "handleAutohideChatbarChanged", "handleAvatarHoverOffsetChanged", "handleAvatarLODChanged",
    "handleAvatarPhysicsLODChanged", "handleBandwidthChanged", "handleChatFontSizeChanged",
    "handleChatPersistTimeChanged", "handleConsoleMaxLinesChanged", "handleContactListShowSearchChanged",
    "handleDiskCacheHighWaterPctChanged", "handleDiskCacheLowWaterPctChanged", "handleDiskCacheSizeChanged",
    "handleGlobalOnlineStatusChanged", "handleLegacyTrimOptionChanged", "handleNaclAntiSpamAmountChanged",
    "handleNaclAntiSpamGlobalQueueChanged", "handleNaclAntiSpamTimeChanged", "handleRenderAvatarMouselookChanged",
    "handleRenderFarClipChanged", "handleRenderFriendsOnlyChanged", "handleRepartition",
    "handleStaticEyesChanged", "handleStatusbarTimeformatChanged", "handleUsernameFormatOptionChanged",
    "handleVelocityInterpolate", "handleVolumeLODChanged", "show_debug_menus", "toggle_show_menubar_location_panel",
    "handlePlayBentoIdleAnimationChanged", "handleSmallCameraFloaterChanged",
    "handleReflectionProbeDetailChanged", "handleReflectionProbeCountChanged",
    "handleMaxPartCountChanged",   # LLViewerPartSim::setMaxPartCount() (the particle sources, 2026-11-23)
}
ctl = open(LIB + "port/llviewercontrol.cpp", encoding="utf-8").read()
listener_wired = set()
for line in ctl.split("\n"):
    if line.strip().startswith("//"):
        continue
    m = re.search(r'setting_setup_signal_listener\(\s*gSaved\w+\s*,\s*"([^"]+)"\s*,\s*([\w:]+)', line)
    if m and m.group(2) in EFFECTIVE_LISTENERS:
        listener_wired.add(m.group(1))

# ---- overrides: +Name wired, -Name not wired (reviewed by hand)
plus, minus, red_cb_override = set(), set(), set()
for l in open(SP + "/prefs_wired_overrides.txt", encoding="utf-8"):
    l = l.split("#")[0].strip()
    if l.startswith("+"):
        plus.add(l[1:].strip())
    elif l.startswith("-"):
        minus.add(l[1:].strip())
    elif l.startswith("!"):
        red_cb_override.add(l[1:].strip())

reads = live_reads()
wired = ((set(reads) & SETTINGS) | listener_wired | plus) - minus

# ---- callbacks: registered in live code, and whether the target is a stub
def is_stub_body(text, pos):
    head = text[pos:pos + 400]
    return "CF-PORT-NEXT(" in head.split("\n", 3)[-1][:300] or "cf::menu::notPorted" in head
live_files = {}
for sub in ("port", "client"):
    for root, _, fs in os.walk(LIB + sub):
        for f in fs:
            if f.endswith((".cpp", ".h")):
                p = os.path.join(root, f)
                raw = open(p, encoding="utf-8", errors="ignore").read()
                live_files[p] = (raw, comments_only_strip(raw))
def find_def(fn):
    short = fn.split("::")[-1]
    cls = fn.split("::")[-2] if "::" in fn else None
    pat = (re.escape(cls) + r"\s*::\s*" if cls else r"(?<![\w:])") + re.escape(short) + r"\s*\([^;{}]*\)\s*(?:const\s*)?\{"
    for p, (raw, live) in live_files.items():
        m = re.search(pat, live)
        if m:
            return raw, m.end()
    return None, None
def body_at(raw, pos):
    depth, i = 1, pos
    while depth and i < len(raw):
        depth += {"{": 1, "}": -1}.get(raw[i], 0); i += 1
    return raw[pos:i]
FLOATER_RE = re.compile(r'LLFloaterReg::(?:show|toggle)\w*Instance\w*(?:<[^>]*>)?\(\s*"([\w_]+)"')
registered = {}        # callback name -> stub?
callback_floaters = set()   # (callback, floater) for handlers that only open floaters
for p, (raw, live) in live_files.items():
    for m in re.finditer(r'\.add\(\s*"([\w.]+)"\s*,', live):
        rest = live[m.end():m.end() + 300]
        stmt = rest.split(";")[0]
        t = re.search(r"&\s*([\w:]+)", stmt)
        stub = False
        body = stmt
        if t and "[" not in rest.split("&")[0]:
            raw2, pos = find_def(t.group(1))
            stub = bool(raw2) and is_stub_body(raw2, pos)
            if raw2:
                body = comments_only_strip(body_at(raw2, pos))
        floaters = FLOATER_RE.findall(body)
        # a handler that does nothing but open floaters (a few lines) is as good as they are
        if floaters and len([l for l in body.splitlines() if l.strip() and l.strip() not in "{}"]) <= 6:
            for f in floaters:
                callback_floaters.add((m.group(1), f))
        registered[m.group(1)] = registered.get(m.group(1), True) and stub

# menu-style handlers (view_listener_t::addMenu): live unless the menu port lists them as not ported
menu_unported = set(re.findall(r'"([^"]+)"', open(LIB + "port/seams/cf_menu_unported_list.inc", encoding="utf-8").read()))
for p, (raw, live) in live_files.items():
    for m in re.finditer(r'addMenu\(\s*new\s+\w+\s*(?:\([^)]*\))?\s*,\s*"([\w.]+)"', live):
        registered[m.group(1)] = m.group(1) in menu_unported

files = ["floater_preferences.xml"] + re.findall(r'filename="([^"]+)"', open(XUI + "floater_preferences.xml", encoding="utf-8").read())
used_cbs = set()
for f in files:
    s = open(XUI + f, encoding="utf-8", errors="ignore").read()
    used_cbs |= set(re.findall(r'<(?:[\w.]*\.)?(?:commit_callback|on_click)\s+function="([^"]+)"', s))
GLOBAL_OK = {"Floater.Show", "Floater.Toggle", "Floater.ToggleOrBringToFront"}   # checked at runtime
red_cbs = sorted(cb for cb in used_cbs if cb not in GLOBAL_OK and (cb not in registered or registered[cb] or cb in red_cb_override))
WIRING_CBS = ["Pref.UpdateIndirectMaxComplexity", "Pref.UpdateIndirectMaxNonImpostors", "Pref.MaturitySettings"]

# ---- control names only handled in stubbed / cut code of the preferences floater
fsrc = open(FSN + "llfloaterpreference.cpp", encoding="utf-8", errors="ignore").read()
praw, plive = next(v for k, v in live_files.items() if k.replace("\\", "/").endswith("port/llfloaterpreference.cpp"))
dead_text = ""
for sym in [l.strip() for l in open(SP + "/prefs_autostub.txt") if l.strip()]:
    short = sym.split("::")[-1]; cls = sym.split("::")[-2] if "::" in sym else None
    pat = (re.escape(cls) + r"::" if cls else r"(?<![\w:])") + re.escape(short) + r"\s*\([^;{}]*\)\s*(?:const\s*)?\{"
    m = re.search(pat, comments_only_strip(fsrc))
    if m:
        depth, i = 1, m.end()
        while depth and i < len(fsrc):
            depth += {"{": 1, "}": -1}.get(fsrc[i], 0); i += 1
        dead_text += fsrc[m.end():i]
dead_text += "\n".join(re.findall(r"//[^\n]*", praw))
code_names = lambda t: set(re.findall(r'(?:getChild|findChild|getChildView|childSetEnabled|childSetValue|childSetVisible)\s*(?:<[^>]*>)?\s*\(\s*"([\w ]+)"', t))
red_names = sorted(code_names(dead_text) - code_names(plive))

out = ["// Generated by tools/menu_port/prefs_wired.py: do not edit. Which preference controls cf_prefs_unwired.cpp",
       "// draws red. Re-run after porting anything that applies a preference setting.", "",
       "#ifdef CF_PREFS_WIRED_SETTINGS"]
out += [f'    "{n}",' for n in sorted(wired)]
out += ["#endif", "#ifdef CF_PREFS_RED_CALLBACKS"] + [f'    "{n}",' for n in red_cbs]
out += ["#endif", "#ifdef CF_PREFS_WIRING_CALLBACKS"] + [f'    "{n}",' for n in WIRING_CBS]
out += ["#endif", "#ifdef CF_PREFS_CALLBACK_FLOATERS"] + [f'    {{ "{c}", "{f}" }},' for c, f in sorted(callback_floaters)]
out += ["#endif", "#ifdef CF_PREFS_RED_NAMES"] + [f'    "{n}",' for n in red_names] + ["#endif", ""]
open(LIB + "port/seams/cf_prefs_wired.inc", "w", encoding="utf-8", newline="\n").write("\n".join(out))

# report
sv = json.load(open(SP + "/prefs_survey.json"))
per = collections.defaultdict(lambda: [0, 0])
for k, panels in sv["panels"].items():
    for p in panels:
        per[p][0] += 1
        per[p][1] += k in wired
print("wired settings", len(wired), "red callbacks", len(red_cbs), "red names", len(red_names))
for p, (t, w) in sorted(per.items()):
    print(f"  {p:45s} {w:3d}/{t:3d} settings wired")
print("red callbacks:", red_cbs)
print("callback floaters:", sorted(callback_floaters))
