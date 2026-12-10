#include "VoxelDoc.h"
#include "VoxelSection.h"

#include "LzmaDec.h"
#include "LzmaEnc.h"
#include <cstdlib>

static void* SzAlloc(ISzAllocPtr, size_t size) { return std::malloc(size); }
static void SzFree(ISzAllocPtr, void* address) { std::free(address); }
static ISzAlloc g_LzmaAlloc = { SzAlloc, SzFree };

CVoxelDoc::~CVoxelDoc()
{
	Clear();
}

void CVoxelDoc::Clear()
{
	for (CVoxelSection* sec : m_vecSections)
		delete sec;
	m_vecSections.clear();
	m_umapStrSections.clear();
	m_uncompressedBuffer.clear();
	m_pData = nullptr;
	m_pDataEnd = nullptr;
	m_pReadData = nullptr;
	m_szIdentifier = nullptr;
	m_iReadChunkLength = 0;
	m_pFirstSection = nullptr;
	m_strSectionName.clear();
	m_bHasError = false;
}

bool CVoxelDoc::Load(const uint8_t* data, size_t dataSize, bool isDecData, std::string* outError)
{
	Clear();

	if (!data || dataSize == 0)
	{
		if (outError) *outError = "Empty input buffer.";
		return false;
	}

	if (!isDecData)
	{
		if (dataSize < sizeof(VoxelHeader))
		{
			if (outError) *outError = "File smaller than 21-byte VoxelHeader.";
			return false;
		}
		const VoxelHeader* header = reinterpret_cast<const VoxelHeader*>(data);
		if (std::memcmp(header->m_szMagic1, "csov", 4) != 0 ||
			std::memcmp(header->m_szMagic2, "....", 4) != 0 ||
			header->m_iMagic != 20151001)
		{
			if (outError) *outError = "Invalid VXL header magic/version.";
			return false;
		}

		const uint8_t* pDataStart = data + sizeof(VoxelHeader);
		SizeT iCompressedSize = dataSize - sizeof(VoxelHeader);
		SizeT iDecompressedSize = header->m_iOriginalFileSize;
		if (iDecompressedSize == 0)
		{
			if (outError) *outError = "Header reports 0 uncompressed size.";
			return false;
		}

		m_uncompressedBuffer.resize(iDecompressedSize);
		ELzmaStatus status = LZMA_STATUS_NOT_SPECIFIED;
		SRes res = LzmaDecode(
			m_uncompressedBuffer.data(),
			&iDecompressedSize,
			pDataStart,
			&iCompressedSize,
			header->m_pProps,
			LZMA_PROPS_SIZE,
			LZMA_FINISH_ANY,
			&status,
			&g_LzmaAlloc);

		if (res != SZ_OK)
		{
			m_uncompressedBuffer.clear();
			if (outError) *outError = "LZMA decompression failed (code " + std::to_string(res) + ").";
			return false;
		}

		m_pData = m_uncompressedBuffer.data();
		m_pDataEnd = m_pData + iDecompressedSize;
	}
	else
	{
		m_pData = data;
		m_pDataEnd = data + dataSize;
	}

	m_pReadData = m_pData;
	m_szIdentifier = nullptr;
	m_iReadChunkLength = 0;

	if (!Parse())
	{
		if (outError) *outError = "CVoxelDoc::Parse failed.";
		return false;
	}
	return true;
}

bool CVoxelDoc::Parse()
{
	const uint8_t* pEnd = m_pDataEnd;
	while (m_pReadData < pEnd)
	{
		char c = (char)*m_pReadData;
		if (c != ' ' && c != '\t' && c != '\r' && c != '\n')
			break;
		++m_pReadData;
	}

	while (m_pReadData < pEnd)
	{
		if (ReadSection())
		{
			while (m_pReadData < pEnd)
			{
				char c = (char)*m_pReadData;
				if (c != ' ' && c != '\t' && c != '\r' && c != '\n')
					break;
				++m_pReadData;
			}

			while (m_pReadData < pEnd)
			{
				if (MatchIdentifier('['))
					break;

				if (ParseChunk())
				{
					while (m_pReadData < pEnd)
					{
						char p = (char)*m_pReadData;
						if (p != ' ' && p != '\t' && p != '\r' && p != '\n')
							break;
						++m_pReadData;
					}
				}
				else
				{
					if (!m_bHasError)
						m_bHasError = true;

					while (m_pReadData < pEnd && *m_pReadData != '\n')
						++m_pReadData;
					if (m_pReadData < pEnd)
						++m_pReadData;
				}
			}
		}
		else
		{
			HandleError();
		}
	}
	return !m_bHasError;
}

bool CVoxelDoc::ReadUntil(const char* id)
{
	const uint8_t* pEnd = m_pDataEnd;
	const uint8_t* pStart = m_pReadData;

	if (pStart >= pEnd)
		return false;

	while (m_pReadData < pEnd)
	{
		char cur = (char)*m_pReadData;
		bool matched = false;
		for (const char* pId = id; *pId; ++pId)
		{
			if (cur == *pId)
			{
				matched = true;
				break;
			}
		}
		if (matched)
		{
			uint32_t length = (uint32_t)(m_pReadData - pStart);
			if (length == 0)
				return false;
			m_iReadChunkLength = length;
			m_szIdentifier = reinterpret_cast<const char*>(pStart);
			return true;
		}
		++m_pReadData;
	}
	return false;
}

bool CVoxelDoc::ProcessSection(int mode)
{
	if (mode == 0)
	{
		std::string bufferName(m_szIdentifier, m_iReadChunkLength);
		m_pFirstSection = CreateSection(bufferName.c_str());
		m_strSectionName.clear();
		return true;
	}
	return false;
}

CVoxelSection* CVoxelDoc::CreateSection(const char* key)
{
	CVoxelSection* section = GetSection(key);
	if (section)
		return section;

	section = new CVoxelSection(key);
	m_umapStrSections.emplace(std::string(key), section);
	m_vecSections.push_back(section);
	return section;
}

CVoxelSection* CVoxelDoc::GetSection(const char* key) const
{
	if (!key) return nullptr;
	auto it = m_umapStrSections.find(key);
	return (it == m_umapStrSections.end()) ? nullptr : it->second;
}

bool CVoxelDoc::ParseChunk()
{
	if (m_pReadData < m_pDataEnd && *m_pReadData == '+')
	{
		m_szIdentifier = reinterpret_cast<const char*>(m_pReadData);
		m_iReadChunkLength = 1;
		++m_pReadData;
	}
	else
	{
		if (!ReadUntil("=:"))
			return false;
		if (m_pFirstSection)
			m_strSectionName.assign(m_szIdentifier, m_iReadChunkLength);
	}

	const uint8_t* cur = m_pReadData;
	const uint8_t* next = cur + 1;
	if (next > m_pDataEnd)
		return false;

	if (*cur == ':')
	{
		m_pReadData = next;
		if (next + 4 > m_pDataEnd)
			return false;

		uint32_t len = 0;
		std::memcpy(&len, next, sizeof(uint32_t));
		const uint8_t* payload = next + 4;
		m_pReadData = payload;
		if (len == 0 || payload + len > m_pDataEnd)
			return false;

		m_szIdentifier = reinterpret_cast<const char*>(payload);
		m_iReadChunkLength = len;
		m_pReadData = payload + len;

		if (m_pFirstSection && !m_strSectionName.empty())
			m_pFirstSection->CreateChunkValue(m_strSectionName.c_str(), payload, len, true);
		return true;
	}
	else if (*cur == '=')
	{
		m_pReadData = next;
		if (!ReadUntil("\r\n"))
			return false;

		if (m_pFirstSection && !m_strSectionName.empty())
			m_pFirstSection->CreateChunkValue(m_strSectionName.c_str(), m_szIdentifier, m_iReadChunkLength, false);
		return true;
	}

	return false;
}

bool CVoxelDoc::ReadSection()
{
	if (m_pReadData >= m_pDataEnd || *m_pReadData != '[')
		return false;

	++m_pReadData;
	if (!ReadUntil("]"))
		return false;

	ProcessSection(0);

	if (m_pReadData >= m_pDataEnd || *m_pReadData != ']')
		return false;

	++m_pReadData;
	return true;
}

bool CVoxelDoc::MatchIdentifier(char id) const
{
	return m_pReadData < m_pDataEnd && *m_pReadData == (uint8_t)id;
}

void CVoxelDoc::HandleError()
{
	if (!m_bHasError)
		m_bHasError = true;
	while (m_pReadData < m_pDataEnd && *m_pReadData != '\n')
		++m_pReadData;
	if (m_pReadData < m_pDataEnd)
		++m_pReadData;
}

void CVoxelDoc::SerializeUncompressed(std::vector<uint8_t>& out) const
{
	out.clear();
	for (const CVoxelSection* sec : m_vecSections)
	{
		if (sec)
			sec->WriteToBuffer(out);
	}
}

bool CVoxelDoc::SaveToDecData(std::vector<uint8_t>& out) const
{
	SerializeUncompressed(out);
	return !out.empty();
}

bool CVoxelDoc::SaveToVxl(std::vector<uint8_t>& out, std::string* outError) const
{
	std::vector<uint8_t> raw;
	SerializeUncompressed(raw);
	if (raw.empty())
	{
		if (outError) *outError = "Serialized document is empty.";
		return false;
	}

	CLzmaEncProps props;
	LzmaEncProps_Init(&props);
	props.level = 0;
	props.dictSize = 0x10000;
	props.numThreads = 1;

	SizeT destLen = raw.size() + raw.size() / 3 + 128;
	out.resize(sizeof(VoxelHeader) + destLen);

	VoxelHeader* header = reinterpret_cast<VoxelHeader*>(out.data());
	std::memcpy(header->m_szMagic1, "csov", 4);
	std::memcpy(header->m_szMagic2, "....", 4);
	header->m_iMagic = 20151001;
	header->m_iOriginalFileSize = (uint32_t)raw.size();

	SizeT propsSize = LZMA_PROPS_SIZE;
	SRes res = LzmaEncode(
		out.data() + sizeof(VoxelHeader),
		&destLen,
		raw.data(),
		raw.size(),
		&props,
		header->m_pProps,
		&propsSize,
		1,
		nullptr,
		&g_LzmaAlloc,
		&g_LzmaAlloc);

	if (res != SZ_OK)
	{
		out.clear();
		if (outError) *outError = "LzmaEncode failed (code " + std::to_string(res) + ").";
		return false;
	}

	out.resize(sizeof(VoxelHeader) + destLen);
	return true;
}
