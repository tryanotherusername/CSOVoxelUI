#pragma once

#include "Types.h"
#include "VoxelGlobalData.h"
#include "VoxelEntity.h"
#include "VoxelScript.h"

class CVoxelChunk;
class CVoxelLightChunk;
class CVoxelDoc;
class CVoxelSection;

inline constexpr vxl3_t g_vxlMaxWorldBlocks = { 384, 384, 192 };

struct PreservedEntry
{
	std::string key;
	bool isBinary = false;
	std::vector<uint8_t> data;
};

struct PreservedSection
{
	std::string name;
	std::vector<std::string> keyOrder;
	std::unordered_map<std::string, std::vector<PreservedEntry>> entries;
};

struct SectionSummary
{
	std::string name;
	uint32_t keyCount = 0;
	uint32_t entryCount = 0;
	size_t totalBytes = 0;
};

class CVoxelWorld
{
public:
	CVoxelWorld();
	~CVoxelWorld();

	CVoxelWorld(const CVoxelWorld&) = delete;
	CVoxelWorld& operator=(const CVoxelWorld&) = delete;

	bool m_bLoaded = false;
	int m_iWorldType = 0;
	CVoxelChunk* m_pArrayChunks = nullptr;
	CVoxelLightChunk* m_pArrayLightChunks = nullptr;

	// Keyed by EncodeCoords(&vxlCoords), plus ordered vector for stable UI & saving
	std::unordered_map<uint32_t, CVoxelEntity*> m_umapEntities;
	std::vector<CVoxelEntity*> m_vecEntities;

	CVoxelGlobalData m_GlobalData;
	CVoxelScriptData m_ScriptData;

	// Preserved verbatim sections (water, treeview, and any unknown sections)
	std::vector<PreservedSection> m_preservedSections;
	std::vector<SectionSummary> m_sectionSummaries;

	void Reset();
	bool LoadFile(const std::wstring& path, bool& outIsVxl, std::string& outError);
	bool SaveFile(const std::wstring& path, bool asVxl, std::string& outError);
	bool ExportJsonDumps(const std::wstring& basePathNoExt, std::string& outError) const;

	CVoxelChunk* GetChunk(const vxl3_t* coords) const;
	bool ReadChunkProp(const vxl3_t* coords, const uint16_t* value, const uint16_t* chunkData);
	int GetNeighborChunkCoords(const vxl3_t* coords) const;

	uint16_t GetVoxelBlock(const vxl3_t& coords) const;
	bool SetVoxelBlock(const vxl3_t& coords, uint16_t newValue);
	bool ResolveMultiBlockRoot(const vxl3_t& hit, vxl3_t& outRoot, CVoxelProp*& outProp, uint16_t& outRot) const;
	CVoxelEntity* GetEntityAt(const vxl3_t& coords) const;
	CVoxelEntity* EnsureEntityAt(const vxl3_t& coords);
	void MoveEntity(const vxl3_t& oldCoords, const vxl3_t& newCoords);
	void RemoveEntityAt(const vxl3_t& coords);
	bool LinkEntities(const vxl3_t& senderCoords, const vxl3_t& receiverCoords, std::string* outMsg = nullptr);
	bool UnlinkEntities(const vxl3_t& senderCoords, const vxl3_t& receiverCoords, std::string* outMsg = nullptr);
	void RebuildEntityLinks();

private:
	void LoadEntityProp(const vxl3_t* coords, uint16_t* value);
	void CapturePreservedSection(const CVoxelSection* sec);
	void WritePreservedSection(CVoxelDoc& doc, const PreservedSection& ps) const;
};
