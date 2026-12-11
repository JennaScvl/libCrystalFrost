"""Build port/llviewermenu.cpp from the selected Firestorm chunks: include cuts, then the marked cuts and stubs.
Re-run after menu_select.py. Each stub's on_click name goes into the unported (red) list."""
import re, sys
SP = r"R:\Temp\claude\9dd8c3c3ee72e7d7\5f7212dc-4628-46fa-944e-efd8a7730271\scratchpad"
sys.path.insert(0, SP)
from portlib import *
from cppchunks import strip_code

s = read(SP + "/llviewermenu_selected.cpp")
have = set(open(SP + '/have_h.txt').read().split())

# ---------------------------------------------------------------- includes
out = []
for line in s.split('\n'):
    m = re.match(r'^#include\s+"([^"]+)"(.*)$', line)
    if m and m.group(1).split('/')[-1] not in have:
        out.append('// CF-PORT-NEXT(MENUS): ' + line)
    else:
        out.append(line)
s = '\n'.join(out)
s = s.replace(' * @file llviewermenu.cpp',
              ' * @file llviewermenu.cpp\n'
              " * libcrystalfrost: the part of Firestorm's llviewermenu.cpp the right-click (pie and context) menus use, verbatim.\n"
              " * The rest is cut at the top level; each cut is marked CF-PORT-NEXT(MENUS) with the names it held. Handlers\n"
              " * whose target is not ported are stubs marked CF-PORT-NEXT(<area>); they log, and their menu items are drawn\n"
              " * red (port/seams/cf_menu_unported.cpp).", 1)

E = Edit.__new__(Edit)
E.path = LIB + "port/llviewermenu.cpp"
E.s = s

E.rep('#include "llviewermenu.h"\n',
      '#include "llviewermenu.h"\n#include "cf_menu_unported.h"    // libcrystalfrost: the not-ported stubs\n'
      '#include "llmutelist.h"          // libcrystalfrost: Firestorm gets it through llpanelblockedlist.h (not ported)\n', 1)


def body_of(text, sig):
    i = text.index(sig)
    j = text.index('{', i + len(sig) - 1)
    depth = 0
    k = j
    clean = strip_code(text)
    while True:
        c = clean[k]
        if c == '{':
            depth += 1
        elif c == '}':
            depth -= 1
            if depth == 0:
                break
        k += 1
    return i, j, k


def stub_func(sig, area, ret=None, log=None):
    """Replace a free function's body. ret: return expression or None for void."""
    i, j, k = body_of(E.s, sig)
    lines = ["{", f"    // CF-PORT-NEXT({area}): Firestorm's body is not ported (its target is not)."]
    if log:
        lines.append(f'    cf::menu::notPorted("{log}");')
    if ret is not None:
        lines.append(f"    return {ret};")
    lines.append("}")
    E.s = E.s[:j] + "\n".join(lines) + E.s[k + 1:]


HANDLE_EVENT_RE = re.compile(r'bool\s+handleEvent\s*\(\s*const\s+LLSD\s*&\s*\w*\s*\)')


def stub_listener(cls, area, log, ret="true"):
    """Replace the handleEvent body of a view_listener_t class."""
    start = re.search(r'class\s+' + cls + r'\s*:\s*public\s+view_listener_t', E.s).start()
    sig_pos = HANDLE_EVENT_RE.search(E.s, start).start()
    clean = strip_code(E.s)
    j = E.s.index('{', sig_pos)
    depth = 0
    k = j
    while True:
        c = clean[k]
        if c == '{':
            depth += 1
        elif c == '}':
            depth -= 1
            if depth == 0:
                break
        k += 1
    E.s = (E.s[:j] + "{\n"
           f"        // CF-PORT-NEXT({area}): Firestorm's handler is not ported (its target is not).\n"
           + (f'        cf::menu::notPorted("{log}");\n' if log else "")
           + f"        return {ret};\n    }}" + E.s[k + 1:])


def comment_out(start_text, end_text, area, note=""):
    """Comment out whole lines from the line containing start_text to the line containing end_text (inclusive)."""
    a = 0
    while True:  # the first occurrence on a line that is not already commented out
        a = E.s.index(start_text, a)
        ls = E.s.rfind('\n', 0, a) + 1
        if not E.s[ls:a].lstrip().startswith('//'):
            break
        a += 1
    a = ls
    b = E.s.index(end_text, a)
    b = E.s.find('\n', b + len(end_text) - 1)
    b = len(E.s) if b < 0 else b
    block = E.s[a:b]
    ind = block[:len(block) - len(block.lstrip(' '))]
    commented = '\n'.join('// ' + l if l.strip() else l for l in block.split('\n'))
    head = f"{ind}// CF-PORT-NEXT({area}): {note}\n" if note else f"{ind}// CF-PORT-NEXT({area}):\n"
    E.s = E.s[:a] + head + commented + E.s[b:]


def cut_line(text, area, n=1):
    live = [l for l in E.s.split('\n') if text in l and not l.lstrip().startswith('//')]
    assert len(live) == n, (text, len(live))
    out = []
    for line in E.s.split('\n'):
        if text in line and not line.lstrip().startswith('//'):
            ind = line[:len(line) - len(line.lstrip())]
            out.append(f"{ind}// CF-PORT-NEXT({area}): {line.strip()}")
        else:
            out.append(line)
    E.s = '\n'.join(out)


# ---------------------------------------------------------------- parcels (land selection is not ported)
comment_out("class LLMenuParcelObserver : public LLParcelObserver", "static LLMenuParcelObserver* gMenuParcelObserver = NULL;",
            "PARCELS", "the land menu's buy / buy-pass enabling follows the parcel selection (LLViewerParcelMgr's\n"
            "// observers and parcel selection are not ported)")
comment_out("LLMenuParcelObserver::LLMenuParcelObserver()", "    LLViewerParcelMgr::getInstance()->addObserver(this);\n}", "PARCELS")
comment_out("void LLMenuParcelObserver::changed()", "// </FS:Ansariel> FIRE-4454: Cache controls because of performance reasons\n    }\n}", "PARCELS")
stub_listener("LLLandBuyPass", "PARCELS", "Land.BuyPass")
stub_listener("LLLandEnableBuyPass", "PARCELS", None, "true")

# ---------------------------------------------------------------- init_menus: the parcel observer and SLM updater stay out
cut_line("gMenuParcelObserver = new LLMenuParcelObserver();", "PARCELS")
cut_line("gSLMMenuUpdater = new LLSLMMenuUpdater();", "marketplace")

# ---------------------------------------------------------------- cleanup_menus
cut_line("delete gSLMMenuUpdater;", "marketplace")
cut_line("gSLMMenuUpdater = nullptr;", "marketplace")
cut_line("delete gMenuParcelObserver;", "PARCELS")
cut_line("gMenuParcelObserver = NULL;", "PARCELS")

# ---------------------------------------------------------------- handlers whose targets are not ported
stub_listener("LLAdvancedAppearanceToXML", "DEBUG", "Advanced.AppearanceToXML")
stub_func("void derenderObject(bool permanent)", "BLACKLIST", None, "Object.Derender")
stub_func("void destroy_texture(const LLUUID& id)", "TEXREFRESH", None, None)
stub_listener("LLObjectReportAbuse", "REPORT", "Object.ReportAbuse")
comment_out("    if (!LLMaterialEditor::capabilitiesAvailable())", "        return false;" + chr(10) + "    }", "MATERIALS-EDIT", "LLMaterialEditor (not ported) says whether the region has the material capabilities")
stub_listener("LLObjectBuild", "BUILD", "Object.Build")
stub_func("void update_camera()", "BUILD", None, None)
stub_func("void handle_object_edit()", "BUILD", None, "Object.Edit")
stub_func("void handle_object_edit_gltf_material()", "MATERIALS-EDIT", None, "Object.EditGLTFMaterial")
stub_listener("LLLandBuild", "BUILD", "Land.Build")
stub_func("bool enable_object_select_in_pathfinding_linksets()", "PATHFINDING", "true")
stub_func("bool visible_object_select_in_pathfinding_linksets()", "PATHFINDING", "true")
stub_func("bool enable_object_select_in_pathfinding_characters()", "PATHFINDING", "true")

# ---------------------------------------------------------------- batch 2
stub_func("void LLSLMMenuUpdater::checkMerchantStatus(bool force)", "marketplace", None, None)
cut_line("LLPanelBlockedList::showPanelAndSelect(mute.mID);", "UI", 2)
stub_listener("LLAvatarReportAbuse", "REPORT", "Avatar.ReportAbuse")
stub_func("void handle_buy_object(LLSaleInfo sale_info)\n{", "BUY", None, "Object.Buy")
stub_func("void handle_buy_contents(LLSaleInfo sale_info)\n{", "BUY", None, "Object.BuyContents")
stub_func("bool enable_bridge_function()", "BRIDGE", "true")
stub_listener("LLTogglePanelPeopleTab", "UI", "People panel tab")
comment_out("LLHUDEffectSpiral* effectp = (LLHUDEffectSpiral*)LLHUDManager::getInstance()->createViewerEffect(LLHUDObject::LL_HUD_EFFECT_POINT, true);",
            "effectp->setColor(LLColor4U(gAgent.getEffectColor()));", "HUDEFFECTS", "the derez point effect (others see it too)")
for _ in range(2):
    comment_out("LLHUDEffectResetSkeleton* effectp = (LLHUDEffectResetSkeleton*)LLHUDManager",
                "effectp->setResetAnimations(", "HUDEFFECTS",
                "the reset-skeleton viewer effect (resets the own skeleton and tells others)")
stub_func("void handle_buy()\n{", "BUY", None, "Object.Buy")
stub_func("void handle_script_info()\n{", "BRIDGE", None, "Object.ScriptInfo")
stub_listener("LLAvatarToggleMyProfile", "PROFILES", "Avatar.ToggleMyProfile")
stub_func("bool complete_give_money(const LLSD& notification, const LLSD& response, LLObjectSelectionHandle selection)", "PAY", "false", "Pay")
stub_func("void handle_now_wearing()\n{", "UI", None, "NowWearing")
stub_listener("LLLandEdit", "PARCELS", "Land.Edit")
stub_listener("LLWorldEnableBuyLand", "PARCELS", None, "true")
stub_func("bool enable_buy_land()\n{", "PARCELS", "true")
stub_func("void handle_buy_land()\n{", "PARCELS", None, "Land.Buy")
comment_out("bool queue_actions(LLFloaterScriptQueue* q, const std::string& msg)", "\n}", "SCRIPTS",
            "the script queue floaters (reset / run / stop scripts in the selection) are not ported")
stub_func("void handle_selected_script_action(const std::string& action)", "SCRIPTS", None, "Tools.SelectedScriptAction")

# ---------------------------------------------------------------- batch 3
stub_listener("LLUpdateMembershipLabel", "BENEFITS", None, "true")
cut_line("LLFloaterCamera::resetCameraMode();", "CAMERA")
cut_line("init_menu_file();", "UI")
cut_line("LLBuyCurrencyHTML::openCurrencyFloater( LLTrans::getString( \"this_object_costs\", args ), total_price );", "BUY")   # the File menu's callbacks (llviewermenufile.cpp, uploads)
for name, target in [("Pathfinding.Linksets.Select", "LLFloaterPathfindingLinksets::openLinksetsWithSelectedObjects"),
                     ("Pathfinding.Characters.Select", "LLFloaterPathfindingCharacters::openCharactersWithSelectedObjects")]:
    E.rep(f'    commit.add("{name}", boost::bind(&{target}));',
          f'    // CF-PORT-NEXT(PATHFINDING): commit.add("{name}", boost::bind(&{target}));\n'
          f'    commit.add("{name}", [](LLUICtrl*, const LLSD&) {{ cf::menu::notPorted("{name}"); }});')

# ---------------------------------------------------------------- automatic stubs (menu_autostub.py): handlers that need
# what is not ported (mostly the Advanced / Develop menus' renderer debug state)
from cppchunks import split_chunks as _split, chunk_names as _names


def _area(sym):
    return "DEBUG" if ("Advanced" in sym or "Develop" in sym or sym.startswith("handle_dump") or "debug" in sym.lower()) else "MENUBAR"


def auto_stub(sym):
    chunks = _split(E.s)
    for s, e, k in chunks:
        if k != 'code':
            continue
        t = E.s[s:e]
        c = strip_code(t)
        b = c.find('{')
        if b < 0:
            continue
        head = c[:b]
        cls = re.search(r'\bclass\s+(\w+)', head)
        if cls and cls.group(1) == sym:
            if not HANDLE_EVENT_RE.search(t):
                raise RuntimeError("no handleEvent in " + sym)
            ret = "false" if "Check" in sym else "true"
            stub_listener(sym, _area(sym), None if ("Check" in sym or "Enable" in sym or "Visible" in sym) else sym, ret)
            return
        if cls or '(' not in head:
            continue
        names = _names(c)
        if sym not in names and sym.split('::')[-1] not in names:
            continue
        p = head.find('(')
        m = re.search(r'([A-Za-z_~][\w:]*)\s*$', head[:p])
        if not m or m.group(1) != sym:
            continue
        ret_type = head[:m.start()].strip()
        ret_type = re.sub(r'^(static|inline|virtual)\s+', '', ret_type).strip()
        lo = sym.split('::')[-1].lower()
        if ret_type in ("void", ""):
            ret = None
        elif ret_type == "bool":
            ret = "true" if (lo.startswith("enable") or "visible" in lo or lo.startswith("can")) else "false"
        elif '&' in ret_type:
            raise RuntimeError("reference return in " + sym)
        else:
            ret = "{}"
        log = None if ret is not None else sym
        body = ["{", f"    // CF-PORT-NEXT({_area(sym)}): Firestorm's body is not ported (its target is not)."]
        if log:
            body.append(f'    cf::menu::notPorted("{log}");')
        if ret is not None:
            body.append(f"    return {ret};")
        body.append("}")
        # replace the body: from the first '{' of the chunk to its end brace
        depth = 0
        j = s + b
        k2 = j
        cc = strip_code(E.s)
        while True:
            ch = cc[k2]
            if ch == '{':
                depth += 1
            elif ch == '}':
                depth -= 1
                if depth == 0:
                    break
            k2 += 1
        E.s = E.s[:j] + "\n".join(body) + E.s[k2 + 1:]
        return
    raise RuntimeError("not found: " + sym)


try:
    _auto = [l.strip() for l in open(SP + "/menu_autostub.txt") if l.strip()]
except FileNotFoundError:
    _auto = []
for _sym in _auto:
    auto_stub(_sym)

E.save()
print("ok")
