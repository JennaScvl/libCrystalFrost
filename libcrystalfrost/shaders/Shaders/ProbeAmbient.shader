// HLSL port of the ambient (irradiance) term of Firestorm's deferred lighting: class3/deferred/softenLightF.glsl's
// amblit (calcAtmosphericVarsLinear()) and its reflection probe ambient (sampleReflectionProbes() ->
// preProbeSample() + doProbeSample()'s `ambenv = sampleProbeAmbient(pos, norm, amblit)` when classic_mode == 0).
// It writes the irradiance each opaque pixel gets (Firestorm's pbrIbl: diffuse = irradiance * diffuseColor * ao);
// the renderer feeds it to HDRP as the opaque indirect diffuse. Not ported: adjustIrradiance() (Firestorm's SSAO
// mix; the renderer applies its own ambient occlusion) and the radiance (specular) half.
//
// Renderer interface:
//   - HDRP's _CameraDepthTexture and normal buffer (_NormalBufferTexture), bound as globals when it draws;
//   - float4x4 _FsAgentFromWorld: the renderer's (camera-relative) world position -> the library's agent space;
//   - the probe data, _FsProbeModelview and _FsIrradianceProbes (ShaderLibrary/CrystalFrostReflectionProbes.hlsl);
//   - the "Deferred Soften Shader" globals the library records (ShaderLibrary/CrystalFrostAtmospherics.hlsl's inputs,
//     classic_mode, and sun_dir / moon_dir in agent space);
//   - int _FsAmbientOnly: 1 outputs amblit only (Firestorm's irradiance pass, when the reflection probes render:
//     LLReflectionMapManager::updateUniforms() sets refParams.x = 0 there, so every probe tap returns amblit).
// Output: float4(irradiance * GetCurrentExposureMultiplier(), 1); 0 for sky (far plane) pixels.
//
// This file is derived from the Firestorm viewer's shaders and is licensed under the GNU Lesser General Public
// License, version 2.1 (LICENSE.txt).
Shader "Hidden/Firestorm/ProbeAmbient"
{
    SubShader
    {
        Tags { "FirestormProgram" = "Probe Ambient" }

        Pass
        {
            Name "ProbeAmbient"
            Cull Off
            ZWrite Off
            ZTest Always
            Blend Off

            HLSLPROGRAM
            #pragma target 4.5
            #pragma vertex Vert
            #pragma fragment frag

            #include "Packages/com.unity.render-pipelines.high-definition/Runtime/RenderPipeline/RenderPass/CustomPass/CustomPassCommon.hlsl"
            #include "Packages/com.unity.render-pipelines.high-definition/Runtime/Material/NormalBuffer.hlsl"
            #include "Packages/com.crystalfrost.crystalfrost-shaders/ShaderLibrary/CrystalFrostCommon.hlsl"
            #include "Packages/com.crystalfrost.crystalfrost-shaders/ShaderLibrary/CrystalFrostAtmospherics.hlsl"
            #include "Packages/com.crystalfrost.crystalfrost-shaders/ShaderLibrary/CrystalFrostReflectionProbes.hlsl"

            float4x4 _FsAgentFromWorld;
            int _FsAmbientOnly;

            // Inputs ("Deferred Soften Shader", agent space)
            float3 sun_dir;
            float3 moon_dir;

            float4 frag(Varyings varyings) : SV_Target
            {
                UNITY_SETUP_STEREO_EYE_INDEX_POST_VERTEX(varyings);

                uint2 positionSS = (uint2)varyings.positionCS.xy;
                float depth = LoadCameraDepth(positionSS);
                if (depth == UNITY_RAW_FAR_CLIP_VALUE)
                {
                    // sky: no opaque surface
                    return float4(0, 0, 0, 1);
                }
                PositionInputs posInput = GetPositionInput(varyings.positionCS.xy, _ScreenSize.zw, depth, UNITY_MATRIX_I_VP, UNITY_MATRIX_V);
                NormalData normalData;
                DecodeFromNormalBuffer(positionSS, normalData);

                // the library's eye space (_FsProbeModelview), as Firestorm's deferred passes see the pixel
                float3 agentPos = mul(_FsAgentFromWorld, float4(posInput.positionWS, 1.0)).xyz;
                float3 pos = mul(_FsProbeModelview, float4(agentPos, 1.0)).xyz;
                float3 agentNormal = normalize(mul((float3x3)_FsAgentFromWorld, normalData.normalWS));
                float3 norm = normalize(mul((float3x3)_FsProbeModelview, agentNormal));

                float3 light_dir = (sun_up_factor == 1) ? mul((float3x3)_FsProbeModelview, sun_dir)
                                                        : mul((float3x3)_FsProbeModelview, moon_dir);

                float3 sunlit;
                float3 amblit;
                float3 additive;
                float3 atten;

                calcAtmosphericVarsLinear(pos.xyz, norm, light_dir, sunlit, amblit, additive, atten);

                float3 amblit_linear = amblit;

                // sampleReflectionProbes(irradiance, radiance, tc, pos.xyz, gb.normal, gloss, false, amblit_linear)
                float3 ambenv = amblit_linear;
                if (_FsAmbientOnly == 0)
                {
                    preProbeSample(pos.xyz);

                    // doProbeSample()
                    ambenv = amblit_linear;

                    if (classic_mode < 0.5)     // classic_mode == 0
                        ambenv = sampleProbeAmbient(pos.xyz, norm, amblit_linear);
                }

                return float4(max(ambenv, 0.0) * GetCurrentExposureMultiplier(), 1.0);
            }
            ENDHLSL
        }
    }
}
