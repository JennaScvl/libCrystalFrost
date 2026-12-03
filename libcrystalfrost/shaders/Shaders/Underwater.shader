// This file is derived from the Firestorm viewer's shaders and is licensed under the GNU Lesser General Public
// License, version 2.1 (LICENSE.txt).
Shader "Hidden/Firestorm/Underwater"
{
    SubShader
    {
        Tags { "FirestormProgram" = "Underwater Shader" }

        Pass
        {
            Name "Underwater"
            Cull Off
            ZWrite On
            ZTest LEqual
            Blend Off

            HLSLPROGRAM
            #pragma target 4.5
            #pragma vertex CfWaterVert
            #pragma fragment frag

            #pragma multi_compile_local _ TRANSPARENT_WATER

            #include "Packages/com.unity.render-pipelines.high-definition/Runtime/RenderPipeline/RenderPass/CustomPass/CustomPassCommon.hlsl"
            #include "Packages/com.crystalfrost.crystalfrost-shaders/ShaderLibrary/CrystalFrostCommon.hlsl"
            #include "Packages/com.crystalfrost.crystalfrost-shaders/ShaderLibrary/CrystalFrostWater.hlsl"

            Texture2D bumpMap;
            SamplerState samplerbumpMap;

#if defined(TRANSPARENT_WATER)
            Texture2D screenTex;
#endif

            float  refScale;
            float3 waterFogColorLinear;

            float4 frag(CfWaterVaryings input) : SV_Target
            {
                float2 screen_tc = CfScreenTc(input.positionCS);
                float water_mask = 1.0;

                float4 color;

                //get detail normals
                float3 wave1 = bumpMap.Sample(samplerbumpMap, float2(input.refCoord.w, input.view.w)).xyz*2.0-1.0;
                float3 wave2 = bumpMap.Sample(samplerbumpMap, input.littleWave.xy).xyz*2.0-1.0;
                float3 wave3 = bumpMap.Sample(samplerbumpMap, input.littleWave.zw).xyz*2.0-1.0;
                float3 wavef = normalize(wave1+wave2+wave3);

                //figure out distortion vector (ripply)
                float2 distort = screen_tc;
                distort = lerp(distort, distort+wavef.xy*refScale, water_mask);

#if defined(TRANSPARENT_WATER)
                float4 fb = CfSampleScreen(screenTex, distort);
#else
                float4 fb = float4(waterFogColorLinear, 0.0);
#endif

                fb = applyWaterFogViewLinearNoClip(input.vary_position, fb);

                return max(fb, float4(0, 0, 0, 0));
            }
            ENDHLSL
        }
    }
}
