# Crystal Frost's Ray Tracing tab of Preferences > Graphics, from one table:
#   rt_panel_gen.py <panel xml> <c++ settings .inc> <c# generated tables>
# - the XUI panel (indra/newview/skins/default/xui/en/panel_preferences_raytracing.xml),
# - the settings' declarations (libcrystalfrost/port/cf_settings_raytracing.inc, included by cf_settings.cpp),
# - the renderer's tables (RayTracingSettings.g.cs: names, what it claims, which control enables which).
#
# Every feature is its own check box (CFRayTracing<Key>). Every value has an override box (CFRayTracing<Key>On) beside
# its slider (CFRayTracing<Key>); unchecked, the part it controls is off where that means something, else the quality
# tier's (or HDRP's) value. CFRayTracing<Key>Edit settings (not saved) are set by the renderer and enable the controls:
# a feature's sub-controls need it on (and its parents, and ray tracing active); a slider also needs its override box.
import sys
from xml.sax.saxutils import escape, quoteattr

PREFIX = "CFRayTracing"
ACTIVE = PREFIX + "Active"          # supported and on (renderer)
SUPPORTED = PREFIX + "Supported"    # the GPU and API can ray trace (renderer)

GROUPS = [("Objects", "Objects", "In-world prims, sculpts and meshes."),
          ("Avatars", "Avatars", "Avatar bodies."),
          ("Attachments", "Attach.", "Worn attachments, rigged and rigid."),
          ("Terrain", "Terrain", "Region terrain."),
          ("Water", "Water", "Water surfaces (the selected water system's)."),
          ("Particles", "Particles", "Particles, as camera-facing quads (the nearest, up to the limit).")]
# groups whose ray tracing is not built yet: their settings are not claimed, so they stay red
UNBUILT_GROUPS = {"Terrain", "Particles"}

# effect -> (label, the feature that turns it on)
EFFECTS = [("Shadows", "Shadows", None), ("AO", "Ambient occlusion", "AO"), ("Reflections", "Reflections", "Reflections"),
           ("GI", "Global illumination", "GI"), ("Transparency", "Transparency", "Transparency"),
           ("PathTracing", "Path tracing", "PathTracing")]


class Feature:
    def __init__(self, key, label, tip, default, parent=None):
        self.key, self.label, self.tip, self.default, self.parent = key, label, tip, default, parent


class Value:
    def __init__(self, key, label, tip, lo, hi, inc, digits, default, feature, on=True, off="", integer=False):
        self.key, self.label, self.tip = key, label, tip
        self.lo, self.hi, self.inc, self.digits, self.default = lo, hi, inc, digits, default
        self.feature, self.on, self.off, self.integer = feature, on, off, integer


features = {}      # key -> Feature
values = []        # Value
settings = []      # (name, type, default, comment, persisted, claimed)
rows = {}          # tab -> rows
tabs = []


def name(key):
    return PREFIX + key


def edit_of(feature_key):
    """The setting that enables controls under a feature (None: ray tracing active)."""
    return ACTIVE if feature_key is None else name(feature_key) + "Edit"


def claimed_group(key):
    return key not in UNBUILT_GROUPS


def tab(label, key):
    tabs.append((label, key))
    rows[key] = []
    return rows[key]


def feature(t, key, label, tip, default, parent=None, indent=0, claimed=True):
    f = Feature(key, label, tip, default, parent)
    features[key] = f
    settings.append((name(key), "b", 1 if default else 0, label + ": " + tip, True, claimed))
    t.append(("check", name(key), label, tip, edit_of(parent), indent))
    return f


def feature_pair(t, parent, a, b, indent=18):
    """Two sub-features of `parent` on one row: (key, label, tip, default) each."""
    cells = []
    for key, label, tip, default in (a, b):
        features[key] = Feature(key, label, tip, default, parent)
        settings.append((name(key), "b", 1 if default else 0, label + ": " + tip, True, True))
        cells.append((name(key), label, tip, edit_of(parent)))
    t.append(("pair", cells, indent))


def value(t, key, label, tip, lo, hi, inc, digits, default, feature_key, on=True, off="", integer=False, indent=0,
          claimed=True):
    v = Value(key, label, tip, lo, hi, inc, digits, default, feature_key, on, off, integer)
    values.append(v)
    settings.append((name(key), "i" if integer else "f", default, label + " " + tip, True, claimed))
    settings.append((name(key) + "On", "b", 1 if on else 0, "Override " + label + " (unchecked: " + off + ")", True, claimed))
    t.append(("value", v, indent))


def header(t, text, pad=8):
    t.append(("header", text, pad))


# ---- General -------------------------------------------------------------------------------------------------------
t = tab("General", "rt_general")
t.append(("text", "RT_Requirements",
          "Hardware ray tracing needs a DirectX 12 graphics card with DXR support. Without one, these settings are kept "
          "but have no effect. Changes apply at once; OK keeps them and Cancel reverts them. Each value's box overrides "
          "it; unchecked, the part it controls is off, or the quality tier decides."))
settings.append((name(""), "b", 0, "Ray tracing on (HDRP hardware ray tracing, DXR)", True, True))
t.append(("check", name(""), "Enable ray tracing", "Turns on HDRP hardware ray tracing for the effects on these tabs.",
          SUPPORTED, 0))
settings.append((name("Tier"), "i", 1, "Quality tier: 0 low, 1 medium, 2 high (values left unchecked)", True, True))
t.append(("combo", name("Tier"), "Quality tier:",
          "The HDRP quality tier for values whose box is unchecked (where unchecked does not mean off).",
          [("Low", 0), ("Medium", 1), ("High", 2)], ACTIVE))
feature(t, "HitSimplified", "Simplified surfaces for rays",
        "Rays see the diffuse texture and colour only (no normal, specular or emissive maps, no shine): cheaper "
        "reflections and lighting.", False)
value(t, "Distance", "Ray tracing distance (m):", "Geometry within this distance of the camera, on or off screen, is "
      "visible to rays.", 8, 1024, 8, 0, 64, None, off="no limit: everything loaded")
value(t, "LightClusterRange", "Light cluster range (m):", "How far from the camera local lights light ray traced "
      "effects.", 1, 256, 1, 0, 32, None, off="local lights do not light ray traced effects")
value(t, "RayBias", "Ray bias:", "Offset of each ray from its surface; raise it if surfaces shadow themselves.",
      0, 0.1, 0.0005, 4, 0.001, None, on=False, off="HDRP's default")
value(t, "DistantRayBias", "Distant ray bias:", "The ray bias for far surfaces.", 0, 0.1, 0.0005, 4, 0.001, None,
      on=False, off="HDRP's default")

# ---- Visibility (group x effect) -----------------------------------------------------------------------------------
t = tab("Visibility", "rt_visibility")
grid_rows = []
for key, short, tip in GROUPS:
    f = Feature(key, short, tip, key != "Particles", None)
    features[key] = f
    settings.append((name(key), "b", 1 if f.default else 0, key + ": in ray tracing at all. " + tip, True,
                     claimed_group(key)))
grid_rows.append(("In ray tracing", [(name(g), edit_of(None)) for g, _, _ in GROUPS]))
for ekey, elabel, _ in EFFECTS:
    cells = []
    for g, _, _ in GROUPS:
        default = g != "Particles" or ekey == "Shadows"
        n = name(ekey + "Sees" + g)
        settings.append((n, "b", 1 if default else 0, elabel + " sees " + g, True, claimed_group(g)))
        cells.append((n, edit_of(g)))
    grid_rows.append((elabel, cells))
t.append(("grid", [short for _, short, _ in GROUPS], grid_rows))
feature(t, "BlendCutout", "Alpha-blended surfaces as cut-outs",
        "Reflections, ambient occlusion and GI see alpha-blended faces (clothing, hair) as solid where their alpha is "
        "at least half, and nothing elsewhere. Unchecked: those effects do not see alpha-blended faces at all.", True)
value(t, "ParticleLimit", "Ray traced particle limit:", "The most particles visible to rays; the nearest are used.",
      1024, 262144, 1024, 0, 16384, "Particles", off="no limit", integer=True, claimed=False)

# ---- Shadows (sun/moon, projectors, contact shadows, ambient occlusion) ------------------------------------------------
t = tab("Shadows", "rt_shadows")
feature(t, "SunShadows", "Ray traced sun and moon shadows",
        "The sun's and moon's shadows are ray traced instead of shadow mapped (needs shadows on in Rendering).", True)
feature_pair(t, "SunShadows", ("SunColoredShadows", "Coloured by transparents", "Tinted transparent surfaces colour the shadow.", True),
             ("SunShadowFallbackOff", "Lit past ray length", "A shadow ray that reaches its length without a hit is lit.", True))
value(t, "SunShadowSamples", "Samples per pixel:", "More samples give smoother soft shadows.", 1, 32, 1, 0, 4,
      "SunShadows", off="one sample", integer=True, indent=18)
value(t, "SunShadowFilter", "Denoiser size:", "The shadow filter's radius in pixels.", 1, 32, 1, 0, 16, "SunShadows",
      off="no denoiser", integer=True, indent=18)
value(t, "SunShadowRayLength", "Ray length (m):", "How far shadow rays toward the sun and moon reach.", 10, 4096, 10, 0,
      1000, "SunShadows", on=False, off="unlimited", indent=18)
feature(t, "ProjectorShadows", "Ray traced projector shadows",
        "Shadow-casting projectors are ray traced instead of shadow mapped (needs Sun/Moon + Projectors).", True)
feature(t, "ProjectorSemiTransparent", "Semi-transparent shadows", "Transparent surfaces cast partial projector shadows.",
        True, parent="ProjectorShadows", indent=18)
value(t, "ProjectorShadowSamples", "Samples per pixel:", "More samples give smoother soft shadows.", 1, 32, 1, 0, 4,
      "ProjectorShadows", off="one sample", integer=True, indent=18)
value(t, "ProjectorShadowFilter", "Denoiser size:", "The shadow filter's radius in pixels.", 1, 32, 1, 0, 16,
      "ProjectorShadows", off="no denoiser", integer=True, indent=18)
feature(t, "ContactShadows", "Ray traced contact shadows",
        "Small shadows where objects meet, traced for the sun, moon and projectors.", False)
value(t, "ContactShadowLength", "Length (m):", "How far contact shadow rays reach.", 0.01, 1, 0.01, 2, 0.15,
      "ContactShadows", on=False, off="HDRP's default", indent=18)
value(t, "ContactShadowOpacity", "Opacity:", "How dark contact shadows are.", 0, 1, 0.05, 2, 1, "ContactShadows",
      on=False, off="fully dark", indent=18)
feature(t, "AO", "Ray traced ambient occlusion",
        "Ray traced ambient occlusion in place of the Rendering tab's screen space AO.", False)
value(t, "AOIntensity", "Intensity:", "How dark occluded areas get.", 0, 4, 0.05, 2, 1, "AO", on=False,
      off="the default (1)", indent=18)
value(t, "AODirectLighting", "Direct lighting strength:", "How much AO also darkens direct light.", 0, 1, 0.05, 2, 0,
      "AO", on=False, off="none", indent=18)
value(t, "AORayLength", "Ray length (m):", "The occlusion radius.", 0.1, 50, 0.1, 1, 3, "AO", off="the tier's", indent=18)
value(t, "AOSamples", "Samples:", "Rays per pixel.", 1, 64, 1, 0, 2, "AO", off="the tier's", integer=True, indent=18)
value(t, "AODenoiserRadius", "Denoiser radius:", "The occlusion filter's radius.", 0.01, 1, 0.01, 2, 0.5, "AO",
      off="no denoiser", indent=18)

# ---- Reflections -----------------------------------------------------------------------------------------------------
t = tab("Reflections", "rt_reflections")
feature(t, "Reflections", "Ray traced reflections",
        "Reflections are ray traced in place of the Rendering tab's screen space reflections.", True)
feature_pair(t, "Reflections", ("ReflectionMixed", "Mixed tracing", "Screen space first, rays only where the screen has no data (faster).", False),
             ("ReflectionQuality", "Quality mode", "Several rays and bounces per pixel (the sliders), much slower.", False))
feature_pair(t, "Reflections", ("ReflectionTransparent", "On transparent surfaces", "Transparent surfaces reflect too.", False),
             ("ReflectionFullRes", "Full resolution", "Traced at full instead of half resolution (Performance mode).", False))
# reflection probes are off while ray traced reflections are on: rays fall back to the sky only
feature_pair(t, "Reflections", ("ReflectionMissSky", "Missed rays: sky", "A ray that hits nothing shows the sky.", True),
             ("ReflectionLastSky", "Last bounce: sky", "The last bounce shows the sky instead of tracing further.", True))
value(t, "ReflectionMinSmoothness", "Minimum smoothness:", "Surfaces smoother than this reflect.", 0, 1, 0.01, 2, 0.6,
      "Reflections", off="every surface reflects", indent=18)
value(t, "ReflectionFadeStart", "Smoothness fade start:", "Reflections fade in between the minimum and this.", 0, 1, 0.01,
      2, 0.7, "Reflections", off="no fade", indent=18)
value(t, "ReflectionRayLength", "Ray length (m):", "How far reflection rays reach.", 1, 500, 1, 0, 50, "Reflections",
      off="unlimited", indent=18)
value(t, "ReflectionClamp", "Clamp value:", "Caps very bright reflected values (fewer fireflies).", 0.1, 100, 0.1, 1, 10,
      "Reflections", off="no clamp", indent=18)
value(t, "ReflectionSamples", "Samples (Quality mode):", "Rays per pixel.", 1, 32, 1, 0, 1, "Reflections", on=False,
      off="one", integer=True, indent=18)
value(t, "ReflectionBounces", "Bounces (Quality mode):", "Reflections of reflections.", 1, 8, 1, 0, 1, "Reflections",
      on=False, off="one", integer=True, indent=18)
value(t, "ReflectionDenoiserRadius", "Denoiser radius:", "The reflection filter's radius.", 0, 1, 0.01, 2, 0.75,
      "Reflections", off="no denoiser", indent=18)
value(t, "ReflectionAntiFlicker", "Denoiser anti-flicker:", "Steadies flickering reflections.", 0, 1, 0.05, 2, 1,
      "Reflections", on=False, off="none", indent=18)
value(t, "ReflectionAmbientDimmer", "Ambient probe dimmer:", "Scales the ambient probe's part in reflections.", 0, 1,
      0.01, 2, 1, "Reflections", on=False, off="no dimming", indent=18)
value(t, "ReflectionLodBias", "Texture LOD bias:", "Blurrier (cheaper) textures on reflected surfaces.", 0, 7, 0.5, 1,
      1, "Reflections", off="none", indent=18)
feature(t, "GIProbes", "GI probes (reflection probes are off while ray traced reflections are on)",
        "Ambient light from light probes placed where the region's reflection probes are, each a small cube capture "
        "with the sky, refreshed a face at a time. Unchecked: sky ambient only (plus ray traced GI when on).", True,
        parent="Reflections", indent=18)
value(t, "GIProbeCount", "Maximum GI probes:", "How many of the region's probes (the nearest, and the default probe) "
      "are captured.", 4, 64, 1, 0, 32, "GIProbes", on=False, off="the default (32)", integer=True, indent=36)
value(t, "GIProbeResolution", "Capture size (pixels):", "Each cube face's size (HDRP's smallest is 128); small is "
      "enough for diffuse light.", 128, 512, 128, 0, 128, "GIProbes", on=False, off="the default (128)", integer=True,
      indent=36)
value(t, "GIProbeFacesPerFrame", "Faces captured per frame:", "Refresh pace: more is fresher but costs more each frame.",
      1, 6, 1, 0, 1, "GIProbes", on=False, off="one", integer=True, indent=36)
value(t, "GIProbeIntensity", "Intensity:", "Scales the probes' light.", 0, 4, 0.05, 2, 1, "GIProbes", on=False,
      off="unscaled", indent=36)

# ---- Transparency (recursive rendering) ------------------------------------------------------------------------------
t = tab("Transparency", "rt_transparency")
feature(t, "Transparency", "Ray traced transparency (recursive rendering)",
        "Transparent objects are fully ray traced, with refraction and reflections of reflections. Expensive.", False)
feature_pair(t, "Transparency", ("TransparencyMissProbes", "Missed rays: probes", "A ray that hits nothing shows the reflection probes.", True),
             ("TransparencyMissSky", "Missed rays: sky", "A ray that hits nothing shows the sky.", True))
feature_pair(t, "Transparency", ("TransparencyLastProbes", "Last bounce: probes", "The last bounce shows the reflection probes.", True),
             ("TransparencyLastSky", "Last bounce: sky", "The last bounce shows the sky.", True))
value(t, "TransparencyDepth", "Maximum depth:", "How many surfaces a ray passes through.", 1, 10, 1, 0, 4,
      "Transparency", on=False, off="HDRP's default", integer=True, indent=18)
value(t, "TransparencyRayLength", "Ray length (m):", "How far recursive rays reach.", 1, 500, 1, 0, 10, "Transparency",
      off="unlimited", indent=18)
value(t, "TransparencyMinSmoothness", "Minimum smoothness:", "Smoother surfaces get recursive reflections.", 0, 1, 0.01, 2,
      0.5, "Transparency", off="every surface", indent=18)
value(t, "TransparencyAmbientDimmer", "Ambient probe dimmer:", "Scales the ambient probe's part.", 0, 1, 0.01, 2, 1,
      "Transparency", on=False, off="no dimming", indent=18)

# ---- Global illumination ---------------------------------------------------------------------------------------------
t = tab("Global Illumination", "rt_gi")
feature(t, "GI", "Ray traced global illumination", "Bounced light from surfaces and the sky. Expensive.", False)
feature_pair(t, "GI", ("GIMixed", "Mixed tracing", "Screen space first, rays only where the screen has no data (faster).", False),
             ("GIQuality", "Quality mode", "Several rays and bounces per pixel (the sliders), much slower.", False))
feature_pair(t, "GI", ("GIFullRes", "Full resolution", "Traced at full instead of half resolution (Performance mode).", False),
             ("GIHalfResDenoiser", "Half resolution denoiser", "Cheaper, blurrier filtering.", False))
feature_pair(t, "GI", ("GISecondDenoiser", "Second denoiser pass", "A second, smaller filter pass.", True),
             ("GIMissProbes", "Missed rays: probes", "A ray that hits nothing uses the reflection probes.", True))
feature_pair(t, "GI", ("GIMissSky", "Missed rays: sky", "A ray that hits nothing uses the sky.", True),
             ("GIReceiverMotion", "Motion rejection", "Rejects stale lighting on moving surfaces.", True))
value(t, "GIRayLength", "Ray length (m):", "How far GI rays reach.", 1, 500, 1, 0, 50, "GI", off="unlimited", indent=18)
value(t, "GIClamp", "Clamp value:", "Caps very bright bounced values.", 0.1, 100, 0.1, 1, 10, "GI", off="no clamp",
      indent=18)
value(t, "GISamples", "Samples (Quality mode):", "Rays per pixel.", 1, 32, 1, 0, 2, "GI", on=False, off="HDRP's default",
      integer=True, indent=18)
value(t, "GIBounces", "Bounces (Quality mode):", "Light bounces.", 1, 8, 1, 0, 1, "GI", on=False, off="one",
      integer=True, indent=18)
value(t, "GIDenoiserRadius", "Denoiser radius:", "The GI filter's radius.", 0.01, 1, 0.01, 2, 0.6, "GI",
      off="no denoiser", indent=18)
value(t, "GIAmbientDimmer", "Ambient probe dimmer:", "Scales the ambient probe's part in the GI.", 0, 1, 0.01, 2, 0,
      "GI", on=False, off="HDRP's default", indent=18)
value(t, "GILodBias", "Texture LOD bias:", "Blurrier (cheaper) textures on surfaces rays hit.", 0, 7, 0.5, 1, 7, "GI",
      on=False, off="none", indent=18)

# ---- Path tracing ----------------------------------------------------------------------------------------------------
t = tab("Path Tracing", "rt_path")
feature(t, "PathTracing", "Path tracing (for still images)",
        "Replaces the whole image with HDRP's path tracer, which converges over many frames while the camera is still. "
        "For screenshots; far too slow while moving.", False)
feature_pair(t, "PathTracing", ("PathSkySampling", "Sky importance sampling", "Samples bright parts of the sky more.", True),
             ("PathSkyHdriOnly", "Only for HDRI skies", "Sky importance sampling only for HDRI skies.", True))
value(t, "PathSamples", "Maximum samples:", "Frames accumulated before the image stops refining.", 1, 16384, 1, 0, 256,
      "PathTracing", on=False, off="HDRP's default", integer=True, indent=18)
value(t, "PathMinDepth", "Minimum depth:", "Bounces before Russian roulette may end a path.", 1, 32, 1, 0, 1,
      "PathTracing", on=False, off="HDRP's default", integer=True, indent=18)
value(t, "PathMaxDepth", "Maximum depth:", "Bounces per path.", 1, 32, 1, 0, 4, "PathTracing", on=False,
      off="HDRP's default", integer=True, indent=18)
value(t, "PathMaxIntensity", "Maximum intensity:", "Caps a path's value (fewer fireflies).", 0, 100, 0.5, 1, 10,
      "PathTracing", off="no cap", indent=18)

# the renderer's own (not saved)
settings.append((SUPPORTED, "b", 0, "Set by the renderer: the GPU and graphics API can ray trace", False, False))
settings.append((ACTIVE, "b", 0, "Set by the renderer: ray tracing is supported and on", False, False))
for key in features:
    settings.append((edit_of(key), "b", 0, "Set by the renderer: the controls under " + key + " are enabled", False, False))
for v in values:
    settings.append((name(v.key) + "Edit", "b", 0, "Set by the renderer: the " + v.key + " slider is enabled", False, False))


# ---- XUI ---------------------------------------------------------------------------------------------------------------
out = []


def w(s, ind):
    out.append("  " * ind + s)


def attrs(d):
    return "\n".join(f' {k}={quoteattr(str(v))}' for k, v in d.items())


def short(n):
    return "RT_" + n[len(PREFIX):] if n.startswith(PREFIX) and len(n) > len(PREFIX) else "RT_Enable"


def emit_tab(label, key, ind):
    w("<panel", ind)
    w(attrs({"top_pad": 5, "bottom": -1, "left": 1, "right": -1, "follows": "all", "label": label, "name": key}) + ">", ind)
    first = [True]

    def top(pad):
        if first[0]:
            first[0] = False
            return {"top": 8}
        return {"top_pad": pad}

    for r in rows[key]:
        kind = r[0]
        if kind == "text":
            _, n, body = r
            d = {"type": "string", "length": 1, "follows": "left|top", "height": 40, "layout": "topleft", "left": 10,
                 "name": n, "width": 500, "wrap": "true"}
            d.update(top(4))
            w("<text" + attrs(d) + ">", ind + 1)
            w(escape(body), ind + 2)
            w("</text>", ind + 1)
        elif kind == "header":
            _, body, pad = r
            d = {"type": "string", "length": 1, "follows": "left|top", "height": 14, "layout": "topleft", "left": 10,
                 "name": "RT_Header_" + "".join(c for c in body if c.isalnum()), "font.style": "BOLD", "width": 500}
            d.update(top(pad))
            w("<text" + attrs(d) + ">", ind + 1)
            w(escape(body), ind + 2)
            w("</text>", ind + 1)
        elif kind == "check":
            _, n, label, tip, enabled, indent = r
            d = {"control_name": n, "enabled_control": enabled, "follows": "left|top", "height": 16, "label": label,
                 "layout": "topleft", "left": 14 + indent, "name": short(n), "tool_tip": tip, "width": 480 - indent}
            d.update(top(6))
            w("<check_box" + attrs(d) + "/>", ind + 1)
        elif kind == "pair":
            _, cells, indent = r
            for i, (n, label, tip, enabled) in enumerate(cells):
                d = {"control_name": n, "enabled_control": enabled, "follows": "left|top", "height": 16, "label": label,
                     "layout": "topleft", "left": 14 + indent + i * 240, "name": short(n), "tool_tip": tip, "width": 230}
                d.update(top(2) if i == 0 else {"top_delta": 0})
                w("<check_box" + attrs(d) + "/>", ind + 1)
        elif kind == "value":
            _, v, indent = r
            n = name(v.key)
            off_tip = "Overrides " + v.label.rstrip(":") + ". Unchecked: " + v.off + "."
            d = {"control_name": n + "On", "enabled_control": edit_of(v.feature), "follows": "left|top", "height": 16,
                 "label": "", "layout": "topleft", "left": 14 + indent, "name": short(n) + "On", "tool_tip": off_tip,
                 "width": 18}
            d.update(top(2))
            w("<check_box" + attrs(d) + "/>", ind + 1)
            s = {"control_name": n, "enabled_control": n + "Edit", "decimal_digits": v.digits, "follows": "left|top",
                 "height": 16, "increment": v.inc, "label": v.label, "label_width": 180 - indent, "layout": "topleft",
                 "left": 36 + indent, "max_val": v.hi, "min_val": v.lo, "name": short(n), "tool_tip": v.tip,
                 "top_delta": 0, "width": 460 - indent}
            w("<slider" + attrs(s) + "/>", ind + 1)
        elif kind == "combo":
            _, n, label, tip, items, enabled = r
            d = {"type": "string", "length": 1, "follows": "left|top", "height": 16, "layout": "topleft", "left": 14,
                 "name": short(n) + "Text", "text_readonly_color": "LabelDisabledColor", "width": 180}
            d.update(top(8))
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
        elif kind == "grid":
            _, columns, grid = r
            x0, cw = 150, 58
            for i, col in enumerate(columns):
                d = {"type": "string", "length": 1, "follows": "left|top", "height": 14, "layout": "topleft",
                     "left": x0 + i * cw - 6, "name": "RT_GridHead" + str(i), "font.style": "BOLD", "width": cw}
                d.update(top(6) if i == 0 else {"top_delta": 0})
                w("<text" + attrs(d) + ">", ind + 1)
                w(escape(col), ind + 2)
                w("</text>", ind + 1)
            for label, cells in grid:
                d = {"type": "string", "length": 1, "follows": "left|top", "height": 16, "layout": "topleft",
                     "left": 14, "name": "RT_GridRow" + "".join(c for c in label if c.isalnum()),
                     "text_readonly_color": "LabelDisabledColor", "width": 130}
                d.update(top(8 if label == "In ray tracing" else 5))
                w("<text" + attrs(d) + ">", ind + 1)
                w(escape(label), ind + 2)
                w("</text>", ind + 1)
                for i, (n, enabled) in enumerate(cells):
                    c = {"control_name": n, "enabled_control": enabled, "follows": "left|top", "height": 16,
                         "label": "", "layout": "topleft", "left": x0 + i * cw + 10, "name": short(n),
                         "top_delta": 0, "width": 18}
                    w("<check_box" + attrs(c) + "/>", ind + 1)
    w("</panel>", ind)


w('<?xml version="1.0" encoding="utf-8" standalone="yes"?>', 0)
w("<!-- Crystal Frost: the Ray Tracing tab of Preferences > Graphics (not Firestorm's). Generated by", 0)
w("     libcrystalfrost/tools/menu_port/rt_panel_gen.py; do not edit by hand. -->", 0)
w("<panel", 0)
# The root's own size, as panel_preferences_graphics1.xml's: children lay out against it before the tab container
# reshapes the panel to its tab area.
w(attrs({"border": "true", "follows": "all", "height": 440, "layout": "topleft", "left": 1, "top": 1, "width": 530,
         "label": "Ray Tracing", "name": "RayTracing panel"}) + ">", 0)
w("<tab_container", 1)
w(attrs({"label": "Ray Tracing", "layout": "topleft", "follows": "all", "top": 5, "bottom": -1, "left": 1,
         "right": -1, "name": "rt_tabs", "tab_min_width": 40, "tab_position": "top"}) + ">", 1)
for label, key in tabs:
    emit_tab(label, key, 2)
w("</tab_container>", 1)
w("</panel>", 0)
open(sys.argv[1], "w", encoding="utf-8", newline="\n").write("\n".join(out) + "\n")

# ---- C++ declarations --------------------------------------------------------------------------------------------------
cpp = ["// Generated by libcrystalfrost/tools/menu_port/rt_panel_gen.py; do not edit by hand.",
       "// Crystal Frost's ray tracing settings (Preferences > Graphics > Ray Tracing): { name, type, default, comment, saved }"]
for n, typ, default, comment, persisted, _ in settings:
    cpp.append('{ "%s", \'%s\', %sf, "%s", %s },' % (n, typ, repr(float(default)), comment.replace('"', "'"),
                                                      "true" if persisted else "false"))
open(sys.argv[2], "w", encoding="utf-8", newline="\n").write("\n".join(cpp) + "\n")

# ---- C# tables -----------------------------------------------------------------------------------------------------------
cs = ["// Generated by libcrystalfrost/tools/menu_port/rt_panel_gen.py; do not edit by hand.",
      "namespace CrystalFrost.World", "{",
      "    /// <summary>The ray tracing settings' names (CFRayTracing*), what the renderer claims, and which control",
      "    /// enables which (the *Edit settings it sets).</summary>",
      "    public static partial class RTNames", "    {",
      f'        public const string Enabled = "{name("")}";',
      f'        public const string Supported = "{SUPPORTED}";',
      f'        public const string Active = "{ACTIVE}";',
      f'        public const string Tier = "{name("Tier")}";']
for key in features:
    cs.append(f'        public const string {key} = "{name(key)}";')
for v in values:
    cs.append(f'        public const string {v.key} = "{name(v.key)}";')
for ekey, _, _ in EFFECTS:
    for g, _, _ in GROUPS:
        cs.append(f'        public const string {ekey}Sees{g} = "{name(ekey + "Sees" + g)}";')
cs.append("")
cs.append("        /// <summary>The persisted settings the renderer honours (claimed: never drawn red).</summary>")
cs.append("        public static readonly string[] Claimed =")
cs.append("        {")
for n, _, _, _, persisted, claimed in settings:
    if persisted and claimed:
        cs.append(f'            "{n}",')
cs.append("        };")
cs.append("")
cs.append("        /// <summary>Feature check boxes: (feature, its parent feature or null).</summary>")
cs.append("        public static readonly (string Feature, string Parent)[] Features =")
cs.append("        {")
for key, f in features.items():
    parent = f'"{name(f.parent)}"' if f.parent else "null"
    cs.append(f'            ("{name(key)}", {parent}),')
cs.append("        };")
cs.append("")
cs.append("        /// <summary>Values: (value, its feature or null for ray tracing itself). The override box is value + \"On\".</summary>")
cs.append("        public static readonly (string Value, string Feature)[] Values =")
cs.append("        {")
for v in values:
    feat = f'"{name(v.feature)}"' if v.feature else "null"
    cs.append(f'            ("{name(v.key)}", {feat}),')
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

print("settings:", len(settings), "features:", len(features), "values:", len(values))
