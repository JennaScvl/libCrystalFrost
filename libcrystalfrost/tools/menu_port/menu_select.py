import sys, re, json
SP = r"R:\Temp\claude\9dd8c3c3ee72e7d7\5f7212dc-4628-46fa-944e-efd8a7730271\scratchpad"
sys.path.insert(0, SP)
from cppchunks import *
from portlib import FS, LIB, read, write

src = read(FS + "llviewermenu.cpp")
chunks = split_chunks(src)

XUI = "M:/Projects/libCrystalFrost/indra/newview/skins/default/xui/en/"
MENUS = ["menu_pie_object.xml", "menu_pie_avatar_self.xml", "menu_pie_avatar_other.xml", "menu_pie_attachment_self.xml",
         "menu_pie_attachment_other.xml", "menu_pie_land.xml", "menu_pie_mute_particle.xml", "menu_object.xml",
         "menu_avatar_self.xml", "menu_avatar_other.xml", "menu_attachment_self.xml", "menu_attachment_other.xml",
         "menu_land.xml", "menu_mute_particle.xml", "menu_viewer.xml"]
needed_regs = set()
for m in MENUS:
    needed_regs |= set(re.findall(r'function="([^"]+)"', read(XUI + m)))
EXTRA_FILE = SP + "/menu_extra_keep.txt"   # extra names (registrations or symbols) to keep, one per line
extra = set()
try:
    extra = set(l.strip() for l in open(EXTRA_FILE) if l.strip() and not l.startswith('#'))
except FileNotFoundError:
    pass
needed_regs |= extra


def find_chunk(sig):
    for idx, (s, e, k) in enumerate(chunks):
        if k == 'code':
            t = src[s:e]
            p = t.find(sig)
            if p >= 0 and (t.find('{') < 0 or p < t.find('{') + 1):
                return idx
    raise KeyError(sig)


REG_FUNCS = ["void initialize_menus()\n{", "static void register_agent_ui_callbacks()\n{",
             "void initialize_edit_menu()\n{", "void initialize_spellcheck_menu()\n{"]
# the edit and spellcheck menus' registrations serve every text widget's context menu: kept whole
WHOLE_FUNCS = {"void initialize_edit_menu()\n{", "void initialize_spellcheck_menu()\n{"}
REG_RE = re.compile(r'(?:addMenu\s*\((?:[^"]|\n)*?|\.add\s*\(\s*)"([^"]+)"')
IS_REG = re.compile(r'\b(addMenu|\.add)\s*\(')
reg_names_seen = set()
regfuncs = {}
for sig in REG_FUNCS:
    idx = find_chunk(sig)
    s0, e0, _ = chunks[idx]
    t0 = src[s0:e0]
    ob = t0.index('{'); cb = t0.rindex('}')
    body = t0[ob + 1:cb]
    stmts = split_chunks(body)
    keep_stmt = []
    for (s, e, k) in stmts:
        t = body[s:e]
        if k != 'code':
            keep_stmt.append((s, e, k, True)); continue
        is_reg = bool(IS_REG.search(t))
        reg = REG_RE.findall(t) if is_reg else []
        if sig in WHOLE_FUNCS:
            keep = True
            reg_names_seen.update(reg)
        elif is_reg and reg:
            keep = any(r in needed_regs for r in reg)
            reg_names_seen.update(reg)
        else:
            keep = True
        keep_stmt.append((s, e, k, keep))
    kept_text = ''.join(body[s:e] for s, e, k, kp in keep_stmt if kp and k == 'code' and IS_REG.search(body[s:e]))
    kept_refs = refs(strip_code(kept_text))
    final_stmt = []
    for s, e, k, kp in keep_stmt:
        t = body[s:e]
        if k == 'code' and kp and not IS_REG.search(t) and sig not in WHOLE_FUNCS:
            names = chunk_names(strip_code(t))
            is_call = re.match(r'\s*[A-Za-z_]\w*\s*\(\s*\)\s*;', strip_code(t))   # a bare call, e.g. register_agent_ui_callbacks();
            if names and not is_call and not (names & kept_refs) and not re.search(r'Registrar\s*&', t):
                kp = False
        final_stmt.append((s, e, k, kp))
    regfuncs[idx] = (ob, cb, body, final_stmt)

# --- global closure over top-level chunks
defs = {}
for idx, (s, e, k) in enumerate(chunks):
    if k != 'code' or idx in regfuncs:
        continue
    for nm in chunk_names(strip_code(src[s:e])):
        defs.setdefault(nm.split('::')[-1], set()).add(idx)
        defs.setdefault(nm, set()).add(idx)

seed_refs = set()
for idx, (ob, cb, body, final_stmt) in regfuncs.items():
    for s, e, k, kp in final_stmt:
        if kp and k == 'code':
            seed_refs |= refs(strip_code(body[s:e]))

ALWAYS = set(['LLViewerMenuHolderGL', 'gMenuHolder', 'gMenuBarView', 'gEditMenu', 'gPopupMenuView', 'gLoginMenuBarView',
              'init_menus']) | extra
keep = set(regfuncs)
work = list(seed_refs | ALWAYS)
seen = set()
why = {}
while work:
    r = work.pop()
    if r in seen:
        continue
    seen.add(r)
    for idx in defs.get(r, ()):
        if idx not in keep:
            keep.add(idx)
            why[idx] = r
            s, e, k = chunks[idx]
            work.extend(refs(strip_code(src[s:e])))

# unnamed declarations (static registrations, using, typedef, extern, templates) stay
for idx, (s, e, k) in enumerate(chunks):
    if k == 'code' and idx not in keep:
        t = strip_code(src[s:e])
        if not chunk_names(t) or re.match(r'\s*(typedef|using|extern|template)\b', t) or 'Register<' in t:
            keep.add(idx)

dropped = [i for i, (s, e, k) in enumerate(chunks) if k == 'code' and i not in keep]
print("chunks", len(chunks), "kept", len(keep), "dropped", len(dropped))
print("registrations needed but not found:", sorted(needed_regs - reg_names_seen - extra))
kept_lines = sum(src[s:e].count('\n') for i, (s, e, k) in enumerate(chunks) if i in keep)
print("kept lines ~", kept_lines)
json.dump({str(i): why.get(i, '') for i in keep}, open(SP + "/menu_keep_why.json", "w"), indent=0)


def wrap(text, width=110, indent=""):
    words = text.split(' ')
    lines, cur = [], ''
    for w in words:
        if len(cur) + len(w) + 1 > width:
            lines.append(cur); cur = w
        else:
            cur = (cur + ' ' + w).strip()
    lines.append(cur)
    return ("\n" + indent + "//     ").join(lines)


out = []
pending = []


def flush():
    if pending:
        names = []
        for i in pending:
            s, e, k = chunks[i]
            for nm in sorted(chunk_names(strip_code(src[s:e]))):
                if nm not in names:
                    names.append(nm)
        out.append("// CF-PORT-NEXT(MENUS): " + wrap(", ".join(names)) + "\n")
        pending.clear()


for idx, (s, e, k) in enumerate(chunks):
    if k == 'code' and idx not in keep:
        pending.append(idx)
        continue
    flush()
    if idx in regfuncs:
        ob, cb, body, final_stmt = regfuncs[idx]
        t = src[s:e]
        parts = [t[:ob + 1]]
        dropped_regs = []
        for (ss, ee, kk, kp) in final_stmt:
            st = body[ss:ee]
            if kp:
                if dropped_regs:
                    parts.append("\n    // CF-PORT-NEXT(MENUS): " + wrap(", ".join(dropped_regs), 100, "    ") + "\n")
                    dropped_regs = []
                parts.append(st)
            else:
                reg = REG_RE.findall(st)
                dropped_regs.extend(reg or sorted(chunk_names(strip_code(st))) or ['(statement)'])
        if dropped_regs:
            parts.append("\n    // CF-PORT-NEXT(MENUS): " + wrap(", ".join(dropped_regs), 100, "    ") + "\n")
        parts.append(t[cb:])
        out.append(''.join(parts))
        continue
    out.append(src[s:e])
flush()
write(SP + "/llviewermenu_selected.cpp", ''.join(out))
