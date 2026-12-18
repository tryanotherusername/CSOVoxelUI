#pragma once
#include "VoxelWorld.h"
#include "VoxelChunk.h"
#include "VoxelProp.h"
#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <fstream>
#include <string>
#include <vector>

class VoxelMapExporter {
public:
    static constexpr int kWorldMaxX = 384;
    static constexpr int kWorldMaxY = 384;
    static constexpr int kWorldMaxZ = 192;
    static constexpr int kOriginX = 192;
    static constexpr int kOriginY = 192;
    static constexpr int kOriginZ = 96;
    static constexpr int kBlockSize = 40;
    static constexpr int kMapMaxRange = 16384;

    static bool ExportToMap(const CVoxelWorld& world, const std::wstring& outPath, std::string& outError) {
        if (!world.m_bLoaded || !world.m_pArrayChunks) {
            outError = "No voxel world loaded.";
            return false;
        }

        std::ofstream ofs(outPath, std::ios::binary | std::ios::trunc);
        if (!ofs) {
            outError = "Failed to open output .map file for writing.";
            return false;
        }

        std::string sky = world.m_GlobalData.m_strSkyName.empty() ? "desert" : world.m_GlobalData.m_strSkyName;
        ofs << "{\n"
            << "\"classname\" \"worldspawn\"\n"
            << "\"mapversion\" \"220\"\n"
            << "\"skyname\" \"" << sky << "\"\n"
            << "\"MaxRange\" \"" << kMapMaxRange << "\"\n";

        struct WaterBrush { int x, y, z; std::string tex; };
        std::vector<WaterBrush> waterBrushes;
        struct PointEnt { std::string cls; int x, y, z; int r, g, b, inten; };
        std::vector<PointEnt> pointEnts;

        auto texNameFor = [](const CVoxelProp* prop, int slot = 0) -> std::string {
            if (!prop) return "DEFAULT";
            int mfIdx = prop->m_pMatFace[slot];
            if (mfIdx <= 0) mfIdx = prop->m_pMatFace[0];
            if (mfIdx > 0 && static_cast<size_t>(mfIdx) < CVoxelProp::g_vecPropMatFaces.size()) {
                const CVoxelPropMatFace* mf = CVoxelProp::g_vecPropMatFaces[mfIdx];
                if (mf && !mf->m_strTexture1.empty()) {
                    std::string s = mf->m_strTexture1;
                    size_t slash = s.find_last_of("/\\");
                    if (slash != std::string::npos) s = s.substr(slash + 1);
                    size_t dot = s.find_last_of('.');
                    if (dot != std::string::npos) s = s.substr(0, dot);
                    if (s.size() > 15) s.resize(15);
                    return s.empty() ? "DEFAULT" : s;
                }
            }
            return "DEFAULT";
        };

        auto isGreedySolidCube = [](uint16_t raw, const CVoxelProp* prop) -> bool {
            if ((raw & VXL_PROP_BIT) == 0) return false;
            if (!prop) return true;
            if (prop->m_iIsDummyBlock != 0 && prop->m_bDisplayType == VoxelDisplayType::NONE) return false;
            return (prop->m_bDisplayType == VoxelDisplayType::BOX ||
                    prop->m_bDisplayType == VoxelDisplayType::BOX_ROT ||
                    prop->m_bDisplayType == VoxelDisplayType::BOX_ROT_LATER);
        };

        auto emitBoxBrush = [&](int x0, int y0, int z0, int x1, int y1, int z1, const std::string& tex) {
            ofs << "{\n";
            // Top (+Z)
            ofs << "( " << x0 << " " << y1 << " " << z1 << " ) ( " << x1 << " " << y1 << " " << z1 << " ) ( " << x1 << " " << y0 << " " << z1 << " ) " << tex << " [ 1 0 0 0 ] [ 0 -1 0 0 ] 0 1 1\n";
            // Bottom (-Z)
            ofs << "( " << x0 << " " << y0 << " " << z0 << " ) ( " << x1 << " " << y0 << " " << z0 << " ) ( " << x1 << " " << y1 << " " << z0 << " ) " << tex << " [ 1 0 0 0 ] [ 0 -1 0 0 ] 0 1 1\n";
            // Left (-X)
            ofs << "( " << x0 << " " << y1 << " " << z1 << " ) ( " << x0 << " " << y0 << " " << z1 << " ) ( " << x0 << " " << y0 << " " << z0 << " ) " << tex << " [ 0 1 0 0 ] [ 0 0 -1 0 ] 0 1 1\n";
            // Right (+X)
            ofs << "( " << x1 << " " << y0 << " " << z1 << " ) ( " << x1 << " " << y1 << " " << z1 << " ) ( " << x1 << " " << y1 << " " << z0 << " ) " << tex << " [ 0 1 0 0 ] [ 0 0 -1 0 ] 0 1 1\n";
            // Front (+Y)
            ofs << "( " << x1 << " " << y1 << " " << z1 << " ) ( " << x0 << " " << y1 << " " << z1 << " ) ( " << x0 << " " << y1 << " " << z0 << " ) " << tex << " [ 1 0 0 0 ] [ 0 0 -1 0 ] 0 1 1\n";
            // Back (-Y)
            ofs << "( " << x0 << " " << y0 << " " << z1 << " ) ( " << x1 << " " << y0 << " " << z1 << " ) ( " << x1 << " " << y0 << " " << z0 << " ) " << tex << " [ 1 0 0 0 ] [ 0 0 -1 0 ] 0 1 1\n";
            ofs << "}\n";
        };

        auto emitSlopeBrush = [&](int gx, int gy, int gz, uint16_t rot, bool reversed, const std::string& tex) {
            int x0 = gx, x1 = gx + kBlockSize;
            int y0 = gy, y1 = gy + kBlockSize;
            int z0 = gz, z1 = gz + kBlockSize;
            ofs << "{\n";
            if (!reversed) {
                ofs << "( " << x0 << " " << y0 << " " << z0 << " ) ( " << x1 << " " << y0 << " " << z0 << " ) ( " << x1 << " " << y1 << " " << z0 << " ) " << tex << " [ 1 0 0 0 ] [ 0 -1 0 0 ] 0 1 1\n";
                ofs << "( " << x0 << " " << y1 << " " << z1 << " ) ( " << x0 << " " << y0 << " " << z1 << " ) ( " << x0 << " " << y0 << " " << z0 << " ) " << tex << " [ 0 1 0 0 ] [ 0 0 -1 0 ] 0 1 1\n";
                ofs << "( " << x1 << " " << y0 << " " << z1 << " ) ( " << x1 << " " << y1 << " " << z1 << " ) ( " << x1 << " " << y1 << " " << z0 << " ) " << tex << " [ 0 1 0 0 ] [ 0 0 -1 0 ] 0 1 1\n";
                if (rot == 1) {
                    ofs << "( " << x0 << " " << y0 << " " << z1 << " ) ( " << x1 << " " << y0 << " " << z1 << " ) ( " << x1 << " " << y0 << " " << z0 << " ) " << tex << " [ 1 0 0 0 ] [ 0 0 -1 0 ] 0 1 1\n";
                    ofs << "( " << x0 << " " << y0 << " " << z1 << " ) ( " << x1 << " " << y0 << " " << z1 << " ) ( " << x1 << " " << y1 << " " << z0 << " ) " << tex << " [ 1 0 0 0 ] [ 0 -1 0 0 ] 0 1 1\n";
                } else {
                    ofs << "( " << x1 << " " << y1 << " " << z1 << " ) ( " << x0 << " " << y1 << " " << z1 << " ) ( " << x0 << " " << y1 << " " << z0 << " ) " << tex << " [ 1 0 0 0 ] [ 0 0 -1 0 ] 0 1 1\n";
                    ofs << "( " << x0 << " " << y1 << " " << z1 << " ) ( " << x1 << " " << y1 << " " << z1 << " ) ( " << x1 << " " << y0 << " " << z0 << " ) " << tex << " [ 1 0 0 0 ] [ 0 -1 0 0 ] 0 1 1\n";
                }
            } else {
                ofs << "( " << x0 << " " << y1 << " " << z1 << " ) ( " << x1 << " " << y1 << " " << z1 << " ) ( " << x1 << " " << y0 << " " << z1 << " ) " << tex << " [ 1 0 0 0 ] [ 0 -1 0 0 ] 0 1 1\n";
                ofs << "( " << x0 << " " << y1 << " " << z1 << " ) ( " << x0 << " " << y0 << " " << z1 << " ) ( " << x0 << " " << y0 << " " << z0 << " ) " << tex << " [ 0 1 0 0 ] [ 0 0 -1 0 ] 0 1 1\n";
                ofs << "( " << x1 << " " << y0 << " " << z1 << " ) ( " << x1 << " " << y1 << " " << z1 << " ) ( " << x1 << " " << y1 << " " << z0 << " ) " << tex << " [ 0 1 0 0 ] [ 0 0 -1 0 ] 0 1 1\n";
                ofs << "( " << x1 << " " << y1 << " " << z1 << " ) ( " << x0 << " " << y1 << " " << z1 << " ) ( " << x0 << " " << y1 << " " << z0 << " ) " << tex << " [ 1 0 0 0 ] [ 0 0 -1 0 ] 0 1 1\n";
                ofs << "( " << x0 << " " << y0 << " " << z1 << " ) ( " << x1 << " " << y0 << " " << z1 << " ) ( " << x1 << " " << y1 << " " << z0 << " ) " << tex << " [ 1 0 0 0 ] [ 0 -1 0 0 ] 0 1 1\n";
            }
            ofs << "}\n";
        };

        // Process each non-empty 16x16x16 chunk: greedy-merge solid cubes within chunk, emit special brushes individually
        std::vector<bool> visited(4096, false);
        for (int cIdx = 0; cIdx < MAXCHUNKS; ++cIdx) {
            const CVoxelChunk& chunk = world.m_pArrayChunks[cIdx];
            if (!chunk.m_pRawChunkData) continue;

            const int bx = chunk.m_vecStartCoords.x * 16;
            const int by = chunk.m_vecStartCoords.y * 16;
            const int bz = chunk.m_vecStartCoords.z * 16;
            if (bx < 0 || bx >= kWorldMaxX || by < 0 || by >= kWorldMaxY || bz < 0 || bz >= kWorldMaxZ) continue;

            std::fill(visited.begin(), visited.end(), false);

            for (int z = 0; z < 16; ++z) {
                for (int y = 0; y < 16; ++y) {
                    for (int x = 0; x < 16; ++x) {
                        int idx = 256 * z + 16 * y + x;
                        if (visited[idx]) continue;

                        uint16_t raw = chunk.m_pRawChunkData[idx];
                        uint16_t blockId = raw & VXL_PROP_BIT;
                        if (blockId == 0) continue;

                        CVoxelProp* prop = CVoxelProp::GetVoxelProp(blockId);
                        int wx = bx + x, wy = by + y, wz = bz + z;
                        int gx = (wx - kOriginX) * kBlockSize;
                        int gy = (wy - kOriginY) * kBlockSize;
                        int gz = (wz - kOriginZ) * kBlockSize;

                        if (prop && prop->m_iEntityType == VoxelEntityType::PLAYER_SPAWN) {
                            pointEnts.push_back({ "info_player_start", gx + 20, gy + 20, gz + 36, 0, 0, 0, 0 });
                        } else if (prop && prop->m_bLightType == VoxelLightType::POINTLIGHT) {
                            int r = std::max<int>(180, prop->m_lightIntensity.array.r);
                            int g = std::max<int>(180, prop->m_lightIntensity.array.g);
                            int b = std::max<int>(180, prop->m_lightIntensity.array.b);
                            pointEnts.push_back({ "light", gx + 20, gy + 20, gz + 20, r, g, b, 250 });
                        }

                        if (isGreedySolidCube(raw, prop)) {
                            int sx = 1, sy = 1, sz = 1;
                            while (x + sx < 16 && !visited[256 * z + 16 * y + (x + sx)] &&
                                   (chunk.m_pRawChunkData[256 * z + 16 * y + (x + sx)] & VXL_PROP_BIT) == blockId) {
                                ++sx;
                            }
                            bool okY = true;
                            while (y + sy < 16 && okY) {
                                for (int dx = 0; dx < sx; ++dx) {
                                    int i2 = 256 * z + 16 * (y + sy) + (x + dx);
                                    if (visited[i2] || (chunk.m_pRawChunkData[i2] & VXL_PROP_BIT) != blockId) {
                                        okY = false; break;
                                    }
                                }
                                if (okY) ++sy;
                            }
                            bool okZ = true;
                            while (z + sz < 16 && okZ) {
                                for (int dy = 0; dy < sy && okZ; ++dy) {
                                    for (int dx = 0; dx < sx; ++dx) {
                                        int i2 = 256 * (z + sz) + 16 * (y + dy) + (x + dx);
                                        if (visited[i2] || (chunk.m_pRawChunkData[i2] & VXL_PROP_BIT) != blockId) {
                                            okZ = false; break;
                                        }
                                    }
                                }
                                if (okZ) ++sz;
                            }
                            for (int dz = 0; dz < sz; ++dz)
                                for (int dy = 0; dy < sy; ++dy)
                                    for (int dx = 0; dx < sx; ++dx)
                                        visited[256 * (z + dz) + 16 * (y + dy) + (x + dx)] = true;

                            emitBoxBrush(gx, gy, gz,
                                         gx + sx * kBlockSize, gy + sy * kBlockSize, gz + sz * kBlockSize,
                                         texNameFor(prop));
                        } else if (prop) {
                            visited[idx] = true;
                            uint16_t rot = (raw >> 12) & 0x3u;
                            std::string tex = texNameFor(prop);
                            switch (prop->m_bDisplayType) {
                                case VoxelDisplayType::SLAB: {
                                    bool upper = (prop->m_iMoveType == VoxelMoveType::SLAB_1) || (((raw >> 12) & 4) != 0);
                                    emitBoxBrush(gx, gy, gz + (upper ? 20 : 0), gx + 40, gy + 40, gz + (upper ? 40 : 20), tex);
                                    break;
                                }
                                case VoxelDisplayType::SLOPE:
                                case VoxelDisplayType::SURF23:
                                    emitSlopeBrush(gx, gy, gz, rot, false, tex);
                                    break;
                                case VoxelDisplayType::REVERSED_SLOPE:
                                    emitSlopeBrush(gx, gy, gz, rot, true, tex);
                                    break;
                                case VoxelDisplayType::FENCE_A0:
                                case VoxelDisplayType::FENCE_B0:
                                case VoxelDisplayType::LADDER:
                                    if (rot == 1) emitBoxBrush(gx, gy, gz, gx + 40, gy + 5, gz + 40, tex);
                                    else if (rot == 2) emitBoxBrush(gx + 35, gy, gz, gx + 40, gy + 40, gz + 40, tex);
                                    else if (rot == 3) emitBoxBrush(gx, gy, gz, gx + 5, gy + 40, gz + 40, tex);
                                    else emitBoxBrush(gx, gy + 35, gz, gx + 40, gy + 40, gz + 40, tex);
                                    break;
                                case VoxelDisplayType::FENCE_A1:
                                case VoxelDisplayType::FENCE_B1:
                                    if (rot == 2 || rot == 3) emitBoxBrush(gx + 17, gy, gz, gx + 23, gy + 40, gz + 40, tex);
                                    else emitBoxBrush(gx, gy + 17, gz, gx + 40, gy + 23, gz + 40, tex);
                                    break;
                                case VoxelDisplayType::WATER:
                                case VoxelDisplayType::WATER_SLOPE:
                                    waterBrushes.push_back({ gx, gy, gz, "!water" });
                                    break;
                                default:
                                    break;
                            }
                        }
                    }
                }
            }
        }

        ofs << "}\n";

        if (!waterBrushes.empty()) {
            ofs << "{\n"
                << "\"classname\" \"func_water\"\n"
                << "\"skin\" \"-3\"\n";
            for (const auto& w : waterBrushes) {
                emitBoxBrush(w.x, w.y, w.z, w.x + kBlockSize, w.y + kBlockSize, w.z + kBlockSize, w.tex);
            }
            ofs << "}\n";
        }

        for (const auto& e : pointEnts) {
            ofs << "{\n"
                << "\"classname\" \"" << e.cls << "\"\n"
                << "\"origin\" \"" << e.x << " " << e.y << " " << e.z << "\"\n";
            if (e.cls == "light") {
                ofs << "\"_light\" \"" << e.r << " " << e.g << " " << e.b << " " << e.inten << "\"\n";
            }
            ofs << "}\n";
        }

        return static_cast<bool>(ofs);
    }
};
