// HLSL port of the ambient (irradiance) half of Firestorm's reflection probe sampling:
// class3/deferred/reflectionProbeF.glsl (preProbeSample(), shouldSampleProbe(), getStartIndex(), sphereIntersect(),
// boxIntersect(), sphereWeight(), tapIrradianceMap(), sampleProbeAmbient()), with REFMAP_LEVEL > 0 and
// REF_SAMPLE_COUNT 32 as LLViewerShaderMgr builds it when reflection probes are on.
//
// Everything is in Firestorm's eye space (GL: x right, y up, looking down -z) of _FsProbeModelview, the world
// camera the library computed the probe data with (cf_reflection_probe_data.modelview).
//
// Renderer interface (the ReflectionProbes uniform block, from cf_reflection_probe_data):
//   StructuredBuffer<float4x4> _FsRefBox      refBox (256). The library's matrices are column-major (GL memory
//                                             order); uploaded as-is (Unity's Matrix4x4 memory order is the same),
//                                             HLSL's default column_major packing reads them so that mul(m, v) is
//                                             GLSL's m * v.
//   StructuredBuffer<float4>   _FsRefSphere   refSphere (256)
//   StructuredBuffer<float4>   _FsRefParams   refParams (256)
//   StructuredBuffer<int4>     _FsRefIndex    refIndex (256)
//   StructuredBuffer<int4>     _FsRefNeighbor refNeighbor (1024 int4 = Firestorm's 4096 ints; indexed per int4, as
//                                             Firestorm's ivec4 refNeighbor[1024])
//   StructuredBuffer<int4>     _FsRefBucket   refBucket (256)
//   int                        _FsRefmapCount refmapCount
//   float4x4                   _FsProbeModelview   agent -> eye (env_mat is the inverse of its rotation)
//   TextureCubeArray<float4>   _FsIrradianceProbes irradianceProbes (layer = refIndex[i].x), Unity world axes
//
// This file is derived from the Firestorm viewer's shaders and is licensed under the GNU Lesser General Public
// License, version 2.1 (LICENSE.txt).
#ifndef FIRESTORM_REFLECTION_PROBES_INCLUDED
#define FIRESTORM_REFLECTION_PROBES_INCLUDED

#define MAX_REFMAP_COUNT 256  // must match LL_MAX_REFLECTION_PROBE_COUNT
#define REF_SAMPLE_COUNT 32   // llviewershadermgr.cpp: attribs["REF_SAMPLE_COUNT"] = "32"

StructuredBuffer<float4x4> _FsRefBox;
StructuredBuffer<float4>   _FsRefSphere;
StructuredBuffer<float4>   _FsRefParams;
StructuredBuffer<int4>     _FsRefIndex;
StructuredBuffer<int4>     _FsRefNeighbor;
StructuredBuffer<int4>     _FsRefBucket;
int                        _FsRefmapCount;
float4x4                   _FsProbeModelview;
TEXTURECUBE_ARRAY(_FsIrradianceProbes);
SamplerState cf_probe_linear_clamp_sampler;   // Unity inline sampler: linear, clamp

#define refBox(i)       _FsRefBox[i]
#define refSphere(i)    _FsRefSphere[i]
#define refParams(i)    _FsRefParams[i]
#define refIndex(i)     _FsRefIndex[i]
#define refNeighbor(i)  _FsRefNeighbor[i]
#define refBucket(i)    _FsRefBucket[i]
#define refmapCount     _FsRefmapCount

// Inputs
// env_mat: eye -> agent (the inverse of the modelview's rotation: its transpose)
float3 CfEnvMat(float3 v)
{
    return mul(v, (float3x3)_FsProbeModelview);
}

// An agent-space direction as a lookup into the probes' cube maps (Unity world axes)
float3 CfAgentToCube(float3 v)
{
    return v.xzy;
}

// list of probeIndexes shader will actually use after "getRefIndex" is called
// (stores refIndex/refSphere indices, NOT rerflectionProbes layer)
static int probeIndex[REF_SAMPLE_COUNT];

// number of probes stored in probeIndex
static int probeInfluences = 0;

static bool sample_automatic = true;

// return true if probe at index i influences position pos
bool shouldSampleProbe(int i, float3 pos)
{
    if (refIndex(i).w < 0)
    {
        float4 v = mul(refBox(i), float4(pos, 1.0));
        if (abs(v.x) > 1 ||
            abs(v.y) > 1 ||
            abs(v.z) > 1)
        {
            return false;
        }

        // never allow automatic probes to encroach on box probes
        sample_automatic = false;
    }
    else
    {
        if (refIndex(i).w == 0 && !sample_automatic)
        {
            return false;
        }

        float3 delta = pos.xyz - refSphere(i).xyz;
        float d = dot(delta, delta);
        float r2 = refSphere(i).w;
        r2 *= r2;

        if (d > r2)
        { // outside bounding sphere
            return false;
        }
    }

    return true;
}

int getStartIndex(float3 pos)
{
    int idx = clamp(int(floor(-pos.z)), 0, 255);
    return clamp(refBucket(idx).x, 1, refmapCount+1);
}

// one neighbor tap of preProbeSample(); false when probeIndex is full
bool fsTapNeighbor(int idx, float3 pos)
{
    if (shouldSampleProbe(idx, pos))
    {
        probeIndex[probeInfluences++] = idx;
        if (probeInfluences == REF_SAMPLE_COUNT)
        {
            return false;
        }
    }
    return true;
}

// call before sampleRef
// populate "probeIndex" with N probe indices that influence pos where N is REF_SAMPLE_COUNT
void preProbeSample(float3 pos)
{
    int start = getStartIndex(pos);

    // TODO: make some sort of structure that reduces the number of distance checks
    for (int i = start; i < refmapCount; ++i)
    {
        // found an influencing probe
        if (shouldSampleProbe(i, pos))
        {
            probeIndex[probeInfluences] = i;
            ++probeInfluences;

            int neighborIdx = refIndex(i).y;
            if (neighborIdx != -1)
            {
                int neighborCount = refIndex(i).z;

                int count = 0;
                while (count < neighborCount)
                {
                    // check up to REF_SAMPLE_COUNT-1 neighbors (neighborIdx is ivec4 index)
                    int4 neighbors = refNeighbor(neighborIdx);

                    // sample refNeighbor[neighborIdx].x
                    if (!fsTapNeighbor(neighbors.x, pos))
                    {
                        break;
                    }
                    count++;
                    if (count == neighborCount)
                    {
                        break;
                    }

                    // sample refNeighbor[neighborIdx].y
                    if (!fsTapNeighbor(neighbors.y, pos))
                    {
                        break;
                    }
                    count++;
                    if (count == neighborCount)
                    {
                        break;
                    }

                    // sample refNeighbor[neighborIdx].z
                    if (!fsTapNeighbor(neighbors.z, pos))
                    {
                        break;
                    }
                    count++;
                    if (count == neighborCount)
                    {
                        break;
                    }

                    // sample refNeighbor[neighborIdx].w
                    if (!fsTapNeighbor(neighbors.w, pos))
                    {
                        break;
                    }
                    count++;

                    ++neighborIdx;
                }

                break;
            }
        }
    }

    if (sample_automatic)
    { // probe at index 0 is a special probe for smoothing out automatic probes
        // libcrystalfrost: guarded (Firestorm writes past the end when the list is already full)
        if (probeInfluences < REF_SAMPLE_COUNT)
        {
            probeIndex[probeInfluences++] = 0;
        }
    }
}

// adapted -- assume that origin is inside sphere, return intersection of ray with edge of sphere
float3 sphereIntersect(float3 origin, float3 dir, float3 center, float radius2)
{
        float t0, t1; // solutions for t if the ray intersects

        float3 L = center - origin;
        float tca = dot(L,dir);

        float d2 = dot(L,L) - tca * tca;

        float thc = sqrt(radius2 - d2);
        t0 = tca - thc;
        t1 = tca + thc;

        float3 v = origin + dir * t1;
        return v;
}

// get point of intersection with given probe's box influence volume
// origin - ray origin in clip space
// dir - ray direction in clip space
// i - probe index in refBox/refSphere
// d - distance to nearest wall in clip space
// scale - scale of box, default 1.0
float3 boxIntersect(float3 origin, float3 dir, float4x4 i, out float d, float scale)
{
    // Intersection with OBB convert to unit box space
    // Transform in local unit parallax cube space (scaled and rotated)
    float4x4 clipToLocal = i;

    float3 RayLS = mul((float3x3)clipToLocal, dir);
    float3 PositionLS = mul(clipToLocal, float4(origin, 1.0)).xyz;

    d = 1.0-max(max(abs(PositionLS.x), abs(PositionLS.y)), abs(PositionLS.z));

    float3 Unitary = float3(scale, scale, scale);
    float3 FirstPlaneIntersect  = (Unitary - PositionLS) / RayLS;
    float3 SecondPlaneIntersect = (-Unitary - PositionLS) / RayLS;
    float3 FurthestPlane = max(FirstPlaneIntersect, SecondPlaneIntersect);
    float Distance = min(FurthestPlane.x, min(FurthestPlane.y, FurthestPlane.z));

    // Use Distance in CS directly to recover intersection
    float3 IntersectPositionCS = origin + dir * Distance;

    return IntersectPositionCS;
}

// get the weight of a sphere probe
//  pos - position to be weighted
//  dir - normal to be weighted
//  origin - center of sphere probe
//  r - radius of probe influence volume
// i - index of probe in refSphere
// dw - distance weight
float sphereWeight(float3 pos, float3 dir, float3 origin, float r, float4 i, out float dw)
{
    float r1 = r * 0.5; // 50% of radius (outer sphere to start interpolating down)
    float3 delta = pos.xyz - origin;
    float d2 = max(length(delta), 0.001);

    float atten = 1.0 - max(d2 - r1, 0.0) / max((r - r1), 0.001);
    float w = 1.0 / d2;

    w *= i.z;

    dw = w * atten * max(r, 1.0)*4;

    w *= atten;

    return w;
}

// Tap an irradiance map
// pos - position of pixel
// dir - pixel normal
// w - weight of sample (distance and angular attenuation)
// dw - weight of sample (distance only)
// i - index of probe
float3 tapIrradianceMap(float3 pos, float3 dir, out float w, out float dw, float3 c, int i, float3 amblit)
{
    // parallax adjustment
    float3 v;
    dw = 0.0;   // (GLSL leaves it unwritten for box probes; HLSL out parameters must be written)
    if (refIndex(i).w < 0)
    {
        float d = 0.0;
        v = boxIntersect(pos, dir, refBox(i), d, 3.0);
        w = max(d, 0.001);
    }
    else
    {
        float r = refSphere(i).w; // radius of sphere volume

        // pad sphere for manual probe extending into automatic probe space
        float rr = r * r;

        v = sphereIntersect(pos, dir, c,
        refIndex(i).w < 1 ? 4096.0*4096.0 : // <== effectively disable parallax correction for automatically placed probes to keep from bombing the world with obvious spheres
                rr);

        w = sphereWeight(pos, dir, refSphere(i).xyz, r, refParams(i), dw);
    }

    v -= c;
    v = CfEnvMat(v);

    float3 col = SAMPLE_TEXTURECUBE_ARRAY_LOD(_FsIrradianceProbes, cf_probe_linear_clamp_sampler, CfAgentToCube(v.xyz), refIndex(i).x, 0).rgb * refParams(i).x;

    col = lerp(amblit, col, min(refParams(i).x, 1.0));

    return col;
}

float3 sampleProbeAmbient(float3 pos, float3 dir, float3 amblit)
{
    // modified copy/paste of sampleProbes follows, will likely diverge from sampleProbes further
    // as irradiance map mixing is tuned independently of radiance map mixing
    float wsum[2];
    wsum[0] = 0;
    wsum[1] = 0;

    float dwsum[2];
    dwsum[0] = 0;
    dwsum[1] = 0;

    float3 col[2];
    col[0] = float3(0, 0, 0);
    col[1] = float3(0, 0, 0);

    for (int idx = 0; idx < probeInfluences; ++idx)
    {
        int i = probeIndex[idx];
        int p = clamp(abs(refIndex(i).w), 0, 1);

        if (p == 0 && !sample_automatic)
        {
            continue;
        }

        {
            float w = 0;
            float dw = 0;

            float3 refcol = tapIrradianceMap(pos, dir, w, dw, refSphere(i).xyz, i, amblit);

            col[p] += refcol*w;
            wsum[p] += w;
            dwsum[p] += dw;
        }
    }

    // mix automatic and manual probes
    if (sample_automatic && wsum[0] > 0.0)
    { // some automatic probes were sampled
        col[0] *= 1.0/wsum[0];
        if (wsum[1] > 0.0)
        { //some manual probes were sampled, mix between the two
            col[1] *= 1.0/wsum[1];
            col[1] = lerp(col[0], col[1], min(dwsum[1], 1.0));
            col[0] = float3(0, 0, 0);
        }
    }
    else if (wsum[1] > 0.0)
    {
        // manual probes were sampled but no automatic probes were
        col[1] *= 1.0/wsum[1];
        col[0] = float3(0, 0, 0);
    }

    return col[1]+col[0];
}

#endif // FIRESTORM_REFLECTION_PROBES_INCLUDED
