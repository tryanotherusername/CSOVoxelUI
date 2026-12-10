#include "VoxelGlobalData.h"
#include "VoxelSection.h"
#include <cstdlib>

CVoxelGlobalData::CVoxelGlobalData()
{
	ResetDefaults();
}

void CVoxelGlobalData::ResetDefaults()
{
	m_strSkyName = "vostok";
	m_vecFogColor = { 221.0f, 223.0f, 230.0f };
	m_vecDayLight[0] = 255; m_vecDayLight[1] = 255; m_vecDayLight[2] = 255;
	m_vecInvLight[0] = 0;   m_vecInvLight[1] = 128; m_vecInvLight[2] = 255;
	m_iGamemode = 39;
	m_iPlayTime = 20;
	m_bRespawn = true;
	m_bWeather = 0;
	m_iMaxPlayerNum = 10;
	m_flFogDensityV2 = 0.25f;
	m_iVisDist = 6400.0f;
	m_bResetTrigger = false;
	m_bFriendlyFire = true;
	m_bPlayerCollision = true;
	m_bEnableTPS = false;
	m_iMinPlayerNum = 1;
	m_iEndRule = 0;
	m_bInitBack = false;
	m_bHumanDestroy = false;
	m_bZombiDestroy = false;
	m_bZombiSeeThru = false;
	m_bFogOn = true;
	m_iRespawnTime = 0;
	m_bDefeatByWipe = false;
	m_bEnemyFire = true;
	m_iSeekerPenalty = 5;
	m_iHiderPropLimit = 0;
	m_iMaxPlayDate = 30;
	m_iMaxLevel = 30;
	m_iMaxShelterTier = 4;
	m_bShelterLastDayWin = false;
	m_iShelterBuildRange = 20;
	std::memset(m_ZBShelterInfo, 0, sizeof(m_ZBShelterInfo));
	m_bRemoveDimLight = false;
	m_bGDMKnifeKillBonus = false;
	m_bGDMUpperLVKillBonus = false;
	m_bUseLevel = false;
	m_bUseDiff = false;
	m_levelSetting.m_bMaxLevel = 30;
	m_levelSetting._pad1 = 0;
	m_levelSetting.m_usBaseExp = 10;
	m_levelSetting.m_usAddExp = 10;
	m_levelSetting.m_bAtk = 10;
	m_levelSetting.m_bHP = 5;
	m_levelSetting.m_bArmor = 10;
	m_levelSetting.m_bHitExpGainPercentage = 10;
	m_levelSetting.m_bRestoreStatusOnUpgrade = true;
	m_levelSetting.m_bClearOnDeaths = true;
	m_diffSetting.m_usEasy = 10;
	m_diffSetting.m_usNormal = 100;
	m_diffSetting.m_usHard = 150;
	m_diffSetting.m_usHell = 350;
	m_diffSetting.m_usInferno = 600;
}

template<typename T>
static void ReadField(CVoxelSection* section, const char* key, T& dst)
{
	uint32_t sz = 0;
	const void* p = section->GetValue(key, &sz);
	if (p && sz >= sizeof(T))
		std::memcpy(&dst, p, sizeof(T));
}

bool CVoxelGlobalData::Read(CVoxelSection* section, std::string* outError)
{
	if (!section)
	{
		if (outError) *outError = "Missing global_data section.";
		return false;
	}

	const char* value = static_cast<const char*>(section->GetValue("version"));
	if (!value || std::strtoul(value, nullptr, 10) != VOXEL_GLOBAL_DATA_VERSION)
	{
		if (outError) *outError = "Invalid global_data version.";
		return false;
	}

	ResetDefaults();

	uint32_t skyLen = 0;
	if (const char* skyname = static_cast<const char*>(section->GetValue("skyname", &skyLen)))
		m_strSkyName.assign(skyname, skyLen);

	ReadField(section, "fog_color", m_vecFogColor);

	uint32_t dlSz = 0;
	if (const uint8_t* dayLight = static_cast<const uint8_t*>(section->GetValue("day_light", &dlSz)))
	{
		if (dlSz >= 3) std::memcpy(m_vecDayLight, dayLight, 3);
	}
	uint32_t ilSz = 0;
	if (const uint8_t* invLight = static_cast<const uint8_t*>(section->GetValue("inv_light", &ilSz)))
	{
		if (ilSz >= 3) std::memcpy(m_vecInvLight, invLight, 3);
	}

	ReadField(section, "gamemode", m_iGamemode);
	ReadField(section, "playtime", m_iPlayTime);
	ReadField(section, "respawn", m_bRespawn);
	ReadField(section, "weather", m_bWeather);
	ReadField(section, "maxplayernum", m_iMaxPlayerNum);
	ReadField(section, "fog_density.v2", m_flFogDensityV2);
	ReadField(section, "vis_dist", m_iVisDist);
	ReadField(section, "reset_trigger", m_bResetTrigger);
	ReadField(section, "friendly_fire", m_bFriendlyFire);
	ReadField(section, "player_collision", m_bPlayerCollision);
	ReadField(section, "enable_tps", m_bEnableTPS);
	ReadField(section, "minplayernum", m_iMinPlayerNum);
	ReadField(section, "end_rule", m_iEndRule);
	ReadField(section, "init_back", m_bInitBack);
	ReadField(section, "human_destroy", m_bHumanDestroy);
	ReadField(section, "zombi_destroy", m_bZombiDestroy);
	ReadField(section, "zombi_seethru", m_bZombiSeeThru);
	ReadField(section, "fog_on", m_bFogOn);
	ReadField(section, "respawntime", m_iRespawnTime);
	ReadField(section, "defeatbywipe", m_bDefeatByWipe);
	ReadField(section, "enemyfire", m_bEnemyFire);
	ReadField(section, "seekerPenalty", m_iSeekerPenalty);

	{
		uint32_t sz = 0;
		const void* p = section->GetValue("hiderproplimit", &sz);
		if (p)
		{
			if (sz >= 4)
				std::memcpy(&m_iHiderPropLimit, p, 4);
			else if (sz >= 1)
				m_iHiderPropLimit = *static_cast<const uint8_t*>(p);
		}
	}

	ReadField(section, "maxplaydate", m_iMaxPlayDate);
	ReadField(section, "maxlevel", m_iMaxLevel);
	ReadField(section, "maxsheltertier", m_iMaxShelterTier);
	ReadField(section, "shelterlastdaywin", m_bShelterLastDayWin);
	ReadField(section, "shelterbuildrange", m_iShelterBuildRange);

	{
		uint32_t sz = 0;
		const void* p = section->GetValue("shelterMonsterInfo", &sz);
		if (p && sz > 0)
		{
			size_t copyBytes = (sz < sizeof(m_ZBShelterInfo)) ? sz : sizeof(m_ZBShelterInfo);
			std::memcpy(m_ZBShelterInfo, p, copyBytes);
		}
	}

	ReadField(section, "remove_dim_light", m_bRemoveDimLight);
	ReadField(section, "gdmknifekillbonus", m_bGDMKnifeKillBonus);
	ReadField(section, "gdmupperlvkillbonus", m_bGDMUpperLVKillBonus);
	ReadField(section, "use_level", m_bUseLevel);
	ReadField(section, "level_setting", m_levelSetting);
	ReadField(section, "use_diff", m_bUseDiff);
	ReadField(section, "diff_setting", m_diffSetting);

	return true;
}

bool CVoxelGlobalData::Write(CVoxelSection* section) const
{
	if (!section)
		return false;

	std::string version = std::to_string(VOXEL_GLOBAL_DATA_VERSION);
	section->WriteData("version", version.data(), (uint32_t)version.size(), false);

	if (!m_strSkyName.empty())
		section->WriteData("skyname", m_strSkyName.data(), (uint32_t)m_strSkyName.size(), false);

	section->WriteData("fog_color", &m_vecFogColor, 12, true);
	section->WriteData("day_light", m_vecDayLight, 3, true);
	section->WriteData("inv_light", m_vecInvLight, 3, true);
	section->WriteData("gamemode", &m_iGamemode, 4, true);
	section->WriteData("playtime", &m_iPlayTime, 4, true);
	section->WriteData("respawn", &m_bRespawn, 1, true);
	section->WriteData("weather", &m_bWeather, 1, true);
	section->WriteData("maxplayernum", &m_iMaxPlayerNum, 4, true);
	section->WriteData("fog_density.v2", &m_flFogDensityV2, 4, true);
	section->WriteData("vis_dist", &m_iVisDist, 4, true);
	section->WriteData("reset_trigger", &m_bResetTrigger, 1, true);
	section->WriteData("friendly_fire", &m_bFriendlyFire, 1, true);
	section->WriteData("player_collision", &m_bPlayerCollision, 1, true);
	section->WriteData("enable_tps", &m_bEnableTPS, 1, true);
	section->WriteData("minplayernum", &m_iMinPlayerNum, 4, true);
	section->WriteData("end_rule", &m_iEndRule, 4, true);
	section->WriteData("init_back", &m_bInitBack, 1, true);
	section->WriteData("human_destroy", &m_bHumanDestroy, 1, true);
	section->WriteData("zombi_destroy", &m_bZombiDestroy, 1, true);
	section->WriteData("zombi_seethru", &m_bZombiSeeThru, 1, true);
	section->WriteData("fog_on", &m_bFogOn, 1, true);
	section->WriteData("respawntime", &m_iRespawnTime, 4, true);
	section->WriteData("defeatbywipe", &m_bDefeatByWipe, 1, true);
	section->WriteData("enemyfire", &m_bEnemyFire, 1, true);
	section->WriteData("seekerPenalty", &m_iSeekerPenalty, 4, true);
	section->WriteData("hiderproplimit", &m_iHiderPropLimit, 4, true);
	section->WriteData("maxplaydate", &m_iMaxPlayDate, 4, true);
	section->WriteData("maxlevel", &m_iMaxLevel, 4, true);
	section->WriteData("maxsheltertier", &m_iMaxShelterTier, 4, true);
	section->WriteData("shelterlastdaywin", &m_bShelterLastDayWin, 1, true);
	section->WriteData("shelterbuildrange", &m_iShelterBuildRange, 4, true);
	section->WriteData("shelterMonsterInfo", m_ZBShelterInfo, sizeof(m_ZBShelterInfo), true);
	section->WriteData("remove_dim_light", &m_bRemoveDimLight, 1, true);
	section->WriteData("gdmknifekillbonus", &m_bGDMKnifeKillBonus, 1, true);
	section->WriteData("gdmupperlvkillbonus", &m_bGDMUpperLVKillBonus, 1, true);
	section->WriteData("use_level", &m_bUseLevel, 1, true);
	section->WriteData("level_setting", &m_levelSetting, sizeof(m_levelSetting), true);
	section->WriteData("use_diff", &m_bUseDiff, 1, true);
	section->WriteData("diff_setting", &m_diffSetting, sizeof(m_diffSetting), true);
	return true;
}
