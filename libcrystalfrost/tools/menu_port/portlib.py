"""Helpers for verbatim Firestorm ports into libcrystalfrost."""
FS = "M:/Projects/libCrystalFrost/indra/newview/"
LIB = "M:/Projects/libCrystalFrost/libcrystalfrost/"


def read(p):
    return open(p, encoding='utf-8').read()


def write(p, s):
    open(p, 'w', encoding='utf-8', newline='').write(s)


def func(src, signature, with_comment_above=False):
    """Return the verbatim text of a function from src text, starting at signature, through its closing brace."""
    i = src.index(signature)
    j = src.index('{', i + len(signature) - 1)
    depth = 0
    k = j
    in_str = None
    while True:
        ch = src[k]
        if in_str:
            if ch == '\\':
                k += 2
                continue
            if ch == in_str:
                in_str = None
        elif src.startswith('//', k):
            k = src.index('\n', k)
            continue
        elif src.startswith('/*', k):
            k = src.index('*/', k) + 2
            continue
        elif ch in '"\'':
            in_str = ch
        elif ch == '{':
            depth += 1
        elif ch == '}':
            depth -= 1
            if depth == 0:
                break
        k += 1
    return src[i:k + 1]


class Edit:
    def __init__(self, path):
        self.path = path
        self.s = read(path)

    def rep(self, a, b, n=1):
        c = self.s.count(a)
        assert c == n, (self.path, a[:100], c)
        self.s = self.s.replace(a, b)

    def has(self, a):
        return a in self.s

    def cut_body(self, signature, note):
        body = func(self.s, signature)
        j = body.index('{', len(signature) - 1)
        self.s = self.s.replace(body, body[:j] + "{\n    // " + note + "\n}", 1)

    def save(self):
        write(self.path, self.s)
