#pragma once

#include "Types.h"

class CVoxelSection;

class CVoxelDoc
{
public:
	CVoxelDoc() = default;
	~CVoxelDoc();

	CVoxelDoc(const CVoxelDoc&) = delete;
	CVoxelDoc& operator=(const CVoxelDoc&) = delete;

	std::vector<uint8_t> m_uncompressedBuffer;
	const uint8_t* m_pData = nullptr;
	const uint8_t* m_pDataEnd = nullptr;
	const uint8_t* m_pReadData = nullptr;
	const char* m_szIdentifier = nullptr;
	uint32_t m_iReadChunkLength = 0;
	CVoxelSection* m_pFirstSection = nullptr;
	std::string m_strSectionName;
	bool m_bHasError = false;
	std::unordered_map<std::string, CVoxelSection*> m_umapStrSections;
	std::vector<CVoxelSection*> m_vecSections;

	void Clear();
	bool Load(const uint8_t* data, size_t dataSize, bool isDecData, std::string* outError = nullptr);
	bool Parse();

	void SerializeUncompressed(std::vector<uint8_t>& out) const;
	bool SaveToVxl(std::vector<uint8_t>& out, std::string* outError = nullptr) const;
	bool SaveToDecData(std::vector<uint8_t>& out) const;

	CVoxelSection* GetSection(const char* key) const;
	CVoxelSection* CreateSection(const char* key);

private:
	bool ReadUntil(const char* chars);
	bool MatchIdentifier(char id) const;
	void HandleError();
	bool ParseChunk();
	bool ReadSection();
	bool ProcessSection(int mode);
};
