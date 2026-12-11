"""Merge Firestorm's lltoolpie.cpp with the old seam: per top-level chunk, use the seam's version when the seam
defines it (its cuts are tested), else Firestorm's. Prints what came from where."""
import sys, re
SP = r"R:\Temp\claude\9dd8c3c3ee72e7d7\5f7212dc-4628-46fa-944e-efd8a7730271\scratchpad"
sys.path.insert(0, SP)
from cppchunks import *
from portlib import FS, LIB, read, write

fs = read(FS + "lltoolpie.cpp")
seam = read("M:/Projects/libCrystalFrost_step5_removed/toolpie_seam/lltoolpie.cpp")
fsc = split_chunks(fs)
sc = split_chunks(seam)


def key(text):
    names = chunk_names(strip_code(text))
    q = [n for n in names if '::' in n]
    return q[0] if q else (sorted(names)[0] if names else None)


def is_func(text):
    c = strip_code(text)
    b = c.find('{')
    return b >= 0 and '(' in c[:b]


seam_funcs = {}
for s, e, k in sc:
    if k == 'code' and is_func(seam[s:e]):
        kk = key(seam[s:e])
        if kk:
            seam_funcs[kk] = seam[s:e]

out = []
from_seam, from_fs = [], []
for s, e, k in fsc:
    t = fs[s:e]
    if k == 'code' and is_func(t):
        kk = key(t)
        if kk in seam_funcs:
            st = seam_funcs[kk]
            # keep Firestorm's leading comment block, the seam's body
            out.append(st if st.strip() else t)
            from_seam.append(kk)
            continue
        from_fs.append(kk)
    out.append(t)
write(LIB + "port/lltoolpie.cpp", ''.join(out))
missing = sorted(set(seam_funcs) - set(from_seam))
print("from seam:", len(from_seam))
print("from Firestorm:", from_fs)
print("seam-only (not in Firestorm chunks):", missing)
