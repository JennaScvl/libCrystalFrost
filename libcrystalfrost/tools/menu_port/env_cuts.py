# Hand cuts for env_port.py (exec'd with `files` in scope: name -> FixFile).
E = files["llenvironment.cpp"]
E.comment_out("LLViewerShaderMgr::shader_iter shaders_iter, end_shaders;", "variant.mUniformsDirty = true;\n        }\n    }", "GL",
              "mark every GL shader's uniforms dirty (the renderer reads mSkyUniforms / mWaterUniforms instead)")
E.cut_line("LLExperienceLog::instance().handleExperienceMessage(message);", "EXPERIENCES")

V = files["llvosky.cpp"]
V.cut_line("mTexture[i] = LLViewerTextureManager::getLocalTexture(false);", "GL", 2)
V.cut_line("mTexture[i]->setAddressMode(LLTexUnit::TAM_CLAMP);", "GL", 2)
V.rep("    LLDrawPoolSky *poolp = (LLDrawPoolSky*) gPipeline.getPool(LLDrawPool::POOL_SKY);\n    poolp->setSkyTex(mSkyTex);\n",
      "    // CF-CUT(GL): LLDrawPoolSky *poolp = (LLDrawPoolSky*) gPipeline.getPool(LLDrawPool::POOL_SKY);\n"
      "    // CF-CUT(GL): poolp->setSkyTex(mSkyTex);\n"
      "    LLFacePool* poolp = nullptr;  // libcrystalfrost: no draw pools; the faces hold the sun/moon/bloom textures\n")
for t in ("0", "1"):
    V.comment_out(f"if (current_tex{t} && (mSunTexturep[{t}] != current_tex{t}) && current_tex{t}->isViewerMediaTexture())",
                  f"removeMediaFromFace(mFace[FACE_SUN]);\n        }}", "MEDIA", "media textures are not ported")
V.comment_out("    if (mFace[FACE_REFLECTION] == NULL)\n", "drawable->addFace(poolp, NULL);\n        }\n    }", "GL",
              "the water reflection face (Firestorm's water draw pool)")
V.comment_out("    LLStrider<LLVector3> verticesp;\n    LLStrider<LLVector3> normalsp;\n    LLStrider<LLVector2> texCoordsp;\n    LLStrider<U16> indicesp;\n    U16 index_offset;",
              "            buff->unmapBuffer();\n        }\n    }", "GL", "the sky box faces' vertex buffers (the renderer draws the sky itself)")
V.rep("    bool render_ref  = above_water && gPipeline.getPool(LLDrawPool::POOL_WATER)->getShaderLevel() == 0;\n",
      "    // CF-CUT(GL): Firestorm's deferred water shader level is never 0, so no reflection geometry\n"
      "    bool render_ref  = false; // above_water && gPipeline.getPool(LLDrawPool::POOL_WATER)->getShaderLevel() == 0;\n")
V.comment_out("    LLStrider<LLVector3> verticesp;\n    LLStrider<LLVector3> normalsp;\n    LLStrider<LLVector2> texCoordsp;\n    LLStrider<U16> indicesp;\n    S32 index_offset;\n    LLFace *facep;",
              "    LLFace *facep;", "GL", "vertex buffer locals")
V.comment_out("    facep = mFace[f];\n", "        *(verticesp++)  = hb.corner(vtx) + mCameraPosAgent;\n    }", "GL",
              "the quad's vertex buffer; the corners are kept for the renderer (below)")
V.comment_out("    *(texCoordsp++) = TEX01;\n    *(texCoordsp++) = TEX00;", "facep->getVertexBuffer()->unmapBuffer();", "GL")
V.rep("    facep->getVertexBuffer()->unmapBuffer();\n\n    return true;\n}\n\nF32 dtReflection",
      "    facep->getVertexBuffer()->unmapBuffer();\n"
      "    // libcrystalfrost: the corner loop above without the vertex buffer: the renderer draws the quad from hb.corner();\n"
      "    // the face's size as the vertex buffer block set it (LLDrawPoolWLSky draws a face with geometry)\n"
      "    if (mFace[f] && !mFace[f]->getGeomCount())\n    {\n        mFace[f]->setSize(4, 6);\n    }\n"
      "    for (S32 vtx = 0; vtx < 4; ++vtx)\n    {\n        hb.corner(vtx) = v_clipped[vtx];\n    }\n\n    return true;\n}\n\nF32 dtReflection")

W = files["llvowlsky.cpp"]
W.cut_line("        gPipeline.getPool(LLDrawPool::POOL_WL_SKY);", "GL")
# libcrystalfrost: the renderer replays the sky draws (client/cf_sky_draw.cpp)
W.rep('#include "llvowlsky.h"\n', '#include "llvowlsky.h"\n#include "cf_sky_draw.h"   // libcrystalfrost: the recorded sky draws\n', 1)
W.rep("        gPipeline.addTrianglesDrawn(strips_segment->getNumIndices());\n    }\n\n    LLVertexBuffer::unbind();\n",
      "        gPipeline.addTrianglesDrawn(strips_segment->getNumIndices());\n    }\n"
      "    cf::sky_draw::onDrawDome(mStripsVerts);   // libcrystalfrost: the draw, for the renderer\n\n    LLVertexBuffer::unbind();\n")
W.rep("        mStarsVerts->drawArrays(LLRender::TRIANGLES, 0, getStarsNumVerts()*4);\n",
      "        mStarsVerts->drawArrays(LLRender::TRIANGLES, 0, getStarsNumVerts()*4);\n"
      "        cf::sky_draw::onDrawStars(mStarsVerts, getStarsNumVerts()*4);   // libcrystalfrost: the draw, for the renderer\n")
D = files["lldrawpoolwlsky.cpp"]
D.cut_line("glClear(GL_DEPTH_BUFFER_BIT);", "GL")
S = files["llsky.cpp"]
S.cut_line("gPipeline.resetVertexBuffers(gSky.mVOSkyp->mDrawable);", "GL")
S.cut_line("gPipeline.resetVertexBuffers(gSky.mVOWLSkyp->mDrawable);", "GL")
A = files["lllegacyatmospherics.cpp"]
A.cut_line("LLDrawPoolWater::sWaterFogEnd = fog_distance*2.2f;", "GL")

O = files["llsettingsvo.cpp"]
for _ in range(2):
    O.comment_out("    LLResourceUploadInfo::ptr_t uploadInfo = std::make_shared<LLBufferedAssetUploadInfo>(",
                  "    LLViewerAssetUpload::EnqueueInventoryUpload(agent_url, uploadInfo);", "ENVIRONMENT",
                  "saving settings assets needs LLViewerAssetUpload (the environment editors' step)")
O.comment_out("    LLDrawPoolWater* pwaterpool = (LLDrawPoolWater*)gPipeline.getPool(LLDrawPool::POOL_WATER);",
              "pwaterpool->setNormalMaps(getNormalMapID(), getNextNormalMapID());\n    }", "GL",
              "the water draw pool's textures (the renderer reads them from the settings)")

O.rep('#include "llsettingsvo.h"\n', '#include "llsettingsvo.h"\n#include "lldrawpoolalpha.h"   // libcrystalfrost: upstream gets LLDrawPoolAlpha::sWaterPlane through lldrawpoolwater.h\n', 1)
