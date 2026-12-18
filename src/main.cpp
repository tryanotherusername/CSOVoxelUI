#include "ui/App.h"
#include "core/VoxelChunk.h"
#include "core/VoxelProp.h"
#include "core/VoxelMapExporter.h"
#include "imgui.h"
#include "backends/imgui_impl_win32.h"
#include "backends/imgui_impl_dx11.h"

#include <d3d11.h>
#include <shellapi.h>
#include <filesystem>
#include <cstdio>
#include <cstring>
#include <vector>

static ID3D11Device* g_pd3dDevice = nullptr;
static ID3D11DeviceContext* g_pd3dDeviceContext = nullptr;
static IDXGISwapChain* g_pSwapChain = nullptr;
static ID3D11RenderTargetView* g_mainRenderTargetView = nullptr;
static AppState* g_pApp = nullptr;

extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam);

static void CreateRenderTarget()
{
	ID3D11Texture2D* pBackBuffer = nullptr;
	g_pSwapChain->GetBuffer(0, IID_PPV_ARGS(&pBackBuffer));
	if (pBackBuffer)
	{
		g_pd3dDevice->CreateRenderTargetView(pBackBuffer, nullptr, &g_mainRenderTargetView);
		pBackBuffer->Release();
	}
}

static void CleanupRenderTarget()
{
	if (g_mainRenderTargetView) { g_mainRenderTargetView->Release(); g_mainRenderTargetView = nullptr; }
}

static bool CreateDeviceD3D(HWND hWnd)
{
	DXGI_SWAP_CHAIN_DESC sd{};
	sd.BufferCount = 2;
	sd.BufferDesc.Width = 0;
	sd.BufferDesc.Height = 0;
	sd.BufferDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
	sd.BufferDesc.RefreshRate.Numerator = 60;
	sd.BufferDesc.RefreshRate.Denominator = 1;
	sd.Flags = DXGI_SWAP_CHAIN_FLAG_ALLOW_MODE_SWITCH;
	sd.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
	sd.OutputWindow = hWnd;
	sd.SampleDesc.Count = 1;
	sd.SampleDesc.Quality = 0;
	sd.Windowed = TRUE;
	sd.SwapEffect = DXGI_SWAP_EFFECT_DISCARD;

	UINT createDeviceFlags = 0;
	D3D_FEATURE_LEVEL featureLevel;
	const D3D_FEATURE_LEVEL featureLevelArray[2] = { D3D_FEATURE_LEVEL_11_0, D3D_FEATURE_LEVEL_10_0 };
	HRESULT res = D3D11CreateDeviceAndSwapChain(
		nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, createDeviceFlags,
		featureLevelArray, 2, D3D11_SDK_VERSION,
		&sd, &g_pSwapChain, &g_pd3dDevice, &featureLevel, &g_pd3dDeviceContext);
	if (res == DXGI_ERROR_UNSUPPORTED)
	{
		res = D3D11CreateDeviceAndSwapChain(
			nullptr, D3D_DRIVER_TYPE_WARP, nullptr, createDeviceFlags,
			featureLevelArray, 2, D3D11_SDK_VERSION,
			&sd, &g_pSwapChain, &g_pd3dDevice, &featureLevel, &g_pd3dDeviceContext);
	}
	if (res != S_OK)
		return false;

	CreateRenderTarget();
	return true;
}

static void CleanupDeviceD3D()
{
	CleanupRenderTarget();
	if (g_pSwapChain) { g_pSwapChain->Release(); g_pSwapChain = nullptr; }
	if (g_pd3dDeviceContext) { g_pd3dDeviceContext->Release(); g_pd3dDeviceContext = nullptr; }
	if (g_pd3dDevice) { g_pd3dDevice->Release(); g_pd3dDevice = nullptr; }
}

static LRESULT WINAPI WndProc(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam)
{
	if (ImGui_ImplWin32_WndProcHandler(hWnd, msg, wParam, lParam))
		return true;

	switch (msg)
	{
	case WM_SIZE:
		if (g_pd3dDevice != nullptr && wParam != SIZE_MINIMIZED && LOWORD(lParam) > 0 && HIWORD(lParam) > 0)
		{
			CleanupRenderTarget();
			g_pSwapChain->ResizeBuffers(0, (UINT)LOWORD(lParam), (UINT)HIWORD(lParam), DXGI_FORMAT_UNKNOWN, 0);
			CreateRenderTarget();
		}
		return 0;
	case WM_DROPFILES:
		if (g_pApp)
		{
			HDROP hDrop = (HDROP)wParam;
			wchar_t filePath[MAX_PATH] = {};
			if (DragQueryFileW(hDrop, 0, filePath, MAX_PATH) > 0)
			{
				if (g_pApp->isDirty)
				{
					g_pApp->pendingAction = AppState::PendingAction::Open;
					g_pApp->pendingOpenPath = filePath;
				}
				else
				{
					g_pApp->OpenFile(filePath);
				}
			}
			DragFinish(hDrop);
		}
		return 0;
	case WM_SYSCOMMAND:
		if ((wParam & 0xfff0) == SC_KEYMENU)
			return 0;
		break;
	case WM_DESTROY:
		PostQuitMessage(0);
		return 0;
	}
	return DefWindowProcW(hWnd, msg, wParam, lParam);
}

static bool CompareWorlds(const CVoxelWorld& a, const CVoxelWorld& b, std::string& outDiff)
{
	const auto& ga = a.m_GlobalData;
	const auto& gb = b.m_GlobalData;
	if (ga.m_strSkyName != gb.m_strSkyName) { outDiff = "skyname mismatch"; return false; }
	if (ga.m_iGamemode != gb.m_iGamemode) { outDiff = "gamemode mismatch"; return false; }
	if (ga.m_iPlayTime != gb.m_iPlayTime) { outDiff = "playtime mismatch"; return false; }
	if (ga.m_vecFogColor != gb.m_vecFogColor) { outDiff = "fog_color mismatch"; return false; }
	if (std::memcmp(&ga.m_levelSetting, &gb.m_levelSetting, sizeof(ga.m_levelSetting)) != 0) { outDiff = "level_setting mismatch"; return false; }
	if (std::memcmp(&ga.m_diffSetting, &gb.m_diffSetting, sizeof(ga.m_diffSetting)) != 0) { outDiff = "diff_setting mismatch"; return false; }
	if (std::memcmp(ga.m_ZBShelterInfo, gb.m_ZBShelterInfo, sizeof(ga.m_ZBShelterInfo)) != 0) { outDiff = "shelterMonsterInfo mismatch"; return false; }

	for (int i = 0; i < MAXCHUNKS; ++i)
	{
		const CVoxelChunk& ca = a.m_pArrayChunks[i];
		const CVoxelChunk& cb = b.m_pArrayChunks[i];
		if ((ca.m_pRawChunkData != nullptr) != (cb.m_pRawChunkData != nullptr))
		{
			outDiff = "chunk presence mismatch at index " + std::to_string(i);
			return false;
		}
		if (ca.m_pRawChunkData && std::memcmp(ca.m_pRawChunkData, cb.m_pRawChunkData, g_iChunkDataSize) != 0)
		{
			outDiff = "chunk voxel data mismatch at index " + std::to_string(i);
			return false;
		}
	}

	if (a.m_vecEntities.size() != b.m_vecEntities.size())
	{
		outDiff = "entity count mismatch";
		return false;
	}
	for (size_t i = 0; i < a.m_vecEntities.size(); ++i)
	{
		const CVoxelEntity* ea = a.m_vecEntities[i];
		const CVoxelEntity* eb = b.m_vecEntities[i];
		if (ea->m_vxlCoords != eb->m_vxlCoords) { outDiff = "entity coords mismatch"; return false; }
		if (std::memcmp(ea->m_iEncodedCoordsSend, eb->m_iEncodedCoordsSend, 20) != 0) { outDiff = "entity SendCoords mismatch"; return false; }
		if (std::memcmp(ea->m_iEncodedCoordsReceive, eb->m_iEncodedCoordsReceive, 20) != 0) { outDiff = "entity ReceiveCoords mismatch"; return false; }
		if (ea->m_vecExtraReads != eb->m_vecExtraReads) { outDiff = "entity ExtraReads mismatch"; return false; }
		if (ea->m_rawPayload != eb->m_rawPayload) { outDiff = "entity rawPayload mismatch"; return false; }
	}

	if (a.m_ScriptData.hasScript != b.m_ScriptData.hasScript ||
		a.m_ScriptData.specJson != b.m_ScriptData.specJson ||
		a.m_ScriptData.gameScripts.size() != b.m_ScriptData.gameScripts.size() ||
		a.m_ScriptData.uiScripts.size() != b.m_ScriptData.uiScripts.size())
	{
		outDiff = "script metadata mismatch";
		return false;
	}
	for (size_t i = 0; i < a.m_ScriptData.gameScripts.size(); ++i)
	{
		if (a.m_ScriptData.gameScripts[i].name != b.m_ScriptData.gameScripts[i].name ||
			a.m_ScriptData.gameScripts[i].content != b.m_ScriptData.gameScripts[i].content)
		{
			outDiff = "game script mismatch";
			return false;
		}
	}
	for (size_t i = 0; i < a.m_ScriptData.uiScripts.size(); ++i)
	{
		if (a.m_ScriptData.uiScripts[i].name != b.m_ScriptData.uiScripts[i].name ||
			a.m_ScriptData.uiScripts[i].content != b.m_ScriptData.uiScripts[i].content)
		{
			outDiff = "ui script mismatch";
			return false;
		}
	}
	return true;
}

static int RunSelfTest(const std::wstring& vxlPath)
{
	if (AttachConsole(ATTACH_PARENT_PROCESS))
	{
		FILE* fp = nullptr;
		freopen_s(&fp, "CONOUT$", "w", stdout);
		freopen_s(&fp, "CONOUT$", "w", stderr);
	}

	AppState app;
	std::string err;
	if (!app.InitResources(err))
	{
		printf("[SELFTEST] InitResources failed: %s\n", err.c_str());
		return 1;
	}

	if (!app.OpenFile(vxlPath))
	{
		printf("[SELFTEST] OpenFile failed: %s\n", app.statusText.c_str());
		return 2;
	}

	int nonEmptyChunks = 0;
	for (int i = 0; i < MAXCHUNKS; ++i)
		if (app.world.m_pArrayChunks[i].m_pRawChunkData) ++nonEmptyChunks;

	printf("[SELFTEST] Loaded: sky=%s gamemode=%d chunks=%d entities=%zu gameScripts=%zu uiScripts=%zu\n",
		app.world.m_GlobalData.m_strSkyName.c_str(),
		app.world.m_GlobalData.m_iGamemode,
		nonEmptyChunks,
		app.world.m_vecEntities.size(),
		app.world.m_ScriptData.gameScripts.size(),
		app.world.m_ScriptData.uiScripts.size());

	namespace fs = std::filesystem;
	std::wstring tempVxl = (fs::temp_directory_path() / L"csovoxelui_selftest.vxl").wstring();
	std::wstring tempDec = (fs::temp_directory_path() / L"csovoxelui_selftest.dec_data").wstring();

	if (!app.world.SaveFile(tempVxl, true, err))
	{
		printf("[SELFTEST] SaveFile(.vxl) failed: %s\n", err.c_str());
		return 3;
	}
	if (!app.world.SaveFile(tempDec, false, err))
	{
		printf("[SELFTEST] SaveFile(.dec_data) failed: %s\n", err.c_str());
		return 4;
	}

	CVoxelWorld reloadedVxl, reloadedDec;
	bool isVxl = false;
	if (!reloadedVxl.LoadFile(tempVxl, isVxl, err) || !isVxl)
	{
		printf("[SELFTEST] Reload .vxl failed: %s\n", err.c_str());
		return 5;
	}
	if (!reloadedDec.LoadFile(tempDec, isVxl, err) || isVxl)
	{
		printf("[SELFTEST] Reload .dec_data failed: %s\n", err.c_str());
		return 6;
	}

	std::string diff;
	if (!CompareWorlds(app.world, reloadedVxl, diff))
	{
		printf("[SELFTEST] .vxl round-trip mismatch: %s\n", diff.c_str());
		return 7;
	}
	if (!CompareWorlds(app.world, reloadedDec, diff))
	{
		printf("[SELFTEST] .dec_data round-trip mismatch: %s\n", diff.c_str());
		return 8;
	}

	fs::remove(tempVxl);
	fs::remove(tempDec);
	printf("[SELFTEST] PASS: .vxl and .dec_data round-trips match 100%%.\n");
	return 0;
}

int WINAPI wWinMain(HINSTANCE hInstance, HINSTANCE, LPWSTR, int)
{
	int argc = 0;
	LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc);
	if (argv && argc >= 3 && wcscmp(argv[1], L"--selftest") == 0)
	{
		std::wstring path = argv[2];
		LocalFree(argv);
		return RunSelfTest(path);
	}
	if (argv && argc >= 4 && wcscmp(argv[1], L"--export-map") == 0)
	{
		std::wstring inPath = argv[2];
		std::wstring outPath = argv[3];
		LocalFree(argv);
		AppState app;
		std::string err;
		if (!app.InitResources(err) || !app.OpenFile(inPath)) return 1;
		return VoxelMapExporter::ExportToMap(app.world, outPath, err) ? 0 : 2;
	}
	if (argv && argc >= 3 && wcscmp(argv[1], L"--test-nav") == 0)
	{
		std::wstring inPath = argv[2];
		std::wstring csoDir = (argc >= 4) ? argv[3] : L"";
		LocalFree(argv);
		if (AttachConsole(ATTACH_PARENT_PROCESS))
		{
			FILE* fp = nullptr;
			freopen_s(&fp, "CONOUT$", "w", stdout);
			freopen_s(&fp, "CONOUT$", "w", stderr);
		}
		AppState app;
		std::string err;
		if (!app.InitResources(err)) { printf("[TEST-NAV] InitResources failed: %s\n", err.c_str()); return 1; }
		if (!app.OpenFile(inPath)) { printf("[TEST-NAV] OpenFile failed: %s\n", app.statusText.c_str()); return 2; }
		if (!app.navigator.Open(&app.world, csoDir)) {
			printf("[TEST-NAV] navigator.Open failed: %s\n", app.navigator.GetLastError().c_str());
			return 3;
		}
		DWORD startTick = GetTickCount();
		while (GetTickCount() - startTick < 1500 && app.navigator.IsOpen()) {
			MSG navMsg;
			while (PeekMessageW(&navMsg, nullptr, 0U, 0U, PM_REMOVE)) {
				TranslateMessage(&navMsg);
				DispatchMessageW(&navMsg);
			}
			app.navigator.Tick();
			Sleep(16);
		}
		if (!app.navigator.IsOpen()) {
			printf("[TEST-NAV] navigator exited early: %s\n", app.navigator.GetLastError().c_str());
			return 4;
		}
		app.navigator.Close();
		printf("[TEST-NAV] PASS\n");
		return 0;
	}

	WNDCLASSEXW wc{ sizeof(wc), CS_CLASSDC, WndProc, 0L, 0L, hInstance, nullptr, nullptr, nullptr, nullptr, L"CSOVoxelUI", nullptr };
	RegisterClassExW(&wc);
	HWND hwnd = CreateWindowW(wc.lpszClassName, L"CSOVoxelUI (x64)", WS_OVERLAPPEDWINDOW, 100, 100, 1400, 860, nullptr, nullptr, wc.hInstance, nullptr);

	if (!CreateDeviceD3D(hwnd))
	{
		CleanupDeviceD3D();
		UnregisterClassW(wc.lpszClassName, wc.hInstance);
		return 1;
	}

	DragAcceptFiles(hwnd, TRUE);
	ShowWindow(hwnd, SW_SHOWDEFAULT);
	UpdateWindow(hwnd);

	IMGUI_CHECKVERSION();
	ImGui::CreateContext();
	ImGuiIO& io = ImGui::GetIO();
	io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
	ImGui::StyleColorsDark();

	// Load CJK-capable Windows font for Chinese/Japanese/Korean/Latin text
	const char* fontCandidates[] = {
		"C:\\Windows\\Fonts\\msjh.ttc",
		"C:\\Windows\\Fonts\\msyh.ttc",
		"C:\\Windows\\Fonts\\malgun.ttf",
		"C:\\Windows\\Fonts\\segoeui.ttf"
	};
	const char* loadedPrimaryFont = nullptr;
	for (const char* f : fontCandidates)
	{
		if (std::filesystem::exists(f))
		{
			ImFontConfig cfg;
			cfg.OversampleH = 1;
			cfg.OversampleV = 1;
			cfg.PixelSnapH = true;
			io.Fonts->AddFontFromFileTTF(f, 17.0f, &cfg, io.Fonts->GetGlyphRangesChineseFull());
			loadedPrimaryFont = f;
			break;
		}
	}
	if (!loadedPrimaryFont)
	{
		io.Fonts->AddFontDefault();
	}
	else if (std::strcmp(loadedPrimaryFont, "C:\\Windows\\Fonts\\malgun.ttf") != 0 &&
		std::filesystem::exists("C:\\Windows\\Fonts\\malgun.ttf"))
	{
		static const ImWchar kKoreanOnlyRanges[] = {
			0x3131, 0x3163,
			0xAC00, 0xD7A3,
			0,
		};
		ImFontConfig mergeCfg;
		mergeCfg.MergeMode = true;
		mergeCfg.OversampleH = 1;
		mergeCfg.OversampleV = 1;
		mergeCfg.PixelSnapH = true;
		io.Fonts->AddFontFromFileTTF("C:\\Windows\\Fonts\\malgun.ttf", 17.0f, &mergeCfg, kKoreanOnlyRanges);
	}

	ImGui_ImplWin32_Init(hwnd);
	ImGui_ImplDX11_Init(g_pd3dDevice, g_pd3dDeviceContext);

	AppState app;
	app.hwnd = hwnd;
	g_pApp = &app;

	std::string resErr;
	if (!app.InitResources(resErr))
		app.statusText = "Resource load warning: " + resErr;

	if (argv && argc >= 2 && wcscmp(argv[1], L"--selftest") != 0)
		app.OpenFile(argv[1]);
	if (argv) LocalFree(argv);

	bool done = false;
	ULONGLONG lastMainUiTick = 0;
	while (!done)
	{
		MSG msg;
		while (PeekMessageW(&msg, nullptr, 0U, 0U, PM_REMOVE))
		{
			TranslateMessage(&msg);
			DispatchMessageW(&msg);
			if (msg.message == WM_QUIT)
				done = true;
		}
		if (done) break;

		ULONGLONG nowTick = GetTickCount64();
		bool navFocused = app.navigator.IsOpen() && GetForegroundWindow() != hwnd;
		bool renderMainUi = !IsIconic(hwnd) && (!navFocused || (nowTick - lastMainUiTick) >= 100);
		if (renderMainUi)
		{
			lastMainUiTick = nowTick;
			ImGui_ImplDX11_NewFrame();
			ImGui_ImplWin32_NewFrame();
			ImGui::NewFrame();

			bool shouldExit = false;
			app.RenderMainWindow(shouldExit);
			if (shouldExit)
				done = true;

			ImGui::Render();
			const float clearColor[4] = { 0.10f, 0.10f, 0.12f, 1.00f };
			g_pd3dDeviceContext->OMSetRenderTargets(1, &g_mainRenderTargetView, nullptr);
			g_pd3dDeviceContext->ClearRenderTargetView(g_mainRenderTargetView, clearColor);
			ImGui_ImplDX11_RenderDrawData(ImGui::GetDrawData());
			g_pSwapChain->Present(app.navigator.IsOpen() ? 0 : 1, 0);
		}

		if (app.pendingOpenNavigator)
		{
			app.pendingOpenNavigator = false;
			app.navigator.SetFpsLimit(app.fpsLimit);
			app.navigator.SetFov(app.fovDeg);
			app.navigator.SetFullbright(app.fullbright);
			app.navigator.SetEntityFieldTypeOverrides(&app.entityFieldTypeOverrides);
			if (app.world.m_bLoaded && !app.navigator.Open(&app.world, app.assetDirPath))
				app.statusText = "Failed to open Vulkan navigator: " + app.navigator.GetLastError();
		}

		if (app.navigator.IsOpen())
			app.navigator.Tick();
	}

	g_pApp = nullptr;
	app.navigator.Close();
	ImGui_ImplDX11_Shutdown();
	ImGui_ImplWin32_Shutdown();
	ImGui::DestroyContext();
	CleanupDeviceD3D();
	DestroyWindow(hwnd);
	UnregisterClassW(wc.lpszClassName, wc.hInstance);
	return 0;
}
