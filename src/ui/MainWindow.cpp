#include "App.h"
#include "FileDialog.h"
#include "core/VoxelMapExporter.h"
#include "imgui.h"

void AppState::RenderMainWindow(bool& outShouldExit)
{
	if (navigator.IsOpen())
	{
		if (navigator.ConsumeWorldDirty())
			MarkDirty();
		bool cfgChanged = false;
		if (navigator.GetFpsLimit() != fpsLimit)
		{
			fpsLimit = navigator.GetFpsLimit();
			cfgChanged = true;
		}
		if (navigator.GetFov() != fovDeg)
		{
			fovDeg = navigator.GetFov();
			cfgChanged = true;
		}
		if (navigator.GetFullbright() != fullbright)
		{
			fullbright = navigator.GetFullbright();
			cfgChanged = true;
		}
		if (cfgChanged)
			SaveConfig();
	}

	ImGuiViewport* vp = ImGui::GetMainViewport();
	ImGui::SetNextWindowPos(vp->WorkPos);
	ImGui::SetNextWindowSize(vp->WorkSize);
	ImGuiWindowFlags flags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove |
		ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoSavedSettings |
		ImGuiWindowFlags_MenuBar | ImGuiWindowFlags_NoBringToFrontOnFocus;

	if (ImGui::Begin("MainDock", nullptr, flags))
	{
		if (ImGui::BeginMenuBar())
		{
			if (ImGui::BeginMenu("File"))
			{
				if (ImGui::MenuItem("Open (.vxl / .dec_data)...", "Ctrl+O"))
				{
					std::wstring path;
					if (FileDialog::OpenVoxelFile(hwnd, path))
					{
						if (isDirty)
						{
							pendingAction = PendingAction::Open;
							pendingOpenPath = path;
						}
						else
						{
							OpenFile(path);
						}
					}
				}
				if (ImGui::MenuItem("Save", "Ctrl+S", false, world.m_bLoaded && !currentFilePath.empty()))
				{
					SaveCurrentFile(isVxlFormat, currentFilePath);
				}
				if (ImGui::MenuItem("Save As .vxl...", nullptr, false, world.m_bLoaded))
				{
					std::wstring path = currentFilePath;
					if (FileDialog::SaveVoxelFile(hwnd, path, true))
						SaveCurrentFile(true, path);
				}
				if (ImGui::MenuItem("Save As .dec_data...", nullptr, false, world.m_bLoaded))
				{
					std::wstring path = currentFilePath;
					if (FileDialog::SaveVoxelFile(hwnd, path, false))
						SaveCurrentFile(false, path);
				}
				ImGui::Separator();
				if (ImGui::MenuItem("Export JSON / Lua Dumps...", nullptr, false, world.m_bLoaded))
				{
					std::wstring base;
					if (FileDialog::SaveJsonExportBase(hwnd, base))
					{
						std::string err;
						if (world.ExportJsonDumps(base, err))
							statusText = "Exported JSON & Lua dumps to " + WideToUtf8(base) + "_*";
						else
							statusText = "Export failed: " + err;
					}
				}
				if (ImGui::MenuItem("Export GoldSrc .map...", nullptr, false, world.m_bLoaded))
				{
					std::wstring mapPath;
					if (FileDialog::SaveMapFile(hwnd, mapPath))
					{
						std::string err;
						if (VoxelMapExporter::ExportToMap(world, mapPath, err))
							statusText = "Exported GoldSrc .map to " + WideToUtf8(mapPath);
						else
							statusText = "MAP export failed: " + err;
					}
				}
				ImGui::Separator();
				if (ImGui::MenuItem("Close", nullptr, false, world.m_bLoaded))
				{
					if (isDirty)
						pendingAction = PendingAction::Close;
					else
						CloseWorld();
				}
				if (ImGui::MenuItem("Exit", "Alt+F4"))
				{
					if (isDirty)
						pendingAction = PendingAction::Exit;
					else
						outShouldExit = true;
				}
				ImGui::EndMenu();
			}
			if (ImGui::BeginMenu("3D Navigator"))
			{
				if (ImGui::MenuItem("Open 3D World Navigator (Vulkan)"))
				{
					if (!world.m_bLoaded)
					{
						statusText = "Please load a .vxl or .dec_data map file first.";
					}
					else
					{
						pendingOpenNavigator = true;
					}
				}
				if (ImGui::MenuItem("Set CSO Folder..."))
				{
					std::wstring folder;
					if (FileDialog::PickFolder(hwnd, folder))
					{
						assetDirPath = folder;
						SaveConfig();
						navigator.UpdateAssetPaths(assetDirPath);
						if (navigator.IsOpen())
							navigator.RequestRebuildMesh();
						statusText = "CSO folder set to: " + WideToUtf8(assetDirPath);
					}
				}
				{
					std::string curFolderLabel = "CSO Folder: " + (assetDirPath.empty() ? std::string("(none)") : WideToUtf8(assetDirPath));
					ImGui::MenuItem(curFolderLabel.c_str(), nullptr, false, false);
				}
				ImGui::Separator();
				if (ImGui::BeginMenu("FPS Limit"))
				{
					const int presets[] = { 0, 30, 60, 120, 144, 240 };
					for (int p : presets)
					{
						std::string lbl = (p == 0) ? "Unlimited" : (std::to_string(p) + " FPS");
						if (ImGui::MenuItem(lbl.c_str(), nullptr, fpsLimit == p))
						{
							fpsLimit = p;
							navigator.SetFpsLimit(fpsLimit);
							SaveConfig();
						}
					}
					ImGui::Separator();
					ImGui::SetNextItemWidth(120.0f);
					if (ImGui::InputInt("Custom", &fpsLimit, 10, 30))
					{
						fpsLimit = (fpsLimit < 0) ? 0 : (fpsLimit > 1000 ? 1000 : fpsLimit);
						navigator.SetFpsLimit(fpsLimit);
						SaveConfig();
					}
					ImGui::EndMenu();
				}
				if (ImGui::BeginMenu("FOV"))
				{
					const float presets[] = { 65.0f, 75.0f, 90.0f, 110.0f };
					for (float p : presets)
					{
						std::string lbl = std::to_string(static_cast<int>(p)) + " deg";
						if (ImGui::MenuItem(lbl.c_str(), nullptr, static_cast<int>(fovDeg + 0.5f) == static_cast<int>(p)))
						{
							fovDeg = p;
							navigator.SetFov(fovDeg);
							SaveConfig();
						}
					}
					ImGui::Separator();
					ImGui::SetNextItemWidth(140.0f);
					if (ImGui::SliderFloat("Custom", &fovDeg, 30.0f, 120.0f, "%.0f deg"))
					{
						navigator.SetFov(fovDeg);
						SaveConfig();
					}
					ImGui::EndMenu();
				}
				if (ImGui::MenuItem("Fullbright", nullptr, fullbright))
				{
					fullbright = !fullbright;
					navigator.SetFullbright(fullbright);
					SaveConfig();
				}
				if (ImGui::MenuItem("Rebuild 3D Mesh", nullptr, false, navigator.IsOpen()))
				{
					navigator.RequestRebuildMesh();
				}
				ImGui::EndMenu();
			}
			ImGui::EndMenuBar();
		}

		// Keyboard shortcuts
		ImGuiIO& io = ImGui::GetIO();
		if (io.KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_O, false))
		{
			std::wstring path;
			if (FileDialog::OpenVoxelFile(hwnd, path))
			{
				if (isDirty) { pendingAction = PendingAction::Open; pendingOpenPath = path; }
				else OpenFile(path);
			}
		}
		if (io.KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_S, false) && world.m_bLoaded && !currentFilePath.empty())
		{
			SaveCurrentFile(isVxlFormat, currentFilePath);
		}

		if (pendingAction != PendingAction::None)
			ImGui::OpenPopup("Unsaved Changes");

		if (ImGui::BeginPopupModal("Unsaved Changes", nullptr, ImGuiWindowFlags_AlwaysAutoResize))
		{
			ImGui::Text("You have unsaved changes. Discard them?");
			ImGui::Spacing();
			if (ImGui::Button("Discard", ImVec2(100, 0)))
			{
				PendingAction act = pendingAction;
				pendingAction = PendingAction::None;
				ImGui::CloseCurrentPopup();
				if (act == PendingAction::Open) OpenFile(pendingOpenPath);
				else if (act == PendingAction::Close) CloseWorld();
				else if (act == PendingAction::Exit) outShouldExit = true;
			}
			ImGui::SameLine();
			if (ImGui::Button("Cancel", ImVec2(100, 0)))
			{
				pendingAction = PendingAction::None;
				ImGui::CloseCurrentPopup();
			}
			ImGui::EndPopup();
		}

		float statusBarH = ImGui::GetFrameHeightWithSpacing() + 4.0f;
		ImVec2 avail = ImGui::GetContentRegionAvail();
		if (ImGui::BeginChild("MainContent", ImVec2(0, avail.y - statusBarH), false))
		{
			if (!world.m_bLoaded)
			{
				ImGui::Spacing();
				ImGui::TextDisabled("No VXL / DEC_DATA file loaded.");
				ImGui::TextDisabled("Use File -> Open... or drag & drop a .vxl / .dec_data file onto this window.");
				if (!resourcesLoaded)
				{
					ImGui::Spacing();
					ImGui::TextColored(ImVec4(1.0f, 0.4f, 0.4f, 1.0f), "Warning: resource/VoxelProp.json or VoxelEntity.json failed to load.");
				}
			}
			else
			{
				if (ImGui::BeginTabBar("MainTabs"))
				{
					if (ImGui::BeginTabItem("Global Data"))
					{
						RenderGlobalDataPanel();
						ImGui::EndTabItem();
					}
					if (ImGui::BeginTabItem("Entities"))
					{
						RenderEntityPanel();
						ImGui::EndTabItem();
					}
					if (ImGui::BeginTabItem("Scripts"))
					{
						RenderScriptPanel();
						ImGui::EndTabItem();
					}
					if (ImGui::BeginTabItem("Chunks / Voxels"))
					{
						RenderChunkPanel();
						ImGui::EndTabItem();
					}
					if (ImGui::BeginTabItem("Raw Sections"))
					{
						RenderRawSectionsPanel();
						ImGui::EndTabItem();
					}
					ImGui::EndTabBar();
				}
			}
		}
		ImGui::EndChild();

		ImGui::Separator();
		ImGui::TextUnformatted(statusText.c_str());
	}
	ImGui::End();
}
