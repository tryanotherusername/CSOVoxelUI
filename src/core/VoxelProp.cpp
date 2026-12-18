#include "VoxelProp.h"
#include <fstream>
#include <cstdio>

std::unordered_map<uint16_t, CVoxelProp*> CVoxelProp::g_umapProps;
std::vector<CVoxelPropMatFace*> CVoxelProp::g_vecPropMatFaces;
std::unordered_map<uint32_t, std::string> CVoxelProp::g_umapEntityTypeNames;
std::vector<VoxelCatalogItem> CVoxelProp::g_vecCatalog;

CVoxelProp::~CVoxelProp()
{
	delete[] m_pBlocks;
	m_pBlocks = nullptr;
}

CVoxelProp* CVoxelProp::GetVoxelProp(uint16_t id)
{
	auto it = g_umapProps.find(id);
	return (it == g_umapProps.end()) ? nullptr : it->second;
}

const char* CVoxelProp::GetEntityTypeName(VoxelEntityType type)
{
	auto it = g_umapEntityTypeNames.find((uint32_t)type);
	if (it != g_umapEntityTypeNames.end())
		return it->second.c_str();
	return "UNKNOWN";
}

void CVoxelProp::ClearAll()
{
	for (auto& kv : g_umapProps)
		delete kv.second;
	g_umapProps.clear();

	for (CVoxelPropMatFace* f : g_vecPropMatFaces)
		delete f;
	g_vecPropMatFaces.clear();
	g_umapEntityTypeNames.clear();
	g_vecCatalog.clear();
}

template<typename T>
static void ParseEnumMap(const jsoncons::json& json, std::unordered_map<std::string, T>& map)
{
	for (const auto& kv : json.object_range())
		map[kv.key()] = static_cast<T>(kv.value().as<int>());
}

bool CVoxelProp::LoadFromFile(const std::wstring& jsonPath, std::string* outError)
{
	ClearAll();

	std::ifstream is(jsonPath);
	if (!is)
	{
		if (outError) *outError = "Failed to open VoxelProp.json";
		return false;
	}

	try
	{
		jsoncons::json jsonVoxelProps = jsoncons::json::parse(is);

		std::unordered_map<std::string, uint16_t> umapID;
		std::unordered_map<std::string, VoxelEntityType> umapEntityType;
		std::unordered_map<std::string, VoxelMoveType> umapMoveType;
		std::unordered_map<std::string, VoxelLightType> umapLightType;
		std::unordered_map<std::string, VoxelDisplayType> umapDisplayType;
		std::unordered_map<std::string, VoxelExitType> umapExitType;
		std::unordered_map<std::string, VoxelBlendType> umapBlendType;
		std::unordered_map<std::string, VoxelBillBoardType> umapBillBoardType;
		std::unordered_map<std::string, VoxelDamageToType> umapDamageToType;
		std::unordered_map<std::string, VoxelDarkMatType> umapDarkMatType;
		std::unordered_map<std::string, VoxelRenderType> umapRenderType;

		if (jsonVoxelProps.contains("VoxelID"))
			ParseEnumMap<uint16_t>(jsonVoxelProps["VoxelID"], umapID);
		if (jsonVoxelProps.contains("VoxelEntityType"))
		{
			ParseEnumMap<VoxelEntityType>(jsonVoxelProps["VoxelEntityType"], umapEntityType);
			for (const auto& kv : umapEntityType)
				g_umapEntityTypeNames[(uint32_t)kv.second] = kv.first;
		}
		if (jsonVoxelProps.contains("VoxelMoveType"))
			ParseEnumMap<VoxelMoveType>(jsonVoxelProps["VoxelMoveType"], umapMoveType);
		if (jsonVoxelProps.contains("VoxelLightType"))
			ParseEnumMap<VoxelLightType>(jsonVoxelProps["VoxelLightType"], umapLightType);
		if (jsonVoxelProps.contains("VoxelDisplayType"))
			ParseEnumMap<VoxelDisplayType>(jsonVoxelProps["VoxelDisplayType"], umapDisplayType);
		if (jsonVoxelProps.contains("VoxelExitType"))
			ParseEnumMap<VoxelExitType>(jsonVoxelProps["VoxelExitType"], umapExitType);
		if (jsonVoxelProps.contains("VoxelBlendType"))
			ParseEnumMap<VoxelBlendType>(jsonVoxelProps["VoxelBlendType"], umapBlendType);
		if (jsonVoxelProps.contains("VoxelBillBoardType"))
			ParseEnumMap<VoxelBillBoardType>(jsonVoxelProps["VoxelBillBoardType"], umapBillBoardType);
		if (jsonVoxelProps.contains("VoxelDamageToType"))
			ParseEnumMap<VoxelDamageToType>(jsonVoxelProps["VoxelDamageToType"], umapDamageToType);
		if (jsonVoxelProps.contains("VoxelDarkMatType"))
			ParseEnumMap<VoxelDarkMatType>(jsonVoxelProps["VoxelDarkMatType"], umapDarkMatType);
		if (jsonVoxelProps.contains("VoxelRenderType"))
			ParseEnumMap<VoxelRenderType>(jsonVoxelProps["VoxelRenderType"], umapRenderType);

		if (jsonVoxelProps.contains("VoxelProps") && jsonVoxelProps["VoxelProps"].is_array())
		{
			g_vecPropMatFaces.push_back(new CVoxelPropMatFace());
			g_umapProps.reserve(jsonVoxelProps["VoxelProps"].size());

			for (const auto& item : jsonVoxelProps["VoxelProps"].array_range())
			{
				CVoxelProp* prop = new CVoxelProp();

				if (item.contains("id"))
				{
					prop->m_strPropJsonId = item["id"].as_string();
					auto it = umapID.find(prop->m_strPropJsonId);
					if (it != umapID.end()) prop->m_usPropIDx = it->second;
				}
				if (item.contains("entity_type"))
					prop->m_iEntityType = umapEntityType[item["entity_type"].as_string()];
				if (item.contains("move_type"))
					prop->m_iMoveType = umapMoveType[item["move_type"].as_string()];
				if (item.contains("is_clip"))
					prop->m_bIsClip = item["is_clip"].as<bool>();
				if (item.contains("is_hardest"))
					prop->m_bIsHardest = item["is_hardest"].as<bool>();
				if (item.contains("light_type"))
					prop->m_bLightType = umapLightType[item["light_type"].as_string()];

				if (item.contains("light_intensity"))
				{
					if (item["light_intensity"].is_array())
					{
						auto arr = item["light_intensity"].as<std::vector<int>>();
						if (arr.size() >= 3)
						{
							prop->m_lightIntensity.array.r = (uint16_t)arr[0];
							prop->m_lightIntensity.array.g = (uint16_t)arr[1];
							prop->m_lightIntensity.array.b = (uint16_t)arr[2];
						}
					}
					else
					{
						prop->m_lightIntensity.single.i = item["light_intensity"].as<uint32_t>();
					}
				}

				if (item.contains("display_type"))
					prop->m_bDisplayType = umapDisplayType[item["display_type"].as_string()];
				if (item.contains("play_hide"))
					prop->m_bPlayHide = item["play_hide"].as<bool>();
				if (item.contains("culling_id"))
					prop->m_usCullingIDx = umapID[item["culling_id"].as_string()];
				if (item.contains("aux_bit"))
				{
					prop->m_iAuxBit = item["aux_bit"].as<int>();
					prop->m_iAuxBitMask = (1 << prop->m_iAuxBit) - 1;
				}
				if (item.contains("mat_type"))
					snprintf(prop->m_szMatType, sizeof(prop->m_szMatType), "vxl_%c", item["mat_type"].as_cstring()[0]);

				if (item.contains("size") && item["size"].is_array())
				{
					int* dimension = &prop->m_iWidth;
					int count = 0;
					for (const auto& it : item["size"].array_range())
					{
						if (count < 3) dimension[count++] = it.as<int>();
					}
					size_t total = (size_t)prop->m_iWidth * (size_t)prop->m_iDepth * (size_t)prop->m_iHeight;
					if (total > 0 && total < 65536)
					{
						prop->m_pBlocks = new uint32_t[total]();
						if (item.contains("group") && item["group"].is_array())
						{
							size_t gn = item["group"].size();
							for (size_t i = 0; i < gn && i < total; ++i)
								prop->m_pBlocks[i] = umapID[item["group"][i].as_string()];
						}
						uint16_t target = prop->m_usPropIDx;
						bool done = false;
						for (int x = 0; x < prop->m_iWidth && !done; ++x)
						{
							for (int y = 0; y < prop->m_iDepth && !done; ++y)
							{
								for (int z = 0; z < prop->m_iHeight && !done; ++z)
								{
									int index = x + y * prop->m_iWidth + z * prop->m_iWidth * prop->m_iDepth;
									if (prop->m_pBlocks[index] == target)
									{
										prop->m_vxlBlockRootCoords = { x, y, z };
										done = true;
									}
								}
							}
						}
					}
				}

				if (item.contains("mat") && item["mat"].is_object())
				{
					VoxelRenderType renderType = VoxelRenderType::NONE;
					if (item["mat"].contains("render_type"))
						renderType = umapRenderType[item["mat"]["render_type"].as_string()];

					static const char* kFaceNames[6] = { "top", "bottom", "front", "back", "right", "left" };
					for (int faceIdx = 0; faceIdx < 6; ++faceIdx)
					{
						if (item["mat"].contains(kFaceNames[faceIdx]) && item["mat"][kFaceNames[faceIdx]].is_object())
						{
							const auto& matObj = item["mat"][kFaceNames[faceIdx]];
							CVoxelPropMatFace* matface = new CVoxelPropMatFace();
							matface->m_iRenderType = renderType;
							if (matObj.contains("texture1"))
								matface->m_strTexture1 = matObj["texture1"].as_string();
							if (matObj.contains("texture2"))
								matface->m_strTexture2 = matObj["texture2"].as_string();
							if (matObj.contains("gridstep_W"))
								matface->m_iGirdStep_W = matObj["gridstep_W"].as<int>();
							if (matObj.contains("gridstep_H"))
								matface->m_iGirdStep_H = matObj["gridstep_H"].as<int>();
							if (matObj.contains("shuffle"))
								matface->m_bShuffle = matObj["shuffle"].as<bool>();
							if (matObj.contains("blend"))
								matface->m_iBlend = umapBlendType[matObj["blend"].as_string()];
							if (matObj.contains("text"))
								matface->m_bText = matObj["text"].as<bool>();
							if (matObj.contains("swap"))
								matface->m_bSwap = matObj["swap"].as<bool>();
							matface->m_bIsClip = prop->m_bIsClip;

							g_vecPropMatFaces.push_back(matface);
							prop->m_pMatFace[faceIdx] = (int)g_vecPropMatFaces.size() - 1;
						}
					}
				}

				if (item.contains("fragment"))
					prop->m_str_mdl_cncretegibs_fragment = item["fragment"].as_string();

				if (item.contains("mdl") && item["mdl"].is_object())
				{
					const auto& mdl = item["mdl"];
					if (mdl.contains("filename")) prop->m_strModelFileName = mdl["filename"].as_string();
					if (mdl.contains("pivot") && mdl["pivot"].is_array())
					{
						int i = 0;
						for (const auto& p : mdl["pivot"].array_range())
							if (i < 3) prop->m_flPivot[i++] = (float)p.as_double();
					}
					if (mdl.contains("sequence")) prop->m_iSequence = mdl["sequence"].as<int>();
					if (mdl.contains("part")) prop->m_iPart = mdl["part"].as<int>();
					if (mdl.contains("submodel")) prop->m_iSubModel = mdl["submodel"].as<int>();
					if (mdl.contains("skin")) prop->m_iSkin = mdl["skin"].as<int>();
					if (mdl.contains("studioevent")) prop->m_bStudioEvent = mdl["studioevent"].as<bool>();
					if (mdl.contains("size")) prop->m_iSize = mdl["size"].as<int>();
					if (mdl.contains("alpha")) prop->m_iAlpha = mdl["alpha"].as<int>();
				}

				if (item.contains("wat") && item["wat"].is_object() && item["wat"].contains("fog") && item["wat"]["fog"].is_array())
				{
					int i = 0;
					for (const auto& f : item["wat"]["fog"].array_range())
						if (i < 4) prop->m_iFog[i++] = f.as<int>();
				}

				if (item.contains("exit_type"))
					prop->m_iExitType = umapExitType[item["exit_type"].as_string()];

				if (item.contains("billboard") && item["billboard"].is_object())
				{
					const auto& bb = item["billboard"];
					if (bb.contains("bb_type")) prop->m_billboard.iBB_Type = umapBillBoardType[bb["bb_type"].as_string()];
					if (bb.contains("width")) prop->m_billboard.flWidth = (float)bb["width"].as_double();
					if (bb.contains("height")) prop->m_billboard.flHeight = (float)bb["height"].as_double();
					if (bb.contains("filename")) prop->m_strBillBoardFileName = bb["filename"].as_string();
					if (bb.contains("num_grid_w")) prop->m_billboard.iNum_Grid_W = bb["num_grid_w"].as<int>();
					if (bb.contains("num_grid_h")) prop->m_billboard.iNum_Grid_H = bb["num_grid_h"].as<int>();
					if (bb.contains("grid_frame")) prop->m_billboard.iGrid_Frame = bb["grid_frame"].as<int>();
					if (bb.contains("grid")) prop->m_billboard.iGird = bb["grid"].as<int>();
					if (bb.contains("blend")) prop->m_billboard.iBlend = umapBlendType[bb["blend"].as_string()];
					if (bb.contains("vxl_lit")) prop->m_billboard.bVxl_Lit = bb["vxl_lit"].as<bool>();
					if (bb.contains("bb_fps")) prop->m_billboard.flBB_Fps = (float)bb["bb_fps"].as_double();
					if (bb.contains("bb_zup")) prop->m_billboard.flBB_ZUP = (float)bb["bb_zup"].as_double();
					if (bb.contains("bb_attach")) prop->m_billboard.iBB_Attach = bb["bb_attach"].as<int>();
				}

				if (item.contains("damage") && item["damage"].is_object())
				{
					if (item["damage"].contains("damage_to"))
						prop->m_iDamage_To = umapDamageToType[item["damage"]["damage_to"].as_string()];
					if (item["damage"].contains("damage_percent"))
						prop->m_flDamage_Percent = (float)item["damage"]["damage_percent"].as_double();
				}

				if (item.contains("resui")) prop->m_strResUI = item["resui"].as_string();
				if (item.contains("hp")) prop->m_flHP = (float)item["hp"].as_double();
				if (item.contains("use_offset") && item["use_offset"].is_array())
				{
					int i = 0;
					for (const auto& u : item["use_offset"].array_range())
						if (i < 3) prop->m_flUse_Offset[i++] = (float)u.as_double();
				}
				if (item.contains("fake_size") && item["fake_size"].is_array())
				{
					int i = 0;
					for (const auto& fs : item["fake_size"].array_range())
						if (i < 6) prop->m_iFake_Size[i++] = fs.as<int>();
				}
				if (item.contains("sound")) prop->m_strSound = item["sound"].as_string();
				if (item.contains("param_i") && item["param_i"].is_array())
				{
					for (const auto& v : item["param_i"].array_range())
						prop->m_vecParam_I.push_back(v.as<int>());
				}
				if (item.contains("param_i_comment") && item["param_i_comment"].is_array())
				{
					for (const auto& v : item["param_i_comment"].array_range())
						prop->m_vecParam_I_Comment.push_back(v.as_string());
				}
				if (item.contains("param_s") && item["param_s"].is_array())
				{
					for (const auto& v : item["param_s"].array_range())
						prop->m_vecParam_S.push_back(v.as_string());
				}
				if (item.contains("darkmat"))
					prop->m_bDarkMat = umapDarkMatType[item["darkmat"].as_string()];

				g_umapProps[prop->m_usPropIDx] = prop;
			}

			for (auto& kv : g_umapProps)
			{
				CVoxelProp* prop = kv.second;
				if (!prop) continue;

				if (prop->m_pBlocks)
				{
					for (int x = 0; x < prop->m_iWidth; ++x)
					{
						for (int y = 0; y < prop->m_iDepth; ++y)
						{
							for (int z = 0; z < prop->m_iHeight; ++z)
							{
								int index = x + y * prop->m_iWidth + z * prop->m_iWidth * prop->m_iDepth;
								uint32_t id = prop->m_pBlocks[index];
								if (!id || id == prop->m_usPropIDx)
									continue;
								CVoxelProp* subProp = GetVoxelProp((uint16_t)id);
								if (!subProp) continue;
								if (!subProp->m_strPropJsonId.empty() && subProp->m_strPropJsonId[0] == '_')
									subProp->m_iIsDummyBlock = 1;
								else
									subProp->m_iIsDummyBlock = 2;
							}
						}
					}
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

static std::vector<std::string> ParseCsvLine(const std::string& line)
{
	std::vector<std::string> cols;
	std::string cur;
	bool inQuotes = false;
	for (size_t i = 0; i < line.size(); ++i)
	{
		char ch = line[i];
		if (ch == '"')
		{
			if (inQuotes && i + 1 < line.size() && line[i + 1] == '"')
			{
				cur.push_back('"');
				++i;
			}
			else
			{
				inQuotes = !inQuotes;
			}
		}
		else if (ch == ',' && !inQuotes)
		{
			cols.push_back(std::move(cur));
			cur.clear();
		}
		else if (ch != '\r')
		{
			cur.push_back(ch);
		}
	}
	cols.push_back(std::move(cur));
	return cols;
}

bool CVoxelProp::LoadCatalogFromCsv(const std::wstring& csvPath)
{
	g_vecCatalog.clear();
	std::unordered_set<uint16_t> seenIds;

	std::ifstream is(csvPath);
	if (is)
	{
		std::string line;
		bool firstLine = true;
		while (std::getline(is, line))
		{
			if (firstLine)
			{
				firstLine = false;
				continue;
			}
			if (line.empty()) continue;
			auto cols = ParseCsvLine(line);
			if (cols.size() < 4 || cols[0].empty()) continue;

			uint16_t id = static_cast<uint16_t>(std::strtoul(cols[0].c_str(), nullptr, 10));
			if (id == 0 || seenIds.count(id)) continue;
			CVoxelProp* prop = GetVoxelProp(id);
			if (!prop) continue;

			VoxelCatalogItem item{};
			item.propId = id;
			item.name = cols[1].empty() ? prop->m_strPropJsonId : cols[1];
			item.category = cols[2].empty() ? 0 : std::atoi(cols[2].c_str());
			if (item.category < 0 || item.category > 3) item.category = 4;
			item.icon = cols[3];
			if (cols.size() > 6 && !cols[6].empty()) item.signal = std::atoi(cols[6].c_str());
			if (cols.size() > 7 && !cols[7].empty()) item.attribute = std::atoi(cols[7].c_str());
			item.isDummy = (prop->m_iIsDummyBlock != 0);

			g_vecCatalog.push_back(std::move(item));
			seenIds.insert(id);
		}
	}

	std::vector<uint16_t> extraIds;
	extraIds.reserve(g_umapProps.size());
	for (const auto& kv : g_umapProps)
	{
		if (kv.first != 0 && !seenIds.count(kv.first))
			extraIds.push_back(kv.first);
	}
	std::sort(extraIds.begin(), extraIds.end());

	for (uint16_t id : extraIds)
	{
		CVoxelProp* prop = GetVoxelProp(id);
		if (!prop) continue;
		VoxelCatalogItem item{};
		item.propId = id;
		item.name = prop->m_strPropJsonId;
		item.isDummy = (prop->m_iIsDummyBlock != 0);
		if (!item.isDummy && prop->m_iEntityType != VoxelEntityType::NONE)
			item.category = 3;
		else
			item.category = 4;
		g_vecCatalog.push_back(std::move(item));
	}

	return true;
}

void CVoxelProp_MultiBlockBound::ResetIndex()
{
	m_iIndex = 0;
	m_iIndexFound = 0;
}

void CVoxelProp_MultiBlockBound::GetBound(const vxl3_t* coords, CVoxelProp* prop, uint16_t rotation)
{
	coords_x = coords->x;
	coords_y = coords->y;
	coords_z = coords->z;
	m_usRotationType = rotation;
	m_pVoxelProp = prop;

	int32_t signX, signY;
	uint32_t xValue, yValue;
	switch (rotation)
	{
	case 1u:
		signX = -1; signY = -1;
		m_iAxisMultiplierX = -1; m_iAxisMultiplierY = -1;
		m_iAxisSourceIndexX = 0; m_iAxisSourceIndexY = 1;
		xValue = prop->m_vxlBlockRootCoords.x;
		yValue = prop->m_vxlBlockRootCoords.y;
		break;
	case 2u:
		signX = 1; signY = -1;
		m_iAxisMultiplierX = 1; m_iAxisMultiplierY = -1;
		m_iAxisSourceIndexX = 1; m_iAxisSourceIndexY = 0;
		xValue = prop->m_vxlBlockRootCoords.y;
		yValue = prop->m_vxlBlockRootCoords.x;
		break;
	case 3u:
		signX = -1; signY = 1;
		m_iAxisMultiplierX = -1; m_iAxisMultiplierY = 1;
		m_iAxisSourceIndexX = 1; m_iAxisSourceIndexY = 0;
		xValue = prop->m_vxlBlockRootCoords.y;
		yValue = prop->m_vxlBlockRootCoords.x;
		break;
	default:
		signX = 1; signY = 1;
		m_iAxisMultiplierX = 1; m_iAxisMultiplierY = 1;
		m_iAxisSourceIndexX = 0; m_iAxisSourceIndexY = 1;
		xValue = prop->m_vxlBlockRootCoords.x;
		yValue = prop->m_vxlBlockRootCoords.y;
		break;
	}
	m_iOffsetX = coords_x - signX * (int32_t)xValue;
	m_iOffsetY = coords_y - signY * (int32_t)yValue;
	m_iOffsetZ = coords_z - prop->m_vxlBlockRootCoords.z;
	m_iIndexFound = 0;
	m_iIndex = 0;
}

bool CVoxelProp_MultiBlockBound::NextValidBlock()
{
	CVoxelProp* prop = m_pVoxelProp;
	if (!prop || !prop->m_pBlocks)
		return false;

	int totalBlocks = prop->m_iWidth * prop->m_iDepth * prop->m_iHeight;
	int index = (int)m_iIndex;
	if (index >= totalBlocks)
		return false;

	while (prop->m_pBlocks[index] <= 0)
	{
		m_iIndex = (uint32_t)(++index);
		if (index >= totalBlocks)
			return false;
	}

	int width = prop->m_iWidth;
	int sliceSize = width * prop->m_iDepth;
	int z = index / sliceSize;
	int yz = index % sliceSize;
	int y = yz / width;
	int x = yz % width;

	int coords[3] = { x, y, z };
	int rotatedX = m_iAxisMultiplierX * coords[m_iAxisSourceIndexX];
	int rotatedY = m_iAxisMultiplierY * coords[m_iAxisSourceIndexY];

	m_iIndexFound = (uint32_t)index;
	m_vxlWorldCoords.x = m_iOffsetX + rotatedX;
	m_vxlWorldCoords.y = m_iOffsetY + rotatedY;
	m_vxlWorldCoords.z = m_iOffsetZ + z;
	m_iIndex = (uint32_t)(index + 1);
	return true;
}
