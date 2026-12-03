/**
 * libcrystalfrost seam standing in for newview/llviewershadermgr.h.
 *
 * CF-CUT(GL): Firestorm's shader manager (loading and binding the GLSL programs) is not ported; the renderer draws
 * with its own shaders. The environment's code names uniforms through it (LLViewerShaderMgr::LIGHTNORM ...): those
 * are llrender's LLShaderMgr reserved-uniform indices, used here as keys into the uniforms LLEnvironment caches
 * (mSkyUniforms / mWaterUniforms) for the renderer.
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#ifndef LL_VIEWER_SHADER_MGR_H
#define LL_VIEWER_SHADER_MGR_H

#include "llshadermgr.h"

class LLViewerShaderMgr : public LLShaderMgr
{
};

extern LLGLSLShader         gDeferredWLSkyProgram;
extern LLGLSLShader         gDeferredWLCloudProgram;
extern LLGLSLShader         gDeferredWLSunProgram;
extern LLGLSLShader         gDeferredWLMoonProgram;
extern LLGLSLShader         gDeferredStarProgram;
extern LLGLSLShader         gEnvironmentMapProgram;

#endif
