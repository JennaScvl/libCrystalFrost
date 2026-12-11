/**
 * libcrystalfrost seam: the parts of newview/llface.cpp that picking reads.
 *
 * CF-CUT(GL): Firestorm's LLFace (one per texture entry, LLVOVolume::addFace)
 * holds a face's GL state; faces live in Unity here. Picking asks a face for
 * its texture coordinates at a hit (LLFace::surfaceToTexture(): planar texgen
 * and the texture entry's repeats, offsets and rotation); these are that
 * code over the object and texture entry index. CF-PORT-NEXT(TEXANIM): an
 * animated texture's LLFace::mTextureMatrix (Unity animates textures) is not
 * applied, so a texture animation's current frame is not reflected.
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#ifndef CF_FACE_PICK_H
#define CF_FACE_PICK_H

#include "llvector4a.h"
#include "v2math.h"

class LLViewerObject;

// llface.cpp, verbatim
void planarProjection(LLVector2 &tc, const LLVector4a& normal,
                      const LLVector4a &center, const LLVector4a& vec);

// llface.cpp LLFace::surfaceToTexture() for the face of `vobj`'s texture entry `te`
LLVector2 cf_face_surface_to_texture(LLViewerObject* vobj, S32 te, LLVector2 surface_coord,
                                     const LLVector4a& position, const LLVector4a& normal);

#endif // CF_FACE_PICK_H
