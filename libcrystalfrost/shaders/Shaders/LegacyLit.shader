// HLSL port of Firestorm's legacy (Blinn-Phong) object shading, as an HDRP forward-only shader for the renderer's
// object faces without a PBR material:
//
//   class3/deferred/materialF.glsl      the face's G-buffer values (opaque, mask, emissive) and its forward lighting
//                                       (blend); bumpV.glsl / materialV.glsl's inputs
//   class3/deferred/softenLightF.glsl   the deferred lighting of those values (legacy branch)
//   class1/deferred/diffuseIndexedF.glsl  texture batching (16 diffuse maps per draw)
//
// See ShaderLibrary/CrystalFrostLegacy.hlsl (the lighting, on HDRP's light loop), CrystalFrostLegacyData.hlsl (the
// surface) and CrystalFrostLegacyInput.hlsl (the renderer's inputs). Alpha modes: opaque, mask (_ALPHATEST_ON),
// blend (_SURFACE_TYPE_TRANSPARENT, with _ALPHATEST_ON as the discard threshold), emissive (_CFEmissiveMask). The
// renderer sets HDRP's surface properties (stencils, blend factors, queue) itself, as its template materials hold them.
//
// This file is derived from the Firestorm viewer's shaders and is licensed under the GNU Lesser General Public
// License, version 2.1 (LICENSE.txt).
Shader "Hidden/Firestorm/LegacyLit"
{
    Properties
    {
        _CFColor("Colour", Color) = (1, 1, 1, 1)
        _CFEmissive("Glow", Vector) = (0, 0, 0, 0)
        _CFSpecular("Specular colour, environment", Vector) = (1, 1, 1, 0)
        _CFGlossiness("Glossiness", Float) = 0
        _CFAlphaCutoff("Alpha cutoff", Float) = 0.5
        _CFEmissiveMask("Emissive mask", Float) = 0
        _CFUVDiffuse("Diffuse transform", Vector) = (1, 0, 0, 1)
        _CFUVNormal("Normal transform", Vector) = (1, 0, 0, 1)
        _CFUVSpecular("Specular transform", Vector) = (1, 0, 0, 1)
        _CFUVOffset0("Diffuse / normal offsets", Vector) = (0.5, 0.5, 0.5, 0.5)
        _CFUVOffset1("Specular offset", Vector) = (0.5, 0.5, 0, 0)
        _CFBatched("Batched", Float) = 0
        _CFIndexed("Indexed", Float) = 0
        _CFNormalMapOn("Normal map", Float) = 0
        _CFSpecularMapOn("Specular map", Float) = 0

        _CFDiffuseMap("Diffuse map", 2D) = "white" {}
        _CFNormalMap("Normal map", 2D) = "bump" {}
        _CFSpecularMap("Specular map", 2D) = "white" {}
        [NoScaleOffset] _CFDiffuseMap1("Diffuse map 1", 2D) = "white" {}
        [NoScaleOffset] _CFDiffuseMap2("Diffuse map 2", 2D) = "white" {}
        [NoScaleOffset] _CFDiffuseMap3("Diffuse map 3", 2D) = "white" {}
        [NoScaleOffset] _CFDiffuseMap4("Diffuse map 4", 2D) = "white" {}
        [NoScaleOffset] _CFDiffuseMap5("Diffuse map 5", 2D) = "white" {}
        [NoScaleOffset] _CFDiffuseMap6("Diffuse map 6", 2D) = "white" {}
        [NoScaleOffset] _CFDiffuseMap7("Diffuse map 7", 2D) = "white" {}
        [NoScaleOffset] _CFDiffuseMap8("Diffuse map 8", 2D) = "white" {}
        [NoScaleOffset] _CFDiffuseMap9("Diffuse map 9", 2D) = "white" {}
        [NoScaleOffset] _CFDiffuseMap10("Diffuse map 10", 2D) = "white" {}
        [NoScaleOffset] _CFDiffuseMap11("Diffuse map 11", 2D) = "white" {}
        [NoScaleOffset] _CFDiffuseMap12("Diffuse map 12", 2D) = "white" {}
        [NoScaleOffset] _CFDiffuseMap13("Diffuse map 13", 2D) = "white" {}
        [NoScaleOffset] _CFDiffuseMap14("Diffuse map 14", 2D) = "white" {}
        [NoScaleOffset] _CFDiffuseMap15("Diffuse map 15", 2D) = "white" {}

        // HDRP's surface state (the renderer copies its template materials' values)
        [HideInInspector] _AlphaCutoff("_AlphaCutoff", Float) = 0.5
        [HideInInspector] _AlphaCutoffEnable("_AlphaCutoffEnable", Float) = 0
        [HideInInspector] _StencilRef("_StencilRef", Int) = 0
        [HideInInspector] _StencilWriteMask("_StencilWriteMask", Int) = 6
        [HideInInspector] _StencilRefDepth("_StencilRefDepth", Int) = 8
        [HideInInspector] _StencilWriteMaskDepth("_StencilWriteMaskDepth", Int) = 9
        [HideInInspector] _StencilRefMV("_StencilRefMV", Int) = 40
        [HideInInspector] _StencilWriteMaskMV("_StencilWriteMaskMV", Int) = 41
        [HideInInspector] _SurfaceType("_SurfaceType", Float) = 0
        [HideInInspector] _BlendMode("_BlendMode", Float) = 0
        [HideInInspector] _SrcBlend("_SrcBlend", Float) = 1
        [HideInInspector] _DstBlend("_DstBlend", Float) = 0
        [HideInInspector] _AlphaSrcBlend("_AlphaSrcBlend", Float) = 1
        [HideInInspector] _AlphaDstBlend("_AlphaDstBlend", Float) = 0
        [HideInInspector] _ZWrite("_ZWrite", Float) = 1
        [HideInInspector] _TransparentZWrite("_TransparentZWrite", Float) = 0
        [HideInInspector] _CullMode("_CullMode", Float) = 2
        [HideInInspector] _CullModeForward("_CullModeForward", Float) = 2
        [HideInInspector] _ZTestDepthEqualForOpaque("_ZTestDepthEqualForOpaque", Int) = 3
        [HideInInspector] _ColorMaskTransparentVelOne("_ColorMaskTransparentVelOne", Int) = 0
        [HideInInspector] _ColorMaskTransparentVelTwo("_ColorMaskTransparentVelTwo", Int) = 0
        [HideInInspector] _TransparentSortPriority("_TransparentSortPriority", Float) = 0
        [HideInInspector] _EnableBlendModePreserveSpecularLighting("_EnableBlendModePreserveSpecularLighting", Float) = 0
        [HideInInspector] _ReceivesSSR("_ReceivesSSR", Float) = 1
        [HideInInspector] _ReceivesSSRTransparent("_ReceivesSSRTransparent", Float) = 0
        [HideInInspector] _RayTracing("_RayTracing", Float) = 0
    }

    HLSLINCLUDE

    #pragma target 4.5

    // Keywords stay multi_compile: the shader ships in an AssetBundle without materials to keep variants for
    #pragma multi_compile_local _ _ALPHATEST_ON
    #pragma multi_compile_local _ _SURFACE_TYPE_TRANSPARENT

    #if defined(_SURFACE_TYPE_TRANSPARENT)
        #define _DISABLE_SSR                 // Firestorm's alpha faces take the probes only
        #define _ENABLE_FOG_ON_TRANSPARENT
    #endif
    #define _DISABLE_SSR_TRANSPARENT
    #define _DISABLE_DECALS

    #define SUPPORT_GLOBAL_MIP_BIAS
    #define HAVE_RECURSIVE_RENDERING

    #include "Packages/com.unity.render-pipelines.core/ShaderLibrary/Common.hlsl"
    #include "Packages/com.unity.render-pipelines.high-definition/Runtime/ShaderLibrary/ShaderVariables.hlsl"
    #include "Packages/com.unity.render-pipelines.high-definition/Runtime/RenderPipeline/ShaderPass/FragInputs.hlsl"
    #include "Packages/com.unity.render-pipelines.high-definition/Runtime/RenderPipeline/ShaderPass/ShaderPass.cs.hlsl"

    #include "Packages/com.crystalfrost.crystalfrost-shaders/ShaderLibrary/CrystalFrostLegacyInput.hlsl"

    ENDHLSL

    SubShader
    {
        Tags { "RenderPipeline" = "HDRenderPipeline" "RenderType" = "HDLitShader" "FirestormProgram" = "Material Shader" }

        Pass
        {
            Name "ShadowCaster"
            Tags { "LightMode" = "ShadowCaster" }

            Cull [_CullMode]
            ZWrite On
            ZTest LEqual
            ColorMask 0

            HLSLPROGRAM
            #pragma only_renderers d3d11 playstation xboxone xboxseries vulkan metal switch switch2
            #pragma multi_compile_instancing
            #pragma instancing_options renderinglayer
            #pragma multi_compile _ DOTS_INSTANCING_ON

            #define SHADERPASS SHADERPASS_SHADOWS
            #include "Packages/com.unity.render-pipelines.high-definition/Runtime/Material/Material.hlsl"
            #include "Packages/com.crystalfrost.crystalfrost-shaders/ShaderLibrary/CrystalFrostLegacy.hlsl"
            #include "Packages/com.crystalfrost.crystalfrost-shaders/ShaderLibrary/CrystalFrostLegacySharePass.hlsl"
            #include "Packages/com.crystalfrost.crystalfrost-shaders/ShaderLibrary/CrystalFrostLegacyData.hlsl"
            #include "Packages/com.unity.render-pipelines.high-definition/Runtime/RenderPipeline/ShaderPass/ShaderPassDepthOnly.hlsl"

            #pragma vertex Vert
            #pragma fragment Frag
            ENDHLSL
        }

        Pass
        {
            Name "DepthForwardOnly"
            Tags { "LightMode" = "DepthForwardOnly" }

            Cull [_CullMode]
            AlphaToMask [_AlphaCutoffEnable]
            ZWrite On

            Stencil
            {
                WriteMask [_StencilWriteMaskDepth]
                Ref [_StencilRefDepth]
                Comp Always
                Pass Replace
            }

            HLSLPROGRAM
            #pragma only_renderers d3d11 playstation xboxone xboxseries vulkan metal switch switch2
            #pragma multi_compile_instancing
            #pragma instancing_options renderinglayer
            #pragma multi_compile _ DOTS_INSTANCING_ON

            #define WRITE_NORMAL_BUFFER
            #pragma multi_compile_fragment _ WRITE_MSAA_DEPTH
            #pragma multi_compile _ WRITE_RENDERING_LAYER

            #define SHADERPASS SHADERPASS_DEPTH_ONLY
            #include "Packages/com.unity.render-pipelines.high-definition/Runtime/Material/Material.hlsl"
            #include "Packages/com.crystalfrost.crystalfrost-shaders/ShaderLibrary/CrystalFrostLegacy.hlsl"
            #include "Packages/com.crystalfrost.crystalfrost-shaders/ShaderLibrary/CrystalFrostLegacySharePass.hlsl"
            #include "Packages/com.crystalfrost.crystalfrost-shaders/ShaderLibrary/CrystalFrostLegacyData.hlsl"
            #include "Packages/com.unity.render-pipelines.high-definition/Runtime/RenderPipeline/ShaderPass/ShaderPassDepthOnly.hlsl"

            #pragma vertex Vert
            #pragma fragment Frag
            ENDHLSL
        }

        Pass
        {
            Name "MotionVectors"
            Tags { "LightMode" = "MotionVectors" }

            Stencil
            {
                WriteMask [_StencilWriteMaskMV]
                Ref [_StencilRefMV]
                Comp Always
                Pass Replace
            }

            Cull [_CullMode]
            AlphaToMask [_AlphaCutoffEnable]
            ZWrite On

            HLSLPROGRAM
            #pragma only_renderers d3d11 playstation xboxone xboxseries vulkan metal switch switch2
            #pragma multi_compile_instancing
            #pragma instancing_options renderinglayer
            #pragma multi_compile _ DOTS_INSTANCING_ON

            #define WRITE_NORMAL_BUFFER
            #pragma multi_compile_fragment _ WRITE_MSAA_DEPTH

            #define SHADERPASS SHADERPASS_MOTION_VECTORS
            #include "Packages/com.unity.render-pipelines.high-definition/Runtime/Material/Material.hlsl"
            #include "Packages/com.crystalfrost.crystalfrost-shaders/ShaderLibrary/CrystalFrostLegacy.hlsl"
            #include "Packages/com.crystalfrost.crystalfrost-shaders/ShaderLibrary/CrystalFrostLegacySharePass.hlsl"
            #include "Packages/com.crystalfrost.crystalfrost-shaders/ShaderLibrary/CrystalFrostLegacyData.hlsl"
            #include "Packages/com.unity.render-pipelines.high-definition/Runtime/RenderPipeline/ShaderPass/ShaderPassMotionVectors.hlsl"

            #pragma vertex Vert
            #pragma fragment Frag
            ENDHLSL
        }

        Pass
        {
            Name "ForwardOnly"
            Tags { "LightMode" = "ForwardOnly" }

            Stencil
            {
                WriteMask [_StencilWriteMask]
                Ref [_StencilRef]
                Comp Always
                Pass Replace
            }

            Blend [_SrcBlend] [_DstBlend], [_AlphaSrcBlend] [_AlphaDstBlend]
            Blend 1 One OneMinusSrcAlpha // target 1 alpha blend required for VT feedback
            ZTest [_ZTestDepthEqualForOpaque]
            ZWrite [_ZWrite]
            Cull [_CullModeForward]
            ColorMask [_ColorMaskTransparentVelOne] 1
            ColorMask [_ColorMaskTransparentVelTwo] 2

            HLSLPROGRAM
            #pragma only_renderers d3d11 playstation xboxone xboxseries vulkan metal switch switch2
            #pragma multi_compile_instancing
            #pragma instancing_options renderinglayer
            #pragma multi_compile _ DOTS_INSTANCING_ON

            #pragma multi_compile_fragment SCREEN_SPACE_SHADOWS_OFF SCREEN_SPACE_SHADOWS_ON
            #pragma multi_compile_fragment PUNCTUAL_SHADOW_LOW PUNCTUAL_SHADOW_MEDIUM PUNCTUAL_SHADOW_HIGH
            #pragma multi_compile_fragment DIRECTIONAL_SHADOW_LOW DIRECTIONAL_SHADOW_MEDIUM DIRECTIONAL_SHADOW_HIGH
            #pragma multi_compile_fragment USE_FPTL_LIGHTLIST USE_CLUSTERED_LIGHTLIST
            #define AREA_SHADOW_MEDIUM   // no area lights (HDRP still needs a filter defined)

            #define SHADERPASS SHADERPASS_FORWARD
            #if !defined(_SURFACE_TYPE_TRANSPARENT)
                #define SHADERPASS_FORWARD_BYPASS_ALPHA_TEST
            #endif
            #include "Packages/com.unity.render-pipelines.high-definition/Runtime/Lighting/Lighting.hlsl"
            #include "Packages/com.unity.render-pipelines.high-definition/Runtime/Material/Material.hlsl"

            #define HAS_LIGHTLOOP

            #include "Packages/com.unity.render-pipelines.high-definition/Runtime/Lighting/LightLoop/LightLoopDef.hlsl"
            #include "Packages/com.crystalfrost.crystalfrost-shaders/ShaderLibrary/CrystalFrostLegacy.hlsl"
            #include "Packages/com.unity.render-pipelines.high-definition/Runtime/Lighting/LightLoop/LightLoop.hlsl"

            #include "Packages/com.crystalfrost.crystalfrost-shaders/ShaderLibrary/CrystalFrostLegacySharePass.hlsl"
            #include "Packages/com.crystalfrost.crystalfrost-shaders/ShaderLibrary/CrystalFrostLegacyData.hlsl"
            #include_with_pragmas "Packages/com.unity.render-pipelines.high-definition/Runtime/RenderPipeline/ShaderPass/ShaderPassForward.hlsl"

            #pragma vertex Vert
            #pragma fragment Frag
            ENDHLSL
        }

        Pass
        {
            Name "RayTracingPrepass"
            Tags { "LightMode" = "RayTracingPrepass" }

            Cull [_CullMode]
            ZWrite On
            ZTest LEqual

            HLSLPROGRAM
            #pragma only_renderers d3d11 playstation xboxone xboxseries vulkan metal switch switch2

            #define SHADERPASS SHADERPASS_CONSTANT
            #include "Packages/com.unity.render-pipelines.high-definition/Runtime/Material/Material.hlsl"
            #include "Packages/com.crystalfrost.crystalfrost-shaders/ShaderLibrary/CrystalFrostLegacy.hlsl"
            #include "Packages/com.crystalfrost.crystalfrost-shaders/ShaderLibrary/CrystalFrostLegacySharePass.hlsl"
            #include "Packages/com.crystalfrost.crystalfrost-shaders/ShaderLibrary/CrystalFrostLegacyData.hlsl"
            #include "Packages/com.unity.render-pipelines.high-definition/Runtime/RenderPipeline/ShaderPass/ShaderPassConstant.hlsl"

            #pragma vertex Vert
            #pragma fragment Frag
            ENDHLSL
        }
    }

    SubShader
    {
        Tags { "RenderPipeline" = "HDRenderPipeline" }

        Pass
        {
            Name "IndirectDXR"
            Tags { "LightMode" = "IndirectDXR" }

            HLSLPROGRAM
            #pragma only_renderers d3d11 xboxseries ps5 switch2
            #pragma raytracing surface_shader

            #define SHADERPASS SHADERPASS_RAYTRACING_INDIRECT
            #pragma multi_compile _ MULTI_BOUNCE_INDIRECT
            #define SHADOW_LOW

            #include "Packages/com.unity.render-pipelines.high-definition/Runtime/RenderPipeline/Raytracing/Shaders/RaytracingMacros.hlsl"
            #include "Packages/com.unity.render-pipelines.high-definition/Runtime/RenderPipeline/Raytracing/Shaders/ShaderVariablesRaytracing.hlsl"
            #include "Packages/com.unity.render-pipelines.high-definition/Runtime/Material/Material.hlsl"
            #include "Packages/com.unity.render-pipelines.high-definition/Runtime/RenderPipeline/Raytracing/Shaders/ShaderVariablesRaytracingLightLoop.hlsl"
            #include "Packages/com.unity.render-pipelines.high-definition/Runtime/Lighting/Lighting.hlsl"

            #include "Packages/com.crystalfrost.crystalfrost-shaders/ShaderLibrary/CrystalFrostLegacySharePass.hlsl"
            #include "Packages/com.unity.render-pipelines.high-definition/Runtime/RenderPipeline/Raytracing/Shaders/RaytracingIntersection.hlsl"

            #include "Packages/com.unity.render-pipelines.high-definition/Runtime/Lighting/LightLoop/LightLoopDef.hlsl"
            #define HAS_LIGHTLOOP
            #include "Packages/com.crystalfrost.crystalfrost-shaders/ShaderLibrary/CrystalFrostLegacy.hlsl"
            #include "Packages/com.crystalfrost.crystalfrost-shaders/ShaderLibrary/CrystalFrostLegacyRayTracing.hlsl"
            #include "Packages/com.unity.render-pipelines.high-definition/Runtime/RenderPipeline/Raytracing/Shaders/RaytracingLightLoop.hlsl"
            #include "Packages/com.unity.render-pipelines.high-definition/Runtime/RenderPipeline/Raytracing/Shaders/RayTracingCommon.hlsl"
            #include "Packages/com.crystalfrost.crystalfrost-shaders/ShaderLibrary/CrystalFrostLegacyData.hlsl"
            #include "Packages/com.unity.render-pipelines.high-definition/Runtime/RenderPipeline/ShaderPass/ShaderPassRaytracingIndirect.hlsl"
            ENDHLSL
        }

        Pass
        {
            Name "ForwardDXR"
            Tags { "LightMode" = "ForwardDXR" }

            HLSLPROGRAM
            #pragma only_renderers d3d11 xboxseries ps5 switch2
            #pragma raytracing surface_shader

            #define SHADERPASS SHADERPASS_RAYTRACING_FORWARD
            #define SHADOW_LOW

            #include "Packages/com.unity.render-pipelines.high-definition/Runtime/RenderPipeline/Raytracing/Shaders/RaytracingMacros.hlsl"
            #include "Packages/com.unity.render-pipelines.high-definition/Runtime/RenderPipeline/Raytracing/Shaders/ShaderVariablesRaytracing.hlsl"
            #include "Packages/com.unity.render-pipelines.high-definition/Runtime/Material/Material.hlsl"
            #include "Packages/com.unity.render-pipelines.high-definition/Runtime/RenderPipeline/Raytracing/Shaders/ShaderVariablesRaytracingLightLoop.hlsl"
            #include "Packages/com.unity.render-pipelines.high-definition/Runtime/Lighting/Lighting.hlsl"

            #include "Packages/com.crystalfrost.crystalfrost-shaders/ShaderLibrary/CrystalFrostLegacySharePass.hlsl"
            #include "Packages/com.unity.render-pipelines.high-definition/Runtime/RenderPipeline/Raytracing/Shaders/RaytracingIntersection.hlsl"

            #include "Packages/com.unity.render-pipelines.high-definition/Runtime/Lighting/LightLoop/LightLoopDef.hlsl"
            #define HAS_LIGHTLOOP
            #include "Packages/com.crystalfrost.crystalfrost-shaders/ShaderLibrary/CrystalFrostLegacy.hlsl"
            #include "Packages/com.crystalfrost.crystalfrost-shaders/ShaderLibrary/CrystalFrostLegacyRayTracing.hlsl"
            #include "Packages/com.unity.render-pipelines.high-definition/Runtime/RenderPipeline/Raytracing/Shaders/RaytracingLightLoop.hlsl"
            #include "Packages/com.unity.render-pipelines.high-definition/Runtime/RenderPipeline/Raytracing/Shaders/RayTracingCommon.hlsl"
            #include "Packages/com.crystalfrost.crystalfrost-shaders/ShaderLibrary/CrystalFrostLegacyData.hlsl"
            #include "Packages/com.unity.render-pipelines.high-definition/Runtime/RenderPipeline/ShaderPass/ShaderPassRaytracingForward.hlsl"
            ENDHLSL
        }

        Pass
        {
            Name "GBufferDXR"
            Tags { "LightMode" = "GBufferDXR" }

            HLSLPROGRAM
            #pragma only_renderers d3d11 xboxseries ps5 switch2
            #pragma raytracing surface_shader

            #pragma multi_compile _ MINIMAL_GBUFFER

            #define SHADERPASS SHADERPASS_RAYTRACING_GBUFFER

            #include "Packages/com.unity.render-pipelines.high-definition/Runtime/RenderPipeline/Raytracing/Shaders/RaytracingMacros.hlsl"
            #include "Packages/com.unity.render-pipelines.high-definition/Runtime/RenderPipeline/Raytracing/Shaders/ShaderVariablesRaytracing.hlsl"
            #include "Packages/com.unity.render-pipelines.high-definition/Runtime/Material/Material.hlsl"
            #include "Packages/com.unity.render-pipelines.high-definition/Runtime/RenderPipeline/Raytracing/Shaders/ShaderVariablesRaytracingLightLoop.hlsl"

            #include "Packages/com.crystalfrost.crystalfrost-shaders/ShaderLibrary/CrystalFrostLegacySharePass.hlsl"
            #include "Packages/com.unity.render-pipelines.high-definition/Runtime/RenderPipeline/Raytracing/Shaders/Deferred/RaytracingIntersectonGBuffer.hlsl"
            #include "Packages/com.crystalfrost.crystalfrost-shaders/ShaderLibrary/CrystalFrostLegacy.hlsl"
            #include "Packages/com.unity.render-pipelines.high-definition/Runtime/Material/StandardLit/StandardLit.hlsl"
            #include "Packages/com.unity.render-pipelines.high-definition/Runtime/RenderPipeline/Raytracing/Shaders/RayTracingCommon.hlsl"
            #include "Packages/com.crystalfrost.crystalfrost-shaders/ShaderLibrary/CrystalFrostLegacyData.hlsl"
            #include "Packages/com.crystalfrost.crystalfrost-shaders/ShaderLibrary/CrystalFrostLegacyRayTracing.hlsl"
            #include "Packages/com.unity.render-pipelines.high-definition/Runtime/RenderPipeline/ShaderPass/ShaderPassRaytracingGBuffer.hlsl"
            ENDHLSL
        }

        Pass
        {
            Name "VisibilityDXR"
            Tags { "LightMode" = "VisibilityDXR" }

            HLSLPROGRAM
            #pragma only_renderers d3d11 xboxseries ps5 switch2
            #pragma raytracing surface_shader

            #define SHADERPASS SHADERPASS_RAYTRACING_VISIBILITY
            #pragma multi_compile _ TRANSPARENT_COLOR_SHADOW

            #include "Packages/com.unity.render-pipelines.high-definition/Runtime/RenderPipeline/Raytracing/Shaders/RaytracingMacros.hlsl"
            #include "Packages/com.unity.render-pipelines.high-definition/Runtime/RenderPipeline/Raytracing/Shaders/ShaderVariablesRaytracing.hlsl"
            #include "Packages/com.unity.render-pipelines.high-definition/Runtime/Material/Material.hlsl"
            #include "Packages/com.crystalfrost.crystalfrost-shaders/ShaderLibrary/CrystalFrostLegacySharePass.hlsl"
            #include "Packages/com.unity.render-pipelines.high-definition/Runtime/RenderPipeline/Raytracing/Shaders/RaytracingIntersection.hlsl"

            #include "Packages/com.crystalfrost.crystalfrost-shaders/ShaderLibrary/CrystalFrostLegacy.hlsl"

            #include "Packages/com.unity.render-pipelines.high-definition/Runtime/RenderPipeline/Raytracing/Shaders/RayTracingCommon.hlsl"
            #include "Packages/com.crystalfrost.crystalfrost-shaders/ShaderLibrary/CrystalFrostLegacyData.hlsl"
            #include "Packages/com.unity.render-pipelines.high-definition/Runtime/RenderPipeline/ShaderPass/ShaderPassRaytracingVisibility.hlsl"
            ENDHLSL
        }

        Pass
        {
            Name "DebugDXR"
            Tags { "LightMode" = "DebugDXR" }

            HLSLPROGRAM
            #pragma only_renderers d3d11 xboxseries ps5 switch2
            #pragma raytracing surface_shader

            #define SHADERPASS SHADERPASS_RAYTRACING_DEBUG

            #include "Packages/com.unity.render-pipelines.high-definition/Runtime/RenderPipeline/Raytracing/Shaders/RaytracingMacros.hlsl"
            #include "Packages/com.unity.render-pipelines.high-definition/Runtime/RenderPipeline/Raytracing/Shaders/ShaderVariablesRaytracing.hlsl"
            #include "Packages/com.unity.render-pipelines.high-definition/Runtime/Material/Material.hlsl"
            #include "Packages/com.unity.render-pipelines.high-definition/Runtime/RenderPipeline/Raytracing/Shaders/RaytracingIntersection.hlsl"

            #include "Packages/com.unity.render-pipelines.high-definition/Runtime/RenderPipeline/Raytracing/Shaders/RayTracingCommon.hlsl"
            #include "Packages/com.unity.render-pipelines.high-definition/Runtime/RenderPipeline/ShaderPass/ShaderPassRayTracingDebug.hlsl"
            ENDHLSL
        }
    }

    FallBack "Hidden/HDRP/FallbackError"
}
