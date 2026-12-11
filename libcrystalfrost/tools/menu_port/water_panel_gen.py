# Crystal Frost's Water tab of Preferences > Graphics, from one table:
#   water_panel_gen.py <panel xml> <c++ settings .inc> <c# generated tables>
# - the XUI panel (indra/newview/skins/default/xui/en/panel_preferences_water.xml, hooked into
#   panel_preferences_graphics1.xml's tab container right before the Ray Tracing tab),
# - the settings' declarations (libcrystalfrost/port/cf_settings_water.inc, included by cf_settings.cpp),
# - the renderer's tables (Assets/CrystalFrost/Scripts/World/Water/WaterSettings.g.cs: names, what it claims, which
#   control enables which).
# Then re-run tools/xui_layout/xui_layout_gen.py (the Frost Glass preferences layout, FloaterPreferences.g.cs).
#
# The tab picks the water system (CFWaterSystem: Firestorm's water, HDRP's Water System or KWS) and holds quality and
# feature controls only: the water's look (colour, fog, waves) comes from the region's or parcel's EEP water.
# CFWater<System>Edit settings (not saved) are set by the renderer: 1 while that system is the selected one; they
# enable that system's sub-tab. A feature's sub-controls need CFWater<Feature>Edit (the system selected and the
# feature on), also set by the renderer.
import sys
from xml.sax.saxutils import escape, quoteattr

PREFIX = "CFWater"
TRANSPARENT_WATER = "RenderTransparentWater"    # Firestorm's (General tab's Transparent Water)
MIP_NORMAL = "RenderWaterMipNormal"             # Firestorm's (lldrawpoolwater.cpp; the library records it)

SYSTEMS = [("Firestorm", "Second Life Water", 0), ("Hdrp", "HDRP Water System", 1), ("Kws", "KWS", 2)]

settings = []      # (name, type, default, comment, persisted, claimed)
rows = {}          # tab key -> rows
tabs = []          # (label, key)
edits = []         # (edit setting, system index, feature setting or None)


def name(key):
    return PREFIX + key


def system_edit(system):
    return name(system + "Edit")


def tab(label, key):
    tabs.append((label, key))
    rows[key] = []
    return rows[key]


def text(t, n, body, height=28):
    t.append(("text", n, body, height))


def check(t, key, label, tip, default, enabled, indent=0, feature_of=None):
    """A check box bound to CFWater<key>. feature_of: the system whose feature it is (its Edit setting is declared)."""
    settings.append((name(key), "b", 1 if default else 0, label + ": " + tip, True, True))
    t.append(("check", name(key), label, tip, enabled, indent))
    if feature_of is not None:
        edits.append((name(key) + "Edit", feature_of, name(key)))
    return name(key) + "Edit"


def check_setting(t, setting, label, tip, enabled, indent=0, short=None):
    """A check box bound to an existing (Firestorm) setting."""
    t.append(("check", setting, label, tip, enabled, indent, short))


def pair(t, a, b, indent=0):
    """Two check boxes on one row: (key, label, tip, default, enabled, feature_of) each."""
    cells = []
    for key, label, tip, default, enabled, feature_of in (a, b):
        settings.append((name(key), "b", 1 if default else 0, label + ": " + tip, True, True))
        cells.append((name(key), label, tip, enabled))
        if feature_of is not None:
            edits.append((name(key) + "Edit", feature_of, name(key)))
    t.append(("pair", cells, indent))


def value(t, key, label, tip, lo, hi, inc, digits, default, enabled, integer=False, indent=0):
    settings.append((name(key), "i" if integer else "f", default, label.rstrip(":") + ": " + tip, True, True))
    t.append(("value", name(key), label, tip, lo, hi, inc, digits, enabled, indent))


def combo(t, key, label, tip, items, default, enabled):
    settings.append((name(key), "i", default, label.rstrip(":") + ": " + tip + " (" +
                     ", ".join("%d %s" % (v, l) for l, v in items) + ")", True, True))
    t.append(("combo", name(key), label, tip, items, enabled))


def combo_pair(t, a, b, enabled):
    """Two combos on one row: (key, label, tip, items, default) each."""
    cells = []
    for key, label, tip, items, default in (a, b):
        settings.append((name(key), "i", default, label.rstrip(":") + ": " + tip + " (" +
                         ", ".join("%d %s" % (v, l) for l, v in items) + ")", True, True))
        cells.append((name(key), label, tip, items))
    t.append(("combo_pair", cells, enabled))


def check_combo(t, key, label, tip, default, enabled, ckey, clabel, ctip, items, cdefault, feature_of):
    """A feature check box with its resolution combo on the same row (the combo needs the feature on)."""
    settings.append((name(key), "b", 1 if default else 0, label + ": " + tip, True, True))
    edits.append((name(key) + "Edit", feature_of, name(key)))
    settings.append((name(ckey), "i", cdefault, clabel.rstrip(":") + ": " + ctip + " (" +
                     ", ".join("%d %s" % (v, l) for l, v in items) + ")", True, True))
    t.append(("check_combo", name(key), label, tip, enabled, name(ckey), clabel, ctip, items, name(key) + "Edit"))


# ---- General ---------------------------------------------------------------------------------------------------------
t = tab("General", "water_general")
text(t, "Water_Intro",
     "The water system draws the region's water, the neighbouring regions' water at their own heights and the open "
     "sea to the horizon. Its colour, fog and waves always come from the region's or parcel's environment (EEP), "
     "and HDRP and KWS imitate Second Life's calm water; these settings choose quality and features only.", height=56)
combo(t, "System", "Water system:",
      "Which renderer draws the water: Second Life Water (the viewer's own port of Second Life's water), Unity "
      "HDRP's Water System, or KWS water. HDRP and KWS are set up to look as close to Second Life's water as "
      "their settings allow.",
      [(label, index) for _, label, index in SYSTEMS], 0, None)
check_setting(t, TRANSPARENT_WATER, "Transparent water",
              "See through the water's surface (refraction). Unchecked, the water is opaque. The same setting as "
              "General > Transparent Water; it applies to every water system.", None, short="Water_TransparentWater")
text(t, "Water_RayTracingNote",
     "Ray traced water (reflections and shadows of the water in ray traced effects) is on the Ray Tracing tab: "
     "Visibility > Water.", height=28)
# Crystal Frost water prims (the renderer reads these: Unity Water/WaterPrims.cs)
check(t, "Prims", "Water prims",
      "Draw prims their creators marked as water (invisible #CFW1 hover text) as water, and let water displacer "
      "prims cut the water away. Unchecked, those prims look as they do in other viewers.", True, None)
value(t, "PrimsMax", "Most water prims:",
      "How many water prims and displacers are active at once, nearest the camera first.", 1, 64, 1, 0, 16, None,
      integer=True)
value(t, "PrimsDistance", "Water prim distance (m):",
      "Water prims and displacers farther from the camera than this are not drawn.", 16, 512, 8, 0, 128.0, None)

# ---- Firestorm water ---------------------------------------------------------------------------------------------------
FS = system_edit("Firestorm")
t = tab("Second Life Water", "water_firestorm")
text(t, "Water_FirestormUsed", "Used when the water system is Second Life Water.", height=16)
check(t, "FirestormShadows", "Sun and moon shadows on water",
      "The water receives the sun's and moon's shadows (Firestorm's HAS_SUN_SHADOW; needs shadows on in Rendering).",
      True, FS)
reflections_edit = check(t, "FirestormReflections", "Reflect the sky and reflection probes",
                         "The water reflects the sky and the reflection probes (Firestorm's probe radiance). Unchecked, "
                         "only the sun's highlight and the refraction show.", True, FS, feature_of=0)
check(t, "FirestormSSR", "Screen space reflections on water",
      "Reflections of what is on screen are traced on the water (Firestorm's SSR in the probe sampling).", True,
      reflections_edit, indent=18)
check_setting(t, MIP_NORMAL, "Mipmapped water normal maps",
              "Filter the water's normal maps with mipmaps (anisotropic); unchecked, point sampled. Firestorm's "
              "RenderWaterMipNormal.", FS, short="Water_FirestormMipNormal")

# ---- HDRP Water System -------------------------------------------------------------------------------------------------
HD = system_edit("Hdrp")
t = tab("HDRP", "water_hdrp")
text(t, "Water_HdrpUsed", "Used when the water system is HDRP Water System.", height=16)
value(t, "HdrpTriangleSize", "Triangle size (pixels):",
      "The size of the water grid's triangle edges on screen (Water Rendering). Smaller is finer and slower.",
      15, 100, 1, 0, 30, HD)
combo(t, "HdrpBands", "Simulation bands:",
      "How many wave bands are simulated: 3 adds the ripples band (the EEP's second wave layer).",
      [("2 (no ripples)", 2), ("3 (with ripples)", 3)], 3, HD)
tess_edit = check(t, "HdrpTessellation", "Tessellation",
                  "Hardware tessellation of the water surface near the camera: smoother waves, costs GPU time.", True,
                  HD, feature_of=1)
value(t, "HdrpTessellationFactor", "Maximum factor:", "The highest tessellation factor.", 0, 10, 0.1, 1, 3, tess_edit,
      indent=18)
value(t, "HdrpTessellationFadeStart", "Fade start (m):", "The distance where tessellation starts to lower.",
      0, 1000, 10, 0, 150, tess_edit, indent=18)
value(t, "HdrpTessellationFadeRange", "Fade range (m):", "The range over which tessellation fades to none.",
      0, 4000, 10, 0, 1850, tess_edit, indent=18)
caustics_edit = check(t, "HdrpCaustics", "Caustics", "Simulated caustics under the water.", True, HD, feature_of=1)
combo(t, "HdrpCausticsResolution", "Caustics resolution:", "The caustics texture's size.",
      [("Low (256)", 0), ("Medium (512)", 1), ("High (1024)", 2)], 1, caustics_edit)
value(t, "HdrpCausticsBand", "Caustics band:", "Which simulation band the caustics follow (0 = the largest waves).",
      0, 2, 1, 0, 1, caustics_edit, integer=True, indent=18)
check(t, "HdrpFoam", "Foam", "Simulated foam on the wave crests.", True, HD)
under_edit = check(t, "HdrpUnderwater", "Underwater effect",
                   "The underwater view (fog and colour) when the camera is below the surface.", True, HD,
                   feature_of=1)
value(t, "HdrpUnderwaterDepth", "Underwater depth (m):",
      "How deep below the surface the underwater effect is evaluated.", 1, 500, 1, 0, 50, under_edit, indent=18)

# ---- KWS ---------------------------------------------------------------------------------------------------------------
# Combo values are KWS's enum values (WaterSystemScriptableData.cs); defaults are KWS's own defaults.
KW = system_edit("Kws")
t = tab("KWS", "water_kws")
text(t, "Water_KwsUsed", "Used when the water system is KWS.", height=16)
combo_pair(t, ("KwsWavesQuality", "Waves:", "The FFT wave simulation's size (FftWavesQualityEnum).",
               [("Ultra (256)", 256), ("High (128)", 128), ("Medium (64)", 64), ("Low (32)", 32)], 256),
           ("KwsMeshQuality", "Mesh:", "The ocean mesh's density (WaterMeshQualityEnum).",
            [("Ultra", 0), ("High", 1), ("Medium", 2), ("Low", 3), ("Very low", 4)], 1), KW)
value(t, "KwsCascades", "Wave cascades:", "How many wave simulation cascades (more: detail at more distances).",
      1, 4, 1, 0, 4, KW, integer=True)
value(t, "KwsDetailDistance", "Detail distance (m):", "How far the ocean mesh keeps its full detail.",
      500, 5000, 50, 0, 1000, KW, integer=True)
ktess_edit = check(t, "KwsTessellation", "Tessellation", "Hardware tessellation of the water near the camera.", False,
                   KW, feature_of=2)
value(t, "KwsTessellationFactor", "Factor:", "The tessellation factor.", 0.15, 1, 0.05, 2, 0.5, ktess_edit, indent=18)
value(t, "KwsTessellationDistance", "Max distance (m):", "How far tessellation reaches.", 10, 5000, 10, 0, 500,
      ktess_edit, indent=18)
check_combo(t, "KwsSSR", "Screen space reflections", "Reflections of what is on screen.", True, KW,
            "KwsSSRResolution", "Resolution:", "The screen space reflections' resolution (percent of the screen).",
            [("Ultra (75%)", 75), ("High (50%)", 50), ("Medium (35%)", 35), ("Low (25%)", 25), ("Very low (20%)", 20)],
            50, 2)
check_combo(t, "KwsPlanar", "Planar reflections", "A mirror render of the scene for exact reflections (expensive).",
            False, KW, "KwsPlanarResolution", "Resolution:", "The planar reflection's resolution.",
            [("Ultra (768)", 768), ("High (512)", 512), ("Medium (368)", 368), ("Low (256)", 256),
             ("Very low (128)", 128)], 368, 2)
pair(t, ("KwsReflectSun", "Reflect the sun", "The sun's highlight on the water.", True, KW, None),
     ("KwsRefractionDispersion", "Refraction dispersion", "Colour fringes in the refraction.", True, KW, None))
combo(t, "KwsRefractionResolution", "Refraction resolution:", "The refraction's resolution (percent of the screen).",
      [("Full", 100), ("Half", 50), ("Quarter", 25)], 50, KW)
check_combo(t, "KwsVolumetric", "Volumetric light", "Light shafts in and under the water.", True, KW,
            "KwsVolumetricResolution", "Resolution:", "The volumetric light's resolution (percent of the screen).",
            [("Ultra (75%)", 75), ("High (50%)", 50), ("Medium (35%)", 35), ("Low (25%)", 25), ("Very low (15%)", 15)],
            50, 2)
value(t, "KwsVolumetricIterations", "Iterations:", "Volumetric light samples per pixel.", 2, 8, 1, 0, 8,
      name("KwsVolumetricEdit"), integer=True, indent=18)
# Killer Frost (Unity: World/Water/KwsUnderwaterPass.cs): which volumetric light colours the underwater view and water
# prims' sides: legacy Crystal Frost's KWS 1.3 raymarch (ported onto HDRP's lights) or this KWS's own
combo(t, "KwsUnderwaterLight", "Underwater light:", "The volumetric light the underwater view and water prims' sides "
      "use: Legacy (legacy Crystal Frost's light shafts: the sun with its shadows, point and spot lights, caustics) or "
      "KWS (this KWS's own volumetric light).", [("Legacy", 0), ("KWS", 1)], 0, name("KwsVolumetricEdit"))
check_combo(t, "KwsCaustics", "Caustics", "Caustics on surfaces under the water.", True, KW,
            "KwsCausticsResolution", "Resolution:", "The caustics texture's size.",
            [("Ultra (1536)", 1536), ("High (1024)", 1024), ("Medium (768)", 768), ("Low (384)", 384)], 1024, 2)
check(t, "KwsCausticsDispersion", "Caustics dispersion", "Colour fringes in the caustics.", True,
      name("KwsCausticsEdit"), indent=18)
pair(t, ("KwsUnderwater", "Underwater effect", "The underwater view when the camera is below the surface.", True, KW, 2),
     ("KwsUnderwaterHalfLine", "Waterline effect", "The surface tension line when the camera is half under "
      "(needs the underwater effect).", True, name("KwsUnderwaterEdit"), None))
pair(t, ("KwsOceanFoam", "Ocean foam", "Foam on the wave crests.", False, KW, None),
     ("KwsIntersectionFoam", "Intersection foam", "Foam where the water meets objects and the shore.", False, KW, None))
# Killer Frost's avatar wakes (Unity: World/Water/AvatarWakes.cs): avatars' collision volumes (the pre-Bento skeleton's
# always; any later one only with a worn rigged mesh bound to it or its bone) push KWS's dynamic waves as they move
kav_edit = check(t, "KwsAvatarWakes", "Avatar wakes", "Avatars moving through water push it aside: each collision volume "
                 "of the avatar skeleton pushes KWS's dynamic waves.", True, KW,
                 feature_of=2)
value(t, "KwsAvatarWakesMax", "Most avatars:", "How many avatars make wakes at once, nearest the camera first.", 1, 32,
      1, 0, 8, kav_edit, integer=True, indent=18)
value(t, "KwsAvatarWakesDistance", "Distance (m):", "Avatars farther from the camera than this make no wake.", 4, 128,
      4, 0, 32, kav_edit, indent=18)
value(t, "KwsAvatarWakeStrength", "Strength:", "How hard the collision volumes push the water.", 0, 1, 0.05, 2, 0.5,
      kav_edit, indent=18)

# the renderer's own (not saved)
for key, _, _ in SYSTEMS:
    settings.append((system_edit(key), "b", 0, "Set by the renderer: the water system is " + key +
                     " (enables its tab's controls)", False, False))
for edit, _, feature in edits:
    settings.append((edit, "b", 0, "Set by the renderer: the controls under " + feature + " are enabled", False, False))


# ---- XUI ---------------------------------------------------------------------------------------------------------------
out = []


def w(s, ind):
    out.append("  " * ind + s)


def attrs(d):
    return "\n".join(f' {k}={quoteattr(str(v))}' for k, v in d.items() if v is not None)


def short(n):
    return "Water_" + n[len(PREFIX):] if n.startswith(PREFIX) else "Water_" + n


def emit_tab(label, key, ind):
    w("<panel", ind)
    w(attrs({"top_pad": 5, "bottom": -1, "left": 1, "right": -1, "follows": "all", "label": label, "name": key}) + ">", ind)
    first = [True]
    y = [8]

    def top(pad, h):
        if first[0]:
            first[0] = False
            y[0] = 8 + h
            return {"top": 8}
        y[0] += pad + h
        return {"top_pad": pad}

    for r in rows[key]:
        kind = r[0]
        if kind == "text":
            _, n, body, height = r
            d = {"type": "string", "length": 1, "follows": "left|top", "height": height, "layout": "topleft",
                 "left": 10, "name": n, "width": 500, "wrap": "true"}
            d.update(top(6, height))
            w("<text" + attrs(d) + ">", ind + 1)
            w(escape(body), ind + 2)
            w("</text>", ind + 1)
        elif kind == "check":
            n, label, tip, enabled, indent = r[1:6]
            sname = r[6] if len(r) > 6 and r[6] else short(n)
            d = {"control_name": n, "enabled_control": enabled, "follows": "left|top", "height": 16, "label": label,
                 "layout": "topleft", "left": 14 + indent, "name": sname, "tool_tip": tip, "width": 480 - indent}
            d.update(top(6, 16))
            w("<check_box" + attrs(d) + "/>", ind + 1)
        elif kind == "pair":
            _, cells, indent = r
            for i, (n, label, tip, enabled) in enumerate(cells):
                d = {"control_name": n, "enabled_control": enabled, "follows": "left|top", "height": 16, "label": label,
                     "layout": "topleft", "left": 14 + indent + i * 240, "name": short(n), "tool_tip": tip,
                     "width": 230 - (indent if i == 0 else 0)}
                d.update(top(4, 16) if i == 0 else {"top_delta": 0})
                w("<check_box" + attrs(d) + "/>", ind + 1)
        elif kind == "value":
            _, n, label, tip, lo, hi, inc, digits, enabled, indent = r
            s = {"control_name": n, "enabled_control": enabled, "decimal_digits": digits, "follows": "left|top",
                 "height": 16, "increment": inc, "label": label, "label_width": 180 - indent, "layout": "topleft",
                 "left": 14 + indent, "max_val": hi, "min_val": lo, "name": short(n), "tool_tip": tip,
                 "width": 480 - indent}
            s.update(top(4, 16))
            w("<slider" + attrs(s) + "/>", ind + 1)
        elif kind == "combo":
            _, n, label, tip, items, enabled = r
            d = {"type": "string", "length": 1, "follows": "left|top", "height": 16, "layout": "topleft", "left": 14,
                 "name": short(n) + "Text", "text_readonly_color": "LabelDisabledColor", "width": 180}
            d.update(top(8, 16))
            w("<text" + attrs(d) + ">", ind + 1)
            w(escape(label), ind + 2)
            w("</text>", ind + 1)
            # the combo_box template follows right|top: pinned left like its label
            c = {"control_name": n, "enabled_control": enabled, "follows": "left|top", "height": 23,
                 "layout": "topleft", "left": 200, "top_delta": -4, "name": short(n), "tool_tip": tip, "width": 160}
            w("<combo_box" + attrs(c) + ">", ind + 1)
            for lab, val in items:
                w("<combo_box.item" + attrs({"label": lab, "name": str(val), "value": str(val)}) + "/>", ind + 2)
            w("</combo_box>", ind + 1)
        elif kind == "combo_pair":
            _, cells, enabled = r
            for i, (n, label, tip, items) in enumerate(cells):
                d = {"type": "string", "length": 1, "follows": "left|top", "height": 16, "layout": "topleft",
                     "left": 14 + i * 245, "name": short(n) + "Text", "text_readonly_color": "LabelDisabledColor",
                     "width": 70}
                d.update(top(8, 16) if i == 0 else {"top_delta": 4})
                w("<text" + attrs(d) + ">", ind + 1)
                w(escape(label), ind + 2)
                w("</text>", ind + 1)
                c = {"control_name": n, "enabled_control": enabled, "follows": "left|top", "height": 23,
                     "layout": "topleft", "left": 84 + i * 245, "top_delta": -4, "name": short(n), "tool_tip": tip,
                     "width": 150}
                w("<combo_box" + attrs(c) + ">", ind + 1)
                for lab, val in items:
                    w("<combo_box.item" + attrs({"label": lab, "name": str(val), "value": str(val)}) + "/>", ind + 2)
                w("</combo_box>", ind + 1)
        elif kind == "check_combo":
            _, n, label, tip, enabled, cn, clabel, ctip, items, cenabled = r
            d = {"control_name": n, "enabled_control": enabled, "follows": "left|top", "height": 16, "label": label,
                 "layout": "topleft", "left": 14, "name": short(n), "tool_tip": tip, "width": 220}
            d.update(top(8, 16))
            w("<check_box" + attrs(d) + "/>", ind + 1)
            d = {"type": "string", "length": 1, "follows": "left|top", "height": 16, "layout": "topleft", "left": 250,
                 "name": short(cn) + "Text", "text_readonly_color": "LabelDisabledColor", "top_delta": 0,
                 "width": 90}
            w("<text" + attrs(d) + ">", ind + 1)
            w(escape(clabel), ind + 2)
            w("</text>", ind + 1)
            c = {"control_name": cn, "enabled_control": cenabled, "follows": "left|top", "height": 23,
                 "layout": "topleft", "left": 340, "top_delta": -4, "name": short(cn), "tool_tip": ctip, "width": 150}
            w("<combo_box" + attrs(c) + ">", ind + 1)
            for lab, val in items:
                w("<combo_box.item" + attrs({"label": lab, "name": str(val), "value": str(val)}) + "/>", ind + 2)
            w("</combo_box>", ind + 1)
    w("</panel>", ind)
    return y[0]


w('<?xml version="1.0" encoding="utf-8" standalone="yes"?>', 0)
w("<!-- Crystal Frost: the Water tab of Preferences > Graphics (not Firestorm's). Generated by", 0)
w("     libcrystalfrost/tools/menu_port/water_panel_gen.py; do not edit by hand. -->", 0)
w("<panel", 0)
# The root's own size, as panel_preferences_graphics1.xml's (and the Ray Tracing tab's): children lay out against it
# before the tab container reshapes the panel to its tab area.
w(attrs({"border": "true", "follows": "all", "height": 440, "layout": "topleft", "left": 1, "top": 1, "width": 530,
         "label": "Water", "name": "Water panel"}) + ">", 0)
w("<tab_container", 1)
w(attrs({"label": "Water", "layout": "topleft", "follows": "all", "top": 5, "bottom": -1, "left": 1,
         "right": -1, "name": "water_tabs", "tab_min_width": 40, "tab_position": "top"}) + ">", 1)
bottoms = {}
for label, key in tabs:
    bottoms[label] = emit_tab(label, key, 2)
w("</tab_container>", 1)
w("</panel>", 0)
open(sys.argv[1], "w", encoding="utf-8", newline="\n").write("\n".join(out) + "\n")

# ---- C++ declarations --------------------------------------------------------------------------------------------------
cpp = ["// Generated by libcrystalfrost/tools/menu_port/water_panel_gen.py; do not edit by hand.",
       "// Crystal Frost's water settings (Preferences > Graphics > Water): { name, type, default, comment, saved }"]
for n, typ, default, comment, persisted, _ in settings:
    cpp.append('{ "%s", \'%s\', %sf, "%s", %s },' % (n, typ, repr(float(default)), comment.replace('"', "'"),
                                                      "true" if persisted else "false"))
open(sys.argv[2], "w", encoding="utf-8", newline="\n").write("\n".join(cpp) + "\n")

# ---- C# tables -----------------------------------------------------------------------------------------------------------
cs = ["// Generated by libcrystalfrost/tools/menu_port/water_panel_gen.py; do not edit by hand.",
      "namespace CrystalFrost.World", "{",
      "    /// <summary>The water settings' names (CFWater*), what the renderer claims, and which control enables",
      "    /// which (the *Edit settings it sets).</summary>",
      "    public static partial class WaterNames", "    {",
      f'        /// <summary>Firestorm\'s Transparent Water (General tab and the Water tab): unchecked, the water is opaque.</summary>',
      f'        public const string TransparentWater = "{TRANSPARENT_WATER}";',
      f'        /// <summary>Firestorm\'s RenderWaterMipNormal: the library records it on the water draw (cf_water_normal_mips).</summary>',
      f'        public const string MipNormal = "{MIP_NORMAL}";']
for n, _, _, _, _, _ in settings:
    # CFWaterSystem -> WaterSystem (a member named System would hide the System namespace in the class)
    cs.append(f'        public const string {"WaterSystem" if n == name("System") else n[len(PREFIX):]} = "{n}";')
cs.append("")
cs.append("        /// <summary>CFWaterSystem's values.</summary>")
for key, label, index in SYSTEMS:
    cs.append(f"        public const int System{key} = {index};   // {label}")
cs.append("")
cs.append("        /// <summary>The persisted settings the renderer honours (claimed: never drawn red).</summary>")
cs.append("        public static readonly string[] Claimed =")
cs.append("        {")
for n, _, _, _, persisted, claimed in settings:
    if persisted and claimed:
        cs.append(f'            "{n}",')
cs.append("        };")
cs.append("")
cs.append("        /// <summary>Each system's Edit setting (1 while CFWaterSystem is that system): (setting, system).</summary>")
cs.append("        public static readonly (string Edit, int System)[] SystemEdits =")
cs.append("        {")
for key, _, index in SYSTEMS:
    cs.append(f'            ("{system_edit(key)}", {index}),')
cs.append("        };")
cs.append("")
cs.append("        /// <summary>Feature Edit settings: (setting, system, feature). 1 while the system is selected and the")
cs.append("        /// feature's check box is on.</summary>")
cs.append("        public static readonly (string Edit, int System, string Feature)[] FeatureEdits =")
cs.append("        {")
for edit, system, feature in edits:
    cs.append(f'            ("{edit}", {system}, "{feature}"),')
cs.append("        };")
cs.append("")
cs.append("        /// <summary>Every setting's default (bools as 0/1), as the library declares them.</summary>")
cs.append("        public static readonly (string Name, float Default)[] Defaults =")
cs.append("        {")
for n, _, default, _, _, _ in settings:
    cs.append(f'            ("{n}", {float(default)!r}f),')
cs.append("        };")
cs.append("    }")
cs.append("}")
open(sys.argv[3], "w", encoding="utf-8", newline="\r\n").write("\n".join(cs) + "\n")

print("settings:", len(settings), "edits:", len(edits), "tab bottoms:", bottoms)
