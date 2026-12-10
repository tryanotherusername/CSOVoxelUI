#include "Types.h"
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <Windows.h>

std::string WideToUtf8(const std::wstring& wstr)
{
	if (wstr.empty())
		return {};
	int len = WideCharToMultiByte(CP_UTF8, 0, wstr.data(), (int)wstr.size(), nullptr, 0, nullptr, nullptr);
	if (len <= 0)
		return {};
	std::string out(len, '\0');
	WideCharToMultiByte(CP_UTF8, 0, wstr.data(), (int)wstr.size(), out.data(), len, nullptr, nullptr);
	return out;
}

std::wstring Utf8ToWide(const std::string& str)
{
	if (str.empty())
		return {};
	int len = MultiByteToWideChar(CP_UTF8, 0, str.data(), (int)str.size(), nullptr, 0);
	if (len <= 0)
		return {};
	std::wstring out(len, L'\0');
	MultiByteToWideChar(CP_UTF8, 0, str.data(), (int)str.size(), out.data(), len);
	return out;
}

std::wstring GetExeDirectoryW()
{
	wchar_t buf[MAX_PATH] = {};
	DWORD n = GetModuleFileNameW(nullptr, buf, MAX_PATH);
	if (n == 0 || n >= MAX_PATH)
		return L".";
	std::wstring p(buf, n);
	size_t pos = p.find_last_of(L"\\/");
	return (pos == std::wstring::npos) ? L"." : p.substr(0, pos);
}
