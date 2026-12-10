#pragma once

#include "Types.h"
#include "VoxelFile.h"

class CVoxelProp;

struct VoxelEntityFieldInfo
{
	uint32_t offset = 0;
	uint32_t size = 0;
	uint32_t flag = 0;
	std::string typeHint; // "bool", "u8", "u16", "i32", "f32", "wstr", "struct_textbars", "blob", "end"
};

struct CVoxelEntitySerialization
{
	uint32_t voxelId = 0;
	std::string className;
	uint8_t value = 0;
	bool AllowSend = false;
	bool AllowReceive = false;
	uint32_t maxSend = 5;
	uint32_t maxReceive = 1;
	std::vector<VoxelEntityFieldInfo> m_vecAllExtra;     // All entries (for UI inspection, including flag=16 sub-bars)
	std::vector<VoxelEntityFieldInfo> m_vecPersistExtra; // Only entries with (flag & 1) != 0 (serialized in file)
};

class CVoxelEntity
{
public:
	CVoxelEntity() = default;
	~CVoxelEntity() = default;

	vxl3_t m_vxlCoords{ 0, 0, 0 };
	uint16_t* m_pData = nullptr;
	CVoxelProp* m_pProp = nullptr;

	uint8_t m_uVersion = 0;
	int32_t m_iEncodedCoordsSend[5]{};
	int32_t m_iEncodedCoordsReceive[5]{};
	uint32_t m_uReceiveExtra = 0;

	bool m_bParsedSchema = false;
	std::vector<std::vector<uint8_t>> m_vecExtraReads; // 1-to-1 with serialization->m_vecPersistExtra
	std::vector<uint8_t> m_rawPayload;                 // fallback if unparsed/mismatched version

	void Set(const vxl3_t* coords, uint16_t* value, CVoxelProp* prop);
	bool LoadFromMemFile(CVoxelMemFile& file);
	void SaveToBuffer(std::vector<uint8_t>& out) const;

	uint8_t GetRotation() const { return m_pData ? ((*m_pData >> 12) & 3) : 0; }
	const char* GetRotationName() const;
	bool CheckNoReceiver() const;

	static bool LoadSchemasFromFile(const std::wstring& jsonPath, std::string* outError = nullptr);
	static void ClearSchemas();
	static const CVoxelEntitySerialization* GetSerialization(uint32_t entityTypeId);
};
