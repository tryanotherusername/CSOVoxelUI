#pragma once
#include "core/VoxelWorld.h"
#include "core/VoxelChunk.h"
#include "core/VoxelProp.h"
#include "VoxelAssetRegistry.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <unordered_map>
#include <unordered_set>
#include <vector>

struct PackedVoxelVertex {
    // data0: [0..5]: x(0-16), [6..11]: y(0-16), [12..17]: z(0-16),
    //        [18..20]: normalIdx(0-5), [21..22]: AO(0-3)
    uint32_t data0;
    // data1: [0..15]: texID, [16..23]: u, [24..31]: v
    uint32_t data1;

    static PackedVoxelVertex Pack(uint32_t x, uint32_t y, uint32_t z,
                                  uint32_t normalIdx, uint32_t ao,
                                  uint32_t texID, uint32_t u, uint32_t v) {
        return {
            (x & 0x3Fu) | ((y & 0x3Fu) << 6) | ((z & 0x3Fu) << 12) |
            ((normalIdx & 0x7u) << 18) | ((ao & 0x3u) << 21),
            (texID & 0xFFFFu) | ((u & 0xFFu) << 16) | ((v & 0xFFu) << 24)
        };
    }
};

struct SpecialVoxelVertex {
    float pos[3];
    float normal[3];
    float uv[2];
    uint32_t texID;
    float alpha;
    uint32_t flags; // bit 0: fullbright (nolight)
};

struct BillboardInstance {
    float pos[3];
    float width;
    float height;
    uint32_t texID;
    uint32_t gridW;
    uint32_t gridH;
    uint32_t gridIdx;
    uint32_t blendMode; // 0=alpha-test, 1=TRANS_ALPHA, 2=TRANS_ADD
    uint32_t bbType;    // VoxelBillBoardType
};

struct LineVertex {
    float pos[3];
    float color[4];
};

struct ChunkGPUData {
    float aabbMin[4]; // xyz = chunk world min (GoldSrc units), w = uintBitsToFloat(firstVertex)
    float aabbMax[4]; // xyz = chunk world max (GoldSrc units), w = uintBitsToFloat(vertexCount)
};

struct MdlDrawBatch {
    uint32_t firstVertex = 0;
    uint32_t vertexCount = 0;
    uint32_t firstInstance = 0;
    uint32_t instanceCount = 0;
};

struct RegistryMeshView {
    std::vector<uint16_t> matFaceToTexID;
    std::unordered_map<uint16_t, int32_t> propToMdlIdx;
    std::unordered_map<uint16_t, uint16_t> propToBillboardTexID;
    std::vector<bool> texHasAlpha;
    std::vector<MdlMeshRange> mdlMeshes;

    static RegistryMeshView FromRegistry(const VoxelAssetRegistry& reg) {
        RegistryMeshView v;
        v.matFaceToTexID = reg.matFaceToTexID;
        v.propToMdlIdx = reg.propToMdlIdx;
        v.propToBillboardTexID = reg.propToBillboardTexID;
        v.texHasAlpha = reg.texHasAlpha;
        v.mdlMeshes = reg.mdlMeshes;
        return v;
    }
};

struct WorldMeshSnapshot {
    struct ChunkSnap {
        vxl3_t startCoords{ 0, 0, 0 };
        std::array<uint16_t, 4096> raw{};
        bool hasNeighbor = false;
        std::array<uint16_t, 4096> neighbor{};
    };
    struct EntityLinkSnap {
        vxl3_t coords{ 0, 0, 0 };
        int32_t send[5]{};
    };

    std::vector<ChunkSnap> chunks;
    std::unordered_map<int, size_t> chunkIndexMap;
    std::vector<EntityLinkSnap> entityLinks;
    std::unordered_set<uint32_t> activatedCoords;
    bool fullbright = false;

    static WorldMeshSnapshot Capture(const CVoxelWorld& world,
                                     const std::unordered_set<uint32_t>& activated,
                                     bool isFullbright = false) {
        WorldMeshSnapshot snap;
        snap.activatedCoords = activated;
        snap.fullbright = isFullbright;
        if (!world.m_bLoaded || !world.m_pArrayChunks) return snap;

        for (int cIdx = 0; cIdx < MAXCHUNKS; ++cIdx) {
            const CVoxelChunk& c = world.m_pArrayChunks[cIdx];
            if (!c.m_pRawChunkData) continue;
            ChunkSnap cs;
            cs.startCoords = c.m_vecStartCoords;
            std::memcpy(cs.raw.data(), c.m_pRawChunkData, 4096 * sizeof(uint16_t));
            if (c.m_pChunkNeighbor) {
                cs.hasNeighbor = true;
                std::memcpy(cs.neighbor.data(), c.m_pChunkNeighbor, 4096 * sizeof(uint16_t));
            }
            int key = cs.startCoords.x + 24 * cs.startCoords.y + 576 * cs.startCoords.z;
            snap.chunkIndexMap[key] = snap.chunks.size();
            snap.chunks.push_back(std::move(cs));
        }

        snap.entityLinks.reserve(world.m_vecEntities.size());
        for (const CVoxelEntity* ent : world.m_vecEntities) {
            if (!ent) continue;
            EntityLinkSnap els;
            els.coords = ent->m_vxlCoords;
            std::memcpy(els.send, ent->m_iEncodedCoordsSend, sizeof(els.send));
            snap.entityLinks.push_back(els);
        }
        return snap;
    }

    uint16_t GetVoxelBlock(const vxl3_t& coords) const {
        if (coords.x < 0 || coords.x >= g_vxlMaxWorldBlocks.x ||
            coords.y < 0 || coords.y >= g_vxlMaxWorldBlocks.y ||
            coords.z < 0 || coords.z >= g_vxlMaxWorldBlocks.z)
            return 0;
        int key = (coords.x / 16) + 24 * (coords.y / 16) + 576 * (coords.z / 16);
        auto it = chunkIndexMap.find(key);
        if (it == chunkIndexMap.end()) return 0;
        return chunks[it->second].raw[256 * (coords.z % 16) + 16 * (coords.y % 16) + (coords.x % 16)];
    }

    int GetNeighborChunkCoords(const vxl3_t* coords) const {
        if (!coords) return 0;
        int cx = coords->x / 16, cy = coords->y / 16, cz = coords->z / 16;
        if (cx < 0 || cx >= g_vxlMaxChunkSize.x || cy < 0 || cy >= g_vxlMaxChunkSize.y || cz < 0 || cz >= g_vxlMaxChunkSize.z)
            return 0;
        auto it = chunkIndexMap.find(cx + 24 * cy + 576 * cz);
        if (it == chunkIndexMap.end()) return 0;
        const ChunkSnap& cs = chunks[it->second];
        if (!cs.hasNeighbor) return 0;
        uint16_t neighbor = cs.neighbor[256 * (coords->z % 16) + 16 * (coords->y % 16) + (coords->x % 16)];
        if ((neighbor & 1) == 0) return 0;
        int offsetX = (neighbor >> 2) & 0xF;
        int offsetY = (neighbor >> 7) & 0xF;
        if ((neighbor & 2) != 0) offsetX = -offsetX;
        if ((neighbor & 0x40) != 0) offsetY = -offsetY;
        vxl3_t adj{
            coords->x + offsetX,
            coords->y + offsetY,
            coords->z + static_cast<int>(neighbor >> 12) * ((neighbor & 0x800) != 0 ? -1 : 1)
        };
        return static_cast<int>(EncodeCoords(&adj));
    }

    bool ResolveMultiBlockRoot(const vxl3_t& hit, vxl3_t& outRoot, CVoxelProp*& outProp, uint16_t& outRot) const {
        uint16_t raw = GetVoxelBlock(hit);
        uint16_t id = raw & VXL_PROP_BIT;
        if (id == 0) {
            outRoot = hit; outProp = nullptr; outRot = 0;
            return false;
        }
        CVoxelProp* prop = CVoxelProp::GetVoxelProp(id);
        if (prop && prop->m_iIsDummyBlock != 0) {
            int encodedRoot = GetNeighborChunkCoords(&hit);
            if (encodedRoot != 0) {
                DecodeCoords(encodedRoot, &outRoot);
                uint16_t rootRaw = GetVoxelBlock(outRoot);
                outProp = CVoxelProp::GetVoxelProp(rootRaw & VXL_PROP_BIT);
                outRot = (rootRaw >> 12) & 0x3u;
                return outProp != nullptr;
            }
        }
        outRoot = hit; outProp = prop; outRot = (raw >> 12) & 0x3u;
        return true;
    }
};

struct BuiltWorldMeshData {
    std::vector<PackedVoxelVertex> vertices;
    std::vector<ChunkGPUData> chunks;
    std::vector<MdlInstanceGPU> mdlInstances;
    std::vector<SpecialVoxelVertex> specialOpaqueVerts;
    std::vector<SpecialVoxelVertex> specialAlphaVerts;
    std::vector<BillboardInstance> bbAlpha;
    std::vector<BillboardInstance> bbAdd;
    std::vector<LineVertex> entityLinkLines;
    std::vector<MdlDrawBatch> mdlBatches;
    float boundsMin[3]{};
    float boundsMax[3]{};
    uint64_t generation = 0;
};

class VulkanChunkMesher {
public:
    // GoldSrc world format constants
    static constexpr int kWorldMaxX = 384;
    static constexpr int kWorldMaxY = 384;
    static constexpr int kWorldMaxZ = 192;
    static constexpr float kBlockUnits = 40.0f;
    static constexpr float kPlayerWidth = 36.0f;
    static constexpr float kPlayerHeight = 72.0f;
    static constexpr float kPlayerEyeHeight = 64.0f;

    template <typename RegT>
    static bool IsSolidOccluder(uint16_t blockId, const RegT& registry) {
        if (blockId == 0) return false;
        if (registry.propToMdlIdx.find(blockId) != registry.propToMdlIdx.end()) return false;
        CVoxelProp* prop = CVoxelProp::GetVoxelProp(blockId);
        if (!prop) return false;
        if (prop->m_iAlpha > 0 && prop->m_iAlpha < 255) return false;
        switch (prop->m_bDisplayType) {
            case VoxelDisplayType::BOX:
            case VoxelDisplayType::BOX_ROT:
            case VoxelDisplayType::BOX_ROT_LATER: {
                for (int f = 0; f < 6; ++f) {
                    int mf = ResolveMatFaceIndex(prop, f);
                    if (mf > 0 && static_cast<size_t>(mf) < CVoxelProp::g_vecPropMatFaces.size()) {
                        const CVoxelPropMatFace* face = CVoxelProp::g_vecPropMatFaces[mf];
                        if (face && face->m_iBlend != VoxelBlendType::NONE) return false;
                        if (static_cast<size_t>(mf) < registry.matFaceToTexID.size()) {
                            uint16_t tid = registry.matFaceToTexID[mf];
                            if (tid < registry.texHasAlpha.size() && registry.texHasAlpha[tid]) return false;
                        }
                    }
                }
                return true;
            }
            default:
                return false;
        }
    }

    template <typename RegT>
    static bool IsFaceTranslucent(const CVoxelProp* prop, int slot, const RegT& registry) {
        if (!prop) return false;
        if (prop->m_bDisplayType == VoxelDisplayType::WATER ||
            prop->m_bDisplayType == VoxelDisplayType::WATER_SLOPE) {
            return true;
        }
        if (prop->m_iAlpha > 0 && prop->m_iAlpha < 255) return true;
        int mf = ResolveMatFaceIndex(prop, slot);
        if (mf > 0 && static_cast<size_t>(mf) < CVoxelProp::g_vecPropMatFaces.size()) {
            const CVoxelPropMatFace* face = CVoxelProp::g_vecPropMatFaces[mf];
            if (face && face->m_iBlend != VoxelBlendType::NONE) return true;
            if (static_cast<size_t>(mf) < registry.matFaceToTexID.size()) {
                uint16_t tid = registry.matFaceToTexID[mf];
                if (tid < registry.texHasAlpha.size() && registry.texHasAlpha[tid]) return true;
            }
        }
        return false;
    }

    template <typename RegT>
    static bool IsTranslucentBlock(const CVoxelProp* prop, const RegT& registry) {
        if (!prop) return false;
        if (prop->m_bDisplayType == VoxelDisplayType::WATER ||
            prop->m_bDisplayType == VoxelDisplayType::WATER_SLOPE) {
            return true;
        }
        if (prop->m_iAlpha > 0 && prop->m_iAlpha < 255) return true;
        for (int f = 0; f < 6; ++f) {
            int mf = prop->m_pMatFace[f];
            if (mf > 0 && static_cast<size_t>(mf) < CVoxelProp::g_vecPropMatFaces.size()) {
                const CVoxelPropMatFace* face = CVoxelProp::g_vecPropMatFaces[mf];
                if (face && face->m_iBlend != VoxelBlendType::NONE) return true;
                if (static_cast<size_t>(mf) < registry.matFaceToTexID.size()) {
                    uint16_t tid = registry.matFaceToTexID[mf];
                    if (tid < registry.texHasAlpha.size() && registry.texHasAlpha[tid]) return true;
                }
            }
        }
        return false;
    }

    // Map world face f (0:+X, 1:-X, 2:+Y, 3:-Y, 4:+Z, 5:-Z) -> CVoxelProp::m_pMatFace slot (0:top,1:bottom,2:front,3:back,4:right,5:left)
    static int WorldFaceToMatSlot(int f, uint16_t rot) {
        if (f == 4) return 0; // top
        if (f == 5) return 1; // bottom
        // World horizontal faces in rot=0 (North=+Y): 2(+Y)=front, 3(-Y)=back, 0(+X)=right, 1(-X)=left
        // Inverse-rotate world face into local space according to CVoxelProp_MultiBlockBound rotation:
        // rot=0: (x,y)->(x,y); rot=1: (-x,-y); rot=2: (y,-x); rot=3: (-y,x)
        int lf = f;
        if (rot == 1) {
            static constexpr int map1[4] = { 1, 0, 3, 2 };
            lf = map1[f];
        } else if (rot == 2) {
            static constexpr int map2[4] = { 2, 3, 1, 0 };
            lf = map2[f];
        } else if (rot == 3) {
            static constexpr int map3[4] = { 3, 2, 0, 1 };
            lf = map3[f];
        }
        static constexpr int horizToSlot[4] = { 4, 5, 2, 3 }; // +X->right, -X->left, +Y->front, -Y->back
        return horizToSlot[lf];
    }

    static int ResolveMatFaceIndex(const CVoxelProp* prop, int slot) {
        if (!prop) return 0;
        int mf = prop->m_pMatFace[slot];
        if (mf > 0) return mf;
        if (slot == 3 && prop->m_pMatFace[2] > 0) return prop->m_pMatFace[2];
        if (slot == 5) {
            if (prop->m_pMatFace[4] > 0) return prop->m_pMatFace[4];
            if (prop->m_pMatFace[2] > 0) return prop->m_pMatFace[2];
        }
        if (slot == 4 && prop->m_pMatFace[2] > 0) return prop->m_pMatFace[2];
        return prop->m_pMatFace[0];
    }

    template <typename RegT>
    static void ResolveFaceMaterial(const CVoxelProp* prop, int slot,
                                    const RegT& registry,
                                    uint16_t& outTexID, int& outGridW, int& outGridH,
                                    uint32_t& outFlags, float& outAlpha) {
        outTexID = 0;
        outGridW = 1;
        outGridH = 1;
        outFlags = 0;
        outAlpha = 1.0f;
        if (!prop) return;

        int matFaceIdx = ResolveMatFaceIndex(prop, slot);
        if (matFaceIdx > 0 && static_cast<size_t>(matFaceIdx) < registry.matFaceToTexID.size()) {
            outTexID = registry.matFaceToTexID[matFaceIdx];
        }
        if (matFaceIdx > 0 && static_cast<size_t>(matFaceIdx) < CVoxelProp::g_vecPropMatFaces.size()) {
            const CVoxelPropMatFace* mf = CVoxelProp::g_vecPropMatFaces[matFaceIdx];
            if (mf) {
                outGridW = std::max(1, mf->m_iGirdStep_W);
                outGridH = std::max(1, mf->m_iGirdStep_H);
                if (mf->m_iRenderType == VoxelRenderType::NOLIGHT) outFlags |= 1u;
            }
        }
        if (prop->m_bDisplayType == VoxelDisplayType::WATER ||
            prop->m_bDisplayType == VoxelDisplayType::WATER_SLOPE) {
            outAlpha = (prop->m_iAlpha > 0 && prop->m_iAlpha < 255) ? (prop->m_iAlpha / 255.0f) : 0.65f;
        } else if (prop->m_iAlpha > 0 && prop->m_iAlpha < 255) {
            outAlpha = prop->m_iAlpha / 255.0f;
        }
    }

    static void RotateLocalPoint(float lx, float ly, float lz, uint16_t rot, float out[3]) {
        float dx = lx - 0.5f;
        float dy = ly - 0.5f;
        float rx = dx, ry = dy;
        switch (rot & 3u) {
            case 1: rx = -dx; ry = -dy; break;
            case 2: rx =  dy; ry = -dx; break;
            case 3: rx = -dy; ry =  dx; break;
            default: break;
        }
        out[0] = rx + 0.5f;
        out[1] = ry + 0.5f;
        out[2] = lz;
    }

    static void RotateLocalNormal(float nx, float ny, float nz, uint16_t rot, float out[3]) {
        float rx = nx, ry = ny;
        switch (rot & 3u) {
            case 1: rx = -nx; ry = -ny; break;
            case 2: rx =  ny; ry = -nx; break;
            case 3: rx = -ny; ry =  nx; break;
            default: break;
        }
        out[0] = rx;
        out[1] = ry;
        out[2] = nz;
    }

    static void EmitSpecialQuad(std::vector<SpecialVoxelVertex>& out,
                                int wx, int wy, int wz, uint16_t rot,
                                const float p0[3], const float p1[3], const float p2[3], const float p3[3],
                                const float n[3],
                                float u0, float v0, float u1, float v1,
                                uint32_t texID, float alpha, uint32_t flags) {
        const float* pts[4] = { p0, p1, p2, p3 };
        const float uvs[4][2] = { {u0, v0}, {u1, v0}, {u1, v1}, {u0, v1} };
        float rn[3]{};
        RotateLocalNormal(n[0], n[1], n[2], rot, rn);

        SpecialVoxelVertex v[4]{};
        for (int i = 0; i < 4; ++i) {
            float rp[3]{};
            RotateLocalPoint(pts[i][0], pts[i][1], pts[i][2], rot, rp);
            v[i].pos[0] = (static_cast<float>(wx) + rp[0]) * kBlockUnits;
            v[i].pos[1] = (static_cast<float>(wy) + rp[1]) * kBlockUnits;
            v[i].pos[2] = (static_cast<float>(wz) + rp[2]) * kBlockUnits;
            v[i].normal[0] = rn[0];
            v[i].normal[1] = rn[1];
            v[i].normal[2] = rn[2];
            v[i].uv[0] = uvs[i][0];
            v[i].uv[1] = uvs[i][1];
            v[i].texID = texID;
            v[i].alpha = alpha;
            v[i].flags = flags;
        }
        static constexpr int idx[6] = { 0, 1, 2, 0, 2, 3 };
        for (int i = 0; i < 6; ++i) out.push_back(v[idx[i]]);
    }

    static void EmitSpecialTri(std::vector<SpecialVoxelVertex>& out,
                               int wx, int wy, int wz, uint16_t rot,
                               const float p0[3], const float p1[3], const float p2[3],
                               const float n[3],
                               const float uv0[2], const float uv1[2], const float uv2[2],
                               uint32_t texID, float alpha, uint32_t flags) {
        const float* pts[3] = { p0, p1, p2 };
        const float* uvs[3] = { uv0, uv1, uv2 };
        float rn[3]{};
        RotateLocalNormal(n[0], n[1], n[2], rot, rn);

        for (int i = 0; i < 3; ++i) {
            float rp[3]{};
            RotateLocalPoint(pts[i][0], pts[i][1], pts[i][2], rot, rp);
            SpecialVoxelVertex v{};
            v.pos[0] = (static_cast<float>(wx) + rp[0]) * kBlockUnits;
            v.pos[1] = (static_cast<float>(wy) + rp[1]) * kBlockUnits;
            v.pos[2] = (static_cast<float>(wz) + rp[2]) * kBlockUnits;
            v.normal[0] = rn[0];
            v.normal[1] = rn[1];
            v.normal[2] = rn[2];
            v.uv[0] = uvs[i][0];
            v.uv[1] = uvs[i][1];
            v.texID = texID;
            v.alpha = alpha;
            v.flags = flags;
            out.push_back(v);
        }
    }

    template <typename RegT>
    static void EmitBoxGeometry(std::vector<SpecialVoxelVertex>& out,
                                int wx, int wy, int wz, uint16_t rot,
                                float x0, float y0, float z0,
                                float x1, float y1, float z1,
                                const CVoxelProp* prop, const RegT& registry,
                                bool useGridStep, const bool skipFace[6] = nullptr,
                                const WorldMeshSnapshot* world = nullptr, bool forceFullbright = false,
                                std::vector<SpecialVoxelVertex>* outAlpha = nullptr) {
        static constexpr int slotForLocalFace[6] = { 4, 5, 2, 3, 0, 1 }; // +X,-X,+Y,-Y,+Z,-Z
        const float n[6][3] = {
            { 1, 0, 0}, {-1, 0, 0}, { 0, 1, 0}, { 0,-1, 0}, { 0, 0, 1}, { 0, 0,-1}
        };
        const float c[6][4][3] = {
            { {x1,y0,z0}, {x1,y1,z0}, {x1,y1,z1}, {x1,y0,z1} }, // +X
            { {x0,y1,z0}, {x0,y0,z0}, {x0,y0,z1}, {x0,y1,z1} }, // -X
            { {x1,y1,z0}, {x0,y1,z0}, {x0,y1,z1}, {x1,y1,z1} }, // +Y
            { {x0,y0,z0}, {x1,y0,z0}, {x1,y0,z1}, {x0,y0,z1} }, // -Y
            { {x0,y0,z1}, {x1,y0,z1}, {x1,y1,z1}, {x0,y1,z1} }, // +Z
            { {x0,y1,z0}, {x1,y1,z0}, {x1,y0,z0}, {x0,y0,z0} }  // -Z
        };

        int gridCoordX = wx, gridCoordY = wy, gridCoordZ = wz;
        if (useGridStep && world) {
            vxl3_t root{};
            CVoxelProp* rootProp = nullptr;
            uint16_t rootRot = 0;
            if (world->ResolveMultiBlockRoot({ wx, wy, wz }, root, rootProp, rootRot) && rootProp && rootProp->m_pBlocks) {
                int dx = wx - root.x;
                int dy = wy - root.y;
                int dz = wz - root.z;
                int lx = dx, ly = dy;
                switch (rootRot & 3u) {
                    case 1: lx = -dx; ly = -dy; break;
                    case 2: lx = -dy; ly =  dx; break;
                    case 3: lx =  dy; ly = -dx; break;
                    default: break;
                }
                gridCoordX = rootProp->m_vxlBlockRootCoords.x + lx;
                gridCoordY = rootProp->m_vxlBlockRootCoords.y + ly;
                gridCoordZ = rootProp->m_vxlBlockRootCoords.z + dz;
            }
        }

        for (int f = 0; f < 6; ++f) {
            if (skipFace && skipFace[f]) continue;
            uint16_t texID = 0;
            int gw = 1, gh = 1;
            uint32_t flags = 0;
            float alpha = 1.0f;
            ResolveFaceMaterial(prop, slotForLocalFace[f], registry, texID, gw, gh, flags, alpha);
            if (forceFullbright) flags |= 1u;

            float u0 = 0.0f, u1 = 1.0f, v0 = (f < 4 ? 1.0f : 0.0f), v1 = (f < 4 ? 0.0f : 1.0f);
            if (useGridStep && (gw > 1 || gh > 1)) {
                int gx = ((gridCoordX % gw) + gw) % gw;
                int gy = ((gridCoordY % gw) + gw) % gw;
                int gz = ((gridCoordZ % gh) + gh) % gh;
                if (f == 0) {
                    u0 = static_cast<float>(gy) / gw;
                    u1 = static_cast<float>(gy + 1) / gw;
                    v0 = 1.0f - static_cast<float>(gz) / gh;
                    v1 = 1.0f - static_cast<float>(gz + 1) / gh;
                } else if (f == 1) {
                    int ry = gw - 1 - gy;
                    u0 = static_cast<float>(ry) / gw;
                    u1 = static_cast<float>(ry + 1) / gw;
                    v0 = 1.0f - static_cast<float>(gz) / gh;
                    v1 = 1.0f - static_cast<float>(gz + 1) / gh;
                } else if (f == 2) {
                    int rx = gw - 1 - gx;
                    u0 = static_cast<float>(rx) / gw;
                    u1 = static_cast<float>(rx + 1) / gw;
                    v0 = 1.0f - static_cast<float>(gz) / gh;
                    v1 = 1.0f - static_cast<float>(gz + 1) / gh;
                } else if (f == 3) {
                    u0 = static_cast<float>(gx) / gw;
                    u1 = static_cast<float>(gx + 1) / gw;
                    v0 = 1.0f - static_cast<float>(gz) / gh;
                    v1 = 1.0f - static_cast<float>(gz + 1) / gh;
                } else if (f == 4) {
                    int gyh = ((gridCoordY % gh) + gh) % gh;
                    u0 = static_cast<float>(gx) / gw;
                    u1 = static_cast<float>(gx + 1) / gw;
                    v0 = static_cast<float>(gyh) / gh;
                    v1 = static_cast<float>(gyh + 1) / gh;
                } else {
                    int gyh = ((gridCoordY % gh) + gh) % gh;
                    int ryh = gh - 1 - gyh;
                    u0 = static_cast<float>(gx) / gw;
                    u1 = static_cast<float>(gx + 1) / gw;
                    v0 = static_cast<float>(ryh) / gh;
                    v1 = static_cast<float>(ryh + 1) / gh;
                }
            }
            auto& faceOut = (outAlpha && IsFaceTranslucent(prop, slotForLocalFace[f], registry)) ? *outAlpha : out;
            EmitSpecialQuad(faceOut, wx, wy, wz, rot, c[f][0], c[f][1], c[f][2], c[f][3], n[f],
                            u0, v0, u1, v1, texID, alpha, flags);
        }
    }

    template <typename RegT>
    static void EmitSlopeGeometry(std::vector<SpecialVoxelVertex>& out,
                                  int wx, int wy, int wz, uint16_t rot,
                                  bool reversed,
                                  const CVoxelProp* prop, const RegT& registry,
                                  bool forceFullbright = false) {
        uint16_t texTop = 0, texBot = 0, texBack = 0, texLeft = 0, texRight = 0;
        int gw = 1, gh = 1;
        uint32_t fl = 0;
        float alpha = 1.0f;
        ResolveFaceMaterial(prop, 0, registry, texTop, gw, gh, fl, alpha);
        ResolveFaceMaterial(prop, 1, registry, texBot, gw, gh, fl, alpha);
        ResolveFaceMaterial(prop, 3, registry, texBack, gw, gh, fl, alpha);
        ResolveFaceMaterial(prop, 5, registry, texLeft, gw, gh, fl, alpha);
        ResolveFaceMaterial(prop, 4, registry, texRight, gw, gh, fl, alpha);
        if (forceFullbright) fl |= 1u;

        const float invSqrt2 = 0.70710678f;
        if (!reversed) {
            // Rises from y=0,z=0 to y=1,z=1
            const float b0[3] = {0,1,0}, b1[3] = {1,1,0}, b2[3] = {1,0,0}, b3[3] = {0,0,0};
            const float bn[3] = {0, 0, -1};
            EmitSpecialQuad(out, wx, wy, wz, rot, b0, b1, b2, b3, bn, 0, 0, 1, 1, texBot, alpha, fl);

            const float k0[3] = {1,1,0}, k1[3] = {0,1,0}, k2[3] = {0,1,1}, k3[3] = {1,1,1};
            const float kn[3] = {0, 1, 0};
            EmitSpecialQuad(out, wx, wy, wz, rot, k0, k1, k2, k3, kn, 0, 1, 1, 0, texBack, alpha, fl);

            const float s0[3] = {0,0,0}, s1[3] = {1,0,0}, s2[3] = {1,1,1}, s3[3] = {0,1,1};
            const float sn[3] = {0, -invSqrt2, invSqrt2};
            EmitSpecialQuad(out, wx, wy, wz, rot, s0, s1, s2, s3, sn, 0, 1, 1, 0, texTop, alpha, fl);

            const float l0[3] = {0,1,0}, l1[3] = {0,0,0}, l2[3] = {0,1,1};
            const float ln[3] = {-1, 0, 0};
            const float luv0[2] = {0,1}, luv1[2] = {1,1}, luv2[2] = {0,0};
            EmitSpecialTri(out, wx, wy, wz, rot, l0, l1, l2, ln, luv0, luv1, luv2, texLeft, alpha, fl);

            const float r0[3] = {1,0,0}, r1[3] = {1,1,0}, r2[3] = {1,1,1};
            const float rn[3] = {1, 0, 0};
            const float ruv0[2] = {0,1}, ruv1[2] = {1,1}, ruv2[2] = {1,0};
            EmitSpecialTri(out, wx, wy, wz, rot, r0, r1, r2, rn, ruv0, ruv1, ruv2, texRight, alpha, fl);
        } else {
            // Reversed slope: ceiling at z=1, vertical at y=1, slopes down to y=0,z=1 -> y=1,z=0
            const float t0[3] = {0,0,1}, t1[3] = {1,0,1}, t2[3] = {1,1,1}, t3[3] = {0,1,1};
            const float tn[3] = {0, 0, 1};
            EmitSpecialQuad(out, wx, wy, wz, rot, t0, t1, t2, t3, tn, 0, 0, 1, 1, texTop, alpha, fl);

            const float k0[3] = {1,1,0}, k1[3] = {0,1,0}, k2[3] = {0,1,1}, k3[3] = {1,1,1};
            const float kn[3] = {0, 1, 0};
            EmitSpecialQuad(out, wx, wy, wz, rot, k0, k1, k2, k3, kn, 0, 1, 1, 0, texBack, alpha, fl);

            const float s0[3] = {0,1,0}, s1[3] = {1,1,0}, s2[3] = {1,0,1}, s3[3] = {0,0,1};
            const float sn[3] = {0, -invSqrt2, -invSqrt2};
            EmitSpecialQuad(out, wx, wy, wz, rot, s0, s1, s2, s3, sn, 0, 1, 1, 0, texBot, alpha, fl);

            const float l0[3] = {0,1,0}, l1[3] = {0,0,1}, l2[3] = {0,1,1};
            const float ln[3] = {-1, 0, 0};
            const float luv0[2] = {0,1}, luv1[2] = {1,0}, luv2[2] = {0,0};
            EmitSpecialTri(out, wx, wy, wz, rot, l0, l1, l2, ln, luv0, luv1, luv2, texLeft, alpha, fl);

            const float r0[3] = {1,1,0}, r1[3] = {1,1,1}, r2[3] = {1,0,1};
            const float rn[3] = {1, 0, 0};
            const float ruv0[2] = {1,1}, ruv1[2] = {1,0}, ruv2[2] = {0,0};
            EmitSpecialTri(out, wx, wy, wz, rot, r0, r1, r2, rn, ruv0, ruv1, ruv2, texRight, alpha, fl);
        }
    }

    static void AppendEntityLinkLine(const vxl3_t& src, int32_t encodedDst, std::vector<LineVertex>& out) {
        if (encodedDst == 0) return;
        vxl3_t dst{};
        DecodeCoords(encodedDst, &dst);
        if (dst.x < 0 || dst.x >= kWorldMaxX ||
            dst.y < 0 || dst.y >= kWorldMaxY ||
            dst.z < 0 || dst.z >= kWorldMaxZ) return;

        float sx = (static_cast<float>(src.x) + 0.5f) * kBlockUnits;
        float sy = (static_cast<float>(src.y) + 0.5f) * kBlockUnits;
        float sz = (static_cast<float>(src.z) + 0.5f) * kBlockUnits;
        float ex = (static_cast<float>(dst.x) + 0.5f) * kBlockUnits;
        float ey = (static_cast<float>(dst.y) + 0.5f) * kBlockUnits;
        float ez = (static_cast<float>(dst.z) + 0.5f) * kBlockUnits;

        LineVertex a{ {sx, sy, sz}, {0.15f, 0.95f, 1.0f, 1.0f} };
        LineVertex b{ {ex, ey, ez}, {1.0f, 0.85f, 0.15f, 1.0f} };
        out.push_back(a);
        out.push_back(b);

        float dx = ex - sx, dy = ey - sy, dz = ez - sz;
        float len = std::sqrt(dx * dx + dy * dy + dz * dz);
        if (len > 1.0f) {
            dx /= len; dy /= len; dz /= len;
            float px = -dy, py = dx;
            float plen = std::sqrt(px * px + py * py);
            if (plen > 1e-4f) { px /= plen; py /= plen; }
            else { px = 1.0f; py = 0.0f; }
            float ah = 10.0f;
            LineVertex h1{ {ex - dx * ah + px * 5.0f, ey - dy * ah + py * 5.0f, ez - dz * ah}, {1.0f, 0.85f, 0.15f, 1.0f} };
            LineVertex h2{ {ex - dx * ah - px * 5.0f, ey - dy * ah - py * 5.0f, ez - dz * ah}, {1.0f, 0.85f, 0.15f, 1.0f} };
            out.push_back(b); out.push_back(h1);
            out.push_back(b); out.push_back(h2);
        }
    }

    static void BuildEntityLinkLines(const CVoxelWorld& world, std::vector<LineVertex>& outEntityLinkLines) {
        outEntityLinkLines.clear();
        for (const CVoxelEntity* ent : world.m_vecEntities) {
            if (!ent) continue;
            for (int i = 0; i < 5; ++i) {
                AppendEntityLinkLine(ent->m_vxlCoords, ent->m_iEncodedCoordsSend[i], outEntityLinkLines);
            }
        }
    }

    static void BuildWorldMeshFromSnapshot(const WorldMeshSnapshot& world,
                                           const RegistryMeshView& registry,
                                           BuiltWorldMeshData& out) {
        auto& outVertices = out.vertices;
        auto& outChunks = out.chunks;
        auto& outMdlInstances = out.mdlInstances;
        auto& outSpecialOpaqueVerts = out.specialOpaqueVerts;
        auto& outAlphaVerts = out.specialAlphaVerts;
        auto& outEntityLinkLines = out.entityLinkLines;
        std::vector<BillboardInstance> outBillboards;

        outVertices.clear();
        outChunks.clear();
        outMdlInstances.clear();
        outSpecialOpaqueVerts.clear();
        outAlphaVerts.clear();
        out.bbAlpha.clear();
        out.bbAdd.clear();
        outEntityLinkLines.clear();
        out.mdlBatches.clear();

        out.boundsMin[0] = out.boundsMin[1] = out.boundsMin[2] = 0.0f;
        out.boundsMax[0] = out.boundsMax[1] = out.boundsMax[2] = 0.0f;
        bool hasAnyGeometry = false;

        if (world.chunks.empty()) return;

        outChunks.reserve(world.chunks.size());
        outVertices.reserve(256 * 1024);

        static constexpr int dirs[6][3] = {
            { 1, 0, 0}, {-1, 0, 0}, { 0, 1, 0}, { 0,-1, 0}, { 0, 0, 1}, { 0, 0,-1}
        };
        static constexpr uint32_t quadIdx[6] = { 0, 1, 2, 0, 2, 3 };
        // GoldSrc MDL forward offset (+90 deg): rot=0->+pi/2, rot=1->-pi/2, rot=2->0, rot=3->pi
        static constexpr float rotAngles[4] = { 1.57079633f, -1.57079633f, 0.0f, 3.14159265f };

        auto isCoordActivated = [&](int wx, int wy, int wz) -> bool {
            if (world.activatedCoords.empty()) return false;
            vxl3_t c{ wx, wy, wz };
            if (world.activatedCoords.count(EncodeCoords(&c))) return true;
            vxl3_t root{};
            CVoxelProp* rp = nullptr;
            uint16_t rr = 0;
            if (world.ResolveMultiBlockRoot(c, root, rp, rr)) {
                return world.activatedCoords.count(EncodeCoords(&root)) != 0;
            }
            return false;
        };

        auto expandBounds = [&](float minX, float minY, float minZ, float maxX, float maxY, float maxZ) {
            if (!hasAnyGeometry) {
                out.boundsMin[0] = minX; out.boundsMin[1] = minY; out.boundsMin[2] = minZ;
                out.boundsMax[0] = maxX; out.boundsMax[1] = maxY; out.boundsMax[2] = maxZ;
                hasAnyGeometry = true;
            } else {
                out.boundsMin[0] = std::min(out.boundsMin[0], minX);
                out.boundsMin[1] = std::min(out.boundsMin[1], minY);
                out.boundsMin[2] = std::min(out.boundsMin[2], minZ);
                out.boundsMax[0] = std::max(out.boundsMax[0], maxX);
                out.boundsMax[1] = std::max(out.boundsMax[1], maxY);
                out.boundsMax[2] = std::max(out.boundsMax[2], maxZ);
            }
        };

        auto inWorldBounds = [](int wx, int wy, int wz) -> bool {
            return wx >= 0 && wx < kWorldMaxX &&
                   wy >= 0 && wy < kWorldMaxY &&
                   wz >= 0 && wz < kWorldMaxZ;
        };

        auto sampleBlock = [&](const WorldMeshSnapshot::ChunkSnap& chunk, const vxl3_t& base, int lx, int ly, int lz) -> uint16_t {
            int wx = base.x + lx;
            int wy = base.y + ly;
            int wz = base.z + lz;
            if (!inWorldBounds(wx, wy, wz)) return 0;
            if (lx >= 0 && lx < 16 && ly >= 0 && ly < 16 && lz >= 0 && lz < 16) {
                return chunk.raw[256 * lz + 16 * ly + lx] & VXL_PROP_BIT;
            }
            vxl3_t worldNeighbor{ wx, wy, wz };
            return world.GetVoxelBlock(worldNeighbor) & VXL_PROP_BIT;
        };

        struct FaceCell {
            bool valid = false;
            uint16_t texID = 0;
            uint8_t ao = 3;
            bool operator==(const FaceCell& o) const {
                return valid == o.valid && texID == o.texID && ao == o.ao;
            }
        };

        for (const auto& chunk : world.chunks) {
            const vxl3_t base{
                chunk.startCoords.x * 16,
                chunk.startCoords.y * 16,
                chunk.startCoords.z * 16
            };
            if (!inWorldBounds(base.x, base.y, base.z)) continue;

            uint32_t firstVertex = static_cast<uint32_t>(outVertices.size());

            // Pass 1: Collect MDL prop instances, billboards, and special geometry
            for (int z = 0; z < 16; ++z) {
                for (int y = 0; y < 16; ++y) {
                    for (int x = 0; x < 16; ++x) {
                        int wx = base.x + x;
                        int wy = base.y + y;
                        int wz = base.z + z;
                        if (!inWorldBounds(wx, wy, wz)) continue;
                        uint16_t raw = chunk.raw[256 * z + 16 * y + x];
                        uint16_t blockId = raw & VXL_PROP_BIT;
                        if (blockId == 0) continue;

                        CVoxelProp* prop = CVoxelProp::GetVoxelProp(blockId);
                        uint16_t rot = (raw >> 12) & 0x3u;
                        bool isActivated = isCoordActivated(wx, wy, wz);
                        if (isActivated && prop &&
                            (prop->m_iEntityType == VoxelEntityType::BREAKABLE ||
                             prop->m_iEntityType == VoxelEntityType::BREAKABLE_PROP)) {
                            continue;
                        }

                        // MDL props (only root blocks, not invisible __FAKE_* dummies)
                        if (prop && prop->m_iIsDummyBlock == 0) {
                            if (auto it = registry.propToMdlIdx.find(blockId); it != registry.propToMdlIdx.end()) {
                                float yaw = rotAngles[rot];
                                if (isActivated && prop->m_iEntityType == VoxelEntityType::DOOR) {
                                    yaw += 1.57079633f;
                                }
                                float px = (static_cast<float>(wx) + 0.5f) * kBlockUnits;
                                float py = (static_cast<float>(wy) + 0.5f) * kBlockUnits;
                                float pz = static_cast<float>(wz) * kBlockUnits;
                                float scale = 1.0f;
                                float alpha = 1.0f;
                                float c = std::cos(yaw), s = std::sin(yaw);
                                px -= prop->m_flPivot[0] * c - prop->m_flPivot[1] * s;
                                py -= prop->m_flPivot[0] * s + prop->m_flPivot[1] * c;
                                pz -= prop->m_flPivot[2];
                                if (prop->m_iSize > 0) scale = prop->m_iSize / 100.0f;
                                if (prop->m_iAlpha > 0) alpha = prop->m_iAlpha / 255.0f;

                                MdlInstanceGPU inst{};
                                inst.posAndYaw[0] = px;
                                inst.posAndYaw[1] = py;
                                inst.posAndYaw[2] = pz;
                                inst.posAndYaw[3] = yaw;
                                inst.scaleAlphaMesh[0] = scale;
                                inst.scaleAlphaMesh[1] = alpha;
                                uint32_t meshIdxU = static_cast<uint32_t>(std::max(0, it->second));
                                std::memcpy(&inst.scaleAlphaMesh[2], &meshIdxU, sizeof(uint32_t));
                                inst.scaleAlphaMesh[3] = world.fullbright ? 1.0f : 0.0f;

                                outMdlInstances.push_back(inst);
                                expandBounds(px - 20.0f, py - 20.0f, pz, px + 20.0f, py + 20.0f, pz + kBlockUnits);
                            }
                        }

                        if (!prop) continue;

                        // Billboards
                        if (prop->m_bDisplayType == VoxelDisplayType::BILLBOARD ||
                            prop->m_bDisplayType == VoxelDisplayType::MDL_AND_BILLBOARD) {
                            BillboardInstance bb{};
                            bb.pos[0] = (static_cast<float>(wx) + 0.5f) * kBlockUnits;
                            bb.pos[1] = (static_cast<float>(wy) + 0.5f) * kBlockUnits;
                            bb.pos[2] = (static_cast<float>(wz) + 0.5f) * kBlockUnits + prop->m_billboard.flBB_ZUP;
                            bb.width = std::max(4.0f, prop->m_billboard.flWidth);
                            bb.height = std::max(4.0f, prop->m_billboard.flHeight);
                            auto bIt = registry.propToBillboardTexID.find(blockId);
                            bb.texID = (bIt != registry.propToBillboardTexID.end()) ? bIt->second : 0u;
                            bb.gridW = static_cast<uint32_t>(std::max(1, prop->m_billboard.iNum_Grid_W));
                            bb.gridH = static_cast<uint32_t>(std::max(1, prop->m_billboard.iNum_Grid_H));
                            bb.gridIdx = static_cast<uint32_t>(std::max(0, prop->m_billboard.iGird));
                            bb.blendMode = static_cast<uint32_t>(prop->m_billboard.iBlend);
                            bb.bbType = static_cast<uint32_t>(prop->m_billboard.iBB_Type);
                            outBillboards.push_back(bb);
                            expandBounds(bb.pos[0] - bb.width * 0.5f, bb.pos[1] - bb.width * 0.5f, bb.pos[2] - bb.height * 0.5f,
                                         bb.pos[0] + bb.width * 0.5f, bb.pos[1] + bb.width * 0.5f, bb.pos[2] + bb.height * 0.5f);
                            if (prop->m_bDisplayType == VoxelDisplayType::BILLBOARD) continue;
                        }

                        if (registry.propToMdlIdx.find(blockId) != registry.propToMdlIdx.end()) continue;
                        if (prop->m_bDisplayType == VoxelDisplayType::NONE ||
                            prop->m_bDisplayType == VoxelDisplayType::DEBUG ||
                            prop->m_bDisplayType == VoxelDisplayType::BOX_LINE ||
                            prop->m_bDisplayType == VoxelDisplayType::BOX_LINE_DIR) {
                            continue;
                        }

                        // Skip invisible placeholder dummies (no display material)
                        if (prop->m_iIsDummyBlock != 0 && prop->m_pMatFace[0] == 0 &&
                            prop->m_bDisplayType != VoxelDisplayType::SURF23_SUB) {
                            continue;
                        }

                        const bool isTranslucent = IsTranslucentBlock(prop, registry);
                        auto& dstSpecial = isTranslucent ? outAlphaVerts : outSpecialOpaqueVerts;

                        const uint16_t facingRot = rot ^ 1u;
                        static constexpr uint16_t kRotCW90[4] = { 2, 3, 1, 0 }; // R(facingRot) * R(2)
                        switch (prop->m_bDisplayType) {
                            case VoxelDisplayType::SLAB: {
                                // Stair/slab rotation states (3-bit aux):
                                // aux=0 (default): bottom 1/3 occupied [0, 1/3]
                                // aux=1: bottom 2/3 occupied [0, 2/3]
                                // aux=2: full 3/3 occupied [0, 1]
                                // aux=3: bottom 1/3 empty (top 2/3 occupied) [1/3, 1]
                                // aux=4: bottom 2/3 empty (top 1/3 occupied) [2/3, 1]
                                uint16_t slabAux = (raw >> 12) & 0x7u;
                                float z0 = 0.0f, z1 = 1.0f / 3.0f;
                                if (slabAux == 1) {
                                    z0 = 0.0f; z1 = 2.0f / 3.0f;
                                } else if (slabAux == 2) {
                                    z0 = 0.0f; z1 = 1.0f;
                                } else if (slabAux == 3) {
                                    z0 = 1.0f / 3.0f; z1 = 1.0f;
                                } else if (slabAux == 4) {
                                    z0 = 2.0f / 3.0f; z1 = 1.0f;
                                } else if (prop->m_iMoveType == VoxelMoveType::SLAB_1) {
                                    z0 = 2.0f / 3.0f; z1 = 1.0f;
                                }
                                EmitBoxGeometry(outSpecialOpaqueVerts, wx, wy, wz, 0,
                                                0.0f, 0.0f, z0,
                                                1.0f, 1.0f, z1,
                                                prop, registry, false, nullptr, &world, world.fullbright, &outAlphaVerts);
                                expandBounds(wx * kBlockUnits, wy * kBlockUnits, wz * kBlockUnits,
                                             (wx + 1) * kBlockUnits, (wy + 1) * kBlockUnits, (wz + 1) * kBlockUnits);
                                break;
                            }
                            case VoxelDisplayType::SLOPE:
                            case VoxelDisplayType::WATER_SLOPE:
                                EmitSlopeGeometry(dstSpecial, wx, wy, wz, facingRot, false, prop, registry, world.fullbright);
                                expandBounds(wx * kBlockUnits, wy * kBlockUnits, wz * kBlockUnits,
                                             (wx + 1) * kBlockUnits, (wy + 1) * kBlockUnits, (wz + 1) * kBlockUnits);
                                break;
                            case VoxelDisplayType::REVERSED_SLOPE:
                                EmitSlopeGeometry(dstSpecial, wx, wy, wz, facingRot, true, prop, registry, world.fullbright);
                                expandBounds(wx * kBlockUnits, wy * kBlockUnits, wz * kBlockUnits,
                                             (wx + 1) * kBlockUnits, (wy + 1) * kBlockUnits, (wz + 1) * kBlockUnits);
                                break;
                            case VoxelDisplayType::FENCE_A0:
                                // Center-aligned single panel
                                EmitBoxGeometry(outSpecialOpaqueVerts, wx, wy, wz, facingRot,
                                                0.0f, 0.375f, 0.0f, 1.0f, 0.625f, 1.0f,
                                                prop, registry, false, nullptr, &world, world.fullbright, &outAlphaVerts);
                                expandBounds(wx * kBlockUnits, wy * kBlockUnits, wz * kBlockUnits,
                                             (wx + 1) * kBlockUnits, (wy + 1) * kBlockUnits, (wz + 1) * kBlockUnits);
                                break;
                            case VoxelDisplayType::FENCE_A1:
                                // Center-aligned cross shape (2 perpendicular panels, rotated together)
                                EmitBoxGeometry(outSpecialOpaqueVerts, wx, wy, wz, facingRot,
                                                0.0f, 0.375f, 0.0f, 1.0f, 0.625f, 1.0f,
                                                prop, registry, false, nullptr, &world, world.fullbright, &outAlphaVerts);
                                EmitBoxGeometry(outSpecialOpaqueVerts, wx, wy, wz, kRotCW90[facingRot & 3u],
                                                0.0f, 0.375f, 0.0005f, 1.0f, 0.625f, 0.9995f,
                                                prop, registry, false, nullptr, &world, world.fullbright, &outAlphaVerts);
                                expandBounds(wx * kBlockUnits, wy * kBlockUnits, wz * kBlockUnits,
                                             (wx + 1) * kBlockUnits, (wy + 1) * kBlockUnits, (wz + 1) * kBlockUnits);
                                break;
                            case VoxelDisplayType::FENCE_B0:
                                // Side-aligned single panel
                                EmitBoxGeometry(outSpecialOpaqueVerts, wx, wy, wz, facingRot,
                                                0.0f, 0.75f, 0.0f, 1.0f, 1.0f, 1.0f,
                                                prop, registry, false, nullptr, &world, world.fullbright, &outAlphaVerts);
                                expandBounds(wx * kBlockUnits, wy * kBlockUnits, wz * kBlockUnits,
                                             (wx + 1) * kBlockUnits, (wy + 1) * kBlockUnits, (wz + 1) * kBlockUnits);
                                break;
                            case VoxelDisplayType::FENCE_B1: {
                                // Corner-aligned L shape (2 joined side panels, rotated together)
                                bool skip1[6] = { true, false, false, false, false, false };
                                bool skip2[6] = { false, true, false, false, false, false };
                                EmitBoxGeometry(outSpecialOpaqueVerts, wx, wy, wz, facingRot,
                                                0.0f, 0.75f, 0.0f, 1.0f, 1.0f, 1.0f,
                                                prop, registry, false, skip1, &world, world.fullbright, &outAlphaVerts);
                                EmitBoxGeometry(outSpecialOpaqueVerts, wx, wy, wz, kRotCW90[facingRot & 3u],
                                                0.0f, 0.75f, 0.0005f, 1.0f, 1.0f, 0.9995f,
                                                prop, registry, false, skip2, &world, world.fullbright, &outAlphaVerts);
                                expandBounds(wx * kBlockUnits, wy * kBlockUnits, wz * kBlockUnits,
                                             (wx + 1) * kBlockUnits, (wy + 1) * kBlockUnits, (wz + 1) * kBlockUnits);
                                break;
                            }
                            case VoxelDisplayType::LADDER:
                                EmitBoxGeometry(outSpecialOpaqueVerts, wx, wy, wz, facingRot,
                                                0.0f, 0.875f, 0.0f, 1.0f, 1.0f, 1.0f,
                                                prop, registry, false, nullptr, &world, world.fullbright, &outAlphaVerts);
                                expandBounds(wx * kBlockUnits, wy * kBlockUnits, wz * kBlockUnits,
                                             (wx + 1) * kBlockUnits, (wy + 1) * kBlockUnits, (wz + 1) * kBlockUnits);
                                break;
                            case VoxelDisplayType::WATER: {
                                bool skip[6]{};
                                for (int f = 0; f < 6; ++f) {
                                    uint16_t nb = sampleBlock(chunk, base, x + dirs[f][0], y + dirs[f][1], z + dirs[f][2]);
                                    if (nb == blockId || IsSolidOccluder(nb, registry)) skip[f] = true;
                                }
                                uint16_t above = sampleBlock(chunk, base, x, y, z + 1);
                                float topZ = (above == 0) ? 0.875f : 1.0f;
                                EmitBoxGeometry(outAlphaVerts, wx, wy, wz, 0,
                                                0.0f, 0.0f, 0.0f, 1.0f, 1.0f, topZ,
                                                prop, registry, false, skip, &world, world.fullbright);
                                expandBounds(wx * kBlockUnits, wy * kBlockUnits, wz * kBlockUnits,
                                             (wx + 1) * kBlockUnits, (wy + 1) * kBlockUnits, (wz + 1) * kBlockUnits);
                                break;
                            }
                            case VoxelDisplayType::SURF23:
                            case VoxelDisplayType::SURF23_SUB: {
                                if (prop->m_iMoveType == VoxelMoveType::BOX) {
                                    bool skip[6]{};
                                    for (int f = 0; f < 6; ++f) {
                                        uint16_t nb = sampleBlock(chunk, base, x + dirs[f][0], y + dirs[f][1], z + dirs[f][2]);
                                        if (IsSolidOccluder(nb, registry)) skip[f] = true;
                                    }
                                    EmitBoxGeometry(outSpecialOpaqueVerts, wx, wy, wz, rot,
                                                    0.0f, 0.0f, 0.0f, 1.0f, 1.0f, 1.0f,
                                                    prop, registry, false, skip, &world, world.fullbright);
                                } else {
                                    EmitSlopeGeometry(outSpecialOpaqueVerts, wx, wy, wz, facingRot, false, prop, registry, world.fullbright);
                                }
                                expandBounds(wx * kBlockUnits, wy * kBlockUnits, wz * kBlockUnits,
                                             (wx + 1) * kBlockUnits, (wy + 1) * kBlockUnits, (wz + 1) * kBlockUnits);
                                break;
                            }
                            case VoxelDisplayType::BOX:
                            case VoxelDisplayType::BOX_ROT:
                            case VoxelDisplayType::BOX_ROT_LATER: {
                                bool hasGrid = false;
                                for (int f = 0; f < 6; ++f) {
                                    int mf = prop->m_pMatFace[f];
                                    if (mf > 0 && static_cast<size_t>(mf) < CVoxelProp::g_vecPropMatFaces.size()) {
                                        const auto* face = CVoxelProp::g_vecPropMatFaces[mf];
                                        if (face && (face->m_iGirdStep_W > 1 || face->m_iGirdStep_H > 1)) {
                                            hasGrid = true;
                                            break;
                                        }
                                    }
                                }
                                bool forceFullbright = world.fullbright || (isActivated && (prop->m_iEntityType == VoxelEntityType::LIGHT_ONOFF));
                                if (isTranslucent || rot != 0 || hasGrid || prop->m_iIsDummyBlock != 0 || forceFullbright) {
                                    bool skip[6]{};
                                    for (int f = 0; f < 6; ++f) {
                                        uint16_t nb = sampleBlock(chunk, base, x + dirs[f][0], y + dirs[f][1], z + dirs[f][2]);
                                        if (IsSolidOccluder(nb, registry) || (isTranslucent && nb == blockId)) {
                                            skip[f] = true;
                                        }
                                    }
                                    // Map world faces to local faces when rotated by rot
                                    bool localSkip[6]{};
                                    for (int wf = 0; wf < 6; ++wf) {
                                        if (!skip[wf]) continue;
                                        if (wf >= 4) localSkip[wf] = true;
                                        else {
                                            int slot = WorldFaceToMatSlot(wf, rot);
                                            int lf = (slot == 4) ? 0 : (slot == 5) ? 1 : (slot == 2) ? 2 : 3;
                                            localSkip[lf] = true;
                                        }
                                    }
                                    EmitBoxGeometry(outSpecialOpaqueVerts, wx, wy, wz, rot,
                                                    0.0f, 0.0f, 0.0f, 1.0f, 1.0f, 1.0f,
                                                    prop, registry, hasGrid, localSkip, &world, forceFullbright, &outAlphaVerts);
                                    expandBounds(wx * kBlockUnits, wy * kBlockUnits, wz * kBlockUnits,
                                                 (wx + 1) * kBlockUnits, (wy + 1) * kBlockUnits, (wz + 1) * kBlockUnits);
                                }
                                break;
                            }
                            default:
                                break;
                        }
                    }
                }
            }

            // Pass 2: Greedy meshing for standard opaque, non-rotated, single-block cubes
            if (!world.fullbright) {
            FaceCell mask[16][16];
            for (int f = 0; f < 6; ++f) {
                for (int d = 0; d < 16; ++d) {
                    for (int v = 0; v < 16; ++v) {
                        for (int u = 0; u < 16; ++u) {
                            mask[v][u] = FaceCell{};

                            int x = 0, y = 0, z = 0;
                            if (f == 0 || f == 1) { x = d; y = u; z = v; }
                            else if (f == 2 || f == 3) { x = u; y = d; z = v; }
                            else { x = u; y = v; z = d; }

                            if (!inWorldBounds(base.x + x, base.y + y, base.z + z)) continue;

                            uint16_t raw = chunk.raw[256 * z + 16 * y + x];
                            uint16_t blockId = raw & VXL_PROP_BIT;
                            if (blockId == 0) continue;

                            if (registry.propToMdlIdx.find(blockId) != registry.propToMdlIdx.end()) continue;

                            CVoxelProp* prop = CVoxelProp::GetVoxelProp(blockId);
                            uint16_t rot = (raw >> 12) & 0x3u;
                            if (prop) {
                                if (prop->m_iIsDummyBlock != 0) continue;
                                if (prop->m_bDisplayType != VoxelDisplayType::BOX &&
                                    prop->m_bDisplayType != VoxelDisplayType::BOX_ROT &&
                                    prop->m_bDisplayType != VoxelDisplayType::BOX_ROT_LATER) {
                                    continue;
                                }
                                if (rot != 0 || IsTranslucentBlock(prop, registry)) continue;
                                bool isActivated = isCoordActivated(base.x + x, base.y + y, base.z + z);
                                if (isActivated && (prop->m_iEntityType == VoxelEntityType::BREAKABLE ||
                                                    prop->m_iEntityType == VoxelEntityType::BREAKABLE_PROP ||
                                                    prop->m_iEntityType == VoxelEntityType::LIGHT_ONOFF)) {
                                    continue;
                                }
                                bool hasGrid = false;
                                for (int sf = 0; sf < 6; ++sf) {
                                    int mf = prop->m_pMatFace[sf];
                                    if (mf > 0 && static_cast<size_t>(mf) < CVoxelProp::g_vecPropMatFaces.size()) {
                                        const auto* face = CVoxelProp::g_vecPropMatFaces[mf];
                                        if (face && (face->m_iGirdStep_W > 1 || face->m_iGirdStep_H > 1)) {
                                            hasGrid = true;
                                            break;
                                        }
                                    }
                                }
                                if (hasGrid) continue;
                            }

                            int nx = x + dirs[f][0];
                            int ny = y + dirs[f][1];
                            int nz = z + dirs[f][2];
                            uint16_t neighborBlock = sampleBlock(chunk, base, nx, ny, nz);
                            if (IsSolidOccluder(neighborBlock, registry)) continue;

                            uint16_t texID = 0;
                            if (prop) {
                                int slot = WorldFaceToMatSlot(f, 0);
                                int matFaceIdx = ResolveMatFaceIndex(prop, slot);
                                if (matFaceIdx > 0 && static_cast<size_t>(matFaceIdx) < registry.matFaceToTexID.size()) {
                                    texID = registry.matFaceToTexID[matFaceIdx];
                                }
                            }

                            uint8_t ao = 3;
                            if (f != 4 && f != 5) {
                                uint16_t aboveNeighbor = sampleBlock(chunk, base, nx, ny, nz + 1);
                                if (IsSolidOccluder(aboveNeighbor, registry)) ao = 2;
                            }

                            mask[v][u] = FaceCell{ true, texID, ao };
                        }
                    }

                    for (int v = 0; v < 16; ++v) {
                        for (int u = 0; u < 16;) {
                            const FaceCell cell = mask[v][u];
                            if (!cell.valid) { ++u; continue; }

                            int w = 1;
                            while (u + w < 16 && mask[v][u + w] == cell) ++w;

                            int h = 1;
                            bool done = false;
                            while (v + h < 16 && !done) {
                                for (int k = 0; k < w; ++k) {
                                    if (!(mask[v + h][u + k] == cell)) { done = true; break; }
                                }
                                if (!done) ++h;
                            }

                            uint32_t corners[4][3]{};
                            const uint32_t ud = static_cast<uint32_t>(d);
                            const uint32_t uu = static_cast<uint32_t>(u);
                            const uint32_t uv = static_cast<uint32_t>(v);
                            const uint32_t uw = static_cast<uint32_t>(w);
                            const uint32_t uh = static_cast<uint32_t>(h);

                            uint32_t uvs[4][2]{};
                            if (f < 4) {
                                uvs[0][0] = 0u; uvs[0][1] = uh;
                                uvs[1][0] = uw; uvs[1][1] = uh;
                                uvs[2][0] = uw; uvs[2][1] = 0u;
                                uvs[3][0] = 0u; uvs[3][1] = 0u;
                            } else {
                                uvs[0][0] = 0u; uvs[0][1] = 0u;
                                uvs[1][0] = uw; uvs[1][1] = 0u;
                                uvs[2][0] = uw; uvs[2][1] = uh;
                                uvs[3][0] = 0u; uvs[3][1] = uh;
                            }

                            switch (f) {
                                case 0:
                                    corners[0][0] = ud + 1; corners[0][1] = uu;      corners[0][2] = uv;
                                    corners[1][0] = ud + 1; corners[1][1] = uu + uw; corners[1][2] = uv;
                                    corners[2][0] = ud + 1; corners[2][1] = uu + uw; corners[2][2] = uv + uh;
                                    corners[3][0] = ud + 1; corners[3][1] = uu;      corners[3][2] = uv + uh;
                                    break;
                                case 1:
                                    corners[0][0] = ud;     corners[0][1] = uu + uw; corners[0][2] = uv;
                                    corners[1][0] = ud;     corners[1][1] = uu;      corners[1][2] = uv;
                                    corners[2][0] = ud;     corners[2][1] = uu;      corners[2][2] = uv + uh;
                                    corners[3][0] = ud;     corners[3][1] = uu + uw; corners[3][2] = uv + uh;
                                    break;
                                case 2:
                                    corners[0][0] = uu + uw; corners[0][1] = ud + 1; corners[0][2] = uv;
                                    corners[1][0] = uu;      corners[1][1] = ud + 1; corners[1][2] = uv;
                                    corners[2][0] = uu;      corners[2][1] = ud + 1; corners[2][2] = uv + uh;
                                    corners[3][0] = uu + uw; corners[3][1] = ud + 1; corners[3][2] = uv + uh;
                                    break;
                                case 3:
                                    corners[0][0] = uu;      corners[0][1] = ud;     corners[0][2] = uv;
                                    corners[1][0] = uu + uw; corners[1][1] = ud;     corners[1][2] = uv;
                                    corners[2][0] = uu + uw; corners[2][1] = ud;     corners[2][2] = uv + uh;
                                    corners[3][0] = uu;      corners[3][1] = ud;     corners[3][2] = uv + uh;
                                    break;
                                case 4:
                                    corners[0][0] = uu;      corners[0][1] = uv;      corners[0][2] = ud + 1;
                                    corners[1][0] = uu + uw; corners[1][1] = uv;      corners[1][2] = ud + 1;
                                    corners[2][0] = uu + uw; corners[2][1] = uv + uh; corners[2][2] = ud + 1;
                                    corners[3][0] = uu;      corners[3][1] = uv + uh; corners[3][2] = ud + 1;
                                    break;
                                case 5:
                                    corners[0][0] = uu;      corners[0][1] = uv + uh; corners[0][2] = ud;
                                    corners[1][0] = uu + uw; corners[1][1] = uv + uh; corners[1][2] = ud;
                                    corners[2][0] = uu + uw; corners[2][1] = uv;      corners[2][2] = ud;
                                    corners[3][0] = uu;      corners[3][1] = uv;      corners[3][2] = ud;
                                    break;
                            }

                            for (int i = 0; i < 6; ++i) {
                                uint32_t vi = quadIdx[i];
                                outVertices.push_back(PackedVoxelVertex::Pack(
                                    corners[vi][0], corners[vi][1], corners[vi][2],
                                    static_cast<uint32_t>(f), cell.ao, cell.texID,
                                    uvs[vi][0], uvs[vi][1]
                                ));
                            }

                            for (int dy = 0; dy < h; ++dy) {
                                for (int dx = 0; dx < w; ++dx) {
                                    mask[v + dy][u + dx].valid = false;
                                }
                            }
                            u += w;
                        }
                    }
                }
            }
            } // !world.fullbright

            uint32_t vCount = static_cast<uint32_t>(outVertices.size()) - firstVertex;
            if (vCount > 0) {
                ChunkGPUData gpuChunk{};
                gpuChunk.aabbMin[0] = static_cast<float>(base.x) * kBlockUnits;
                gpuChunk.aabbMin[1] = static_cast<float>(base.y) * kBlockUnits;
                gpuChunk.aabbMin[2] = static_cast<float>(base.z) * kBlockUnits;
                std::memcpy(&gpuChunk.aabbMin[3], &firstVertex, sizeof(uint32_t));

                gpuChunk.aabbMax[0] = static_cast<float>(base.x + 16) * kBlockUnits;
                gpuChunk.aabbMax[1] = static_cast<float>(base.y + 16) * kBlockUnits;
                gpuChunk.aabbMax[2] = static_cast<float>(base.z + 16) * kBlockUnits;
                std::memcpy(&gpuChunk.aabbMax[3], &vCount, sizeof(uint32_t));

                outChunks.push_back(gpuChunk);
                expandBounds(gpuChunk.aabbMin[0], gpuChunk.aabbMin[1], gpuChunk.aabbMin[2],
                             gpuChunk.aabbMax[0], gpuChunk.aabbMax[1], gpuChunk.aabbMax[2]);
            }
        }

        // Pass 3: Entity link lines (sender -> receiver)
        for (const auto& ent : world.entityLinks) {
            for (int i = 0; i < 5; ++i) {
                AppendEntityLinkLine(ent.coords, ent.send[i], outEntityLinkLines);
            }
        }

        // Split billboards by blend mode
        for (const auto& bb : outBillboards) {
            if (bb.blendMode == static_cast<uint32_t>(VoxelBlendType::TRANS_ADD)) out.bbAdd.push_back(bb);
            else out.bbAlpha.push_back(bb);
        }

        // Sort MDL instances by meshIdx and build draw batches
        if (!outMdlInstances.empty()) {
            std::sort(outMdlInstances.begin(), outMdlInstances.end(), [](const MdlInstanceGPU& a, const MdlInstanceGPU& b) {
                uint32_t ma = 0, mb = 0;
                std::memcpy(&ma, &a.scaleAlphaMesh[2], 4);
                std::memcpy(&mb, &b.scaleAlphaMesh[2], 4);
                return ma < mb;
            });

            uint32_t i = 0;
            while (i < outMdlInstances.size()) {
                uint32_t meshIdx = 0;
                std::memcpy(&meshIdx, &outMdlInstances[i].scaleAlphaMesh[2], 4);
                uint32_t j = i + 1;
                while (j < outMdlInstances.size()) {
                    uint32_t nextIdx = 0;
                    std::memcpy(&nextIdx, &outMdlInstances[j].scaleAlphaMesh[2], 4);
                    if (nextIdx != meshIdx) break;
                    ++j;
                }
                if (meshIdx < registry.mdlMeshes.size() && registry.mdlMeshes[meshIdx].vertexCount > 0) {
                    MdlDrawBatch batch{};
                    batch.firstVertex = registry.mdlMeshes[meshIdx].firstVertex;
                    batch.vertexCount = registry.mdlMeshes[meshIdx].vertexCount;
                    batch.firstInstance = i;
                    batch.instanceCount = j - i;
                    out.mdlBatches.push_back(batch);
                }
                i = j;
            }
        }
    }
};
