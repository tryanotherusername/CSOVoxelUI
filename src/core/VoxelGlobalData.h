#pragma once

#include "Types.h"

#define ZBST_MAXMONSTERS 50
#define VOXEL_GLOBAL_DATA_VERSION 20151013

class CVoxelSection;

struct CVoxelGlobalData
{
	std::string m_strSkyName;
	vec3_t m_vecFogColor;
	uint8_t m_vecInvLight[3];
	uint8_t m_vecDayLight[3];
	int32_t m_iGamemode;
	int32_t m_iPlayTime;
	bool m_bRespawn;
	uint8_t m_bWeather;
	int32_t m_iMaxPlayerNum;
	float m_flFogDensityV2;
	float m_iVisDist;
	bool m_bResetTrigger;
	bool m_bFriendlyFire;
	bool m_bPlayerCollision;
	bool m_bEnableTPS;
	int32_t m_iMinPlayerNum;
	int32_t m_iEndRule;
	bool m_bInitBack;
	bool m_bHumanDestroy;
	bool m_bZombiDestroy;
	bool m_bZombiSeeThru;
	bool m_bFogOn;
	int32_t m_iRespawnTime;
	bool m_bDefeatByWipe;
	bool m_bEnemyFire;
	int32_t m_iSeekerPenalty;
	int32_t m_iHiderPropLimit;
	int32_t m_iMaxPlayDate;
	int32_t m_iMaxLevel;
	int32_t m_iMaxShelterTier;
	bool m_bShelterLastDayWin;
	int32_t m_iShelterBuildRange;

#pragma pack(push, 1)
	struct ZombieShelterMonsterInfo
	{
		wchar_t m_wszName[15];
		uint16_t m_usIdx;
		uint32_t m_iEntityType;
		uint32_t m_iHealth;
		uint16_t m_usSpeed;
		uint16_t m_usGap;
		uint32_t m_usArmor;
		uint16_t m_usAttack;
		uint16_t m_usCoin;
		uint16_t m_usMoney;
		uint16_t m_usWood;
		uint16_t m_usSteel;
		uint16_t m_usPreference;
	};
#pragma pack(pop)
	static_assert(sizeof(ZombieShelterMonsterInfo) == 60, "ZombieShelterMonsterInfo must be 60 bytes");

	ZombieShelterMonsterInfo m_ZBShelterInfo[ZBST_MAXMONSTERS];
	bool m_bRemoveDimLight;
	bool m_bGDMKnifeKillBonus;
	bool m_bGDMUpperLVKillBonus;
	bool m_bUseLevel;
	bool m_bUseDiff;

	struct LevelSetting
	{
		uint8_t m_bMaxLevel;
		uint8_t _pad1 = 0;
		uint16_t m_usBaseExp;
		uint16_t m_usAddExp;
		uint8_t m_bAtk;
		uint8_t m_bHP;
		uint8_t m_bArmor;
		uint8_t m_bHitExpGainPercentage;
		bool m_bRestoreStatusOnUpgrade;
		bool m_bClearOnDeaths;
	};
	static_assert(sizeof(LevelSetting) == 12, "LevelSetting must be 12 bytes");
	LevelSetting m_levelSetting;

	struct DiffSetting
	{
		uint16_t m_usEasy;
		uint16_t m_usNormal;
		uint16_t m_usHard;
		uint16_t m_usHell;
		uint16_t m_usInferno;
	};
	static_assert(sizeof(DiffSetting) == 10, "DiffSetting must be 10 bytes");
	DiffSetting m_diffSetting;

	CVoxelGlobalData();
	void ResetDefaults();
	bool Read(CVoxelSection* section, std::string* outError = nullptr);
	bool Write(CVoxelSection* section) const;
};
