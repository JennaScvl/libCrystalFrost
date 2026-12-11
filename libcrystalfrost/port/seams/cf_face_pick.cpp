/**
 * libcrystalfrost seam: LLFace's picking helpers (see cf_face_pick.h).
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#include "llviewerprecompiledheaders.h"

#include "cf_face_pick.h"
#include "llviewerobject.h"
#include "lldrawable.h"

#include "lltextureentry.h"
#include "llvolume.h"
#include "llvovolume.h"

// llface.cpp (port/llface.cpp, now compiled): planarProjection()
void planarProjection(LLVector2 &tc, const LLVector4a& normal, const LLVector4a &center, const LLVector4a& vec);

// llface.cpp, verbatim
static void xform(LLVector2 &tex_coord, F32 cosAng, F32 sinAng, F32 offS, F32 offT, F32 magS, F32 magT)
{
    // New, good way
    F32 s = tex_coord.mV[0];
    F32 t = tex_coord.mV[1];

    // Texture transforms are done about the center of the face.
    s -= 0.5;
    t -= 0.5;

    // Handle rotation
    F32 temp = s;
    s  = s     * cosAng + t * sinAng;
    t  = -temp * sinAng + t * cosAng;

    // Then scale
    s *= magS;
    t *= magT;

    // Then offset
    s += offS + 0.5f;
    t += offT + 0.5f;

    tex_coord.mV[0] = s;
    tex_coord.mV[1] = t;
}

// llface.cpp LLFace::surfaceToTexture(), verbatim over the object and texture entry
LLVector2 cf_face_surface_to_texture(LLViewerObject* vobj, S32 te, LLVector2 surface_coord, const LLVector4a& position, const LLVector4a& normal)
{
    LLVector2 tc = surface_coord;

    // libcrystalfrost: the face's object and texture entry (LLFace: mDrawablep->getVOVolume(), mVObjp, mTEOffset)
    LLVOVolume* volumep = vobj && vobj->mDrawable.notNull() ? vobj->mDrawable->getVOVolume() : NULL;
    const S32 mTEOffset = te;
    const LLTextureEntry *tep = vobj ? vobj->getTE((U8)te) : NULL;

    if (tep == NULL)
    {
        // can't do much without the texture entry
        return surface_coord;
    }

    //VECTORIZE THIS
    // see if we have a non-default mapping
    U8 texgen = tep->getTexGen();
    if (texgen != LLTextureEntry::TEX_GEN_DEFAULT)
    {
        if (!volumep) return surface_coord; // libcrystalfrost: not a volume (Firestorm's face would have its drawable's)
        LLVector4a& center = *(volumep->getVolume()->getVolumeFace(mTEOffset).mCenter);

        LLVector4a volume_position;
        LLVector3 v_position(position.getF32ptr());

        volume_position.load3(volumep->agentPositionToVolume(v_position).mV);

        if (!volumep->isVolumeGlobal())
        {
            LLVector4a scale;
            scale.load3(volumep->getScale().mV);
            volume_position.mul(scale);
        }

        LLVector4a volume_normal;
        LLVector3 v_normal(normal.getF32ptr());
        volume_normal.load3(volumep->agentDirectionToVolume(v_normal).mV);
        volume_normal.normalize3fast();

        if (texgen == LLTextureEntry::TEX_GEN_PLANAR)
        {
            planarProjection(tc, volume_normal, center, volume_position);
        }
    }

    // CF-PORT-NEXT(TEXANIM): if (mTextureMatrix) tc = tc * *mTextureMatrix; (the animated texture's frame)
    // otherwise use the texture entry parameters
    {
        xform(tc, cos(tep->getRotation()), sin(tep->getRotation()),
              tep->mOffsetS, tep->mOffsetT, tep->mScaleS, tep->mScaleT);
    }


    return tc;
}
