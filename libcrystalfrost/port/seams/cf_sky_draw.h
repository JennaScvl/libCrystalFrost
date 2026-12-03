/**
 * libcrystalfrost: the WindLight/EEP sky as a recorded draw list.
 *
 * Firestorm draws its sky with LLDrawPoolWLSky (port/lldrawpoolwlsky.cpp, verbatim): bind a GLSL program, set its
 * uniforms (the environment's cached sky/water uniforms, applied at bind by LLEnvironment::updateShaderUniforms, plus
 * the pool's own), bind textures, draw the dome / stars / sun / moon. libcrystalfrost has no GL: the programs here are
 * recorders. Each frame recordFrame() runs the pool's deferred pass and keeps, per draw, the program's name, every
 * uniform it holds (named as in the GLSL, llshadermgr.cpp's reserved names or the hashed name), the textures bound
 * (asset ids) and gGL's modelview. The renderer replays the list with its ports of the same GLSL programs, so the
 * values are exactly Firestorm's (cf_sky_get_frame, libcrystalfrost.h).
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#ifndef CF_SKY_DRAW_H
#define CF_SKY_DRAW_H

#include "llpointer.h"

#include <vector>

class LLFace;
class LLUUID;
class LLGLSLShader;
class LLTexture;
class LLVertexBuffer;
struct cf_sky_frame;
namespace cf { namespace textures { class Fetcher; } }

namespace cf { namespace sky_draw {

void recordFrame();
void setFetcher(cf::textures::Fetcher* fetcher);
int32_t getFrame(cf_sky_frame* out, uint32_t have_serial);
int32_t lightFuncTable(float* out, int32_t capacity, int32_t* width, int32_t* height);
void reset();
void setWaterNormalMaps(const LLUUID& normalMapId, const LLUUID& nextNormalMapId);

bool recording();
void onBind(LLGLSLShader* shader);
void onUnbind(LLGLSLShader* shader);
void onUnitBind(S32 unit, LLTexture* texture);
void onUnitUnbind(S32 unit);
void onDrawDome(const std::vector<LLPointer<LLVertexBuffer> >& segments);
void onDrawStars(LLVertexBuffer* stars, U32 vertex_count);
void onDrawFace(LLFace* face);

}}

#endif
