#include "VoxelEntity.h"
#include "VoxelProp.h"
#include <fstream>
#include <jsoncons/json.hpp>

static std::unordered_map<uint32_t, CVoxelEntitySerialization> g_umapSerializations;

void CVoxelEntity::ClearSchemas()
{
	g_umapSerializations.clear();
}

const CVoxelEntitySerialization* CVoxelEntity::GetSerialization(uint32_t entityTypeId)
{
	auto it = g_umapSerializations.find(entityTypeId);
	return (it == g_umapSerializations.end()) ? nullptr : &it->second;
}

bool CVoxelEntity::LoadSchemasFromFile(const std::wstring& jsonPath, std::string* outError)
{
	ClearSchemas();

	std::ifstream is(jsonPath);
	if (!is)
	{
		if (outError) *outError = "Failed to open VoxelEntity.json";
		return false;
	}

	try
	{
		jsoncons::json root = jsoncons::json::parse(is);
		if (root.contains("EntityType") && root["EntityType"].is_array())
		{
			for (const auto& type : root["EntityType"].array_range())
			{
				CVoxelEntitySerialization ser;
				if (type.contains("ClassName"))
					ser.className = type["ClassName"].as_string();
				if (type.contains("Value"))
					ser.value = static_cast<uint8_t>(type["Value"].as<int>());
				if (type.contains("Send"))
					ser.AllowSend = type["Send"].as_bool();
				if (type.contains("Receive"))
					ser.AllowReceive = type["Receive"].as_bool();
				if (type.contains("MaxSend"))
					ser.maxSend = type["MaxSend"].as<uint32_t>();
				if (type.contains("MaxReceive"))
					ser.maxReceive = type["MaxReceive"].as<uint32_t>();

				if (type.contains("Info") && type["Info"].is_array())
				{
					for (const auto& infoJson : type["Info"].array_range())
					{
						VoxelEntityFieldInfo info{};
						if (infoJson.contains("offset")) info.offset = infoJson["offset"].as<uint32_t>();
						if (infoJson.contains("flag")) info.flag = infoJson["flag"].as<uint32_t>();
						if (infoJson.contains("size")) info.size = infoJson["size"].as<uint32_t>();
						if (infoJson.contains("type")) info.typeHint = infoJson["type"].as_string();
						if (info.flag == 0)
							break;
						ser.m_vecAllExtra.push_back(std::move(info));
						if ((ser.m_vecAllExtra.back().flag & 1) != 0)
							ser.m_vecPersistExtra.push_back(ser.m_vecAllExtra.back());
					}
				}
				if (type.contains("VoxelId"))
				{
					ser.voxelId = type["VoxelId"].as<uint32_t>();
					g_umapSerializations[ser.voxelId] = std::move(ser);
				}
			}
		}
	}
	catch (const std::exception& ex)
	{
		if (outError) *outError = ex.what();
		return false;
	}

	return true;
}

void CVoxelEntity::Set(const vxl3_t* coords, uint16_t* value, CVoxelProp* prop)
{
	m_vxlCoords = *coords;
	m_pData = value;
	m_pProp = prop;
}

const char* CVoxelEntity::GetRotationName() const
{
	switch (GetRotation())
	{
	case 0: return "North";
	case 1: return "South";
	case 3: return "East";
	default: return "West";
	}
}

bool CVoxelEntity::CheckNoReceiver() const
{
	for (int i = 0; i < 5; ++i)
	{
		if (m_iEncodedCoordsReceive[i] != 0)
			return false;
	}
	return true;
}

bool CVoxelEntity::LoadFromMemFile(CVoxelMemFile& file)
{
	m_vecExtraReads.clear();
	m_rawPayload.clear();
	m_bParsedSchema = false;

	const uint8_t* startPtr = file.m_pDataReadWrite;
	size_t totalRemaining = file.Remaining();

	if (!file.Read(&m_uVersion, 1))
		return false;

	const CVoxelEntitySerialization* ser = m_pProp
		? GetSerialization(static_cast<uint32_t>(m_pProp->m_iEntityType))
		: nullptr;

	if (!ser || m_uVersion != ser->value)
	{
		// Preserve exact raw bytes if schema missing or version differs
		m_rawPayload.assign(startPtr, startPtr + totalRemaining);
		return true;
	}

	if (ser->AllowSend)
	{
		if (!file.Read(m_iEncodedCoordsSend, 20))
		{
			m_rawPayload.assign(startPtr, startPtr + totalRemaining);
			return false;
		}
	}

	if (ser->AllowReceive)
	{
		if (!file.Read(&m_uReceiveExtra, 4))
		{
			m_rawPayload.assign(startPtr, startPtr + totalRemaining);
			return false;
		}
	}

	for (const auto& info : ser->m_vecPersistExtra)
	{
		std::vector<uint8_t> buf(info.size, 0);
		if (info.size > 0 && !file.Read(buf.data(), info.size))
		{
			// Fallback to raw payload if file truncated/unexpected
			m_vecExtraReads.clear();
			m_rawPayload.assign(startPtr, startPtr + totalRemaining);
			return false;
		}
		m_vecExtraReads.push_back(std::move(buf));
	}

	m_bParsedSchema = true;
	return true;
}

void CVoxelEntity::SaveToBuffer(std::vector<uint8_t>& out) const
{
	uint32_t encoded = EncodeCoords(&m_vxlCoords);
	const uint8_t* encPtr = reinterpret_cast<const uint8_t*>(&encoded);
	out.insert(out.end(), encPtr, encPtr + 4);

	if (!m_bParsedSchema)
	{
		if (!m_rawPayload.empty())
		{
			out.insert(out.end(), m_rawPayload.begin(), m_rawPayload.end());
		}
		else
		{
			uint8_t ver = m_uVersion;
			out.push_back(ver);
		}
		return;
	}

	const CVoxelEntitySerialization* ser = m_pProp
		? GetSerialization(static_cast<uint32_t>(m_pProp->m_iEntityType))
		: nullptr;

	out.push_back(m_uVersion);

	if (ser && ser->AllowSend)
	{
		const uint8_t* sendPtr = reinterpret_cast<const uint8_t*>(m_iEncodedCoordsSend);
		out.insert(out.end(), sendPtr, sendPtr + 20);
	}

	if (ser && ser->AllowReceive)
	{
		const uint8_t* recvPtr = reinterpret_cast<const uint8_t*>(&m_uReceiveExtra);
		out.insert(out.end(), recvPtr, recvPtr + 4);
	}

	for (const auto& buf : m_vecExtraReads)
	{
		if (!buf.empty())
			out.insert(out.end(), buf.begin(), buf.end());
	}
}
