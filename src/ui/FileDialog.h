#pragma once

#include <string>
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <Windows.h>

namespace FileDialog
{
	bool OpenVoxelFile(HWND owner, std::wstring& outPath);
	bool SaveVoxelFile(HWND owner, std::wstring& outPath, bool asVxl);
	bool SaveMapFile(HWND owner, std::wstring& outPath);
	bool SaveJsonExportBase(HWND owner, std::wstring& outBasePathNoExt);
	bool PickFolder(HWND owner, std::wstring& outFolder);
}
