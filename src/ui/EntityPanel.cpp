#include "App.h"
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

static std::string FormatFlagBadges(uint32_t flag)
{
	std::string s;
	if (flag & 1) s += "Save";
	if (flag & 2) s += (s.empty() ? "Net" : "|Net");
	if (flag & 8) s += (s.empty() ? "UI" : "|UI");
	if (flag & 16) s += (s.empty() ? "TextBar" : "|TextBar");
	if (s.empty()) s = "0";
	return s;
}

static void RenderHexEditor(const char* id, std::vector<uint8_t>& buf, AppState& app)
{
	if (buf.empty())
	{
		ImGui::TextDisabled("(empty)");
		return;
	}
	ImGui::PushID(id);
	const size_t cols = 16;
	const size_t rows = (buf.size() + cols - 1) / cols;
	float height = std::min<float>(220.0f, (float)rows * 24.0f + 8.0f);
	if (ImGui::BeginChild("##hexScroll", ImVec2(0, height), true, ImGuiWindowFlags_HorizontalScrollbar))
	{
		for (size_t r = 0; r < rows; ++r)
		{
			size_t base = r * cols;
			ImGui::Text("%04zX:", base);
			for (size_t c = 0; c < cols; ++c)
			{
				size_t idx = base + c;
				ImGui::SameLine();
				if (idx < buf.size())
				{
					char hex[4];
					snprintf(hex, sizeof(hex), "%02X", buf[idx]);
					ImGui::PushID((int)idx);
					ImGui::SetNextItemWidth(22.0f);
					if (ImGui::InputText("##b", hex, sizeof(hex),
						ImGuiInputTextFlags_CharsHexadecimal | ImGuiInputTextFlags_CharsUppercase | ImGuiInputTextFlags_EnterReturnsTrue))
					{
						unsigned int parsed = 0;
						if (sscanf_s(hex, "%x", &parsed) == 1)
						{
							buf[idx] = static_cast<uint8_t>(parsed & 0xFF);
							app.MarkDirty();
						}
					}
					ImGui::PopID();
				}
				else
				{
					ImGui::Dummy(ImVec2(22.0f, 0.0f));
				}
			}
			ImGui::SameLine();
			std::string ascii;
			ascii.reserve(cols);
			for (size_t c = 0; c < cols && (base + c) < buf.size(); ++c)
			{
				uint8_t ch = buf[base + c];
				ascii.push_back((ch >= 32 && ch < 127) ? (char)ch : '.');
			}
			ImGui::TextDisabled(" %s", ascii.c_str());
		}
	}
	ImGui::EndChild();
	ImGui::PopID();
}

enum class EntityFieldViewType : int
{
	Bool = 0,
	Int8,
	UInt8,
	Int16,
	UInt16,
	Int32,
	UInt32,
	Float32,
	Int64,
	UInt64,
	Float64,
	ColorRGB,
	ColorRGBA,
	Vec3Float,
	TextBars,
	StringUtf8,
	StringUtf16,
	Hex,
	Count
};

static const char* GetFieldViewTypeName(EntityFieldViewType type)
{
	switch (type)
	{
	case EntityFieldViewType::Bool:        return "bool";
	case EntityFieldViewType::Int8:        return "i8";
	case EntityFieldViewType::UInt8:       return "u8";
	case EntityFieldViewType::Int16:       return "i16";
	case EntityFieldViewType::UInt16:      return "u16";
	case EntityFieldViewType::Int32:       return "i32";
	case EntityFieldViewType::UInt32:      return "u32";
	case EntityFieldViewType::Float32:     return "f32";
	case EntityFieldViewType::Int64:       return "i64";
	case EntityFieldViewType::UInt64:      return "u64";
	case EntityFieldViewType::Float64:     return "f64";
	case EntityFieldViewType::ColorRGB:    return "RGB (3B)";
	case EntityFieldViewType::ColorRGBA:   return "RGBA (4B)";
	case EntityFieldViewType::Vec3Float:   return "Vec3 (3x f32)";
	case EntityFieldViewType::TextBars:    return "TextBars (UTF-16)";
	case EntityFieldViewType::StringUtf8:  return "String (UTF-8)";
	case EntityFieldViewType::StringUtf16: return "WString (UTF-16)";
	case EntityFieldViewType::Hex:         return "Hex Bytes";
	default:                               return "Unknown";
	}
}

static bool HasSubTextBars(const CVoxelEntitySerialization* ser, const VoxelEntityFieldInfo& info, size_t bufSize)
{
	if (!ser) return false;
	for (const auto& sub : ser->m_vecAllExtra)
	{
		if (sub.flag == 16 && sub.offset >= info.offset &&
			(sub.offset - info.offset) + sub.size <= bufSize)
		{
			return true;
		}
	}
	return false;
}

static bool IsViewTypeCompatible(EntityFieldViewType type, size_t bufSize, bool hasSubBars)
{
	switch (type)
	{
	case EntityFieldViewType::Hex:
	case EntityFieldViewType::Bool:
	case EntityFieldViewType::Int8:
	case EntityFieldViewType::UInt8:
		return bufSize >= 1;
	case EntityFieldViewType::Int16:
	case EntityFieldViewType::UInt16:
	case EntityFieldViewType::StringUtf8:
	case EntityFieldViewType::StringUtf16:
		return bufSize >= 2;
	case EntityFieldViewType::ColorRGB:
		return bufSize >= 3;
	case EntityFieldViewType::Int32:
	case EntityFieldViewType::UInt32:
	case EntityFieldViewType::Float32:
	case EntityFieldViewType::ColorRGBA:
		return bufSize >= 4;
	case EntityFieldViewType::Int64:
	case EntityFieldViewType::UInt64:
	case EntityFieldViewType::Float64:
		return bufSize >= 8;
	case EntityFieldViewType::Vec3Float:
		return bufSize >= 12;
	case EntityFieldViewType::TextBars:
		return hasSubBars && bufSize > 4;
	default:
		return false;
	}
}

static EntityFieldViewType GetDefaultFieldViewType(const VoxelEntityFieldInfo& info, bool hasSubBars, size_t bufSize)
{
	if (bufSize == 0) return EntityFieldViewType::Hex;
	if (hasSubBars && bufSize > 4) return EntityFieldViewType::TextBars;
	if (info.typeHint == "bool") return EntityFieldViewType::Bool;
	if (info.typeHint == "f32" && bufSize >= 4) return EntityFieldViewType::Float32;
	if (info.typeHint == "i32" && bufSize >= 4) return EntityFieldViewType::Int32;
	if (info.typeHint == "u16" && bufSize >= 2) return EntityFieldViewType::UInt16;
	if (info.typeHint == "u8") return EntityFieldViewType::UInt8;
	if (info.typeHint == "wstr" && bufSize >= 2) return EntityFieldViewType::StringUtf16;
	if (info.flag == 1) return EntityFieldViewType::Bool;
	if (bufSize == 1) return EntityFieldViewType::UInt8;
	if (bufSize == 2) return EntityFieldViewType::UInt16;
	if (bufSize == 4) return EntityFieldViewType::Int32;
	return EntityFieldViewType::Hex;
}

template<typename T>
static void RenderScalarFieldEditor(std::vector<uint8_t>& buf, ImGuiDataType dataType, T step, T stepFast, const char* fmt, AppState& app)
{
	const size_t count = buf.size() / sizeof(T);
	const size_t rem = buf.size() % sizeof(T);
	if (count == 1)
	{
		T val{};
		std::memcpy(&val, buf.data(), sizeof(T));
		ImGui::SetNextItemWidth(200.0f);
		if (ImGui::InputScalar("Value##s", dataType, &val, &step, &stepFast, fmt))
		{
			std::memcpy(buf.data(), &val, sizeof(T));
			app.MarkDirty();
		}
		if constexpr (sizeof(T) == 1)
		{
			uint8_t raw = buf[0];
			ImGui::SameLine();
			ImGui::TextDisabled("(0x%02X)", raw);
		}
		else if constexpr (sizeof(T) == 2)
		{
			uint16_t raw = 0;
			std::memcpy(&raw, buf.data(), 2);
			ImGui::SameLine();
			ImGui::TextDisabled("(0x%04X)", raw);
		}
		else if constexpr (sizeof(T) == 4)
		{
			uint32_t raw = 0;
			std::memcpy(&raw, buf.data(), 4);
			ImGui::SameLine();
			ImGui::TextDisabled("(0x%08X)", raw);
		}
		else if constexpr (sizeof(T) == 8)
		{
			uint64_t raw = 0;
			std::memcpy(&raw, buf.data(), 8);
			ImGui::SameLine();
			ImGui::TextDisabled("(0x%016llX)", static_cast<unsigned long long>(raw));
		}
	}
	else if (count > 1)
	{
		bool scroll = (count > 16);
		if (scroll)
			ImGui::BeginChild("##arrScroll", ImVec2(0, 180.0f), true);
		for (size_t i = 0; i < count; ++i)
		{
			ImGui::PushID((int)i);
			T val{};
			std::memcpy(&val, buf.data() + i * sizeof(T), sizeof(T));
			char lbl[32];
			snprintf(lbl, sizeof(lbl), "[%zu]", i);
			ImGui::SetNextItemWidth(160.0f);
			if (ImGui::InputScalar(lbl, dataType, &val, &step, &stepFast, fmt))
			{
				std::memcpy(buf.data() + i * sizeof(T), &val, sizeof(T));
				app.MarkDirty();
			}
			ImGui::PopID();
		}
		if (scroll)
			ImGui::EndChild();
	}
	if (rem > 0)
		ImGui::TextDisabled("(+%zu trailing byte(s); switch to Hex to edit)", rem);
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
				if (!e->m_bParsedSchema || !ser)
				{
					ImGui::TextColored(ImVec4(1.0f, 0.8f, 0.3f, 1.0f),
						"Raw Payload (%zu bytes) [file version=%u, schema=%s]:",
						e->m_rawPayload.size(), e->m_uVersion,
						ser ? std::to_string(ser->value).c_str() : "none");
					RenderHexEditor("rawPayloadHex", e->m_rawPayload, *this);
				}
				else
				{
					uint32_t entityTypeId = p ? static_cast<uint32_t>(p->m_iEntityType) : 0;
					bool anyOverride = false;
					for (const auto& kv : entityFieldTypeOverrides)
					{
						if ((kv.first >> 32) == entityTypeId)
						{
							anyOverride = true;
							break;
						}
					}

					ImGui::Text("Persisted Fields: %zu", e->m_vecExtraReads.size());
					if (anyOverride)
					{
						ImGui::SameLine();
						if (ImGui::SmallButton("Reset Types"))
						{
							for (auto it = entityFieldTypeOverrides.begin(); it != entityFieldTypeOverrides.end();)
							{
								if ((it->first >> 32) == entityTypeId)
									it = entityFieldTypeOverrides.erase(it);
								else
									++it;
							}
						}
					}

					for (size_t z = 0; z < ser->m_vecPersistExtra.size() && z < e->m_vecExtraReads.size(); ++z)
					{
						const auto& info = ser->m_vecPersistExtra[z];
						auto& buf = e->m_vecExtraReads[z];
						ImGui::PushID(1000 + (int)z);

						std::string badge = FormatFlagBadges(info.flag);
						const char* tlabel = info.typeHint.empty() ? "raw" : info.typeHint.c_str();
						ImGui::TextDisabled("Field #%zu [off=0x%X, size=%u, %s, hint=%s]", z, info.offset, info.size, badge.c_str(), tlabel);

						bool hasSubBars = HasSubTextBars(ser, info, buf.size());
						EntityFieldViewType defaultType = GetDefaultFieldViewType(info, hasSubBars, buf.size());
						uint64_t overrideKey = ((uint64_t)entityTypeId << 32) | (uint64_t)z;
						EntityFieldViewType curType = defaultType;
						auto ovIt = entityFieldTypeOverrides.find(overrideKey);
						if (ovIt != entityFieldTypeOverrides.end())
						{
							EntityFieldViewType ovType = static_cast<EntityFieldViewType>(ovIt->second);
							if (IsViewTypeCompatible(ovType, buf.size(), hasSubBars))
								curType = ovType;
						}

						if (!buf.empty())
						{
							ImGui::SameLine();
							ImGui::SetNextItemWidth(145.0f);
							if (ImGui::BeginCombo("##dtype", GetFieldViewTypeName(curType)))
							{
								for (int t = 0; t < (int)EntityFieldViewType::Count; ++t)
								{
									EntityFieldViewType cand = static_cast<EntityFieldViewType>(t);
									if (!IsViewTypeCompatible(cand, buf.size(), hasSubBars))
										continue;
									bool isSelected = (cand == curType);
									if (ImGui::Selectable(GetFieldViewTypeName(cand), isSelected))
									{
										if (cand == defaultType)
											entityFieldTypeOverrides.erase(overrideKey);
										else
											entityFieldTypeOverrides[overrideKey] = (int)cand;
										curType = cand;
									}
									if (isSelected)
										ImGui::SetItemDefaultFocus();
								}
								ImGui::EndCombo();
							}
							if (curType != defaultType)
							{
								ImGui::SameLine();
								if (ImGui::SmallButton("Reset"))
								{
									entityFieldTypeOverrides.erase(overrideKey);
									curType = defaultType;
								}
							}
						}

						if (buf.empty())
						{
							ImGui::TextDisabled("(empty)");
						}
						else
						{
							switch (curType)
							{
							case EntityFieldViewType::Bool:
								if (buf.size() == 1)
								{
									bool b = buf[0] != 0;
									if (ImGui::Checkbox("Enabled", &b))
									{
										buf[0] = b ? 1 : 0;
										MarkDirty();
									}
								}
								else
								{
									bool scroll = (buf.size() > 32);
									if (scroll)
										ImGui::BeginChild("##boolArr", ImVec2(0, 160.0f), true);
									for (size_t i = 0; i < buf.size(); ++i)
									{
										if (i > 0 && (i % 4) != 0)
											ImGui::SameLine();
										ImGui::PushID((int)i);
										bool b = buf[i] != 0;
										char lbl[24];
										snprintf(lbl, sizeof(lbl), "[%zu]", i);
										if (ImGui::Checkbox(lbl, &b))
										{
											buf[i] = b ? 1 : 0;
											MarkDirty();
										}
										ImGui::PopID();
									}
									if (scroll)
										ImGui::EndChild();
								}
								break;

							case EntityFieldViewType::Int8:
								RenderScalarFieldEditor<int8_t>(buf, ImGuiDataType_S8, (int8_t)1, (int8_t)10, nullptr, *this);
								break;
							case EntityFieldViewType::UInt8:
								RenderScalarFieldEditor<uint8_t>(buf, ImGuiDataType_U8, (uint8_t)1, (uint8_t)10, nullptr, *this);
								break;
							case EntityFieldViewType::Int16:
								RenderScalarFieldEditor<int16_t>(buf, ImGuiDataType_S16, (int16_t)1, (int16_t)10, nullptr, *this);
								break;
							case EntityFieldViewType::UInt16:
								RenderScalarFieldEditor<uint16_t>(buf, ImGuiDataType_U16, (uint16_t)1, (uint16_t)10, nullptr, *this);
								break;
							case EntityFieldViewType::Int32:
								RenderScalarFieldEditor<int32_t>(buf, ImGuiDataType_S32, (int32_t)1, (int32_t)10, nullptr, *this);
								break;
							case EntityFieldViewType::UInt32:
								RenderScalarFieldEditor<uint32_t>(buf, ImGuiDataType_U32, (uint32_t)1, (uint32_t)10, nullptr, *this);
								break;
							case EntityFieldViewType::Float32:
								RenderScalarFieldEditor<float>(buf, ImGuiDataType_Float, 0.1f, 1.0f, "%.4f", *this);
								break;
							case EntityFieldViewType::Int64:
								RenderScalarFieldEditor<int64_t>(buf, ImGuiDataType_S64, (int64_t)1, (int64_t)10, nullptr, *this);
								break;
							case EntityFieldViewType::UInt64:
								RenderScalarFieldEditor<uint64_t>(buf, ImGuiDataType_U64, (uint64_t)1, (uint64_t)10, nullptr, *this);
								break;
							case EntityFieldViewType::Float64:
								RenderScalarFieldEditor<double>(buf, ImGuiDataType_Double, 0.1, 1.0, "%.4f", *this);
								break;

							case EntityFieldViewType::ColorRGB:
							{
								float col[3] = { buf[0] / 255.0f, buf[1] / 255.0f, buf[2] / 255.0f };
								if (ImGui::ColorEdit3("Color (RGB)", col))
								{
									for (int c = 0; c < 3; ++c)
										buf[c] = static_cast<uint8_t>(std::clamp((int)std::lround(col[c] * 255.0f), 0, 255));
									MarkDirty();
								}
								if (buf.size() > 3)
									ImGui::TextDisabled("(+%zu trailing byte(s); switch to Hex to edit)", buf.size() - 3);
								break;
							}

							case EntityFieldViewType::ColorRGBA:
							{
								float col[4] = { buf[0] / 255.0f, buf[1] / 255.0f, buf[2] / 255.0f, buf[3] / 255.0f };
								if (ImGui::ColorEdit4("Color (RGBA)", col))
								{
									for (int c = 0; c < 4; ++c)
										buf[c] = static_cast<uint8_t>(std::clamp((int)std::lround(col[c] * 255.0f), 0, 255));
									MarkDirty();
								}
								if (buf.size() > 4)
									ImGui::TextDisabled("(+%zu trailing byte(s); switch to Hex to edit)", buf.size() - 4);
								break;
							}

							case EntityFieldViewType::Vec3Float:
							{
								float v[3]{};
								std::memcpy(v, buf.data(), 12);
								if (ImGui::InputFloat3("Vec3", v))
								{
									std::memcpy(buf.data(), v, 12);
									MarkDirty();
								}
								if (buf.size() > 12)
									ImGui::TextDisabled("(+%zu trailing byte(s); switch to Hex to edit)", buf.size() - 12);
								break;
							}

							case EntityFieldViewType::TextBars:
								for (size_t k = 0; k < ser->m_vecAllExtra.size(); ++k)
								{
									const auto& sub = ser->m_vecAllExtra[k];
									if (sub.flag == 16 && sub.offset >= info.offset &&
										(sub.offset - info.offset) + sub.size <= buf.size())
									{
										ImGui::PushID((int)k);
										size_t rel = sub.offset - info.offset;
										size_t maxWChars = sub.size / sizeof(wchar_t);
										std::wstring w(reinterpret_cast<const wchar_t*>(buf.data() + rel),
											wcsnlen(reinterpret_cast<const wchar_t*>(buf.data() + rel), maxWChars));
										std::string utf8 = WideToUtf8(w);
										char lbl[32];
										snprintf(lbl, sizeof(lbl), "TextBar #%zu", k);
										if (ImGui::InputText(lbl, &utf8))
										{
											std::wstring nw = Utf8ToWide(utf8);
											std::memset(buf.data() + rel, 0, sub.size);
											size_t copyW = std::min<size_t>(nw.size(), maxWChars > 0 ? maxWChars - 1 : 0);
											if (copyW > 0)
												std::memcpy(buf.data() + rel, nw.data(), copyW * sizeof(wchar_t));
											MarkDirty();
										}
										ImGui::PopID();
									}
								}
								break;

							case EntityFieldViewType::StringUtf8:
							{
								std::string str(reinterpret_cast<const char*>(buf.data()),
									strnlen(reinterpret_cast<const char*>(buf.data()), buf.size()));
								if (ImGui::InputText("UTF-8", &str))
								{
									std::memset(buf.data(), 0, buf.size());
									size_t copyLen = std::min<size_t>(str.size(), buf.size() - 1);
									if (copyLen > 0)
										std::memcpy(buf.data(), str.data(), copyLen);
									MarkDirty();
								}
								break;
							}

							case EntityFieldViewType::StringUtf16:
							{
								size_t maxWChars = buf.size() / sizeof(wchar_t);
								std::wstring w(reinterpret_cast<const wchar_t*>(buf.data()),
									wcsnlen(reinterpret_cast<const wchar_t*>(buf.data()), maxWChars));
								std::string utf8 = WideToUtf8(w);
								if (ImGui::InputText("UTF-16", &utf8))
								{
									std::wstring nw = Utf8ToWide(utf8);
									std::memset(buf.data(), 0, buf.size());
									size_t copyW = std::min<size_t>(nw.size(), maxWChars > 0 ? maxWChars - 1 : 0);
									if (copyW > 0)
										std::memcpy(buf.data(), nw.data(), copyW * sizeof(wchar_t));
									MarkDirty();
								}
								break;
							}

							case EntityFieldViewType::Hex:
							default:
								RenderHexEditor("fieldHex", buf, *this);
								break;
							}
						}

						ImGui::Spacing();
						ImGui::PopID();
					}
				}
			}
		}
	}
	ImGui::EndChild();
	ImGui::Columns(1);
}
