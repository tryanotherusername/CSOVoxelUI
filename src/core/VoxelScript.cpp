#include "VoxelScript.h"
#include "VoxelSection.h"
#include <cstdlib>

void CVoxelScriptData::Clear()
{
	hasScript = false;
	specJson.clear();
	gameScripts.clear();
	uiScripts.clear();
	countFieldSize = 8;
}

static uint64_t ReadCountValue(CVoxelSection* section, const char* key, uint32_t& outWidth)
{
	uint32_t sz = 0;
	const void* p = section->GetValue(key, &sz);
	if (!p || sz == 0)
		return 0;
	outWidth = (sz >= 8) ? 8 : 4;
	uint64_t val = 0;
	std::memcpy(&val, p, sz < sizeof(val) ? sz : sizeof(val));
	return val;
}

bool CVoxelScriptData::Read(CVoxelSection* section, std::string* outError)
{
	Clear();
	if (!section)
		return true; // Optional section

	const char* ver = static_cast<const char*>(section->GetValue("version"));
	if (!ver || std::strtoul(ver, nullptr, 10) != VOXEL_SCRIPT_VERSION)
	{
		if (outError) *outError = "Invalid script version.";
		return false;
	}

	hasScript = true;

	uint32_t specSz = 0;
	if (const char* spec = static_cast<const char*>(section->GetValue("spec", &specSz)))
		specJson.assign(spec, specSz);

	uint32_t w1 = 8, w2 = 8;
	uint64_t gameCnt = ReadCountValue(section, "game_size", w1);
	uint64_t uiCnt = ReadCountValue(section, "ui_size", w2);
	countFieldSize = (w1 == 4 || w2 == 4) ? 4 : 8;

	for (uint64_t i = 0; i < gameCnt; ++i)
	{
		std::string nameKey = "game_name_" + std::to_string(i);
		std::string contentKey = "game_content_" + std::to_string(i);
		uint32_t nameSz = 0, contentSz = 0;
		const char* namePtr = static_cast<const char*>(section->GetValue(nameKey.c_str(), &nameSz));
		const char* contentPtr = static_cast<const char*>(section->GetValue(contentKey.c_str(), &contentSz));
		CVoxelScriptEntry entry;
		if (namePtr) entry.name.assign(namePtr, nameSz);
		if (contentPtr) entry.content.assign(contentPtr, contentSz);
		gameScripts.push_back(std::move(entry));
	}

	for (uint64_t i = 0; i < uiCnt; ++i)
	{
		std::string nameKey = "ui_name_" + std::to_string(i);
		std::string contentKey = "ui_content_" + std::to_string(i);
		uint32_t nameSz = 0, contentSz = 0;
		const char* namePtr = static_cast<const char*>(section->GetValue(nameKey.c_str(), &nameSz));
		const char* contentPtr = static_cast<const char*>(section->GetValue(contentKey.c_str(), &contentSz));
		CVoxelScriptEntry entry;
		if (namePtr) entry.name.assign(namePtr, nameSz);
		if (contentPtr) entry.content.assign(contentPtr, contentSz);
		uiScripts.push_back(std::move(entry));
	}

	return true;
}

bool CVoxelScriptData::Write(CVoxelSection* section) const
{
	if (!section || !hasScript)
		return false;

	std::string ver = std::to_string(VOXEL_SCRIPT_VERSION);
	section->WriteData("version", ver.data(), (uint32_t)ver.size(), false);

	if (!specJson.empty())
		section->WriteData("spec", specJson.data(), (uint32_t)specJson.size(), true);

	uint64_t gameCnt = gameScripts.size();
	uint32_t writeWidth = (countFieldSize == 4) ? 4 : 8;
	section->WriteData("game_size", &gameCnt, writeWidth, true);

	for (size_t i = 0; i < gameScripts.size(); ++i)
	{
		std::string nameKey = "game_name_" + std::to_string(i);
		std::string contentKey = "game_content_" + std::to_string(i);
		const auto& e = gameScripts[i];
		if (!e.name.empty())
			section->WriteData(nameKey.c_str(), e.name.data(), (uint32_t)e.name.size(), true);
		if (!e.content.empty())
			section->WriteData(contentKey.c_str(), e.content.data(), (uint32_t)e.content.size(), true);
	}

	uint64_t uiCnt = uiScripts.size();
	section->WriteData("ui_size", &uiCnt, writeWidth, true);

	for (size_t i = 0; i < uiScripts.size(); ++i)
	{
		std::string nameKey = "ui_name_" + std::to_string(i);
		std::string contentKey = "ui_content_" + std::to_string(i);
		const auto& e = uiScripts[i];
		if (!e.name.empty())
			section->WriteData(nameKey.c_str(), e.name.data(), (uint32_t)e.name.size(), true);
		if (!e.content.empty())
			section->WriteData(contentKey.c_str(), e.content.data(), (uint32_t)e.content.size(), true);
	}

	return true;
}
