// HLSL port of Firestorm's water surface seen from above: "Water Shader" = class1/environment/waterV.glsl +
// class3/environment/waterF.glsl (WATER_MINIMAL, as waterF.glsl defines it), as LLDrawPoolWater::renderPostDeferred()
// draws it when the camera is above water (under water: Underwater.shader). The renderer draws the water mesh
// (cf_sky_frame.water: every region / hole / edge patch, agent space) with it after the haze passes, before
// transparent geometry.
//
// State (renderPostDeferred()): no blending, no culling, depth test and depth write, colour and alpha written.
//
// Keywords (material keywords, multi_compile_local; Firestorm's permutations, LLViewerShaderMgr::loadShadersWater()):
//   TRANSPARENT_WATER    RenderTransparentWater: refraction from screenTex / depthMap; without it, the water fog
//                        colour (opaque water)
//   HAS_SUN_SHADOW       RenderShadowDetail > 0: sun / moon shadow from _CFWaterSunShadow
//   CF_WATER_REFLECTIONS (Crystal Frost, CFWaterFirestormReflections) the radiance term; off = no reflection
//   SSR                  RenderScreenSpaceReflections (Firestorm's global define, reaching the water through
//                        reflectionProbeF.glsl's doProbeSample()); only with CF_WATER_REFLECTIONS
//   (SHORELINE_FADE is never defined by Firestorm: not ported. WATER_MINIMAL_PLUS: never defined.)
//
// Renderer interface:
//   _FsEyeToAgent, HDRP's camera globals: ShaderLibrary/CrystalFrostWater.hlsl
//   The water draw's values by GLSL name (the "Water Shader" draw the library records): bumpMap, bumpMap2 (normal
//     maps, raw/linear data like the sky's textures; repeat; the texture's own filtering: trilinear/anisotropic
//     with RenderWaterMipNormal, point without, as Firestorm sets it on the texture; when Firestorm binds one map
//     blend_factor is 0 and bumpMap2 may be any texture, e.g. bumpMap again), blend_factor, waterHeight, time,
//     eyeVec, specular, waveDir1, waveDir2, lightDir, normScale, fresnelScale, fresnelOffset, blurMultiplier,
//     refScale, waterPlane, waterFogColor, waterFogDensity, waterFogKS, classic_mode, sun_up_factor, lightnorm and
//     the rest of CrystalFrostAtmospherics.hlsl's inputs, max_probe_lod (CF_WATER_REFLECTIONS), the SSR values
//     (SSR: iterationCount, rayStep, distanceBias, depthRejectBias, glossySampleCount, adaptiveStepMultiplier).
//     Agent space (as the haze's): waterPlane, lightDir, eyeVec.
//   TRANSPARENT_WATER: screenTex, depthMap: copies of the camera's colour and depth (device depth) taken before
//     the water (Firestorm's mWaterDis)
//   CF_WATER_REFLECTIONS: _CFWaterSkyCube: the sky's radiance cube (linear, Unity world axes, with mips)
//   SSR: sceneMap, sceneDepth: the same copies as screenTex / depthMap (CrystalFrostScreenSpaceReflections.hlsl)
//   HAS_SUN_SHADOW: _CFWaterSunShadow: the sun / moon shadow factor (1 lit) of the water surface, per screen pixel
//   exclusionTex (water exclusion surfaces): Firestorm's mWaterExclusionMask (R8, white = water, black = an exclusion
//     surface in front of the water there), built by the renderer as LLPipeline::doWaterExclusionMask does
//   Pass 1 (CF): the water mesh in white with depth, the first half of LLDrawPoolWaterExclusion::render (pushWaterPlanes,
//     double sided) into the renderer's exclusion mask
//
// This file is derived from the Firestorm viewer's shaders and is licensed under the GNU Lesser General Public
// License, version 2.1 (LICENSE.txt).
Shader "Hidden/Firestorm/Water"
{
    SubShader
    {
        Tags { "FirestormProgram" = "Water Shader" }

        Pass
        {
            Name "Water"
            Cull Off
            ZWrite On
            ZTest LEqual
            Blend Off

            HLSLPROGRAM
            #pragma target 4.5
            #pragma vertex CfWaterVert
            #pragma fragment frag

            #pragma multi_compile_local _ TRANSPARENT_WATER
            #pragma multi_compile_local _ HAS_SUN_SHADOW
            #pragma multi_compile_local _ CF_WATER_REFLECTIONS
            #pragma multi_compile_local _ SSR

            #define WATER_MINIMAL 1

            #include "Packages/com.unity.render-pipelines.high-definition/Runtime/RenderPipeline/RenderPass/CustomPass/CustomPassCommon.hlsl"
            #include "Packages/com.crystalfrost.crystalfrost-shaders/ShaderLibrary/CrystalFrostCommon.hlsl"
            #include "Packages/com.crystalfrost.crystalfrost-shaders/ShaderLibrary/CrystalFrostAtmospherics.hlsl"
            #include "Packages/com.crystalfrost.crystalfrost-shaders/ShaderLibrary/CrystalFrostPbr.hlsl"
            #include "Packages/com.crystalfrost.crystalfrost-shaders/ShaderLibrary/CrystalFrostWater.hlsl"

            Texture2D bumpMap;
            SamplerState samplerbumpMap;
            Texture2D bumpMap2;
            SamplerState samplerbumpMap2;
            float     blend_factor;
#if defined(TRANSPARENT_WATER)
            Texture2D screenTex;
            Texture2D depthMap;
#endif

            Texture2D exclusionTex;

            float3 specular;
            float  blurMultiplier;
            float  refScale;
            float3 normScale;
            float  fresnelScale;
            float  fresnelOffset;

#if defined(HAS_SUN_SHADOW)
            Texture2D _CFWaterSunShadow;

            // shadowUtil.glsl sampleDirectionalShadow(): the renderer's shadow factor at the pixel
            float sampleDirectionalShadow(float3 pos, float3 norm, float2 pos_screen)
            {
                return CfLoadScreen(_CFWaterSunShadow, pos_screen).r;
            }
#endif

            float3 BlendNormal(float3 bump1, float3 bump2)
            {
                float3 n = lerp(bump1, bump2, blend_factor);
                return n;
            }

            float3 transform_normal(float3 vN, float3 vT, float3 vB, float3 vNt)
            {
                return normalize(vNt.x * vT + vNt.y * vB + vNt.z * vN);
            }

            void generateWaveNormals(CfWaterVaryings input, out float3 wave1, out float3 wave2, out float3 wave3)
            {
                // Generate all of our wave normals.
                // We layer these back and forth.

                float2 bigwave = float2(input.refCoord.w, input.view.w);

                float3 wave1_a = bumpMap.Sample(samplerbumpMap, bigwave).xyz * 2.0 - 1.0;
                float3 wave2_a = bumpMap.Sample(samplerbumpMap, input.littleWave.xy).xyz * 2.0 - 1.0;
                float3 wave3_a = bumpMap.Sample(samplerbumpMap, input.littleWave.zw).xyz * 2.0 - 1.0;

                float3 wave1_b = bumpMap2.Sample(samplerbumpMap2, bigwave).xyz * 2.0 - 1.0;
                float3 wave2_b = bumpMap2.Sample(samplerbumpMap2, input.littleWave.xy).xyz * 2.0 - 1.0;
                float3 wave3_b = bumpMap2.Sample(samplerbumpMap2, input.littleWave.zw).xyz * 2.0 - 1.0;

                wave1 = BlendNormal(wave1_a, wave1_b);
                wave2 = BlendNormal(wave2_a, wave2_b);
                wave3 = BlendNormal(wave3_a, wave3_b);
            }

            void calculateFresnelFactors(out float3 df3, out float2 df2, float3 viewVec, float3 wave1, float3 wave2, float3 wave3, float3 wavef)
            {
                // We calculate the fresnel here.
                // We do this by getting the dot product for each sets of waves, and applying scale and offset.

                df3 = max(float3(0, 0, 0), float3(
                    dot(viewVec, wave1),
                    dot(viewVec, (wave2 + wave3) * 0.5),
                    dot(viewVec, wave3)
                ) * fresnelScale + fresnelOffset);

                df3 *= df3;

                df2 = max(float2(0, 0), float2(
                    df3.x + df3.y + df3.z,
                    dot(viewVec, wavef) * fresnelScale + fresnelOffset
                ));
            }

            float4 frag(CfWaterVaryings input) : SV_Target
            {
                // CF-CUT: mirrorClip(vary_position) (hero probe mirror passes)

                float3 vN = input.vary_normal;
                float3 vT = input.vary_tangent;
                float3 vB = cross(vN, vT);

                float3 pos = input.vary_position.xyz;

                float dist = length(pos.xyz);

                //normalize view vector
                float3 viewVec = normalize(pos.xyz);

                // Setup our waves.

                float3 wave1 = float3(0, 0, 1);
                float3 wave2 = float3(0, 0, 1);
                float3 wave3 = float3(0, 0, 1);

                generateWaveNormals(input, wave1, wave2, wave3);

                float dmod = sqrt(dist);
                // (refCoord.xy/refCoord.z) * 0.5 + 0.5
                float2 distort = CfScreenTc(input.positionCS);

                float3 wavef = (wave1 + wave2 * 0.4 + wave3 * 0.6) * 0.5;

                float3 df3 = float3(0, 0, 0);
                float2 df2 = float2(0, 0);

                float3 sunlit;
                float3 amblit;
                float3 additive;
                float3 atten;
                calcAtmosphericVarsLinear(pos.xyz, wavef, input.vary_light_dir, sunlit, amblit, additive, atten);

                calculateFresnelFactors(df3, df2, normalize(input.view.xyz), wave1, wave2, wave3, wavef);

                float3 waver = wavef*3;

                float3 up = transform_normal(vN, vT, vB, float3(0,0,1));
                float vdu = -dot(viewVec, up)*2;

                float3 wave_ibl = wavef * normScale;
                wave_ibl.z *= 2.0;
                wave_ibl = transform_normal(vN, vT, vB, normalize(wave_ibl));

                float3 norm = transform_normal(vN, vT, vB, normalize(wavef));

                vdu = clamp(vdu, 0, 1);
                //wavef.z *= max(vdu*vdu*vdu, 0.1);

                wavef = normalize(wavef);

                //wavef = vec3(0, 0, 1);
                wavef = transform_normal(vN, vT, vB, wavef);

                dist = max(dist, 5.0);

                //figure out distortion vector (ripply)
                float2 distort2 = distort + waver.xy * refScale / max(dmod, 1.0) * 2;

                distort2 = clamp(distort2, float2(0, 0), float2(0.999, 0.999));

                float shadow = 1.0f;

                float water_mask = CfSampleScreen(exclusionTex, distort).r;

#if defined(HAS_SUN_SHADOW)
                shadow = sampleDirectionalShadow(pos.xyz, norm.xyz, distort);
#endif

                float3 sunlit_linear = sunlit;
                float fade = 1;
#if defined(TRANSPARENT_WATER)
                float depth = CfLoadScreen(depthMap, distort).r;

                float3 refPos = float3(0, 0, CfEyeZ(depth));   // getPositionWithNDC(...): only z is used (SHORELINE_FADE is off)

                // Calculate some distance fade in the water to better assist with refraction blending and reducing the refraction texture's "disconnect".
                // (SHORELINE_FADE: never defined by Firestorm)
                fade = 1;
                fade *= water_mask;
                distort2 = lerp(distort, distort2, min(1, fade * 10));
                depth = CfLoadScreen(depthMap, distort2).r;

                refPos.z = CfEyeZ(depth);

                if (pos.z < refPos.z - 0.05)
                {
                    distort2 = distort;
                }

                float4 fb = CfSampleScreen(screenTex, distort2);

#else
                float4 fb = applyWaterFogViewLinear(viewVec*2048.0, float4(1.0, 1.0, 1.0, 1.0));

                if (water_mask < 1)
                    discard;
#endif

                float metallic = 1.0;
                float perceptualRoughness = blurMultiplier;
                float gloss      = 1 - perceptualRoughness;

                float3  irradiance = float3(0, 0, 0);
                float3  radiance  = float3(0, 0, 0);

#if defined(CF_WATER_REFLECTIONS)
                // TODO: Make this an option.
                sampleReflectionProbesWater(irradiance, radiance, distort2, pos.xyz, wave_ibl.xyz, gloss, amblit);
#endif

                float3 diffuseColor = float3(0, 0, 0);
                float3 specularColor = float3(0, 0, 0);
                float3 specular_linear = srgb_to_linear(specular);
                cf_calcDiffuseSpecular(specular_linear, metallic, diffuseColor, specularColor);

                float3 v = -normalize(pos.xyz);

                float3 light_dir = transform_normal(vN, vT, vB, lightDir);

                float nl = 0;
                float3 diffPunc = float3(0, 0, 0);
                float3 specPunc = float3(0, 0, 0);

                cf_pbrPunctual(diffuseColor, specularColor, perceptualRoughness, metallic, normalize(wavef+up*max(dist, 32.0)/32.0*(1.0-vdu)), v, normalize(light_dir), nl, diffPunc, specPunc);

                float3 punctual = clamp(nl * (diffPunc + specPunc), float3(0, 0, 0), float3(10, 10, 10)) * sunlit_linear * shadow * atten;
                radiance *= df2.y;
                //radiance = toneMapNoExposure(radiance);
                float3 color = float3(0, 0, 0);
                color = lerp(fb.rgb, radiance, min(1, df2.x)) + punctual.rgb;

                // (water_haze_scale and the distant haze mix are commented out in Firestorm)

                // We shorten the fade here at the shoreline so it doesn't appear too soft from a distance.
                fade *= 60;
                fade = min(1, fade);
                color = lerp(fb.rgb, color, fade);

                float spec = min(max(max(punctual.r, punctual.g), punctual.b), 0);

                return min(float4(1, 1, 1, 1), max(float4(color.rgb, spec * water_mask), float4(0, 0, 0, 0)));
            }
            ENDHLSL
        }

        // libcrystalfrost: LLDrawPoolWaterExclusion::render's water planes (pushWaterPlanes with the cull face off and
        // the diffuse colour white) into the renderer's water exclusion mask, with depth; the exclusion surfaces are
        // drawn black over them, depth tested, by the renderer
        Pass
        {
            Name "WaterExclusionMask"
            Cull Off
            ZWrite On
            ZTest LEqual
            Blend Off
            ColorMask R

            HLSLPROGRAM
            #pragma target 4.5
            #pragma vertex CfWaterVert
            #pragma fragment fragMask

            #include "Packages/com.unity.render-pipelines.high-definition/Runtime/RenderPipeline/RenderPass/CustomPass/CustomPassCommon.hlsl"
            #include "Packages/com.crystalfrost.crystalfrost-shaders/ShaderLibrary/CrystalFrostCommon.hlsl"
            #include "Packages/com.crystalfrost.crystalfrost-shaders/ShaderLibrary/CrystalFrostAtmospherics.hlsl"
            #include "Packages/com.crystalfrost.crystalfrost-shaders/ShaderLibrary/CrystalFrostWater.hlsl"

            float4 fragMask(CfWaterVaryings input) : SV_Target
            {
                return float4(1, 1, 1, 1);   // gDrawColorProgram DIFFUSE_COLOR (1, 1, 1, 1)
            }
            ENDHLSL
        }
    }
}
