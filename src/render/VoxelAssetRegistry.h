#pragma once
#include "core/VoxelWorld.h"
#include "core/VoxelChunk.h"
#include "core/VoxelProp.h"
#include "TgaLoader.h"
#include "GoldSrcMdlLoader.h"
#include "csoarchive/game_archives.h"
#include <algorithm>
#include <cmath>
#include <filesystem>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

struct MdlMeshRange {
    uint32_t firstVertex = 0;
    uint32_t vertexCount = 0;
};

struct MdlInstanceGPU {
    float posAndYaw[4];        // xyz = world position (GoldSrc units), w = yaw radians
    float scaleAlphaMesh[4];   // x = scale, y = alpha, z = uintBitsToFloat(meshIdx), w = fullbright (1.0f or 0.0f)
};

class VoxelAssetRegistry {
public:
    std::vector<TextureData> allTextures;      // [0] is always the fallback checkerboard texture
    std::vector<MdlVertex> allMdlVertices;
    std::vector<MdlMeshRange> mdlMeshes;       // [0] is always the fallback 3D model

    std::vector<uint16_t> matFaceToTexID;
    std::unordered_map<uint16_t, int32_t> propToMdlIdx;
    std::unordered_map<uint16_t, uint16_t> propToBillboardTexID;
    std::vector<bool> texHasAlpha;
    std::unordered_set<uint16_t> loadedBlockIds;
    uint16_t skyTexIDs[6]{}; // rt, lf, bk, ft, up, dn
    bool hasSkybox = false;

    bool assetDirFound = false;
    bool archivesMounted = false;
    uint32_t loadedTgaCount = 0;
    uint32_t fallbackTgaCount = 0;
    uint32_t loadedMdlCount = 0;
    uint32_t fallbackMdlCount = 0;

    void BuildFromVoxelProps(const CVoxelWorld& world,
                             const std::filesystem::path& csoRoot,
                             uint32_t maxTextures = 1024) {
        allTextures.clear();
        allMdlVertices.clear();
        mdlMeshes.clear();
        matFaceToTexID.clear();
        propToMdlIdx.clear();
        propToBillboardTexID.clear();
        texHasAlpha.clear();
        loadedBlockIds.clear();
        std::fill(std::begin(skyTexIDs), std::end(skyTexIDs), uint16_t(0));
        hasSkybox = false;
        m_texPathCache.clear();
        m_mdlPathCache.clear();

        loadedTgaCount = 0;
        fallbackTgaCount = 0;
        loadedMdlCount = 0;
        fallbackMdlCount = 0;

        std::error_code ec;
        assetDirFound = !csoRoot.empty() && std::filesystem::exists(csoRoot, ec) &&
                        std::filesystem::is_directory(csoRoot, ec);

        MountCsoFolder(csoRoot);

        // Index 0: always reserve fallback checkerboard texture and fallback 3D model
        allTextures.push_back(CreateFallbackTexture());
        BuildFallbackModel();

        // Collect only the block IDs actually present in the loaded world for dynamic loading
        std::unordered_set<uint16_t> activeBlockIds;
        if (world.m_bLoaded && world.m_pArrayChunks) {
            for (int cIdx = 0; cIdx < MAXCHUNKS; ++cIdx) {
                const CVoxelChunk& chunk = world.m_pArrayChunks[cIdx];
                if (!chunk.m_pRawChunkData) continue;
                for (int i = 0; i < 4096; ++i) {
                    uint16_t id = chunk.m_pRawChunkData[i] & VXL_PROP_BIT;
                    if (id != 0) activeBlockIds.insert(id);
                }
            }
        }

        // 1. Resolve block face materials (TGA from CSO nar/pak archives or loose files, else fallback 0)
        const auto& faces = CVoxelProp::g_vecPropMatFaces;
        matFaceToTexID.resize(faces.size(), 0);

        std::unordered_set<int> activeMatFaces;
        for (uint16_t blockId : activeBlockIds) {
            CVoxelProp* prop = CVoxelProp::GetVoxelProp(blockId);
            if (!prop) continue;
            for (int f = 0; f < 6; ++f) {
                if (prop->m_pMatFace[f] > 0) {
                    activeMatFaces.insert(prop->m_pMatFace[f]);
                }
            }
        }

        for (int faceIdx : activeMatFaces) {
            if (faceIdx <= 0 || static_cast<size_t>(faceIdx) >= faces.size()) continue;
            const CVoxelPropMatFace* f = faces[faceIdx];
            if (!f || f->m_strTexture1.empty()) continue;
            uint16_t texId = LoadOrGetTga(csoRoot, f->m_strTexture1, maxTextures);
            matFaceToTexID[faceIdx] = texId;
            if (texId == 0) {
                ++fallbackTgaCount;
            } else {
                ++loadedTgaCount;
            }
        }

        // 2. Resolve active MDL props (from CSO nar/pak archives or loose files, else fallback model 0)
        for (uint16_t propId : activeBlockIds) {
            CVoxelProp* prop = CVoxelProp::GetVoxelProp(propId);
            if (!prop) continue;
            bool isMdlProp = !prop->m_strModelFileName.empty() ||
                             prop->m_bDisplayType == VoxelDisplayType::MDL ||
                             prop->m_bDisplayType == VoxelDisplayType::MDL_AND_BILLBOARD;
            if (!isMdlProp) continue;

            if ((!assetDirFound && !archivesMounted) || prop->m_strModelFileName.empty()) {
                propToMdlIdx[propId] = 0;
                ++fallbackMdlCount;
                continue;
            }

            std::string key = prop->m_strModelFileName + "#" +
                              std::to_string(prop->m_iPart) + "#" +
                              std::to_string(prop->m_iSubModel) + "#" +
                              std::to_string(prop->m_iSkin) + "#" +
                              std::to_string(prop->m_iSequence);

            if (auto it = m_mdlPathCache.find(key); it != m_mdlPathCache.end()) {
                propToMdlIdx[propId] = it->second;
                if (it->second == 0) ++fallbackMdlCount;
                else ++loadedMdlCount;
                continue;
            }

            std::vector<uint8_t> mdlBytes;
            std::string resolvedName;
            if (!ReadAssetBytes(csoRoot, prop->m_strModelFileName, ".mdl", mdlBytes, resolvedName)) {
                m_mdlPathCache[key] = 0;
                propToMdlIdx[propId] = 0;
                ++fallbackMdlCount;
                continue;
            }

            std::vector<uint8_t> extTexBytes;
            const std::vector<uint8_t>* extTexPtr = nullptr;
            if (mdlBytes.size() >= 184) {
                int32_t numTextures = 0;
                std::memcpy(&numTextures, mdlBytes.data() + 180, sizeof(int32_t));
                if (numTextures == 0) {
                    std::filesystem::path mp(prop->m_strModelFileName);
                    std::string extName = (mp.parent_path() / (mp.stem().string() + "T.mdl")).generic_string();
                    std::string dummy;
                    if (ReadAssetBytes(csoRoot, extName, ".mdl", extTexBytes, dummy)) {
                        extTexPtr = &extTexBytes;
                    }
                }
            }

            try {
                uint32_t baseTexID = static_cast<uint32_t>(allTextures.size());
                MdlModelData mdl = GoldSrcMdlLoader::LoadFromMemory(
                    mdlBytes, extTexPtr, baseTexID, prop->m_iPart, prop->m_iSubModel, prop->m_iSkin, resolvedName, prop->m_iSequence);

                if (mdl.vertices.empty()) {
                    m_mdlPathCache[key] = 0;
                    propToMdlIdx[propId] = 0;
                    ++fallbackMdlCount;
                    continue;
                }

                uint32_t addedTexCount = 0;
                for (auto& t : mdl.textures) {
                    if (allTextures.size() < maxTextures) {
                        allTextures.push_back(std::move(t));
                        ++addedTexCount;
                    } else {
                        break;
                    }
                }
                for (auto& v : mdl.vertices) {
                    if (v.texID >= baseTexID + addedTexCount || v.texID >= maxTextures) {
                        v.texID = 0;
                    }
                }

                MdlMeshRange range{};
                range.firstVertex = static_cast<uint32_t>(allMdlVertices.size());
                range.vertexCount = static_cast<uint32_t>(mdl.vertices.size());
                allMdlVertices.insert(allMdlVertices.end(), mdl.vertices.begin(), mdl.vertices.end());

                int32_t meshIdx = static_cast<int32_t>(mdlMeshes.size());
                mdlMeshes.push_back(range);
                m_mdlPathCache[key] = meshIdx;
                propToMdlIdx[propId] = meshIdx;
                ++loadedMdlCount;
            } catch (...) {
                m_mdlPathCache[key] = 0;
                propToMdlIdx[propId] = 0;
                ++fallbackMdlCount;
            }
        }

        // 3. Resolve billboard textures
        for (uint16_t blockId : activeBlockIds) {
            CVoxelProp* prop = CVoxelProp::GetVoxelProp(blockId);
            if (!prop || prop->m_strBillBoardFileName.empty()) continue;
            if (prop->m_bDisplayType == VoxelDisplayType::BILLBOARD ||
                prop->m_bDisplayType == VoxelDisplayType::MDL_AND_BILLBOARD) {
                uint16_t texId = LoadOrGetTga(csoRoot, prop->m_strBillBoardFileName, maxTextures);
                propToBillboardTexID[blockId] = texId;
                if (texId == 0) ++fallbackTgaCount;
                else ++loadedTgaCount;
            }
        }

        // 4. Resolve skybox textures (gfx/env/<skyname><suffix>.tga or <skyname>_<suffix>.tga)
        {
            static const char* kSkySuffixes[6] = { "rt", "lf", "bk", "ft", "up", "dn" };
            std::string skyName = world.m_GlobalData.m_strSkyName.empty()
                                      ? std::string("desert")
                                      : world.m_GlobalData.m_strSkyName;
            for (int i = 0; i < 6; ++i) {
                uint16_t tid = LoadOrGetTga(csoRoot, "gfx/env/" + skyName + kSkySuffixes[i] + ".tga", maxTextures);
                if (tid == 0) {
                    tid = LoadOrGetTga(csoRoot, "gfx/env/" + skyName + "_" + kSkySuffixes[i] + ".tga", maxTextures);
                }
                skyTexIDs[i] = tid;
                if (tid != 0) hasSkybox = true;
            }
        }

        // 5. Compute alpha presence per texture
        UpdateTexHasAlpha(0);
        loadedBlockIds.insert(activeBlockIds.begin(), activeBlockIds.end());
    }

    bool EnsureBlockLoaded(uint16_t blockId,
                           const std::filesystem::path& csoRoot,
                           uint32_t maxTextures,
                           bool& outTexAdded,
                           bool& outMdlAdded) {
        outTexAdded = false;
        outMdlAdded = false;
        if (blockId == 0 || loadedBlockIds.count(blockId)) return false;

        CVoxelProp* prop = CVoxelProp::GetVoxelProp(blockId);
        if (!prop) {
            loadedBlockIds.insert(blockId);
            return false;
        }

        const size_t prevTexCount = allTextures.size();
        const size_t prevMdlVertCount = allMdlVertices.size();
        const auto& faces = CVoxelProp::g_vecPropMatFaces;
        if (matFaceToTexID.size() < faces.size()) {
            matFaceToTexID.resize(faces.size(), 0);
        }

        for (int f = 0; f < 6; ++f) {
            int faceIdx = prop->m_pMatFace[f];
            if (faceIdx <= 0 || static_cast<size_t>(faceIdx) >= faces.size()) continue;
            if (matFaceToTexID[faceIdx] != 0) continue;
            const CVoxelPropMatFace* mf = faces[faceIdx];
            if (!mf || mf->m_strTexture1.empty()) continue;
            if (m_texPathCache.find(mf->m_strTexture1) != m_texPathCache.end()) {
                matFaceToTexID[faceIdx] = m_texPathCache[mf->m_strTexture1];
                continue;
            }
            uint16_t texId = LoadOrGetTga(csoRoot, mf->m_strTexture1, maxTextures);
            matFaceToTexID[faceIdx] = texId;
            if (texId == 0) ++fallbackTgaCount;
            else ++loadedTgaCount;
        }

        bool isMdlProp = !prop->m_strModelFileName.empty() ||
                         prop->m_bDisplayType == VoxelDisplayType::MDL ||
                         prop->m_bDisplayType == VoxelDisplayType::MDL_AND_BILLBOARD;
        if (isMdlProp && propToMdlIdx.find(blockId) == propToMdlIdx.end()) {
            if ((!assetDirFound && !archivesMounted) || prop->m_strModelFileName.empty()) {
                propToMdlIdx[blockId] = 0;
                ++fallbackMdlCount;
            } else {
                std::string key = prop->m_strModelFileName + "#" +
                                  std::to_string(prop->m_iPart) + "#" +
                                  std::to_string(prop->m_iSubModel) + "#" +
                                  std::to_string(prop->m_iSkin) + "#" +
                                  std::to_string(prop->m_iSequence);
                if (auto it = m_mdlPathCache.find(key); it != m_mdlPathCache.end()) {
                    propToMdlIdx[blockId] = it->second;
                } else {
                    std::vector<uint8_t> mdlBytes;
                    std::string resolvedName;
                    if (!ReadAssetBytes(csoRoot, prop->m_strModelFileName, ".mdl", mdlBytes, resolvedName)) {
                        m_mdlPathCache[key] = 0;
                        propToMdlIdx[blockId] = 0;
                        ++fallbackMdlCount;
                    } else {
                        std::vector<uint8_t> extTexBytes;
                        const std::vector<uint8_t>* extTexPtr = nullptr;
                        if (mdlBytes.size() >= 184) {
                            int32_t numTextures = 0;
                            std::memcpy(&numTextures, mdlBytes.data() + 180, sizeof(int32_t));
                            if (numTextures == 0) {
                                std::filesystem::path mp(prop->m_strModelFileName);
                                std::string extName = (mp.parent_path() / (mp.stem().string() + "T.mdl")).generic_string();
                                std::string dummy;
                                if (ReadAssetBytes(csoRoot, extName, ".mdl", extTexBytes, dummy)) {
                                    extTexPtr = &extTexBytes;
                                }
                            }
                        }
                        try {
                            uint32_t baseTexID = static_cast<uint32_t>(allTextures.size());
                            MdlModelData mdl = GoldSrcMdlLoader::LoadFromMemory(
                                mdlBytes, extTexPtr, baseTexID, prop->m_iPart, prop->m_iSubModel, prop->m_iSkin, resolvedName, prop->m_iSequence);
                            if (mdl.vertices.empty()) {
                                m_mdlPathCache[key] = 0;
                                propToMdlIdx[blockId] = 0;
                                ++fallbackMdlCount;
                            } else {
                                uint32_t addedTexCount = 0;
                                for (auto& t : mdl.textures) {
                                    if (allTextures.size() < maxTextures) {
                                        allTextures.push_back(std::move(t));
                                        ++addedTexCount;
                                    } else {
                                        break;
                                    }
                                }
                                for (auto& v : mdl.vertices) {
                                    if (v.texID >= baseTexID + addedTexCount || v.texID >= maxTextures) {
                                        v.texID = 0;
                                    }
                                }
                                MdlMeshRange range{};
                                range.firstVertex = static_cast<uint32_t>(allMdlVertices.size());
                                range.vertexCount = static_cast<uint32_t>(mdl.vertices.size());
                                allMdlVertices.insert(allMdlVertices.end(), mdl.vertices.begin(), mdl.vertices.end());
                                int32_t meshIdx = static_cast<int32_t>(mdlMeshes.size());
                                mdlMeshes.push_back(range);
                                m_mdlPathCache[key] = meshIdx;
                                propToMdlIdx[blockId] = meshIdx;
                                ++loadedMdlCount;
                            }
                        } catch (...) {
                            m_mdlPathCache[key] = 0;
                            propToMdlIdx[blockId] = 0;
                            ++fallbackMdlCount;
                        }
                    }
                }
            }
        }

        if (!prop->m_strBillBoardFileName.empty() &&
            (prop->m_bDisplayType == VoxelDisplayType::BILLBOARD ||
             prop->m_bDisplayType == VoxelDisplayType::MDL_AND_BILLBOARD) &&
            propToBillboardTexID.find(blockId) == propToBillboardTexID.end()) {
            uint16_t texId = LoadOrGetTga(csoRoot, prop->m_strBillBoardFileName, maxTextures);
            propToBillboardTexID[blockId] = texId;
            if (texId == 0) ++fallbackTgaCount;
            else ++loadedTgaCount;
        }

        if (allTextures.size() > prevTexCount) {
            UpdateTexHasAlpha(prevTexCount);
            outTexAdded = true;
        }
        if (allMdlVertices.size() > prevMdlVertCount) {
            outMdlAdded = true;
        }
        loadedBlockIds.insert(blockId);
        return true;
    }

private:
    void UpdateTexHasAlpha(size_t startIdx) {
        texHasAlpha.resize(allTextures.size(), false);
        for (size_t i = startIdx; i < allTextures.size(); ++i) {
            const auto& px = allTextures[i].rgbaPixels;
            bool hasA = false;
            for (size_t p = 3; p < px.size(); p += 4) {
                if (px[p] < 250) {
                    hasA = true;
                    break;
                }
            }
            texHasAlpha[i] = hasA;
        }
    }
    csoarc::GameArchives m_archives;
    std::filesystem::path m_mountedRoot;
    std::unordered_map<std::string, uint16_t> m_texPathCache;
    std::unordered_map<std::string, int32_t> m_mdlPathCache;

    static std::string PathToUtf8(const std::filesystem::path& p) {
        return p.u8string();
    }

    void MountCsoFolder(const std::filesystem::path& folder) {
        if (folder.empty()) {
            m_archives.Unmount();
            m_mountedRoot.clear();
            archivesMounted = false;
            return;
        }

        std::filesystem::path candidate = folder;
        std::string utf8 = PathToUtf8(candidate);
        if (!csoarc::GameArchives::IsInstallRoot(utf8)) {
            std::filesystem::path parent = candidate.parent_path();
            std::string parentUtf8 = PathToUtf8(parent);
            if (!parent.empty() && csoarc::GameArchives::IsInstallRoot(parentUtf8)) {
                candidate = parent;
                utf8 = parentUtf8;
            } else {
                m_archives.Unmount();
                m_mountedRoot.clear();
                archivesMounted = false;
                return;
            }
        }

        if (archivesMounted && m_mountedRoot == candidate) {
            return;
        }

        m_archives.Unmount();
        std::vector<std::string> locales = csoarc::GameArchives::ListLocales(utf8);
        std::string locale = locales.empty() ? std::string() : locales.front();
        archivesMounted = m_archives.Mount(utf8, locale);
        m_mountedRoot = archivesMounted ? candidate : std::filesystem::path();
    }

public:
    bool ReadAssetBytes(const std::filesystem::path& root,
                        const std::string& relName,
                        const char* defaultExt,
                        std::vector<uint8_t>& outBytes,
                        std::string& outResolvedName) const {
        std::vector<std::string> candidates;
        auto addCandidate = [&](const std::string& s) {
            if (!s.empty()) candidates.push_back(s);
        };

        std::filesystem::path relPath(relName);
        std::string genericRel = relPath.generic_string();
        addCandidate(genericRel);
        if (!relPath.has_extension() && defaultExt) {
            std::filesystem::path withExt = relPath;
            withExt.replace_extension(defaultExt);
            addCandidate(withExt.generic_string());
        }
        if (defaultExt && std::string(defaultExt) == ".tga") {
            addCandidate("textures/" + genericRel);
            addCandidate("gfx/" + genericRel);
            if (!relPath.has_extension()) {
                std::filesystem::path withExt = relPath;
                withExt.replace_extension(defaultExt);
                addCandidate("textures/" + withExt.generic_string());
                addCandidate("gfx/" + withExt.generic_string());
            }
        }

        if (archivesMounted) {
            for (const auto& cand : candidates) {
                if (m_archives.ReadFile(cand, outBytes, true)) {
                    outResolvedName = cand;
                    return true;
                }
            }
        }

        if (assetDirFound) {
            std::error_code ec;
            for (const auto& cand : candidates) {
                std::filesystem::path p = root / cand;
                if (std::filesystem::exists(p, ec) && std::filesystem::is_regular_file(p, ec)) {
                    std::ifstream file(p, std::ios::binary | std::ios::ate);
                    if (file) {
                        std::streamsize sz = file.tellg();
                        if (sz > 0) {
                            outBytes.resize(static_cast<size_t>(sz));
                            file.seekg(0, std::ios::beg);
                            file.read(reinterpret_cast<char*>(outBytes.data()), sz);
                            outResolvedName = p.string();
                            return true;
                        }
                    }
                }
            }
        }

        return false;
    }

    uint16_t LoadOrGetTga(const std::filesystem::path& root,
                          const std::string& relName,
                          uint32_t maxTextures) {
        if (auto it = m_texPathCache.find(relName); it != m_texPathCache.end()) {
            return it->second;
        }

        if (allTextures.size() >= maxTextures) {
            m_texPathCache[relName] = 0;
            return 0;
        }

        std::vector<uint8_t> bytes;
        std::string resolvedName;
        if (ReadAssetBytes(root, relName, ".tga", bytes, resolvedName)) {
            try {
                TextureData tex = TgaLoader::LoadFromMemory(bytes.data(), bytes.size(), resolvedName);
                uint16_t id = static_cast<uint16_t>(allTextures.size());
                allTextures.push_back(std::move(tex));
                m_texPathCache[relName] = id;
                return id;
            } catch (...) {
            }
        }

        m_texPathCache[relName] = 0;
        return 0;
    }

    static TextureData CreateFallbackTexture() {
        TextureData tex;
        tex.name = "__fallback_texture__";
        tex.width = 16;
        tex.height = 16;
        tex.rgbaPixels.resize(16 * 16 * 4);
        for (uint32_t y = 0; y < 16; ++y) {
            for (uint32_t x = 0; x < 16; ++x) {
                bool magenta = (((x / 4) + (y / 4)) & 1) == 0;
                uint8_t* p = &tex.rgbaPixels[(y * 16 + x) * 4];
                if (magenta) {
                    p[0] = 235; p[1] = 40; p[2] = 220; p[3] = 255;
                } else {
                    p[0] = 36; p[1] = 36; p[2] = 42; p[3] = 255;
                }
            }
        }
        return tex;
    }

    void BuildFallbackModel() {
        // Procedural faceted octahedron in GoldSrc units (40 units = 1 block) centered around (0, 0, 20)
        // Uses texID = 0 (fallback checkerboard)
        MdlMeshRange range{};
        range.firstVertex = static_cast<uint32_t>(allMdlVertices.size());

        const float cx = 0.0f, cy = 0.0f, cz = 20.0f;
        const float r = 14.0f;
        const float top[3] = { cx, cy, cz + r };
        const float bot[3] = { cx, cy, cz - r };
        const float ring[4][3] = {
            { cx + r, cy,     cz },
            { cx,     cy + r, cz },
            { cx - r, cy,     cz },
            { cx,     cy - r, cz }
        };

        auto emitTri = [&](const float a[3], const float b[3], const float c[3]) {
            float u[3] = { b[0] - a[0], b[1] - a[1], b[2] - a[2] };
            float v[3] = { c[0] - a[0], c[1] - a[1], c[2] - a[2] };
            float n[3] = {
                u[1] * v[2] - u[2] * v[1],
                u[2] * v[0] - u[0] * v[2],
                u[0] * v[1] - u[1] * v[0]
            };
            float len = std::sqrt(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]);
            if (len > 1e-6f) { n[0] /= len; n[1] /= len; n[2] /= len; }

            MdlVertex va{ {a[0], a[1], a[2]}, {n[0], n[1], n[2]}, {0.5f, 0.0f}, 0 };
            MdlVertex vb{ {b[0], b[1], b[2]}, {n[0], n[1], n[2]}, {0.0f, 1.0f}, 0 };
            MdlVertex vc{ {c[0], c[1], c[2]}, {n[0], n[1], n[2]}, {1.0f, 1.0f}, 0 };
            allMdlVertices.push_back(va);
            allMdlVertices.push_back(vb);
            allMdlVertices.push_back(vc);
        };

        for (int i = 0; i < 4; ++i) {
            int j = (i + 1) & 3;
            emitTri(top, ring[i], ring[j]);
            emitTri(bot, ring[j], ring[i]);
        }

        range.vertexCount = static_cast<uint32_t>(allMdlVertices.size()) - range.firstVertex;
        mdlMeshes.push_back(range);
    }
};
