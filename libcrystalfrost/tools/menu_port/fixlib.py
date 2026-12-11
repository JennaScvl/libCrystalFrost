"""Marked cuts and stubs for ported Firestorm files (libcrystalfrost conventions)."""
import re, sys
SP = r"R:\Temp\claude\9dd8c3c3ee72e7d7\5f7212dc-4628-46fa-944e-efd8a7730271\scratchpad"
sys.path.insert(0, SP)
from cppchunks import strip_code, split_chunks, chunk_names
from portlib import read, write


class FixFile:
    def __init__(self, path):
        self.path = path
        self.s = read(path)

    def save(self):
        write(self.path, self.s)

    # -- text
    def rep(self, a, b, n=1):
        c = self.s.count(a)
        assert c == n, (self.path, a[:100], c)
        self.s = self.s.replace(a, b)

    def _find_live(self, text, start=0):
        a = start
        while True:
            a = self.s.index(text, a)
            ls = self.s.rfind('\n', 0, a) + 1
            if not self.s[ls:a].lstrip().startswith('//'):
                return a, ls
            a += 1

    def cut_line(self, text, area, n=1):
        """Comment out every live line containing text (asserting there are n), marked CF-PORT-NEXT(area)."""
        lines = self.s.split('\n')
        live = [l for l in lines if text in l and not l.lstrip().startswith('//')]
        assert len(live) == n, (self.path, text, len(live))
        out = []
        for line in lines:
            if text in line and not line.lstrip().startswith('//'):
                ind = line[:len(line) - len(line.lstrip())]
                out.append(f"{ind}// CF-PORT-NEXT({area}): {line.strip()}")
            else:
                out.append(line)
        self.s = '\n'.join(out)

    def comment_out(self, start_text, end_text, area, note=""):
        """Comment out the whole lines from the live line holding start_text through the line where end_text ends."""
        a, ls = self._find_live(start_text)
        b = self.s.index(end_text, a)
        b = self.s.find('\n', b + len(end_text) - 1)
        b = len(self.s) if b < 0 else b
        block = self.s[ls:b]
        ind = block[:len(block) - len(block.lstrip(' '))]
        commented = '\n'.join('// ' + l if l.strip() else l for l in block.split('\n'))
        head = f"{ind}// CF-PORT-NEXT({area}): {note}\n" if note else f"{ind}// CF-PORT-NEXT({area}):\n"
        self.s = self.s[:ls] + head + commented + self.s[b:]

    def _body_span(self, pos):
        """(open brace index, close brace index) of the block whose '{' is the first at or after pos."""
        clean = strip_code(self.s)
        j = clean.index('{', pos)
        depth, k = 0, j
        while True:
            c = clean[k]
            if c == '{':
                depth += 1
            elif c == '}':
                depth -= 1
                if depth == 0:
                    return j, k
            k += 1

    def stub(self, signature, area, ret=None, log=None, note="Firestorm's body is not ported (its target is not)."):
        """Replace the body of the function whose definition starts with signature."""
        a, _ = self._find_live(signature)
        j, k = self._body_span(a + len(signature) - 1)
        body = ["{", f"    // CF-PORT-NEXT({area}): {note}"]
        if log:
            body.append(f'    cf::menu::notPorted("{log}");')
        if ret is not None:
            body.append(f"    return {ret};")
        body.append("}")
        self.s = self.s[:j] + "\n".join(body) + self.s[k + 1:]

    def cut_includes(self, have, area):
        out = []
        for line in self.s.split('\n'):
            m = re.match(r'^#include\s+"([^"]+)"(.*)$', line)
            if m and m.group(1).split('/')[-1] not in have:
                out.append(f'// CF-PORT-NEXT({area}): ' + line)
            else:
                out.append(line)
        self.s = '\n'.join(out)
