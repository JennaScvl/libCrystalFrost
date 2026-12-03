"""Brand the deployed skin copies: text people see says "Killer Frost" where Firestorm's says "Firestorm".

Firestorm's own skin files (indra/newview/skins) are never edited, so upstream merges stay clean. This runs on the
copies the post-build step makes beside the DLLs (and on the Unity StreamingAssets copy), rewriting only text that
is shown: the label/tool_tip/text/title/ignoretext/... attributes and the text of <string> elements and other
element bodies. Names, values, control names, file names and comments are left alone, so code that looks things
up by name keeps working.

Usage: python brand_skins.py <skins dir> [...]
       python brand_skins.py --settings <app_settings dir> [...]   (Debug Settings descriptions)
"""
import os
import re
import sys

NEW_NAME = "Killer Frost"
SITE = "https://moonbunny.foo/KillerFrost"
DISCORD = "https://discord.gg/6arHmnaCxR"

URLS = (
    (re.compile(r'https?://wiki\.firestormviewer\.org/(?:doku\.php\?id=start|start)(?:#[\w-]*)?'), SITE + "/help/"),
    (re.compile(r'https?://wiki\.firestormviewer\.org/([\w:.\-]+)(#[\w\-]*)?'),
     lambda m: SITE + "/help/?topic=" + m.group(1).rstrip(".") + (m.group(2) or "")),
    (re.compile(r'https?://wiki\.firestormviewer\.org/?'), SITE + "/help/"),
    (re.compile(r'https?://www\.firestormviewer\.org/support/?'), SITE + "/support/"),
    (re.compile(r'https?://www\.firestormviewer\.org/(?:choose-your-platform|downloads)/?'), SITE + "/downloads/"),
    (re.compile(r'https?://www\.firestormviewer\.org/join-secondlife/?'), SITE + "/join-secondlife/"),
    (re.compile(r'https?://www\.firestormviewer\.org/privacy-policy/?'), SITE + "/privacy/"),
    (re.compile(r'https?://www\.firestormviewer\.org/?'), SITE + "/"),
)

MENU_HIDE = ("Firestorm Blog", "Firestorm Primfeed", "Firestorm Flickr", "Firestorm YouTube", "Firestorm Plurk",
             "Firestorm Classes Schedule", "Firestorm Events Calendar")
MENU_DISCORD = "Firestorm Twitter"

NEW_NAME_CAPS = "KILLER FROST"
NEW_ABBR = "KF"

VISIBLE_ATTRS = ("label", "tool_tip", "text", "title", "ignoretext", "short_title", "label_selected",
                 "default_text", "label_text", "help_text", "notification_text")
ATTR_RE = re.compile(r'(\b(?:' + "|".join(VISIBLE_ATTRS) + r')\s*=\s*")([^"]*)(")')
TAG_RE = re.compile(r'<(?:[^"\'>]|"[^"]*"|\'[^\']*\')*>')
COMMENT_RE = re.compile(r'<!--.*?-->', re.S)
WORD_RE = re.compile(r'\bFirestorm\b')
CAPS_RE = re.compile(r'\bFIRESTORM\b')

KEEP = (
    re.compile(r'<string name="InvFolder #Firestorm">[^<]*</string>'),
)
CREDITS_RE = re.compile(r'label="Firestorm Credits"')


def brand(text):
    return CAPS_RE.sub(NEW_NAME_CAPS, WORD_RE.sub(NEW_NAME, text))


def rewrite_urls(text):
    for rx, rep in URLS:
        text = rx.sub(rep, text)
    return text


def edit_menus(xml):
    """menu_viewer.xml: hide MENU_HIDE, turn MENU_DISCORD into the Discord invite."""
    def item(name):
        return re.compile(r'<menu_item_call\b(?:[^>"]|"[^"]*")*\bname="' + re.escape(name) + r'"(?:[^>"]|"[^"]*")*>'
                          r'.*?</menu_item_call>', re.S)
    for name in MENU_HIDE:
        xml = item(name).sub(lambda m: m.group(0) if m.group(0).startswith('<menu_item_call visible="false"')
                             else m.group(0).replace("<menu_item_call", '<menu_item_call visible="false"', 1), xml)
    def discord(m):
        block = m.group(0)
        block = re.sub(r'label="[^"]*"', 'label="%s Discord"' % NEW_NAME, block, count=1)
        block = re.sub(r'parameter="[^"]*"', 'parameter="WebLaunchExternalTarget,%s"' % DISCORD, block, count=1)
        return block
    return item(MENU_DISCORD).sub(discord, xml)


def transform(xml):
    held = []

    def hold(m):
        held.append(m.group(0))
        return "\x00%d\x00" % (len(held) - 1)

    xml = COMMENT_RE.sub(hold, xml)
    xml = CREDITS_RE.sub('label="Credits"', xml)
    for rx in KEEP:
        xml = rx.sub(hold, xml)
    out = []
    pos = 0
    for m in TAG_RE.finditer(xml):
        out.append(brand(xml[pos:m.start()]))
        out.append(ATTR_RE.sub(lambda a: a.group(1) + brand(a.group(2)) + a.group(3), m.group(0)))
        pos = m.end()
    out.append(brand(xml[pos:]))
    xml = "".join(out)
    xml = rewrite_urls(xml)
    xml = xml.replace('<string name="APP_NAME_ABBR">FS</string>', '<string name="APP_NAME_ABBR">%s</string>' % NEW_ABBR)
    return re.sub("\x00(\\d+)\x00", lambda m: held[int(m.group(1))], xml)


FROST_GLASS_COLORS = {
    "ScriptText":                ".90 .93 .96 1",
    "ScriptCursorColor":         ".56 .82 .96 1",
    "ScriptSelectedColor":       ".44 .72 .90 .45",
    "SyntaxLslComment":          ".55 .75 .58 1",
    "SyntaxLslControlFlow":      ".78 .64 1 1",
    "SyntaxLslControlLabel":     ".78 .64 1 1",
    "SyntaxLslDataType":         ".45 .86 .86 1",
    "SyntaxLslEvent":            ".56 .82 1 1",
    "SyntaxLslFunction":         "1 .80 .46 1",
    "SyntaxLslDeprecated":       "1 .46 .72 1",
    "SyntaxLslGodMode":          "1 .56 .56 1",
    "SyntaxLslStringLiteral":    ".98 .73 .58 1",
    "SyntaxLslConstant":         ".60 .90 .76 1",
    "SyntaxLslIntegerConstant":  ".70 .80 1 1",
    "SyntaxLslFloatConstant":    ".82 .74 1 1",
    "SyntaxLslStringConstant":   ".62 .88 .96 1",
    "SyntaxLslCompoundConstant": ".88 .73 .96 1",
    "SyntaxLslSection":          "1 .66 .82 1",
    "SyntaxLslPreprocessor":     ".78 .64 1 1",
}


def frost_colors(xml):
    """colors.xml: the script editor's colours -> FROST_GLASS_COLORS (a reference becomes a value)."""
    for name, value in FROST_GLASS_COLORS.items():
        xml = re.sub(r'(<color\s+name="%s"\s+)(?:value|reference)="[^"]*"' % re.escape(name),
                     lambda m: m.group(1) + 'value="%s"' % value, xml)
    return xml


SETTING_COMMENT_RE = re.compile(r'(<key>Comment</key>\s*<string>)([^<]*)(</string>)')
SKIN_NAME_RE = re.compile(r'(<key>(?:FSSkinCurrentReadableName|FSInternalSkinCurrent)</key>\s*<map>(?:(?!</map>).)*?<key>Value</key>\s*<string>)(Firestorm)(</string>)', re.S)


def brand_settings(root):
    changed = 0
    for name in os.listdir(root):
        if not name.endswith(".xml"):
            continue
        path = os.path.join(root, name)
        with open(path, "rb") as f:
            text = f.read().decode("utf-8", errors="surrogateescape")
        new = SETTING_COMMENT_RE.sub(lambda m: m.group(1) + brand(m.group(2)) + m.group(3), text)
        new = SKIN_NAME_RE.sub(lambda m: m.group(1) + brand(m.group(2)) + m.group(3), new)
        if new != text:
            with open(path, "wb") as f:
                f.write(new.encode("utf-8", errors="surrogateescape"))
            changed += 1
    print("brand_skins: %d settings files rebranded" % changed)


def main(dirs):
    changed = 0
    if dirs and dirs[0] == "--settings":
        for root in dirs[1:]:
            brand_settings(root)
        return
    for root in dirs:
        for dirpath, _, filenames in os.walk(root):
            for name in filenames:
                if not name.endswith(".xml"):
                    continue
                path = os.path.join(dirpath, name)
                with open(path, "rb") as f:
                    raw = f.read()
                text = raw.decode("utf-8", errors="surrogateescape")
                new = transform(edit_menus(text) if name == "menu_viewer.xml" else text)
                if name == "colors.xml":
                    new = frost_colors(new)
                if new != text:
                    with open(path, "wb") as f:
                        f.write(new.encode("utf-8", errors="surrogateescape"))
                    changed += 1
    print("brand_skins: %d files rebranded" % changed)


if __name__ == "__main__":
    main(sys.argv[1:])
