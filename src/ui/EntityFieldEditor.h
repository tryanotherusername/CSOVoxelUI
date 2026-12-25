#pragma once

#include "core/Types.h"
#include "core/VoxelEntity.h"
#include "core/VoxelProp.h"
#include "imgui.h"
#include "misc/cpp/imgui_stdlib.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <cwchar>
#include <functional>
#include <string>
#include <unordered_map>
#include <vector>

inline std::string FormatFlagBadges(uint32_t flag)
{
	std::string s;
	if (flag & 1) s += "Save";
	if (flag & 2) s += (s.empty() ? "Net" : "|Net");
	if (flag & 8) s += (s.empty() ? "UI" : "|UI");
	if (flag & 16) s += (s.empty() ? "TextBar" : "|TextBar");
	if (s.empty()) s = "0";
	return s;
}

inline void RenderHexEditor(const char* id, std::vector<uint8_t>& buf, const std::function<void()>& onDirty)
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
							if (onDirty) onDirty();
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

inline const char* GetFieldViewTypeName(EntityFieldViewType type)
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

inline bool HasSubTextBars(const CVoxelEntitySerialization* ser, const VoxelEntityFieldInfo& info, size_t bufSize)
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

inline bool IsViewTypeCompatible(EntityFieldViewType type, size_t bufSize, bool hasSubBars)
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

inline EntityFieldViewType GetDefaultFieldViewType(const VoxelEntityFieldInfo& info, bool hasSubBars, size_t bufSize)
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
inline void RenderScalarFieldEditor(std::vector<uint8_t>& buf, ImGuiDataType dataType, T step, T stepFast, const char* fmt, const std::function<void()>& onDirty)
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
			if (onDirty) onDirty();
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
				if (onDirty) onDirty();
			}
			ImGui::PopID();
		}
		if (scroll)
			ImGui::EndChild();
	}
	if (rem > 0)
		ImGui::TextDisabled("(+%zu trailing byte(s); switch to Hex to edit)", rem);
}

inline void RenderEntityExtraFieldsEditor(
	CVoxelEntity* e,
	const CVoxelEntitySerialization* ser,
	std::unordered_map<uint64_t, int>& overrides,
	const std::function<void()>& onDirty)
{
	if (!e) return;
	if (!e->m_bParsedSchema || !ser)
	{
		ImGui::TextColored(ImVec4(1.0f, 0.8f, 0.3f, 1.0f),
			"Raw Payload (%zu bytes) [file version=%u, schema=%s]:",
			e->m_rawPayload.size(), e->m_uVersion,
			ser ? std::to_string(ser->value).c_str() : "none");
		RenderHexEditor("rawPayloadHex", e->m_rawPayload, onDirty);
		return;
	}

	CVoxelProp* p = e->m_pProp;
	uint32_t entityTypeId = p ? static_cast<uint32_t>(p->m_iEntityType) : 0;
	bool anyOverride = false;
	for (const auto& kv : overrides)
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
			for (auto it = overrides.begin(); it != overrides.end();)
			{
				if ((it->first >> 32) == entityTypeId)
					it = overrides.erase(it);
				else
					++it;
			}
		}
	}

	for (size_t z = 0; z < ser->m_vecPersistExtra.size() && z < e->m_vecExtraReads.size(); ++z)
	{
		if (z > 0) ImGui::Separator();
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
		auto ovIt = overrides.find(overrideKey);
		if (ovIt != overrides.end())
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
							overrides.erase(overrideKey);
						else
							overrides[overrideKey] = (int)cand;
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
					overrides.erase(overrideKey);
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
						if (onDirty) onDirty();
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
							if (onDirty) onDirty();
						}
						ImGui::PopID();
					}
					if (scroll)
						ImGui::EndChild();
				}
				break;

			case EntityFieldViewType::Int8:
				RenderScalarFieldEditor<int8_t>(buf, ImGuiDataType_S8, (int8_t)1, (int8_t)10, nullptr, onDirty);
				break;
			case EntityFieldViewType::UInt8:
				RenderScalarFieldEditor<uint8_t>(buf, ImGuiDataType_U8, (uint8_t)1, (uint8_t)10, nullptr, onDirty);
				break;
			case EntityFieldViewType::Int16:
				RenderScalarFieldEditor<int16_t>(buf, ImGuiDataType_S16, (int16_t)1, (int16_t)10, nullptr, onDirty);
				break;
			case EntityFieldViewType::UInt16:
				RenderScalarFieldEditor<uint16_t>(buf, ImGuiDataType_U16, (uint16_t)1, (uint16_t)10, nullptr, onDirty);
				break;
			case EntityFieldViewType::Int32:
				RenderScalarFieldEditor<int32_t>(buf, ImGuiDataType_S32, (int32_t)1, (int32_t)10, nullptr, onDirty);
				break;
			case EntityFieldViewType::UInt32:
				RenderScalarFieldEditor<uint32_t>(buf, ImGuiDataType_U32, (uint32_t)1, (uint32_t)10, nullptr, onDirty);
				break;
			case EntityFieldViewType::Float32:
				RenderScalarFieldEditor<float>(buf, ImGuiDataType_Float, 0.1f, 1.0f, "%.4f", onDirty);
				break;
			case EntityFieldViewType::Int64:
				RenderScalarFieldEditor<int64_t>(buf, ImGuiDataType_S64, (int64_t)1, (int64_t)10, nullptr, onDirty);
				break;
			case EntityFieldViewType::UInt64:
				RenderScalarFieldEditor<uint64_t>(buf, ImGuiDataType_U64, (uint64_t)1, (uint64_t)10, nullptr, onDirty);
				break;
			case EntityFieldViewType::Float64:
				RenderScalarFieldEditor<double>(buf, ImGuiDataType_Double, 0.1, 1.0, "%.4f", onDirty);
				break;

			case EntityFieldViewType::ColorRGB:
			{
				float col[3] = { buf[0] / 255.0f, buf[1] / 255.0f, buf[2] / 255.0f };
				if (ImGui::ColorEdit3("Color (RGB)", col))
				{
					for (int c = 0; c < 3; ++c)
						buf[c] = static_cast<uint8_t>(std::clamp((int)std::lround(col[c] * 255.0f), 0, 255));
					if (onDirty) onDirty();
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
					if (onDirty) onDirty();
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
					if (onDirty) onDirty();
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
						bool useMultiline = (maxWChars >= 64) || (utf8.find('\n') != std::string::npos);
						bool edited = false;
						if (useMultiline)
						{
							int lineCount = 1 + static_cast<int>(std::count(utf8.begin(), utf8.end(), '\n'));
							int minLines = (maxWChars >= 64) ? 4 : 3;
							int visLines = std::clamp(lineCount + 1, minLines, 8);
							float boxH = ImGui::GetTextLineHeight() * static_cast<float>(visLines) + ImGui::GetStyle().FramePadding.y * 2.0f;
							edited = ImGui::InputTextMultiline(lbl, &utf8, ImVec2(-100.0f, boxH));
						}
						else
						{
							ImGui::SetNextItemWidth(-100.0f);
							edited = ImGui::InputText(lbl, &utf8);
						}
						if (edited)
						{
							std::wstring nw = Utf8ToWide(utf8);
							std::memset(buf.data() + rel, 0, sub.size);
							size_t copyW = std::min<size_t>(nw.size(), maxWChars > 0 ? maxWChars - 1 : 0);
							if (copyW > 0)
								std::memcpy(buf.data() + rel, nw.data(), copyW * sizeof(wchar_t));
							if (onDirty) onDirty();
						}
						ImGui::PopID();
					}
				}
				break;

			case EntityFieldViewType::StringUtf8:
			{
				std::string str(reinterpret_cast<const char*>(buf.data()),
					strnlen(reinterpret_cast<const char*>(buf.data()), buf.size()));
				bool useMultiline = (buf.size() >= 64) || (str.find('\n') != std::string::npos);
				bool edited = false;
				if (useMultiline)
				{
					int lineCount = 1 + static_cast<int>(std::count(str.begin(), str.end(), '\n'));
					int minLines = (buf.size() >= 64) ? 4 : 3;
					int visLines = std::clamp(lineCount + 1, minLines, 8);
					float boxH = ImGui::GetTextLineHeight() * static_cast<float>(visLines) + ImGui::GetStyle().FramePadding.y * 2.0f;
					edited = ImGui::InputTextMultiline("UTF-8", &str, ImVec2(-100.0f, boxH));
				}
				else
				{
					ImGui::SetNextItemWidth(-100.0f);
					edited = ImGui::InputText("UTF-8", &str);
				}
				if (edited)
				{
					std::memset(buf.data(), 0, buf.size());
					size_t copyLen = std::min<size_t>(str.size(), buf.size() - 1);
					if (copyLen > 0)
						std::memcpy(buf.data(), str.data(), copyLen);
					if (onDirty) onDirty();
				}
				break;
			}

			case EntityFieldViewType::StringUtf16:
			{
				size_t maxWChars = buf.size() / sizeof(wchar_t);
				std::wstring w(reinterpret_cast<const wchar_t*>(buf.data()),
					wcsnlen(reinterpret_cast<const wchar_t*>(buf.data()), maxWChars));
				std::string utf8 = WideToUtf8(w);
				bool useMultiline = (maxWChars >= 64) || (utf8.find('\n') != std::string::npos);
				bool edited = false;
				if (useMultiline)
				{
					int lineCount = 1 + static_cast<int>(std::count(utf8.begin(), utf8.end(), '\n'));
					int minLines = (maxWChars >= 64) ? 4 : 3;
					int visLines = std::clamp(lineCount + 1, minLines, 8);
					float boxH = ImGui::GetTextLineHeight() * static_cast<float>(visLines) + ImGui::GetStyle().FramePadding.y * 2.0f;
					edited = ImGui::InputTextMultiline("UTF-16", &utf8, ImVec2(-100.0f, boxH));
				}
				else
				{
					ImGui::SetNextItemWidth(-100.0f);
					edited = ImGui::InputText("UTF-16", &utf8);
				}
				if (edited)
				{
					std::wstring nw = Utf8ToWide(utf8);
					std::memset(buf.data(), 0, buf.size());
					size_t copyW = std::min<size_t>(nw.size(), maxWChars > 0 ? maxWChars - 1 : 0);
					if (copyW > 0)
						std::memcpy(buf.data(), nw.data(), copyW * sizeof(wchar_t));
					if (onDirty) onDirty();
				}
				break;
			}

			case EntityFieldViewType::Hex:
			default:
				RenderHexEditor("fieldHex", buf, onDirty);
				break;
			}
		}

		ImGui::Spacing();
		ImGui::PopID();
	}
}
