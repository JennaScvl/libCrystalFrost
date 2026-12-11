"""After toolpie_merge.py: cut what is still not ported, restore the click actions."""
import sys, re
SP = r"R:\Temp\claude\9dd8c3c3ee72e7d7\5f7212dc-4628-46fa-944e-efd8a7730271\scratchpad"
sys.path.insert(0, SP)
from cppchunks import *
from portlib import FS, LIB, read, write, func

P = LIB + "port/lltoolpie.cpp"
s = read(P)
fs = read(FS + "lltoolpie.cpp")
have = set(open(SP + '/have_h.txt').read().split()) | {"lltoolselect.h"}

# includes
out = []
for line in s.split('\n'):
    m = re.match(r'^#include\s+"([^"]+)"(.*)$', line)
    if m and m.group(1).split('/')[-1] not in have:
        out.append('// CF-PORT-NEXT(TOOLS): ' + line)
    else:
        out.append(line)
s = '\n'.join(out)
s = s.replace(" * @file lltoolpie.cpp", " * @file lltoolpie.cpp\n * libcrystalfrost: Firestorm's lltoolpie.cpp, verbatim but for the marked cuts (CF-CUT / CF-PORT-NEXT).", 1)

DROP = {
    "HOVERTIPS": ["needs_tooltip", "LLToolPie::handleTooltipLand", "LLToolPie::handleTooltipObject", "show_inspector",
                  "LLToolPie::showAvatarInspector", "LLToolPie::showObjectInspector", "LLToolPie::handleTooltipObjectById"],
    "MEDIA": ["LLToolPie::playCurrentMedia", "LLToolPie::VisitHomePage", "LLToolPie::shouldAllowFirstMediaInteraction",
              "LLToolPie::handleMediaClick", "LLToolPie::handleMediaDblClick", "LLToolPie::handleMediaHover",
              "LLToolPie::handleMediaMouseUp", "cursor_from_parcel_media"],
    "CAMERA": ["intersect_ray_with_sphere", "LLToolPie::startCameraSteering", "LLToolPie::steerCameraWithMouse"],
}
STUB = {  # name -> (area, body)
    "LLToolPie::handleScrollWheelAny": ("MEDIA", "    // CF-PORT-NEXT(MEDIA): media scrolling (LLViewerMediaFocus) is not ported\n    return false;"),
    "LLToolPie::walkToClickedLocation": ("WORLD-PICK", "    // CF-PORT-NEXT(WORLD-PICK): click to walk needs land picks\n    return false;"),
    "LLToolPie::teleportToClickedLocation": ("WORLD-PICK", "    // CF-PORT-NEXT(WORLD-PICK): click to teleport needs land picks\n    return false;"),
    "LLToolPie::stopClickToWalk": ("WORLD-PICK", "    // CF-PORT-NEXT(WORLD-PICK): click to walk (its autopilot and destination blob) is not ported"),
    "LLToolPie::showVisualContextMenuEffect": ("HUDEFFECTS", "    // CF-PORT-NEXT(HUDEFFECTS): the point-at beam to the right-clicked spot (others see it too)"),
    "handle_click_action_play": ("MEDIA", '    // CF-PORT-NEXT(MEDIA): parcel media play / pause\n    cf::menu::notPorted("click action: play media");'),
    "handle_click_action_open_media": ("MEDIA", '    // CF-PORT-NEXT(MEDIA): open the object\'s media URL\n    cf::menu::notPorted("click action: open media");'),
}

chunks = split_chunks(s)
res = []
for st, en, k in chunks:
    t = s[st:en]
    if k == 'code':
        names = chunk_names(strip_code(t))
        hit = None
        for area, lst in DROP.items():
            if names & set(lst):
                hit = area
        if hit:
            res.append(f"// CF-PORT-NEXT({hit}): " + ", ".join(sorted(names)) + "\n")
            continue
        stub = [n for n in names if n in STUB]
        cc = strip_code(t)
        if stub and cc.find('{') >= 0 and '(' in cc[:cc.find('{')]:
            area, body = STUB[stub[0]]
            c = strip_code(t)
            b = c.find('{')
            res.append(t[:b] + "{\n" + body + "\n}\n")
            continue
    res.append(t)
s = ''.join(res)

# the click actions (sit, pay, buy, open, play, open media, zoom), verbatim
a = fs.index("    // If it's a left-click, and we have a special action, do it.")
b = fs.index('    // put focus back "in world"', a)
block = fs[a:b]
cut_start = s.index("    // CF-PORT-NEXT(CLICK-ACTIONS): If it's a left-click, and we have a special action, do it")
cut_end = s.index('    // put focus back "in world"', cut_start)
s = s[:cut_start] + block + s[cut_end:]

s = s.replace('#include "lltoolpie.h"\n', '#include "lltoolpie.h"\n#include "cf_menu_unported.h"    // libcrystalfrost: the not-ported stubs\n', 1)

# the seam's versions that still had the menu / click-action cuts: Firestorm's (now that menus and selection exist)
for sig in ("bool LLToolPie::handleRightMouseDown(S32 x, S32 y, MASK mask)", "void LLToolPie::handleDeselect()"):
    old = func(s, sig)
    # keep the seam's leading comment line out: replace from the signature
    s = s.replace(old, func(fs, sig), 1)
s = s.replace("// lltoolpie.cpp, verbatim but for handleRightClickPick() (CF-PORT-NEXT(PIE): the pie and context menus)\n", "", 1)
s = s.replace("""        // Open always opens the parent.
        // CF-PORT-NEXT(CLICK-ACTIONS): if (parent && parent->allowOpen()) cursor = UI_CURSOR_TOOLOPEN;
""", """        // Open always opens the parent.
        if (parent && parent->allowOpen())
        {
            cursor = UI_CURSOR_TOOLOPEN;
        }
""", 1)
write(P, s)
print("ok")
