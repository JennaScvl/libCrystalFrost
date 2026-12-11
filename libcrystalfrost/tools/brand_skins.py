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

# Firestorm's site and wiki -> Killer Frost's pages (most specific first). Wiki pages go through the help router,
# which serves our page for a Firestorm topic name and the general help otherwise.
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

# The Help menu's Firestorm items (menu_viewer.xml, by item name): Firestorm's social accounts, blog, classes and
# events are hidden; the Twitter item becomes the Discord invite.
MENU_HIDE = ("Firestorm Blog", "Firestorm Primfeed", "Firestorm Flickr", "Firestorm YouTube", "Firestorm Plurk",
             "Firestorm Classes Schedule", "Firestorm Events Calendar")
MENU_DISCORD = "Firestorm Twitter"

NEW_NAME_CAPS = "KILLER FROST"
NEW_ABBR = "KF"

# Attributes whose values are shown to people.
VISIBLE_ATTRS = ("label", "tool_tip", "text", "title", "ignoretext", "short_title", "label_selected",
                 "default_text", "label_text", "help_text", "notification_text")
ATTR_RE = re.compile(r'(\b(?:' + "|".join(VISIBLE_ATTRS) + r')\s*=\s*")([^"]*)(")')
# A tag, allowing '>' inside quoted attribute values.
TAG_RE = re.compile(r'<(?:[^"\'>]|"[^"]*"|\'[^\']*\')*>')
COMMENT_RE = re.compile(r'<!--.*?-->', re.S)
WORD_RE = re.compile(r'\bFirestorm\b')
CAPS_RE = re.compile(r'\bFIRESTORM\b')

# Shown text that must keep Firestorm's name: the display name of Firestorm's own "#Firestorm" inventory folder
# (an account may have one from Firestorm; Killer Frost's own folder is "#KillerFrost", llinventoryfunctions.h).
# About > Firestorm Credits (floater_about.xml's fs_credits_panel, tab label included): it credits Firestorm's team
# and must keep saying so. Branding it made it read as Killer Frost's team and organisation, which misstates the
# viewer's source (LL's Third-Party Viewer Policy 5.e.i).
KEEP = (
    re.compile(r'<string name="InvFolder #Firestorm">[^<]*</string>'),
    re.compile(r'<panel\s(?:[^>"]|"[^"]*")*name="fs_credits_panel"(?:[^>"]|"[^"]*")*>.*?</scroll_container>\s*</panel>',
               re.S),
)


# Linden Lab's Eye-in-Hand logo (the login panel's images). LL's Third-Party Viewer Policy 5.c: a viewer may not use
# it (only on LL's own splash screen, which Killer Frost doesn't show). The deployed copies lose the images, their
# textures.xml entries, and the login panel's icon that shows one.
LL_LOGO_TEXTURES = ("login_sl_logo", "login_sl_logo_horizontal", "login_sl_logo_small")
LL_LOGO_FILES = (os.path.join("textures", "windows", "login_sl_logo.png"),
                 os.path.join("textures", "windows", "login_sl_logo_horizontal.png"),
                 os.path.join("textures", "windows", "login_sl_logo_small.png"))
LL_LOGO_TEXTURE_RE = re.compile(r'[ \t]*<texture\s+name="(?:' + "|".join(LL_LOGO_TEXTURES) + r')"[^>]*/>[ \t]*\r?\n?')
LL_LOGO_IMAGE_RE = re.compile(r'image_name="(?:' + "|".join(LL_LOGO_TEXTURES) + r')"')


def strip_ll_logos(xml):
    return LL_LOGO_IMAGE_RE.sub('image_name=""', LL_LOGO_TEXTURE_RE.sub("", xml))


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
        # (idempotent: an item already hidden by an earlier run is left alone)
        xml = item(name).sub(lambda m: m.group(0) if m.group(0).startswith('<menu_item_call visible="false"')
                             else m.group(0).replace("<menu_item_call", '<menu_item_call visible="false"', 1), xml)
    def discord(m):
        block = m.group(0)
        block = re.sub(r'label="[^"]*"', 'label="%s Discord"' % NEW_NAME, block, count=1)
        block = re.sub(r'parameter="[^"]*"', 'parameter="WebLaunchExternalTarget,%s"' % DISCORD, block, count=1)
        return block
    return item(MENU_DISCORD).sub(discord, xml)


def transform(xml):
    # Protect comments and the kept spans by swapping them for placeholders.
    held = []

    def hold(m):
        held.append(m.group(0))
        return "\x00%d\x00" % (len(held) - 1)

    xml = COMMENT_RE.sub(hold, xml)
    for rx in KEEP:
        xml = rx.sub(hold, xml)
    # Walk tags (quoted attribute values may hold '>') and the text between them.
    out = []
    pos = 0
    for m in TAG_RE.finditer(xml):
        out.append(brand(xml[pos:m.start()]))
        out.append(ATTR_RE.sub(lambda a: a.group(1) + brand(a.group(2)) + a.group(3), m.group(0)))
        pos = m.end()
    out.append(brand(xml[pos:]))
    xml = "".join(out)
    xml = rewrite_urls(xml)
    xml = strip_ll_logos(xml)
    xml = xml.replace('<string name="APP_NAME_ABBR">FS</string>', '<string name="APP_NAME_ABBR">%s</string>' % NEW_ABBR)
    return re.sub("\x00(\\d+)\x00", lambda m: held[int(m.group(1))], xml)


# Killer Frost's script editor palette (colors.xml). Firestorm's defaults are dark colours meant for a white editor
# background (ScriptBackground); Killer Frost draws the editor on Frost Glass (a dark, translucent navy), so the
# defaults become light colours that read on it. The Script Colours preferences (LLFloaterScriptEdPrefs) still
# override them: they write the user's colours over the skin's.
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


# app_settings: the settings' descriptions (<key>Comment</key><string>...</string>) are shown in Debug Settings.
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
        # The selected skin's readable name must match skins.xml's (branded above): "Firestorm" -> "Killer Frost".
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
    removed = 0
    for root in dirs:
        for dirpath, dirnames, _ in os.walk(root):
            for rel in LL_LOGO_FILES:
                path = os.path.join(dirpath, rel)
                if os.path.isfile(path):
                    os.remove(path)
                    removed += 1
    print("brand_skins: %d files rebranded, %d Linden Lab logo images removed" % (changed, removed))


if __name__ == "__main__":
    main(sys.argv[1:])
