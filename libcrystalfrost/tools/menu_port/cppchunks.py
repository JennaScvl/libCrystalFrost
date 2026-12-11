"""Split C++ source into top-level chunks (with leading comments), name them, and compute references."""
import re

IDENT = re.compile(r'[A-Za-z_][A-Za-z0-9_]*')


def strip_code(text):
    """Remove comments and string/char literals (replaced by spaces) for identifier scanning."""
    out = []
    i, n = 0, len(text)
    while i < n:
        c = text[i]
        if text.startswith('//', i):
            j = text.find('\n', i)
            j = n if j < 0 else j
            out.append(' ' * (j - i)); i = j
        elif text.startswith('/*', i):
            j = text.find('*/', i + 2)
            j = n if j < 0 else j + 2
            out.append(re.sub(r'[^\n]', ' ', text[i:j])); i = j
        elif c == '"' or c == "'":
            # raw strings R"(...)"
            if c == '"' and i > 0 and text[i - 1] == 'R' and text[i + 1:i + 2] == '(':
                j = text.find(')"', i)
                j = n if j < 0 else j + 2
            else:
                j = i + 1
                while j < n and text[j] != c:
                    if text[j] == '\\':
                        j += 1
                    j += 1
                j += 1
            out.append(c + ' ' * max(0, j - i - 2) + c if j - i >= 2 else c); i = j
        else:
            out.append(c); i += 1
    return ''.join(out)


def split_chunks(src):
    """Return list of (start, end, kind) over src; kind in {'pp', 'code', 'blank'}.
    Code chunks end at a top-level ';' or a top-level '}' (plus trailing ';')."""
    clean = strip_code(src)
    assert len(clean) == len(src)
    chunks = []
    i, n = 0, len(src)
    depth = 0
    start = 0
    paren = 0
    while i < n:
        # preprocessor line at depth 0 and at line start
        if depth == 0 and paren == 0 and (i == 0 or src[i - 1] == '\n'):
            # skip leading whitespace
            k = i
            while k < n and src[k] in ' \t':
                k += 1
            if k < n and src[k] == '#' and clean[k] == '#':
                # chunk so far (comments/blank) stays attached to next code chunk; but flush pp line alone
                if src[start:i].strip() and not _only_comments(clean[start:i]):
                    pass
                j = k
                while True:
                    e = src.find('\n', j)
                    if e < 0:
                        e = n; break
                    if src[e - 1] == '\\' or (e > 0 and src[e - 1] == '\r' and src[e - 2] == '\\'):
                        j = e + 1; continue
                    break
                if start < i:
                    chunks.append((start, i, 'pending'))
                chunks.append((i, min(e + 1, n), 'pp'))
                i = min(e + 1, n); start = i
                continue
        c = clean[i]
        if c == '{':
            depth += 1
        elif c == '}':
            depth -= 1
            if depth == 0 and paren == 0:
                j = i + 1
                # include trailing ';' if follows (class/struct/initializer)
                m = re.match(r'[ \t]*;', src[j:])
                head = clean[start:i]
                if m:
                    j += m.end()
                elif re.search(r'(=\s*$)|(\b(class|struct|enum|union)\b[^{;()]*$)', clean[start:clean.find('{', start) if clean.find('{', start) >= 0 else i]):
                    pass
                # include rest of line
                e = src.find('\n', j)
                e = n if e < 0 else e + 1
                if src[j:e].strip() == '' or src[j:e].strip().startswith('//'):
                    j = e
                chunks.append((start, j, 'code'))
                start = j; i = j
                continue
        elif c == '(':
            paren += 1
        elif c == ')':
            paren -= 1
        elif c == ';' and depth == 0 and paren == 0:
            j = i + 1
            e = src.find('\n', j)
            e = n if e < 0 else e + 1
            if src[j:e].strip() == '' or src[j:e].strip().startswith('//'):
                j = e
            chunks.append((start, j, 'code'))
            start = j; i = j
            continue
        i += 1
    if start < n:
        chunks.append((start, n, 'pending'))
    # merge 'pending' (comments/blank) into following code chunk
    merged = []
    carry = None
    for s, e, k in chunks:
        if k == 'pending':
            if _only_comments(strip_code(src[s:e])):
                carry = s if carry is None else carry
                continue
            k = 'code'
        if carry is not None:
            if k == 'code':
                s = carry
            else:
                merged.append((carry, s, 'blank'))
            carry = None
        merged.append((s, e, k))
    if carry is not None:
        merged.append((carry, n, 'blank'))
    return merged


def _only_comments(clean_text):
    return clean_text.strip() == ''


KEYWORDS = set('''alignas alignof and asm auto bool break case catch char class const constexpr const_cast continue
decltype default delete do double dynamic_cast else enum explicit export extern false float for friend goto if inline
int long mutable namespace new noexcept not nullptr operator or private protected public register reinterpret_cast
return short signed sizeof static static_assert static_cast struct switch template this thread_local throw true try
typedef typeid typename union unsigned using virtual void volatile wchar_t while override final'''.split())


def chunk_names(clean):
    """Names a code chunk defines."""
    body_start = clean.find('{')
    head = clean if body_start < 0 else clean[:body_start]
    names = set()
    m = re.search(r'\b(class|struct|enum|union)\s+(?:LL_\w+\s+)?([A-Za-z_]\w*)\s*(?::[^{]*)?$', head.strip(), re.S)
    if m and '(' not in head.split(m.group(0))[0][-1:]:
        names.add(m.group(2))
        return names
    # function definition / declaration: identifier (possibly qualified) before first '('
    p = head.find('(')
    if p >= 0:
        before = head[:p].rstrip()
        m = re.search(r'([A-Za-z_~][\w:]*)\s*$', before)
        if m:
            q = m.group(1)
            names.add(q.split('::')[-1] if '::' not in q else q)
            if '::' in q:
                names.add(q.split('::')[0])  # member of class
        # variables initialised with a call, e.g. static LLRegister<...> r("x"); -> treat as unnamed registration
        return names
    # variable declarations: last identifier before '=' or ';' or '['
    m = re.search(r'([A-Za-z_]\w*)\s*(\[[^\]]*\])?\s*(=|;|$)', head.strip())
    if m:
        names.add(m.group(1))
    return names


def refs(clean):
    return set(t for t in IDENT.findall(clean) if t not in KEYWORDS)
