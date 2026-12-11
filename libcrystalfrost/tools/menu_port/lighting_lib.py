"""Records Firestorm's post-lighting passes (haze, luminance, exposure, tonemap) and the deferred sun light in
client/cf_sky_draw.cpp, and extends the public sky frame (light_color, camera_origin)."""
LIB = "M:/Projects/libCrystalFrost/libcrystalfrost/"

p = LIB + "client/cf_sky_draw.cpp"
s = open(p, encoding="utf-8").read()


def rep(a, b):
    global s
    if b in s:
        return
    assert s.count(a) == 1, a[:80]
    s = s.replace(a, b)


rep("""        LLVector3 lightDir;
        LLVector3 sunDir;""", """        LLVector3 lightDir;
        LLColor3 lightColor;
        LLVector3 cameraOrigin;
        LLVector3 sunDir;""")
rep("""static LLGLSLShader sUnderWaterProgram;
""", """static LLGLSLShader sUnderWaterProgram;
// The post-lighting passes (pipeline.cpp doAtmospherics(), generateLuminance(), generateExposure(), tonemap())
static LLGLSLShader sHazeProgram;
static LLGLSLShader sLuminanceProgram;
static LLGLSLShader sExposureProgram;
static LLGLSLShader sTonemapProgram;
""")
rep("""        sUnderWaterProgram.mShaderGroup = LLGLSLShader::SG_WATER;
""", """        sUnderWaterProgram.mShaderGroup = LLGLSLShader::SG_WATER;
        sHazeProgram.mName = "Haze Shader";
        sLuminanceProgram.mName = "Luminance";
        sExposureProgram.mName = "Exposure";
        sTonemapProgram.mName = "Deferred Tonemap Post Process";
""")
rep("""namespace cf::sky_draw
{
    bool recording()""", """namespace
{
    F32 uniformValue(LLGLSLShader* program, const char* name, S32 index = 0, F32 fallback = 0.f)
    {
        auto it = sPrograms[program].uniforms.find(name);
        return (it != sPrograms[program].uniforms.end() && index < it->second.count) ? it->second.v[index] : fallback;
    }

    LLColor3 uniformColor(LLGLSLShader* program, const char* name)
    {
        return LLColor3(uniformValue(program, name, 0), uniformValue(program, name, 1), uniformValue(program, name, 2));
    }

    // class1/environment/srgbF.glsl srgb_to_linear()
    F32 srgbToLinear(F32 cs)
    {
        return cs <= 0.04045f ? cs / 12.92f : powf((cs + 0.055f) / 1.055f, 2.4f);
    }

    // The sun or moon light the deferred lighting gives opaque surfaces, from the deferred lighting program's
    // environment uniforms: atmosphericsFuncs.glsl calcAtmosphericVars() (sunlit does not depend on the position),
    // calcAtmosphericVarsLinear() and softenLightF.glsl (classic mode)
    LLColor3 deferredSunlit(LLGLSLShader* soften)
    {
        const bool sun_up = uniformValue(soften, "sun_up_factor") == 1.f;
        LLColor3 sunlight = sun_up ? uniformColor(soften, "sunlight_color") : uniformColor(soften, "moonlight_color");
        const LLColor3 blue_density = uniformColor(soften, "blue_density");
        const F32 haze_density = uniformValue(soften, "haze_density");
        const F32 density_multiplier = uniformValue(soften, "density_multiplier");
        const F32 max_y = uniformValue(soften, "max_y");
        const F32 lightnorm_y = uniformValue(soften, "lightnorm", 1);
        const S32 classic_mode = (S32)uniformValue(soften, "classic_mode");

        // sunlight attenuation effect (hue and brightness) due to atmosphere
        LLColor3 sunlit;
        const F32 above_horizon_factor = 1.f / llmax(1e-6f, lightnorm_y);
        for (S32 i = 0; i < 3; ++i)
        {
            const F32 light_atten = (blue_density.mV[i] + haze_density * 0.25f) * (density_multiplier * max_y);
            sunlit.mV[i] = sunlight.mV[i] * expf(-light_atten * above_horizon_factor);
        }
        if (classic_mode < 1)
        {
            for (S32 i = 0; i < 3; ++i)
            {
                sunlit.mV[i] = srgbToLinear(sunlit.mV[i]);
            }
        }
        sunlit *= uniformValue(soften, "sky_sunlight_scale", 0, 1.f);
        if (classic_mode > 0)
        {
            sunlit *= 1.35f;
        }
        return sunlit;
    }
}

namespace cf::sky_draw
{
    bool recording()""")

POST = """
        LLEnvironment& environment = LLEnvironment::instance();

        // pipeline.cpp setupHWLights(): the sun and moon directions (agent space here; bindDeferredShader() gives the
        // programs them in eye space: the renderer applies its view)
        bool sun_up  = environment.getIsSunUp();
        bool moon_up = environment.getIsMoonUp();
        LLVector4 sun_dir(environment.getSunDirection(), 0.0f);
        LLVector4 moon_dir(environment.getMoonDirection(), 0.0f);
        // prevent underlighting from having neither lightsource facing us
        if (!sun_up && !moon_up)
        {
            sun_dir.setVec(LLVector4(0.0, 1.0, 0.0, 0.0));
            moon_dir.setVec(LLVector4(0.0, 1.0, 0.0, 0.0));
        }

        // pipeline.cpp doAtmospherics(): the haze over everything opaque
        {
            LLGLSLShader& haze_shader = sHazeProgram;
            haze_shader.bind();
            haze_shader.uniform3fv(LLShaderMgr::DEFERRED_SUN_DIR, 1, sun_dir.mV);     // bindDeferredShader()
            haze_shader.uniform3fv(LLShaderMgr::DEFERRED_MOON_DIR, 1, moon_dir.mV);
            haze_shader.uniform1i(LLShaderMgr::SUN_UP_FACTOR, environment.getIsSunUp() ? 1 : 0);
            haze_shader.uniform3fv(LLShaderMgr::LIGHTNORM, 1, environment.getClampedLightNorm().mV);
            haze_shader.uniform4fv(LLShaderMgr::WATER_WATERPLANE, 1, LLDrawPoolAlpha::sWaterPlane.mV);
            addDraw(CF_SKY_DRAW_GLOBALS);
            haze_shader.unbind();
        }

        // pipeline.cpp generateLuminance()
        {
            sLuminanceProgram.bind();
            static LLCachedControl<F32> diffuse_luminance_scale(gSavedSettings, "RenderDiffuseLuminanceScale", 1.0f);
            static LLStaticHashedString diffuse_luminance_scale_s("diffuse_luminance_scale");
            sLuminanceProgram.uniform1f(diffuse_luminance_scale_s, diffuse_luminance_scale);
            addDraw(CF_SKY_DRAW_GLOBALS);
            sLuminanceProgram.unbind();
        }

        // pipeline.cpp generateExposure() (use_history: renderFinalize() fades from the last frame's exposure)
        {
            LLGLSLShader* shader = &sExposureProgram;
            shader->bind();

            static LLStaticHashedString dt("dt");
            static LLStaticHashedString noiseVec("noiseVec");
            static LLStaticHashedString dynamic_exposure_params("dynamic_exposure_params");
            static LLStaticHashedString dynamic_exposure_params2("dynamic_exposure_params2");
            static LLCachedControl<bool> should_auto_adjust(gSavedSettings, "RenderSkyAutoAdjustLegacy", false);
            static LLCachedControl<bool> dynamic_exposure_enabled(gSavedSettings, "RenderDynamicExposureEnabled", true);
            static LLCachedControl<F32> dynamic_exposure_coefficient(gSavedSettings, "RenderDynamicExposureCoefficient", 0.175f);
            static LLCachedControl<F32> dynamic_exposure_speed_error(gSavedSettings, "RenderDynamicExposureSpeedError", 0.1f);
            static LLCachedControl<F32> dynamic_exposure_speed_target(gSavedSettings, "RenderDynamicExposureSpeedTarget", 2.f);

            LLSettingsSky::ptr_t sky = LLEnvironment::instance().getCurrentSky();

            F32 probe_ambiance = LLEnvironment::instance().getCurrentSky()->getReflectionProbeAmbiance(should_auto_adjust());

            F32 exp_min = 1.f;
            F32 exp_max = 1.f;

            static LLCachedControl<bool> use_exposure_sky_settings(gSavedSettings, "RenderUseExposureSkySettings", false);

            if (use_exposure_sky_settings)
            {
                if (dynamic_exposure_enabled)
                {
                    exp_min = sky->getHDROffset(should_auto_adjust()) - sky->getHDRMin(should_auto_adjust());
                    exp_max = sky->getHDROffset(should_auto_adjust()) + sky->getHDRMax(should_auto_adjust());
                }
                else
                {
                    exp_min = sky->getHDROffset(should_auto_adjust());
                    exp_max = sky->getHDROffset(should_auto_adjust());
                }
            }
            else if (dynamic_exposure_enabled)
            {
                if (probe_ambiance > 0.f)
                {
                    F32 hdr_scale = sqrtf(LLEnvironment::instance().getCurrentSky()->getGamma()) * 2.f;

                    if (hdr_scale > 1.f)
                    {
                        exp_min = 1.f / hdr_scale;
                        exp_max = hdr_scale;
                    }
                }
            }

            shader->uniform1f(dt, gFrameIntervalSeconds);   // libcrystalfrost: the renderer fades with its own frame time
            shader->uniform2f(noiseVec, ll_frand() * 2.0f - 1.0f, ll_frand() * 2.0f - 1.0f);
            shader->uniform4f(dynamic_exposure_params, dynamic_exposure_coefficient, exp_min, exp_max, dynamic_exposure_speed_error);
            shader->uniform4f(dynamic_exposure_params2, sky->getHDROffset(should_auto_adjust()), exp_min, exp_max, dynamic_exposure_speed_target);
            addDraw(CF_SKY_DRAW_GLOBALS);
            shader->unbind();
        }

        // pipeline.cpp tonemap(). CF-CUT(UI): the build floater's "no post" (gFloaterTools) and snapshots
        // (gSnapshotNoPost). The program variants are flags here: cf_no_post (the "No Post" programs) and
        // cf_legacy_gamma (the legacy gamma variants; with CAS sharpening on, the CAS pass applies them).
        {
            static LLCachedControl<bool> should_auto_adjust(gSavedSettings, "RenderSkyAutoAdjustLegacy", false);

            LLSettingsSky::ptr_t psky = LLEnvironment::instance().getCurrentSky();

            bool no_post = psky->getReflectionProbeAmbiance(should_auto_adjust) == 0.f;
            bool legacy_gamma = psky->getReflectionProbeAmbiance(should_auto_adjust) == 0.f;
            LLGLSLShader* shader = &sTonemapProgram;

            shader->bind();

            static LLCachedControl<F32> exposure(gSavedSettings, "RenderExposure", 1.f);

            F32 e = llclamp(exposure(), 0.5f, 4.f);

            static LLStaticHashedString s_exposure("exposure");
            static LLStaticHashedString tonemap_mix("tonemap_mix");
            static LLStaticHashedString tonemap_type("tonemap_type");
            static LLStaticHashedString cf_no_post("cf_no_post");
            static LLStaticHashedString cf_legacy_gamma("cf_legacy_gamma");

            shader->uniform1f(s_exposure, e);

            static LLCachedControl<U32> tonemap_type_setting(gSavedSettings, "RenderTonemapType", 0U);
            shader->uniform1i(tonemap_type, tonemap_type_setting);
            shader->uniform1f(tonemap_mix, psky->getTonemapMix(should_auto_adjust()));
            shader->uniform1i(cf_no_post, no_post ? 1 : 0);
            shader->uniform1i(cf_legacy_gamma, legacy_gamma ? 1 : 0);
            addDraw(CF_SKY_DRAW_GLOBALS);
            shader->unbind();
        }

        // softenLightF.glsl: the sun or moon light on opaque surfaces (light_dir = sun_up_factor ? sun_dir : moon_dir),
        // as deferredUtil.glsl pbrBaseLight() applies it: (diffuse / PI + specular) * nl * sunlit * 3.0
        sFrame.lightDir = LLVector3(sun_up ? sun_dir.mV : moon_dir.mV);
        sFrame.lightColor = deferredSunlit(&sDeferredSoftenProgram) * 3.0f;
        sFrame.cameraOrigin = LLViewerCamera::getInstance()->getOrigin();
"""
rep("""            addDraw(CF_SKY_DRAW_GLOBALS);
            program->unbind();
        }
""", """            addDraw(CF_SKY_DRAW_GLOBALS);
            program->unbind();
        }
""" + POST)
rep("""        LLEnvironment& environment = LLEnvironment::instance();
        sFrame.lightDir = environment.getLightDirection();
        sFrame.sunDir""", """        sFrame.sunDir""")
rep("""        sPublished.lightDir = sFrame.lightDir;""", """        sPublished.lightDir = sFrame.lightDir;
        sPublished.lightColor = sFrame.lightColor;
        sPublished.cameraOrigin = sFrame.cameraOrigin;""")
rep("""        sReader.lightDir = sPublished.lightDir;""", """        sReader.lightDir = sPublished.lightDir;
        sReader.lightColor = sPublished.lightColor;
        sReader.cameraOrigin = sPublished.cameraOrigin;""")
rep("""        out->light_dir[i] = sReader.lightDir.mV[i];""", """        out->light_dir[i] = sReader.lightDir.mV[i];
        out->light_color[i] = sReader.lightColor.mV[i];
        out->camera_origin[i] = sReader.cameraOrigin.mV[i];""")
for inc in ('#include "lldrawpoolalpha.h"\n', '#include "llviewercontrol.h"\n', '#include "llstaticstringtable.h"\n', '#include "v3color.h"\n'):
    if inc not in s:
        s = s.replace('#include "lldrawpoolwlsky.h"\n', '#include "lldrawpoolwlsky.h"\n' + inc, 1)
open(p, "w", encoding="utf-8", newline="\n").write(s)

p = LIB + "include/libcrystalfrost.h"
h = open(p, encoding="utf-8").read()
if "light_color[3]" not in h:
    a = """    int32_t            sun_up;
    int32_t            moon_up;
} cf_sky_frame;"""
    assert h.count(a) == 1
    h = h.replace(a, """    int32_t            sun_up;
    int32_t            moon_up;
    /* The sun or moon light on opaque surfaces, linear RGB: Firestorm's deferred lighting gives a surface
       (diffuse / PI + specular) * N.L * light_color, so it is the light's illuminance in the renderer's units */
    float              light_color[3];
    /* The camera's origin, agent space (the haze tests it against the water plane) */
    float              camera_origin[3];
} cf_sky_frame;""")
    a = """classic_mode to the sky's colour; "Water Shader", "Underwater Shader") */"""
    assert h.count(a) == 1
    h = h.replace(a, """classic_mode to the sky's colour; "Water Shader", "Underwater Shader"; the passes
                               after lighting: "Haze Shader" (sun_dir, moon_dir and waterPlane in agent space),
                               "Luminance", "Exposure", "Deferred Tonemap Post Process" (the flags cf_no_post and
                               cf_legacy_gamma pick Firestorm's program variants)) */""")
    h = h.replace("""    /* LLEnvironment: the direction the scene is lit from (toward the sun when it is up, else the moon), and both""",
                  """    /* LLEnvironment: the direction the scene is lit from (toward the sun when it is up, else the moon, as the
       deferred lighting picks it; straight north when neither is up), and both""")
    open(p, "w", encoding="utf-8", newline="\n").write(h)
print("ok")
