#include "App.h"
#include "imgui.h"
#include "misc/cpp/imgui_stdlib.h"
#include <jsoncons/json.hpp>

void AppState::RenderScriptPanel()
{
	if (!world.m_ScriptData.hasScript)
	{
		ImGui::TextDisabled("This VXL file does not contain a [script] section.");
		if (ImGui::Button("Create Empty [script] Section"))
		{
			world.m_ScriptData.hasScript = true;
			world.m_ScriptData.specJson = "{}";
			selectedScriptTab = 0;
			MarkDirty();
		}
		return;
	}

	ImGui::Columns(2, "ScriptCols", true);
	if (ImGui::GetColumnWidth() < 200.0f)
		ImGui::SetColumnWidth(0, 280.0f);

	// Left Pane: Tree of spec + Game Lua + UI Lua
	if (ImGui::BeginChild("ScriptList", ImVec2(0, 0), false))
	{
		if (ImGui::Selectable("spec (project.json)", selectedScriptTab == 0))
			selectedScriptTab = 0;

		ImGui::Separator();
		ImGui::Text("Game Scripts (%zu)", world.m_ScriptData.gameScripts.size());
		ImGui::SameLine();
		if (ImGui::SmallButton("+ Add##game"))
		{
			CVoxelScriptEntry e;
			e.name = "game_" + std::to_string(world.m_ScriptData.gameScripts.size() + 1) + ".lua";
			e.content = "-- Game Lua\n";
			world.m_ScriptData.gameScripts.push_back(std::move(e));
			selectedScriptTab = 1;
			selectedScriptIdx = (int)world.m_ScriptData.gameScripts.size() - 1;
			MarkDirty();
		}
		for (int i = 0; i < (int)world.m_ScriptData.gameScripts.size(); ++i)
		{
			ImGui::PushID(1000 + i);
			bool sel = (selectedScriptTab == 1 && selectedScriptIdx == i);
			if (ImGui::Selectable(world.m_ScriptData.gameScripts[i].name.c_str(), sel))
			{
				selectedScriptTab = 1;
				selectedScriptIdx = i;
			}
			ImGui::PopID();
		}

		ImGui::Separator();
		ImGui::Text("UI Scripts (%zu)", world.m_ScriptData.uiScripts.size());
		ImGui::SameLine();
		if (ImGui::SmallButton("+ Add##ui"))
		{
			CVoxelScriptEntry e;
			e.name = "ui_" + std::to_string(world.m_ScriptData.uiScripts.size() + 1) + ".lua";
			e.content = "-- UI Lua\n";
			world.m_ScriptData.uiScripts.push_back(std::move(e));
			selectedScriptTab = 2;
			selectedScriptIdx = (int)world.m_ScriptData.uiScripts.size() - 1;
			MarkDirty();
		}
		for (int i = 0; i < (int)world.m_ScriptData.uiScripts.size(); ++i)
		{
			ImGui::PushID(2000 + i);
			bool sel = (selectedScriptTab == 2 && selectedScriptIdx == i);
			if (ImGui::Selectable(world.m_ScriptData.uiScripts[i].name.c_str(), sel))
			{
				selectedScriptTab = 2;
				selectedScriptIdx = i;
			}
			ImGui::PopID();
		}
	}
	ImGui::EndChild();

	ImGui::NextColumn();

	// Right Pane: Editor
	if (ImGui::BeginChild("ScriptEditor", ImVec2(0, 0), false))
	{
		if (selectedScriptTab == 0)
		{
			ImGui::Text("spec (project.json) - %zu bytes", world.m_ScriptData.specJson.size());
			ImGui::SameLine();
			try
			{
				auto parsed = jsoncons::json::parse(world.m_ScriptData.specJson);
				(void)parsed;
				ImGui::TextColored(ImVec4(0.4f, 1.0f, 0.4f, 1.0f), "[Valid JSON]");
			}
			catch (const std::exception& ex)
			{
				ImGui::TextColored(ImVec4(1.0f, 0.4f, 0.4f, 1.0f), "[JSON Error: %s]", ex.what());
			}

			ImVec2 avail = ImGui::GetContentRegionAvail();
			if (ImGui::InputTextMultiline("##specEdit", &world.m_ScriptData.specJson, avail, ImGuiInputTextFlags_AllowTabInput))
				MarkDirty();
		}
		else
		{
			auto& list = (selectedScriptTab == 1) ? world.m_ScriptData.gameScripts : world.m_ScriptData.uiScripts;
			if (selectedScriptIdx >= 0 && selectedScriptIdx < (int)list.size())
			{
				CVoxelScriptEntry& entry = list[selectedScriptIdx];
				ImGui::SetNextItemWidth(300.0f);
				if (ImGui::InputText("Script Name", &entry.name))
					MarkDirty();
				ImGui::SameLine();
				ImGui::Text("(%zu bytes)", entry.content.size());
				ImGui::SameLine();
				if (ImGui::Button("Delete Script"))
				{
					list.erase(list.begin() + selectedScriptIdx);
					if (selectedScriptIdx >= (int)list.size())
						selectedScriptIdx = (int)list.size() - 1;
					MarkDirty();
				}
				else
				{
					ImVec2 avail = ImGui::GetContentRegionAvail();
					if (ImGui::InputTextMultiline("##luaEdit", &entry.content, avail, ImGuiInputTextFlags_AllowTabInput))
						MarkDirty();
				}
			}
			else
			{
				ImGui::TextDisabled("Select a script on the left.");
			}
		}
	}
	ImGui::EndChild();
	ImGui::Columns(1);
}
