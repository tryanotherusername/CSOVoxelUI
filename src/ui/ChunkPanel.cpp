#include "App.h"
#include "core/VoxelChunk.h"
#include "core/VoxelProp.h"
#include "imgui.h"
#include <algorithm>
#include <cstdio>

static ImU32 ColorForPropId(uint16_t propId)
{
	if (propId == 0)
		return IM_COL32(28, 28, 32, 255);
	uint32_t h = (uint32_t)propId * 2654435761u;
	uint8_t r = 64 + ((h >> 16) & 0xBF);
	uint8_t g = 64 + ((h >> 8) & 0xBF);
	uint8_t b = 64 + (h & 0xBF);
	return IM_COL32(r, g, b, 255);
}

void AppState::RenderChunkPanel()
{
	// Collect non-empty chunks
	struct ChunkInfo { int arrayIdx; int cx, cy, cz; uint32_t nonAir; };
	std::vector<ChunkInfo> nonEmpty;
	nonEmpty.reserve(256);

	for (int cx = 0; cx < g_vxlMaxChunkSize.x; ++cx)
	{
		for (int cy = 0; cy < g_vxlMaxChunkSize.y; ++cy)
		{
			for (int cz = 0; cz < g_vxlMaxChunkSize.z; ++cz)
			{
				vxl3_t coords{ cx, cy, cz };
				CVoxelChunk* c = world.GetChunk(&coords);
				if (c && c->m_pRawChunkData)
				{
					nonEmpty.push_back({ cx + 24 * cy + 576 * cz, cx, cy, cz, c->CountNonAirBlocks() });
				}
			}
		}
	}

	ImGui::Columns(2, "ChunkCols", true);
	if (ImGui::GetColumnWidth() < 220.0f)
		ImGui::SetColumnWidth(0, 340.0f);

	ImGui::Text("Non-Empty Chunks: %zu / %d", nonEmpty.size(), MAXCHUNKS);
	if (ImGui::BeginTable("ChunkList", 4,
		ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg | ImGuiTableFlags_ScrollY | ImGuiTableFlags_Resizable,
		ImVec2(0, -1)))
	{
		ImGui::TableSetupScrollFreeze(0, 1);
		ImGui::TableSetupColumn("Chunk (X,Y,Z)");
		ImGui::TableSetupColumn("Blocks");
		ImGui::TableSetupColumn("Type");
		ImGui::TableSetupColumn("CompSize");
		ImGui::TableHeadersRow();

		for (int i = 0; i < (int)nonEmpty.size(); ++i)
		{
			const auto& ci = nonEmpty[i];
			CVoxelChunk* c = &world.m_pArrayChunks[ci.arrayIdx];
			char label[32];
			snprintf(label, sizeof(label), "(%d, %d, %d)", ci.cx, ci.cy, ci.cz);

			ImGui::PushID(i);
			ImGui::TableNextRow();
			ImGui::TableNextColumn();
			if (ImGui::Selectable(label, selectedChunkIdx == i, ImGuiSelectableFlags_SpanAllColumns))
				selectedChunkIdx = i;

			ImGui::TableNextColumn(); ImGui::Text("%u", ci.nonAir);
			ImGui::TableNextColumn();
			if (c->m_bDirty)
				ImGui::TextUnformatted("Dirty");
			else if (c->m_pChunkMetadataData)
				ImGui::Text("%u", c->m_pChunkMetadataData->compressionType);
			else
				ImGui::TextUnformatted("-");
			ImGui::TableNextColumn();
			ImGui::Text("%u", c->m_pChunkMetadataData ? c->m_pChunkMetadataData->m_usMetadataSize : 0);
			ImGui::PopID();
		}
		ImGui::EndTable();
	}

	ImGui::NextColumn();

	if (ImGui::BeginChild("ChunkViewer", ImVec2(0, 0), false))
	{
		if (selectedChunkIdx < 0 || selectedChunkIdx >= (int)nonEmpty.size())
		{
			ImGui::TextDisabled("Select a chunk on the left to view/edit its 16x16 Z-slices.");
		}
		else
		{
			const auto& ci = nonEmpty[selectedChunkIdx];
			CVoxelChunk* c = &world.m_pArrayChunks[ci.arrayIdx];
			int localZ = std::clamp(sliceZ, 0, 15);
			ImGui::Text("Chunk (%d, %d, %d)  |  World Origin: (%d, %d, %d)",
				ci.cx, ci.cy, ci.cz,
				ci.cx * 16 + g_vxlNegativeMaxHalfCoords.x,
				ci.cy * 16 + g_vxlNegativeMaxHalfCoords.y,
				ci.cz * 16 + g_vxlNegativeMaxHalfCoords.z);
			if (ImGui::SliderInt("Local Z Slice (0..15)", &localZ, 0, 15))
				sliceZ = localZ;

			ImGui::Spacing();
			const float cellSize = 24.0f;
			ImVec2 origin = ImGui::GetCursorScreenPos();
			ImDrawList* dl = ImGui::GetWindowDrawList();

			for (int y = 0; y < 16; ++y)
			{
				for (int x = 0; x < 16; ++x)
				{
					vxl3_t local{ x, y, localZ };
					uint16_t raw = *c->ReadChunkData(&local);
					uint16_t propId = raw & VXL_PROP_BIT;
					ImVec2 p0(origin.x + x * cellSize, origin.y + (15 - y) * cellSize);
					ImVec2 p1(p0.x + cellSize - 1.0f, p0.y + cellSize - 1.0f);
					dl->AddRectFilled(p0, p1, ColorForPropId(propId));
					if (x == selectedLocalX && y == selectedLocalY)
						dl->AddRect(p0, p1, IM_COL32(255, 255, 0, 255), 0.0f, 0, 2.0f);
				}
			}

			ImGui::InvisibleButton("ChunkCanvas", ImVec2(16 * cellSize, 16 * cellSize));
			if (ImGui::IsItemHovered())
			{
				ImVec2 mp = ImGui::GetMousePos();
				int hx = std::clamp((int)((mp.x - origin.x) / cellSize), 0, 15);
				int hy = std::clamp(15 - (int)((mp.y - origin.y) / cellSize), 0, 15);
				vxl3_t hlocal{ hx, hy, localZ };
				uint16_t hraw = *c->ReadChunkData(&hlocal);
				uint16_t hpid = hraw & VXL_PROP_BIT;
				CVoxelProp* hp = CVoxelProp::GetVoxelProp(hpid);
				ImGui::SetTooltip("Local (%d,%d,%d)\nPropID: %u (%s)\nRot: %u",
					hx, hy, localZ, hpid, hp ? hp->m_strPropJsonId.c_str() : "AIR", (hraw >> 12) & 3);

				if (ImGui::IsMouseClicked(ImGuiMouseButton_Left))
				{
					selectedLocalX = hx;
					selectedLocalY = hy;
				}
			}

			ImGui::Separator();
			vxl3_t slocal{ selectedLocalX, selectedLocalY, localZ };
			uint16_t* cellPtr = c->ReadChunkData(&slocal);
			if (cellPtr)
			{
				int propId = *cellPtr & VXL_PROP_BIT;
				int rot = (*cellPtr >> 12) & 3;
				CVoxelProp* sp = CVoxelProp::GetVoxelProp((uint16_t)propId);
				ImGui::Text("Selected Voxel: Local (%d, %d, %d)  |  PropName: %s",
					selectedLocalX, selectedLocalY, localZ, sp ? sp->m_strPropJsonId.c_str() : "AIR");

				ImGui::SetNextItemWidth(120.0f);
				if (ImGui::InputInt("PropID (0..4095)", &propId))
				{
					propId = std::clamp(propId, 0, 4095);
					*cellPtr = (uint16_t)((*cellPtr & 0xF000) | (propId & VXL_PROP_BIT));
					c->MarkDirty();
					MarkDirty();
				}
				ImGui::SameLine();
				ImGui::SetNextItemWidth(120.0f);
				if (ImGui::InputInt("Rotation (0..3)", &rot))
				{
					rot = std::clamp(rot, 0, 3);
					*cellPtr = (uint16_t)((*cellPtr & 0x0FFF) | ((rot & 3) << 12));
					c->MarkDirty();
					MarkDirty();
				}
			}
		}
	}
	ImGui::EndChild();
	ImGui::Columns(1);
}
