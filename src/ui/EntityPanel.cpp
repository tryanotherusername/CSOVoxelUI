#include "App.h"
#include "ui/EntityFieldEditor.h"
#include "core/VoxelProp.h"
#include "core/VoxelChunk.h"
#include "imgui.h"
#include "misc/cpp/imgui_stdlib.h"
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstring>

static bool ContainsCaseInsensitive(const std::string& haystack, const char* needle)
{
	if (!needle || !*needle) return true;
	std::string n(needle);
	std::transform(n.begin(), n.end(), n.begin(), [](unsigned char c) { return (char)std::tolower(c); });
	std::string h = haystack;
	std::transform(h.begin(), h.end(), h.begin(), [](unsigned char c) { return (char)std::tolower(c); });
	return h.find(n) != std::string::npos;
}

static int FindEntityByEncodedCoord(const std::vector<CVoxelEntity*>& entities, uint32_t encoded)
{
	for (size_t i = 0; i < entities.size(); ++i)
	{
		if (EncodeCoords(&entities[i]->m_vxlCoords) == encoded)
			return (int)i;
	}
	return -1;
}

void AppState::RenderEntityPanel()
{
	ImGui::Columns(2, "EntityCols", true);
	if (ImGui::GetColumnWidth() < 260.0f)
		ImGui::SetColumnWidth(0, 420.0f);

	ImGui::SetNextItemWidth(-1);
	ImGui::InputTextWithHint("##entFilter", "Filter by PropID, PropName, EntityType, or X,Y,Z...", entityFilter, sizeof(entityFilter));

	if (ImGui::BeginTable("EntityList", 5,
		ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg | ImGuiTableFlags_ScrollY | ImGuiTableFlags_Resizable,
		ImVec2(0, -1)))
	{
		ImGui::TableSetupScrollFreeze(0, 1);
		ImGui::TableSetupColumn("#", ImGuiTableColumnFlags_WidthFixed, 38.0f);
		ImGui::TableSetupColumn("PropID", ImGuiTableColumnFlags_WidthFixed, 55.0f);
		ImGui::TableSetupColumn("PropName");
		ImGui::TableSetupColumn("EntityType");
		ImGui::TableSetupColumn("WorldCoords", ImGuiTableColumnFlags_WidthFixed, 100.0f);
		ImGui::TableHeadersRow();

		for (int i = 0; i < (int)world.m_vecEntities.size(); ++i)
		{
			CVoxelEntity* e = world.m_vecEntities[i];
			CVoxelProp* p = e->m_pProp;
			int wx = e->m_vxlCoords.x + g_vxlNegativeMaxHalfCoords.x;
			int wy = e->m_vxlCoords.y + g_vxlNegativeMaxHalfCoords.y;
			int wz = e->m_vxlCoords.z + g_vxlNegativeMaxHalfCoords.z;

			char coordBuf[48];
			snprintf(coordBuf, sizeof(coordBuf), "%d, %d, %d", wx, wy, wz);
			const char* typeName = p ? CVoxelProp::GetEntityTypeName(p->m_iEntityType) : "NONE";
			std::string propName = p ? p->m_strPropJsonId : "";
			std::string idStr = p ? std::to_string(p->m_usPropIDx) : "0";

			if (entityFilter[0])
			{
				if (!ContainsCaseInsensitive(propName, entityFilter) &&
					!ContainsCaseInsensitive(typeName, entityFilter) &&
					!ContainsCaseInsensitive(idStr, entityFilter) &&
					!ContainsCaseInsensitive(coordBuf, entityFilter))
					continue;
			}

			ImGui::PushID(i);
			ImGui::TableNextRow();
			ImGui::TableNextColumn();
			bool selected = (selectedEntityIdx == i);
			char idxLabel[16];
			snprintf(idxLabel, sizeof(idxLabel), "%d", i);
			if (ImGui::Selectable(idxLabel, selected, ImGuiSelectableFlags_SpanAllColumns))
				selectedEntityIdx = i;

			ImGui::TableNextColumn(); ImGui::TextUnformatted(idStr.c_str());
			ImGui::TableNextColumn(); ImGui::TextUnformatted(propName.c_str());
			ImGui::TableNextColumn(); ImGui::TextUnformatted(typeName);
			ImGui::TableNextColumn(); ImGui::TextUnformatted(coordBuf);
			ImGui::PopID();
		}
		ImGui::EndTable();
	}

	ImGui::NextColumn();

	if (ImGui::BeginChild("EntityInspector", ImVec2(0, 0), false))
	{
		if (selectedEntityIdx < 0 || selectedEntityIdx >= (int)world.m_vecEntities.size())
		{
			ImGui::TextDisabled("Select an entity from the list to inspect or edit.");
		}
		else
		{
			CVoxelEntity* e = world.m_vecEntities[selectedEntityIdx];
			CVoxelProp* p = e->m_pProp;
			const CVoxelEntitySerialization* ser = p
				? CVoxelEntity::GetSerialization(static_cast<uint32_t>(p->m_iEntityType))
				: nullptr;

			int wx = e->m_vxlCoords.x + g_vxlNegativeMaxHalfCoords.x;
			int wy = e->m_vxlCoords.y + g_vxlNegativeMaxHalfCoords.y;
			int wz = e->m_vxlCoords.z + g_vxlNegativeMaxHalfCoords.z;

			ImGui::Text("PropID: %u  |  PropName: %s", p ? p->m_usPropIDx : 0, p ? p->m_strPropJsonId.c_str() : "");
			ImGui::Text("EntityType: %s (%d)  |  Class: %s",
				p ? CVoxelProp::GetEntityTypeName(p->m_iEntityType) : "NONE",
				p ? (int)p->m_iEntityType : 0,
				ser ? ser->className.c_str() : "Unknown");
			ImGui::Text("WorldCoords: (%d, %d, %d)  |  VoxelCoords: (%d, %d, %d)", wx, wy, wz, e->m_vxlCoords.x, e->m_vxlCoords.y, e->m_vxlCoords.z);
			if (p)
				ImGui::Text("Size: %d x %d x %d  |  Version: %u  |  MaxSend: %u  MaxRecv: %u",
					p->m_iWidth, p->m_iDepth, p->m_iHeight,
					e->m_uVersion,
					ser ? ser->maxSend : 0,
					ser ? ser->maxReceive : 0);

			int rot = e->GetRotation();
			const char* rotNames[] = { "North (0)", "South (1)", "West (2)", "East (3)" };
			if (ImGui::Combo("Rotation", &rot, rotNames, 4))
			{
				uint16_t cur = world.GetVoxelBlock(e->m_vxlCoords);
				uint16_t next = (cur & 0x0FFF) | (uint16_t)((rot & 3) << 12);
				world.SetVoxelBlock(e->m_vxlCoords, next);
				MarkDirty();
			}

			ImGui::Separator();
			if (ImGui::CollapsingHeader("Signal Links (Send / Receive)", ImGuiTreeNodeFlags_DefaultOpen))
			{
				ImGui::Text("SendCoords (World Coordinates):");
				for (int s = 0; s < 5; ++s)
				{
					ImGui::PushID(100 + s);
					vxl3_t sc{};
					bool active = (e->m_iEncodedCoordsSend[s] != 0);
					int sw[3] = { 0, 0, 0 };
					if (active)
					{
						DecodeCoords(e->m_iEncodedCoordsSend[s], &sc);
						sw[0] = sc.x + g_vxlNegativeMaxHalfCoords.x;
						sw[1] = sc.y + g_vxlNegativeMaxHalfCoords.y;
						sw[2] = sc.z + g_vxlNegativeMaxHalfCoords.z;
					}
					ImGui::Text("Send[%d]:", s);
					ImGui::SameLine();
					ImGui::SetNextItemWidth(200.0f);
					if (ImGui::InputInt3("##sc", sw))
					{
						vxl3_t vc{
							std::clamp(sw[0] - g_vxlNegativeMaxHalfCoords.x, 0, g_vxlMaxWorldBlocks.x - 1),
							std::clamp(sw[1] - g_vxlNegativeMaxHalfCoords.y, 0, g_vxlMaxWorldBlocks.y - 1),
							std::clamp(sw[2] - g_vxlNegativeMaxHalfCoords.z, 0, g_vxlMaxWorldBlocks.z - 1)
						};
						e->m_iEncodedCoordsSend[s] = (int32_t)EncodeCoords(&vc);
						world.RebuildEntityLinks();
						MarkDirty();
					}
					ImGui::SameLine();
					if (ImGui::Button("Clear"))
					{
						e->m_iEncodedCoordsSend[s] = 0;
						world.RebuildEntityLinks();
						MarkDirty();
					}
					if (active)
					{
						int targetIdx = FindEntityByEncodedCoord(world.m_vecEntities, (uint32_t)e->m_iEncodedCoordsSend[s]);
						if (targetIdx >= 0)
						{
							ImGui::SameLine();
							if (ImGui::Button("Jump"))
								selectedEntityIdx = targetIdx;
						}
					}
					ImGui::PopID();
				}

				ImGui::Spacing();
				ImGui::Text("ReceiveCoords (Incoming Links):");
				bool anyRecv = false;
				for (int r = 0; r < 5; ++r)
				{
					if (e->m_iEncodedCoordsReceive[r] == 0) continue;
					anyRecv = true;
					vxl3_t rc{};
					DecodeCoords(e->m_iEncodedCoordsReceive[r], &rc);
					int rw[3] = {
						rc.x + g_vxlNegativeMaxHalfCoords.x,
						rc.y + g_vxlNegativeMaxHalfCoords.y,
						rc.z + g_vxlNegativeMaxHalfCoords.z
					};
					ImGui::PushID(200 + r);
					ImGui::BulletText("Recv[%d]: (%d, %d, %d)", r, rw[0], rw[1], rw[2]);
					int srcIdx = FindEntityByEncodedCoord(world.m_vecEntities, (uint32_t)e->m_iEncodedCoordsReceive[r]);
					if (srcIdx >= 0)
					{
						ImGui::SameLine();
						if (ImGui::Button("Jump"))
							selectedEntityIdx = srcIdx;
					}
					ImGui::PopID();
				}
				if (!anyRecv)
					ImGui::TextDisabled("  (None)");
			}

			ImGui::Separator();
			if (ImGui::CollapsingHeader("Contents (Entity Extra Properties)", ImGuiTreeNodeFlags_DefaultOpen))
			{
				RenderEntityExtraFieldsEditor(e, ser, entityFieldTypeOverrides, [this]() { MarkDirty(); });
			}
		}
	}
	ImGui::EndChild();
	ImGui::Columns(1);
}
