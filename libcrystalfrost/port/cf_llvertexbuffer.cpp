/*
 * libcrystalfrost - llrender's LLVertexBuffer in CPU memory.
 *
 * Firestorm's geometry batching (LLVolumeGeometryManager::genDrawInfo, LLFace::getGeometryVolume) writes each
 * spatial group's faces into LLVertexBuffers through strider maps. libcrystalfrost has no OpenGL: the class is the
 * unmodified llrender header (the one llappearance and llui already compile against, so there is one definition
 * of it in the DLL), and its storage methods are implemented here on plain memory that stays mapped for the
 * buffer's life. The layout is llvertexbuffer.cpp's: one block per attribute in type order, each 16-byte aligned
 * (calcOffsets), U16 indices. The render emitter reads the blocks (getMappedData() + getOffset(type)) and hands
 * them to the renderer; the bridge hears when a buffer is destroyed so the renderer can drop its copy.
 *
 * Bodies marked "verbatim" are copied from llvertexbuffer.cpp; drawing, binding and GL buffer management are
 * no-ops (CF-CUT(GL)).
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#include "linden_common.h"

#include "llvertexbuffer.h"
#include "llmemory.h"
#include "cf_render_bridge.h"

namespace cf::memory_stats
{
    void addVertexBuffer(int64_t bytes, int32_t buffers);   // client/cf_memory_stats.h
}

namespace
{
    // llvertexbuffer.cpp: a buffer's attribute layout identity (<FS:Beq>), unique per storage/layout change.
    U64 nextAttributeLayoutID()
    {
        static U64 sNext = 0;
        return ++sNext;
    }
}

// verbatim
const U32 LLVertexBuffer::sTypeSize[LLVertexBuffer::TYPE_MAX] =
{
    sizeof(LLVector4), // TYPE_VERTEX,
    sizeof(LLVector4), // TYPE_NORMAL,
    sizeof(LLVector2), // TYPE_TEXCOORD0,
    sizeof(LLVector2), // TYPE_TEXCOORD1,
    sizeof(LLVector2), // TYPE_TEXCOORD2,
    sizeof(LLVector2), // TYPE_TEXCOORD3,
    sizeof(LLColor4U), // TYPE_COLOR,
    sizeof(LLColor4U), // TYPE_EMISSIVE, only alpha is used currently
    sizeof(LLVector4), // TYPE_TANGENT,
    sizeof(F32),       // TYPE_WEIGHT,
    sizeof(LLVector4), // TYPE_WEIGHT4,
    sizeof(LLVector4), // TYPE_CLOTHWEIGHT,
    sizeof(U64),       // TYPE_JOINT,
    sizeof(LLVector4), // TYPE_TEXTURE_INDEX (actually exists as position.w), no extra data, but stride is 16 bytes
};

// verbatim
//static
U32 LLVertexBuffer::calcOffsets(const U32& typemask, U32* offsets, U32 num_vertices)
{
    U32 offset = 0;
    for (U32 i=0; i<TYPE_TEXTURE_INDEX; i++)
    {
        U32 mask = 1<<i;
        if (typemask & mask)
        {
            if (offsets && LLVertexBuffer::sTypeSize[i])
            {
                offsets[i] = offset;
                offset += LLVertexBuffer::sTypeSize[i]*num_vertices;
                offset = (offset + 0xF) & ~0xF;
            }
        }
    }

    offsets[TYPE_TEXTURE_INDEX] = offsets[TYPE_VERTEX] + 12;

    return offset;
}

// verbatim
//static
U32 LLVertexBuffer::calcVertexSize(const U32& typemask)
{
    U32 size = 0;
    for (U32 i = 0; i < TYPE_TEXTURE_INDEX; i++)
    {
        U32 mask = 1<<i;
        if (typemask & mask)
        {
            size += LLVertexBuffer::sTypeSize[i];
        }
    }

    return size;
}

// verbatim
LLVertexBuffer::LLVertexBuffer(U32 typemask)
:   LLRefCount(),
    mTypeMask(typemask),
    mAttributeLayoutID(nextAttributeLayoutID())
{
    //zero out offsets
    for (U32 i = 0; i < TYPE_MAX; i++)
    {
        mOffsets[i] = 0;
    }
}

LLVertexBuffer::~LLVertexBuffer()
{
    // libcrystalfrost: the renderer drops its copy of this buffer.
    cf::render::bridge().onVertexBufferDestroyed(this);
    destroyGLBuffer();
    destroyGLIndices();
}

// verbatim
bool LLVertexBuffer::allocateBuffer(U32 nverts, U32 nindices)
{
    if (nverts < 0 || nindices < 0)
    {
        LL_ERRS() << "Bad vertex buffer allocation: " << nverts << " : " << nindices << LL_ENDL;
    }

    bool success = true;

    success &= updateNumVerts(nverts);
    success &= updateNumIndices(nindices);

    return success;
}

// verbatim
bool LLVertexBuffer::updateNumVerts(U32 nverts)
{
    llassert(nverts >= 0);

    bool success = true;

    U32 needed_size = calcOffsets(mTypeMask, mOffsets, nverts);

    if (needed_size != mSize)
    {
        success &= createGLBuffer(needed_size);
    }
    else if (nverts != mNumVerts)
    {
        mAttributeLayoutID = nextAttributeLayoutID();
    }

    llassert(mSize == needed_size);
    mNumVerts = nverts;
    return success;
}

// verbatim
bool LLVertexBuffer::updateNumIndices(U32 nindices)
{
    llassert(nindices >= 0);

    bool success = true;

    U32 needed_size = sizeof(U16) * nindices;

    if (needed_size != mIndicesSize)
    {
        success &= createGLIndices(needed_size);
    }

    llassert(mIndicesSize == needed_size);
    mNumIndices = nindices;
    return success;
}

// libcrystalfrost: the storage is plain memory (the GL pool's allocate() gave a mapped pointer too).
bool LLVertexBuffer::createGLBuffer(U32 size)
{
    if (mMappedData)
    {
        destroyGLBuffer();
    }
    if (size == 0)
    {
        return true;
    }
    mMappedData = (U8*)ll_aligned_malloc_16(size);
    if (!mMappedData)
    {
        return false;
    }
    memset(mMappedData, 0, size);
    mSize = size;
    cf::memory_stats::addVertexBuffer((int64_t)size, 1);
    mAttributeLayoutID = nextAttributeLayoutID();
    return true;
}

bool LLVertexBuffer::createGLIndices(U32 size)
{
    if (mMappedIndexData)
    {
        destroyGLIndices();
    }
    if (size == 0)
    {
        return true;
    }
    mMappedIndexData = (U8*)ll_aligned_malloc_16(size);
    if (!mMappedIndexData)
    {
        return false;
    }
    memset(mMappedIndexData, 0, size);
    mIndicesSize = size;
    cf::memory_stats::addVertexBuffer((int64_t)size, 0);
    return true;
}

void LLVertexBuffer::destroyGLBuffer()
{
    if (mMappedData)
    {
        ll_aligned_free_16(mMappedData);
        cf::memory_stats::addVertexBuffer(-(int64_t)mSize, -1);
    }
    mMappedData = nullptr;
    mSize = 0;
}

void LLVertexBuffer::destroyGLIndices()
{
    if (mMappedIndexData)
    {
        ll_aligned_free_16(mMappedIndexData);
        cf::memory_stats::addVertexBuffer(-(int64_t)mIndicesSize, 0);
    }
    mMappedIndexData = nullptr;
    mIndicesSize = 0;
}

// Mapping: the memory is always mapped; the mapped ranges are not tracked (the emitter sends whole buffers).
U8* LLVertexBuffer::mapVertexBuffer(LLVertexBuffer::AttributeType type, U32 index, S32 count)
{
    return mMappedData + mOffsets[type] + sTypeSize[type] * index;
}

U8* LLVertexBuffer::mapIndexBuffer(U32 index, S32 count)
{
    return mMappedIndexData + sizeof(U16) * index;
}

void LLVertexBuffer::unmapBuffer() { }            // CF-CUT(GL): flushBuffers() (glBufferSubData of the mapped ranges)
void LLVertexBuffer::_mapBuffer() { }
void LLVertexBuffer::_unmapBuffer() { }
void LLVertexBuffer::flushBuffers() { }           // CF-CUT(GL)
void LLVertexBuffer::setBuffer() { }              // CF-CUT(GL)

// verbatim
template <class T,LLVertexBuffer::AttributeType type> struct VertexBufferStrider
{
    typedef LLStrider<T> strider_t;
    static bool get(LLVertexBuffer& vbo,
                    strider_t& strider,
                    S32 index, S32 count)
    {
        if (type == LLVertexBuffer::TYPE_INDEX)
        {
            U8* ptr = vbo.mapIndexBuffer(index, count);

            if (ptr == NULL)
            {
                LL_WARNS() << "mapIndexBuffer failed!" << LL_ENDL;
                return false;
            }

            strider = (T*)ptr;
            strider.setStride(0);
            return true;
        }
        else if (vbo.hasDataType(type))
        {
            U32 stride = LLVertexBuffer::sTypeSize[type];

            U8* ptr = vbo.mapVertexBuffer(type, index, count);

            if (ptr == NULL)
            {
                LL_WARNS() << "mapVertexBuffer failed!" << LL_ENDL;
                return false;
            }

            strider = (T*)ptr;
            strider.setStride(stride);
            return true;
        }
        else
        {
            LL_ERRS() << "VertexBufferStrider could not find valid vertex data." << LL_ENDL;
        }
        return false;
    }
};

// verbatim
bool LLVertexBuffer::getVertexStrider(LLStrider<LLVector3>& strider, U32 index, S32 count)
{
    return VertexBufferStrider<LLVector3,TYPE_VERTEX>::get(*this, strider, index, count);
}
bool LLVertexBuffer::getVertexStrider(LLStrider<LLVector4a>& strider, U32 index, S32 count)
{
    return VertexBufferStrider<LLVector4a,TYPE_VERTEX>::get(*this, strider, index, count);
}
bool LLVertexBuffer::getIndexStrider(LLStrider<U16>& strider, U32 index, S32 count)
{
    return VertexBufferStrider<U16,TYPE_INDEX>::get(*this, strider, index, count);
}
bool LLVertexBuffer::getTexCoord0Strider(LLStrider<LLVector2>& strider, U32 index, S32 count)
{
    return VertexBufferStrider<LLVector2,TYPE_TEXCOORD0>::get(*this, strider, index, count);
}
bool LLVertexBuffer::getTexCoord1Strider(LLStrider<LLVector2>& strider, U32 index, S32 count)
{
    return VertexBufferStrider<LLVector2,TYPE_TEXCOORD1>::get(*this, strider, index, count);
}
bool LLVertexBuffer::getTexCoord2Strider(LLStrider<LLVector2>& strider, U32 index, S32 count)
{
    return VertexBufferStrider<LLVector2,TYPE_TEXCOORD2>::get(*this, strider, index, count);
}
bool LLVertexBuffer::getNormalStrider(LLStrider<LLVector3>& strider, U32 index, S32 count)
{
    return VertexBufferStrider<LLVector3,TYPE_NORMAL>::get(*this, strider, index, count);
}
bool LLVertexBuffer::getNormalStrider(LLStrider<LLVector4a>& strider, U32 index, S32 count)
{
    return VertexBufferStrider<LLVector4a, TYPE_NORMAL>::get(*this, strider, index, count);
}
bool LLVertexBuffer::getTangentStrider(LLStrider<LLVector3>& strider, U32 index, S32 count)
{
    return VertexBufferStrider<LLVector3,TYPE_TANGENT>::get(*this, strider, index, count);
}
bool LLVertexBuffer::getTangentStrider(LLStrider<LLVector4a>& strider, U32 index, S32 count)
{
    return VertexBufferStrider<LLVector4a,TYPE_TANGENT>::get(*this, strider, index, count);
}
bool LLVertexBuffer::getColorStrider(LLStrider<LLColor4U>& strider, U32 index, S32 count)
{
    return VertexBufferStrider<LLColor4U,TYPE_COLOR>::get(*this, strider, index, count);
}
bool LLVertexBuffer::getEmissiveStrider(LLStrider<LLColor4U>& strider, U32 index, S32 count)
{
    return VertexBufferStrider<LLColor4U,TYPE_EMISSIVE>::get(*this, strider, index, count);
}
bool LLVertexBuffer::getWeightStrider(LLStrider<F32>& strider, U32 index, S32 count)
{
    return VertexBufferStrider<F32,TYPE_WEIGHT>::get(*this, strider, index, count);
}
bool LLVertexBuffer::getWeight4Strider(LLStrider<LLVector4a>& strider, U32 index, S32 count)
{
    return VertexBufferStrider<LLVector4a,TYPE_WEIGHT4>::get(*this, strider, index, count);
}
bool LLVertexBuffer::getClothWeightStrider(LLStrider<LLVector4a>& strider, U32 index, S32 count)
{
    return VertexBufferStrider<LLVector4a,TYPE_CLOTHWEIGHT>::get(*this, strider, index, count);
}

// verbatim (allocates the target's storage like this buffer's; the caller fills it)
void LLVertexBuffer::clone(LLVertexBuffer& target) const
{
    const bool layout_changed = target.mTypeMask != mTypeMask;
    target.mTypeMask = mTypeMask;
    target.mIndicesType = mIndicesType;
    target.mIndicesStride = mIndicesStride;
    if (layout_changed)
    {
        target.mAttributeLayoutID = nextAttributeLayoutID();
    }
    if (layout_changed || target.getNumVerts() != getNumVerts() ||
        target.getNumIndices() != getNumIndices())
    {
        target.allocateBuffer(getNumVerts(), getNumIndices());
    }
}

// CF-CUT(GL): drawing.
void LLVertexBuffer::draw(U32 mode, U32 count, U32 indices_offset) const { }
void LLVertexBuffer::drawArrays(U32 mode, U32 offset, U32 count) const { }
void LLVertexBuffer::drawRange(U32 mode, U32 start, U32 end, U32 count, U32 indices_offset) const { }
void LLVertexBuffer::drawRangeFast(U32 mode, U32 start, U32 end, U32 count, U32 indices_offset) const { }
bool LLVertexBuffer::validateRange(U32 start, U32 end, U32 count, U32 offset) const { return true; }
