#pragma once

#include "core/VoxelWorld.h"
#include "render/VulkanNavigatorWindow.h"
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <Windows.h>
#include <string>

struct AppState
{
	HWND hwnd = nullptr;
	CVoxelWorld world;
	std::wstring currentFilePath;
	bool isVxlFormat = true;
	bool isDirty = false;
	bool resourcesLoaded = false;
	std::string statusText = "Ready. Open a .vxl or .dec_data file (or drag & drop).";

	// Entity tab state
	int selectedEntityIdx = -1;
	char entityFilter[128] = {};
	int entityTypeFilter = -1; // -1 = All
	std::unordered_map<uint64_t, int> entityFieldTypeOverrides; // key: (entityTypeId << 32) | fieldIdx -> EntityFieldViewType

	// Script tab state
	int selectedScriptTab = 0; // 0 = spec, 1 = game, 2 = ui
	int selectedScriptIdx = 0;
	char newScriptName[128] = {};
	char renameScriptBuf[128] = {};
	bool showRenameScriptPopup = false;

	// Chunk tab state
	int selectedChunkIdx = -1; // index into non-empty chunks
	int sliceZ = 10;
	int selectedLocalX = 0;
	int selectedLocalY = 0;
	char chunkFilter[64] = {};

	// Pending action for unsaved changes prompt
	enum class PendingAction { None, Open, Close, Exit };
	PendingAction pendingAction = PendingAction::None;
	std::wstring pendingOpenPath;

	bool InitResources(std::string& outError);
	void LoadConfig();
	void SaveConfig() const;
	bool OpenFile(const std::wstring& path);
	bool SaveCurrentFile(bool asVxl, const std::wstring& path);
	void CloseWorld();
	void MarkDirty() { isDirty = true; UpdateWindowTitle(); }
	void UpdateWindowTitle() const;

	// Panel renderers
	void RenderMainWindow(bool& outShouldExit);
	void RenderGlobalDataPanel();
	void RenderEntityPanel();
	void RenderScriptPanel();
	void RenderChunkPanel();
	void RenderRawSectionsPanel();

	VulkanNavigatorWindow navigator;
	bool pendingOpenNavigator = false;
	int fpsLimit = 0; // 0 = unlimited
	float fovDeg = 65.0f;
	bool fullbright = false;
	std::wstring resourceDirPath;
	std::wstring assetDirPath;
};
