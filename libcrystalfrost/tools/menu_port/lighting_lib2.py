"""bindDeferredShader()'s light uniforms (setupHWLights()) for the deferred lighting and haze programs."""
p = "M:/Projects/libCrystalFrost/libcrystalfrost/client/cf_sky_draw.cpp"
s = open(p, encoding="utf-8").read()

OLD_LOOP = """        // The environment's uniforms as the deferred lighting and water programs get them when bound
        for (LLGLSLShader* program : { &sDeferredSoftenProgram, &sWaterProgram, &sUnderWaterProgram })
        {
            program->bind();
            addDraw(CF_SKY_DRAW_GLOBALS);
            program->unbind();
        }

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
"""
NEW_LOOP = """        LLEnvironment& environment = LLEnvironment::instance();
        LLSettingsSky::ptr_t psky = environment.getCurrentSky();

        // pipeline.cpp setupHWLights(), Light 0 = Sun or Moon (the directions in agent space here; bindDeferredShader()
        // gives the programs them in eye space: the renderer applies its view)
        bool sun_up  = environment.getIsSunUp();
        bool moon_up = environment.getIsMoonUp();
        LLVector4 sun_dir(environment.getSunDirection(), 0.0f);
        LLVector4 moon_dir(environment.getMoonDirection(), 0.0f);
        LLColor4 sun_diffuse;
        LLColor4 moon_diffuse;
        {
            sun_diffuse.setVec(psky->getSunlightColor());
            moon_diffuse.setVec(psky->getMoonlightColor());

            F32 max_color = llmax(sun_diffuse.mV[0], sun_diffuse.mV[1], sun_diffuse.mV[2]);
            if (max_color > 1.f)
            {
                sun_diffuse *= 1.f/max_color;
            }
            sun_diffuse.clamp();

            max_color = llmax(moon_diffuse.mV[0], moon_diffuse.mV[1], moon_diffuse.mV[2]);
            if (max_color > 1.f)
            {
                moon_diffuse *= 1.f/max_color;
            }
            moon_diffuse.clamp();

            // prevent underlighting from having neither lightsource facing us
            if (!sun_up && !moon_up)
            {
                sun_diffuse.setVec(LLColor4(0.0, 0.0, 0.0, 1.0));
                moon_diffuse.setVec(LLColor4(0.0, 0.0, 0.0, 1.0));
                sun_dir.setVec(LLVector4(0.0, 1.0, 0.0, 0.0));
                moon_dir.setVec(LLVector4(0.0, 1.0, 0.0, 0.0));
            }
        }

        // pipeline.cpp bindDeferredShader(): the deferred programs' light uniforms
        auto bind_deferred = [&](LLGLSLShader& shader)
        {
            shader.bind();
            shader.uniform3fv(LLShaderMgr::DEFERRED_SUN_DIR, 1, sun_dir.mV);
            shader.uniform3fv(LLShaderMgr::DEFERRED_MOON_DIR, 1, moon_dir.mV);
            LLColor3 sun_diffuse3(sun_diffuse.mV);
            shader.uniform3fv(LLShaderMgr::SUNLIGHT_COLOR, 1, sun_diffuse3.mV);
            shader.uniform3fv(LLShaderMgr::MOONLIGHT_COLOR, 1, moon_diffuse.mV);
        };

        // The environment's uniforms as the deferred lighting and water programs get them when bound
        bind_deferred(sDeferredSoftenProgram);
        addDraw(CF_SKY_DRAW_GLOBALS);
        sDeferredSoftenProgram.unbind();
        for (LLGLSLShader* program : { &sWaterProgram, &sUnderWaterProgram })
        {
            program->bind();
            addDraw(CF_SKY_DRAW_GLOBALS);
            program->unbind();
        }

        // pipeline.cpp doAtmospherics(): the haze over everything opaque
        {
            LLGLSLShader& haze_shader = sHazeProgram;
            bind_deferred(haze_shader);
"""
assert s.count(OLD_LOOP) == 1
s = s.replace(OLD_LOOP, NEW_LOOP)
open(p, "w", encoding="utf-8", newline="\n").write(s)
print("ok")
