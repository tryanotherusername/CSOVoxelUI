#include "App.h"
#include "core/VoxelProp.h"
#include "core/VoxelEntity.h"
#include <filesystem>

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
	resourcesLoaded = true;
	assetDirPath = resDir.wstring();
	return true;
}

bool AppState::OpenFile(const std::wstring& path)
{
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
	if (navigator.IsOpen())
	{
		navigator.RequestRebuildMesh();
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
