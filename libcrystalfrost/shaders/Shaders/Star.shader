// HLSL port of Firestorm's stars: class1/deferred/starsV.glsl and starsF.glsl. Output: the G-buffer's emissive
// colour (HAS_EMISSIVE), additive.
//
// This file is derived from the Firestorm viewer's shaders and is licensed under the GNU Lesser General Public
// License, version 2.1 (LICENSE.txt).
Shader "Hidden/Firestorm/Star"
{
    SubShader
    {
        Tags { "FirestormProgram" = "Deferred Star Program" }

        Pass
        {
            // LLDrawPoolWLSky::renderStarsDeferred(): LLGLSPipelineBlendSkyBox(true, false), BT_ADD_WITH_ALPHA.
            // starsV.glsl smashes them to the far clip plane: behind the sun and moon (README).
            Cull Off
            ZWrite Off
            ZTest LEqual
            Blend SrcAlpha One

            HLSLPROGRAM
            #pragma target 4.5
            #pragma vertex vert
            #pragma fragment frag

            #include "Packages/com.crystalfrost.crystalfrost-shaders/ShaderLibrary/CrystalFrostCommon.hlsl"

            // the bloom textures, on texture units 0 and 1 (gGL.getTexUnit(n)->bind() in renderStarsDeferred())
            Texture2D unit0;
            float  blend_factor;
            float  custom_alpha;
            float  time;

            struct Varyings
            {
                float4 positionCS     : SV_POSITION;
                float4 vertex_color   : COLOR;
                float2 vary_texcoord0 : TEXCOORD0;
                float2 screenpos      : TEXCOORD1;
            };

            // starsV.glsl
            Varyings vert(CfSkyVertex input)
            {
                Varyings output;
                //transform vertex
                // smash to far clip plane to
                // avoid rendering on top of moon (do NOT write to gl_FragDepth, it is slow)
                output.positionCS = CfSkyPosition(input.position, 0.0);

                float t = cf_mod(time, 1.25f);
                output.screenpos = input.position.xy * float2(t, t);
                output.vary_texcoord0 = input.texcoord0;   // texture_matrix0 is the identity
                output.vertex_color = input.color;
                return output;
            }

            float twinkle(float2 screenpos)
            {
                float d = frac(screenpos.x + screenpos.y);
                return abs(d);
            }

            // starsF.glsl
            float4 frag(Varyings input) : SV_Target
            {
                // camera above water: class1\deferred\starsF.glsl
                // camera below water: class1\environment\starsF.glsl
                float4 col_a = unit0.Sample(cf_trilinear_repeat_sampler, input.vary_texcoord0.xy);
                float4 col_b = unit0.Sample(cf_trilinear_repeat_sampler, input.vary_texcoord0.xy);
                float4 col = lerp(col_b, col_a, blend_factor);
                col.rgb *= input.vertex_color.rgb;

                float factor = smoothstep(0.0f, 0.9f, custom_alpha);

                col.a = (col.a * factor) * 32.0f;
                col.a *= twinkle(input.screenpos);

                // frag_data[3] (HAS_EMISSIVE)
                return col;
            }
            ENDHLSL
        }
    }
}
