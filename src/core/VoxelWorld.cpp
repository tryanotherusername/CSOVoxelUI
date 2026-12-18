#include "VoxelWorld.h"
#include "VoxelChunk.h"
#include "VoxelLightChunk.h"
#include "VoxelSection.h"
#include "VoxelDoc.h"
#include "VoxelFile.h"
#include "VoxelProp.h"

#include <fstream>
#include <algorithm>
#include <cstdio>
#include <jsoncons/json.hpp>

CVoxelWorld::CVoxelWorld()
{
	m_pArrayChunks = new CVoxelChunk[MAXCHUNKS]();
	m_pArrayLightChunks = new CVoxelLightChunk[MAXCHUNKS]();
	Reset();
}

CVoxelWorld::~CVoxelWorld()
{
	for (CVoxelEntity* e : m_vecEntities)
		delete e;
	m_vecEntities.clear();
	m_umapEntities.clear();

	delete[] m_pArrayChunks;
	m_pArrayChunks = nullptr;
	delete[] m_pArrayLightChunks;
	m_pArrayLightChunks = nullptr;
}

void CVoxelWorld::Reset()
{
	m_bLoaded = false;

	for (CVoxelEntity* e : m_vecEntities)
		delete e;
	m_vecEntities.clear();
	m_umapEntities.clear();

	m_GlobalData.ResetDefaults();
	m_ScriptData.Clear();
	m_preservedSections.clear();
	m_sectionSummaries.clear();

	if (m_pArrayChunks)
	{
		for (int chunkX = 0; chunkX < g_vxlMaxChunkSize.x; ++chunkX)
		{
			for (int chunkY = 0; chunkY < g_vxlMaxChunkSize.y; ++chunkY)
			{
				for (int chunkZ = 0; chunkZ < g_vxlMaxChunkSize.z; ++chunkZ)
				{
					vxl3_t coords = { chunkX, chunkY, chunkZ };
					CVoxelChunk& chunk = m_pArrayChunks[chunkX + 24 * chunkY + 576 * chunkZ];
					std::free(chunk.m_pBackupChunkData); chunk.m_pBackupChunkData = nullptr;
					std::free(chunk.m_pRawChunkData);    chunk.m_pRawChunkData = nullptr;
					std::free(chunk.m_pChunkNeighbor);   chunk.m_pChunkNeighbor = nullptr;
					std::free(chunk.m_pChunkMetadataData); chunk.m_pChunkMetadataData = nullptr;
					chunk.flags = 0;
					chunk.m_bDirty = false;
					chunk.SetDefaultChunk(this, &coords);
				}
			}
		}
	}

	if (m_pArrayLightChunks)
	{
		for (int i = 0; i < MAXCHUNKS; ++i)
		{
			std::free(m_pArrayLightChunks[i].m_pStruct);
			m_pArrayLightChunks[i].m_pStruct = nullptr;
			m_pArrayLightChunks[i].m_data = {};
		}
	}
}

CVoxelChunk* CVoxelWorld::GetChunk(const vxl3_t* coords) const
{
	if (!coords || !m_pArrayChunks) return nullptr;
	if (coords->x < 0 || coords->x >= g_vxlMaxChunkSize.x) return nullptr;
	if (coords->y < 0 || coords->y >= g_vxlMaxChunkSize.y) return nullptr;
	if (coords->z < 0 || coords->z >= g_vxlMaxChunkSize.z) return nullptr;
	return &m_pArrayChunks[coords->x + 24 * coords->y + 576 * coords->z];
}

int CVoxelWorld::GetNeighborChunkCoords(const vxl3_t* coords) const
{
	if (!coords) return 0;
	vxl3_t chunkCoords = { coords->x / 16, coords->y / 16, coords->z / 16 };
	CVoxelChunk* chunk = GetChunk(&chunkCoords);
	if (chunk)
		return chunk->GetNeighborCoords(coords);
	return 0;
}

bool CVoxelWorld::ReadChunkProp(const vxl3_t* coords, const uint16_t* value, const uint16_t* chunkData)
{
	CVoxelProp* dataProp = CVoxelProp::GetVoxelProp(*chunkData & VXL_PROP_BIT);
	if (dataProp && dataProp->m_pBlocks)
	{
		CVoxelProp_MultiBlockBound bound;
		bound.GetBound(coords, dataProp, (*chunkData >> 12) & 3);
		bound.ResetIndex();
		while (bound.NextValidBlock())
		{
			vxl3_t cc = { bound.m_vxlWorldCoords.x / 16, bound.m_vxlWorldCoords.y / 16, bound.m_vxlWorldCoords.z / 16 };
			if (CVoxelChunk* chunk = GetChunk(&cc))
				chunk->SetChunkNeighbor(&bound.m_vxlWorldCoords);
		}
	}

	CVoxelProp* valueProp = CVoxelProp::GetVoxelProp(*value & VXL_PROP_BIT);
	if (valueProp && valueProp->m_pBlocks)
	{
		CVoxelProp_MultiBlockBound bound;
		bound.GetBound(coords, valueProp, (*value >> 12) & 3);
		bound.ResetIndex();
		while (bound.NextValidBlock())
		{
			vxl3_t cc = { bound.m_vxlWorldCoords.x / 16, bound.m_vxlWorldCoords.y / 16, bound.m_vxlWorldCoords.z / 16 };
			if (CVoxelChunk* chunk = GetChunk(&cc))
				chunk->SetEmptyChunkNeighbor(&bound.m_vxlWorldCoords, coords);
		}
	}
	return true;
}

void CVoxelWorld::LoadEntityProp(const vxl3_t* coords, uint16_t* value)
{
	CVoxelProp* valueProp = CVoxelProp::GetVoxelProp(*value & VXL_PROP_BIT);
	if (!valueProp || valueProp->m_iEntityType == VoxelEntityType::NONE)
		return;

	uint32_t encodeCoords = EncodeCoords(coords);
	if (m_umapEntities.find(encodeCoords) != m_umapEntities.end())
		return;

	CVoxelEntity* entity = new CVoxelEntity();
	entity->Set(coords, value, valueProp);
	m_umapEntities.emplace(encodeCoords, entity);
	m_vecEntities.push_back(entity);
}

void CVoxelWorld::CapturePreservedSection(const CVoxelSection* sec)
{
	if (!sec) return;
	PreservedSection ps;
	ps.name = sec->m_strSectionName;
	ps.keyOrder = sec->m_vecMeta;
	for (const std::string& key : sec->m_vecMeta)
	{
		auto it = sec->m_umapStrChunkValue.find(key);
		if (it == sec->m_umapStrChunkValue.end()) continue;
		auto& list = ps.entries[key];
		for (const VoxelChunkDataStorage* st : it->second)
		{
			PreservedEntry pe;
			pe.key = key;
			pe.isBinary = st->m_bType4;
			const uint8_t* ptr = static_cast<const uint8_t*>(st->Data());
			pe.data.assign(ptr, ptr + st->m_size);
			list.push_back(std::move(pe));
		}
	}
	m_preservedSections.push_back(std::move(ps));
}

void CVoxelWorld::WritePreservedSection(CVoxelDoc& doc, const PreservedSection& ps) const
{
	CVoxelSection* sec = doc.CreateSection(ps.name.c_str());
	for (const std::string& key : ps.keyOrder)
	{
		auto it = ps.entries.find(key);
		if (it == ps.entries.end()) continue;
		for (const PreservedEntry& pe : it->second)
			sec->WriteData(key.c_str(), pe.data.data(), (uint32_t)pe.data.size(), pe.isBinary);
	}
}

bool CVoxelWorld::LoadFile(const std::wstring& path, bool& outIsVxl, std::string& outError)
{
	Reset();

	std::ifstream ifs(path, std::ios::binary | std::ios::ate);
	if (!ifs)
	{
		outError = "Failed to open file.";
		return false;
	}
	std::streamsize fileSize = ifs.tellg();
	if (fileSize <= 0)
	{
		outError = "File is empty.";
		return false;
	}
	ifs.seekg(0, std::ios::beg);
	std::vector<uint8_t> fileData(static_cast<size_t>(fileSize));
	if (!ifs.read(reinterpret_cast<char*>(fileData.data()), fileSize))
	{
		outError = "Failed to read file.";
		return false;
	}

	bool isVxl = (fileData.size() >= 8 &&
		std::memcmp(fileData.data(), "csov", 4) == 0 &&
		std::memcmp(fileData.data() + 4, "....", 4) == 0);
	outIsVxl = isVxl;

	CVoxelDoc doc;
	if (!doc.Load(fileData.data(), fileData.size(), !isVxl, &outError))
		return false;

	// Record section summaries
	for (const CVoxelSection* sec : doc.m_vecSections)
	{
		SectionSummary sum;
		sum.name = sec->m_strSectionName;
		sum.keyCount = (uint32_t)sec->m_vecMeta.size();
		for (const auto& kv : sec->m_umapStrChunkValue)
		{
			sum.entryCount += (uint32_t)kv.second.size();
			for (const auto* st : kv.second)
				sum.totalBytes += st->m_size;
		}
		m_sectionSummaries.push_back(std::move(sum));
	}

	// 1. global_data
	CVoxelSection* globalSec = doc.GetSection("global_data");
	if (!m_GlobalData.Read(globalSec, &outError))
		return false;

	// 2. chunk
	CVoxelSection* chunkSection = doc.GetSection("chunk");
	if (!chunkSection)
	{
		outError = "Missing chunk section.";
		return false;
	}
	const char* chunkVersion = static_cast<const char*>(chunkSection->GetValue("version"));
	if (!chunkVersion || std::strtoul(chunkVersion, nullptr, 10) != 20151002)
	{
		outError = "Invalid chunk section version.";
		return false;
	}

	uint32_t chunkCount = chunkSection->CountData("chunk");
	for (uint32_t i = 0; i < chunkCount; ++i)
	{
		uint32_t metaSz = 0;
		CVoxelChunkMeta* meta = chunkSection->GetChunkMeta((int)i, &metaSz);
		if (!meta || metaSz < 8) continue;
		if (meta->compressionType)
		{
			vxl3_t coords = { meta->coordX, meta->coordY, meta->coordZ };
			CVoxelChunk* chunk = GetChunk(&coords);
			if (chunk)
			{
				if (chunk->DecompressChunk(meta))
				{
					CVoxelChunkMeta* copy = static_cast<CVoxelChunkMeta*>(std::malloc(meta->m_usMetadataSize));
					if (copy)
					{
						std::memcpy(copy, meta, meta->m_usMetadataSize);
						chunk->m_pChunkMetadataData = copy;
					}
				}
			}
		}
	}

	for (uint32_t i = 0; i < chunkCount; ++i)
	{
		CVoxelChunkMeta* meta = chunkSection->GetChunkMeta((int)i);
		if (!meta || !meta->compressionType) continue;
		vxl3_t coords = { meta->coordX, meta->coordY, meta->coordZ };
		CVoxelChunk* chunk = GetChunk(&coords);
		if (!chunk || !chunk->m_pRawChunkData) continue;

		chunk->InitProp();
		chunk->ReadBlockProp();

		vxl3_t coordblock = { meta->coordX * 16, meta->coordY * 16, meta->coordZ * 16 };
		for (int x = 0; x < 16; ++x)
		{
			for (int y = 0; y < 16; ++y)
			{
				for (int z = 0; z < 16; ++z)
				{
					vxl3_t local = { x, y, z };
					vxl3_t pos = { coordblock.x + x, coordblock.y + y, coordblock.z + z };
					uint16_t* data = chunk->ReadChunkData(&local);
					LoadEntityProp(&pos, data);
				}
			}
		}
	}

	// 3. entity
	CVoxelSection* entitySection = doc.GetSection("entity");
	if (!entitySection)
	{
		outError = "Missing entity section.";
		return false;
	}
	const char* entityVersion = static_cast<const char*>(entitySection->GetValue("version"));
	if (!entityVersion || std::strtoul(entityVersion, nullptr, 10) != 20151003)
	{
		outError = "Invalid entity section version.";
		return false;
	}

	uint32_t entities = entitySection->CountData("entity");
	for (uint32_t i = 0; i < entities; ++i)
	{
		uint32_t size = 0;
		const uint8_t* pMeta = reinterpret_cast<const uint8_t*>(entitySection->GetChunkMeta((int)i, &size));
		if (!pMeta || size < 4) continue;

		uint32_t encodedCoord = 0;
		std::memcpy(&encodedCoord, pMeta, 4);
		auto it = m_umapEntities.find(encodedCoord);
		if (it == m_umapEntities.end())
			continue;

		CVoxelEntity* entity = it->second;
		CVoxelMemFile memFile(pMeta + 4, size - 4);
		entity->LoadFromMemFile(memFile);
	}

	RebuildEntityLinks();

	// 4. script (optional)
	CVoxelSection* scriptSec = doc.GetSection("script");
	if (scriptSec)
	{
		if (!m_ScriptData.Read(scriptSec, &outError))
			return false;
	}

	// 5. Preserve water, treeview, and any other sections
	for (const CVoxelSection* sec : doc.m_vecSections)
	{
		const std::string& n = sec->m_strSectionName;
		if (n != "global_data" && n != "chunk" && n != "entity" && n != "script")
			CapturePreservedSection(sec);
	}

	m_bLoaded = true;
	return true;
}

void CVoxelWorld::RebuildEntityLinks()
{
	// Clear all receive arrays first
	for (CVoxelEntity* entity : m_vecEntities)
	{
		std::memset(entity->m_iEncodedCoordsReceive, 0, sizeof(entity->m_iEncodedCoordsReceive));
	}

	// Validate SendCoords and populate ReceiveCoords
	for (CVoxelEntity* entity : m_vecEntities)
	{
		uint32_t encodedEntityCoords = EncodeCoords(&entity->m_vxlCoords);
		for (int i = 0; i < 5; ++i)
		{
			int sendCoords = entity->m_iEncodedCoordsSend[i];
			if (sendCoords == 0) continue;

			vxl3_t decoded{};
			DecodeCoords(sendCoords, &decoded);
			uint32_t targetCoords = (uint32_t)GetNeighborChunkCoords(&decoded);
			if (!targetCoords)
				targetCoords = EncodeCoords(&decoded);

			auto findIt = m_umapEntities.find(targetCoords);
			if (findIt == m_umapEntities.end() || !findIt->second)
			{
				// Keep raw value or clear? Matching hw.dll behavior: only link if target exists
				continue;
			}

			CVoxelEntity* receiveEntity = findIt->second;
			bool already = false;
			for (int j = 0; j < 5; ++j)
			{
				if ((uint32_t)receiveEntity->m_iEncodedCoordsReceive[j] == encodedEntityCoords)
				{
					already = true;
					break;
				}
			}
			if (!already)
			{
				for (int j = 0; j < 5; ++j)
				{
					if (receiveEntity->m_iEncodedCoordsReceive[j] == 0)
					{
						receiveEntity->m_iEncodedCoordsReceive[j] = (int32_t)encodedEntityCoords;
						break;
					}
				}
			}
		}
	}
}

uint16_t CVoxelWorld::GetVoxelBlock(const vxl3_t& coords) const
{
	if (coords.x < 0 || coords.x >= g_vxlMaxWorldBlocks.x ||
		coords.y < 0 || coords.y >= g_vxlMaxWorldBlocks.y ||
		coords.z < 0 || coords.z >= g_vxlMaxWorldBlocks.z)
		return 0;

	vxl3_t cc = { coords.x / 16, coords.y / 16, coords.z / 16 };
	CVoxelChunk* chunk = GetChunk(&cc);
	if (!chunk || !chunk->m_pRawChunkData)
		return 0;
	vxl3_t local = { coords.x % 16, coords.y % 16, coords.z % 16 };
	return *chunk->ReadChunkData(&local);
}

bool CVoxelWorld::SetVoxelBlock(const vxl3_t& coords, uint16_t newValue)
{
	if (coords.x < 0 || coords.x >= g_vxlMaxWorldBlocks.x ||
		coords.y < 0 || coords.y >= g_vxlMaxWorldBlocks.y ||
		coords.z < 0 || coords.z >= g_vxlMaxWorldBlocks.z)
		return false;

	vxl3_t cc = { coords.x / 16, coords.y / 16, coords.z / 16 };
	CVoxelChunk* chunk = GetChunk(&cc);
	if (!chunk)
		return false;

	if (!chunk->m_pRawChunkData)
	{
		if ((newValue & VXL_PROP_BIT) == 0)
			return true;
		if (!chunk->SetEmptyChunk())
			return false;
	}

	vxl3_t local = { coords.x % 16, coords.y % 16, coords.z % 16 };
	uint16_t* ptr = chunk->ReadChunkData(&local);
	if (!ptr) return false;
	if (*ptr == newValue) return true;

	*ptr = newValue;
	chunk->MarkDirty();
	return true;
}

bool CVoxelWorld::ResolveMultiBlockRoot(const vxl3_t& hit, vxl3_t& outRoot, CVoxelProp*& outProp, uint16_t& outRot) const
{
	uint16_t raw = GetVoxelBlock(hit);
	uint16_t id = raw & VXL_PROP_BIT;
	if (id == 0)
	{
		outRoot = hit;
		outProp = nullptr;
		outRot = 0;
		return false;
	}

	CVoxelProp* prop = CVoxelProp::GetVoxelProp(id);
	if (prop && prop->m_iIsDummyBlock != 0)
	{
		int encodedRoot = GetNeighborChunkCoords(&hit);
		if (encodedRoot != 0)
		{
			DecodeCoords(encodedRoot, &outRoot);
			uint16_t rootRaw = GetVoxelBlock(outRoot);
			outProp = CVoxelProp::GetVoxelProp(rootRaw & VXL_PROP_BIT);
			outRot = (rootRaw >> 12) & 0x3u;
			return outProp != nullptr;
		}
	}

	outRoot = hit;
	outProp = prop;
	outRot = (raw >> 12) & 0x3u;
	return true;
}

CVoxelEntity* CVoxelWorld::GetEntityAt(const vxl3_t& coords) const
{
	uint32_t enc = EncodeCoords(&coords);
	auto it = m_umapEntities.find(enc);
	return (it != m_umapEntities.end()) ? it->second : nullptr;
}

CVoxelEntity* CVoxelWorld::EnsureEntityAt(const vxl3_t& coords)
{
	if (coords.x < 0 || coords.x >= g_vxlMaxWorldBlocks.x ||
		coords.y < 0 || coords.y >= g_vxlMaxWorldBlocks.y ||
		coords.z < 0 || coords.z >= g_vxlMaxWorldBlocks.z)
		return nullptr;

	vxl3_t cc = { coords.x / 16, coords.y / 16, coords.z / 16 };
	CVoxelChunk* chunk = GetChunk(&cc);
	if (!chunk || !chunk->m_pRawChunkData)
		return nullptr;

	vxl3_t local = { coords.x % 16, coords.y % 16, coords.z % 16 };
	uint16_t* ptr = chunk->ReadChunkData(&local);
	if (!ptr) return nullptr;

	CVoxelProp* prop = CVoxelProp::GetVoxelProp(*ptr & VXL_PROP_BIT);
	if (!prop || prop->m_iEntityType == VoxelEntityType::NONE)
		return nullptr;

	uint32_t enc = EncodeCoords(&coords);
	if (auto it = m_umapEntities.find(enc); it != m_umapEntities.end() && it->second)
	{
		it->second->Set(&coords, ptr, prop);
		return it->second;
	}

	CVoxelEntity* entity = new CVoxelEntity();
	entity->Set(&coords, ptr, prop);
	const CVoxelEntitySerialization* ser = CVoxelEntity::GetSerialization(static_cast<uint32_t>(prop->m_iEntityType));
	if (ser)
	{
		entity->m_uVersion = ser->value;
		entity->m_bParsedSchema = true;
		for (const auto& info : ser->m_vecPersistExtra)
		{
			entity->m_vecExtraReads.emplace_back(info.size, 0);
		}
	}
	m_umapEntities.emplace(enc, entity);
	m_vecEntities.push_back(entity);
	return entity;
}

void CVoxelWorld::MoveEntity(const vxl3_t& oldCoords, const vxl3_t& newCoords)
{
	if (oldCoords == newCoords)
	{
		EnsureEntityAt(newCoords);
		return;
	}

	uint32_t oldEnc = EncodeCoords(&oldCoords);
	auto it = m_umapEntities.find(oldEnc);
	if (it == m_umapEntities.end() || !it->second)
	{
		EnsureEntityAt(newCoords);
		return;
	}

	if (newCoords.x < 0 || newCoords.x >= g_vxlMaxWorldBlocks.x ||
		newCoords.y < 0 || newCoords.y >= g_vxlMaxWorldBlocks.y ||
		newCoords.z < 0 || newCoords.z >= g_vxlMaxWorldBlocks.z)
		return;

	vxl3_t cc = { newCoords.x / 16, newCoords.y / 16, newCoords.z / 16 };
	CVoxelChunk* chunk = GetChunk(&cc);
	if (!chunk || !chunk->m_pRawChunkData)
		return;

	vxl3_t local = { newCoords.x % 16, newCoords.y % 16, newCoords.z % 16 };
	uint16_t* ptr = chunk->ReadChunkData(&local);
	if (!ptr) return;

	CVoxelProp* prop = CVoxelProp::GetVoxelProp(*ptr & VXL_PROP_BIT);
	CVoxelEntity* ent = it->second;
	m_umapEntities.erase(it);
	ent->Set(&newCoords, ptr, prop ? prop : ent->m_pProp);

	uint32_t newEnc = EncodeCoords(&newCoords);
	m_umapEntities[newEnc] = ent;

	int32_t oldEncI = static_cast<int32_t>(oldEnc);
	int32_t newEncI = static_cast<int32_t>(newEnc);
	for (CVoxelEntity* other : m_vecEntities)
	{
		if (!other) continue;
		for (int i = 0; i < 5; ++i)
		{
			if (other->m_iEncodedCoordsSend[i] == oldEncI)
				other->m_iEncodedCoordsSend[i] = newEncI;
		}
	}
	RebuildEntityLinks();
}

void CVoxelWorld::RemoveEntityAt(const vxl3_t& coords)
{
	uint32_t enc = EncodeCoords(&coords);
	auto it = m_umapEntities.find(enc);
	if (it == m_umapEntities.end())
		return;

	CVoxelEntity* target = it->second;
	m_umapEntities.erase(it);
	m_vecEntities.erase(std::remove(m_vecEntities.begin(), m_vecEntities.end(), target), m_vecEntities.end());

	for (CVoxelEntity* other : m_vecEntities)
	{
		if (!other) continue;
		for (int i = 0; i < 5; ++i)
		{
			if (static_cast<uint32_t>(other->m_iEncodedCoordsSend[i]) == enc)
				other->m_iEncodedCoordsSend[i] = 0;
		}
	}

	delete target;
	RebuildEntityLinks();
}

bool CVoxelWorld::LinkEntities(const vxl3_t& senderCoords, const vxl3_t& receiverCoords, std::string* outMsg)
{
	if (senderCoords == receiverCoords)
	{
		if (outMsg) *outMsg = "Cannot link entity to itself.";
		return false;
	}
	CVoxelEntity* sender = GetEntityAt(senderCoords);
	if (!sender)
	{
		if (outMsg) *outMsg = "Sender is not an entity.";
		return false;
	}
	CVoxelEntity* receiver = GetEntityAt(receiverCoords);
	if (!receiver)
	{
		if (outMsg) *outMsg = "Receiver is not an entity.";
		return false;
	}

	const CVoxelEntitySerialization* sSer = sender->m_pProp
		? CVoxelEntity::GetSerialization(static_cast<uint32_t>(sender->m_pProp->m_iEntityType))
		: nullptr;
	const CVoxelEntitySerialization* rSer = receiver->m_pProp
		? CVoxelEntity::GetSerialization(static_cast<uint32_t>(receiver->m_pProp->m_iEntityType))
		: nullptr;

	if (sSer && !sSer->AllowSend)
	{
		if (outMsg) *outMsg = "Sender entity cannot send signals.";
		return false;
	}
	if (rSer && !rSer->AllowReceive)
	{
		if (outMsg) *outMsg = "Receiver entity cannot receive signals.";
		return false;
	}

	uint32_t recvEnc = EncodeCoords(&receiverCoords);
	int maxSend = sSer ? static_cast<int>(std::min<uint32_t>(5u, sSer->maxSend)) : 5;
	int freeSlot = -1;
	for (int i = 0; i < maxSend; ++i)
	{
		if (static_cast<uint32_t>(sender->m_iEncodedCoordsSend[i]) == recvEnc)
		{
			if (outMsg) *outMsg = "Entities are already linked.";
			return false;
		}
		if (sender->m_iEncodedCoordsSend[i] == 0 && freeSlot < 0)
			freeSlot = i;
	}
	if (freeSlot < 0)
	{
		if (outMsg) *outMsg = "Sender has no free link slots.";
		return false;
	}

	sender->m_iEncodedCoordsSend[freeSlot] = static_cast<int32_t>(recvEnc);
	RebuildEntityLinks();
	if (outMsg) *outMsg = "Linked entities.";
	return true;
}

bool CVoxelWorld::UnlinkEntities(const vxl3_t& senderCoords, const vxl3_t& receiverCoords, std::string* outMsg)
{
	CVoxelEntity* sender = GetEntityAt(senderCoords);
	if (!sender)
	{
		if (outMsg) *outMsg = "Sender is not an entity.";
		return false;
	}

	bool removed = false;
	if (senderCoords == receiverCoords)
	{
		for (int i = 0; i < 5; ++i)
		{
			if (sender->m_iEncodedCoordsSend[i] != 0)
			{
				sender->m_iEncodedCoordsSend[i] = 0;
				removed = true;
			}
		}
		if (outMsg) *outMsg = removed ? "Cleared all outgoing links." : "No outgoing links to clear.";
	}
	else
	{
		uint32_t recvEnc = EncodeCoords(&receiverCoords);
		for (int i = 0; i < 5; ++i)
		{
			if (static_cast<uint32_t>(sender->m_iEncodedCoordsSend[i]) == recvEnc)
			{
				sender->m_iEncodedCoordsSend[i] = 0;
				removed = true;
			}
		}
		if (outMsg) *outMsg = removed ? "Unlinked entities." : "Link not found.";
	}

	if (removed)
		RebuildEntityLinks();
	return removed;
}

bool CVoxelWorld::SaveFile(const std::wstring& path, bool asVxl, std::string& outError)
{
	if (!m_bLoaded)
	{
		outError = "No world loaded.";
		return false;
	}

	CVoxelDoc doc;

	// 1. global_data
	CVoxelSection* globalSec = doc.CreateSection("global_data");
	m_GlobalData.Write(globalSec);

	// 2. chunk
	CVoxelSection* chunkSec = doc.CreateSection("chunk");
	std::string chunkVer = "20151002";
	chunkSec->CreateChunkValue("version", chunkVer.data(), (uint32_t)chunkVer.size(), false);

	for (int cx = 0; cx < g_vxlMaxChunkSize.x; ++cx)
	{
		for (int cy = 0; cy < g_vxlMaxChunkSize.y; ++cy)
		{
			for (int cz = 0; cz < g_vxlMaxChunkSize.z; ++cz)
			{
				vxl3_t coords = { cx, cy, cz };
				CVoxelChunk* chunk = GetChunk(&coords);
				if (chunk && chunk->m_pRawChunkData)
				{
					chunk->RebuildChunkData();
					if (chunk->m_pChunkMetadataData)
					{
						chunkSec->CreateChunkValue("chunk",
							chunk->m_pChunkMetadataData,
							chunk->m_pChunkMetadataData->m_usMetadataSize,
							true);
						continue;
					}
				}
				// Empty chunk: 8-byte header matching hw.dll sub_1806E3A40
				uint8_t emptyMeta[8] = {};
				emptyMeta[2] = 8; // m_usMetadataSize = 8 (little-endian uint16_t at offset 2)
				emptyMeta[4] = static_cast<uint8_t>(cx);
				emptyMeta[5] = static_cast<uint8_t>(cy);
				emptyMeta[6] = static_cast<uint8_t>(cz);
				emptyMeta[7] = 0; // compressionType = 0
				chunkSec->WriteData("chunk", emptyMeta, 8, true);
			}
		}
	}

	// 3. entity
	CVoxelSection* entitySec = doc.CreateSection("entity");
	std::string entityVer = "20151003";
	entitySec->CreateChunkValue("version", entityVer.data(), (uint32_t)entityVer.size(), false);

	std::vector<uint8_t> entBuf;
	for (const CVoxelEntity* entity : m_vecEntities)
	{
		entBuf.clear();
		entity->SaveToBuffer(entBuf);
		entitySec->WriteData("entity", entBuf.data(), (uint32_t)entBuf.size(), true);
	}

	// 4. water (from preserved)
	for (const PreservedSection& ps : m_preservedSections)
	{
		if (ps.name == "water")
			WritePreservedSection(doc, ps);
	}

	// 5. script (optional)
	if (m_ScriptData.hasScript)
	{
		CVoxelSection* scriptSec = doc.CreateSection("script");
		m_ScriptData.Write(scriptSec);
	}

	// 6. treeview & any other preserved sections
	for (const PreservedSection& ps : m_preservedSections)
	{
		if (ps.name != "water")
			WritePreservedSection(doc, ps);
	}

	std::vector<uint8_t> outBytes;
	if (asVxl)
	{
		if (!doc.SaveToVxl(outBytes, &outError))
			return false;
	}
	else
	{
		if (!doc.SaveToDecData(outBytes))
		{
			outError = "Failed to serialize .dec_data.";
			return false;
		}
	}

	std::ofstream ofs(path, std::ios::binary | std::ios::trunc);
	if (!ofs)
	{
		outError = "Failed to open output file for writing.";
		return false;
	}
	ofs.write(reinterpret_cast<const char*>(outBytes.data()), (std::streamsize)outBytes.size());
	if (!ofs)
	{
		outError = "Failed while writing output file.";
		return false;
	}
	return true;
}

bool CVoxelWorld::ExportJsonDumps(const std::wstring& basePathNoExt, std::string& outError) const
{
	if (!m_bLoaded)
	{
		outError = "No world loaded.";
		return false;
	}

	try
	{
		// 1. _global_data.json
		{
			jsoncons::ojson root;
			jsoncons::ojson gd;
			const CVoxelGlobalData* g = &m_GlobalData;
			gd["skyname"] = g->m_strSkyName;
			gd["fog_color"] = jsoncons::ojson::array({ g->m_vecFogColor.x, g->m_vecFogColor.y, g->m_vecFogColor.z });
			gd["day_light"] = jsoncons::ojson::array({ g->m_vecDayLight[0], g->m_vecDayLight[1], g->m_vecDayLight[2] });
			gd["inv_light"] = jsoncons::ojson::array({ g->m_vecInvLight[0], g->m_vecInvLight[1], g->m_vecInvLight[2] });
			gd["gamemode"] = g->m_iGamemode;
			gd["playtime"] = g->m_iPlayTime;
			gd["respawn"] = g->m_bRespawn;
			gd["weather"] = g->m_bWeather;
			gd["maxplayernum"] = g->m_iMaxPlayerNum;
			gd["fog_density.v2"] = g->m_flFogDensityV2;
			gd["vis_dist"] = g->m_iVisDist;
			gd["reset_trigger"] = g->m_bResetTrigger;
			gd["friendly_fire"] = g->m_bFriendlyFire;
			gd["player_collision"] = g->m_bPlayerCollision;
			gd["enable_tps"] = g->m_bEnableTPS;
			gd["minplayernum"] = g->m_iMinPlayerNum;
			gd["end_rule"] = g->m_iEndRule;
			gd["init_back"] = g->m_bInitBack;
			gd["human_destroy"] = g->m_bHumanDestroy;
			gd["zombi_destroy"] = g->m_bZombiDestroy;
			gd["zombi_seethru"] = g->m_bZombiSeeThru;
			gd["fog_on"] = g->m_bFogOn;
			gd["respawntime"] = g->m_iRespawnTime;
			gd["defeatbywipe"] = g->m_bDefeatByWipe;
			gd["enemyfire"] = g->m_bEnemyFire;
			gd["seekerPenalty"] = g->m_iSeekerPenalty;
			gd["hiderproplimit"] = g->m_iHiderPropLimit;
			gd["maxplaydate"] = g->m_iMaxPlayDate;
			gd["maxlevel"] = g->m_iMaxLevel;
			gd["maxsheltertier"] = g->m_iMaxShelterTier;
			gd["shelterlastdaywin"] = g->m_bShelterLastDayWin;
			gd["shelterbuildrange"] = g->m_iShelterBuildRange;
			gd["remove_dim_light"] = g->m_bRemoveDimLight;
			gd["gdmknifekillbonus"] = g->m_bGDMKnifeKillBonus;
			gd["gdmupperlvkillbonus"] = g->m_bGDMUpperLVKillBonus;
			gd["use_level"] = g->m_bUseLevel;
			gd["use_diff"] = g->m_bUseDiff;

			jsoncons::ojson lv;
			lv["MaxLevel"] = g->m_levelSetting.m_bMaxLevel;
			lv["BaseExp"] = g->m_levelSetting.m_usBaseExp;
			lv["AddExp"] = g->m_levelSetting.m_usAddExp;
			lv["Atk"] = g->m_levelSetting.m_bAtk;
			lv["Health"] = g->m_levelSetting.m_bHP;
			lv["Armor"] = g->m_levelSetting.m_bArmor;
			lv["DmgToExpRate"] = g->m_levelSetting.m_bHitExpGainPercentage;
			lv["UpgradeRestore"] = g->m_levelSetting.m_bRestoreStatusOnUpgrade;
			lv["DeathClear"] = g->m_levelSetting.m_bClearOnDeaths;
			gd["level_setting"] = lv;

			jsoncons::ojson df;
			df["Easy"] = g->m_diffSetting.m_usEasy;
			df["Normal"] = g->m_diffSetting.m_usNormal;
			df["Hard"] = g->m_diffSetting.m_usHard;
			df["Hell"] = g->m_diffSetting.m_usHell;
			df["Inferno"] = g->m_diffSetting.m_usInferno;
			gd["diff_setting"] = df;

			jsoncons::ojson::array infos;
			for (int i = 0; i < ZBST_MAXMONSTERS; ++i)
			{
				const auto& m = g->m_ZBShelterInfo[i];
				if (m.m_usIdx != 0 && m.m_iEntityType != 0)
				{
					jsoncons::ojson item;
					size_t wlen = wcsnlen(m.m_wszName, 15);
					item["Name"] = WideToUtf8(std::wstring(m.m_wszName, wlen));
					item["Id"] = m.m_usIdx;
					item["Entitytype"] = m.m_iEntityType;
					item["Health"] = m.m_iHealth;
					item["Speed"] = m.m_usSpeed;
					item["UNK"] = m.m_usGap;
					item["Armor"] = m.m_usArmor;
					item["Attack"] = m.m_usAttack;
					item["Coin"] = m.m_usCoin;
					item["Money"] = m.m_usMoney;
					item["Wood"] = m.m_usWood;
					item["Steel"] = m.m_usSteel;
					item["ATKOrder"] = (m.m_usPreference == 0) ? "Player" : "Structure";
					infos.push_back(item);
				}
			}
			gd["shelterMonsterInfo"] = infos;
			root["GlobalData"] = gd;

			std::ofstream ofs(basePathNoExt + L"_global_data.json");
			root.dump_pretty(ofs);
		}

		// 2. _entity_data.json
		{
			jsoncons::ojson root;
			jsoncons::ojson ed;
			jsoncons::ojson::array propsArr;

			for (const CVoxelEntity* entity : m_vecEntities)
			{
				jsoncons::ojson ep;
				CVoxelProp* p = entity->m_pProp;
				ep["PropID"] = p ? p->m_usPropIDx : 0;
				ep["PropName"] = p ? p->m_strPropJsonId : "";
				ep["WorldCoords"] = jsoncons::ojson::array({
					entity->m_vxlCoords.x + g_vxlNegativeMaxHalfCoords.x,
					entity->m_vxlCoords.y + g_vxlNegativeMaxHalfCoords.y,
					entity->m_vxlCoords.z + g_vxlNegativeMaxHalfCoords.z
				});
				ep["Rotation"] = entity->GetRotationName();
				if (p)
					ep["Size"] = jsoncons::ojson::array({ p->m_iWidth, p->m_iDepth, p->m_iHeight });

				jsoncons::ojson::array sendCoords, recvCoords;
				for (int i = 0; i < 5; ++i)
				{
					if (entity->m_iEncodedCoordsSend[i] != 0)
					{
						vxl3_t s{};
						DecodeCoords(entity->m_iEncodedCoordsSend[i], &s);
						sendCoords.push_back(jsoncons::ojson::array({
							s.x + g_vxlNegativeMaxHalfCoords.x,
							s.y + g_vxlNegativeMaxHalfCoords.y,
							s.z + g_vxlNegativeMaxHalfCoords.z
						}));
					}
					if (entity->m_iEncodedCoordsReceive[i] != 0)
					{
						vxl3_t r{};
						DecodeCoords(entity->m_iEncodedCoordsReceive[i], &r);
						recvCoords.push_back(jsoncons::ojson::array({
							r.x + g_vxlNegativeMaxHalfCoords.x,
							r.y + g_vxlNegativeMaxHalfCoords.y,
							r.z + g_vxlNegativeMaxHalfCoords.z
						}));
					}
				}
				ep["SendCoords"] = sendCoords;
				ep["ReceiveCoords"] = recvCoords;
				propsArr.push_back(ep);
			}
			ed["Props"] = propsArr;
			root["EntityData"] = ed;

			std::ofstream ofs(basePathNoExt + L"_entity_data.json");
			root.dump_pretty(ofs);
		}

		// 3. _project.json, _lua.json, and .lua files
		if (m_ScriptData.hasScript)
		{
			if (!m_ScriptData.specJson.empty())
			{
				std::ofstream ofs(basePathNoExt + L"_project.json");
				ofs.write(m_ScriptData.specJson.data(), (std::streamsize)m_ScriptData.specJson.size());
			}

			jsoncons::ojson jsonLua;
			jsonLua["GameSize"] = m_ScriptData.gameScripts.size();
			jsonLua["UISize"] = m_ScriptData.uiScripts.size();

			jsoncons::ojson::array gArr, uArr;
			for (const auto& s : m_ScriptData.gameScripts)
			{
				jsoncons::ojson j;
				j["Name"] = s.name;
				j["Size"] = s.content.size();
				gArr.push_back(j);

				std::wstring wname = Utf8ToWide(s.name);
				std::replace(wname.begin(), wname.end(), L'/', L'-');
				std::ofstream ofs(basePathNoExt + L"_" + wname, std::ios::binary);
				ofs.write(s.content.data(), (std::streamsize)s.content.size());
			}
			for (const auto& s : m_ScriptData.uiScripts)
			{
				jsoncons::ojson j;
				j["Name"] = s.name;
				j["Size"] = s.content.size();
				uArr.push_back(j);

				std::wstring wname = Utf8ToWide(s.name);
				std::replace(wname.begin(), wname.end(), L'/', L'-');
				std::ofstream ofs(basePathNoExt + L"_" + wname, std::ios::binary);
				ofs.write(s.content.data(), (std::streamsize)s.content.size());
			}
			jsonLua["Game"] = gArr;
			jsonLua["UI"] = uArr;
			std::ofstream ofs(basePathNoExt + L"_lua.json");
			jsonLua.dump_pretty(ofs);
		}
	}
	catch (const std::exception& ex)
	{
		outError = ex.what();
		return false;
	}

	return true;
}
