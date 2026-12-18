#include "App.h"
#include "core/VoxelProp.h"
#include "core/VoxelEntity.h"
#include <filesystem>
#include <fstream>
#include <jsoncons/json.hpp>

void AppState::LoadConfig()
{
	namespace fs = std::filesystem;
	fs::path cfgPath = fs::path(GetExeDirectoryW()) / L"csovoxelui_config.json";
	assetDirPath = resourceDirPath;

	std::ifstream ifs(cfgPath);
	if (!ifs)
		return;

	try
	{
		jsoncons::json cfg = jsoncons::json::parse(ifs);
		if (cfg.contains("cso_folder") && cfg["cso_folder"].is_string())
		{
			std::string folderUtf8 = cfg["cso_folder"].as_string();
			if (!folderUtf8.empty())
			{
				std::wstring folderW = Utf8ToWide(folderUtf8);
				std::error_code ec;
				if (fs::is_directory(folderW, ec))
					assetDirPath = folderW;
			}
		}
		if (cfg.contains("fps_limit") && cfg["fps_limit"].is_number())
		{
			int v = cfg["fps_limit"].as<int>();
			fpsLimit = (v < 0) ? 0 : (v > 1000 ? 1000 : v);
		}
		if (cfg.contains("fov") && cfg["fov"].is_number())
		{
			float f = static_cast<float>(cfg["fov"].as_double());
			fovDeg = (f < 30.0f) ? 30.0f : (f > 120.0f ? 120.0f : f);
		}
		if (cfg.contains("fullbright") && cfg["fullbright"].is_bool())
		{
			fullbright = cfg["fullbright"].as_bool();
		}
	}
	catch (...)
	{
	}
}

void AppState::SaveConfig() const
{
	namespace fs = std::filesystem;
	fs::path cfgPath = fs::path(GetExeDirectoryW()) / L"csovoxelui_config.json";
	try
	{
		jsoncons::ojson cfg;
		cfg["cso_folder"] = WideToUtf8(assetDirPath);
		cfg["fps_limit"] = fpsLimit;
		cfg["fov"] = fovDeg;
		cfg["fullbright"] = fullbright;
		std::ofstream ofs(cfgPath, std::ios::trunc);
		if (ofs)
			cfg.dump_pretty(ofs);
	}
	catch (...)
	{
	}
}

bool AppState::InitResources(std::string& outError)
{
	namespace fs = std::filesystem;
	fs::path exeDir(GetExeDirectoryW());
	fs::path resDir = exeDir / L"resource";
	if (!fs::exists(resDir / L"VoxelProp.json"))
	{
		// Fallback to CWD
		resDir = fs::current_path() / L"resource";
	}

	std::string err;
	if (!CVoxelProp::LoadFromFile((resDir / L"VoxelProp.json").wstring(), &err))
	{
		outError = "VoxelProp.json: " + err;
		return false;
	}
	if (!CVoxelEntity::LoadSchemasFromFile((resDir / L"VoxelEntity.json").wstring(), &err))
	{
		outError = "VoxelEntity.json: " + err;
		return false;
	}
	CVoxelProp::LoadCatalogFromCsv((resDir / L"voxel_list.csv").wstring());
	resourcesLoaded = true;
	resourceDirPath = resDir.wstring();
	LoadConfig();
	return true;
}

bool AppState::OpenFile(const std::wstring& path)
{
	bool wasNavOpen = navigator.IsOpen();
	if (wasNavOpen)
		navigator.Close();

	std::string err;
	bool isVxl = true;
	if (!world.LoadFile(path, isVxl, err))
	{
		statusText = "Load failed: " + err;
		return false;
	}
	currentFilePath = path;
	isVxlFormat = isVxl;
	isDirty = false;
	selectedEntityIdx = world.m_vecEntities.empty() ? -1 : 0;
	selectedScriptTab = 0;
	selectedScriptIdx = 0;
	selectedChunkIdx = -1;
	statusText = "Loaded " + WideToUtf8(path) + (isVxl ? " (.vxl)" : " (.dec_data)") +
		" | Entities: " + std::to_string(world.m_vecEntities.size()) +
		" | Game Scripts: " + std::to_string(world.m_ScriptData.gameScripts.size()) +
		" | UI Scripts: " + std::to_string(world.m_ScriptData.uiScripts.size());
	UpdateWindowTitle();
	if (wasNavOpen)
	{
		navigator.SetFpsLimit(fpsLimit);
		navigator.SetFov(fovDeg);
		navigator.SetFullbright(fullbright);
		navigator.SetEntityFieldTypeOverrides(&entityFieldTypeOverrides);
		navigator.Open(&world, assetDirPath);
	}
	return true;
}

bool AppState::SaveCurrentFile(bool asVxl, const std::wstring& path)
{
	std::string err;
	if (!world.SaveFile(path, asVxl, err))
	{
		statusText = "Save failed: " + err;
		return false;
	}
	currentFilePath = path;
	isVxlFormat = asVxl;
	isDirty = false;
	statusText = "Saved " + WideToUtf8(path) + (asVxl ? " (.vxl)" : " (.dec_data)");
	UpdateWindowTitle();
	if (navigator.IsOpen())
	{
		navigator.RequestRebuildMesh();
	}
	return true;
}

void AppState::CloseWorld()
{
	navigator.Close();
	world.Reset();
	currentFilePath.clear();
	isDirty = false;
	selectedEntityIdx = -1;
	selectedChunkIdx = -1;
	statusText = "Closed.";
	UpdateWindowTitle();
}

void AppState::UpdateWindowTitle() const
{
	if (!hwnd) return;
	std::wstring title = L"CSOVoxelUI (x64)";
	if (world.m_bLoaded && !currentFilePath.empty())
	{
		title += L" - ";
		title += currentFilePath;
		if (isDirty) title += L" *";
	}
	SetWindowTextW(hwnd, title.c_str());
}
