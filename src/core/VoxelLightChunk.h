#pragma once

#include "Types.h"

#pragma pack(push, 1)
struct CVoxelLightChunkData
{
	uint8_t unk1 = 0;
	uint8_t unk2 = 0;
	uint8_t unk3 = 0;
};
#pragma pack(pop)

static_assert(sizeof(CVoxelLightChunkData) == 3, "CVoxelLightChunkData must be 3 bytes");

class CVoxelLightChunk
{
public:
	CVoxelLightChunk() = default;
	~CVoxelLightChunk();

	CVoxelLightChunk(const CVoxelLightChunk&) = delete;
	CVoxelLightChunk& operator=(const CVoxelLightChunk&) = delete;

	CVoxelLightChunkData* m_pStruct = nullptr;
	CVoxelLightChunkData m_data{};

	void Set(const vxl3_t* coords, const CVoxelLightChunkData* data);
	CVoxelLightChunkData* GetData(const vxl3_t* coords);
};

struct VoxelLightChunkHolder
{
	int m_iSize = MAXCHUNKS;
	CVoxelLightChunk m_lightChunks[MAXCHUNKS];
};
