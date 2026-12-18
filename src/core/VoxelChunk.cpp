#include "VoxelChunk.h"
#include "VoxelWorld.h"
#include "VoxelProp.h"
#include "rle.h"
#include "lzss.h"
#include <cstdlib>
#include <cstring>

bool VoxelChunk_GetCompressionType(uint16_t* outData, int compressionType, const uint16_t* data, uint32_t size)
{
	if (!outData || !data)
		return false;

	if (compressionType == 7)
	{
		if (size != g_iChunkDataSize)
			return false;
		std::memcpy(outData, data, g_iChunkDataSize);
		return true;
	}
	else if (compressionType == 9)
	{
		return RLE_Decompress(reinterpret_cast<const uint8_t*>(data), size, reinterpret_cast<uint8_t*>(outData), g_iChunkDataSize) == g_iChunkDataSize;
	}
	else if (compressionType == 8)
	{
		uint32_t state[2] = { 0, 0 };
		return LZSS_Decompress(const_cast<uint8_t*>(reinterpret_cast<const uint8_t*>(data)), reinterpret_cast<uint8_t*>(outData), state) == g_iChunkDataSize;
	}
	return false;
}

CVoxelChunk::CVoxelChunk() = default;

CVoxelChunk::~CVoxelChunk()
{
	std::free(m_pBackupChunkData);
	std::free(m_pRawChunkData);
	std::free(m_pChunkNeighbor);
	std::free(m_pChunkMetadataData);
	m_pBackupChunkData = nullptr;
	m_pRawChunkData = nullptr;
	m_pChunkNeighbor = nullptr;
	m_pChunkMetadataData = nullptr;
}

void CVoxelChunk::SetDefaultChunk(CVoxelWorld* world, const vxl3_t* coords)
{
	m_pWorld = world;
	m_vecStartCoords = *coords;
	m_vecBoundMin.x = (coords->x * g_vxl640.x) + g_vecNegativeMaxHalfCoords.x;
	m_vecBoundMin.y = (coords->y * g_vxl640.y) + g_vecNegativeMaxHalfCoords.y;
	m_vecBoundMin.z = (coords->z * g_vxl640.z) + g_vecNegativeMaxHalfCoords.z;
	m_vecBoundMax.x = (coords->x + 1) * g_vxl640.x + g_vecNegativeMaxHalfCoords.x;
	m_vecBoundMax.y = (coords->y + 1) * g_vxl640.y + g_vecNegativeMaxHalfCoords.y;
	m_vecBoundMax.z = (coords->z + 1) * g_vxl640.z + g_vecNegativeMaxHalfCoords.z;
}

void CVoxelChunk::MarkDirty()
{
	m_bDirty = true;
	flags |= g_flRestored;
}

void CVoxelChunk::RebuildChunkData()
{
	if (!m_pRawChunkData)
		return;
	if (!m_bDirty && m_pChunkMetadataData)
		return;

	m_bDirty = false;
	flags &= (uint8_t)(~g_flRestored);

	std::vector<uint16_t> rleBuf(8192);
	uint32_t rleBytes = RLE_Compress(m_pRawChunkData, g_iChunkDataSize / sizeof(uint16_t), rleBuf.data(), (uint32_t)rleBuf.size());

	const void* payload = m_pRawChunkData;
	uint32_t dataSize = g_iChunkDataSize;
	uint8_t compressionType = 7;

	if (rleBytes > 0 && rleBytes < g_iChunkDataSize)
	{
		payload = rleBuf.data();
		dataSize = rleBytes;
		compressionType = 9;
	}

	if (m_pChunkMetadataData)
	{
		std::free(m_pChunkMetadataData);
		m_pChunkMetadataData = nullptr;
	}

	CVoxelChunkMeta* meta = static_cast<CVoxelChunkMeta*>(std::malloc(dataSize + 8));
	if (!meta)
		return;

	meta->m_usIDx = 0;
	meta->m_usMetadataSize = static_cast<uint16_t>(dataSize + 8);
	meta->coordX = static_cast<uint8_t>(m_vecStartCoords.x);
	meta->coordY = static_cast<uint8_t>(m_vecStartCoords.y);
	meta->coordZ = static_cast<uint8_t>(m_vecStartCoords.z);
	meta->compressionType = compressionType;
	std::memcpy(meta->pData, payload, dataSize);
	m_pChunkMetadataData = meta;
}

bool CVoxelChunk::SetEmptyChunk()
{
	if (!m_pRawChunkData)
		m_pRawChunkData = static_cast<uint16_t*>(std::malloc(g_iChunkDataSize));
	if (m_pRawChunkData)
		std::memset(m_pRawChunkData, 0, g_iChunkDataSize);
	return m_pRawChunkData != nullptr;
}

void CVoxelChunk::SetChunkNeighbor(const vxl3_t* coords)
{
	if (m_pChunkNeighbor)
		m_pChunkNeighbor[256 * (coords->z % 16) + 16 * (coords->y % 16) + (coords->x % 16)] = 0;
}

void CVoxelChunk::SetEmptyChunkNeighbor(const vxl3_t* coords, const vxl3_t* chunk)
{
	if (!m_pChunkNeighbor)
	{
		m_pChunkNeighbor = static_cast<uint16_t*>(std::malloc(g_iChunkDataSize));
		if (!m_pChunkNeighbor) return;
		std::memset(m_pChunkNeighbor, 0, g_iChunkDataSize);
	}
	int xDiff = chunk->x - coords->x;
	int yDiff = chunk->y - coords->y;
	int zDiff = chunk->z - coords->z;

	int index = (coords->z % 16) * 256 + (coords->y % 16) * 16 + (coords->x % 16);

	uint16_t packed = 1u;
	if (xDiff < 0) packed |= (1u << 1);
	packed |= static_cast<uint16_t>((std::abs(xDiff) & 0xF) << 2);
	if (yDiff < 0) packed |= (1u << 6);
	packed |= static_cast<uint16_t>((std::abs(yDiff) & 0xF) << 7);
	if (zDiff < 0) packed |= (1u << 11);
	packed |= static_cast<uint16_t>((std::abs(zDiff) & 0xF) << 12);

	m_pChunkNeighbor[index] = packed;
}

uint16_t* CVoxelChunk::ReadChunkData(const vxl3_t* coords) const
{
	if (!m_pRawChunkData)
		return nullptr;
	return &m_pRawChunkData[256 * coords->z + 16 * coords->y + coords->x];
}

uint32_t CVoxelChunk::CountNonAirBlocks() const
{
	if (!m_pRawChunkData)
		return 0;
	uint32_t count = 0;
	for (int i = 0; i < 4096; ++i)
	{
		if ((m_pRawChunkData[i] & VXL_PROP_BIT) != 0)
			++count;
	}
	return count;
}

bool CVoxelChunk::DecompressChunk(const CVoxelChunkMeta* meta)
{
	if (!meta || meta->m_usMetadataSize < 8)
		return false;
	if (!m_pRawChunkData)
		m_pRawChunkData = static_cast<uint16_t*>(std::malloc(g_iChunkDataSize));
	if (!m_pRawChunkData)
		return false;

	if (!VoxelChunk_GetCompressionType(m_pRawChunkData, meta->compressionType, meta->pData, meta->m_usMetadataSize - 8))
	{
		std::free(m_pRawChunkData);
		m_pRawChunkData = nullptr;
		return false;
	}
	return true;
}

uint8_t CVoxelChunk::InitProp()
{
	if (!m_pRawChunkData)
		return 0;

	bool modified = false;
	for (int i = 0; i < 4096; ++i)
	{
		uint16_t voxel = m_pRawChunkData[i];
		if (!CVoxelProp::GetVoxelProp(voxel & VXL_PROP_BIT))
		{
			m_pRawChunkData[i] = (voxel & 0xF000) | 0x5C7;
			modified = true;
		}
	}
	if (modified)
		MarkDirty();
	return modified ? 1 : 0;
}

void CVoxelChunk::ReadBlockProp()
{
	if (!m_pRawChunkData || !m_pWorld)
		return;

	uint16_t chunkData = 0;
	for (int x = 0; x < 16; ++x)
	{
		for (int y = 0; y < 16; ++y)
		{
			for (int z = 0; z < 16; ++z)
			{
				vxl3_t pos{
					x + 16 * m_vecStartCoords.x,
					y + 16 * m_vecStartCoords.y,
					z + 16 * m_vecStartCoords.z
				};
				m_pWorld->ReadChunkProp(&pos, &m_pRawChunkData[z * 256 + y * 16 + x], &chunkData);
			}
		}
	}
}

int CVoxelChunk::GetNeighborCoords(const vxl3_t* coords) const
{
	if (!m_pChunkNeighbor)
		return 0;
	uint16_t neighbor = m_pChunkNeighbor[256 * (coords->z % 16) + 16 * (coords->y % 16) + (coords->x % 16)];
	if ((neighbor & 1) == 0)
		return 0;
	int offsetX = (neighbor >> 2) & 0xF;
	int offsetY = (neighbor >> 7) & 0xF;
	if ((neighbor & 2) != 0)
		offsetX = -offsetX;
	if ((neighbor & 0x40) != 0)
		offsetY = -offsetY;

	vxl3_t adjustCoords;
	adjustCoords.x = coords->x + offsetX;
	adjustCoords.y = coords->y + offsetY;
	adjustCoords.z = coords->z + (int)(neighbor >> 12) * ((neighbor & 0x800) != 0 ? -1 : 1);
	return (int)EncodeCoords(&adjustCoords);
}

uint8_t CVoxelChunk::FindNeighborProps()
{
	if ((flags & g_flUnk32) == 0)
		return 0;

	flags &= ~g_flUnk32;
	if (!m_pRawChunkData)
		return 0;

	bool modified = false;
	for (int i = 0; i < 4096; ++i)
	{
		uint16_t voxel = m_pRawChunkData[i];
		CVoxelProp* prop = CVoxelProp::GetVoxelProp(voxel & VXL_PROP_BIT);
		if (!prop || prop->m_iIsDummyBlock != 1 || (m_pChunkNeighbor && (m_pChunkNeighbor[i] & 1) != 0))
			continue;
		m_pRawChunkData[i] = (voxel & 0xF000) | 0x5C7;
		modified = true;
	}
	if (modified)
		MarkDirty();
	return modified ? 1 : 0;
}
