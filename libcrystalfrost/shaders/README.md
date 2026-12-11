# Crystal Frost shaders

HLSL ports of the Firestorm viewer's GLSL shaders, used by the Crystal Frost viewer to draw what libcrystalfrost
(the Firestorm-derived native library) records. Licensed under the GNU Lesser General Public License, version 2.1,
like the Firestorm sources they are translated from (see `LICENSE.txt`).

## How it is used

- libcrystalfrost runs Firestorm's own render code for the sky (`LLDrawPoolWLSky`) and records each draw: the GLSL
  program, every uniform it holds (by its GLSL name), its textures and its geometry (`cf_sky_get_frame`).
- The viewer replays those draws with the shaders here. Each shader declares the Firestorm program it ports in the
  `FirestormProgram` subshader tag, and keeps the GLSL uniform names, so the viewer sets the recorded values by name
  without knowing what they mean.
- The viewer builds this package into its own AssetBundle (`StreamingAssets/libcrystalfrost/crystalfrost-shaders.bundle`)
  and loads it at runtime. To change these shaders in a shipped viewer, rebuild that bundle from this package with
  the viewer's Unity version and replace the file.

## Contents

| Shader | Ports (indra/newview/app_settings/shaders/) |
|---|---|
| `Hidden/Firestorm/WLSky` | class1/deferred/skyV.glsl, skyF.glsl |
| `Hidden/Firestorm/WLCloud` | class1/deferred/cloudsV.glsl, cloudsF.glsl |
| `Hidden/Firestorm/Star` | class1/deferred/starsV.glsl, starsF.glsl |
| `Hidden/Firestorm/SunDisc` | class1/deferred/sunDiscV.glsl, sunDiscF.glsl |
| `Hidden/Firestorm/Moon` | class1/deferred/moonV.glsl, moonF.glsl |
| `Hidden/Firestorm/SkyComposite` | class3/deferred/softenLightF.glsl, its sky branch (`GBUFFER_FLAG_SKIP_ATMOS`) |
| `Hidden/Firestorm/ProbeAmbient` | class3/deferred/softenLightF.glsl's ambient term: amblit and reflectionProbeF.glsl's `sampleProbeAmbient()` (probe irradiance) |
| `Shaders/IrradianceGen.compute` (kernel `IrradianceGen`) | class2/interface/irradianceGenF.glsl (with irradianceGenV.glsl's per-face directions) |
| `Hidden/Firestorm/Water` | class1/environment/waterV.glsl, class3/environment/waterF.glsl ("Water Shader") |
| `Hidden/Firestorm/Underwater` | class1/environment/waterV.glsl, class3/environment/underWaterF.glsl ("Underwater Shader") |
| `Hidden/Firestorm/WaterHaze` | class3/deferred/waterHazeV.glsl, waterHazeF.glsl ("Water Haze Shader") |
| `Hidden/Firestorm/LegacyLit` | class3/deferred/materialF.glsl ("Material Shader": legacy faces' values, and alpha faces' forward lighting), softenLightF.glsl's legacy branch (sun, Blinn-Phong highlight, `applyGlossEnv()`, fullbright, `applyLegacyEnv()`), reflectionProbeF.glsl's `sampleReflectionProbesLegacy()`; an HDRP forward-only material (see below) |

`ShaderLibrary/CrystalFrostWater.hlsl` ports waterV.glsl (shared by both water programs), waterFogF.glsl and the
water's `sampleReflectionProbesWater()`; `ShaderLibrary/CrystalFrostScreenSpaceReflections.hlsl` ports
screenSpaceReflUtil.glsl; `ShaderLibrary/CrystalFrostPbr.hlsl` holds deferredUtil.glsl's `pbrPunctual()` and
`calcDiffuseSpecular()` (shared with the local lights).

`LegacyLit` is the renderer's shader for object faces without a PBR material. It plugs Firestorm's legacy lighting
into HDRP's light loop as a material of its own (`ShaderLibrary/CrystalFrostLegacy.hlsl`): HDRP supplies the sun and
its shadow, the indirect diffuse, the reflection probes / sky and the screen space or ray traced reflection, and the
renderer's local lights are shaded by `CrystalFrostLocalLights.hlsl`; `CrystalFrostLegacyData.hlsl` builds the face's
values from the renderer's inputs (`CrystalFrostLegacyInput.hlsl`: per-instance properties, batched and
texture-batched geometry, the ray tracing instance buffer). Not ported: alpha faces' glare and the hero probe.

`ShaderLibrary/CrystalFrostReflectionProbes.hlsl` ports reflectionProbeF.glsl's probe selection and irradiance
sampling (`preProbeSample()`, `tapIrradianceMap()`, `sampleProbeAmbient()`, ...).

`ShaderLibrary/CrystalFrostCommon.hlsl` holds the shared pieces: GLSL helper functions (`srgb_to_linear`, ...) and
the renderer interface (vertex input, the far-plane squash of `LLGLSquashToFarClip`).

## The renderer's side

The sky draws write what Firestorm writes to its G-buffer's emissive target into an intermediate HDR target, with
Firestorm's blend modes; `SkyComposite` then does what Firestorm's deferred lighting does to sky pixels.
Depth inside the sky follows the intent Firestorm's shaders document (sun and moon in front of the stars, clouds in
front of the sun and moon): sky first, sun and moon writing depth, stars tested against it, clouds last.
