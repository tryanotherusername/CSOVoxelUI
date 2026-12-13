#pragma once
#include "TgaLoader.h"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <string>
#include <vector>

struct MdlVertex {
    float pos[3];
    float normal[3];
    float uv[2];
    uint32_t texID;
};

struct MdlModelData {
    std::vector<TextureData> textures;
    std::vector<MdlVertex> vertices;
};

class GoldSrcMdlLoader {
#pragma pack(push, 1)
    struct studiohdr_t {
        int32_t id;          // "IDST" (0x54534449)
        int32_t version;     // 10
        char    name[64];
        int32_t length;
        float   eyeposition[3], min[3], max[3], bbmin[3], bbmax[3];
        int32_t flags;
        int32_t numbones, boneindex;
        int32_t numbonecontrollers, bonecontrollerindex;
        int32_t numhitboxes, hitboxindex;
        int32_t numseq, seqindex;
        int32_t numseqgroups, seqgroupindex;
        int32_t numtextures, textureindex, texturedataindex;
        int32_t numskinref, numskinfamilies, skinindex;
        int32_t numbodyparts, bodypartindex;
    };

    struct mstudiotexture_t {
        char    name[64];
        int32_t flags;       // 0x40 = STUDIO_NF_MASKED
        int32_t width;
        int32_t height;
        int32_t index;       // Pixel index data offset followed by 256*3 RGB palette
    };

    struct mstudiobodyparts_t {
        char    name[64];
        int32_t nummodels;
        int32_t base;
        int32_t modelindex;
    };

    struct mstudiomodel_t {
        char    name[64];
        int32_t type;
        float   boundingradius;
        int32_t nummesh, meshindex;
        int32_t numverts, vertinfoindex, vertindex;
        int32_t numnorms, norminfoindex, normindex;
        int32_t numgroups, groupindex;
    };

    struct mstudiomesh_t {
        int32_t numtris;
        int32_t triindex;
        int32_t skinref;
        int32_t numnorms, normindex;
    };

    struct mstudiobone_t {
        char    name[32];
        int32_t parent;
        int32_t flags;
        int32_t bonecontroller[6];
        float   value[6];
        float   scale[6];
    };

    struct mstudioseqdesc_t {
        char    label[32];
        float   fps;
        int32_t flags;
        int32_t activity;
        int32_t actweight;
        int32_t numevents;
        int32_t eventindex;
        int32_t numframes;
        int32_t numpivots;
        int32_t pivotindex;
        int32_t motiontype;
        int32_t motionbone;
        float   linearmovement[3];
        int32_t automoveposindex;
        int32_t automoveangleindex;
        float   bbmin[3];
        float   bbmax[3];
        int32_t numblends;
        int32_t animindex;
        int32_t blendtype[2];
        float   blendstart[2];
        float   blendend[2];
        int32_t blendparent;
        int32_t seqgroup;
        int32_t entrynode;
        int32_t exitnode;
        int32_t nodeflags;
        int32_t nextseq;
    };

    struct mstudioanim_t {
        uint16_t offset[6];
    };
#pragma pack(pop)

    static_assert(sizeof(mstudiobone_t) == 112, "Unexpected mstudiobone_t size");
    static_assert(sizeof(mstudioseqdesc_t) == 176, "Unexpected mstudioseqdesc_t size");

    struct Mat3x4 {
        float m[3][4];
    };

    static void AngleQuaternion(const float angles[3], float q[4]) {
        const float sr = std::sin(angles[0] * 0.5f);
        const float cr = std::cos(angles[0] * 0.5f);
        const float sp = std::sin(angles[1] * 0.5f);
        const float cp = std::cos(angles[1] * 0.5f);
        const float sy = std::sin(angles[2] * 0.5f);
        const float cy = std::cos(angles[2] * 0.5f);

        q[0] = sr * cp * cy - cr * sp * sy;
        q[1] = cr * sp * cy + sr * cp * sy;
        q[2] = cr * cp * sy - sr * sp * cy;
        q[3] = cr * cp * cy + sr * sp * sy;
    }

    static void QuaternionMatrix(const float q[4], Mat3x4& out) {
        out.m[0][0] = 1.0f - 2.0f * q[1] * q[1] - 2.0f * q[2] * q[2];
        out.m[1][0] = 2.0f * q[0] * q[1] + 2.0f * q[3] * q[2];
        out.m[2][0] = 2.0f * q[0] * q[2] - 2.0f * q[3] * q[1];

        out.m[0][1] = 2.0f * q[0] * q[1] - 2.0f * q[3] * q[2];
        out.m[1][1] = 1.0f - 2.0f * q[0] * q[0] - 2.0f * q[2] * q[2];
        out.m[2][1] = 2.0f * q[1] * q[2] + 2.0f * q[3] * q[0];

        out.m[0][2] = 2.0f * q[0] * q[2] + 2.0f * q[3] * q[1];
        out.m[1][2] = 2.0f * q[1] * q[2] - 2.0f * q[3] * q[0];
        out.m[2][2] = 1.0f - 2.0f * q[0] * q[0] - 2.0f * q[1] * q[1];
    }

    static Mat3x4 ConcatTransforms(const Mat3x4& in1, const Mat3x4& in2) {
        Mat3x4 out{};
        for (int r = 0; r < 3; ++r) {
            out.m[r][0] = in1.m[r][0] * in2.m[0][0] + in1.m[r][1] * in2.m[1][0] + in1.m[r][2] * in2.m[2][0];
            out.m[r][1] = in1.m[r][0] * in2.m[0][1] + in1.m[r][1] * in2.m[1][1] + in1.m[r][2] * in2.m[2][1];
            out.m[r][2] = in1.m[r][0] * in2.m[0][2] + in1.m[r][1] * in2.m[1][2] + in1.m[r][2] * in2.m[2][2];
            out.m[r][3] = in1.m[r][0] * in2.m[0][3] + in1.m[r][1] * in2.m[1][3] + in1.m[r][2] * in2.m[2][3] + in1.m[r][3];
        }
        return out;
    }

    static void TransformPoint(const float in[3], const Mat3x4& m, float out[3]) {
        out[0] = in[0] * m.m[0][0] + in[1] * m.m[0][1] + in[2] * m.m[0][2] + m.m[0][3];
        out[1] = in[0] * m.m[1][0] + in[1] * m.m[1][1] + in[2] * m.m[1][2] + m.m[1][3];
        out[2] = in[0] * m.m[2][0] + in[1] * m.m[2][1] + in[2] * m.m[2][2] + m.m[2][3];
    }

    static void RotateVector(const float in[3], const Mat3x4& m, float out[3]) {
        out[0] = in[0] * m.m[0][0] + in[1] * m.m[0][1] + in[2] * m.m[0][2];
        out[1] = in[0] * m.m[1][0] + in[1] * m.m[1][1] + in[2] * m.m[1][2];
        out[2] = in[0] * m.m[2][0] + in[1] * m.m[2][1] + in[2] * m.m[2][2];
        float len = std::sqrt(out[0] * out[0] + out[1] * out[1] + out[2] * out[2]);
        if (len > 1e-6f) {
            out[0] /= len;
            out[1] /= len;
            out[2] /= len;
        }
    }

    static std::vector<Mat3x4> ComputeBoneTransforms(const std::vector<uint8_t>& buf,
                                                     const studiohdr_t* hdr,
                                                     int seqIdx) {
        std::vector<Mat3x4> worldBones;
        if (!hdr || hdr->numbones <= 0 || hdr->boneindex < 0) return worldBones;
        size_t boneTableBytes = static_cast<size_t>(hdr->numbones) * sizeof(mstudiobone_t);
        if (static_cast<size_t>(hdr->boneindex) + boneTableBytes > buf.size()) return worldBones;

        const auto* bones = reinterpret_cast<const mstudiobone_t*>(buf.data() + hdr->boneindex);
        const mstudioanim_t* anims = nullptr;
        if (hdr->numseq > 0 && hdr->seqindex >= 0 &&
            static_cast<size_t>(hdr->seqindex) + static_cast<size_t>(hdr->numseq) * sizeof(mstudioseqdesc_t) <= buf.size()) {
            const auto* seqs = reinterpret_cast<const mstudioseqdesc_t*>(buf.data() + hdr->seqindex);
            const int clampedSeq = (seqIdx >= 0 && seqIdx < hdr->numseq) ? seqIdx : 0;
            const auto& seq = seqs[clampedSeq];
            if (seq.seqgroup == 0 && seq.animindex >= 0 &&
                static_cast<size_t>(seq.animindex) + static_cast<size_t>(hdr->numbones) * sizeof(mstudioanim_t) <= buf.size()) {
                anims = reinterpret_cast<const mstudioanim_t*>(buf.data() + seq.animindex);
            }
        }

        const uint8_t* bufEnd = buf.data() + buf.size();
        worldBones.resize(static_cast<size_t>(hdr->numbones));

        for (int i = 0; i < hdr->numbones; ++i) {
            const auto& bone = bones[i];
            float pos[3] = { bone.value[0], bone.value[1], bone.value[2] };
            float rot[3] = { bone.value[3], bone.value[4], bone.value[5] };

            if (anims) {
                const mstudioanim_t* anim = &anims[i];
                for (int c = 0; c < 6; ++c) {
                    if (anim->offset[c] == 0) continue;
                    const uint8_t* av = reinterpret_cast<const uint8_t*>(anim) + anim->offset[c];
                    if (av + 4 <= bufEnd && av[0] > 0) {
                        int16_t val = 0;
                        std::memcpy(&val, av + 2, sizeof(int16_t));
                        if (c < 3) pos[c] += val * bone.scale[c];
                        else rot[c - 3] += val * bone.scale[c];
                    }
                }
            }

            float q[4]{};
            AngleQuaternion(rot, q);
            Mat3x4 local{};
            QuaternionMatrix(q, local);
            local.m[0][3] = pos[0];
            local.m[1][3] = pos[1];
            local.m[2][3] = pos[2];

            if (bone.parent >= 0 && bone.parent < i) {
                worldBones[i] = ConcatTransforms(worldBones[bone.parent], local);
            } else {
                worldBones[i] = local;
            }
        }

        return worldBones;
    }

    static constexpr int32_t STUDIO_NF_MASKED = 0x0040;

    static std::vector<uint8_t> ReadFileBytes(const std::filesystem::path& path) {
        std::ifstream file(path, std::ios::binary | std::ios::ate);
        if (!file) {
            throw std::runtime_error("Failed to open MDL: " + path.string());
        }
        std::streamsize fileSize = file.tellg();
        if (fileSize < static_cast<std::streamsize>(sizeof(studiohdr_t))) {
            throw std::runtime_error("MDL file too small: " + path.string());
        }
        std::vector<uint8_t> buf(static_cast<size_t>(fileSize));
        file.seekg(0, std::ios::beg);
        file.read(reinterpret_cast<char*>(buf.data()), fileSize);
        return buf;
    }

    static void ExtractTextures(const std::vector<uint8_t>& texBuf,
                                const studiohdr_t* texHdr,
                                std::vector<TextureData>& outTextures,
                                std::vector<uint32_t>& outWidths,
                                std::vector<uint32_t>& outHeights) {
        if (texHdr->numtextures <= 0) return;
        size_t tableBytes = static_cast<size_t>(texHdr->numtextures) * sizeof(mstudiotexture_t);
        if (texHdr->textureindex < 0 || static_cast<size_t>(texHdr->textureindex) + tableBytes > texBuf.size()) {
            return;
        }
        const auto* textures = reinterpret_cast<const mstudiotexture_t*>(texBuf.data() + texHdr->textureindex);
        for (int i = 0; i < texHdr->numtextures; ++i) {
            const auto& mt = textures[i];
            if (mt.width <= 0 || mt.height <= 0 || mt.width > 4096 || mt.height > 4096) {
                outWidths.push_back(1);
                outHeights.push_back(1);
                continue;
            }
            size_t pixelCount = static_cast<size_t>(mt.width) * mt.height;
            if (mt.index < 0 || static_cast<size_t>(mt.index) + pixelCount + 768 > texBuf.size()) {
                outWidths.push_back(1);
                outHeights.push_back(1);
                continue;
            }
            const uint8_t* indices = texBuf.data() + mt.index;
            const uint8_t* palette = indices + pixelCount;

            TextureData tex;
            tex.name = std::string(mt.name, strnlen(mt.name, 64));
            tex.width = static_cast<uint32_t>(mt.width);
            tex.height = static_cast<uint32_t>(mt.height);
            tex.rgbaPixels.resize(pixelCount * 4);

            bool isMasked = (mt.flags & STUDIO_NF_MASKED) != 0;
            for (size_t p = 0; p < pixelCount; ++p) {
                uint8_t idx = indices[p];
                if (isMasked && idx == 255) {
                    tex.rgbaPixels[p * 4 + 0] = 0;
                    tex.rgbaPixels[p * 4 + 1] = 0;
                    tex.rgbaPixels[p * 4 + 2] = 0;
                    tex.rgbaPixels[p * 4 + 3] = 0;
                } else {
                    tex.rgbaPixels[p * 4 + 0] = palette[idx * 3 + 0];
                    tex.rgbaPixels[p * 4 + 1] = palette[idx * 3 + 1];
                    tex.rgbaPixels[p * 4 + 2] = palette[idx * 3 + 2];
                    tex.rgbaPixels[p * 4 + 3] = 255;
                }
            }
            outWidths.push_back(tex.width);
            outHeights.push_back(tex.height);
            outTextures.push_back(std::move(tex));
        }
    }

public:
    static MdlModelData LoadFromMemory(const std::vector<uint8_t>& buf,
                                       const std::vector<uint8_t>* externalTexBuf,
                                       uint32_t baseBindlessTexID,
                                       int bodypartIdx = -1,
                                       int submodelIdx = 0,
                                       int skinIdx = 0,
                                       const std::string& debugName = "<memory>",
                                       int seqIdx = 0) {
        if (buf.size() < sizeof(studiohdr_t)) {
            throw std::runtime_error("MDL data too small: " + debugName);
        }
        const auto* hdr = reinterpret_cast<const studiohdr_t*>(buf.data());
        if (hdr->id != 0x54534449 || hdr->version != 10) {
            throw std::runtime_error("Unsupported MDL format (expected GoldSrc v10 IDST): " + debugName);
        }

        MdlModelData result;
        std::vector<uint32_t> texWidths;
        std::vector<uint32_t> texHeights;

        const studiohdr_t* texHdr = hdr;
        const std::vector<uint8_t>* activeTexBuf = &buf;

        if (hdr->numtextures == 0 && externalTexBuf && externalTexBuf->size() >= sizeof(studiohdr_t)) {
            const auto* extHdr = reinterpret_cast<const studiohdr_t*>(externalTexBuf->data());
            if (extHdr->id == 0x54534449 && extHdr->version == 10 && extHdr->numtextures > 0) {
                texHdr = extHdr;
                activeTexBuf = externalTexBuf;
            }
        }

        ExtractTextures(*activeTexBuf, texHdr, result.textures, texWidths, texHeights);

        const int numSkins = std::max(1, texHdr->numskinfamilies);
        const int numSkinRefs = std::max(0, texHdr->numskinref);
        const int clampedSkin = (skinIdx >= 0 && skinIdx < numSkins) ? skinIdx : 0;

        const int16_t* skinRefTable = nullptr;
        if (texHdr->skinindex >= 0 && numSkinRefs > 0 &&
            static_cast<size_t>(texHdr->skinindex) + static_cast<size_t>(numSkins) * numSkinRefs * sizeof(int16_t) <= activeTexBuf->size()) {
            skinRefTable = reinterpret_cast<const int16_t*>(activeTexBuf->data() + texHdr->skinindex) + clampedSkin * numSkinRefs;
        }

        if (hdr->numbodyparts <= 0 || hdr->bodypartindex < 0 ||
            static_cast<size_t>(hdr->bodypartindex) + static_cast<size_t>(hdr->numbodyparts) * sizeof(mstudiobodyparts_t) > buf.size()) {
            return result;
        }

        const std::vector<Mat3x4> boneTransforms = ComputeBoneTransforms(buf, hdr, seqIdx);

        const auto* bodyparts = reinterpret_cast<const mstudiobodyparts_t*>(buf.data() + hdr->bodypartindex);
        const int bpStart = (bodypartIdx >= 0 && bodypartIdx < hdr->numbodyparts) ? bodypartIdx : 0;
        const int bpEnd = (bodypartIdx >= 0 && bodypartIdx < hdr->numbodyparts) ? (bodypartIdx + 1) : hdr->numbodyparts;

        for (int bp = bpStart; bp < bpEnd; ++bp) {
            if (bodyparts[bp].nummodels <= 0 || bodyparts[bp].modelindex < 0) continue;
            size_t mdlTableBytes = static_cast<size_t>(bodyparts[bp].nummodels) * sizeof(mstudiomodel_t);
            if (static_cast<size_t>(bodyparts[bp].modelindex) + mdlTableBytes > buf.size()) continue;

            const auto* models = reinterpret_cast<const mstudiomodel_t*>(buf.data() + bodyparts[bp].modelindex);
            int smIdx = (submodelIdx >= 0 && submodelIdx < bodyparts[bp].nummodels) ? submodelIdx : 0;
            const auto& mdl = models[smIdx];

            if (mdl.numverts <= 0 || mdl.numnorms <= 0 || mdl.nummesh <= 0) continue;
            if (mdl.vertindex < 0 || static_cast<size_t>(mdl.vertindex) + static_cast<size_t>(mdl.numverts) * 12 > buf.size()) continue;
            if (mdl.normindex < 0 || static_cast<size_t>(mdl.normindex) + static_cast<size_t>(mdl.numnorms) * 12 > buf.size()) continue;
            if (mdl.meshindex < 0 || static_cast<size_t>(mdl.meshindex) + static_cast<size_t>(mdl.nummesh) * sizeof(mstudiomesh_t) > buf.size()) continue;

            const auto* verts = reinterpret_cast<const float*>(buf.data() + mdl.vertindex);
            const auto* norms = reinterpret_cast<const float*>(buf.data() + mdl.normindex);
            const auto* meshes = reinterpret_cast<const mstudiomesh_t*>(buf.data() + mdl.meshindex);
            const uint8_t* vertBones = (mdl.vertinfoindex >= 0 &&
                static_cast<size_t>(mdl.vertinfoindex) + static_cast<size_t>(mdl.numverts) <= buf.size())
                ? (buf.data() + mdl.vertinfoindex) : nullptr;
            const uint8_t* normBones = (mdl.norminfoindex >= 0 &&
                static_cast<size_t>(mdl.norminfoindex) + static_cast<size_t>(mdl.numnorms) <= buf.size())
                ? (buf.data() + mdl.norminfoindex) : nullptr;

            for (int m = 0; m < mdl.nummesh; ++m) {
                const auto& mesh = meshes[m];
                if (mesh.triindex < 0 || static_cast<size_t>(mesh.triindex) + 2 > buf.size()) continue;

                int16_t texIdx = -1;
                if (skinRefTable && mesh.skinref >= 0 && mesh.skinref < numSkinRefs) {
                    texIdx = skinRefTable[mesh.skinref];
                } else if (mesh.skinref >= 0 && mesh.skinref < static_cast<int32_t>(result.textures.size())) {
                    texIdx = static_cast<int16_t>(mesh.skinref);
                }

                uint32_t bindlessID = 0;
                float invW = 1.0f;
                float invH = 1.0f;
                if (texIdx >= 0 && static_cast<size_t>(texIdx) < result.textures.size()) {
                    bindlessID = baseBindlessTexID + static_cast<uint32_t>(texIdx);
                    invW = 1.0f / static_cast<float>(std::max(1u, texWidths[texIdx]));
                    invH = 1.0f / static_cast<float>(std::max(1u, texHeights[texIdx]));
                }

                const int16_t* tricmds = reinterpret_cast<const int16_t*>(buf.data() + mesh.triindex);
                const int16_t* tricmdsEnd = reinterpret_cast<const int16_t*>(buf.data() + buf.size());

                while (tricmds < tricmdsEnd) {
                    int16_t count = *tricmds++;
                    if (count == 0) break;

                    bool isFan = (count < 0);
                    int numVerts = isFan ? -count : count;
                    if (tricmds + static_cast<size_t>(numVerts) * 4 > tricmdsEnd) break;

                    std::vector<MdlVertex> strip;
                    strip.reserve(static_cast<size_t>(numVerts));
                    for (int v = 0; v < numVerts; ++v) {
                        int16_t vIdx = tricmds[0];
                        int16_t nIdx = tricmds[1];
                        int16_t s    = tricmds[2];
                        int16_t t    = tricmds[3];
                        tricmds += 4;

                        MdlVertex mv{};
                        if (vIdx >= 0 && vIdx < mdl.numverts) {
                            const float* rawPos = &verts[vIdx * 3];
                            if (vertBones && vertBones[vIdx] < boneTransforms.size()) {
                                TransformPoint(rawPos, boneTransforms[vertBones[vIdx]], mv.pos);
                            } else {
                                mv.pos[0] = rawPos[0];
                                mv.pos[1] = rawPos[1];
                                mv.pos[2] = rawPos[2];
                            }
                        }
                        if (nIdx >= 0 && nIdx < mdl.numnorms) {
                            const float* rawNorm = &norms[nIdx * 3];
                            if (normBones && normBones[nIdx] < boneTransforms.size()) {
                                RotateVector(rawNorm, boneTransforms[normBones[nIdx]], mv.normal);
                            } else {
                                std::memcpy(mv.normal, rawNorm, 12);
                            }
                        } else {
                            mv.normal[2] = 1.0f;
                        }
                        mv.uv[0] = s * invW;
                        mv.uv[1] = t * invH;
                        mv.texID = bindlessID;
                        strip.push_back(mv);
                    }

                    for (int i = 2; i < numVerts; ++i) {
                        if (isFan) {
                            result.vertices.push_back(strip[0]);
                            result.vertices.push_back(strip[i - 1]);
                            result.vertices.push_back(strip[i]);
                        } else {
                            if (i % 2 == 0) {
                                result.vertices.push_back(strip[i - 2]);
                                result.vertices.push_back(strip[i - 1]);
                                result.vertices.push_back(strip[i]);
                            } else {
                                result.vertices.push_back(strip[i - 1]);
                                result.vertices.push_back(strip[i - 2]);
                                result.vertices.push_back(strip[i]);
                            }
                        }
                    }
                }
            }
        }
        return result;
    }

    static MdlModelData Load(const std::filesystem::path& filepath,
                             uint32_t baseBindlessTexID,
                             int bodypartIdx = -1,
                             int submodelIdx = 0,
                             int skinIdx = 0,
                             int seqIdx = 0) {
        std::vector<uint8_t> buf = ReadFileBytes(filepath);
        const auto* hdr = reinterpret_cast<const studiohdr_t*>(buf.data());
        std::vector<uint8_t> externalTexBuf;
        const std::vector<uint8_t>* extPtr = nullptr;
        if (hdr->id == 0x54534449 && hdr->version == 10 && hdr->numtextures == 0) {
            std::filesystem::path texPath = filepath;
            texPath.replace_filename(filepath.stem().string() + "T" + filepath.extension().string());
            if (std::filesystem::exists(texPath)) {
                try {
                    externalTexBuf = ReadFileBytes(texPath);
                    extPtr = &externalTexBuf;
                } catch (...) {
                }
            }
        }
        return LoadFromMemory(buf, extPtr, baseBindlessTexID, bodypartIdx, submodelIdx, skinIdx, filepath.string(), seqIdx);
    }
};
