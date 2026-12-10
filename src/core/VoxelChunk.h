#pragma once

#include "Types.h"

#define FL_RESTORE 0x8
#define FL_UNKC 0xC
#define FL_UNK18 0x18
#define VXL_PROP_BIT 0xFFF

class CVoxelWorld;

inline constexpr uint8_t g_flRestored = 8;
inline constexpr uint8_t g_flUnchanged = 12;
inline constexpr uint8_t g_flChanged = 24;
inline constexpr uint8_t g_flUnk32 = 32;

inline constexpr uint32_t g_iChunkDataSize = 8192;
inline constexpr vxl3_t g_vxlMaxChunkSize = { 24, 24, 12 };
inline constexpr vxl3_t g_vxlMaxCoords = { 384, 384, 192 };
inline constexpr vxl3_t g_vxl640 = { 640, 640, 640 };
inline constexpr vxl3_t g_vxlNegativeMaxHalfCoords = { -g_vxlMaxCoords.x / 2, -g_vxlMaxCoords.y / 2, -g_vxlMaxCoords.z / 2 };
inline constexpr vec3_t g_vecNegativeMaxHalfCoords = { -(g_vxlMaxCoords.x * 40.0f) * 0.5f, -(g_vxlMaxCoords.y * 40.0f) * 0.5f, -(g_vxlMaxCoords.z * 40.0f) * 0.5f };

#pragma pack(push, 1)
struct CVoxelChunkMeta
{
	uint16_t m_usIDx;
	uint16_t m_usMetadataSize;
	uint8_t coordX;
	uint8_t coordY;
	uint8_t coordZ;
	uint8_t compressionType; // 7 = NONE, 8 = LZSS/QuickLZ, 9 = RLE
	uint16_t pData[4096];
};
#pragma pack(pop)

class CVoxelChunk
{
public:
	CVoxelChunk();
	~CVoxelChunk();

	CVoxelChunk(const CVoxelChunk&) = delete;
	CVoxelChunk& operator=(const CVoxelChunk&) = delete;

	CVoxelWorld* m_pWorld = nullptr;
	vxl3_t m_vecStartCoords{ 0, 0, 0 };
	vec3_t m_vecBoundMin{ 0, 0, 0 };
	vec3_t m_vecBoundMax{ 0, 0, 0 };
	uint8_t flags = 0;
	uint16_t* m_pBackupChunkData = nullptr;
	uint16_t* m_pRawChunkData = nullptr; // [256 * z + 16 * y + x]
	uint16_t* m_pChunkNeighbor = nullptr;
	CVoxelChunkMeta* m_pChunkMetadataData = nullptr;
	bool m_bDirty = false;

	void SetDefaultChunk(CVoxelWorld* world, const vxl3_t* coords);
	void MarkDirty();
	void RebuildChunkData();
	bool DecompressChunk(const CVoxelChunkMeta* meta);
	bool SetEmptyChunk();
	void SetChunkNeighbor(const vxl3_t* coords);
	void SetEmptyChunkNeighbor(const vxl3_t* coords, const vxl3_t* chunk);
	uint16_t* ReadChunkData(const vxl3_t* coords) const;
	uint32_t CountNonAirBlocks() const;

	int GetNeighborCoords(const vxl3_t* coords) const;
	uint8_t FindNeighborProps();
	uint8_t InitProp();
	void ReadBlockProp();
};

struct VoxelChunkHolder
{
	uint32_t m_iSize = MAXCHUNKS;
	CVoxelChunk m_chunks[MAXCHUNKS];
};

bool VoxelChunk_GetCompressionType(uint16_t* outData, int compressionType, const uint16_t* data, uint32_t size);
