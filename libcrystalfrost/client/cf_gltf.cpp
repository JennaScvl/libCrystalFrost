/*
 * libcrystalfrost - tinygltf implementation unit.
 *
 * Material assets are glTF 2.0 JSON parsed with tinygltf, then read by
 * LLGLTFMaterial::setFromModel (indra/llprimitive/llgltfmaterial.cpp, compiled
 * unmodified). Like newview/gltf/llgltfloader.cpp, this unit also compiles
 * tinygltf's default stb image callbacks, which the other units reference
 * through tiny_gltf.h. SL material images are UUID references, so external
 * image loading is off.
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#include "linden_common.h"

#define TINYGLTF_IMPLEMENTATION
#define TINYGLTF_USE_CPP14
#define STB_IMAGE_IMPLEMENTATION
#define STB_IMAGE_WRITE_IMPLEMENTATION
#define TINYGLTF_NO_EXTERNAL_IMAGE 1
#include "tinygltf/tiny_gltf.h"
