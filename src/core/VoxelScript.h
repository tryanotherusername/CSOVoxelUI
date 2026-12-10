#pragma once

#include "Types.h"

class CVoxelSection;

#define VOXEL_SCRIPT_VERSION 20180802

struct CVoxelScriptEntry
{
	std::string name;
	std::string content;
};

struct CVoxelScriptData
{
	bool hasScript = false;
	std::string specJson;
	std::vector<CVoxelScriptEntry> gameScripts;
	std::vector<CVoxelScriptEntry> uiScripts;
	uint32_t countFieldSize = 8; // 8 bytes on x64 hw.dll, 4 bytes on older x86

	void Clear();
	bool Read(CVoxelSection* section, std::string* outError = nullptr);
	bool Write(CVoxelSection* section) const;
};
