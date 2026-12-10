#include "App.h"
#include "imgui.h"

void AppState::RenderRawSectionsPanel()
{
	ImGui::Text("Sections loaded from file (%zu):", world.m_sectionSummaries.size());
	ImGui::Spacing();

	if (ImGui::BeginTable("RawSections", 4, ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg | ImGuiTableFlags_Resizable))
	{
		ImGui::TableSetupColumn("Section Name");
		ImGui::TableSetupColumn("Unique Keys");
		ImGui::TableSetupColumn("Total Entries");
		ImGui::TableSetupColumn("Payload Bytes");
		ImGui::TableHeadersRow();

		for (const auto& s : world.m_sectionSummaries)
		{
			ImGui::TableNextRow();
			ImGui::TableNextColumn(); ImGui::TextUnformatted(s.name.c_str());
			ImGui::TableNextColumn(); ImGui::Text("%u", s.keyCount);
			ImGui::TableNextColumn(); ImGui::Text("%u", s.entryCount);
			ImGui::TableNextColumn(); ImGui::Text("%zu", s.totalBytes);
		}
		ImGui::EndTable();
	}

	ImGui::Spacing();
	ImGui::Text("Preserved verbatim sections (saved unchanged): %zu", world.m_preservedSections.size());
	for (const auto& ps : world.m_preservedSections)
	{
		ImGui::BulletText("[%s] (%zu keys)", ps.name.c_str(), ps.keyOrder.size());
	}
}
