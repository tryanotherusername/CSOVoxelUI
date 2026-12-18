#include "FileDialog.h"
#include <commdlg.h>
#include <shobjidl.h>

namespace FileDialog
{
	bool OpenVoxelFile(HWND owner, std::wstring& outPath)
	{
		wchar_t buf[MAX_PATH] = {};
		OPENFILENAMEW ofn{};
		ofn.lStructSize = sizeof(ofn);
		ofn.hwndOwner = owner;
		ofn.lpstrFilter = L"CSO Voxel Files (*.vxl;*.dec_data)\0*.vxl;*.dec_data\0VXL Files (*.vxl)\0*.vxl\0Decrypted Data (*.dec_data)\0*.dec_data\0All Files (*.*)\0*.*\0";
		ofn.lpstrFile = buf;
		ofn.nMaxFile = MAX_PATH;
		ofn.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR;
		if (GetOpenFileNameW(&ofn))
		{
			outPath = buf;
			return true;
		}
		return false;
	}

	bool SaveVoxelFile(HWND owner, std::wstring& outPath, bool asVxl)
	{
		wchar_t buf[MAX_PATH] = {};
		if (!outPath.empty() && outPath.size() < MAX_PATH)
			wcscpy_s(buf, outPath.c_str());

		OPENFILENAMEW ofn{};
		ofn.lStructSize = sizeof(ofn);
		ofn.hwndOwner = owner;
		if (asVxl)
		{
			ofn.lpstrFilter = L"VXL Files (*.vxl)\0*.vxl\0All Files (*.*)\0*.*\0";
			ofn.lpstrDefExt = L"vxl";
		}
		else
		{
			ofn.lpstrFilter = L"Decrypted Data (*.dec_data)\0*.dec_data\0All Files (*.*)\0*.*\0";
			ofn.lpstrDefExt = L"dec_data";
		}
		ofn.lpstrFile = buf;
		ofn.nMaxFile = MAX_PATH;
		ofn.Flags = OFN_OVERWRITEPROMPT | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR;
		if (GetSaveFileNameW(&ofn))
		{
			outPath = buf;
			return true;
		}
		return false;
	}

	bool SaveMapFile(HWND owner, std::wstring& outPath)
	{
		wchar_t buf[MAX_PATH] = L"export.map";
		OPENFILENAMEW ofn{};
		ofn.lStructSize = sizeof(ofn);
		ofn.hwndOwner = owner;
		ofn.lpstrFilter = L"GoldSrc Map Files (*.map)\0*.map\0All Files (*.*)\0*.*\0";
		ofn.lpstrDefExt = L"map";
		ofn.lpstrFile = buf;
		ofn.nMaxFile = MAX_PATH;
		ofn.Flags = OFN_OVERWRITEPROMPT | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR;
		if (GetSaveFileNameW(&ofn))
		{
			outPath = buf;
			return true;
		}
		return false;
	}

	bool SaveJsonExportBase(HWND owner, std::wstring& outBasePathNoExt)
	{
		wchar_t buf[MAX_PATH] = L"export";
		OPENFILENAMEW ofn{};
		ofn.lStructSize = sizeof(ofn);
		ofn.hwndOwner = owner;
		ofn.lpstrTitle = L"Choose Export Base Name (creates *_global_data.json, etc.)";
		ofn.lpstrFilter = L"JSON Dump Base (*_global_data.json)\0*.json\0All Files (*.*)\0*.*\0";
		ofn.lpstrFile = buf;
		ofn.nMaxFile = MAX_PATH;
		ofn.Flags = OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR;
		if (GetSaveFileNameW(&ofn))
		{
			std::wstring p = buf;
			size_t dot = p.find_last_of(L'.');
			size_t slash = p.find_last_of(L"\\/");
			if (dot != std::wstring::npos && (slash == std::wstring::npos || dot > slash))
				p = p.substr(0, dot);
			outBasePathNoExt = p;
			return true;
		}
		return false;
	}

	bool PickFolder(HWND owner, std::wstring& outFolder)
	{
		HRESULT hr = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
		bool needUninit = SUCCEEDED(hr);
		bool ok = false;

		IFileOpenDialog* pfd = nullptr;
		if (SUCCEEDED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&pfd))))
		{
			DWORD opts = 0;
			if (SUCCEEDED(pfd->GetOptions(&opts)))
			{
				pfd->SetOptions(opts | FOS_PICKFOLDERS | FOS_FORCEFILESYSTEM);
			}
			pfd->SetTitle(L"Select CSO Install or Asset Folder");
			if (SUCCEEDED(pfd->Show(owner)))
			{
				IShellItem* psi = nullptr;
				if (SUCCEEDED(pfd->GetResult(&psi)))
				{
					PWSTR path = nullptr;
					if (SUCCEEDED(psi->GetDisplayName(SIGDN_FILESYSPATH, &path)) && path)
					{
						outFolder = path;
						CoTaskMemFree(path);
						ok = true;
					}
					psi->Release();
				}
			}
			pfd->Release();
		}

		if (needUninit) CoUninitialize();
		return ok;
	}
}
