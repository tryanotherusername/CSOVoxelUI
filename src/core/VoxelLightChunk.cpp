#include "VoxelLightChunk.h"
#include <cstdlib>
#include <cstring>

CVoxelLightChunk::~CVoxelLightChunk()
{
	std::free(m_pStruct);
	m_pStruct = nullptr;
}

void CVoxelLightChunk::Set(const vxl3_t* coords, const CVoxelLightChunkData* data)
{
	if (!m_pStruct)
	{
		m_pStruct = static_cast<CVoxelLightChunkData*>(std::malloc(4096 * sizeof(CVoxelLightChunkData)));
		if (m_pStruct)
			std::memset(m_pStruct, 0, 4096 * sizeof(CVoxelLightChunkData));
	}
	if (m_pStruct && coords && data)
		m_pStruct[256 * coords->z + 16 * coords->y + coords->x] = *data;
}

CVoxelLightChunkData* CVoxelLightChunk::GetData(const vxl3_t* coords)
{
	if (!m_pStruct || !coords)
		return &m_data;
	return &m_pStruct[256 * coords->z + 16 * coords->y + coords->x];
}
