#pragma once

#include <cstdint>
#include <cstring>
#include <list>
#include <vector>
#include <string>
#include <map>
#include <unordered_map>
#include <unordered_set>
#include <functional>

#include <LzmaDec.h>

#define MAXCHUNKS 6912
#define CHUNKDATA 8192

struct vxl3_t
{
	int x, y, z;
	bool operator==(const vxl3_t& o) const { return x == o.x && y == o.y && z == o.z; }
	bool operator!=(const vxl3_t& o) const { return !(*this == o); }
};

struct vec3_t
{
	float x, y, z;
	bool operator==(const vec3_t& o) const { return x == o.x && y == o.y && z == o.z; }
	bool operator!=(const vec3_t& o) const { return !(*this == o); }
};

inline uint32_t EncodeCoords(const vxl3_t* coords)
{
	return (coords->x & 0x3FF) | (((coords->y & 0x3FF) | (((coords->z & 0x3FF) | 0x400) << 10)) << 10);
}

inline void DecodeCoords(int encoded, vxl3_t* coords)
{
	coords->x = encoded & 0x3FF;
	coords->y = (encoded >> 10) & 0x3FF;
	coords->z = (encoded >> 20) & 0x3FF;
}

#pragma pack(push, 1)
struct VoxelHeader
{
	char m_szMagic1[4]; // "csov"
	char m_szMagic2[4]; // "...."
	uint32_t m_iMagic;  // 20151001
	uint32_t m_iOriginalFileSize;
	uint8_t m_pProps[LZMA_PROPS_SIZE];
};
#pragma pack(pop)

static_assert(sizeof(VoxelHeader) == 21, "The header's size must be 21");

inline constexpr int g_iVoxelGameMode[18] = { 39,14,2,24,5,16,20,45,49,0,23,52,40,22,54,53,8,9 };

struct VoxelEntityExtraInfo
{
	uint32_t offset;
	uint32_t size;
	uint32_t flag; // 0 = stop, non-0 = field descriptor; (flag & 1) != 0 is serialized in file

	enum class FlagType : uint32_t
	{
		END = 0,
		Flag0 = 1 << 0,
		Flag1 = 1 << 1,
		Flag2 = 1 << 2,
		Flag3 = 1 << 3,
		Flag4 = 1 << 4,
		ONOFF = 1,
		SLIDE_BAR = 2,
		STORAGE_CONTENT = 9,
		UNK13 = 13,
		TEXT_BAR = 16,
	};
};

// UTF-8 <-> UTF-16 helpers (implemented in Types.cpp using Win32 API)
std::string WideToUtf8(const std::wstring& wstr);
std::wstring Utf8ToWide(const std::string& str);
std::wstring GetExeDirectoryW();
