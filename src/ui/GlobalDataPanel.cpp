#include "App.h"
#include "imgui.h"
#include "misc/cpp/imgui_stdlib.h"
#include <algorithm>

static void EditColorU8(const char* label, uint8_t rgb[3], AppState& app)
{
	float c[3] = { rgb[0] / 255.0f, rgb[1] / 255.0f, rgb[2] / 255.0f };
	if (ImGui::ColorEdit3(label, c))
	{
		rgb[0] = static_cast<uint8_t>(std::clamp(c[0] * 255.0f + 0.5f, 0.0f, 255.0f));
		rgb[1] = static_cast<uint8_t>(std::clamp(c[1] * 255.0f + 0.5f, 0.0f, 255.0f));
		rgb[2] = static_cast<uint8_t>(std::clamp(c[2] * 255.0f + 0.5f, 0.0f, 255.0f));
		app.MarkDirty();
	}
}

void AppState::RenderGlobalDataPanel()
{
	CVoxelGlobalData& g = world.m_GlobalData;

	if (ImGui::BeginChild("GlobalDataScroll", ImVec2(0, 0), false))
	{
		if (ImGui::CollapsingHeader("Environment & Lighting", ImGuiTreeNodeFlags_DefaultOpen))
		{
			if (ImGui::InputText("Sky Name", &g.m_strSkyName)) MarkDirty();
			if (ImGui::Checkbox("Fog On", &g.m_bFogOn)) MarkDirty();

			float fogCol[3] = { g.m_vecFogColor.x / 255.0f, g.m_vecFogColor.y / 255.0f, g.m_vecFogColor.z / 255.0f };
			if (ImGui::ColorEdit3("Fog Color", fogCol))
			{
				g.m_vecFogColor.x = fogCol[0] * 255.0f;
				g.m_vecFogColor.y = fogCol[1] * 255.0f;
				g.m_vecFogColor.z = fogCol[2] * 255.0f;
				MarkDirty();
			}
			if (ImGui::InputFloat("Fog Density (v2)", &g.m_flFogDensityV2, 0.05f, 0.25f)) MarkDirty();
			if (ImGui::InputFloat("View Distance", &g.m_iVisDist, 64.0f, 256.0f)) MarkDirty();
			EditColorU8("Day Light", g.m_vecDayLight, *this);
			EditColorU8("Inv Light", g.m_vecInvLight, *this);
			int weather = g.m_bWeather;
			if (ImGui::InputInt("Weather", &weather)) { g.m_bWeather = (uint8_t)std::clamp(weather, 0, 255); MarkDirty(); }
			if (ImGui::Checkbox("Remove Dim Light", &g.m_bRemoveDimLight)) MarkDirty();
		}

		if (ImGui::CollapsingHeader("Gameplay & Rules", ImGuiTreeNodeFlags_DefaultOpen))
		{
			if (ImGui::InputInt("Game Mode ID", &g.m_iGamemode)) MarkDirty();
			if (ImGui::InputInt("Play Time (min)", &g.m_iPlayTime)) MarkDirty();
			if (ImGui::InputInt("Min Players", &g.m_iMinPlayerNum)) MarkDirty();
			if (ImGui::InputInt("Max Players", &g.m_iMaxPlayerNum)) MarkDirty();
			if (ImGui::InputInt("End Rule", &g.m_iEndRule)) MarkDirty();
			if (ImGui::Checkbox("Respawn", &g.m_bRespawn)) MarkDirty();
			if (ImGui::InputInt("Respawn Time", &g.m_iRespawnTime)) MarkDirty();
			if (ImGui::Checkbox("Friendly Fire", &g.m_bFriendlyFire)) MarkDirty();
			if (ImGui::Checkbox("Enemy Fire", &g.m_bEnemyFire)) MarkDirty();
			if (ImGui::Checkbox("Player Collision", &g.m_bPlayerCollision)) MarkDirty();
			if (ImGui::Checkbox("Enable TPS", &g.m_bEnableTPS)) MarkDirty();
			if (ImGui::Checkbox("Reset Trigger", &g.m_bResetTrigger)) MarkDirty();
			if (ImGui::Checkbox("Init Back (Backup Chunks)", &g.m_bInitBack)) MarkDirty();
			if (ImGui::Checkbox("Defeat By Wipe", &g.m_bDefeatByWipe)) MarkDirty();
			if (ImGui::Checkbox("Human Destroy", &g.m_bHumanDestroy)) MarkDirty();
			if (ImGui::Checkbox("Zombi Destroy", &g.m_bZombiDestroy)) MarkDirty();
			if (ImGui::Checkbox("Zombi See-Thru", &g.m_bZombiSeeThru)) MarkDirty();
			if (ImGui::InputInt("Seeker Penalty", &g.m_iSeekerPenalty)) MarkDirty();
			if (ImGui::InputInt("Hider Prop Limit", &g.m_iHiderPropLimit)) MarkDirty();
			if (ImGui::Checkbox("GDM Knife Kill Bonus", &g.m_bGDMKnifeKillBonus)) MarkDirty();
			if (ImGui::Checkbox("GDM Upper LV Kill Bonus", &g.m_bGDMUpperLVKillBonus)) MarkDirty();
		}

		if (ImGui::CollapsingHeader("Level & Difficulty Settings"))
		{
			if (ImGui::Checkbox("Use Level System", &g.m_bUseLevel)) MarkDirty();
			if (g.m_bUseLevel)
			{
				ImGui::Indent();
				int maxLv = g.m_levelSetting.m_bMaxLevel;
				int baseExp = g.m_levelSetting.m_usBaseExp;
				int addExp = g.m_levelSetting.m_usAddExp;
				int atk = g.m_levelSetting.m_bAtk;
				int hp = g.m_levelSetting.m_bHP;
				int armor = g.m_levelSetting.m_bArmor;
				int dmgExp = g.m_levelSetting.m_bHitExpGainPercentage;
				if (ImGui::InputInt("Max Level", &maxLv)) { g.m_levelSetting.m_bMaxLevel = (uint8_t)std::clamp(maxLv, 0, 255); MarkDirty(); }
				if (ImGui::InputInt("Base Exp", &baseExp)) { g.m_levelSetting.m_usBaseExp = (uint16_t)std::clamp(baseExp, 0, 65535); MarkDirty(); }
				if (ImGui::InputInt("Add Exp", &addExp)) { g.m_levelSetting.m_usAddExp = (uint16_t)std::clamp(addExp, 0, 65535); MarkDirty(); }
				if (ImGui::InputInt("Atk %", &atk)) { g.m_levelSetting.m_bAtk = (uint8_t)std::clamp(atk, 0, 255); MarkDirty(); }
				if (ImGui::InputInt("Health %", &hp)) { g.m_levelSetting.m_bHP = (uint8_t)std::clamp(hp, 0, 255); MarkDirty(); }
				if (ImGui::InputInt("Armor %", &armor)) { g.m_levelSetting.m_bArmor = (uint8_t)std::clamp(armor, 0, 255); MarkDirty(); }
				if (ImGui::InputInt("Dmg To Exp Rate %", &dmgExp)) { g.m_levelSetting.m_bHitExpGainPercentage = (uint8_t)std::clamp(dmgExp, 0, 255); MarkDirty(); }
				if (ImGui::Checkbox("Upgrade Restore", &g.m_levelSetting.m_bRestoreStatusOnUpgrade)) MarkDirty();
				if (ImGui::Checkbox("Death Clear", &g.m_levelSetting.m_bClearOnDeaths)) MarkDirty();
				ImGui::Unindent();
			}

			ImGui::Separator();
			if (ImGui::Checkbox("Use Difficulty System", &g.m_bUseDiff)) MarkDirty();
			if (g.m_bUseDiff)
			{
				ImGui::Indent();
				int easy = g.m_diffSetting.m_usEasy;
				int norm = g.m_diffSetting.m_usNormal;
				int hard = g.m_diffSetting.m_usHard;
				int hell = g.m_diffSetting.m_usHell;
				int inf = g.m_diffSetting.m_usInferno;
				if (ImGui::InputInt("Easy", &easy)) { g.m_diffSetting.m_usEasy = (uint16_t)std::clamp(easy, 0, 65535); MarkDirty(); }
				if (ImGui::InputInt("Normal", &norm)) { g.m_diffSetting.m_usNormal = (uint16_t)std::clamp(norm, 0, 65535); MarkDirty(); }
				if (ImGui::InputInt("Hard", &hard)) { g.m_diffSetting.m_usHard = (uint16_t)std::clamp(hard, 0, 65535); MarkDirty(); }
				if (ImGui::InputInt("Hell", &hell)) { g.m_diffSetting.m_usHell = (uint16_t)std::clamp(hell, 0, 65535); MarkDirty(); }
				if (ImGui::InputInt("Inferno", &inf)) { g.m_diffSetting.m_usInferno = (uint16_t)std::clamp(inf, 0, 65535); MarkDirty(); }
				ImGui::Unindent();
			}
		}

		if (ImGui::CollapsingHeader("Zombie Shelter Settings & Monster Table"))
		{
			if (ImGui::InputInt("Max Play Date", &g.m_iMaxPlayDate)) MarkDirty();
			if (ImGui::InputInt("Max Shelter Level", &g.m_iMaxLevel)) MarkDirty();
			if (ImGui::InputInt("Max Shelter Tier", &g.m_iMaxShelterTier)) MarkDirty();
			if (ImGui::Checkbox("Shelter Last Day Win", &g.m_bShelterLastDayWin)) MarkDirty();
			if (ImGui::InputInt("Shelter Build Range", &g.m_iShelterBuildRange)) MarkDirty();

			ImGui::Spacing();
			ImGui::Text("Shelter Monster Info (50 Slots):");
			ImGuiTableFlags tflags = ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg |
				ImGuiTableFlags_ScrollX | ImGuiTableFlags_ScrollY | ImGuiTableFlags_Resizable;
			if (ImGui::BeginTable("ShelterMonsters", 14, tflags, ImVec2(0, 360)))
			{
				ImGui::TableSetupScrollFreeze(1, 1);
				const char* cols[] = { "#", "Name", "Id", "EntityType", "Health", "Speed", "UNK", "Armor", "Attack", "Coin", "Money", "Wood", "Steel", "ATKOrder" };
				for (int c = 0; c < 14; ++c)
					ImGui::TableSetupColumn(cols[c], ImGuiTableColumnFlags_WidthFixed, c == 1 ? 160.0f : (c == 0 ? 30.0f : 75.0f));
				ImGui::TableHeadersRow();

				for (int i = 0; i < ZBST_MAXMONSTERS; ++i)
				{
					auto& m = g.m_ZBShelterInfo[i];
					ImGui::PushID(i);
					ImGui::TableNextRow();

					ImGui::TableNextColumn();
					ImGui::Text("%d", i);

					ImGui::TableNextColumn();
					size_t wlen = wcsnlen(m.m_wszName, 15);
					std::string nameUtf8 = WideToUtf8(std::wstring(m.m_wszName, wlen));
					ImGui::SetNextItemWidth(-1);
					if (ImGui::InputText("##name", &nameUtf8))
					{
						std::wstring w = Utf8ToWide(nameUtf8);
						std::memset(m.m_wszName, 0, sizeof(m.m_wszName));
						size_t copyLen = std::min<size_t>(w.size(), 14);
						std::memcpy(m.m_wszName, w.data(), copyLen * sizeof(wchar_t));
						MarkDirty();
					}

					auto editU16 = [&](const char* id, uint16_t& v) {
						ImGui::TableNextColumn();
						int tmp = v;
						ImGui::SetNextItemWidth(-1);
						if (ImGui::InputInt(id, &tmp, 0)) { v = (uint16_t)std::clamp(tmp, 0, 65535); MarkDirty(); }
					};
					auto editU32 = [&](const char* id, uint32_t& v) {
						ImGui::TableNextColumn();
						int tmp = (int)v;
						ImGui::SetNextItemWidth(-1);
						if (ImGui::InputInt(id, &tmp, 0)) { v = (uint32_t)std::max(0, tmp); MarkDirty(); }
					};

					editU16("##id", m.m_usIdx);
					editU32("##etype", m.m_iEntityType);
					editU32("##hp", m.m_iHealth);
					editU16("##spd", m.m_usSpeed);
					editU16("##unk", m.m_usGap);
					editU32("##arm", m.m_usArmor);
					editU16("##atk", m.m_usAttack);
					editU16("##coin", m.m_usCoin);
					editU16("##mon", m.m_usMoney);
					editU16("##wood", m.m_usWood);
					editU16("##stl", m.m_usSteel);

					ImGui::TableNextColumn();
					int order = (m.m_usPreference == 0) ? 0 : 1;
					const char* orders[] = { "Player", "Structure" };
					ImGui::SetNextItemWidth(-1);
					if (ImGui::Combo("##ord", &order, orders, 2))
					{
						m.m_usPreference = (uint16_t)order;
						MarkDirty();
					}

					ImGui::PopID();
				}
				ImGui::EndTable();
			}
		}
	}
	ImGui::EndChild();
}
