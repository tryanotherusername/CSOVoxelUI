#pragma once
#include "core/VoxelWorld.h"
#include "core/VoxelChunk.h"
#include "core/VoxelProp.h"
#include "VoxelAssetRegistry.h"
#include <algorithm>
#include <cstdint>
#include <cstring>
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

struct ChunkGPUData {
    float aabbMin[4]; // xyz = chunk world min (GoldSrc units), w = uintBitsToFloat(firstVertex)
    float aabbMax[4]; // xyz = chunk world max (GoldSrc units), w = uintBitsToFloat(vertexCount)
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

    static bool IsSolidOccluder(uint16_t blockId, const VoxelAssetRegistry& registry) {
        if (blockId == 0) return false;
        if (registry.propToMdlIdx.find(blockId) != registry.propToMdlIdx.end()) return false;
        CVoxelProp* prop = CVoxelProp::GetVoxelProp(blockId);
        if (!prop) return false;
        if (prop->m_iIsDummyBlock != 0) return false;
        switch (prop->m_bDisplayType) {
            case VoxelDisplayType::BOX:
            case VoxelDisplayType::BOX_ROT:
            case VoxelDisplayType::BOX_ROT_LATER:
                return (prop->m_iAlpha <= 0 || prop->m_iAlpha >= 255);
            default:
                return false;
        }
    }

    static void BuildWorldMesh(const CVoxelWorld& world,
                               const VoxelAssetRegistry& registry,
                               std::vector<PackedVoxelVertex>& outVertices,
                               std::vector<ChunkGPUData>& outChunks,
                               std::vector<MdlInstanceGPU>& outMdlInstances,
                               float outBoundsMin[3],
                               float outBoundsMax[3]) {
        outVertices.clear();
        outChunks.clear();
        outMdlInstances.clear();

        outBoundsMin[0] = outBoundsMin[1] = outBoundsMin[2] = 0.0f;
        outBoundsMax[0] = outBoundsMax[1] = outBoundsMax[2] = 0.0f;
        bool hasAnyGeometry = false;

        if (!world.m_bLoaded || !world.m_pArrayChunks) return;

        outChunks.reserve(MAXCHUNKS);
        outVertices.reserve(256 * 1024);

        static constexpr int dirs[6][3] = {
            { 1, 0, 0}, {-1, 0, 0}, { 0, 1, 0}, { 0,-1, 0}, { 0, 0, 1}, { 0, 0,-1}
        };
        static constexpr uint32_t quadIdx[6] = { 0, 1, 2, 0, 2, 3 };
        static constexpr float rotAngles[4] = { 0.0f, 3.14159265f, 1.57079633f, -1.57079633f };

        auto expandBounds = [&](float minX, float minY, float minZ, float maxX, float maxY, float maxZ) {
            if (!hasAnyGeometry) {
                outBoundsMin[0] = minX; outBoundsMin[1] = minY; outBoundsMin[2] = minZ;
                outBoundsMax[0] = maxX; outBoundsMax[1] = maxY; outBoundsMax[2] = maxZ;
                hasAnyGeometry = true;
            } else {
                outBoundsMin[0] = std::min(outBoundsMin[0], minX);
                outBoundsMin[1] = std::min(outBoundsMin[1], minY);
                outBoundsMin[2] = std::min(outBoundsMin[2], minZ);
                outBoundsMax[0] = std::max(outBoundsMax[0], maxX);
                outBoundsMax[1] = std::max(outBoundsMax[1], maxY);
                outBoundsMax[2] = std::max(outBoundsMax[2], maxZ);
            }
        };

        auto inWorldBounds = [](int wx, int wy, int wz) -> bool {
            return wx >= 0 && wx < kWorldMaxX &&
                   wy >= 0 && wy < kWorldMaxY &&
                   wz >= 0 && wz < kWorldMaxZ;
        };

        auto sampleBlock = [&](const CVoxelChunk& chunk, const vxl3_t& base, int lx, int ly, int lz) -> uint16_t {
            int wx = base.x + lx;
            int wy = base.y + ly;
            int wz = base.z + lz;
            if (!inWorldBounds(wx, wy, wz)) return 0;
            if (lx >= 0 && lx < 16 && ly >= 0 && ly < 16 && lz >= 0 && lz < 16) {
                return chunk.m_pRawChunkData[256 * lz + 16 * ly + lx] & VXL_PROP_BIT;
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

        for (int cIdx = 0; cIdx < MAXCHUNKS; ++cIdx) {
            const CVoxelChunk& chunk = world.m_pArrayChunks[cIdx];
            if (!chunk.m_pRawChunkData) continue;

            const vxl3_t base{
                chunk.m_vecStartCoords.x * 16,
                chunk.m_vecStartCoords.y * 16,
                chunk.m_vecStartCoords.z * 16
            };
            if (!inWorldBounds(base.x, base.y, base.z)) continue;

            uint32_t firstVertex = static_cast<uint32_t>(outVertices.size());

            // Pass 1: Collect MDL prop instances in GoldSrc units (40 units per block)
            for (int z = 0; z < 16; ++z) {
                for (int y = 0; y < 16; ++y) {
                    for (int x = 0; x < 16; ++x) {
                        if (!inWorldBounds(base.x + x, base.y + y, base.z + z)) continue;
                        uint16_t raw = chunk.m_pRawChunkData[256 * z + 16 * y + x];
                        uint16_t blockId = raw & VXL_PROP_BIT;
                        if (blockId == 0) continue;

                        CVoxelProp* prop = CVoxelProp::GetVoxelProp(blockId);
                        if (prop && prop->m_iIsDummyBlock != 0) continue;

                        if (auto it = registry.propToMdlIdx.find(blockId); it != registry.propToMdlIdx.end()) {
                            uint16_t rot = (raw >> 12) & 0x3u;
                            float px = (static_cast<float>(base.x + x) + 0.5f) * kBlockUnits;
                            float py = (static_cast<float>(base.y + y) + 0.5f) * kBlockUnits;
                            float pz = static_cast<float>(base.z + z) * kBlockUnits;
                            float scale = 1.0f;
                            float alpha = 1.0f;
                            if (prop) {
                                px += prop->m_flPivot[0];
                                py += prop->m_flPivot[1];
                                pz += prop->m_flPivot[2];
                                if (prop->m_iSize > 0) scale = prop->m_iSize / 100.0f;
                                if (prop->m_iAlpha > 0) alpha = prop->m_iAlpha / 255.0f;
                            }

                            MdlInstanceGPU inst{};
                            inst.posAndYaw[0] = px;
                            inst.posAndYaw[1] = py;
                            inst.posAndYaw[2] = pz;
                            inst.posAndYaw[3] = rotAngles[rot];
                            inst.scaleAlphaMesh[0] = scale;
                            inst.scaleAlphaMesh[1] = alpha;
                            uint32_t meshIdxU = static_cast<uint32_t>(std::max(0, it->second));
                            std::memcpy(&inst.scaleAlphaMesh[2], &meshIdxU, sizeof(uint32_t));
                            inst.scaleAlphaMesh[3] = 0.0f;

                            outMdlInstances.push_back(inst);
                            expandBounds(px - 20.0f, py - 20.0f, pz, px + 20.0f, py + 20.0f, pz + kBlockUnits);
                        }
                    }
                }
            }

            // Pass 2: Greedy meshing (block combine + inner face reduction) for all 6 faces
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

                            uint16_t raw = chunk.m_pRawChunkData[256 * z + 16 * y + x];
                            uint16_t blockId = raw & VXL_PROP_BIT;
                            if (blockId == 0) continue;

                            if (registry.propToMdlIdx.find(blockId) != registry.propToMdlIdx.end()) continue;

                            CVoxelProp* prop = CVoxelProp::GetVoxelProp(blockId);
                            if (prop) {
                                if (prop->m_iIsDummyBlock != 0) continue;
                                if (prop->m_bDisplayType == VoxelDisplayType::NONE ||
                                    prop->m_bDisplayType == VoxelDisplayType::BILLBOARD) {
                                    continue;
                                }
                            }

                            // Inner face reduction: cull faces occluded by an adjacent solid block
                            int nx = x + dirs[f][0];
                            int ny = y + dirs[f][1];
                            int nz = z + dirs[f][2];
                            uint16_t neighborBlock = sampleBlock(chunk, base, nx, ny, nz);
                            if (IsSolidOccluder(neighborBlock, registry)) continue;

                            uint16_t texID = 0;
                            if (prop) {
                                int matFaceIdx = prop->m_pMatFace[f];
                                if (matFaceIdx <= 0) matFaceIdx = prop->m_pMatFace[0];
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

                    // Greedily combine adjacent coplanar faces with matching texID and AO
                    for (int v = 0; v < 16; ++v) {
                        for (int u = 0; u < 16;) {
                            const FaceCell cell = mask[v][u];
                            if (!cell.valid) {
                                ++u;
                                continue;
                            }

                            int w = 1;
                            while (u + w < 16 && mask[v][u + w] == cell) {
                                ++w;
                            }

                            int h = 1;
                            bool done = false;
                            while (v + h < 16 && !done) {
                                for (int k = 0; k < w; ++k) {
                                    if (!(mask[v + h][u + k] == cell)) {
                                        done = true;
                                        break;
                                    }
                                }
                                if (!done) ++h;
                            }

                            // Emit 1 combined quad (4 corners -> 2 triangles)
                            uint32_t corners[4][3]{};
                            const uint32_t ud = static_cast<uint32_t>(d);
                            const uint32_t uu = static_cast<uint32_t>(u);
                            const uint32_t uv = static_cast<uint32_t>(v);
                            const uint32_t uw = static_cast<uint32_t>(w);
                            const uint32_t uh = static_cast<uint32_t>(h);

                            // TgaLoader decodes top-to-bottom (v=0 top, v=1 bottom), while side faces
                            // have corners[0..1] at z=uv (bottom) and corners[2..3] at z=uv+uh (top).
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
                                case 0: // +X
                                    corners[0][0] = ud + 1; corners[0][1] = uu;      corners[0][2] = uv;
                                    corners[1][0] = ud + 1; corners[1][1] = uu + uw; corners[1][2] = uv;
                                    corners[2][0] = ud + 1; corners[2][1] = uu + uw; corners[2][2] = uv + uh;
                                    corners[3][0] = ud + 1; corners[3][1] = uu;      corners[3][2] = uv + uh;
                                    break;
                                case 1: // -X
                                    corners[0][0] = ud;     corners[0][1] = uu + uw; corners[0][2] = uv;
                                    corners[1][0] = ud;     corners[1][1] = uu;      corners[1][2] = uv;
                                    corners[2][0] = ud;     corners[2][1] = uu;      corners[2][2] = uv + uh;
                                    corners[3][0] = ud;     corners[3][1] = uu + uw; corners[3][2] = uv + uh;
                                    break;
                                case 2: // +Y
                                    corners[0][0] = uu + uw; corners[0][1] = ud + 1; corners[0][2] = uv;
                                    corners[1][0] = uu;      corners[1][1] = ud + 1; corners[1][2] = uv;
                                    corners[2][0] = uu;      corners[2][1] = ud + 1; corners[2][2] = uv + uh;
                                    corners[3][0] = uu + uw; corners[3][1] = ud + 1; corners[3][2] = uv + uh;
                                    break;
                                case 3: // -Y
                                    corners[0][0] = uu;      corners[0][1] = ud;     corners[0][2] = uv;
                                    corners[1][0] = uu + uw; corners[1][1] = ud;     corners[1][2] = uv;
                                    corners[2][0] = uu + uw; corners[2][1] = ud;     corners[2][2] = uv + uh;
                                    corners[3][0] = uu;      corners[3][1] = ud;     corners[3][2] = uv + uh;
                                    break;
                                case 4: // +Z (Top)
                                    corners[0][0] = uu;      corners[0][1] = uv;      corners[0][2] = ud + 1;
                                    corners[1][0] = uu + uw; corners[1][1] = uv;      corners[1][2] = ud + 1;
                                    corners[2][0] = uu + uw; corners[2][1] = uv + uh; corners[2][2] = ud + 1;
                                    corners[3][0] = uu;      corners[3][1] = uv + uh; corners[3][2] = ud + 1;
                                    break;
                                case 5: // -Z (Bottom)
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
    }
};
