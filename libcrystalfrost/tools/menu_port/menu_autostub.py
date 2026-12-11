"""menu_autostub.py <errfile>: add every top-level llviewermenu.cpp chunk that has compile errors to menu_autostub.txt
(unless protected). menu_fix.py stubs the listed symbols. Prints protected chunks that still need hand fixes."""
import re, sys
SP = r"R:\Temp\claude\9dd8c3c3ee72e7d7\5f7212dc-4628-46fa-944e-efd8a7730271\scratchpad"
sys.path.insert(0, SP)
from cppchunks import *
from portlib import LIB, read

PROTECT = {"init_menus", "initialize_menus", "cleanup_menus", "register_agent_ui_callbacks", "initialize_edit_menu",
           "initialize_spellcheck_menu", "LLViewerMenuHolderGL"}
errfile = sys.argv[1]
rel = "port/llviewermenu.cpp"
src = read(LIB + rel)
chunks = split_chunks(src)
starts = [0]
for i, c in enumerate(src):
    if c == '\n':
        starts.append(i + 1)
key = rel.replace('/', '\\')
listed = set()
try:
    listed = set(l.strip() for l in open(SP + "/menu_autostub.txt") if l.strip())
except FileNotFoundError:
    pass
new, manual = [], {}
for line in open(errfile):
    line = line.strip()
    if not line.startswith(key + '('):
        continue
    m = re.match(r'.*?\((\d+),\d+\): error (C\d+): (.*)', line)
    off = starts[int(m.group(1)) - 1]
    for (s, e, k) in chunks:
        if s <= off < e:
            t = src[s:e]
            c = strip_code(t)
            b = c.find('{')
            names = chunk_names(c)
            if b < 0 or '(' not in c[:b] and not re.search(r'\bclass\b', c[:b]):
                manual.setdefault(','.join(sorted(names)) or '?', []).append(m.group(3)[:90])
                break
            # the symbol to stub: a class name, or a free function's name
            cls = re.search(r'\bclass\s+(\w+)', c[:b])
            if cls:
                sym = cls.group(1)
            else:
                q = [n for n in names if '::' in n]
                sym = q[0] if q else sorted(names)[0]
            if sym.split('::')[0] in PROTECT or sym in PROTECT:
                manual.setdefault(sym, []).append(f"{m.group(1)}: {m.group(3)[:90]}")
            elif sym not in listed and sym not in new:
                new.append(sym)
            break
with open(SP + "/menu_autostub.txt", "a") as f:
    for sym in new:
        f.write(sym + "\n")
print("added", len(new), new[:60])
for k, v in manual.items():
    print("MANUAL", k, v[:6])
