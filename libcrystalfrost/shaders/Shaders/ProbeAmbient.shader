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

            float3 sun_dir;
            float3 moon_dir;

            float4 frag(Varyings varyings) : SV_Target
            {
                UNITY_SETUP_STEREO_EYE_INDEX_POST_VERTEX(varyings);

                uint2 positionSS = (uint2)varyings.positionCS.xy;
                float depth = LoadCameraDepth(positionSS);
                if (depth == UNITY_RAW_FAR_CLIP_VALUE)
                {
                    return float4(0, 0, 0, 1);
                }
                PositionInputs posInput = GetPositionInput(varyings.positionCS.xy, _ScreenSize.zw, depth, UNITY_MATRIX_I_VP, UNITY_MATRIX_V);
                NormalData normalData;
                DecodeFromNormalBuffer(positionSS, normalData);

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

                float3 ambenv = amblit_linear;
                if (_FsAmbientOnly == 0)
                {
                    preProbeSample(pos.xyz);

                    ambenv = amblit_linear;

                    if (classic_mode < 0.5)
                        ambenv = sampleProbeAmbient(pos.xyz, norm, amblit_linear);
                }

                return float4(max(ambenv, 0.0) * GetCurrentExposureMultiplier(), 1.0);
            }
            ENDHLSL
        }
    }
}
