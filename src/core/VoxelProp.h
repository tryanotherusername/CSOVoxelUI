#pragma once

#include "Types.h"
#include <jsoncons/json.hpp>

enum class VoxelEntityType
{
	NONE = 0,
	DOOR = 1,
	AREA = 2,
	PLAYER_SPAWN = 3,
	MONSTER = 4,
	ANNOUNCE = 5,
	SWITCH = 6,
	EXIT = 7,
	BREAKABLE = 8,
	AND_GATE = 9,
	OR_GATE = 10,
	NOT_GATE = 11,
	TEXTBOARD = 12,
	PISTON = 13,
	PORTAL = 14,
	BUTTON = 15,
	PRESSURE = 16,
	LIGHT_ONOFF = 17,
	ONCE_GATE = 18,
	DELAY_GATE = 19,
	BLINK_GATE = 20,
	RELAY_GATE = 21,
	CUSTOM_DAMAGE = 22,
	PUSH = 23,
	ITEM_SPAWN = 24,
	ITEM_CHECKER = 25,
	READING_MEMO = 26,
	WEAPON_SPAWNER = 27,
	WEAPON_REMOVER = 28,
	COUNTDOWN = 29,
	READING_COMPUTER = 30,
	READING_BOOK = 31,
	ITEM_SYNTHESIZER = 32,
	ITEM_DISASSEMBLER = 33,
	C4BOMB = 34,
	HIT_TARGET = 35,
	HIT_BUTTON = 36,
	TOGGLE_GATE = 37,
	MP3 = 38,
	EMITSOUND = 39,
	TRANSIT = 40,
	STUDIO_WEAPON_SPAWNER = 41,
	QUEST_NPC = 42,
	MONSTER_TARGET = 43,
	PARTICLE_EMITTER = 44,
	RESET = 45,
	REPEATABLE_AREA = 46,
	DAMAGE_FIELD = 47,
	RANDOM_RELAY_GATE = 48,
	ACCOUNT_CHECKER = 49,
	ITEM_SELLER = 50,
	ZOMBIE_SAFETY_ZONE = 51,
	LINK_EXPLOSIVE = 52,
	HIT_EXPLOSIVE = 53,
	MONSTER_AREA = 54,
	COIN_FARM = 55,
	DICE_NUMBER = 56,
	RANDOM_NUMBER = 57,
	STORAGE_PRIVATE = 58,
	STORAGE_PUBLIC = 59,
	PARTNER = 60,
	ROCK_SCISSOR_PAPER = 61,
	COIN_FLIP = 62,
	LOTTERY = 63,
	GRAVITY_AREA = 64,
	FIXED_PUSH = 65,
	XOR_GATE = 66,
	BALLSPAWN_SOCCER = 67,
	GOALNET_SOCCER = 68,
	PLAYER_CHECKER = 69,
	ESCAPE_GOAL = 70,
	SPIKE_TRAP = 71,
	PENDULUM_BLADE = 72,
	SPINNING_BLADE = 73,
	FALLING_SPIKE = 74,
	SPIKE_PISTON = 75,
	ITEM_SHOP = 76,
	ARROW_TRAP = 77,
	FLAME_TRAP = 78,
	SPIKE_WALL = 79,
	GUIDE = 80,
	HEAL_AREA = 81,
	MONSTER_BOSS = 82,
	WEAPON_BOX = 83,
	SCRIPT_TRIGGER = 84,
	SCRIPT_CALLER = 85,
	RANDOM_PROP = 86,
	VOXELC4TARGETAREA = 87,
	VOXELBUYZONE = 88,
	RANKINGBOARD = 89,
	GAMESAVE_TRASH = 90,
	SELECT_RANDOM_PROP = 91,
	SUPPORT_HISTORY = 92,
	SHELTER_RESOURCE = 93,
	SHELTER_RESOURCE_DECORATION = 94,
	SHELTER_BASEBUILDING = 95,
	MAIN_SHELTER = 96,
	SHELTER_DAY_MONSTER_SPAWNER = 97,
	SHELTER_NIGHT_MONSTER_SPAWNER = 98,
	SHELTER_DATESIGNAL = 99,
	SHELTER_C4BARRICADE = 100,
	SCENARIOTX_MISSIONSPOT = 101,
	SCENARIOTX_SHOP = 102,
	SCENARIOTX_MINISHOP = 103,
	SCENARIOTX_GACHA = 104,
	SCENARIOTX_SPECIALIST = 105,
	CUTSCENE_CAMERA = 106,
	ZBE_KNOCKBACK_RATE_AREA = 107,
	BREAKABLE_PROP = 108,
	CUSTOM_NORMAL_BLOCK = 109,
	AUTO_QUEST = 110,
	COUNT_BREAKABLE = 111,
	PLAYER_COUNT_AREA = 112,
	SCORE_COUNT = 113,
	KEY_PATTERN = 114,
	CARD_MATCH = 115,
	ZOMBIE_FIND = 116,
	LAP_TIME = 117,
	TRIGGER_AREA = 118,
	REPEATABLE_OBJECTAREA = 119,
	PASSBOMB = 120,
	TRAINING_DUMMY = 121,
	LOOTBLOCK = 122,
	MAGIC_MIRROR = 123
};

enum class VoxelMoveType
{
	NONE = 0,
	BOX = 1,
	SLOPE = 2,
	BOX_UNDER_SLOPE = 3,
	LADDER = 4,
	WATER = 5,
	SLAB = 6,
	REVERSED_SLOPE = 7,
	DOOR = 8,
	FENCE_A0 = 9,
	FENCE_A1 = 10,
	FENCE_B0 = 11,
	FENCE_B1 = 12,
	HATCH = 13,
	SLAB_0 = 14,
	SLAB_1 = 15,
	FENCE_B0S1 = 16,
	FENCE_B1S1 = 17,
	FENCE_C0S1 = 18,
	FENCE_C1S1 = 19,
	FENCE_C0 = 20,
	FENCE_C1 = 21,
	SURF23_0 = 22,
	SURF23_1 = 23,
	SURF23_2 = 24,
	SURF23_3 = 25,
	BOX_BEHIND_SLOPE = 26,
	LADDER_ONOFF = 27
};

enum class VoxelLightType : uint8_t
{
	NONE = 0,
	BLOCKED = 1,
	SLOPE_BLOCKED = 2,
	POINTLIGHT = 3,
	SKYLIGHT = 4,
	WATER_BLOCKED = 5,
	SLAB_BLOCKED = 6
};

enum class VoxelDisplayType : uint8_t
{
	NONE = 0,
	BOX = 1,
	BOX_ROT = 2,
	BOX_LINE = 3,
	DEBUG = 4,
	SLOPE = 5,
	LADDER = 6,
	MDL = 7,
	WATER = 8,
	SLAB = 9,
	REVERSED_SLOPE = 10,
	BILLBOARD = 11,
	FENCE_A0 = 12,
	BOX_LINE_DIR = 13,
	FENCE_A1 = 14,
	FENCE_B0 = 15,
	FENCE_B1 = 16,
	BOX_ROT_LATER = 17,
	WATER_SLOPE = 18,
	SURF23 = 19,
	SURF23_SUB = 20,
	MDL_AND_BILLBOARD = 21
};

enum class VoxelExitType
{
	PLAYING = 0,
	ROUND_CLEAR = 1,
	ROUND_FAIL = 2
};

enum class VoxelBlendType
{
	NONE = 0,
	TRANS_ALPHA = 1,
	TRANS_ADD = 2
};

enum class VoxelBillBoardType
{
	VIEWDIR_ORIENTED = 0,
	VIEWORG_ORIENTED = 1,
	VIEWORG_ZFIXED = 2,
	ICON_DEPTH = 3,
	ICON_OVERWRITED = 4,
	ICON_SCREENCOORD = 5,
	XY_PLANE = 6,
	VIEWDIR_ORIENTED_ROT = 7
};

enum class VoxelDamageToType
{
	TO_NONE = 0,
	TO_ALL = 1,
	TO_HUMAN = 2,
	TO_ZOMBIE = 3
};

enum class VoxelDarkMatType : uint8_t
{
	NONE = 0,
	DARK_BOTTOM = 1,
	DARK_ALL = 2
};

enum class VoxelRenderType
{
	NONE = 0,
	NOLIGHT = 1
};

struct CVoxelPropMatFace
{
	std::string m_strTexture1;
	std::string m_strTexture2;
	int m_iGirdStep_W = 1;
	int m_iGirdStep_H = 1;
	bool m_bShuffle = false;
	VoxelBlendType m_iBlend = VoxelBlendType::NONE;
	bool m_bText = false;
	bool m_bIsClip = false;
	bool m_bSwap = false;
	VoxelRenderType m_iRenderType = VoxelRenderType::NONE;
};

struct VoxelCatalogItem
{
	uint16_t propId = 0;
	std::string name;
	int category = 4; // 0=Normal Blocks, 1=Decoration, 2=Characters, 3=Triggers & Entities, 4=Other
	std::string icon;
	int signal = 0;
	int attribute = 0;
	bool isDummy = false;
};

class CVoxelProp
{
public:
	uint16_t m_usPropIDx = 0;
	VoxelEntityType m_iEntityType = VoxelEntityType::NONE;
	VoxelMoveType m_iMoveType = VoxelMoveType::NONE;
	bool m_bIsClip = false;
	bool m_bIsHardest = false;
	VoxelLightType m_bLightType = VoxelLightType::NONE;

	union LightIntensity
	{
		struct Array
		{
			uint16_t r;
			uint16_t g;
			uint16_t b;
		} array;
		struct Int
		{
			uint32_t i;
			uint16_t _;
		} single;
	} m_lightIntensity{};

	VoxelDisplayType m_bDisplayType = VoxelDisplayType::NONE;
	bool m_bPlayHide = false;
	uint16_t m_usCullingIDx = 0;
	int m_iAuxBit = 0;
	int m_iAuxBitMask = 0;
	char m_szMatType[16] = "vxl_C";
	std::string m_str_mdl_cncretegibs_fragment = "models/concretegibs.mdl";
	bool m_bNotBlend = false;

	int m_iWidth = 1;
	int m_iDepth = 1;
	int m_iHeight = 1;
	uint32_t* m_pBlocks = nullptr;
	int m_iFake_Size[6]{};
	int m_iIsDummyBlock = 0;
	std::string m_strModelFileName;
	std::string m_strBillBoardFileName;
	float m_flPivot[3]{};
	vxl3_t m_vxlBlockRootCoords{ 0, 0, 0 };
	int m_iSequence = 0;
	int m_iPart = 0;
	int m_iSubModel = 0;
	int m_iSkin = 0;
	bool m_bStudioEvent = false;
	int m_iSize = 100;
	int m_iAlpha = 255;
	VoxelExitType m_iExitType = VoxelExitType::PLAYING;

	struct BillBoard
	{
		VoxelBillBoardType iBB_Type = VoxelBillBoardType::VIEWDIR_ORIENTED;
		float flWidth = 10.0f;
		float flHeight = 10.0f;
		int iNum_Grid_W = 1;
		int iNum_Grid_H = 1;
		int iGrid_Frame = 1;
		int iGird = 0;
		VoxelBlendType iBlend = VoxelBlendType::NONE;
		bool bVxl_Lit = false;
		float flBB_Fps = -1.0f;
		float flBB_ZUP = 0.0f;
		int iBB_Attach = -1;
	} m_billboard;

	VoxelDamageToType m_iDamage_To = VoxelDamageToType::TO_NONE;
	float m_flDamage_Percent = 0.0f;
	std::string m_strResUI;
	float m_flHP = 0.0f;
	float m_flUse_Offset[3]{};
	std::string m_strSound;
	int unk15C = 0;
	int unk160 = 0;
	std::vector<int> m_vecParam_I;
	std::vector<std::string> m_vecParam_I_Comment;
	std::vector<std::string> m_vecParam_S;
	VoxelDarkMatType m_bDarkMat = VoxelDarkMatType::NONE;
	std::string m_strPropJsonId;

	int m_pMatFace[6]{};
	int m_iFog[4]{};

	CVoxelProp() = default;
	~CVoxelProp();

	static std::unordered_map<uint16_t, CVoxelProp*> g_umapProps;
	static std::vector<CVoxelPropMatFace*> g_vecPropMatFaces;
	static std::unordered_map<uint32_t, std::string> g_umapEntityTypeNames;
	static std::vector<VoxelCatalogItem> g_vecCatalog;

	static CVoxelProp* GetVoxelProp(uint16_t id);
	static const char* GetEntityTypeName(VoxelEntityType type);
	static bool LoadFromFile(const std::wstring& jsonPath, std::string* outError = nullptr);
	static bool LoadCatalogFromCsv(const std::wstring& csvPath);
	static void ClearAll();
};

struct CVoxelProp_MultiBlockBound
{
	int coords_x = 0;
	int coords_y = 0;
	int coords_z = 0;
	CVoxelProp* m_pVoxelProp = nullptr;
	uint16_t m_usRotationType = 0;
	int32_t m_iAxisMultiplierX = 1;
	int32_t m_iAxisMultiplierY = 1;
	int32_t m_iAxisSourceIndexX = 0;
	int32_t m_iAxisSourceIndexY = 1;
	int32_t m_iOffsetX = 0;
	int32_t m_iOffsetY = 0;
	int32_t m_iOffsetZ = 0;
	uint32_t m_iIndex = 0;
	uint32_t m_iIndexFound = 0;
	vxl3_t m_vxlWorldCoords{ 0, 0, 0 };

	void ResetIndex();
	void GetBound(const vxl3_t* coords, CVoxelProp* prop, uint16_t rotation);
	bool NextValidBlock();
};
