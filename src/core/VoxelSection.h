#pragma once

#include "Types.h"

struct CVoxelChunkMeta;

struct VoxelChunkDataStorage
{
	std::vector<uint8_t> m_storage; // owned bytes + trailing '\0'
	uint32_t m_size = 0;
	bool m_bType4 = false;          // true = binary (':<u32 size><data>'), false = text ('=<data>')

	VoxelChunkDataStorage(const void* pData, uint32_t size, bool isBinary)
		: m_size(size), m_bType4(isBinary)
	{
		m_storage.resize((size_t)size + 1);
		if (size > 0 && pData)
			std::memcpy(m_storage.data(), pData, size);
		m_storage[size] = 0;
	}

	void* Data() { return m_storage.data(); }
	const void* Data() const { return m_storage.data(); }
};

class CVoxelSection
{
public:
	explicit CVoxelSection(const char* key);
	~CVoxelSection();

	CVoxelSection(const CVoxelSection&) = delete;
	CVoxelSection& operator=(const CVoxelSection&) = delete;

	std::string m_strSectionName;
	std::unordered_map<std::string, std::vector<VoxelChunkDataStorage*>> m_umapStrChunkValue;
	std::vector<std::string> m_vecMeta; // Insertion order of keys
	std::vector<VoxelChunkDataStorage*>* m_vecChunkMetaStorage = nullptr;

	void* GetValue(const char* key, uint32_t* size = nullptr);
	const void* GetValue(const char* key, uint32_t* size = nullptr) const;
	bool WriteData(const char* key, const void* pData, uint32_t size, bool isBinary);

	uint32_t CountData(const char* key);
	CVoxelChunkMeta* GetChunkMeta(int id, uint32_t* size = nullptr);

	bool CreateChunkValue(const char* sectionKey, const void* pValue, uint32_t length, bool isBinary);
	void WriteToBuffer(std::vector<uint8_t>& out) const;
};
