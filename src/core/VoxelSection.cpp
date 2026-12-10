#include "VoxelSection.h"
#include "VoxelChunk.h"

CVoxelSection::CVoxelSection(const char* key)
{
	m_strSectionName = key ? key : "";
}

CVoxelSection::~CVoxelSection()
{
	for (auto& kv : m_umapStrChunkValue)
	{
		for (VoxelChunkDataStorage* s : kv.second)
			delete s;
	}
	m_umapStrChunkValue.clear();
	m_vecMeta.clear();
	m_vecChunkMetaStorage = nullptr;
}

void* CVoxelSection::GetValue(const char* key, uint32_t* size)
{
	if (!key) return nullptr;
	auto it = m_umapStrChunkValue.find(key);
	if (it == m_umapStrChunkValue.end() || it->second.empty())
		return nullptr;

	VoxelChunkDataStorage* first = it->second[0];
	if (size)
		*size = first->m_size;
	return first->Data();
}

const void* CVoxelSection::GetValue(const char* key, uint32_t* size) const
{
	if (!key) return nullptr;
	auto it = m_umapStrChunkValue.find(key);
	if (it == m_umapStrChunkValue.end() || it->second.empty())
		return nullptr;

	const VoxelChunkDataStorage* first = it->second[0];
	if (size)
		*size = first->m_size;
	return first->Data();
}

bool CVoxelSection::WriteData(const char* key, const void* pData, uint32_t size, bool isBinary)
{
	return CreateChunkValue(key, pData, size, isBinary);
}

bool CVoxelSection::CreateChunkValue(const char* sectionKey, const void* pValue, uint32_t length, bool isBinary)
{
	if (!sectionKey || length == 0)
		return false;

	std::string strKey(sectionKey);
	auto it = m_umapStrChunkValue.find(strKey);
	if (it == m_umapStrChunkValue.end())
	{
		auto res = m_umapStrChunkValue.emplace(strKey, std::vector<VoxelChunkDataStorage*>());
		it = res.first;
		m_vecMeta.push_back(strKey);
	}
	it->second.push_back(new VoxelChunkDataStorage(pValue, length, isBinary));
	return true;
}

uint32_t CVoxelSection::CountData(const char* key)
{
	if (!key) return 0;
	auto it = m_umapStrChunkValue.find(key);
	if (it == m_umapStrChunkValue.end())
	{
		m_vecChunkMetaStorage = nullptr;
		return 0;
	}
	m_vecChunkMetaStorage = &it->second;
	return (uint32_t)it->second.size();
}

CVoxelChunkMeta* CVoxelSection::GetChunkMeta(int id, uint32_t* size)
{
	if (!m_vecChunkMetaStorage || id < 0 || (size_t)id >= m_vecChunkMetaStorage->size())
		return nullptr;
	VoxelChunkDataStorage* storage = m_vecChunkMetaStorage->at(id);
	if (size)
		*size = storage->m_size;
	return (CVoxelChunkMeta*)storage->Data();
}

void CVoxelSection::WriteToBuffer(std::vector<uint8_t>& out) const
{
	auto appendBytes = [&](const void* ptr, size_t n) {
		const uint8_t* p = static_cast<const uint8_t*>(ptr);
		out.insert(out.end(), p, p + n);
	};

	out.push_back('[');
	appendBytes(m_strSectionName.data(), m_strSectionName.size());
	out.push_back(']');
	out.push_back('\n');

	for (const std::string& key : m_vecMeta)
	{
		auto it = m_umapStrChunkValue.find(key);
		if (it == m_umapStrChunkValue.end())
			continue;

		const auto& entries = it->second;
		for (size_t idx = 0; idx < entries.size(); ++idx)
		{
			const VoxelChunkDataStorage* entry = entries[idx];
			if (idx == 0)
				appendBytes(key.data(), key.size());
			else
				out.push_back('+');

			if (entry->m_bType4)
			{
				out.push_back(':');
				appendBytes(&entry->m_size, sizeof(uint32_t));
			}
			else
			{
				out.push_back('=');
			}

			appendBytes(entry->Data(), entry->m_size);
			out.push_back('\n');
		}
	}
}
