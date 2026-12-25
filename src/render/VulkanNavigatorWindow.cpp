#include "VulkanNavigatorWindow.h"
#include "ShaderSpirv.h"
#include "ui/EntityFieldEditor.h"
#include "imgui.h"
#include "backends/imgui_impl_win32.h"
#include "misc/cpp/imgui_stdlib.h"
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <imm.h>
#include <queue>
#include <thread>

#pragma comment(lib, "imm32.lib")

extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam);

namespace {
constexpr float kDegToRad = 3.14159265358979323846f / 180.0f;

struct Mat4 {
    float m[16]; // Column-major
};

void Normalize3(float v[3]) {
    float len = std::sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
    if (len > 1e-6f) {
        v[0] /= len; v[1] /= len; v[2] /= len;
    }
}

void Cross3(const float a[3], const float b[3], float out[3]) {
    out[0] = a[1] * b[2] - a[2] * b[1];
    out[1] = a[2] * b[0] - a[0] * b[2];
    out[2] = a[0] * b[1] - a[1] * b[0];
}

float Dot3(const float a[3], const float b[3]) {
    return a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
}

Mat4 MulMat4(const Mat4& a, const Mat4& b) {
    Mat4 r{};
    for (int col = 0; col < 4; ++col) {
        for (int row = 0; row < 4; ++row) {
            r.m[col * 4 + row] =
                a.m[0 * 4 + row] * b.m[col * 4 + 0] +
                a.m[1 * 4 + row] * b.m[col * 4 + 1] +
                a.m[2 * 4 + row] * b.m[col * 4 + 2] +
                a.m[3 * 4 + row] * b.m[col * 4 + 3];
        }
    }
    return r;
}

Mat4 MakePerspectiveVK(float fovYRad, float aspect, float zNear, float zFar) {
    float f = 1.0f / std::tan(fovYRad * 0.5f);
    Mat4 p{};
    p.m[0] = f / std::max(aspect, 0.01f);
    p.m[5] = -f; // Vulkan Y-down clip space
    p.m[10] = zFar / (zNear - zFar);
    p.m[11] = -1.0f;
    p.m[14] = (zNear * zFar) / (zNear - zFar);
    return p;
}

Mat4 MakeLookAtZUp(const float eye[3], const float fwd[3]) {
    float f[3] = { fwd[0], fwd[1], fwd[2] };
    Normalize3(f);
    float worldUp[3] = { 0.0f, 0.0f, 1.0f };
    float r[3]{};
    Cross3(f, worldUp, r);
    Normalize3(r);
    float u[3]{};
    Cross3(r, f, u);

    Mat4 v{};
    v.m[0] = r[0];  v.m[4] = r[1];  v.m[8]  = r[2];  v.m[12] = -Dot3(r, eye);
    v.m[1] = u[0];  v.m[5] = u[1];  v.m[9]  = u[2];  v.m[13] = -Dot3(u, eye);
    v.m[2] = -f[0]; v.m[6] = -f[1]; v.m[10] = -f[2]; v.m[14] = Dot3(f, eye);
    v.m[15] = 1.0f;
    return v;
}

void ExtractFrustumPlanes(const Mat4& vp, float planes[6][4]) {
    auto row = [&](int r, int c) { return vp.m[c * 4 + r]; };
    for (int i = 0; i < 4; ++i) {
        planes[0][i] = row(3, i) + row(0, i);
        planes[1][i] = row(3, i) - row(0, i);
        planes[2][i] = row(3, i) + row(1, i);
        planes[3][i] = row(3, i) - row(1, i);
        planes[4][i] = row(2, i);
        planes[5][i] = row(3, i) - row(2, i);
    }
    for (int p = 0; p < 6; ++p) {
        float len = std::sqrt(planes[p][0] * planes[p][0] +
                              planes[p][1] * planes[p][1] +
                              planes[p][2] * planes[p][2]);
        if (len > 1e-6f) {
            for (int i = 0; i < 4; ++i) planes[p][i] /= len;
        }
    }
}

static inline vxl3_t ToWorldCoords(const vxl3_t& vxl) {
    return vxl3_t{
        vxl.x + g_vxlNegativeMaxHalfCoords.x,
        vxl.y + g_vxlNegativeMaxHalfCoords.y,
        vxl.z + g_vxlNegativeMaxHalfCoords.z
    };
}

const char* GetEditModeName(NavEditMode mode) {
    switch (mode) {
        case NavEditMode::Freelook:      return "Freelook";
        case NavEditMode::NormalBuild:   return "Normal Build";
        case NavEditMode::PerBlockBuild: return "Per-Block Build";
        case NavEditMode::Link:          return "Link";
        case NavEditMode::Rotate:        return "Rotate";
    }
    return "Unknown";
}

const char* GetRotationLabel(uint16_t rot) {
    switch (rot & 3u) {
        case 0: return "North (0)";
        case 1: return "South (1)";
        case 2: return "West (2)";
        case 3: return "East (3)";
    }
    return "North (0)";
}

const char* GetCategoryName(int cat) {
    switch (cat) {
        case 0: return "Normal Blocks";
        case 1: return "Decoration";
        case 2: return "Characters";
        case 3: return "Triggers & Entities";
        default: return "Other";
    }
}

bool ContainsCaseInsensitive(const std::string& haystack, const char* needle) {
    if (!needle || !*needle) return true;
    std::string n(needle);
    std::transform(n.begin(), n.end(), n.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    std::string h = haystack;
    std::transform(h.begin(), h.end(), h.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return h.find(n) != std::string::npos;
}

std::string ExtractUtf16TextFromEntity(const CVoxelEntity* ent) {
    if (!ent) return {};
    const CVoxelEntitySerialization* ser = ent->m_pProp
        ? CVoxelEntity::GetSerialization(static_cast<uint32_t>(ent->m_pProp->m_iEntityType))
        : nullptr;
    if (!ser) return {};
    for (size_t i = 0; i < ent->m_vecExtraReads.size() && i < ser->m_vecPersistExtra.size(); ++i) {
        const auto& info = ser->m_vecPersistExtra[i];
        const auto& buf = ent->m_vecExtraReads[i];
        if (HasSubTextBars(ser, info, buf.size())) {
            std::string joined;
            for (const auto& sub : ser->m_vecAllExtra) {
                if (sub.flag == 16 && sub.offset >= info.offset &&
                    (sub.offset - info.offset) + sub.size <= buf.size()) {
                    size_t rel = sub.offset - info.offset;
                    size_t maxWChars = sub.size / sizeof(wchar_t);
                    std::wstring ws(reinterpret_cast<const wchar_t*>(buf.data() + rel),
                        wcsnlen(reinterpret_cast<const wchar_t*>(buf.data() + rel), maxWChars));
                    std::string utf8 = WideToUtf8(ws);
                    if (!utf8.empty()) {
                        if (!joined.empty()) joined.push_back('\n');
                        joined += utf8;
                    }
                }
            }
            if (!joined.empty()) return joined;
        } else if ((info.typeHint == "wstr" || info.typeHint == "struct_textbars") && buf.size() >= 2) {
            size_t wcharCount = buf.size() / 2;
            std::wstring ws(reinterpret_cast<const wchar_t*>(buf.data()),
                wcsnlen(reinterpret_cast<const wchar_t*>(buf.data()), wcharCount));
            if (!ws.empty()) return WideToUtf8(ws);
        }
    }
    return {};
}
} // namespace

bool VulkanNavigatorWindow::Open(CVoxelWorld* world,
                                 const std::wstring& assetDir) {
    if (m_running) {
        if (m_hwnd) SetForegroundWindow(m_hwnd);
        return true;
    }
    if (!world || !world->m_bLoaded) {
        SetError("No voxel world is loaded.");
        return false;
    }
    std::string err;
    if (!VulkanLoader::Load(err)) {
        SetError(err);
        return false;
    }

    m_world = world;
    m_worldDirty = false;
    UpdateAssetPaths(assetDir);
    m_hwnd = nullptr;
    m_closeRequested = false;
    m_resized = false;
    m_frameIndex = 0;
    m_needFullRebuild = true;
    m_needMeshRebuild = false;
    m_needLinkLinesRebuild = false;
    m_asyncMeshInFlight = false;
    m_meshGeneration = 0;
    m_cameraInitialized = false;
    m_showHelpMenu = true;
    m_showCatalogMenu = false;
    m_showInspectMenu = false;
    m_pendingConflict = PendingConflictAction{};
    m_undoStack.clear();
    m_redoStack.clear();
    m_propIconCache.clear();
    m_nextIconSlot = 0;
    m_editMode = NavEditMode::Freelook;
    m_lastEditMode = NavEditMode::NormalBuild;
    m_hasInspectTarget = false;
    m_hasLinkSender = false;
    m_activatedCoords.clear();
    m_toastText.clear();
    m_toastTimer = 0.0f;

    HINSTANCE hInst = GetModuleHandleW(nullptr);
    const wchar_t* clsName = L"CSOVoxelVulkanNavWnd";

    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.style = CS_HREDRAW | CS_VREDRAW;
    wc.lpfnWndProc = NavWndProc;
    wc.hInstance = hInst;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.lpszClassName = clsName;
    RegisterClassExW(&wc);

    RECT rc = { 0, 0, 1280, 720 };
    AdjustWindowRect(&rc, WS_OVERLAPPEDWINDOW, FALSE);
    m_hwnd = CreateWindowExW(
        0, clsName, L"CSO Voxel 3D Navigator (Vulkan)",
        WS_OVERLAPPEDWINDOW,
        CW_USEDEFAULT, CW_USEDEFAULT,
        rc.right - rc.left, rc.bottom - rc.top,
        nullptr, nullptr, hInst, this
    );

    if (!m_hwnd) {
        SetError("Failed to create Win32 window for Vulkan navigator.");
        return false;
    }

    // Disable IME inside the 3D viewer window
    ImmAssociateContext(m_hwnd, nullptr);

    if (!InitVulkan(m_hwnd) || !InitImGui()) {
        CleanupVulkan();
        if (m_hwnd && IsWindow(m_hwnd)) {
            DestroyWindow(m_hwnd);
        }
        m_hwnd = nullptr;
        return false;
    }

    m_running = true;
    m_lastFrameTime = std::chrono::steady_clock::now();
    m_nextFrameTime = m_lastFrameTime;
    m_fpsTimer = m_lastFrameTime;
    m_frameCounter = 0;
    m_currentFps = 0.0f;

    RebuildAndUploadWorld();
    m_needFullRebuild = false;
    ShowWindow(m_hwnd, SW_SHOWNOACTIVATE);
    SetMouseLook(false);
    return true;
}

void VulkanNavigatorWindow::Close() {
    SetMouseLook(false);
    m_closeRequested = false;
    m_running = false;
    if (m_asyncMeshInFlight && m_asyncMeshFuture.valid()) {
        m_asyncMeshFuture.wait();
    }
    m_asyncMeshInFlight = false;
    ShutdownImGui();
    CleanupVulkan();
    if (m_hwnd && IsWindow(m_hwnd)) {
        DestroyWindow(m_hwnd);
    }
    m_hwnd = nullptr;
}

void VulkanNavigatorWindow::Tick() {
    if (!m_running || !m_hwnd) return;
    if (m_closeRequested || !IsWindow(m_hwnd)) {
        Close();
        return;
    }

    if (m_fpsLimit > 0) {
        auto frameDur = std::chrono::duration_cast<std::chrono::steady_clock::duration>(
            std::chrono::duration<double>(1.0 / static_cast<double>(m_fpsLimit)));
        auto nowCheck = std::chrono::steady_clock::now();
        if (nowCheck < m_nextFrameTime) {
            auto rem = m_nextFrameTime - nowCheck;
            if (rem > std::chrono::milliseconds(2)) {
                std::this_thread::sleep_for(rem - std::chrono::milliseconds(1));
            }
            while (std::chrono::steady_clock::now() < m_nextFrameTime) {
                std::this_thread::yield();
            }
        }
        m_nextFrameTime = std::chrono::steady_clock::now() + frameDur;
    }

    auto now = std::chrono::steady_clock::now();
    float dt = std::chrono::duration<float>(now - m_lastFrameTime).count();
    m_lastFrameTime = now;
    dt = std::clamp(dt, 0.0001f, 0.1f);
    m_iconUploadsThisFrame = 0;

    if (m_toastTimer > 0.0f) {
        m_toastTimer = std::max(0.0f, m_toastTimer - dt);
    }

    if (m_needFullRebuild) {
        if (m_asyncMeshInFlight && m_asyncMeshFuture.valid()) {
            m_asyncMeshFuture.wait();
            m_asyncMeshInFlight = false;
        }
        m_needFullRebuild = false;
        m_needMeshRebuild = false;
        m_needLinkLinesRebuild = false;
        RebuildAndUploadWorld();
    } else {
        if (m_asyncMeshInFlight && m_asyncMeshFuture.valid() &&
            m_asyncMeshFuture.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
            BuiltWorldMeshData data = m_asyncMeshFuture.get();
            m_asyncMeshInFlight = false;
            if (data.generation == m_meshGeneration) {
                UploadBuiltMesh(data);
            }
        }
        if (m_needMeshRebuild && !m_asyncMeshInFlight) {
            m_needMeshRebuild = false;
            m_needLinkLinesRebuild = false;
            StartAsyncMeshRebuild();
        } else if (m_needLinkLinesRebuild && !m_asyncMeshInFlight) {
            m_needLinkLinesRebuild = false;
            RebuildEntityLinkLinesOnly();
        }
    }

    RenderFrame(dt);
    if (!m_running) {
        Close();
        return;
    }

    ++m_frameCounter;
    float fpsElapsed = std::chrono::duration<float>(now - m_fpsTimer).count();
    if (fpsElapsed >= 0.5f) {
        m_currentFps = m_frameCounter / fpsElapsed;
        m_frameCounter = 0;
        m_fpsTimer = now;

        wchar_t title[320];
        const wchar_t* assetMode = (m_registry.assetDirFound || m_registry.archivesMounted) ? L"Assets: OK" : L"Assets: Fallback";
        const wchar_t* modeW = L"Freelook";
        if (m_editMode == NavEditMode::NormalBuild) modeW = L"Normal";
        else if (m_editMode == NavEditMode::PerBlockBuild) modeW = L"PerBlock";
        else if (m_editMode == NavEditMode::Link) modeW = L"Link";
        else if (m_editMode == NavEditMode::Rotate) modeW = L"Rotate";
        swprintf_s(title,
            L"CSO Voxel 3D Navigator | %.0f FPS | %s | Mode:%s | Prop:%u Rot:%u | F:Freelook R:Mode C:Catalog X:Inspect",
            m_currentFps, assetMode, modeW, m_placePropId, m_placeRot);
        SetWindowTextW(m_hwnd, title);
    }
}

void VulkanNavigatorWindow::UpdateAssetPaths(const std::wstring& assetDir) {
    m_assetDir = assetDir;
    m_needFullRebuild = true;
}

void VulkanNavigatorWindow::SetFov(float deg) {
    m_fovDeg = std::clamp(deg, 30.0f, 120.0f);
}

void VulkanNavigatorWindow::UpdateCursorVisibility(bool hide) {
    if (hide && !m_cursorHidden) {
        while (ShowCursor(FALSE) >= 0) {}
        SetCursor(nullptr);
        m_cursorHidden = true;
    } else if (!hide && m_cursorHidden) {
        while (ShowCursor(TRUE) < 0) {}
        m_cursorHidden = false;
    }
}

void VulkanNavigatorWindow::SetMouseLook(bool active) {
    m_mouseLookActive = active;
    m_ignoreNextMouseMove = true;
    if (!active && m_hwnd && GetCapture() == m_hwnd) {
        ReleaseCapture();
    }
    UpdateCursorVisibility(active && m_hwnd && GetForegroundWindow() == m_hwnd);
}

void VulkanNavigatorWindow::ShowToast(const std::string& msg, float duration) {
    m_toastText = msg;
    m_toastTimer = duration;
}

LRESULT CALLBACK VulkanNavigatorWindow::NavWndProc(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    auto* self = reinterpret_cast<VulkanNavigatorWindow*>(GetWindowLongPtrW(hWnd, GWLP_USERDATA));
    if (msg == WM_NCCREATE) {
        auto* cs = reinterpret_cast<CREATESTRUCTW*>(lParam);
        self = reinterpret_cast<VulkanNavigatorWindow*>(cs->lpCreateParams);
        SetWindowLongPtrW(hWnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
        return DefWindowProcW(hWnd, msg, wParam, lParam);
    }
    if (!self) return DefWindowProcW(hWnd, msg, wParam, lParam);

    bool uiInputActive = !self->m_mouseLookActive || self->m_showHelpMenu || self->m_showCatalogMenu || self->m_showInspectMenu || self->m_pendingConflict.active;
    bool isMouseOrCursorMsg =
        msg == WM_MOUSEMOVE || msg == WM_NCMOUSEMOVE ||
        msg == WM_MOUSELEAVE || msg == WM_NCMOUSELEAVE ||
        (msg >= WM_LBUTTONDOWN && msg <= WM_XBUTTONDBLCLK) ||
        msg == WM_MOUSEWHEEL || msg == WM_MOUSEHWHEEL ||
        msg == WM_SETCURSOR;

    bool wantTextInput = false;
    if (self->m_imguiCtx && (uiInputActive || !isMouseOrCursorMsg)) {
        ImGuiContext* prev = ImGui::GetCurrentContext();
        ImGui::SetCurrentContext(self->m_imguiCtx);
        if (ImGui_ImplWin32_WndProcHandler(hWnd, msg, wParam, lParam)) {
            wantTextInput = ImGui::GetIO().WantTextInput;
            ImGui::SetCurrentContext(prev);
            if (uiInputActive) {
                return true;
            }
        } else {
            wantTextInput = ImGui::GetIO().WantTextInput;
            ImGui::SetCurrentContext(prev);
        }
    }

    switch (msg) {
        case WM_IME_SETCONTEXT:
            return 0;
        case WM_CLOSE:
            self->SetMouseLook(false);
            self->m_closeRequested = true;
            return 0;
        case WM_KILLFOCUS:
            self->SetMouseLook(false);
            break;
        case WM_ACTIVATE:
            if (LOWORD(wParam) == WA_INACTIVE) {
                self->SetMouseLook(false);
            }
            break;
        case WM_SETCURSOR:
            if (!uiInputActive && LOWORD(lParam) == HTCLIENT) {
                SetCursor(nullptr);
                return TRUE;
            }
            break;
        case WM_ENTERSIZEMOVE:
            self->SetMouseLook(false);
            break;
        case WM_SIZE:
            if (wParam != SIZE_MINIMIZED) {
                self->m_pendingWidth = LOWORD(lParam);
                self->m_pendingHeight = HIWORD(lParam);
                self->m_resized = true;
            }
            break;
        case WM_LBUTTONDOWN:
            if (!self->m_showHelpMenu && !self->m_showCatalogMenu && !self->m_showInspectMenu && !self->m_pendingConflict.active) {
                if (!self->m_mouseLookActive) {
                    SetFocus(hWnd);
                    self->SetMouseLook(true);
                } else {
                    self->m_pendingFuncA = true;
                }
            }
            return 0;
        case WM_RBUTTONDOWN:
            if (!self->m_showHelpMenu && !self->m_showCatalogMenu && !self->m_showInspectMenu && !self->m_pendingConflict.active && self->m_mouseLookActive) {
                self->m_pendingFuncB = true;
            }
            return 0;
        case WM_MOUSEWHEEL: {
            if (!self->m_showHelpMenu && !self->m_showCatalogMenu && !self->m_showInspectMenu && !self->m_pendingConflict.active) {
                short delta = GET_WHEEL_DELTA_WPARAM(wParam);
                if (delta > 0) self->m_moveSpeed = std::min(self->m_moveSpeed * 1.25f, 4000.0f);
                else if (delta < 0) self->m_moveSpeed = std::max(self->m_moveSpeed * 0.8f, 40.0f);
            }
            return 0;
        }
        case WM_KEYDOWN: {
            if (wParam == VK_ESCAPE) {
                if (self->m_pendingConflict.active) {
                    self->m_pendingConflict = PendingConflictAction{};
                    self->SetMouseLook(!self->m_showHelpMenu && !self->m_showCatalogMenu && !self->m_showInspectMenu);
                } else if (self->m_showCatalogMenu || self->m_showInspectMenu) {
                    self->m_showCatalogMenu = false;
                    self->m_showInspectMenu = false;
                    self->SetMouseLook(!self->m_showHelpMenu);
                } else {
                    self->m_showHelpMenu = !self->m_showHelpMenu;
                    self->SetMouseLook(!self->m_showHelpMenu);
                }
                return 0;
            }
            if (wantTextInput) return 0;

            bool ctrlDown = (GetKeyState(VK_CONTROL) & 0x8000) != 0;
            if (ctrlDown && wParam == 'Z') {
                self->Undo();
                return 0;
            }
            if (ctrlDown && wParam == 'Y') {
                self->Redo();
                return 0;
            }

            if (wParam == 'C') {
                self->m_showCatalogMenu = !self->m_showCatalogMenu;
                if (self->m_showCatalogMenu) self->m_showHelpMenu = false;
                self->SetMouseLook(!self->m_showHelpMenu && !self->m_showCatalogMenu && !self->m_showInspectMenu && !self->m_pendingConflict.active);
            } else if (wParam == 'X') {
                self->m_showInspectMenu = !self->m_showInspectMenu;
                if (self->m_showInspectMenu) {
                    self->m_showHelpMenu = false;
                    self->m_hasInspectTarget = self->m_hasHover;
                    if (self->m_hasHover) {
                        if (self->m_editMode == NavEditMode::PerBlockBuild) {
                            self->m_inspectCoords = self->m_hoverHit;
                        } else {
                            vxl3_t root{};
                            CVoxelProp* rp = nullptr;
                            uint16_t rr = 0;
                            if (self->m_world && self->m_world->ResolveMultiBlockRoot(self->m_hoverHit, root, rp, rr))
                                self->m_inspectCoords = root;
                            else
                                self->m_inspectCoords = self->m_hoverHit;
                        }
                    }
                }
                self->SetMouseLook(!self->m_showHelpMenu && !self->m_showCatalogMenu && !self->m_showInspectMenu && !self->m_pendingConflict.active);
            } else if (wParam == VK_TAB && !self->m_showHelpMenu && !self->m_showCatalogMenu && !self->m_showInspectMenu && !self->m_pendingConflict.active) {
                self->SetMouseLook(!self->m_mouseLookActive);
            } else if (wParam == 'R') {
                self->m_editMode = static_cast<NavEditMode>((static_cast<int>(self->m_editMode) + 1) % 5);
                if (self->m_editMode != NavEditMode::Freelook)
                    self->m_lastEditMode = self->m_editMode;
                self->m_hasLinkSender = false;
                self->ShowToast(std::string("Mode: ") + GetEditModeName(self->m_editMode), 2.0f);
            } else if (wParam == 'F') {
                if (self->m_editMode == NavEditMode::Freelook) {
                    self->m_editMode = self->m_lastEditMode;
                } else {
                    self->m_lastEditMode = self->m_editMode;
                    self->m_editMode = NavEditMode::Freelook;
                }
                self->m_hasLinkSender = false;
                self->ShowToast(std::string("Mode: ") + GetEditModeName(self->m_editMode), 2.0f);
            } else if (wParam == 'B') {
                self->SetFullbright(!self->m_fullbright);
                self->ShowToast(self->m_fullbright ? "Fullbright: ON" : "Fullbright: OFF", 2.0f);
            } else if (wParam == 'E') {
                self->m_pendingActivate = true;
            } else if (wParam == 'G') {
                self->m_pendingEyedrop = true;
            } else if (wParam == 'M') {
                self->m_editMode = (self->m_editMode == NavEditMode::PerBlockBuild)
                    ? NavEditMode::NormalBuild
                    : NavEditMode::PerBlockBuild;
                self->m_lastEditMode = self->m_editMode;
                self->m_hasLinkSender = false;
                self->ShowToast(std::string("Mode: ") + GetEditModeName(self->m_editMode), 2.0f);
            } else if (wParam == 'L') {
                self->m_showEntityLinks = !self->m_showEntityLinks;
            } else if (wParam == 'K') {
                self->m_showSkybox = !self->m_showSkybox;
            } else if (wParam == VK_HOME) {
                self->ResetCameraToWorld();
            } else if (wParam == VK_OEM_4) { // '['
                for (int step = 0; step < 4096; ++step) {
                    self->m_placePropId = (self->m_placePropId <= 1) ? 4095 : (self->m_placePropId - 1);
                    if (CVoxelProp::GetVoxelProp(self->m_placePropId)) break;
                }
            } else if (wParam == VK_OEM_6) { // ']'
                for (int step = 0; step < 4096; ++step) {
                    self->m_placePropId = (self->m_placePropId >= 4095) ? 1 : (self->m_placePropId + 1);
                    if (CVoxelProp::GetVoxelProp(self->m_placePropId)) break;
                }
            }
            return 0;
        }
    }
    return DefWindowProcW(hWnd, msg, wParam, lParam);
}

bool VulkanNavigatorWindow::InitVulkan(HWND hwnd) {
    VkApplicationInfo appInfo{};
    appInfo.sType = VK_STRUCTURE_TYPE_APPLICATION_INFO;
    appInfo.pApplicationName = "CSOVoxelUI";
    appInfo.applicationVersion = VK_MAKE_VERSION(1, 0, 0);
    appInfo.pEngineName = "CSOVoxelVulkan";
    appInfo.engineVersion = VK_MAKE_VERSION(1, 0, 0);
    appInfo.apiVersion = VK_API_VERSION_1_0;

    const char* instExts[] = { "VK_KHR_surface", "VK_KHR_win32_surface" };
    VkInstanceCreateInfo ici{};
    ici.sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO;
    ici.pApplicationInfo = &appInfo;
    ici.enabledExtensionCount = 2;
    ici.ppEnabledExtensionNames = instExts;

    if (vkCreateInstance(&ici, nullptr, &m_instance) != VK_SUCCESS) {
        SetError("vkCreateInstance failed.");
        return false;
    }

    std::string err;
    if (!VulkanLoader::LoadInstance(m_instance, err)) {
        SetError(err);
        return false;
    }

    VkWin32SurfaceCreateInfoKHR sci{};
    sci.sType = VK_STRUCTURE_TYPE_WIN32_SURFACE_CREATE_INFO_KHR;
    sci.hinstance = GetModuleHandleW(nullptr);
    sci.hwnd = hwnd;
    if (vkCreateWin32SurfaceKHR(m_instance, &sci, nullptr, &m_surface) != VK_SUCCESS) {
        SetError("vkCreateWin32SurfaceKHR failed.");
        return false;
    }

    uint32_t gpuCount = 0;
    vkEnumeratePhysicalDevices(m_instance, &gpuCount, nullptr);
    if (gpuCount == 0) {
        SetError("No Vulkan physical devices found.");
        return false;
    }
    std::vector<VkPhysicalDevice> gpus(gpuCount);
    vkEnumeratePhysicalDevices(m_instance, &gpuCount, gpus.data());

    int bestScore = -1;
    for (VkPhysicalDevice gpu : gpus) {
        VkPhysicalDeviceProperties props{};
        vkGetPhysicalDeviceProperties(gpu, &props);

        uint32_t qCount = 0;
        vkGetPhysicalDeviceQueueFamilyProperties(gpu, &qCount, nullptr);
        std::vector<VkQueueFamilyProperties> qProps(qCount);
        vkGetPhysicalDeviceQueueFamilyProperties(gpu, &qCount, qProps.data());

        for (uint32_t q = 0; q < qCount; ++q) {
            VkBool32 present = VK_FALSE;
            vkGetPhysicalDeviceSurfaceSupportKHR(gpu, q, m_surface, &present);
            if ((qProps[q].queueFlags & (VK_QUEUE_GRAPHICS_BIT | VK_QUEUE_COMPUTE_BIT)) ==
                (VK_QUEUE_GRAPHICS_BIT | VK_QUEUE_COMPUTE_BIT) && present) {
                int score = (props.deviceType == VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU) ? 100 : 10;
                if (score > bestScore) {
                    bestScore = score;
                    m_physDevice = gpu;
                    m_physProps = props;
                    m_graphicsFamily = q;
                }
                break;
            }
        }
    }

    if (m_physDevice == VK_NULL_HANDLE) {
        SetError("No Vulkan GPU supports graphics + compute + presentation.");
        return false;
    }

    float qPrio = 1.0f;
    VkDeviceQueueCreateInfo qci{};
    qci.sType = VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO;
    qci.queueFamilyIndex = m_graphicsFamily;
    qci.queueCount = 1;
    qci.pQueuePriorities = &qPrio;

    const char* devExts[] = { "VK_KHR_swapchain" };
    VkDeviceCreateInfo dci{};
    dci.sType = VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO;
    dci.queueCreateInfoCount = 1;
    dci.pQueueCreateInfos = &qci;
    dci.enabledExtensionCount = 1;
    dci.ppEnabledExtensionNames = devExts;

    if (vkCreateDevice(m_physDevice, &dci, nullptr, &m_device) != VK_SUCCESS) {
        SetError("vkCreateDevice failed.");
        return false;
    }
    if (!VulkanLoader::LoadDevice(m_device, err)) {
        SetError(err);
        return false;
    }
    vkGetDeviceQueue(m_device, m_graphicsFamily, 0, &m_graphicsQueue);

    VkFormatProperties d32Props{};
    vkGetPhysicalDeviceFormatProperties(m_physDevice, VK_FORMAT_D32_SFLOAT, &d32Props);
    if (d32Props.optimalTilingFeatures & VK_FORMAT_FEATURE_DEPTH_STENCIL_ATTACHMENT_BIT) {
        m_depthFormat = VK_FORMAT_D32_SFLOAT;
    } else {
        m_depthFormat = VK_FORMAT_D24_UNORM_S8_UINT;
    }

    VkCommandPoolCreateInfo cpci{};
    cpci.sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO;
    cpci.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
    cpci.queueFamilyIndex = m_graphicsFamily;
    if (vkCreateCommandPool(m_device, &cpci, nullptr, &m_cmdPool) != VK_SUCCESS) {
        SetError("vkCreateCommandPool failed.");
        return false;
    }

    VkCommandBufferAllocateInfo cbai{};
    cbai.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO;
    cbai.commandPool = m_cmdPool;
    cbai.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
    cbai.commandBufferCount = MAX_FRAMES_IN_FLIGHT;
    if (vkAllocateCommandBuffers(m_device, &cbai, m_cmdBuffers) != VK_SUCCESS) {
        SetError("vkAllocateCommandBuffers failed.");
        return false;
    }

    VkSemaphoreCreateInfo semInfo{ VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO };
    VkFenceCreateInfo fenceInfo{ VK_STRUCTURE_TYPE_FENCE_CREATE_INFO };
    fenceInfo.flags = VK_FENCE_CREATE_SIGNALED_BIT;
    for (uint32_t i = 0; i < MAX_FRAMES_IN_FLIGHT; ++i) {
        if (vkCreateSemaphore(m_device, &semInfo, nullptr, &m_imgAvailSem[i]) != VK_SUCCESS ||
            vkCreateSemaphore(m_device, &semInfo, nullptr, &m_renderDoneSem[i]) != VK_SUCCESS ||
            vkCreateFence(m_device, &fenceInfo, nullptr, &m_inFlightFences[i]) != VK_SUCCESS) {
            SetError("Failed to create synchronization primitives.");
            return false;
        }
    }

    RECT clientRc{};
    GetClientRect(hwnd, &clientRc);
    uint32_t w = std::max<uint32_t>(1, clientRc.right - clientRc.left);
    uint32_t h = std::max<uint32_t>(1, clientRc.bottom - clientRc.top);
    if (!CreateSwapchainAndTargets(w, h)) {
        return false;
    }
    if (!CreatePipelinesAndDescriptors()) {
        return false;
    }

    VkSamplerCreateInfo sampInfo{};
    sampInfo.sType = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO;
    sampInfo.magFilter = VK_FILTER_NEAREST;
    sampInfo.minFilter = VK_FILTER_LINEAR;
    sampInfo.mipmapMode = VK_SAMPLER_MIPMAP_MODE_NEAREST;
    sampInfo.addressModeU = VK_SAMPLER_ADDRESS_MODE_REPEAT;
    sampInfo.addressModeV = VK_SAMPLER_ADDRESS_MODE_REPEAT;
    sampInfo.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    sampInfo.maxLod = 1.0f;
    if (vkCreateSampler(m_device, &sampInfo, nullptr, &m_texSampler) != VK_SUCCESS) {
        SetError("vkCreateSampler failed.");
        return false;
    }

    for (uint32_t i = 0; i < MAX_FRAMES_IN_FLIGHT; ++i) {
        VkDeviceSize hbSize = 256 * sizeof(LineVertex);
        if (!CreateBuffer(hbSize, VK_BUFFER_USAGE_VERTEX_BUFFER_BIT,
                          VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT,
                          m_hoverBoxLineBuf[i])) {
            SetError("Failed to create hover box vertex buffer.");
            return false;
        }
        if (vkMapMemory(m_device, m_hoverBoxLineBuf[i].memory, 0, hbSize, 0, &m_hoverBoxMapped[i]) != VK_SUCCESS ||
            !m_hoverBoxMapped[i]) {
            SetError("Failed to map hover box vertex buffer.");
            return false;
        }

        VkDeviceSize hfSize = 512 * sizeof(LineVertex);
        if (!CreateBuffer(hfSize, VK_BUFFER_USAGE_VERTEX_BUFFER_BIT,
                          VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT,
                          m_hoverFaceBuf[i])) {
            SetError("Failed to create hover face vertex buffer.");
            return false;
        }
        if (vkMapMemory(m_device, m_hoverFaceBuf[i].memory, 0, hfSize, 0, &m_hoverFaceMapped[i]) != VK_SUCCESS ||
            !m_hoverFaceMapped[i]) {
            SetError("Failed to map hover face vertex buffer.");
            return false;
        }
    }

    if (!InitUiIconAtlas()) {
        SetError("Failed to initialize UI icon atlas.");
        return false;
    }

    return true;
}

bool VulkanNavigatorWindow::CreateSwapchainAndTargets(uint32_t width, uint32_t height, VkSwapchainKHR oldSwapchain) {
    VkSurfaceCapabilitiesKHR caps{};
    vkGetPhysicalDeviceSurfaceCapabilitiesKHR(m_physDevice, m_surface, &caps);

    uint32_t fmtCount = 0;
    vkGetPhysicalDeviceSurfaceFormatsKHR(m_physDevice, m_surface, &fmtCount, nullptr);
    std::vector<VkSurfaceFormatKHR> fmts(fmtCount);
    vkGetPhysicalDeviceSurfaceFormatsKHR(m_physDevice, m_surface, &fmtCount, fmts.data());
    if (fmts.empty()) {
        SetError("No surface formats available.");
        return false;
    }

    VkSurfaceFormatKHR chosenFmt = fmts[0];
    for (const auto& f : fmts) {
        if (f.format == VK_FORMAT_B8G8R8A8_UNORM && f.colorSpace == VK_COLOR_SPACE_SRGB_NONLINEAR_KHR) {
            chosenFmt = f;
            break;
        }
    }
    m_swapchainFormat = chosenFmt.format;

    VkExtent2D extent = caps.currentExtent;
    if (extent.width == 0xFFFFFFFFu) {
        extent.width = std::clamp(width, caps.minImageExtent.width, caps.maxImageExtent.width);
        extent.height = std::clamp(height, caps.minImageExtent.height, caps.maxImageExtent.height);
    }
    if (extent.width == 0 || extent.height == 0) {
        return false;
    }
    m_swapchainExtent = extent;

    uint32_t imgCount = caps.minImageCount + 1;
    if (caps.maxImageCount > 0 && imgCount > caps.maxImageCount) {
        imgCount = caps.maxImageCount;
    }

    VkPresentModeKHR presentMode = VK_PRESENT_MODE_FIFO_KHR;
    uint32_t pmCount = 0;
    if (vkGetPhysicalDeviceSurfacePresentModesKHR(m_physDevice, m_surface, &pmCount, nullptr) == VK_SUCCESS && pmCount > 0) {
        std::vector<VkPresentModeKHR> pms(pmCount);
        vkGetPhysicalDeviceSurfacePresentModesKHR(m_physDevice, m_surface, &pmCount, pms.data());
        for (VkPresentModeKHR pm : pms) {
            if (pm == VK_PRESENT_MODE_MAILBOX_KHR) {
                presentMode = VK_PRESENT_MODE_MAILBOX_KHR;
                break;
            }
        }
    }

    VkSwapchainCreateInfoKHR scInfo{};
    scInfo.sType = VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR;
    scInfo.surface = m_surface;
    scInfo.minImageCount = imgCount;
    scInfo.imageFormat = chosenFmt.format;
    scInfo.imageColorSpace = chosenFmt.colorSpace;
    scInfo.imageExtent = extent;
    scInfo.imageArrayLayers = 1;
    scInfo.imageUsage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT;
    scInfo.imageSharingMode = VK_SHARING_MODE_EXCLUSIVE;
    scInfo.preTransform = caps.currentTransform;
    scInfo.compositeAlpha = VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR;
    scInfo.presentMode = presentMode;
    scInfo.clipped = VK_TRUE;
    scInfo.oldSwapchain = oldSwapchain;

    if (vkCreateSwapchainKHR(m_device, &scInfo, nullptr, &m_swapchain) != VK_SUCCESS) {
        SetError("vkCreateSwapchainKHR failed.");
        return false;
    }

    uint32_t scImgCount = 0;
    vkGetSwapchainImagesKHR(m_device, m_swapchain, &scImgCount, nullptr);
    m_swapchainImages.resize(scImgCount);
    vkGetSwapchainImagesKHR(m_device, m_swapchain, &scImgCount, m_swapchainImages.data());

    m_swapchainViews.resize(scImgCount);
    for (uint32_t i = 0; i < scImgCount; ++i) {
        VkImageViewCreateInfo ivci{};
        ivci.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
        ivci.image = m_swapchainImages[i];
        ivci.viewType = VK_IMAGE_VIEW_TYPE_2D;
        ivci.format = m_swapchainFormat;
        ivci.subresourceRange = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 };
        if (vkCreateImageView(m_device, &ivci, nullptr, &m_swapchainViews[i]) != VK_SUCCESS) {
            SetError("vkCreateImageView failed for swapchain.");
            return false;
        }
    }

    // Depth image
    VkImageCreateInfo dci{};
    dci.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO;
    dci.imageType = VK_IMAGE_TYPE_2D;
    dci.format = m_depthFormat;
    dci.extent = { extent.width, extent.height, 1 };
    dci.mipLevels = 1;
    dci.arrayLayers = 1;
    dci.samples = VK_SAMPLE_COUNT_1_BIT;
    dci.tiling = VK_IMAGE_TILING_OPTIMAL;
    dci.usage = VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT;
    dci.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    if (vkCreateImage(m_device, &dci, nullptr, &m_depthImage) != VK_SUCCESS) {
        SetError("Failed to create depth image.");
        return false;
    }

    VkMemoryRequirements memReq{};
    vkGetImageMemoryRequirements(m_device, m_depthImage, &memReq);
    VkMemoryAllocateInfo mai{};
    mai.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
    mai.allocationSize = memReq.size;
    mai.memoryTypeIndex = FindMemoryType(memReq.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
    if (vkAllocateMemory(m_device, &mai, nullptr, &m_depthMemory) != VK_SUCCESS) {
        SetError("Failed to allocate depth image memory.");
        return false;
    }
    vkBindImageMemory(m_device, m_depthImage, m_depthMemory, 0);

    VkImageViewCreateInfo divci{};
    divci.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
    divci.image = m_depthImage;
    divci.viewType = VK_IMAGE_VIEW_TYPE_2D;
    divci.format = m_depthFormat;
    divci.subresourceRange = { VK_IMAGE_ASPECT_DEPTH_BIT, 0, 1, 0, 1 };
    if (vkCreateImageView(m_device, &divci, nullptr, &m_depthView) != VK_SUCCESS) {
        SetError("Failed to create depth image view.");
        return false;
    }

    if (m_renderPass == VK_NULL_HANDLE) {
        VkAttachmentDescription atts[2]{};
        atts[0].format = m_swapchainFormat;
        atts[0].samples = VK_SAMPLE_COUNT_1_BIT;
        atts[0].loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
        atts[0].storeOp = VK_ATTACHMENT_STORE_OP_STORE;
        atts[0].stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
        atts[0].stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
        atts[0].initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
        atts[0].finalLayout = VK_IMAGE_LAYOUT_PRESENT_SRC_KHR;

        atts[1].format = m_depthFormat;
        atts[1].samples = VK_SAMPLE_COUNT_1_BIT;
        atts[1].loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
        atts[1].storeOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
        atts[1].stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
        atts[1].stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
        atts[1].initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
        atts[1].finalLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;

        VkAttachmentReference colorRef{ 0, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL };
        VkAttachmentReference depthRef{ 1, VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL };

        VkSubpassDescription sub{};
        sub.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS;
        sub.colorAttachmentCount = 1;
        sub.pColorAttachments = &colorRef;
        sub.pDepthStencilAttachment = &depthRef;

        VkSubpassDependency dep{};
        dep.srcSubpass = VK_SUBPASS_EXTERNAL;
        dep.dstSubpass = 0;
        dep.srcStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT | VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT;
        dep.dstStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT | VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT;
        dep.dstAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT | VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;

        VkRenderPassCreateInfo rpci{};
        rpci.sType = VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO;
        rpci.attachmentCount = 2;
        rpci.pAttachments = atts;
        rpci.subpassCount = 1;
        rpci.pSubpasses = &sub;
        rpci.dependencyCount = 1;
        rpci.pDependencies = &dep;
        if (vkCreateRenderPass(m_device, &rpci, nullptr, &m_renderPass) != VK_SUCCESS) {
            SetError("vkCreateRenderPass failed.");
            return false;
        }
    }

    m_framebuffers.resize(scImgCount);
    for (uint32_t i = 0; i < scImgCount; ++i) {
        VkImageView attachments[2] = { m_swapchainViews[i], m_depthView };
        VkFramebufferCreateInfo fbci{};
        fbci.sType = VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO;
        fbci.renderPass = m_renderPass;
        fbci.attachmentCount = 2;
        fbci.pAttachments = attachments;
        fbci.width = extent.width;
        fbci.height = extent.height;
        fbci.layers = 1;
        if (vkCreateFramebuffer(m_device, &fbci, nullptr, &m_framebuffers[i]) != VK_SUCCESS) {
            SetError("vkCreateFramebuffer failed.");
            return false;
        }
    }
    return true;
}

bool VulkanNavigatorWindow::RecreateSwapchain(uint32_t width, uint32_t height) {
    if (width == 0 || height == 0 || m_device == VK_NULL_HANDLE) return false;
    vkDeviceWaitIdle(m_device);

    VkSwapchainKHR oldSwapchain = m_swapchain;
    m_swapchain = VK_NULL_HANDLE;
    DestroySwapchainAndTargets();

    bool ok = CreateSwapchainAndTargets(width, height, oldSwapchain);
    if (oldSwapchain != VK_NULL_HANDLE) {
        vkDestroySwapchainKHR(m_device, oldSwapchain, nullptr);
    }
    if (!ok) return false;

    VkSemaphoreCreateInfo semInfo{ VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO };
    VkFenceCreateInfo fenceInfo{ VK_STRUCTURE_TYPE_FENCE_CREATE_INFO };
    fenceInfo.flags = VK_FENCE_CREATE_SIGNALED_BIT;
    for (uint32_t i = 0; i < MAX_FRAMES_IN_FLIGHT; ++i) {
        if (m_imgAvailSem[i] != VK_NULL_HANDLE) vkDestroySemaphore(m_device, m_imgAvailSem[i], nullptr);
        if (m_renderDoneSem[i] != VK_NULL_HANDLE) vkDestroySemaphore(m_device, m_renderDoneSem[i], nullptr);
        if (m_inFlightFences[i] != VK_NULL_HANDLE) vkDestroyFence(m_device, m_inFlightFences[i], nullptr);
        vkCreateSemaphore(m_device, &semInfo, nullptr, &m_imgAvailSem[i]);
        vkCreateSemaphore(m_device, &semInfo, nullptr, &m_renderDoneSem[i]);
        vkCreateFence(m_device, &fenceInfo, nullptr, &m_inFlightFences[i]);
    }
    m_frameIndex = 0;
    return true;
}

void VulkanNavigatorWindow::DestroySwapchainAndTargets() {
    for (auto fb : m_framebuffers) {
        if (fb != VK_NULL_HANDLE) vkDestroyFramebuffer(m_device, fb, nullptr);
    }
    m_framebuffers.clear();
    if (m_depthView != VK_NULL_HANDLE) { vkDestroyImageView(m_device, m_depthView, nullptr); m_depthView = VK_NULL_HANDLE; }
    if (m_depthImage != VK_NULL_HANDLE) { vkDestroyImage(m_device, m_depthImage, nullptr); m_depthImage = VK_NULL_HANDLE; }
    if (m_depthMemory != VK_NULL_HANDLE) { vkFreeMemory(m_device, m_depthMemory, nullptr); m_depthMemory = VK_NULL_HANDLE; }
    for (auto v : m_swapchainViews) {
        if (v != VK_NULL_HANDLE) vkDestroyImageView(m_device, v, nullptr);
    }
    m_swapchainViews.clear();
    m_swapchainImages.clear();
    if (m_swapchain != VK_NULL_HANDLE) { vkDestroySwapchainKHR(m_device, m_swapchain, nullptr); m_swapchain = VK_NULL_HANDLE; }
}

bool VulkanNavigatorWindow::CreatePipelinesAndDescriptors() {
    VkDescriptorSetLayoutBinding cullBindings[2]{};
    cullBindings[0] = { 0, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, VK_SHADER_STAGE_COMPUTE_BIT | VK_SHADER_STAGE_VERTEX_BIT, nullptr };
    cullBindings[1] = { 1, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, VK_SHADER_STAGE_COMPUTE_BIT, nullptr };
    VkDescriptorSetLayoutCreateInfo cullLci{ VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO, nullptr, 0, 2, cullBindings };
    if (vkCreateDescriptorSetLayout(m_device, &cullLci, nullptr, &m_cullSetLayout) != VK_SUCCESS) return false;

    VkDescriptorSetLayoutBinding mdlBinding{ 0, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, VK_SHADER_STAGE_VERTEX_BIT, nullptr };
    VkDescriptorSetLayoutCreateInfo mdlLci{ VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO, nullptr, 0, 1, &mdlBinding };
    if (vkCreateDescriptorSetLayout(m_device, &mdlLci, nullptr, &m_mdlSetLayout) != VK_SUCCESS) return false;

    VkDescriptorSetLayoutBinding texBinding{ 0, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr };
    VkDescriptorSetLayoutCreateInfo texLci{ VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO, nullptr, 0, 1, &texBinding };
    if (vkCreateDescriptorSetLayout(m_device, &texLci, nullptr, &m_texSetLayout) != VK_SUCCESS) return false;

    VkDescriptorPoolSize poolSizes[2] = {
        { VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 4 },
        { VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 6 }
    };
    VkDescriptorPoolCreateInfo dpci{ VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO, nullptr, 0, 10, 2, poolSizes };
    if (vkCreateDescriptorPool(m_device, &dpci, nullptr, &m_descPool) != VK_SUCCESS) return false;

    VkDescriptorSetLayout layouts[5] = { m_cullSetLayout, m_mdlSetLayout, m_texSetLayout, m_texSetLayout, m_texSetLayout };
    VkDescriptorSet sets[5]{};
    VkDescriptorSetAllocateInfo dsai{ VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO, nullptr, m_descPool, 5, layouts };
    if (vkAllocateDescriptorSets(m_device, &dsai, sets) != VK_SUCCESS) return false;
    m_cullDescSet = sets[0];
    m_mdlDescSet = sets[1];
    m_texDescSet = sets[2];
    m_uiDescSet = sets[3];
    m_uiIconAtlasDescSet = sets[4];

    auto createShader = [&](const uint32_t* code, size_t byteSize) -> VkShaderModule {
        VkShaderModuleCreateInfo smci{ VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO, nullptr, 0, byteSize, code };
        VkShaderModule mod = VK_NULL_HANDLE;
        vkCreateShaderModule(m_device, &smci, nullptr, &mod);
        return mod;
    };

    VkShaderModule cullMod = createShader(kCullCompSpirv, sizeof(kCullCompSpirv));
    VkShaderModule voxVertMod = createShader(kVoxelVertSpirv, sizeof(kVoxelVertSpirv));
    VkShaderModule voxFragMod = createShader(kVoxelFragSpirv, sizeof(kVoxelFragSpirv));
    VkShaderModule mdlVertMod = createShader(kMdlVertSpirv, sizeof(kMdlVertSpirv));
    VkShaderModule mdlFragMod = createShader(kMdlFragSpirv, sizeof(kMdlFragSpirv));
    VkShaderModule spVertMod = createShader(kSpecialVoxelVertSpirv, sizeof(kSpecialVoxelVertSpirv));
    VkShaderModule spFragMod = createShader(kSpecialVoxelFragSpirv, sizeof(kSpecialVoxelFragSpirv));
    VkShaderModule spCutoutFragMod = createShader(kSpecialVoxelCutoutFragSpirv, sizeof(kSpecialVoxelCutoutFragSpirv));
    VkShaderModule bbVertMod = createShader(kBillboardVertSpirv, sizeof(kBillboardVertSpirv));
    VkShaderModule bbFragMod = createShader(kBillboardFragSpirv, sizeof(kBillboardFragSpirv));
    VkShaderModule bbCutoutFragMod = createShader(kBillboardCutoutFragSpirv, sizeof(kBillboardCutoutFragSpirv));
    VkShaderModule skyVertMod = createShader(kSkyboxVertSpirv, sizeof(kSkyboxVertSpirv));
    VkShaderModule skyFragMod = createShader(kSkyboxFragSpirv, sizeof(kSkyboxFragSpirv));
    VkShaderModule lineVertMod = createShader(kLineVertSpirv, sizeof(kLineVertSpirv));
    VkShaderModule lineFragMod = createShader(kLineFragSpirv, sizeof(kLineFragSpirv));
    VkShaderModule uiVertMod = createShader(kUiVertSpirv, sizeof(kUiVertSpirv));
    VkShaderModule uiFragMod = createShader(kUiFragSpirv, sizeof(kUiFragSpirv));

    if (!cullMod || !voxVertMod || !voxFragMod || !mdlVertMod || !mdlFragMod ||
        !spVertMod || !spFragMod || !spCutoutFragMod || !bbVertMod || !bbFragMod || !bbCutoutFragMod ||
        !skyVertMod || !skyFragMod || !lineVertMod || !lineFragMod ||
        !uiVertMod || !uiFragMod) {
        SetError("Failed to create Vulkan shader modules.");
        return false;
    }

    // 1. Compute culling pipeline
    VkPushConstantRange cullPc{ VK_SHADER_STAGE_COMPUTE_BIT, 0, 100 };
    VkPipelineLayoutCreateInfo cullPlci{ VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO, nullptr, 0, 1, &m_cullSetLayout, 1, &cullPc };
    vkCreatePipelineLayout(m_device, &cullPlci, nullptr, &m_cullPipeLayout);

    VkComputePipelineCreateInfo cpci{};
    cpci.sType = VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO;
    cpci.stage = { VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, nullptr, 0, VK_SHADER_STAGE_COMPUTE_BIT, cullMod, "main", nullptr };
    cpci.layout = m_cullPipeLayout;
    if (vkCreateComputePipelines(m_device, VK_NULL_HANDLE, 1, &cpci, nullptr, &m_cullPipeline) != VK_SUCCESS) {
        SetError("Failed to create compute culling pipeline.");
        return false;
    }

    VkPipelineInputAssemblyStateCreateInfo ia{ VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO, nullptr, 0, VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST, VK_FALSE };
    VkPipelineViewportStateCreateInfo vp{ VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO, nullptr, 0, 1, nullptr, 1, nullptr };
    VkPipelineRasterizationStateCreateInfo rast{};
    rast.sType = VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO;
    rast.polygonMode = VK_POLYGON_MODE_FILL;
    rast.cullMode = VK_CULL_MODE_BACK_BIT;
    rast.frontFace = VK_FRONT_FACE_COUNTER_CLOCKWISE;
    rast.lineWidth = 1.0f;

    VkPipelineMultisampleStateCreateInfo ms{};
    ms.sType = VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO;
    ms.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;

    VkPipelineDepthStencilStateCreateInfo ds{};
    ds.sType = VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO;
    ds.depthTestEnable = VK_TRUE;
    ds.depthWriteEnable = VK_TRUE;
    ds.depthCompareOp = VK_COMPARE_OP_LESS;

    VkPipelineColorBlendAttachmentState cba{};
    cba.colorWriteMask = VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT |
                         VK_COLOR_COMPONENT_B_BIT | VK_COLOR_COMPONENT_A_BIT;
    VkPipelineColorBlendStateCreateInfo cb{};
    cb.sType = VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO;
    cb.attachmentCount = 1;
    cb.pAttachments = &cba;

    VkDynamicState dynStates[2] = { VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR };
    VkPipelineDynamicStateCreateInfo dyn{ VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO, nullptr, 0, 2, dynStates };
    VkPushConstantRange gfxPc{ VK_SHADER_STAGE_VERTEX_BIT, 0, 64 };

    // 2. Voxel graphics pipeline
    VkDescriptorSetLayout voxLayouts[2] = { m_cullSetLayout, m_texSetLayout };
    VkPipelineLayoutCreateInfo voxPlci{ VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO, nullptr, 0, 2, voxLayouts, 1, &gfxPc };
    vkCreatePipelineLayout(m_device, &voxPlci, nullptr, &m_voxelPipeLayout);

    VkVertexInputBindingDescription voxBind{ 0, sizeof(PackedVoxelVertex), VK_VERTEX_INPUT_RATE_VERTEX };
    VkVertexInputAttributeDescription voxAttrs[2] = {
        { 0, 0, VK_FORMAT_R32_UINT, offsetof(PackedVoxelVertex, data0) },
        { 1, 0, VK_FORMAT_R32_UINT, offsetof(PackedVoxelVertex, data1) }
    };
    VkPipelineVertexInputStateCreateInfo voxVi{ VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO, nullptr, 0, 1, &voxBind, 2, voxAttrs };
    VkPipelineShaderStageCreateInfo voxStages[2] = {
        { VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, nullptr, 0, VK_SHADER_STAGE_VERTEX_BIT, voxVertMod, "main", nullptr },
        { VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, nullptr, 0, VK_SHADER_STAGE_FRAGMENT_BIT, voxFragMod, "main", nullptr }
    };
    VkGraphicsPipelineCreateInfo voxGp{};
    voxGp.sType = VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO;
    voxGp.stageCount = 2;
    voxGp.pStages = voxStages;
    voxGp.pVertexInputState = &voxVi;
    voxGp.pInputAssemblyState = &ia;
    voxGp.pViewportState = &vp;
    voxGp.pRasterizationState = &rast;
    voxGp.pMultisampleState = &ms;
    voxGp.pDepthStencilState = &ds;
    voxGp.pColorBlendState = &cb;
    voxGp.pDynamicState = &dyn;
    voxGp.layout = m_voxelPipeLayout;
    voxGp.renderPass = m_renderPass;
    if (vkCreateGraphicsPipelines(m_device, VK_NULL_HANDLE, 1, &voxGp, nullptr, &m_voxelPipeline) != VK_SUCCESS) {
        SetError("Failed to create voxel graphics pipeline.");
        return false;
    }

    // 3. MDL graphics pipeline
    VkDescriptorSetLayout mdlLayouts[2] = { m_mdlSetLayout, m_texSetLayout };
    VkPipelineLayoutCreateInfo mdlPlci{ VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO, nullptr, 0, 2, mdlLayouts, 1, &gfxPc };
    vkCreatePipelineLayout(m_device, &mdlPlci, nullptr, &m_mdlPipeLayout);

    VkVertexInputBindingDescription mdlBind{ 0, sizeof(MdlVertex), VK_VERTEX_INPUT_RATE_VERTEX };
    VkVertexInputAttributeDescription mdlAttrs[4] = {
        { 0, 0, VK_FORMAT_R32G32B32_SFLOAT, offsetof(MdlVertex, pos) },
        { 1, 0, VK_FORMAT_R32G32B32_SFLOAT, offsetof(MdlVertex, normal) },
        { 2, 0, VK_FORMAT_R32G32_SFLOAT,    offsetof(MdlVertex, uv) },
        { 3, 0, VK_FORMAT_R32_UINT,         offsetof(MdlVertex, texID) }
    };
    VkPipelineVertexInputStateCreateInfo mdlVi{ VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO, nullptr, 0, 1, &mdlBind, 4, mdlAttrs };
    VkPipelineShaderStageCreateInfo mdlStages[2] = {
        { VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, nullptr, 0, VK_SHADER_STAGE_VERTEX_BIT, mdlVertMod, "main", nullptr },
        { VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, nullptr, 0, VK_SHADER_STAGE_FRAGMENT_BIT, mdlFragMod, "main", nullptr }
    };
    VkGraphicsPipelineCreateInfo mdlGp = voxGp;
    mdlGp.pStages = mdlStages;
    mdlGp.pVertexInputState = &mdlVi;
    mdlGp.layout = m_mdlPipeLayout;
    VkPipelineRasterizationStateCreateInfo rastNoCull = rast;
    rastNoCull.cullMode = VK_CULL_MODE_NONE;
    mdlGp.pRasterizationState = &rastNoCull;
    if (vkCreateGraphicsPipelines(m_device, VK_NULL_HANDLE, 1, &mdlGp, nullptr, &m_mdlPipeline) != VK_SUCCESS) {
        SetError("Failed to create MDL graphics pipeline.");
        return false;
    }

    // 4. Special voxel pipelines
    VkPipelineLayoutCreateInfo spPlci{ VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO, nullptr, 0, 1, &m_texSetLayout, 1, &gfxPc };
    vkCreatePipelineLayout(m_device, &spPlci, nullptr, &m_specialPipeLayout);

    VkVertexInputBindingDescription spBind{ 0, sizeof(SpecialVoxelVertex), VK_VERTEX_INPUT_RATE_VERTEX };
    VkVertexInputAttributeDescription spAttrs[6] = {
        { 0, 0, VK_FORMAT_R32G32B32_SFLOAT, offsetof(SpecialVoxelVertex, pos) },
        { 1, 0, VK_FORMAT_R32G32B32_SFLOAT, offsetof(SpecialVoxelVertex, normal) },
        { 2, 0, VK_FORMAT_R32G32_SFLOAT,    offsetof(SpecialVoxelVertex, uv) },
        { 3, 0, VK_FORMAT_R32_UINT,         offsetof(SpecialVoxelVertex, texID) },
        { 4, 0, VK_FORMAT_R32_SFLOAT,       offsetof(SpecialVoxelVertex, alpha) },
        { 5, 0, VK_FORMAT_R32_UINT,         offsetof(SpecialVoxelVertex, flags) }
    };
    VkPipelineVertexInputStateCreateInfo spVi{ VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO, nullptr, 0, 1, &spBind, 6, spAttrs };
    VkPipelineShaderStageCreateInfo spStages[2] = {
        { VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, nullptr, 0, VK_SHADER_STAGE_VERTEX_BIT, spVertMod, "main", nullptr },
        { VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, nullptr, 0, VK_SHADER_STAGE_FRAGMENT_BIT, spFragMod, "main", nullptr }
    };
    VkGraphicsPipelineCreateInfo spGp = voxGp;
    spGp.pStages = spStages;
    spGp.pVertexInputState = &spVi;
    spGp.layout = m_specialPipeLayout;
    if (vkCreateGraphicsPipelines(m_device, VK_NULL_HANDLE, 1, &spGp, nullptr, &m_specialOpaquePipeline) != VK_SUCCESS) {
        SetError("Failed to create special opaque pipeline.");
        return false;
    }

    VkPipelineShaderStageCreateInfo spCutoutStages[2] = {
        { VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, nullptr, 0, VK_SHADER_STAGE_VERTEX_BIT, spVertMod, "main", nullptr },
        { VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, nullptr, 0, VK_SHADER_STAGE_FRAGMENT_BIT, spCutoutFragMod, "main", nullptr }
    };
    spGp.pStages = spCutoutStages;
    if (vkCreateGraphicsPipelines(m_device, VK_NULL_HANDLE, 1, &spGp, nullptr, &m_specialAlphaCutoutPipeline) != VK_SUCCESS) {
        SetError("Failed to create special alpha cutout pipeline.");
        return false;
    }

    VkPipelineDepthStencilStateCreateInfo dsNoWrite = ds;
    dsNoWrite.depthWriteEnable = VK_FALSE;
    VkPipelineColorBlendAttachmentState cbaAlpha = cba;
    cbaAlpha.blendEnable = VK_TRUE;
    cbaAlpha.srcColorBlendFactor = VK_BLEND_FACTOR_SRC_ALPHA;
    cbaAlpha.dstColorBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
    cbaAlpha.colorBlendOp = VK_BLEND_OP_ADD;
    cbaAlpha.srcAlphaBlendFactor = VK_BLEND_FACTOR_ONE;
    cbaAlpha.dstAlphaBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
    cbaAlpha.alphaBlendOp = VK_BLEND_OP_ADD;
    VkPipelineColorBlendStateCreateInfo cbAlpha = cb;
    cbAlpha.pAttachments = &cbaAlpha;

    spGp.pStages = spStages;
    spGp.pRasterizationState = &rast;
    spGp.pDepthStencilState = &dsNoWrite;
    spGp.pColorBlendState = &cbAlpha;
    if (vkCreateGraphicsPipelines(m_device, VK_NULL_HANDLE, 1, &spGp, nullptr, &m_specialAlphaPipeline) != VK_SUCCESS) {
        SetError("Failed to create special alpha pipeline.");
        return false;
    }

    // 5. Billboard pipelines
    VkPushConstantRange bbPc{ VK_SHADER_STAGE_VERTEX_BIT, 0, 112 };
    VkPipelineLayoutCreateInfo bbPlci{ VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO, nullptr, 0, 1, &m_texSetLayout, 1, &bbPc };
    vkCreatePipelineLayout(m_device, &bbPlci, nullptr, &m_billboardPipeLayout);

    VkVertexInputBindingDescription bbBind{ 0, sizeof(BillboardInstance), VK_VERTEX_INPUT_RATE_INSTANCE };
    VkVertexInputAttributeDescription bbAttrs[4] = {
        { 0, 0, VK_FORMAT_R32G32B32_SFLOAT,    offsetof(BillboardInstance, pos) },
        { 1, 0, VK_FORMAT_R32G32_SFLOAT,       offsetof(BillboardInstance, width) },
        { 2, 0, VK_FORMAT_R32G32B32A32_UINT,   offsetof(BillboardInstance, texID) },
        { 3, 0, VK_FORMAT_R32G32_UINT,         offsetof(BillboardInstance, blendMode) }
    };
    VkPipelineVertexInputStateCreateInfo bbVi{ VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO, nullptr, 0, 1, &bbBind, 4, bbAttrs };
    VkPipelineShaderStageCreateInfo bbStages[2] = {
        { VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, nullptr, 0, VK_SHADER_STAGE_VERTEX_BIT, bbVertMod, "main", nullptr },
        { VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, nullptr, 0, VK_SHADER_STAGE_FRAGMENT_BIT, bbFragMod, "main", nullptr }
    };
    VkPipelineShaderStageCreateInfo bbCutoutStages[2] = {
        { VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, nullptr, 0, VK_SHADER_STAGE_VERTEX_BIT, bbVertMod, "main", nullptr },
        { VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, nullptr, 0, VK_SHADER_STAGE_FRAGMENT_BIT, bbCutoutFragMod, "main", nullptr }
    };
    VkGraphicsPipelineCreateInfo bbGp = spGp;
    bbGp.pStages = bbCutoutStages;
    bbGp.pVertexInputState = &bbVi;
    bbGp.pRasterizationState = &rastNoCull;
    bbGp.pDepthStencilState = &ds;
    bbGp.pColorBlendState = &cb;
    bbGp.layout = m_billboardPipeLayout;
    if (vkCreateGraphicsPipelines(m_device, VK_NULL_HANDLE, 1, &bbGp, nullptr, &m_billboardCutoutPipeline) != VK_SUCCESS) {
        SetError("Failed to create billboard cutout pipeline.");
        return false;
    }

    bbGp.pStages = bbStages;
    bbGp.pRasterizationState = &rastNoCull;
    bbGp.pDepthStencilState = &dsNoWrite;
    bbGp.pColorBlendState = &cbAlpha;
    if (vkCreateGraphicsPipelines(m_device, VK_NULL_HANDLE, 1, &bbGp, nullptr, &m_billboardAlphaPipeline) != VK_SUCCESS) {
        SetError("Failed to create billboard alpha pipeline.");
        return false;
    }

    VkPipelineColorBlendAttachmentState cbaAdd = cbaAlpha;
    cbaAdd.srcColorBlendFactor = VK_BLEND_FACTOR_SRC_ALPHA;
    cbaAdd.dstColorBlendFactor = VK_BLEND_FACTOR_ONE;
    VkPipelineColorBlendStateCreateInfo cbAdd = cb;
    cbAdd.pAttachments = &cbaAdd;
    bbGp.pColorBlendState = &cbAdd;
    if (vkCreateGraphicsPipelines(m_device, VK_NULL_HANDLE, 1, &bbGp, nullptr, &m_billboardAddPipeline) != VK_SUCCESS) {
        SetError("Failed to create billboard additive pipeline.");
        return false;
    }

    // 6. Skybox pipeline
    VkPushConstantRange skyPc{ VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, 0, 96 };
    VkPipelineLayoutCreateInfo skyPlci{ VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO, nullptr, 0, 1, &m_texSetLayout, 1, &skyPc };
    vkCreatePipelineLayout(m_device, &skyPlci, nullptr, &m_skyboxPipeLayout);

    VkPipelineVertexInputStateCreateInfo emptyVi{ VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO };
    VkPipelineDepthStencilStateCreateInfo dsSky{};
    dsSky.sType = VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO;
    dsSky.depthTestEnable = VK_TRUE;
    dsSky.depthWriteEnable = VK_FALSE;
    dsSky.depthCompareOp = VK_COMPARE_OP_LESS_OR_EQUAL;

    VkPipelineShaderStageCreateInfo skyStages[2] = {
        { VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, nullptr, 0, VK_SHADER_STAGE_VERTEX_BIT, skyVertMod, "main", nullptr },
        { VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, nullptr, 0, VK_SHADER_STAGE_FRAGMENT_BIT, skyFragMod, "main", nullptr }
    };
    VkGraphicsPipelineCreateInfo skyGp = voxGp;
    skyGp.pStages = skyStages;
    skyGp.pVertexInputState = &emptyVi;
    skyGp.pRasterizationState = &rastNoCull;
    skyGp.pDepthStencilState = &dsSky;
    skyGp.layout = m_skyboxPipeLayout;
    if (vkCreateGraphicsPipelines(m_device, VK_NULL_HANDLE, 1, &skyGp, nullptr, &m_skyboxPipeline) != VK_SUCCESS) {
        SetError("Failed to create skybox pipeline.");
        return false;
    }

    // 7. Line pipeline
    VkPipelineLayoutCreateInfo linePlci{ VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO, nullptr, 0, 0, nullptr, 1, &gfxPc };
    vkCreatePipelineLayout(m_device, &linePlci, nullptr, &m_linePipeLayout);

    VkPipelineInputAssemblyStateCreateInfo iaLine{ VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO, nullptr, 0, VK_PRIMITIVE_TOPOLOGY_LINE_LIST, VK_FALSE };
    VkVertexInputBindingDescription lineBind{ 0, sizeof(LineVertex), VK_VERTEX_INPUT_RATE_VERTEX };
    VkVertexInputAttributeDescription lineAttrs[2] = {
        { 0, 0, VK_FORMAT_R32G32B32_SFLOAT,    offsetof(LineVertex, pos) },
        { 1, 0, VK_FORMAT_R32G32B32A32_SFLOAT, offsetof(LineVertex, color) }
    };
    VkPipelineVertexInputStateCreateInfo lineVi{ VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO, nullptr, 0, 1, &lineBind, 2, lineAttrs };
    VkPipelineShaderStageCreateInfo lineStages[2] = {
        { VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, nullptr, 0, VK_SHADER_STAGE_VERTEX_BIT, lineVertMod, "main", nullptr },
        { VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, nullptr, 0, VK_SHADER_STAGE_FRAGMENT_BIT, lineFragMod, "main", nullptr }
    };
    VkGraphicsPipelineCreateInfo lineGp = voxGp;
    lineGp.pStages = lineStages;
    lineGp.pVertexInputState = &lineVi;
    lineGp.pInputAssemblyState = &iaLine;
    lineGp.pRasterizationState = &rastNoCull;
    lineGp.pColorBlendState = &cbAlpha;
    lineGp.layout = m_linePipeLayout;
    if (vkCreateGraphicsPipelines(m_device, VK_NULL_HANDLE, 1, &lineGp, nullptr, &m_linePipeline) != VK_SUCCESS) {
        SetError("Failed to create line pipeline.");
        return false;
    }

    // 7b. Translucent block face highlight pipeline
    VkPipelineInputAssemblyStateCreateInfo iaTri{ VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO, nullptr, 0, VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST, VK_FALSE };
    VkPipelineDepthStencilStateCreateInfo dsHighlight{};
    dsHighlight.sType = VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO;
    dsHighlight.depthTestEnable = VK_TRUE;
    dsHighlight.depthWriteEnable = VK_FALSE;
    dsHighlight.depthCompareOp = VK_COMPARE_OP_LESS_OR_EQUAL;

    VkGraphicsPipelineCreateInfo hlGp = lineGp;
    hlGp.pInputAssemblyState = &iaTri;
    hlGp.pDepthStencilState = &dsHighlight;
    if (vkCreateGraphicsPipelines(m_device, VK_NULL_HANDLE, 1, &hlGp, nullptr, &m_highlightFacePipeline) != VK_SUCCESS) {
        SetError("Failed to create highlight face pipeline.");
        return false;
    }

    // 8. 2D UI pipeline (ImGui overlay)
    VkPushConstantRange uiPc{ VK_SHADER_STAGE_VERTEX_BIT, 0, 16 };
    VkPipelineLayoutCreateInfo uiPlci{ VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO, nullptr, 0, 1, &m_texSetLayout, 1, &uiPc };
    vkCreatePipelineLayout(m_device, &uiPlci, nullptr, &m_uiPipeLayout);

    VkVertexInputBindingDescription uiBind{ 0, sizeof(UiVertex), VK_VERTEX_INPUT_RATE_VERTEX };
    VkVertexInputAttributeDescription uiAttrs[3] = {
        { 0, 0, VK_FORMAT_R32G32_SFLOAT,       offsetof(UiVertex, pos) },
        { 1, 0, VK_FORMAT_R32G32_SFLOAT,       offsetof(UiVertex, uv) },
        { 2, 0, VK_FORMAT_R32G32B32A32_SFLOAT, offsetof(UiVertex, col) }
    };
    VkPipelineVertexInputStateCreateInfo uiVi{ VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO, nullptr, 0, 1, &uiBind, 3, uiAttrs };
    VkPipelineShaderStageCreateInfo uiStages[2] = {
        { VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, nullptr, 0, VK_SHADER_STAGE_VERTEX_BIT, uiVertMod, "main", nullptr },
        { VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, nullptr, 0, VK_SHADER_STAGE_FRAGMENT_BIT, uiFragMod, "main", nullptr }
    };
    VkPipelineDepthStencilStateCreateInfo dsNone{};
    dsNone.sType = VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO;
    dsNone.depthTestEnable = VK_FALSE;
    dsNone.depthWriteEnable = VK_FALSE;

    VkGraphicsPipelineCreateInfo uiGp = voxGp;
    uiGp.pStages = uiStages;
    uiGp.pVertexInputState = &uiVi;
    uiGp.pRasterizationState = &rastNoCull;
    uiGp.pDepthStencilState = &dsNone;
    uiGp.pColorBlendState = &cbAlpha;
    uiGp.layout = m_uiPipeLayout;
    if (vkCreateGraphicsPipelines(m_device, VK_NULL_HANDLE, 1, &uiGp, nullptr, &m_uiPipeline) != VK_SUCCESS) {
        SetError("Failed to create 2D UI pipeline.");
        return false;
    }

    vkDestroyShaderModule(m_device, cullMod, nullptr);
    vkDestroyShaderModule(m_device, voxVertMod, nullptr);
    vkDestroyShaderModule(m_device, voxFragMod, nullptr);
    vkDestroyShaderModule(m_device, mdlVertMod, nullptr);
    vkDestroyShaderModule(m_device, mdlFragMod, nullptr);
    vkDestroyShaderModule(m_device, spVertMod, nullptr);
    vkDestroyShaderModule(m_device, spFragMod, nullptr);
    vkDestroyShaderModule(m_device, spCutoutFragMod, nullptr);
    vkDestroyShaderModule(m_device, bbVertMod, nullptr);
    vkDestroyShaderModule(m_device, bbFragMod, nullptr);
    vkDestroyShaderModule(m_device, bbCutoutFragMod, nullptr);
    vkDestroyShaderModule(m_device, skyVertMod, nullptr);
    vkDestroyShaderModule(m_device, skyFragMod, nullptr);
    vkDestroyShaderModule(m_device, lineVertMod, nullptr);
    vkDestroyShaderModule(m_device, lineFragMod, nullptr);
    vkDestroyShaderModule(m_device, uiVertMod, nullptr);
    vkDestroyShaderModule(m_device, uiFragMod, nullptr);
    return true;
}

bool VulkanNavigatorWindow::InitImGui() {
    ImGuiContext* prevCtx = ImGui::GetCurrentContext();
    m_imguiCtx = ImGui::CreateContext();
    ImGui::SetCurrentContext(m_imguiCtx);

    ImGuiIO& io = ImGui::GetIO();
    io.IniFilename = nullptr;
    io.BackendFlags |= ImGuiBackendFlags_RendererHasVtxOffset;
    ImGui::StyleColorsDark();

    const char* fontCandidates[] = {
        "C:\\Windows\\Fonts\\msjh.ttc",
        "C:\\Windows\\Fonts\\msyh.ttc",
        "C:\\Windows\\Fonts\\malgun.ttf",
        "C:\\Windows\\Fonts\\segoeui.ttf"
    };
    const char* loadedPrimaryFont = nullptr;
    for (const char* f : fontCandidates) {
        if (std::filesystem::exists(f)) {
            ImFontConfig cfg;
            cfg.OversampleH = 1;
            cfg.OversampleV = 1;
            cfg.PixelSnapH = true;
            io.Fonts->AddFontFromFileTTF(f, 16.0f, &cfg, io.Fonts->GetGlyphRangesChineseFull());
            loadedPrimaryFont = f;
            break;
        }
    }
    if (!loadedPrimaryFont) {
        io.Fonts->AddFontDefault();
    } else if (std::strcmp(loadedPrimaryFont, "C:\\Windows\\Fonts\\malgun.ttf") != 0 &&
               std::filesystem::exists("C:\\Windows\\Fonts\\malgun.ttf")) {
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
        io.Fonts->AddFontFromFileTTF("C:\\Windows\\Fonts\\malgun.ttf", 16.0f, &mergeCfg, kKoreanOnlyRanges);
    }

    ImGui_ImplWin32_Init(m_hwnd);
    bool ok = UploadUiFontTexture();
    ImGui::SetCurrentContext(prevCtx);
    return ok;
}

void VulkanNavigatorWindow::ShutdownImGui() {
    if (m_imguiCtx) {
        ImGuiContext* prevCtx = ImGui::GetCurrentContext();
        ImGui::SetCurrentContext(m_imguiCtx);
        ImGui_ImplWin32_Shutdown();
        ImGui::DestroyContext(m_imguiCtx);
        m_imguiCtx = nullptr;
        ImGui::SetCurrentContext(prevCtx == m_imguiCtx ? nullptr : prevCtx);
    }
}

bool VulkanNavigatorWindow::UploadUiFontTexture() {
    ImGuiIO& io = ImGui::GetIO();
    unsigned char* pixels = nullptr;
    int width = 0, height = 0;
    io.Fonts->GetTexDataAsRGBA32(&pixels, &width, &height);
    if (!pixels || width <= 0 || height <= 0) return false;

    VkDeviceSize imageSize = static_cast<VkDeviceSize>(width) * height * 4;
    GpuBuffer staging{};
    if (!CreateBuffer(imageSize, VK_BUFFER_USAGE_TRANSFER_SRC_BIT,
                      VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT, staging)) {
        return false;
    }
    void* mapped = nullptr;
    vkMapMemory(m_device, staging.memory, 0, imageSize, 0, &mapped);
    std::memcpy(mapped, pixels, static_cast<size_t>(imageSize));
    vkUnmapMemory(m_device, staging.memory);

    VkImageCreateInfo ici{};
    ici.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO;
    ici.imageType = VK_IMAGE_TYPE_2D;
    ici.format = VK_FORMAT_R8G8B8A8_UNORM;
    ici.extent = { static_cast<uint32_t>(width), static_cast<uint32_t>(height), 1 };
    ici.mipLevels = 1;
    ici.arrayLayers = 1;
    ici.samples = VK_SAMPLE_COUNT_1_BIT;
    ici.tiling = VK_IMAGE_TILING_OPTIMAL;
    ici.usage = VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT;
    ici.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    if (vkCreateImage(m_device, &ici, nullptr, &m_uiFontImage) != VK_SUCCESS) {
        DestroyBuffer(staging);
        return false;
    }

    VkMemoryRequirements memReq{};
    vkGetImageMemoryRequirements(m_device, m_uiFontImage, &memReq);
    VkMemoryAllocateInfo mai{ VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, nullptr, memReq.size,
                              FindMemoryType(memReq.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT) };
    vkAllocateMemory(m_device, &mai, nullptr, &m_uiFontMemory);
    vkBindImageMemory(m_device, m_uiFontImage, m_uiFontMemory, 0);

    VkCommandBuffer cmd = BeginSingleTimeCommands();
    VkImageMemoryBarrier toTransfer{ VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER, nullptr, 0, VK_ACCESS_TRANSFER_WRITE_BIT,
                                     VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                                     VK_QUEUE_FAMILY_IGNORED, VK_QUEUE_FAMILY_IGNORED, m_uiFontImage,
                                     { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 } };
    vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, nullptr, 0, nullptr, 1, &toTransfer);

    VkBufferImageCopy copy{};
    copy.imageSubresource = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1 };
    copy.imageExtent = { static_cast<uint32_t>(width), static_cast<uint32_t>(height), 1 };
    vkCmdCopyBufferToImage(cmd, staging.buffer, m_uiFontImage, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &copy);

    VkImageMemoryBarrier toShader = toTransfer;
    toShader.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
    toShader.dstAccessMask = VK_ACCESS_SHADER_READ_BIT;
    toShader.oldLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
    toShader.newLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, 0, 0, nullptr, 0, nullptr, 1, &toShader);
    EndSingleTimeCommands(cmd);
    DestroyBuffer(staging);

    VkImageViewCreateInfo ivci{ VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO, nullptr, 0, m_uiFontImage,
                                VK_IMAGE_VIEW_TYPE_2D, VK_FORMAT_R8G8B8A8_UNORM, {},
                                { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 } };
    vkCreateImageView(m_device, &ivci, nullptr, &m_uiFontView);

    VkSamplerCreateInfo sci{};
    sci.sType = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO;
    sci.magFilter = VK_FILTER_LINEAR;
    sci.minFilter = VK_FILTER_LINEAR;
    sci.mipmapMode = VK_SAMPLER_MIPMAP_MODE_LINEAR;
    sci.addressModeU = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    sci.addressModeV = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    sci.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    vkCreateSampler(m_device, &sci, nullptr, &m_uiFontSampler);

    VkDescriptorImageInfo imgInfo{ m_uiFontSampler, m_uiFontView, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL };
    VkWriteDescriptorSet write{ VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, m_uiDescSet, 0, 0, 1,
                                VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, &imgInfo, nullptr, nullptr };
    vkUpdateDescriptorSets(m_device, 1, &write, 0, nullptr);
    io.Fonts->SetTexID(reinterpret_cast<ImTextureID>(m_uiDescSet));
    return true;
}

bool VulkanNavigatorWindow::InitUiIconAtlas() {
    DestroyUiIconAtlas();

    VkImageCreateInfo ici{};
    ici.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO;
    ici.imageType = VK_IMAGE_TYPE_2D;
    ici.format = VK_FORMAT_R8G8B8A8_UNORM;
    ici.extent = { kIconAtlasSize, kIconAtlasSize, 1 };
    ici.mipLevels = 1;
    ici.arrayLayers = 1;
    ici.samples = VK_SAMPLE_COUNT_1_BIT;
    ici.tiling = VK_IMAGE_TILING_OPTIMAL;
    ici.usage = VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT;
    ici.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    if (vkCreateImage(m_device, &ici, nullptr, &m_uiIconAtlasImage) != VK_SUCCESS) {
        return false;
    }

    VkMemoryRequirements memReq{};
    vkGetImageMemoryRequirements(m_device, m_uiIconAtlasImage, &memReq);
    VkMemoryAllocateInfo mai{ VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, nullptr, memReq.size,
                              FindMemoryType(memReq.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT) };
    if (vkAllocateMemory(m_device, &mai, nullptr, &m_uiIconAtlasMemory) != VK_SUCCESS) {
        return false;
    }
    vkBindImageMemory(m_device, m_uiIconAtlasImage, m_uiIconAtlasMemory, 0);

    // Transition entire atlas to SHADER_READ_ONLY_OPTIMAL
    VkCommandBuffer cmd = BeginSingleTimeCommands();
    VkImageMemoryBarrier toShader{ VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER, nullptr, 0, VK_ACCESS_SHADER_READ_BIT,
                                   VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
                                   VK_QUEUE_FAMILY_IGNORED, VK_QUEUE_FAMILY_IGNORED, m_uiIconAtlasImage,
                                   { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 } };
    vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, 0, 0, nullptr, 0, nullptr, 1, &toShader);
    EndSingleTimeCommands(cmd);

    VkImageViewCreateInfo ivci{ VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO, nullptr, 0, m_uiIconAtlasImage,
                                VK_IMAGE_VIEW_TYPE_2D, VK_FORMAT_R8G8B8A8_UNORM, {},
                                { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 } };
    if (vkCreateImageView(m_device, &ivci, nullptr, &m_uiIconAtlasView) != VK_SUCCESS) {
        return false;
    }

    VkDescriptorImageInfo imgInfo{ m_texSampler, m_uiIconAtlasView, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL };
    VkWriteDescriptorSet write{ VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, m_uiIconAtlasDescSet, 0, 0, 1,
                                VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, &imgInfo, nullptr, nullptr };
    vkUpdateDescriptorSets(m_device, 1, &write, 0, nullptr);
    return true;
}

void VulkanNavigatorWindow::DestroyUiIconAtlas() {
    if (m_device != VK_NULL_HANDLE) {
        if (m_uiIconAtlasView != VK_NULL_HANDLE) { vkDestroyImageView(m_device, m_uiIconAtlasView, nullptr); m_uiIconAtlasView = VK_NULL_HANDLE; }
        if (m_uiIconAtlasImage != VK_NULL_HANDLE) { vkDestroyImage(m_device, m_uiIconAtlasImage, nullptr); m_uiIconAtlasImage = VK_NULL_HANDLE; }
        if (m_uiIconAtlasMemory != VK_NULL_HANDLE) { vkFreeMemory(m_device, m_uiIconAtlasMemory, nullptr); m_uiIconAtlasMemory = VK_NULL_HANDLE; }
    }
    m_propIconCache.clear();
    m_nextIconSlot = 0;
}

std::string VulkanNavigatorWindow::ResolvePropIconPath(uint16_t propId) const {
    for (const auto& item : CVoxelProp::g_vecCatalog) {
        if (item.propId == propId && !item.icon.empty()) {
            return item.icon;
        }
    }
    CVoxelProp* prop = CVoxelProp::GetVoxelProp(propId);
    if (prop) {
        if (!prop->m_strBillBoardFileName.empty()) {
            return prop->m_strBillBoardFileName;
        }
        static constexpr int kTryOrder[6] = { 0, 4, 2, 3, 5, 1 };
        for (int s : kTryOrder) {
            int mf = CVoxelProp::g_vecPropMatFaces.empty() ? 0 : prop->m_pMatFace[s];
            if (mf > 0 && static_cast<size_t>(mf) < CVoxelProp::g_vecPropMatFaces.size()) {
                const CVoxelPropMatFace* f = CVoxelProp::g_vecPropMatFaces[mf];
                if (f && !f->m_strTexture1.empty()) {
                    return f->m_strTexture1;
                }
            }
        }
    }
    return {};
}

bool VulkanNavigatorWindow::GetOrLoadPropIcon(uint16_t propId, ImVec2& outUv0, ImVec2& outUv1) {
    auto it = m_propIconCache.find(propId);
    if (it != m_propIconCache.end()) {
        if (it->second.valid) {
            outUv0 = ImVec2(it->second.u0, it->second.v0);
            outUv1 = ImVec2(it->second.u1, it->second.v1);
            return true;
        }
        return false;
    }

    if (m_nextIconSlot >= kMaxIconSlots || m_iconUploadsThisFrame >= 12) {
        return false;
    }

    PropIconEntry entry{};
    entry.attempted = true;

    std::string relPath = ResolvePropIconPath(propId);
    if (relPath.empty()) {
        m_propIconCache[propId] = entry;
        return false;
    }

    std::vector<uint8_t> bytes;
    std::string resolved;
    std::filesystem::path csoRoot(m_assetDir);
    if (!m_registry.ReadAssetBytes(csoRoot, relPath, ".tga", bytes, resolved)) {
        m_propIconCache[propId] = entry;
        return false;
    }

    TextureData tex;
    try {
        tex = TgaLoader::LoadFromMemory(bytes.data(), bytes.size(), resolved);
    } catch (...) {
        m_propIconCache[propId] = entry;
        return false;
    }
    if (tex.width == 0 || tex.height == 0 || tex.rgbaPixels.empty()) {
        m_propIconCache[propId] = entry;
        return false;
    }

    // Resample to kIconSlotSize x kIconSlotSize RGBA8
    std::vector<uint8_t> resized(static_cast<size_t>(kIconSlotSize) * kIconSlotSize * 4);
    for (uint32_t y = 0; y < kIconSlotSize; ++y) {
        uint32_t sy = std::min(tex.height - 1, (y * tex.height) / kIconSlotSize);
        for (uint32_t x = 0; x < kIconSlotSize; ++x) {
            uint32_t sx = std::min(tex.width - 1, (x * tex.width) / kIconSlotSize);
            const uint8_t* src = &tex.rgbaPixels[(static_cast<size_t>(sy) * tex.width + sx) * 4];
            uint8_t* dst = &resized[(static_cast<size_t>(y) * kIconSlotSize + x) * 4];
            dst[0] = src[0];
            dst[1] = src[1];
            dst[2] = src[2];
            dst[3] = src[3];
        }
    }

    uint32_t slot = m_nextIconSlot++;
    uint32_t col = slot % kIconAtlasCols;
    uint32_t row = slot / kIconAtlasCols;
    uint32_t dstX = col * kIconSlotSize;
    uint32_t dstY = row * kIconSlotSize;

    VkDeviceSize byteSize = resized.size();
    GpuBuffer staging{};
    if (!CreateBuffer(byteSize, VK_BUFFER_USAGE_TRANSFER_SRC_BIT,
                      VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT, staging)) {
        m_propIconCache[propId] = entry;
        return false;
    }
    void* mapped = nullptr;
    vkMapMemory(m_device, staging.memory, 0, byteSize, 0, &mapped);
    std::memcpy(mapped, resized.data(), static_cast<size_t>(byteSize));
    vkUnmapMemory(m_device, staging.memory);

    VkCommandBuffer cmd = BeginSingleTimeCommands();
    VkImageMemoryBarrier toTransfer{ VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER, nullptr,
                                     VK_ACCESS_SHADER_READ_BIT, VK_ACCESS_TRANSFER_WRITE_BIT,
                                     VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                                     VK_QUEUE_FAMILY_IGNORED, VK_QUEUE_FAMILY_IGNORED, m_uiIconAtlasImage,
                                     { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 } };
    vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, nullptr, 0, nullptr, 1, &toTransfer);

    VkBufferImageCopy copy{};
    copy.imageSubresource = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1 };
    copy.imageOffset = { static_cast<int32_t>(dstX), static_cast<int32_t>(dstY), 0 };
    copy.imageExtent = { kIconSlotSize, kIconSlotSize, 1 };
    vkCmdCopyBufferToImage(cmd, staging.buffer, m_uiIconAtlasImage, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &copy);

    VkImageMemoryBarrier toShader = toTransfer;
    toShader.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
    toShader.dstAccessMask = VK_ACCESS_SHADER_READ_BIT;
    toShader.oldLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
    toShader.newLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, 0, 0, nullptr, 0, nullptr, 1, &toShader);
    EndSingleTimeCommands(cmd);
    DestroyBuffer(staging);

    const float invAtlas = 1.0f / static_cast<float>(kIconAtlasSize);
    entry.valid = true;
    entry.u0 = (dstX + 0.5f) * invAtlas;
    entry.v0 = (dstY + 0.5f) * invAtlas;
    entry.u1 = (dstX + kIconSlotSize - 0.5f) * invAtlas;
    entry.v1 = (dstY + kIconSlotSize - 0.5f) * invAtlas;
    m_propIconCache[propId] = entry;
    ++m_iconUploadsThisFrame;

    outUv0 = ImVec2(entry.u0, entry.v0);
    outUv1 = ImVec2(entry.u1, entry.v1);
    return true;
}

bool VulkanNavigatorWindow::RebuildAndUploadWorld() {
    if (!m_world || !m_world->m_bLoaded) return false;
    vkDeviceWaitIdle(m_device);

    uint32_t maxLayers = std::min<uint32_t>(1024u, std::max<uint32_t>(1u, m_physProps.limits.maxImageArrayLayers));
    m_registry.BuildFromVoxelProps(*m_world, std::filesystem::path(m_assetDir), maxLayers);
    UploadTextureArray(m_registry.allTextures);

    if (m_registry.allMdlVertices.empty()) m_registry.allMdlVertices.push_back(MdlVertex{});
    UploadToDeviceBuffer(m_registry.allMdlVertices.data(),
                         m_registry.allMdlVertices.size() * sizeof(MdlVertex),
                         VK_BUFFER_USAGE_VERTEX_BUFFER_BIT, m_mdlVertBuf);

    WorldMeshSnapshot snap = WorldMeshSnapshot::Capture(*m_world, m_activatedCoords, m_fullbright);
    RegistryMeshView regView = RegistryMeshView::FromRegistry(m_registry);
    BuiltWorldMeshData built;
    built.generation = ++m_meshGeneration;
    VulkanChunkMesher::BuildWorldMeshFromSnapshot(snap, regView, built);
    UploadBuiltMesh(built);
    return true;
}

void VulkanNavigatorWindow::EnsurePropAssetsLoaded(uint16_t propId, bool includeMultiBlock) {
    uint32_t maxLayers = std::min<uint32_t>(1024u, std::max<uint32_t>(1u, m_physProps.limits.maxImageArrayLayers));
    std::filesystem::path csoRoot(m_assetDir);
    bool anyTexAdded = false;
    bool anyMdlAdded = false;

    auto ensureOne = [&](uint16_t id) {
        bool texAdded = false, mdlAdded = false;
        m_registry.EnsureBlockLoaded(id, csoRoot, maxLayers, texAdded, mdlAdded);
        if (texAdded) anyTexAdded = true;
        if (mdlAdded) anyMdlAdded = true;
    };

    ensureOne(propId);
    if (includeMultiBlock) {
        CVoxelProp* prop = CVoxelProp::GetVoxelProp(propId);
        if (prop && prop->m_pBlocks) {
            int total = prop->m_iWidth * prop->m_iDepth * prop->m_iHeight;
            for (int i = 0; i < total; ++i) {
                uint16_t subId = static_cast<uint16_t>(prop->m_pBlocks[i] & VXL_PROP_BIT);
                if (subId != 0) ensureOne(subId);
            }
        }
    }

    if (anyTexAdded || anyMdlAdded) {
        vkDeviceWaitIdle(m_device);
        if (anyTexAdded) {
            UploadTextureArray(m_registry.allTextures);
        }
        if (anyMdlAdded) {
            if (m_registry.allMdlVertices.empty()) m_registry.allMdlVertices.push_back(MdlVertex{});
            UploadToDeviceBuffer(m_registry.allMdlVertices.data(),
                                 m_registry.allMdlVertices.size() * sizeof(MdlVertex),
                                 VK_BUFFER_USAGE_VERTEX_BUFFER_BIT, m_mdlVertBuf);
        }
    }
}

void VulkanNavigatorWindow::StartAsyncMeshRebuild() {
    if (!m_world || !m_world->m_bLoaded) return;
    uint64_t gen = ++m_meshGeneration;
    WorldMeshSnapshot snap = WorldMeshSnapshot::Capture(*m_world, m_activatedCoords, m_fullbright);
    RegistryMeshView regView = RegistryMeshView::FromRegistry(m_registry);

    m_asyncMeshInFlight = true;
    m_asyncMeshFuture = std::async(std::launch::async,
        [snap = std::move(snap), regView = std::move(regView), gen]() mutable {
            BuiltWorldMeshData out;
            out.generation = gen;
            VulkanChunkMesher::BuildWorldMeshFromSnapshot(snap, regView, out);
            return out;
        });
}

void VulkanNavigatorWindow::UploadBuiltMesh(BuiltWorldMeshData& data) {
    vkDeviceWaitIdle(m_device);

    std::memcpy(m_worldBoundsMin, data.boundsMin, sizeof(m_worldBoundsMin));
    std::memcpy(m_worldBoundsMax, data.boundsMax, sizeof(m_worldBoundsMax));

    m_chunkCount = static_cast<uint32_t>(data.chunks.size());
    m_specialOpaqueVertCount = static_cast<uint32_t>(data.specialOpaqueVerts.size());
    m_specialAlphaVertCount = static_cast<uint32_t>(data.specialAlphaVerts.size());
    m_billboardAlphaCount = static_cast<uint32_t>(data.bbAlpha.size());
    m_billboardAddCount = static_cast<uint32_t>(data.bbAdd.size());
    m_entityLinkLineVertCount = static_cast<uint32_t>(data.entityLinkLines.size());
    m_mdlInstCount = static_cast<uint32_t>(data.mdlInstances.size());
    m_mdlBatches = std::move(data.mdlBatches);

    if (data.vertices.empty()) data.vertices.push_back(PackedVoxelVertex{ 0, 0 });
    if (data.chunks.empty()) data.chunks.push_back(ChunkGPUData{});
    if (data.mdlInstances.empty()) data.mdlInstances.push_back(MdlInstanceGPU{});
    if (data.specialOpaqueVerts.empty()) data.specialOpaqueVerts.push_back(SpecialVoxelVertex{});
    if (data.specialAlphaVerts.empty()) data.specialAlphaVerts.push_back(SpecialVoxelVertex{});
    if (data.bbAlpha.empty()) data.bbAlpha.push_back(BillboardInstance{});
    if (data.bbAdd.empty()) data.bbAdd.push_back(BillboardInstance{});
    if (data.entityLinkLines.empty()) data.entityLinkLines.push_back(LineVertex{});

    UploadToDeviceBuffer(data.vertices.data(), data.vertices.size() * sizeof(PackedVoxelVertex),
                         VK_BUFFER_USAGE_VERTEX_BUFFER_BIT, m_voxelVertBuf);
    UploadToDeviceBuffer(data.chunks.data(), data.chunks.size() * sizeof(ChunkGPUData),
                         VK_BUFFER_USAGE_STORAGE_BUFFER_BIT, m_chunkBuf);

    VkDeviceSize indSize = std::max<VkDeviceSize>(64, data.chunks.size() * sizeof(VkDrawIndirectCommand));
    DestroyBuffer(m_indirectBuf);
    CreateBuffer(indSize, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_INDIRECT_BUFFER_BIT,
                 VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT, m_indirectBuf);

    UploadToDeviceBuffer(data.mdlInstances.data(), data.mdlInstances.size() * sizeof(MdlInstanceGPU),
                         VK_BUFFER_USAGE_STORAGE_BUFFER_BIT, m_mdlInstBuf);
    UploadToDeviceBuffer(data.specialOpaqueVerts.data(),
                         data.specialOpaqueVerts.size() * sizeof(SpecialVoxelVertex),
                         VK_BUFFER_USAGE_VERTEX_BUFFER_BIT, m_specialOpaqueVertBuf);
    UploadToDeviceBuffer(data.specialAlphaVerts.data(),
                         data.specialAlphaVerts.size() * sizeof(SpecialVoxelVertex),
                         VK_BUFFER_USAGE_VERTEX_BUFFER_BIT, m_specialAlphaVertBuf);
    UploadToDeviceBuffer(data.bbAlpha.data(), data.bbAlpha.size() * sizeof(BillboardInstance),
                         VK_BUFFER_USAGE_VERTEX_BUFFER_BIT, m_billboardAlphaBuf);
    UploadToDeviceBuffer(data.bbAdd.data(), data.bbAdd.size() * sizeof(BillboardInstance),
                         VK_BUFFER_USAGE_VERTEX_BUFFER_BIT, m_billboardAddBuf);
    UploadToDeviceBuffer(data.entityLinkLines.data(), data.entityLinkLines.size() * sizeof(LineVertex),
                         VK_BUFFER_USAGE_VERTEX_BUFFER_BIT, m_entityLinkLineBuf);

    VkDescriptorBufferInfo chunkInfo{ m_chunkBuf.buffer, 0, VK_WHOLE_SIZE };
    VkDescriptorBufferInfo indInfo{ m_indirectBuf.buffer, 0, VK_WHOLE_SIZE };
    VkDescriptorBufferInfo mdlInfo{ m_mdlInstBuf.buffer, 0, VK_WHOLE_SIZE };
    VkWriteDescriptorSet writes[3]{};
    writes[0] = { VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, m_cullDescSet, 0, 0, 1, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, nullptr, &chunkInfo, nullptr };
    writes[1] = { VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, m_cullDescSet, 1, 0, 1, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, nullptr, &indInfo, nullptr };
    writes[2] = { VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, m_mdlDescSet,  0, 0, 1, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, nullptr, &mdlInfo, nullptr };
    vkUpdateDescriptorSets(m_device, 3, writes, 0, nullptr);

    if (!m_cameraInitialized) {
        ResetCameraToWorld();
        m_cameraInitialized = true;
    }
}

void VulkanNavigatorWindow::RebuildEntityLinkLinesOnly() {
    if (!m_world || !m_world->m_bLoaded) return;
    std::vector<LineVertex> entityLinkLines;
    VulkanChunkMesher::BuildEntityLinkLines(*m_world, entityLinkLines);
    m_entityLinkLineVertCount = static_cast<uint32_t>(entityLinkLines.size());
    if (entityLinkLines.empty()) entityLinkLines.push_back(LineVertex{});
    vkDeviceWaitIdle(m_device);
    UploadToDeviceBuffer(entityLinkLines.data(), entityLinkLines.size() * sizeof(LineVertex),
                         VK_BUFFER_USAGE_VERTEX_BUFFER_BIT, m_entityLinkLineBuf);
}

void VulkanNavigatorWindow::ResetCameraToWorld() {
    float cx = (m_worldBoundsMin[0] + m_worldBoundsMax[0]) * 0.5f;
    float cy = (m_worldBoundsMin[1] + m_worldBoundsMax[1]) * 0.5f;
    float cz = m_worldBoundsMax[2] + 960.0f;
    m_camPos[0] = cx;
    m_camPos[1] = cy - 1600.0f;
    m_camPos[2] = cz;
    m_yaw = 90.0f;
    m_pitch = -25.0f;
}

bool VulkanNavigatorWindow::UploadTextureArray(const std::vector<TextureData>& textures) {
    if (m_texArrayView != VK_NULL_HANDLE) { vkDestroyImageView(m_device, m_texArrayView, nullptr); m_texArrayView = VK_NULL_HANDLE; }
    if (m_texArrayImage != VK_NULL_HANDLE) { vkDestroyImage(m_device, m_texArrayImage, nullptr); m_texArrayImage = VK_NULL_HANDLE; }
    if (m_texArrayMemory != VK_NULL_HANDLE) { vkFreeMemory(m_device, m_texArrayMemory, nullptr); m_texArrayMemory = VK_NULL_HANDLE; }
    if (textures.empty()) return false;

    constexpr uint32_t kLayerW = 128;
    constexpr uint32_t kLayerH = 128;
    const uint32_t layerCount = static_cast<uint32_t>(textures.size());
    const VkDeviceSize layerBytes = static_cast<VkDeviceSize>(kLayerW) * kLayerH * 4;
    const VkDeviceSize totalBytes = layerBytes * layerCount;

    GpuBuffer staging{};
    if (!CreateBuffer(totalBytes, VK_BUFFER_USAGE_TRANSFER_SRC_BIT,
                      VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT, staging)) {
        return false;
    }

    void* mapped = nullptr;
    if (vkMapMemory(m_device, staging.memory, 0, totalBytes, 0, &mapped) != VK_SUCCESS || !mapped) {
        DestroyBuffer(staging);
        return false;
    }
    uint8_t* dst = static_cast<uint8_t*>(mapped);
    for (uint32_t i = 0; i < layerCount; ++i) {
        TextureData resampled = TgaLoader::ResampleRgba(textures[i], kLayerW, kLayerH);
        std::memcpy(dst + i * layerBytes, resampled.rgbaPixels.data(), static_cast<size_t>(layerBytes));
    }
    vkUnmapMemory(m_device, staging.memory);

    VkImageCreateInfo ici{};
    ici.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO;
    ici.imageType = VK_IMAGE_TYPE_2D;
    ici.format = VK_FORMAT_R8G8B8A8_SRGB;
    ici.extent = { kLayerW, kLayerH, 1 };
    ici.mipLevels = 1;
    ici.arrayLayers = layerCount;
    ici.samples = VK_SAMPLE_COUNT_1_BIT;
    ici.tiling = VK_IMAGE_TILING_OPTIMAL;
    ici.usage = VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT;
    ici.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    if (vkCreateImage(m_device, &ici, nullptr, &m_texArrayImage) != VK_SUCCESS) {
        DestroyBuffer(staging);
        return false;
    }

    VkMemoryRequirements memReq{};
    vkGetImageMemoryRequirements(m_device, m_texArrayImage, &memReq);
    VkMemoryAllocateInfo mai{ VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, nullptr, memReq.size,
                              FindMemoryType(memReq.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT) };
    if (vkAllocateMemory(m_device, &mai, nullptr, &m_texArrayMemory) != VK_SUCCESS) {
        vkDestroyImage(m_device, m_texArrayImage, nullptr);
        m_texArrayImage = VK_NULL_HANDLE;
        DestroyBuffer(staging);
        return false;
    }
    vkBindImageMemory(m_device, m_texArrayImage, m_texArrayMemory, 0);

    VkCommandBuffer cmd = BeginSingleTimeCommands();
    VkImageMemoryBarrier toTransfer{};
    toTransfer.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
    toTransfer.srcAccessMask = 0;
    toTransfer.dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
    toTransfer.oldLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    toTransfer.newLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
    toTransfer.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    toTransfer.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    toTransfer.image = m_texArrayImage;
    toTransfer.subresourceRange = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, layerCount };
    vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT,
                         0, 0, nullptr, 0, nullptr, 1, &toTransfer);

    VkBufferImageCopy copy{};
    copy.imageSubresource = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, layerCount };
    copy.imageExtent = { kLayerW, kLayerH, 1 };
    vkCmdCopyBufferToImage(cmd, staging.buffer, m_texArrayImage, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &copy);

    VkImageMemoryBarrier toShader = toTransfer;
    toShader.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
    toShader.dstAccessMask = VK_ACCESS_SHADER_READ_BIT;
    toShader.oldLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
    toShader.newLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT,
                         0, 0, nullptr, 0, nullptr, 1, &toShader);
    EndSingleTimeCommands(cmd);
    DestroyBuffer(staging);

    VkImageViewCreateInfo ivci{};
    ivci.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
    ivci.image = m_texArrayImage;
    ivci.viewType = VK_IMAGE_VIEW_TYPE_2D_ARRAY;
    ivci.format = VK_FORMAT_R8G8B8A8_SRGB;
    ivci.subresourceRange = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, layerCount };
    vkCreateImageView(m_device, &ivci, nullptr, &m_texArrayView);

    VkDescriptorImageInfo imgInfo{ m_texSampler, m_texArrayView, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL };
    VkWriteDescriptorSet write{ VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, m_texDescSet, 0, 0, 1,
                                VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, &imgInfo, nullptr, nullptr };
    vkUpdateDescriptorSets(m_device, 1, &write, 0, nullptr);
    return true;
}

void VulkanNavigatorWindow::RenderFrame(float dt) {
    if (!m_hwnd || IsIconic(m_hwnd)) return;
    RECT clientRc{};
    GetClientRect(m_hwnd, &clientRc);
    uint32_t curW = static_cast<uint32_t>(std::max<LONG>(0, clientRc.right - clientRc.left));
    uint32_t curH = static_cast<uint32_t>(std::max<LONG>(0, clientRc.bottom - clientRc.top));
    if (curW == 0 || curH == 0) return;

    if (m_resized || m_swapchain == VK_NULL_HANDLE ||
        curW != m_swapchainExtent.width || curH != m_swapchainExtent.height) {
        m_resized = false;
        if (!RecreateSwapchain(curW, curH)) {
            m_resized = true;
            return;
        }
    }
    if (m_swapchain == VK_NULL_HANDLE || m_framebuffers.empty() ||
        m_swapchainExtent.width == 0 || m_swapchainExtent.height == 0) return;

    bool allowMove = (!m_showHelpMenu && !m_showCatalogMenu && !m_showInspectMenu && !m_pendingConflict.active && GetForegroundWindow() == m_hwnd);
    if (allowMove && m_mouseLookActive) {
        POINT center{ (clientRc.left + clientRc.right) / 2, (clientRc.top + clientRc.bottom) / 2 };
        ClientToScreen(m_hwnd, &center);
        POINT cur{};
        GetCursorPos(&cur);
        if (!m_ignoreNextMouseMove) {
            float dx = static_cast<float>(cur.x - center.x);
            float dy = static_cast<float>(cur.y - center.y);
            m_yaw -= dx * 0.18f;
            m_pitch = std::clamp(m_pitch - dy * 0.18f, -89.0f, 89.0f);
        }
        SetCursorPos(center.x, center.y);
        m_ignoreNextMouseMove = false;
    } else {
        m_ignoreNextMouseMove = true;
    }

    float yawRad = m_yaw * kDegToRad;
    float pitchRad = m_pitch * kDegToRad;
    float fwd[3] = {
        std::cos(pitchRad) * std::cos(yawRad),
        std::cos(pitchRad) * std::sin(yawRad),
        std::sin(pitchRad)
    };
    float worldUp[3] = { 0.0f, 0.0f, 1.0f };
    float right[3]{};
    Cross3(fwd, worldUp, right);
    Normalize3(right);

    if (allowMove) {
        float speed = m_moveSpeed * ((GetAsyncKeyState(VK_SHIFT) & 0x8000) ? 3.0f : 1.0f) * dt;
        auto keyDown = [](int vk) { return (GetAsyncKeyState(vk) & 0x8000) != 0; };
        if (keyDown('W')) { m_camPos[0] += fwd[0] * speed; m_camPos[1] += fwd[1] * speed; m_camPos[2] += fwd[2] * speed; }
        if (keyDown('S')) { m_camPos[0] -= fwd[0] * speed; m_camPos[1] -= fwd[1] * speed; m_camPos[2] -= fwd[2] * speed; }
        if (keyDown('D')) { m_camPos[0] += right[0] * speed; m_camPos[1] += right[1] * speed; }
        if (keyDown('A')) { m_camPos[0] -= right[0] * speed; m_camPos[1] -= right[1] * speed; }
    }

    if (vkWaitForFences(m_device, 1, &m_inFlightFences[m_frameIndex], VK_TRUE, 50000000ULL) != VK_SUCCESS) {
        return;
    }

    UpdateHoverBox();
    if (m_pendingEyedrop) { m_pendingEyedrop = false; HandleEditEyedropper(); }
    if (m_pendingActivate) { m_pendingActivate = false; HandleEditActivate(); }
    if (m_pendingFuncA) { m_pendingFuncA = false; HandleFunctionA(); }
    if (m_pendingFuncB) { m_pendingFuncB = false; HandleFunctionB(); }

    BuildNavigatorImGui();

    uint32_t imageIndex = 0;
    VkResult acqRes = vkAcquireNextImageKHR(
        m_device, m_swapchain, 50000000ULL, m_imgAvailSem[m_frameIndex], VK_NULL_HANDLE, &imageIndex);
    if (acqRes == VK_ERROR_OUT_OF_DATE_KHR) {
        m_resized = true;
        return;
    }
    if (acqRes != VK_SUCCESS && acqRes != VK_SUBOPTIMAL_KHR) {
        return;
    }
    vkResetFences(m_device, 1, &m_inFlightFences[m_frameIndex]);

    VkCommandBuffer cmd = m_cmdBuffers[m_frameIndex];
    vkResetCommandBuffer(cmd, 0);
    VkCommandBufferBeginInfo cbbi{ VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO };
    vkBeginCommandBuffer(cmd, &cbbi);

    float aspect = static_cast<float>(m_swapchainExtent.width) / static_cast<float>(m_swapchainExtent.height);
    Mat4 proj = MakePerspectiveVK(m_fovDeg * kDegToRad, aspect, 4.0f, 32000.0f);
    Mat4 view = MakeLookAtZUp(m_camPos, fwd);
    Mat4 viewProj = MulMat4(proj, view);

    if (m_chunkCount > 0) {
        struct CullPC {
            float planes[6][4];
            uint32_t totalChunks;
        } cullPc{};
        ExtractFrustumPlanes(viewProj, cullPc.planes);
        cullPc.totalChunks = m_chunkCount;

        vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, m_cullPipeline);
        vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, m_cullPipeLayout, 0, 1, &m_cullDescSet, 0, nullptr);
        vkCmdPushConstants(cmd, m_cullPipeLayout, VK_SHADER_STAGE_COMPUTE_BIT, 0, sizeof(cullPc), &cullPc);
        vkCmdDispatch(cmd, (m_chunkCount + 63) / 64, 1, 1);

        VkMemoryBarrier mb{ VK_STRUCTURE_TYPE_MEMORY_BARRIER, nullptr,
                            VK_ACCESS_SHADER_WRITE_BIT, VK_ACCESS_INDIRECT_COMMAND_READ_BIT };
        vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, VK_PIPELINE_STAGE_DRAW_INDIRECT_BIT,
                             0, 1, &mb, 0, nullptr, 0, nullptr);
    }

    VkClearValue clears[2]{};
    clears[0].color = { { 0.42f, 0.62f, 0.85f, 1.0f } };
    clears[1].depthStencil = { 1.0f, 0 };

    VkRenderPassBeginInfo rpbi{};
    rpbi.sType = VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO;
    rpbi.renderPass = m_renderPass;
    rpbi.framebuffer = m_framebuffers[imageIndex];
    rpbi.renderArea = { {0, 0}, m_swapchainExtent };
    rpbi.clearValueCount = 2;
    rpbi.pClearValues = clears;
    vkCmdBeginRenderPass(cmd, &rpbi, VK_SUBPASS_CONTENTS_INLINE);

    VkViewport vp{ 0.0f, 0.0f, static_cast<float>(m_swapchainExtent.width),
                   static_cast<float>(m_swapchainExtent.height), 0.0f, 1.0f };
    VkRect2D scissor{ {0, 0}, m_swapchainExtent };
    vkCmdSetViewport(cmd, 0, 1, &vp);
    vkCmdSetScissor(cmd, 0, 1, &scissor);

    if (m_showSkybox && m_texArrayView != VK_NULL_HANDLE) {
        Mat4 viewNoTrans = view;
        viewNoTrans.m[12] = 0.0f;
        viewNoTrans.m[13] = 0.0f;
        viewNoTrans.m[14] = 0.0f;
        struct SkyboxPC {
            float viewProjNoTrans[16];
            uint32_t tex0[4];
            uint32_t tex1[4];
        } skyPc{};
        Mat4 skyVp = MulMat4(proj, viewNoTrans);
        std::memcpy(skyPc.viewProjNoTrans, skyVp.m, sizeof(Mat4));
        skyPc.tex0[0] = m_registry.skyTexIDs[0];
        skyPc.tex0[1] = m_registry.skyTexIDs[1];
        skyPc.tex0[2] = m_registry.skyTexIDs[2];
        skyPc.tex0[3] = m_registry.skyTexIDs[3];
        skyPc.tex1[0] = m_registry.skyTexIDs[4];
        skyPc.tex1[1] = m_registry.skyTexIDs[5];
        skyPc.tex1[2] = m_registry.hasSkybox ? 1u : 0u;
        skyPc.tex1[3] = 0u;

        vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, m_skyboxPipeline);
        vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, m_skyboxPipeLayout, 0, 1, &m_texDescSet, 0, nullptr);
        vkCmdPushConstants(cmd, m_skyboxPipeLayout, VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof(skyPc), &skyPc);
        vkCmdDraw(cmd, 36, 1, 0, 0);
    }

    if (m_chunkCount > 0 && m_voxelVertBuf.buffer != VK_NULL_HANDLE && m_texArrayView != VK_NULL_HANDLE) {
        VkDescriptorSet voxSets[2] = { m_cullDescSet, m_texDescSet };
        VkDeviceSize zero = 0;
        vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, m_voxelPipeline);
        vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, m_voxelPipeLayout, 0, 2, voxSets, 0, nullptr);
        vkCmdPushConstants(cmd, m_voxelPipeLayout, VK_SHADER_STAGE_VERTEX_BIT, 0, sizeof(Mat4), viewProj.m);
        vkCmdBindVertexBuffers(cmd, 0, 1, &m_voxelVertBuf.buffer, &zero);
        vkCmdDrawIndirect(cmd, m_indirectBuf.buffer, 0, m_chunkCount, sizeof(VkDrawIndirectCommand));
    }

    if (m_specialOpaqueVertCount > 0 && m_specialOpaqueVertBuf.buffer != VK_NULL_HANDLE && m_texArrayView != VK_NULL_HANDLE) {
        VkDeviceSize zero = 0;
        vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, m_specialOpaquePipeline);
        vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, m_specialPipeLayout, 0, 1, &m_texDescSet, 0, nullptr);
        vkCmdPushConstants(cmd, m_specialPipeLayout, VK_SHADER_STAGE_VERTEX_BIT, 0, sizeof(Mat4), viewProj.m);
        vkCmdBindVertexBuffers(cmd, 0, 1, &m_specialOpaqueVertBuf.buffer, &zero);
        vkCmdDraw(cmd, m_specialOpaqueVertCount, 1, 0, 0);
    }

    if (!m_mdlBatches.empty() && m_mdlVertBuf.buffer != VK_NULL_HANDLE && m_texArrayView != VK_NULL_HANDLE) {
        VkDescriptorSet mdlSets[2] = { m_mdlDescSet, m_texDescSet };
        VkDeviceSize zero = 0;
        vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, m_mdlPipeline);
        vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, m_mdlPipeLayout, 0, 2, mdlSets, 0, nullptr);
        vkCmdPushConstants(cmd, m_mdlPipeLayout, VK_SHADER_STAGE_VERTEX_BIT, 0, sizeof(Mat4), viewProj.m);
        vkCmdBindVertexBuffers(cmd, 0, 1, &m_mdlVertBuf.buffer, &zero);
        for (const auto& b : m_mdlBatches) {
            vkCmdDraw(cmd, b.vertexCount, b.instanceCount, b.firstVertex, b.firstInstance);
        }
    }

    const bool hasBillboards = (m_billboardAlphaCount > 0 || m_billboardAddCount > 0) && m_texArrayView != VK_NULL_HANDLE;
    struct BillboardPC {
        float viewProj[16];
        float camRight[4];
        float camUp[4];
        float camPos[4];
    } bbPc{};
    if (hasBillboards) {
        float camUpVec[3]{};
        Cross3(right, fwd, camUpVec);
        std::memcpy(bbPc.viewProj, viewProj.m, sizeof(Mat4));
        bbPc.camRight[0] = right[0]; bbPc.camRight[1] = right[1]; bbPc.camRight[2] = right[2];
        bbPc.camUp[0] = camUpVec[0]; bbPc.camUp[1] = camUpVec[1]; bbPc.camUp[2] = camUpVec[2];
        bbPc.camPos[0] = m_camPos[0]; bbPc.camPos[1] = m_camPos[1]; bbPc.camPos[2] = m_camPos[2];
    }

    // Pass 1: Cutout (opaque alpha >= 0.85, depth-write enabled)
    if (m_specialAlphaVertCount > 0 && m_specialAlphaVertBuf.buffer != VK_NULL_HANDLE && m_texArrayView != VK_NULL_HANDLE) {
        VkDeviceSize zero = 0;
        vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, m_specialAlphaCutoutPipeline);
        vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, m_specialPipeLayout, 0, 1, &m_texDescSet, 0, nullptr);
        vkCmdPushConstants(cmd, m_specialPipeLayout, VK_SHADER_STAGE_VERTEX_BIT, 0, sizeof(Mat4), viewProj.m);
        vkCmdBindVertexBuffers(cmd, 0, 1, &m_specialAlphaVertBuf.buffer, &zero);
        vkCmdDraw(cmd, m_specialAlphaVertCount, 1, 0, 0);
    }
    if (hasBillboards && m_billboardAlphaCount > 0 && m_billboardAlphaBuf.buffer != VK_NULL_HANDLE) {
        VkDeviceSize zero = 0;
        vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, m_billboardCutoutPipeline);
        vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, m_billboardPipeLayout, 0, 1, &m_texDescSet, 0, nullptr);
        vkCmdPushConstants(cmd, m_billboardPipeLayout, VK_SHADER_STAGE_VERTEX_BIT, 0, sizeof(bbPc), &bbPc);
        vkCmdBindVertexBuffers(cmd, 0, 1, &m_billboardAlphaBuf.buffer, &zero);
        vkCmdDraw(cmd, 6, m_billboardAlphaCount, 0, 0);
    }

    // Pass 2: Semi-transparent blend (depth-test LESS, depth-write disabled)
    if (m_specialAlphaVertCount > 0 && m_specialAlphaVertBuf.buffer != VK_NULL_HANDLE && m_texArrayView != VK_NULL_HANDLE) {
        VkDeviceSize zero = 0;
        vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, m_specialAlphaPipeline);
        vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, m_specialPipeLayout, 0, 1, &m_texDescSet, 0, nullptr);
        vkCmdPushConstants(cmd, m_specialPipeLayout, VK_SHADER_STAGE_VERTEX_BIT, 0, sizeof(Mat4), viewProj.m);
        vkCmdBindVertexBuffers(cmd, 0, 1, &m_specialAlphaVertBuf.buffer, &zero);
        vkCmdDraw(cmd, m_specialAlphaVertCount, 1, 0, 0);
    }
    if (hasBillboards) {
        VkDeviceSize zero = 0;
        if (m_billboardAlphaCount > 0 && m_billboardAlphaBuf.buffer != VK_NULL_HANDLE) {
            vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, m_billboardAlphaPipeline);
            vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, m_billboardPipeLayout, 0, 1, &m_texDescSet, 0, nullptr);
            vkCmdPushConstants(cmd, m_billboardPipeLayout, VK_SHADER_STAGE_VERTEX_BIT, 0, sizeof(bbPc), &bbPc);
            vkCmdBindVertexBuffers(cmd, 0, 1, &m_billboardAlphaBuf.buffer, &zero);
            vkCmdDraw(cmd, 6, m_billboardAlphaCount, 0, 0);
        }
        if (m_billboardAddCount > 0 && m_billboardAddBuf.buffer != VK_NULL_HANDLE) {
            vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, m_billboardAddPipeline);
            vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, m_billboardPipeLayout, 0, 1, &m_texDescSet, 0, nullptr);
            vkCmdPushConstants(cmd, m_billboardPipeLayout, VK_SHADER_STAGE_VERTEX_BIT, 0, sizeof(bbPc), &bbPc);
            vkCmdBindVertexBuffers(cmd, 0, 1, &m_billboardAddBuf.buffer, &zero);
            vkCmdDraw(cmd, 6, m_billboardAddCount, 0, 0);
        }
    }

    if (m_hoverFaceVertCount > 0 && m_hoverFaceBuf[m_frameIndex].buffer != VK_NULL_HANDLE && m_highlightFacePipeline != VK_NULL_HANDLE) {
        VkDeviceSize zero = 0;
        vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, m_highlightFacePipeline);
        vkCmdPushConstants(cmd, m_linePipeLayout, VK_SHADER_STAGE_VERTEX_BIT, 0, sizeof(Mat4), viewProj.m);
        vkCmdBindVertexBuffers(cmd, 0, 1, &m_hoverFaceBuf[m_frameIndex].buffer, &zero);
        vkCmdDraw(cmd, m_hoverFaceVertCount, 1, 0, 0);
    }

    if ((m_showEntityLinks && m_entityLinkLineVertCount > 0 && m_entityLinkLineBuf.buffer != VK_NULL_HANDLE) ||
        (m_hoverBoxLineVertCount > 0 && m_hoverBoxLineBuf[m_frameIndex].buffer != VK_NULL_HANDLE)) {
        VkDeviceSize zero = 0;
        vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, m_linePipeline);
        vkCmdPushConstants(cmd, m_linePipeLayout, VK_SHADER_STAGE_VERTEX_BIT, 0, sizeof(Mat4), viewProj.m);
        if (m_showEntityLinks && m_entityLinkLineVertCount > 0 && m_entityLinkLineBuf.buffer != VK_NULL_HANDLE) {
            vkCmdBindVertexBuffers(cmd, 0, 1, &m_entityLinkLineBuf.buffer, &zero);
            vkCmdDraw(cmd, m_entityLinkLineVertCount, 1, 0, 0);
        }
        if (m_hoverBoxLineVertCount > 0 && m_hoverBoxLineBuf[m_frameIndex].buffer != VK_NULL_HANDLE) {
            vkCmdBindVertexBuffers(cmd, 0, 1, &m_hoverBoxLineBuf[m_frameIndex].buffer, &zero);
            vkCmdDraw(cmd, m_hoverBoxLineVertCount, 1, 0, 0);
        }
    }

    RenderUiOverlay(cmd);

    vkCmdEndRenderPass(cmd);
    vkEndCommandBuffer(cmd);

    VkPipelineStageFlags waitStage = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
    VkSubmitInfo si{};
    si.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO;
    si.waitSemaphoreCount = 1;
    si.pWaitSemaphores = &m_imgAvailSem[m_frameIndex];
    si.pWaitDstStageMask = &waitStage;
    si.commandBufferCount = 1;
    si.pCommandBuffers = &cmd;
    si.signalSemaphoreCount = 1;
    si.pSignalSemaphores = &m_renderDoneSem[m_frameIndex];
    vkQueueSubmit(m_graphicsQueue, 1, &si, m_inFlightFences[m_frameIndex]);

    VkPresentInfoKHR pi{};
    pi.sType = VK_STRUCTURE_TYPE_PRESENT_INFO_KHR;
    pi.waitSemaphoreCount = 1;
    pi.pWaitSemaphores = &m_renderDoneSem[m_frameIndex];
    pi.swapchainCount = 1;
    pi.pSwapchains = &m_swapchain;
    pi.pImageIndices = &imageIndex;
    VkResult presRes = vkQueuePresentKHR(m_graphicsQueue, &pi);
    if (presRes == VK_ERROR_OUT_OF_DATE_KHR || presRes == VK_SUBOPTIMAL_KHR) {
        m_resized = true;
    }

    m_frameIndex = (m_frameIndex + 1) % MAX_FRAMES_IN_FLIGHT;
}

void VulkanNavigatorWindow::BuildNavigatorImGui() {
    if (!m_imguiCtx) return;
    ImGuiContext* prevCtx = ImGui::GetCurrentContext();
    ImGui::SetCurrentContext(m_imguiCtx);

    bool hideCursor = m_mouseLookActive && !m_showHelpMenu && !m_showCatalogMenu && !m_showInspectMenu &&
                      !m_pendingConflict.active && m_hwnd && GetForegroundWindow() == m_hwnd;
    ImGuiIO& io = ImGui::GetIO();
    if (hideCursor) {
        io.ConfigFlags |= ImGuiConfigFlags_NoMouseCursorChange;
    } else {
        io.ConfigFlags &= ~ImGuiConfigFlags_NoMouseCursorChange;
    }
    UpdateCursorVisibility(hideCursor);

    ImGui_ImplWin32_NewFrame();
    ImGui::NewFrame();
    if (hideCursor) {
        ImGui::SetMouseCursor(ImGuiMouseCursor_None);
    }

    // Crosshair and camera coordinate when no menu/modal is open
    if (!m_showHelpMenu && !m_showCatalogMenu && !m_showInspectMenu && !m_pendingConflict.active) {
        ImDrawList* fg = ImGui::GetForegroundDrawList();
        ImVec2 center(m_swapchainExtent.width * 0.5f, m_swapchainExtent.height * 0.5f);
        if (m_mouseLookActive) {
            ImU32 col = (m_editMode != NavEditMode::Freelook && m_hasHover)
                ? IM_COL32(255, 240, 80, 230)
                : IM_COL32(255, 255, 255, 180);
            fg->AddLine(ImVec2(center.x - 8, center.y), ImVec2(center.x - 2, center.y), col, 1.5f);
            fg->AddLine(ImVec2(center.x + 2, center.y), ImVec2(center.x + 8, center.y), col, 1.5f);
            fg->AddLine(ImVec2(center.x, center.y - 8), ImVec2(center.x, center.y - 2), col, 1.5f);
            fg->AddLine(ImVec2(center.x, center.y + 2), ImVec2(center.x, center.y + 8), col, 1.5f);
        }

        int camX = static_cast<int>(std::floor(m_camPos[0] / VulkanChunkMesher::kBlockUnits)) + g_vxlNegativeMaxHalfCoords.x;
        int camY = static_cast<int>(std::floor(m_camPos[1] / VulkanChunkMesher::kBlockUnits)) + g_vxlNegativeMaxHalfCoords.y;
        int camZ = static_cast<int>(std::floor(m_camPos[2] / VulkanChunkMesher::kBlockUnits)) + g_vxlNegativeMaxHalfCoords.z;
        char coordBuf[64];
        snprintf(coordBuf, sizeof(coordBuf), "(%d, %d, %d)", camX, camY, camZ);
        ImVec2 txtSz = ImGui::CalcTextSize(coordBuf);
        ImVec2 txtPos(center.x - txtSz.x * 0.5f, center.y + 14.0f);
        fg->AddRectFilled(
            ImVec2(txtPos.x - 6.0f, txtPos.y - 2.0f),
            ImVec2(txtPos.x + txtSz.x + 6.0f, txtPos.y + txtSz.y + 2.0f),
            IM_COL32(0, 0, 0, 120), 4.0f);
        fg->AddText(txtPos, IM_COL32(255, 255, 255, 225), coordBuf);
    }

    // Toast notification at top-center
    if (m_toastTimer > 0.0f && !m_toastText.empty()) {
        ImGui::SetNextWindowPos(ImVec2(m_swapchainExtent.width * 0.5f, 18.0f), ImGuiCond_Always, ImVec2(0.5f, 0.0f));
        ImGui::SetNextWindowBgAlpha(0.82f);
        ImGuiWindowFlags tf = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_AlwaysAutoResize |
                              ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_NoNav;
        if (ImGui::Begin("##NavToast", nullptr, tf)) {
            ImGui::TextUnformatted(m_toastText.c_str());
        }
        ImGui::End();
    }

    if (m_showHelpMenu) RenderHelpMenu();
    if (m_showCatalogMenu) RenderCatalogWindow();
    if (m_showInspectMenu) RenderInspectorWindow();
    if (m_pendingConflict.active) RenderConflictDialog();
    RenderBottomRightHud();

    ImGui::Render();
    ImGui::SetCurrentContext(prevCtx);
}

void VulkanNavigatorWindow::RenderCatalogWindow() {
    ImGui::SetNextWindowSize(ImVec2(880, 560), ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowPos(ImVec2(m_swapchainExtent.width * 0.5f, m_swapchainExtent.height * 0.5f),
                            ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
    bool open = m_showCatalogMenu;
    if (ImGui::Begin("Block & Entity Selection [C]", &open)) {
        const char* catLabels[] = { "All", "Normal Blocks", "Decoration", "Characters", "Triggers & Entities", "Other" };
        const int catValues[] = { -1, 0, 1, 2, 3, 4 };
        for (int i = 0; i < 6; ++i) {
            if (i > 0) ImGui::SameLine();
            bool selected = (m_catalogCategory == catValues[i]);
            if (selected) ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.25f, 0.52f, 0.85f, 1.0f));
            if (ImGui::Button(catLabels[i])) m_catalogCategory = catValues[i];
            if (selected) ImGui::PopStyleColor();
        }

        ImGui::SetNextItemWidth(300.0f);
        ImGui::InputTextWithHint("##catSearch", "Search name or ID...", m_catalogSearch, sizeof(m_catalogSearch));
        ImGui::SameLine();
        ImGui::Checkbox("Show Sub-blocks", &m_catalogShowDummies);

        ImGui::Separator();
        float availW = ImGui::GetContentRegionAvail().x;
        float gridW = std::max(360.0f, availW * 0.64f);
        m_catalogHoverPropId = 0;

        if (ImGui::BeginChild("##catGrid", ImVec2(gridW, 0), true)) {
            const float tileW = 86.0f;
            const float tileH = 98.0f;
            const float spacing = 6.0f;
            float regionW = ImGui::GetContentRegionAvail().x;
            int cols = std::max(1, static_cast<int>((regionW + spacing) / (tileW + spacing)));

            std::vector<const VoxelCatalogItem*> filtered;
            filtered.reserve(CVoxelProp::g_vecCatalog.size());
            for (const auto& item : CVoxelProp::g_vecCatalog) {
                if (!m_catalogShowDummies && item.isDummy) continue;
                if (m_catalogCategory != -1 && item.category != m_catalogCategory) continue;
                if (m_catalogSearch[0] != '\0') {
                    char idBuf[16];
                    snprintf(idBuf, sizeof(idBuf), "%u", item.propId);
                    if (!ContainsCaseInsensitive(item.name, m_catalogSearch) &&
                        std::string(idBuf).find(m_catalogSearch) == std::string::npos) {
                        continue;
                    }
                }
                filtered.push_back(&item);
            }

            ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(spacing, spacing));
            int numRows = (static_cast<int>(filtered.size()) + cols - 1) / cols;
            ImGuiListClipper clipper;
            clipper.Begin(numRows, tileH + spacing);
            while (clipper.Step()) {
                for (int row = clipper.DisplayStart; row < clipper.DisplayEnd; ++row) {
                    for (int col = 0; col < cols; ++col) {
                        size_t idx = static_cast<size_t>(row) * static_cast<size_t>(cols) + static_cast<size_t>(col);
                        if (idx >= filtered.size()) break;
                        const VoxelCatalogItem& item = *filtered[idx];

                        char idBuf[16];
                        snprintf(idBuf, sizeof(idBuf), "%u", item.propId);

                        if (col > 0) ImGui::SameLine(0.0f, spacing);
                        ImGui::PushID(static_cast<int>(item.propId));

                        bool isSelected = (m_placePropId == item.propId);
                        ImVec2 pos = ImGui::GetCursorScreenPos();
                        if (ImGui::Selectable("##tile", isSelected, ImGuiSelectableFlags_AllowDoubleClick, ImVec2(tileW, tileH))) {
                            m_placePropId = item.propId;
                            if (ImGui::IsMouseDoubleClicked(0)) {
                                open = false;
                            }
                        }
                        if (ImGui::IsItemHovered()) {
                            m_catalogHoverPropId = item.propId;
                        }

                        ImDrawList* dl = ImGui::GetWindowDrawList();
                        ImU32 borderCol = isSelected ? IM_COL32(80, 175, 255, 255) : IM_COL32(90, 95, 110, 140);
                        dl->AddRect(pos, ImVec2(pos.x + tileW, pos.y + tileH), borderCol, 4.0f, 0, isSelected ? 2.0f : 1.0f);

                        ImVec2 uv0(0, 0), uv1(1, 1);
                        ImVec2 iconMin(pos.x + (tileW - 48.0f) * 0.5f, pos.y + 6.0f);
                        ImVec2 iconMax(iconMin.x + 48.0f, iconMin.y + 48.0f);
                        if (ImGui::IsRectVisible(pos, ImVec2(pos.x + tileW, pos.y + tileH)) &&
                            GetOrLoadPropIcon(item.propId, uv0, uv1)) {
                            dl->AddImage(reinterpret_cast<ImTextureID>(m_uiIconAtlasDescSet), iconMin, iconMax, uv0, uv1);
                        } else {
                            dl->AddRectFilled(iconMin, iconMax, IM_COL32(45, 50, 62, 220), 3.0f);
                            dl->AddText(ImVec2(iconMin.x + 6.0f, iconMin.y + 16.0f), IM_COL32(180, 185, 200, 220), idBuf);
                        }

                        std::string shortName = item.name;
                        if (shortName.size() > 11) shortName = shortName.substr(0, 10) + "..";
                        ImVec2 idSz = ImGui::CalcTextSize(idBuf);
                        dl->AddText(ImVec2(pos.x + (tileW - idSz.x) * 0.5f, pos.y + 57.0f), IM_COL32(160, 205, 255, 240), idBuf);
                        ImVec2 nmSz = ImGui::CalcTextSize(shortName.c_str());
                        float nmX = pos.x + std::max(3.0f, (tileW - nmSz.x) * 0.5f);
                        dl->AddText(ImVec2(nmX, pos.y + 74.0f), IM_COL32(230, 230, 235, 245), shortName.c_str());

                        ImGui::PopID();
                    }
                }
            }
            ImGui::PopStyleVar();
        }
        ImGui::EndChild();

        ImGui::SameLine();
        if (ImGui::BeginChild("##catInfo", ImVec2(0, 0), true)) {
            uint16_t infoId = (m_catalogHoverPropId != 0) ? m_catalogHoverPropId : m_placePropId;
            CVoxelProp* infoProp = CVoxelProp::GetVoxelProp(infoId);
            const VoxelCatalogItem* infoCat = nullptr;
            for (const auto& it : CVoxelProp::g_vecCatalog) {
                if (it.propId == infoId) { infoCat = &it; break; }
            }

            ImGui::TextColored(ImVec4(0.45f, 0.85f, 1.0f, 1.0f), "Block Info");
            ImGui::Separator();

            ImVec2 uv0(0, 0), uv1(1, 1);
            if (GetOrLoadPropIcon(infoId, uv0, uv1)) {
                ImGui::Image(reinterpret_cast<ImTextureID>(m_uiIconAtlasDescSet), ImVec2(96.0f, 96.0f), uv0, uv1);
            } else {
                ImVec2 p = ImGui::GetCursorScreenPos();
                ImGui::Dummy(ImVec2(96.0f, 96.0f));
                ImGui::GetWindowDrawList()->AddRectFilled(p, ImVec2(p.x + 96.0f, p.y + 96.0f), IM_COL32(45, 50, 62, 220), 4.0f);
            }

            ImGui::Spacing();
            ImGui::Text("Prop ID: %u", infoId);
            if (infoCat) {
                ImGui::TextWrapped("Name: %s", infoCat->name.c_str());
                ImGui::Text("Category: %s", GetCategoryName(infoCat->category));
                if (!infoCat->icon.empty())
                    ImGui::TextWrapped("Icon: %s", infoCat->icon.c_str());
            }
            if (infoProp) {
                ImGui::Text("Json ID: %s", infoProp->m_strPropJsonId.c_str());
                ImGui::Text("Size: %dx%dx%d", infoProp->m_iWidth, infoProp->m_iDepth, infoProp->m_iHeight);
                ImGui::Text("Rotatable: %s", IsRotatableProp(infoProp) ? "Yes" : "No");
                ImGui::Text("Sub-block: %s", infoProp->m_iIsDummyBlock ? "Yes" : "No");
                if (infoProp->m_iEntityType != VoxelEntityType::NONE) {
                    ImGui::TextColored(ImVec4(0.5f, 1.0f, 0.5f, 1.0f), "Entity: %s",
                                       CVoxelProp::GetEntityTypeName(infoProp->m_iEntityType));
                }
                if (!infoProp->m_strModelFileName.empty()) {
                    ImGui::TextWrapped("Model: %s", infoProp->m_strModelFileName.c_str());
                }
                if (!infoProp->m_strBillBoardFileName.empty()) {
                    ImGui::TextWrapped("Billboard: %s", infoProp->m_strBillBoardFileName.c_str());
                }
            }
            ImGui::Spacing();
            ImGui::TextDisabled("Click tile to select.\nDouble-click to select & close.");
        }
        ImGui::EndChild();
    }
    ImGui::End();
    if (!open && m_showCatalogMenu) {
        m_showCatalogMenu = false;
        if (!m_showHelpMenu && !m_showInspectMenu && !m_pendingConflict.active) SetMouseLook(true);
    }
}

void VulkanNavigatorWindow::RenderInspectorWindow() {
    ImGui::SetNextWindowSize(
        ImVec2(std::min<float>(680.0f, m_swapchainExtent.width * 0.85f),
               std::min<float>(780.0f, m_swapchainExtent.height * 0.88f)),
        ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowSizeConstraints(
        ImVec2(480.0f, 400.0f),
        ImVec2(m_swapchainExtent.width * 0.95f, m_swapchainExtent.height * 0.95f));
    ImGui::SetNextWindowPos(ImVec2(m_swapchainExtent.width * 0.5f, m_swapchainExtent.height * 0.5f),
                            ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
    bool open = m_showInspectMenu;
    if (ImGui::Begin("Block Data Inspector [X]", &open)) {
        ImGui::BeginDisabled(m_pendingConflict.active);
        if (!m_world || !m_hasInspectTarget) {
            ImGui::TextDisabled("No block aimed within %.0f blocks.", kMaxInteractRange);
        } else {
            uint16_t raw = m_world->GetVoxelBlock(m_inspectCoords);
            uint16_t propId = raw & VXL_PROP_BIT;
            if (propId == 0) {
                vxl3_t w = ToWorldCoords(m_inspectCoords);
                ImGui::TextDisabled("Block at (%d, %d, %d) is empty (Air).", w.x, w.y, w.z);
            } else {
                CVoxelProp* prop = CVoxelProp::GetVoxelProp(propId);
                uint16_t rot = (raw >> 12) & 0x3u;
                vxl3_t w = ToWorldCoords(m_inspectCoords);
                ImGui::Text("Coords: (%d, %d, %d)  |  Voxel: (%d, %d, %d)  |  Raw: 0x%04X",
                            w.x, w.y, w.z, m_inspectCoords.x, m_inspectCoords.y, m_inspectCoords.z, raw);
                ImGui::Text("Prop ID: %u (%s)", propId, prop ? prop->m_strPropJsonId.c_str() : "Unknown");
                if (prop) {
                    ImGui::Text("Size: %dx%dx%d | Dummy: %d | Entity: %s (%d)",
                                prop->m_iWidth, prop->m_iDepth, prop->m_iHeight, prop->m_iIsDummyBlock,
                                CVoxelProp::GetEntityTypeName(prop->m_iEntityType), static_cast<int>(prop->m_iEntityType));
                }

                // Editable rotation
                static const char* rotNames[] = { "North (0)", "South (1)", "West (2)", "East (3)" };
                static const char* slabRotNames[] = { "1/3 (0)", "2/3 Occupied (1)", "3/3 Occupied (2)", "Bottom 1/3 Empty (3)", "Bottom 2/3 Empty (4)" };
                const bool isSlab = (prop && prop->m_bDisplayType == VoxelDisplayType::SLAB);
                const char* const* comboLabels = isSlab ? slabRotNames : rotNames;
                int rotCount = isSlab ? 5 : 4;
                int rotIdx = isSlab ? static_cast<int>((raw >> 12) & 0x7u) : static_cast<int>(rot);
                if (rotIdx >= rotCount) rotIdx = 0;
                ImGui::SetNextItemWidth(180.0f);
                if (ImGui::Combo("Rotation", &rotIdx, comboLabels, rotCount)) {
                    if (isSlab) {
                        uint16_t newAux = static_cast<uint16_t>(rotIdx & 0x7u);
                        uint16_t newVal = static_cast<uint16_t>((raw & ~0x7000u) | (newAux << 12));
                        if (newVal != raw) {
                            m_world->SetVoxelBlock(m_inspectCoords, newVal);
                            NavUndoEntry undo;
                            undo.label = "Set Slab State";
                            undo.blocks.push_back(VoxelBlockDiff{ m_inspectCoords, raw, newVal });
                            PushUndoEntry(std::move(undo));
                            m_worldDirty = true;
                            m_needMeshRebuild = true;
                        }
                    } else {
                        uint16_t newRot = static_cast<uint16_t>(rotIdx & 3);
                        SetBlockRotationAt(m_inspectCoords, newRot, m_editMode != NavEditMode::PerBlockBuild, false);
                    }
                }

                CVoxelEntity* ent = m_world->GetEntityAt(m_inspectCoords);
                if (ent) {
                    ImGui::Separator();
                    ImGui::Text("Entity Data (v%u, Parsed=%s)", ent->m_uVersion, ent->m_bParsedSchema ? "Yes" : "No");
                    const CVoxelEntitySerialization* ser = ent->m_pProp
                        ? CVoxelEntity::GetSerialization(static_cast<uint32_t>(ent->m_pProp->m_iEntityType))
                        : nullptr;

                    bool hasAnyLink = false;
                    for (int i = 0; i < 5; ++i) {
                        if (ent->m_iEncodedCoordsSend[i] != 0 || ent->m_iEncodedCoordsReceive[i] != 0) {
                            hasAnyLink = true;
                            break;
                        }
                    }
                    if (ImGui::TreeNodeEx("Links (Send / Receive)", hasAnyLink ? ImGuiTreeNodeFlags_DefaultOpen : 0)) {
                        ImGui::Text("Outgoing (Send):");
                        for (int i = 0; i < 5; ++i) {
                            if (ent->m_iEncodedCoordsSend[i] == 0) continue;
                            vxl3_t d{};
                            DecodeCoords(ent->m_iEncodedCoordsSend[i], &d);
                            vxl3_t wd = ToWorldCoords(d);
                            ImGui::BulletText("[%d] -> (%d, %d, %d)", i, wd.x, wd.y, wd.z);
                            ImGui::SameLine();
                            ImGui::PushID(100 + i);
                            if (ImGui::SmallButton("Unlink")) {
                                m_world->UnlinkEntities(m_inspectCoords, d);
                                m_worldDirty = true;
                                m_needLinkLinesRebuild = true;
                            }
                            ImGui::PopID();
                        }
                        ImGui::Text("Incoming (Receive):");
                        for (int i = 0; i < 5; ++i) {
                            if (ent->m_iEncodedCoordsReceive[i] == 0) continue;
                            vxl3_t s{};
                            DecodeCoords(ent->m_iEncodedCoordsReceive[i], &s);
                            vxl3_t ws = ToWorldCoords(s);
                            ImGui::BulletText("[%d] <- (%d, %d, %d)", i, ws.x, ws.y, ws.z);
                        }
                        ImGui::TreePop();
                    }

                    if (ImGui::TreeNodeEx("Entity Fields", ImGuiTreeNodeFlags_DefaultOpen)) {
                        auto& overrides = m_entityFieldTypeOverrides ? *m_entityFieldTypeOverrides : m_localEntityFieldTypeOverrides;
                        RenderEntityExtraFieldsEditor(ent, ser, overrides, [this]() { m_worldDirty = true; });
                        ImGui::TreePop();
                    }
                }
            }
        }
        ImGui::EndDisabled();
    }
    ImGui::End();
    if (!open && m_showInspectMenu) {
        m_showInspectMenu = false;
        if (!m_showHelpMenu && !m_showCatalogMenu && !m_pendingConflict.active) SetMouseLook(true);
    }
}

void VulkanNavigatorWindow::RenderHelpMenu() {
    ImGui::SetNextWindowSize(ImVec2(600, 0), ImGuiCond_Appearing);
    ImGui::SetNextWindowPos(ImVec2(m_swapchainExtent.width * 0.5f, m_swapchainExtent.height * 0.5f),
                            ImGuiCond_Always, ImVec2(0.5f, 0.5f));
    bool open = m_showHelpMenu;
    if (ImGui::Begin("3D Navigator Help & Settings [ESC]", &open, ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoCollapse)) {
        ImGui::TextColored(ImVec4(0.45f, 0.85f, 1.0f, 1.0f), "Navigation & Camera");
        ImGui::Separator();
        ImGui::BulletText("W A S D : Fly forward/back & strafe (hold Shift = 3x speed)");
        ImGui::BulletText("Mouse Wheel : Adjust fly speed | Tab : Toggle mouse look / cursor | Home : Reset camera");

        ImGui::Spacing();
        ImGui::TextColored(ImVec4(0.45f, 0.85f, 1.0f, 1.0f), "Edit Modes");
        ImGui::Separator();
        ImGui::BulletText("F : Toggle Freelook / last Edit Mode | R : Cycle all 5 modes | M : Toggle Normal / Per-Block Build");
        ImGui::BulletText("Normal Build : LMB Place (auto-faces camera, warns on overwrite) | RMB Delete | Shift+LMB/RMB Air Replace / Air Clear");
        ImGui::BulletText("Per-Block Build : LMB Place single block | RMB Delete single block | Shift+LMB/RMB Air Replace / Air Clear");
        ImGui::BulletText("Link Mode : LMB Pick sender, then target to link | RMB Unlink sender->target (or clear all links if no sender)");
        ImGui::BulletText("Rotate Mode : LMB / RMB Rotate CW / CCW in-place (warns on overwrite) | Shift+LMB/RMB Pivot 4-way around root");

        ImGui::Spacing();
        ImGui::TextColored(ImVec4(0.45f, 0.85f, 1.0f, 1.0f), "Tools, Menus & View");
        ImGui::Separator();
        ImGui::BulletText("C : Block & Entity Catalog | X : Inspect Block/Entity (rotation w/ overwrite check, links, typed fields & hex editor)");
        ImGui::BulletText("G : Eyedropper (pick block & rotation) | E : Activate Entity (portal, text, door/light/breakable, signal chain)");
        ImGui::BulletText("[ / ] : Prev / Next Block ID | Ctrl+Z / Ctrl+Y : Undo / Redo");
        ImGui::BulletText("B : Fullbright | K : Skybox | L : Entity Links | ESC : Cancel prompt / Close menu / Toggle Help");

        ImGui::Spacing();
        ImGui::TextColored(ImVec4(0.45f, 0.85f, 1.0f, 1.0f), "Viewer Settings");
        ImGui::Separator();
        bool fb = m_fullbright;
        if (ImGui::Checkbox("Fullbright [B]", &fb)) {
            SetFullbright(fb);
        }
        ImGui::SameLine();
        ImGui::Checkbox("Skybox [K]", &m_showSkybox);
        ImGui::SameLine();
        ImGui::Checkbox("Entity Links [L]", &m_showEntityLinks);

        int fps = m_fpsLimit;
        ImGui::SetNextItemWidth(130.0f);
        if (ImGui::InputInt("FPS Limit (0 = Unlimited)", &fps, 10, 30)) {
            SetFpsLimit(fps);
        }
        ImGui::SameLine();
        if (ImGui::Button("Unl")) SetFpsLimit(0);
        ImGui::SameLine();
        if (ImGui::Button("60")) SetFpsLimit(60);
        ImGui::SameLine();
        if (ImGui::Button("120")) SetFpsLimit(120);
        ImGui::SameLine();
        if (ImGui::Button("144")) SetFpsLimit(144);

        float fov = m_fovDeg;
        ImGui::SetNextItemWidth(130.0f);
        if (ImGui::SliderFloat("FOV", &fov, 30.0f, 120.0f, "%.0f deg")) {
            SetFov(fov);
        }
        ImGui::SameLine();
        if (ImGui::Button("65")) SetFov(65.0f);
        ImGui::SameLine();
        if (ImGui::Button("75")) SetFov(75.0f);
        ImGui::SameLine();
        if (ImGui::Button("90")) SetFov(90.0f);
        ImGui::SameLine();
        if (ImGui::Button("110")) SetFov(110.0f);

        ImGui::Spacing();
        ImGui::Separator();
        if (ImGui::Button("Resume", ImVec2(120, 0))) {
            open = false;
        }
        ImGui::SameLine();
        if (ImGui::Button("Full Reset", ImVec2(120, 0))) {
            FullReset();
        }
        ImGui::SameLine();
        if (ImGui::Button("Close Viewer", ImVec2(120, 0))) {
            m_showHelpMenu = false;
            m_closeRequested = true;
        }
    }
    ImGui::End();
    if (!open && m_showHelpMenu) {
        m_showHelpMenu = false;
        if (!m_showCatalogMenu && !m_showInspectMenu && !m_pendingConflict.active) {
            SetMouseLook(true);
        }
    }
}

void VulkanNavigatorWindow::RenderConflictDialog() {
    ImGui::SetNextWindowPos(ImVec2(m_swapchainExtent.width * 0.5f, m_swapchainExtent.height * 0.5f),
                            ImGuiCond_Always, ImVec2(0.5f, 0.5f));
    ImGui::SetNextWindowSize(ImVec2(420, 0), ImGuiCond_Always);
    ImGui::SetNextWindowFocus();
    if (ImGui::Begin("Confirm Block Overwrite", nullptr,
                     ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoSavedSettings)) {
        ImGui::TextColored(ImVec4(1.0f, 0.65f, 0.25f, 1.0f), "Placement / Rotation Conflict");
        ImGui::Separator();
        ImGui::TextWrapped("%s", m_pendingConflict.summary.c_str());
        ImGui::Text("Conflicting cells: %d", m_pendingConflict.conflictCount);
        ImGui::Spacing();
        if (ImGui::Button("Confirm Overwrite", ImVec2(150, 0))) {
            PendingConflictAction act = m_pendingConflict;
            m_pendingConflict = PendingConflictAction{};
            if (act.isSetRot) {
                SetBlockRotationAt(act.target, act.rot, act.isMultiBlock, true);
            } else if (act.isRotate) {
                RotateBlockAt(act.target, act.clockwise, act.isMultiBlock, true, act.inPlace);
            } else {
                ExecutePlaceBlock(act.target, act.propId, act.rot, act.isMultiBlock);
            }
            if (!m_showHelpMenu && !m_showCatalogMenu && !m_showInspectMenu) {
                SetMouseLook(true);
            }
        }
        ImGui::SameLine();
        if (ImGui::Button("Cancel [ESC]", ImVec2(120, 0))) {
            m_pendingConflict = PendingConflictAction{};
            if (!m_showHelpMenu && !m_showCatalogMenu && !m_showInspectMenu) {
                SetMouseLook(true);
            }
        }
    }
    ImGui::End();
}

void VulkanNavigatorWindow::RenderBottomRightHud() {
    const float pad = 14.0f;
    ImGui::SetNextWindowPos(ImVec2(m_swapchainExtent.width - pad, m_swapchainExtent.height - pad),
                            ImGuiCond_Always, ImVec2(1.0f, 1.0f));
    ImGui::SetNextWindowBgAlpha(0.76f);
    ImGuiWindowFlags flags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_AlwaysAutoResize |
                             ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_NoNav;
    if (ImGui::Begin("##NavSelectionHud", nullptr, flags)) {
        ImGui::TextColored(ImVec4(0.45f, 0.85f, 1.0f, 1.0f), "Mode: %s [R/F]", GetEditModeName(m_editMode));
        if (m_editMode == NavEditMode::Freelook) {
            ImGui::TextDisabled("Fly & Look | X: Inspect Aimed Block");
        } else if (m_editMode == NavEditMode::NormalBuild) {
            ImGui::TextDisabled("LMB: Place | RMB: Delete | Shift+LMB/RMB: Air Replace/Clear");
        } else if (m_editMode == NavEditMode::PerBlockBuild) {
            ImGui::TextDisabled("LMB: Place Single | RMB: Delete | Shift+LMB/RMB: Air Replace/Clear");
        } else if (m_editMode == NavEditMode::Link) {
            if (m_hasLinkSender) {
                vxl3_t ws = ToWorldCoords(m_linkSender);
                ImGui::TextColored(ImVec4(1.0f, 0.85f, 0.25f, 1.0f), "Sender: (%d,%d,%d) | LMB:Link RMB:Unlink",
                                   ws.x, ws.y, ws.z);
            }
            else
                ImGui::TextDisabled("LMB: Pick Sender | RMB: Clear Links");
        } else if (m_editMode == NavEditMode::Rotate) {
            ImGui::TextDisabled("LMB: Rotate CW | RMB: Rotate CCW | Shift: Pivot 4-Way");
        }

        if (m_editMode != NavEditMode::Freelook) {
            ImGui::Separator();
            CVoxelProp* selProp = CVoxelProp::GetVoxelProp(m_placePropId);
            int selCat = 4;
            for (const auto& item : CVoxelProp::g_vecCatalog) {
                if (item.propId == m_placePropId) { selCat = item.category; break; }
            }
            ImVec2 uv0(0, 0), uv1(1, 1);
            if (GetOrLoadPropIcon(m_placePropId, uv0, uv1)) {
                ImGui::Image(reinterpret_cast<ImTextureID>(m_uiIconAtlasDescSet), ImVec2(48.0f, 48.0f), uv0, uv1);
                ImGui::SameLine();
            }
            ImGui::BeginGroup();
            ImGui::Text("Selected: [%u] %s", m_placePropId, selProp ? selProp->m_strPropJsonId.c_str() : "Unknown");
            if (selProp) {
                ImGui::TextDisabled("Cat: %s | Size: %dx%dx%d | Rot: %s",
                                    GetCategoryName(selCat),
                                    selProp->m_iWidth, selProp->m_iDepth, selProp->m_iHeight,
                                    GetRotationLabel(m_placeRot));
            }
            ImGui::EndGroup();
        }

        if (m_hasHover && m_world) {
            vxl3_t root{};
            CVoxelProp* hp = nullptr;
            uint16_t hrot = 0;
            if (m_editMode != NavEditMode::PerBlockBuild) {
                m_world->ResolveMultiBlockRoot(m_hoverHit, root, hp, hrot);
            } else {
                root = m_hoverHit;
                uint16_t raw = m_world->GetVoxelBlock(root);
                hp = CVoxelProp::GetVoxelProp(raw & VXL_PROP_BIT);
                hrot = (raw >> 12) & 0x3u;
            }
            if (hp) {
                ImGui::Separator();
                vxl3_t wr = ToWorldCoords(root);
                ImGui::Text("Aim: %s (%d,%d,%d) [X:Inspect]", hp->m_strPropJsonId.c_str(), wr.x, wr.y, wr.z);
                if (m_editMode != NavEditMode::Freelook && hp->m_iEntityType != VoxelEntityType::NONE) {
                    ImGui::TextColored(ImVec4(0.5f, 1.0f, 0.5f, 1.0f), "[E] Activate (%s)",
                                       CVoxelProp::GetEntityTypeName(hp->m_iEntityType));
                }
            }
        }
        ImGui::Separator();
        ImGui::TextDisabled("ESC:Help  F:Freelook  R:Mode  C:Catalog  X:Inspect");
    }
    ImGui::End();
}

void VulkanNavigatorWindow::RenderUiOverlay(VkCommandBuffer cmd) {
    if (!m_imguiCtx || m_uiPipeline == VK_NULL_HANDLE) return;
    ImGuiContext* prevCtx = ImGui::GetCurrentContext();
    ImGui::SetCurrentContext(m_imguiCtx);
    ImDrawData* drawData = ImGui::GetDrawData();
    if (!drawData || drawData->TotalVtxCount <= 0) {
        ImGui::SetCurrentContext(prevCtx);
        return;
    }

    std::vector<UiVertex> verts;
    verts.reserve(static_cast<size_t>(drawData->TotalIdxCount));
    for (int n = 0; n < drawData->CmdListsCount; ++n) {
        const ImDrawList* cmdList = drawData->CmdLists[n];
        for (int cmdIdx = 0; cmdIdx < cmdList->CmdBuffer.Size; ++cmdIdx) {
            const ImDrawCmd& pcmd = cmdList->CmdBuffer[cmdIdx];
            if (pcmd.UserCallback) continue;
            for (unsigned int i = 0; i < pcmd.ElemCount; ++i) {
                ImDrawIdx idx = cmdList->IdxBuffer[pcmd.IdxOffset + i];
                const ImDrawVert& v = cmdList->VtxBuffer[pcmd.VtxOffset + idx];
                ImVec4 c = ImGui::ColorConvertU32ToFloat4(v.col);
                verts.push_back(UiVertex{ { v.pos.x, v.pos.y }, { v.uv.x, v.uv.y }, { c.x, c.y, c.z, c.w } });
            }
        }
    }

    if (verts.empty()) {
        ImGui::SetCurrentContext(prevCtx);
        return;
    }

    VkDeviceSize needed = verts.size() * sizeof(UiVertex);
    if (m_uiVertBuf[m_frameIndex].buffer == VK_NULL_HANDLE || m_uiVertBuf[m_frameIndex].size < needed) {
        if (m_uiVertMapped[m_frameIndex] && m_uiVertBuf[m_frameIndex].memory != VK_NULL_HANDLE) {
            vkUnmapMemory(m_device, m_uiVertBuf[m_frameIndex].memory);
            m_uiVertMapped[m_frameIndex] = nullptr;
        }
        DestroyBuffer(m_uiVertBuf[m_frameIndex]);
        VkDeviceSize allocSz = std::max<VkDeviceSize>(needed * 2, 65536);
        if (!CreateBuffer(allocSz, VK_BUFFER_USAGE_VERTEX_BUFFER_BIT,
                          VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT,
                          m_uiVertBuf[m_frameIndex])) {
            ImGui::SetCurrentContext(prevCtx);
            return;
        }
        vkMapMemory(m_device, m_uiVertBuf[m_frameIndex].memory, 0, allocSz, 0, &m_uiVertMapped[m_frameIndex]);
    }

    std::memcpy(m_uiVertMapped[m_frameIndex], verts.data(), static_cast<size_t>(needed));

    vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, m_uiPipeline);
    VkDescriptorSet boundTexSet = m_uiDescSet;
    vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, m_uiPipeLayout, 0, 1, &boundTexSet, 0, nullptr);
    VkDeviceSize zero = 0;
    vkCmdBindVertexBuffers(cmd, 0, 1, &m_uiVertBuf[m_frameIndex].buffer, &zero);

    float pc[4] = {
        2.0f / drawData->DisplaySize.x,
        2.0f / drawData->DisplaySize.y,
        -1.0f - drawData->DisplayPos.x * (2.0f / drawData->DisplaySize.x),
        -1.0f - drawData->DisplayPos.y * (2.0f / drawData->DisplaySize.y)
    };
    vkCmdPushConstants(cmd, m_uiPipeLayout, VK_SHADER_STAGE_VERTEX_BIT, 0, sizeof(pc), pc);

    uint32_t vtxOffset = 0;
    for (int n = 0; n < drawData->CmdListsCount; ++n) {
        const ImDrawList* cmdList = drawData->CmdLists[n];
        for (int cmdIdx = 0; cmdIdx < cmdList->CmdBuffer.Size; ++cmdIdx) {
            const ImDrawCmd& pcmd = cmdList->CmdBuffer[cmdIdx];
            if (pcmd.UserCallback) continue;

            VkDescriptorSet cmdSet = pcmd.GetTexID() ? reinterpret_cast<VkDescriptorSet>(pcmd.GetTexID()) : m_uiDescSet;
            if (cmdSet != boundTexSet) {
                boundTexSet = cmdSet;
                vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, m_uiPipeLayout, 0, 1, &boundTexSet, 0, nullptr);
            }

            int32_t sx = std::max<int32_t>(0, static_cast<int32_t>(pcmd.ClipRect.x - drawData->DisplayPos.x));
            int32_t sy = std::max<int32_t>(0, static_cast<int32_t>(pcmd.ClipRect.y - drawData->DisplayPos.y));
            int32_t ex = std::min<int32_t>(static_cast<int32_t>(m_swapchainExtent.width), static_cast<int32_t>(pcmd.ClipRect.z - drawData->DisplayPos.x));
            int32_t ey = std::min<int32_t>(static_cast<int32_t>(m_swapchainExtent.height), static_cast<int32_t>(pcmd.ClipRect.w - drawData->DisplayPos.y));
            if (ex > sx && ey > sy) {
                VkRect2D sc{ { sx, sy }, { static_cast<uint32_t>(ex - sx), static_cast<uint32_t>(ey - sy) } };
                vkCmdSetScissor(cmd, 0, 1, &sc);
                vkCmdDraw(cmd, pcmd.ElemCount, 1, vtxOffset, 0);
            }
            vtxOffset += pcmd.ElemCount;
        }
    }

    ImGui::SetCurrentContext(prevCtx);
}

bool VulkanNavigatorWindow::CreateBuffer(VkDeviceSize size, VkBufferUsageFlags usage,
                                         VkMemoryPropertyFlags props, GpuBuffer& outBuf) {
    outBuf.size = std::max<VkDeviceSize>(size, 64);
    VkBufferCreateInfo bci{};
    bci.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
    bci.size = outBuf.size;
    bci.usage = usage;
    bci.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    if (vkCreateBuffer(m_device, &bci, nullptr, &outBuf.buffer) != VK_SUCCESS) return false;

    VkMemoryRequirements memReq{};
    vkGetBufferMemoryRequirements(m_device, outBuf.buffer, &memReq);
    VkMemoryAllocateInfo mai{ VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, nullptr, memReq.size,
                              FindMemoryType(memReq.memoryTypeBits, props) };
    if (vkAllocateMemory(m_device, &mai, nullptr, &outBuf.memory) != VK_SUCCESS) {
        vkDestroyBuffer(m_device, outBuf.buffer, nullptr);
        outBuf.buffer = VK_NULL_HANDLE;
        return false;
    }
    vkBindBufferMemory(m_device, outBuf.buffer, outBuf.memory, 0);
    return true;
}

void VulkanNavigatorWindow::DestroyBuffer(GpuBuffer& buf) {
    if (buf.buffer != VK_NULL_HANDLE) { vkDestroyBuffer(m_device, buf.buffer, nullptr); buf.buffer = VK_NULL_HANDLE; }
    if (buf.memory != VK_NULL_HANDLE) { vkFreeMemory(m_device, buf.memory, nullptr); buf.memory = VK_NULL_HANDLE; }
    buf.size = 0;
}

bool VulkanNavigatorWindow::UploadToDeviceBuffer(const void* data, VkDeviceSize byteSize,
                                                 VkBufferUsageFlags usage, GpuBuffer& outBuf) {
    DestroyBuffer(outBuf);
    VkDeviceSize actualSize = std::max<VkDeviceSize>(byteSize, 64);

    GpuBuffer staging{};
    if (!CreateBuffer(actualSize, VK_BUFFER_USAGE_TRANSFER_SRC_BIT,
                      VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT, staging)) {
        return false;
    }
    void* mapped = nullptr;
    if (vkMapMemory(m_device, staging.memory, 0, actualSize, 0, &mapped) != VK_SUCCESS || !mapped) {
        DestroyBuffer(staging);
        return false;
    }
    if (byteSize > 0 && data) {
        std::memcpy(mapped, data, static_cast<size_t>(byteSize));
    }
    vkUnmapMemory(m_device, staging.memory);

    if (!CreateBuffer(actualSize, usage | VK_BUFFER_USAGE_TRANSFER_DST_BIT,
                      VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT, outBuf)) {
        DestroyBuffer(staging);
        return false;
    }

    VkCommandBuffer cmd = BeginSingleTimeCommands();
    VkBufferCopy copy{ 0, 0, actualSize };
    vkCmdCopyBuffer(cmd, staging.buffer, outBuf.buffer, 1, &copy);
    EndSingleTimeCommands(cmd);
    DestroyBuffer(staging);
    return true;
}

uint32_t VulkanNavigatorWindow::FindMemoryType(uint32_t typeFilter, VkMemoryPropertyFlags props) const {
    VkPhysicalDeviceMemoryProperties memProps{};
    vkGetPhysicalDeviceMemoryProperties(m_physDevice, &memProps);
    for (uint32_t i = 0; i < memProps.memoryTypeCount; ++i) {
        if ((typeFilter & (1u << i)) && (memProps.memoryTypes[i].propertyFlags & props) == props) {
            return i;
        }
    }
    return 0;
}

VkCommandBuffer VulkanNavigatorWindow::BeginSingleTimeCommands() {
    VkCommandBufferAllocateInfo alloc{ VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO, nullptr,
                                       m_cmdPool, VK_COMMAND_BUFFER_LEVEL_PRIMARY, 1 };
    VkCommandBuffer cmd = VK_NULL_HANDLE;
    vkAllocateCommandBuffers(m_device, &alloc, &cmd);
    VkCommandBufferBeginInfo begin{ VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO, nullptr,
                                    VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT, nullptr };
    vkBeginCommandBuffer(cmd, &begin);
    return cmd;
}

void VulkanNavigatorWindow::EndSingleTimeCommands(VkCommandBuffer cmd) {
    vkEndCommandBuffer(cmd);
    VkSubmitInfo si{ VK_STRUCTURE_TYPE_SUBMIT_INFO, nullptr, 0, nullptr, nullptr, 1, &cmd, 0, nullptr };
    vkQueueSubmit(m_graphicsQueue, 1, &si, VK_NULL_HANDLE);
    vkQueueWaitIdle(m_graphicsQueue);
    vkFreeCommandBuffers(m_device, m_cmdPool, 1, &cmd);
}

void VulkanNavigatorWindow::CleanupVulkan() {
    if (m_device != VK_NULL_HANDLE) {
        vkDeviceWaitIdle(m_device);
        DestroyBuffer(m_voxelVertBuf);
        DestroyBuffer(m_chunkBuf);
        DestroyBuffer(m_indirectBuf);
        DestroyBuffer(m_mdlVertBuf);
        DestroyBuffer(m_mdlInstBuf);
        DestroyBuffer(m_specialOpaqueVertBuf);
        DestroyBuffer(m_specialAlphaVertBuf);
        DestroyBuffer(m_billboardAlphaBuf);
        DestroyBuffer(m_billboardAddBuf);
        DestroyBuffer(m_entityLinkLineBuf);
        for (uint32_t i = 0; i < MAX_FRAMES_IN_FLIGHT; ++i) {
            if (m_hoverBoxMapped[i] && m_hoverBoxLineBuf[i].memory != VK_NULL_HANDLE) {
                vkUnmapMemory(m_device, m_hoverBoxLineBuf[i].memory);
                m_hoverBoxMapped[i] = nullptr;
            }
            DestroyBuffer(m_hoverBoxLineBuf[i]);
            if (m_hoverFaceMapped[i] && m_hoverFaceBuf[i].memory != VK_NULL_HANDLE) {
                vkUnmapMemory(m_device, m_hoverFaceBuf[i].memory);
                m_hoverFaceMapped[i] = nullptr;
            }
            DestroyBuffer(m_hoverFaceBuf[i]);
            if (m_uiVertMapped[i] && m_uiVertBuf[i].memory != VK_NULL_HANDLE) {
                vkUnmapMemory(m_device, m_uiVertBuf[i].memory);
                m_uiVertMapped[i] = nullptr;
            }
            DestroyBuffer(m_uiVertBuf[i]);
        }

        DestroyUiIconAtlas();

        if (m_texArrayView != VK_NULL_HANDLE) { vkDestroyImageView(m_device, m_texArrayView, nullptr); m_texArrayView = VK_NULL_HANDLE; }
        if (m_texArrayImage != VK_NULL_HANDLE) { vkDestroyImage(m_device, m_texArrayImage, nullptr); m_texArrayImage = VK_NULL_HANDLE; }
        if (m_texArrayMemory != VK_NULL_HANDLE) { vkFreeMemory(m_device, m_texArrayMemory, nullptr); m_texArrayMemory = VK_NULL_HANDLE; }
        if (m_texSampler != VK_NULL_HANDLE) { vkDestroySampler(m_device, m_texSampler, nullptr); m_texSampler = VK_NULL_HANDLE; }

        if (m_uiFontView != VK_NULL_HANDLE) { vkDestroyImageView(m_device, m_uiFontView, nullptr); m_uiFontView = VK_NULL_HANDLE; }
        if (m_uiFontImage != VK_NULL_HANDLE) { vkDestroyImage(m_device, m_uiFontImage, nullptr); m_uiFontImage = VK_NULL_HANDLE; }
        if (m_uiFontMemory != VK_NULL_HANDLE) { vkFreeMemory(m_device, m_uiFontMemory, nullptr); m_uiFontMemory = VK_NULL_HANDLE; }
        if (m_uiFontSampler != VK_NULL_HANDLE) { vkDestroySampler(m_device, m_uiFontSampler, nullptr); m_uiFontSampler = VK_NULL_HANDLE; }

        if (m_cullPipeline != VK_NULL_HANDLE) { vkDestroyPipeline(m_device, m_cullPipeline, nullptr); m_cullPipeline = VK_NULL_HANDLE; }
        if (m_cullPipeLayout != VK_NULL_HANDLE) { vkDestroyPipelineLayout(m_device, m_cullPipeLayout, nullptr); m_cullPipeLayout = VK_NULL_HANDLE; }
        if (m_voxelPipeline != VK_NULL_HANDLE) { vkDestroyPipeline(m_device, m_voxelPipeline, nullptr); m_voxelPipeline = VK_NULL_HANDLE; }
        if (m_voxelPipeLayout != VK_NULL_HANDLE) { vkDestroyPipelineLayout(m_device, m_voxelPipeLayout, nullptr); m_voxelPipeLayout = VK_NULL_HANDLE; }
        if (m_mdlPipeline != VK_NULL_HANDLE) { vkDestroyPipeline(m_device, m_mdlPipeline, nullptr); m_mdlPipeline = VK_NULL_HANDLE; }
        if (m_mdlPipeLayout != VK_NULL_HANDLE) { vkDestroyPipelineLayout(m_device, m_mdlPipeLayout, nullptr); m_mdlPipeLayout = VK_NULL_HANDLE; }
        if (m_specialOpaquePipeline != VK_NULL_HANDLE) { vkDestroyPipeline(m_device, m_specialOpaquePipeline, nullptr); m_specialOpaquePipeline = VK_NULL_HANDLE; }
        if (m_specialAlphaCutoutPipeline != VK_NULL_HANDLE) { vkDestroyPipeline(m_device, m_specialAlphaCutoutPipeline, nullptr); m_specialAlphaCutoutPipeline = VK_NULL_HANDLE; }
        if (m_specialAlphaPipeline != VK_NULL_HANDLE) { vkDestroyPipeline(m_device, m_specialAlphaPipeline, nullptr); m_specialAlphaPipeline = VK_NULL_HANDLE; }
        if (m_specialPipeLayout != VK_NULL_HANDLE) { vkDestroyPipelineLayout(m_device, m_specialPipeLayout, nullptr); m_specialPipeLayout = VK_NULL_HANDLE; }
        if (m_billboardCutoutPipeline != VK_NULL_HANDLE) { vkDestroyPipeline(m_device, m_billboardCutoutPipeline, nullptr); m_billboardCutoutPipeline = VK_NULL_HANDLE; }
        if (m_billboardAlphaPipeline != VK_NULL_HANDLE) { vkDestroyPipeline(m_device, m_billboardAlphaPipeline, nullptr); m_billboardAlphaPipeline = VK_NULL_HANDLE; }
        if (m_billboardAddPipeline != VK_NULL_HANDLE) { vkDestroyPipeline(m_device, m_billboardAddPipeline, nullptr); m_billboardAddPipeline = VK_NULL_HANDLE; }
        if (m_billboardPipeLayout != VK_NULL_HANDLE) { vkDestroyPipelineLayout(m_device, m_billboardPipeLayout, nullptr); m_billboardPipeLayout = VK_NULL_HANDLE; }
        if (m_skyboxPipeline != VK_NULL_HANDLE) { vkDestroyPipeline(m_device, m_skyboxPipeline, nullptr); m_skyboxPipeline = VK_NULL_HANDLE; }
        if (m_skyboxPipeLayout != VK_NULL_HANDLE) { vkDestroyPipelineLayout(m_device, m_skyboxPipeLayout, nullptr); m_skyboxPipeLayout = VK_NULL_HANDLE; }
        if (m_linePipeline != VK_NULL_HANDLE) { vkDestroyPipeline(m_device, m_linePipeline, nullptr); m_linePipeline = VK_NULL_HANDLE; }
        if (m_highlightFacePipeline != VK_NULL_HANDLE) { vkDestroyPipeline(m_device, m_highlightFacePipeline, nullptr); m_highlightFacePipeline = VK_NULL_HANDLE; }
        if (m_linePipeLayout != VK_NULL_HANDLE) { vkDestroyPipelineLayout(m_device, m_linePipeLayout, nullptr); m_linePipeLayout = VK_NULL_HANDLE; }
        if (m_uiPipeline != VK_NULL_HANDLE) { vkDestroyPipeline(m_device, m_uiPipeline, nullptr); m_uiPipeline = VK_NULL_HANDLE; }
        if (m_uiPipeLayout != VK_NULL_HANDLE) { vkDestroyPipelineLayout(m_device, m_uiPipeLayout, nullptr); m_uiPipeLayout = VK_NULL_HANDLE; }

        if (m_descPool != VK_NULL_HANDLE) { vkDestroyDescriptorPool(m_device, m_descPool, nullptr); m_descPool = VK_NULL_HANDLE; }
        m_cullDescSet = VK_NULL_HANDLE;
        m_mdlDescSet = VK_NULL_HANDLE;
        m_texDescSet = VK_NULL_HANDLE;
        m_uiDescSet = VK_NULL_HANDLE;
        m_uiIconAtlasDescSet = VK_NULL_HANDLE;
        if (m_cullSetLayout != VK_NULL_HANDLE) { vkDestroyDescriptorSetLayout(m_device, m_cullSetLayout, nullptr); m_cullSetLayout = VK_NULL_HANDLE; }
        if (m_mdlSetLayout != VK_NULL_HANDLE) { vkDestroyDescriptorSetLayout(m_device, m_mdlSetLayout, nullptr); m_mdlSetLayout = VK_NULL_HANDLE; }
        if (m_texSetLayout != VK_NULL_HANDLE) { vkDestroyDescriptorSetLayout(m_device, m_texSetLayout, nullptr); m_texSetLayout = VK_NULL_HANDLE; }

        DestroySwapchainAndTargets();
        if (m_renderPass != VK_NULL_HANDLE) { vkDestroyRenderPass(m_device, m_renderPass, nullptr); m_renderPass = VK_NULL_HANDLE; }

        for (uint32_t i = 0; i < MAX_FRAMES_IN_FLIGHT; ++i) {
            if (m_imgAvailSem[i] != VK_NULL_HANDLE) { vkDestroySemaphore(m_device, m_imgAvailSem[i], nullptr); m_imgAvailSem[i] = VK_NULL_HANDLE; }
            if (m_renderDoneSem[i] != VK_NULL_HANDLE) { vkDestroySemaphore(m_device, m_renderDoneSem[i], nullptr); m_renderDoneSem[i] = VK_NULL_HANDLE; }
            if (m_inFlightFences[i] != VK_NULL_HANDLE) { vkDestroyFence(m_device, m_inFlightFences[i], nullptr); m_inFlightFences[i] = VK_NULL_HANDLE; }
            m_cmdBuffers[i] = VK_NULL_HANDLE;
        }
        if (m_cmdPool != VK_NULL_HANDLE) { vkDestroyCommandPool(m_device, m_cmdPool, nullptr); m_cmdPool = VK_NULL_HANDLE; }
        vkDestroyDevice(m_device, nullptr);
        m_device = VK_NULL_HANDLE;
    }
    if (m_surface != VK_NULL_HANDLE && m_instance != VK_NULL_HANDLE) {
        vkDestroySurfaceKHR(m_instance, m_surface, nullptr);
        m_surface = VK_NULL_HANDLE;
    }
    if (m_instance != VK_NULL_HANDLE) {
        vkDestroyInstance(m_instance, nullptr);
        m_instance = VK_NULL_HANDLE;
    }
    m_physDevice = VK_NULL_HANDLE;
    m_graphicsQueue = VK_NULL_HANDLE;
    m_frameIndex = 0;
    m_chunkCount = 0;
    m_mdlInstCount = 0;
    m_mdlBatches.clear();
}

bool VulkanNavigatorWindow::RaycastVoxel(vxl3_t& outHit, vxl3_t& outNormal, float maxDistBlocks) const {
    if (!m_world || !m_world->m_bLoaded) return false;

    float yawRad = m_yaw * kDegToRad;
    float pitchRad = m_pitch * kDegToRad;
    float dir[3] = {
        std::cos(pitchRad) * std::cos(yawRad),
        std::cos(pitchRad) * std::sin(yawRad),
        std::sin(pitchRad)
    };

    float ox = m_camPos[0] / VulkanChunkMesher::kBlockUnits;
    float oy = m_camPos[1] / VulkanChunkMesher::kBlockUnits;
    float oz = m_camPos[2] / VulkanChunkMesher::kBlockUnits;

    int ix = static_cast<int>(std::floor(ox));
    int iy = static_cast<int>(std::floor(oy));
    int iz = static_cast<int>(std::floor(oz));

    int stepX = (dir[0] >= 0.0f) ? 1 : -1;
    int stepY = (dir[1] >= 0.0f) ? 1 : -1;
    int stepZ = (dir[2] >= 0.0f) ? 1 : -1;

    auto safeInv = [](float v) { return (std::abs(v) > 1e-6f) ? (1.0f / std::abs(v)) : 1e30f; };
    float tDeltaX = safeInv(dir[0]);
    float tDeltaY = safeInv(dir[1]);
    float tDeltaZ = safeInv(dir[2]);

    float tMaxX = (dir[0] >= 0.0f) ? ((ix + 1.0f - ox) * tDeltaX) : ((ox - ix) * tDeltaX);
    float tMaxY = (dir[1] >= 0.0f) ? ((iy + 1.0f - oy) * tDeltaY) : ((oy - iy) * tDeltaY);
    float tMaxZ = (dir[2] >= 0.0f) ? ((iz + 1.0f - oz) * tDeltaZ) : ((oz - iz) * tDeltaZ);

    vxl3_t lastNormal{ 0, 0, 1 };
    float t = 0.0f;
    for (int iter = 0; iter < 512 && t <= maxDistBlocks; ++iter) {
        if (ix >= 0 && ix < VulkanChunkMesher::kWorldMaxX &&
            iy >= 0 && iy < VulkanChunkMesher::kWorldMaxY &&
            iz >= 0 && iz < VulkanChunkMesher::kWorldMaxZ) {
            uint16_t raw = m_world->GetVoxelBlock({ ix, iy, iz });
            if ((raw & VXL_PROP_BIT) != 0) {
                outHit = { ix, iy, iz };
                outNormal = lastNormal;
                return true;
            }
        }
        if (tMaxX < tMaxY && tMaxX < tMaxZ) {
            t = tMaxX; tMaxX += tDeltaX; ix += stepX; lastNormal = { -stepX, 0, 0 };
        } else if (tMaxY < tMaxZ) {
            t = tMaxY; tMaxY += tDeltaY; iy += stepY; lastNormal = { 0, -stepY, 0 };
        } else {
            t = tMaxZ; tMaxZ += tDeltaZ; iz += stepZ; lastNormal = { 0, 0, -stepZ };
        }
    }
    return false;
}

bool VulkanNavigatorWindow::IsShiftDown() const {
    return (GetAsyncKeyState(VK_SHIFT) & 0x8000) != 0;
}

vxl3_t VulkanNavigatorWindow::ComputeAirPlaceTarget() const {
    float yawRad = m_yaw * kDegToRad;
    float pitchRad = m_pitch * kDegToRad;
    float dir[3] = {
        std::cos(pitchRad) * std::cos(yawRad),
        std::cos(pitchRad) * std::sin(yawRad),
        std::sin(pitchRad)
    };
    const float distBlocks = 3.5f;
    float bx = (m_camPos[0] / VulkanChunkMesher::kBlockUnits) + dir[0] * distBlocks;
    float by = (m_camPos[1] / VulkanChunkMesher::kBlockUnits) + dir[1] * distBlocks;
    float bz = (m_camPos[2] / VulkanChunkMesher::kBlockUnits) + dir[2] * distBlocks;
    return vxl3_t{
        std::clamp(static_cast<int>(std::floor(bx)), 0, VulkanChunkMesher::kWorldMaxX - 1),
        std::clamp(static_cast<int>(std::floor(by)), 0, VulkanChunkMesher::kWorldMaxY - 1),
        std::clamp(static_cast<int>(std::floor(bz)), 0, VulkanChunkMesher::kWorldMaxZ - 1)
    };
}

void VulkanNavigatorWindow::UpdateHoverBox() {
    vxl3_t hit{}, norm{};
    bool has = RaycastVoxel(hit, norm, kMaxInteractRange);
    m_hasHover = has;
    m_hoverHit = hit;
    m_hoverNormal = norm;

    std::vector<LineVertex> lineVerts;
    std::vector<LineVertex> faceVerts;
    lineVerts.reserve(64);
    faceVerts.reserve(160);

    auto appendBoxHighlight = [&](int minX, int minY, int minZ, int maxX, int maxY, int maxZ,
                                  const float lineCol[4], const float faceCol[4],
                                  bool hasAimNormal, const vxl3_t& aimNormal) {
        const float s = VulkanChunkMesher::kBlockUnits;
        const float eps = 0.6f;
        float x0 = minX * s - eps, y0 = minY * s - eps, z0 = minZ * s - eps;
        float x1 = maxX * s + eps, y1 = maxY * s + eps, z1 = maxZ * s + eps;

        auto addEdge = [&](float ax, float ay, float az, float bx, float by, float bz) {
            lineVerts.push_back(LineVertex{ {ax, ay, az}, {lineCol[0], lineCol[1], lineCol[2], lineCol[3]} });
            lineVerts.push_back(LineVertex{ {bx, by, bz}, {lineCol[0], lineCol[1], lineCol[2], lineCol[3]} });
        };
        addEdge(x0,y0,z0, x1,y0,z0); addEdge(x1,y0,z0, x1,y1,z0); addEdge(x1,y1,z0, x0,y1,z0); addEdge(x0,y1,z0, x0,y0,z0);
        addEdge(x0,y0,z1, x1,y0,z1); addEdge(x1,y0,z1, x1,y1,z1); addEdge(x1,y1,z1, x0,y1,z1); addEdge(x0,y1,z1, x0,y0,z1);
        addEdge(x0,y0,z0, x0,y0,z1); addEdge(x1,y0,z0, x1,y0,z1); addEdge(x1,y1,z0, x1,y1,z1); addEdge(x0,y1,z0, x0,y1,z1);

        auto addQuad = [&](float ax, float ay, float az, float bx, float by, float bz,
                           float cx, float cy, float cz, float dx, float dy, float dz, float alphaMult) {
            float c[4] = { faceCol[0], faceCol[1], faceCol[2], std::min(0.65f, faceCol[3] * alphaMult) };
            faceVerts.push_back(LineVertex{ {ax, ay, az}, {c[0], c[1], c[2], c[3]} });
            faceVerts.push_back(LineVertex{ {bx, by, bz}, {c[0], c[1], c[2], c[3]} });
            faceVerts.push_back(LineVertex{ {cx, cy, cz}, {c[0], c[1], c[2], c[3]} });
            faceVerts.push_back(LineVertex{ {ax, ay, az}, {c[0], c[1], c[2], c[3]} });
            faceVerts.push_back(LineVertex{ {cx, cy, cz}, {c[0], c[1], c[2], c[3]} });
            faceVerts.push_back(LineVertex{ {dx, dy, dz}, {c[0], c[1], c[2], c[3]} });
        };
        addQuad(x1,y0,z0, x1,y1,z0, x1,y1,z1, x1,y0,z1, (hasAimNormal && aimNormal.x > 0) ? 1.8f : 1.0f); // +X
        addQuad(x0,y1,z0, x0,y0,z0, x0,y0,z1, x0,y1,z1, (hasAimNormal && aimNormal.x < 0) ? 1.8f : 1.0f); // -X
        addQuad(x1,y1,z0, x0,y1,z0, x0,y1,z1, x1,y1,z1, (hasAimNormal && aimNormal.y > 0) ? 1.8f : 1.0f); // +Y
        addQuad(x0,y0,z0, x1,y0,z0, x1,y0,z1, x0,y0,z1, (hasAimNormal && aimNormal.y < 0) ? 1.8f : 1.0f); // -Y
        addQuad(x0,y0,z1, x1,y0,z1, x1,y1,z1, x0,y1,z1, (hasAimNormal && aimNormal.z > 0) ? 1.8f : 1.0f); // +Z
        addQuad(x0,y1,z0, x1,y1,z0, x1,y0,z0, x0,y0,z0, (hasAimNormal && aimNormal.z < 0) ? 1.8f : 1.0f); // -Z
    };

    if (has) {
        int minX = hit.x, minY = hit.y, minZ = hit.z;
        int maxX = hit.x + 1, maxY = hit.y + 1, maxZ = hit.z + 1;
        bool hasMultiRoot = false;
        vxl3_t multiRoot{};

        if (m_editMode != NavEditMode::PerBlockBuild && m_world) {
            vxl3_t root{};
            CVoxelProp* prop = nullptr;
            uint16_t rot = 0;
            if (m_world->ResolveMultiBlockRoot(hit, root, prop, rot) && prop && prop->m_pBlocks) {
                hasMultiRoot = true;
                multiRoot = root;
                CVoxelProp_MultiBlockBound bound;
                bound.GetBound(&root, prop, rot);
                bound.ResetIndex();
                bool first = true;
                while (bound.NextValidBlock()) {
                    const vxl3_t& c = bound.m_vxlWorldCoords;
                    if (first) {
                        minX = c.x; maxX = c.x + 1;
                        minY = c.y; maxY = c.y + 1;
                        minZ = c.z; maxZ = c.z + 1;
                        first = false;
                    } else {
                        minX = std::min(minX, c.x); maxX = std::max(maxX, c.x + 1);
                        minY = std::min(minY, c.y); maxY = std::max(maxY, c.y + 1);
                        minZ = std::min(minZ, c.z); maxZ = std::max(maxZ, c.z + 1);
                    }
                }
            }
        }

        float lineCol[4] = { 1.0f, 0.95f, 0.25f, 1.0f };
        float faceCol[4] = { 1.0f, 0.90f, 0.20f, 0.20f };
        if (m_editMode == NavEditMode::Freelook) {
            lineCol[0] = 0.85f; lineCol[1] = 0.95f; lineCol[2] = 1.0f;
            faceCol[0] = 0.65f; faceCol[1] = 0.85f; faceCol[2] = 1.0f; faceCol[3] = 0.16f;
        } else if (m_editMode == NavEditMode::Link) {
            lineCol[0] = 0.2f; lineCol[1] = 0.95f; lineCol[2] = 1.0f;
            faceCol[0] = 0.2f; faceCol[1] = 0.95f; faceCol[2] = 1.0f;
        } else if (m_editMode == NavEditMode::Rotate) {
            lineCol[0] = 0.4f; lineCol[1] = 1.0f; lineCol[2] = 0.4f;
            faceCol[0] = 0.4f; faceCol[1] = 1.0f; faceCol[2] = 0.4f;
        }
        appendBoxHighlight(minX, minY, minZ, maxX, maxY, maxZ, lineCol, faceCol, true, norm);

        if (hasMultiRoot) {
            float rootLineCol[4] = { 1.0f, 0.15f, 0.15f, 1.0f };
            float rootFaceCol[4] = { 1.0f, 0.15f, 0.15f, 0.32f };
            appendBoxHighlight(multiRoot.x, multiRoot.y, multiRoot.z,
                               multiRoot.x + 1, multiRoot.y + 1, multiRoot.z + 1,
                               rootLineCol, rootFaceCol, false, vxl3_t{0,0,0});
        }
    }

    // Will-be-placed highlight in NormalBuild / PerBlockBuild modes
    if ((m_editMode == NavEditMode::NormalBuild || m_editMode == NavEditMode::PerBlockBuild) && m_world) {
        bool shiftAir = IsShiftDown();
        bool hasPlaceTarget = false;
        vxl3_t target{};
        if (has && !shiftAir) {
            target = { hit.x + norm.x, hit.y + norm.y, hit.z + norm.z };
            hasPlaceTarget = true;
        } else if (shiftAir) {
            target = ComputeAirPlaceTarget();
            hasPlaceTarget = true;
        }
        if (hasPlaceTarget &&
            target.x >= 0 && target.x < VulkanChunkMesher::kWorldMaxX &&
            target.y >= 0 && target.y < VulkanChunkMesher::kWorldMaxY &&
            target.z >= 0 && target.z < VulkanChunkMesher::kWorldMaxZ) {
            CVoxelProp* prop = CVoxelProp::GetVoxelProp(m_placePropId);
            uint16_t placeRot = IsRotatableProp(prop) ? ComputeCameraFacingRot() : 0;
            bool multi = (m_editMode == NavEditMode::NormalBuild && prop && prop->m_pBlocks);
            int conflicts = CountPlacementConflicts(target, m_placePropId, placeRot, multi);

            int pMinX = target.x, pMinY = target.y, pMinZ = target.z;
            int pMaxX = target.x + 1, pMaxY = target.y + 1, pMaxZ = target.z + 1;
            if (multi) {
                CVoxelProp_MultiBlockBound bound;
                bound.GetBound(&target, prop, placeRot);
                bound.ResetIndex();
                bool first = true;
                while (bound.NextValidBlock()) {
                    const vxl3_t& c = bound.m_vxlWorldCoords;
                    if (first) {
                        pMinX = c.x; pMaxX = c.x + 1;
                        pMinY = c.y; pMaxY = c.y + 1;
                        pMinZ = c.z; pMaxZ = c.z + 1;
                        first = false;
                    } else {
                        pMinX = std::min(pMinX, c.x); pMaxX = std::max(pMaxX, c.x + 1);
                        pMinY = std::min(pMinY, c.y); pMaxY = std::max(pMaxY, c.y + 1);
                        pMinZ = std::min(pMinZ, c.z); pMaxZ = std::max(pMaxZ, c.z + 1);
                    }
                }
            }

            float pLineCol[4] = { 0.25f, 1.0f, 0.45f, 1.0f };
            float pFaceCol[4] = { 0.25f, 1.0f, 0.45f, 0.22f };
            if (!shiftAir && conflicts > 0) {
                pLineCol[0] = 1.0f; pLineCol[1] = 0.35f; pLineCol[2] = 0.25f;
                pFaceCol[0] = 1.0f; pFaceCol[1] = 0.30f; pFaceCol[2] = 0.20f; pFaceCol[3] = 0.28f;
            }
            appendBoxHighlight(pMinX, pMinY, pMinZ, pMaxX, pMaxY, pMaxZ, pLineCol, pFaceCol, false, vxl3_t{0,0,0});
        }
    }

    if (m_editMode == NavEditMode::Link && m_hasLinkSender) {
        const float s = VulkanChunkMesher::kBlockUnits;
        float sx = (m_linkSender.x + 0.5f) * s;
        float sy = (m_linkSender.y + 0.5f) * s;
        float sz = (m_linkSender.z + 0.5f) * s;
        float ex = has ? (hit.x + 0.5f) * s : (m_camPos[0] + std::cos(m_pitch * kDegToRad) * std::cos(m_yaw * kDegToRad) * 120.0f);
        float ey = has ? (hit.y + 0.5f) * s : (m_camPos[1] + std::cos(m_pitch * kDegToRad) * std::sin(m_yaw * kDegToRad) * 120.0f);
        float ez = has ? (hit.z + 0.5f) * s : (m_camPos[2] + std::sin(m_pitch * kDegToRad) * 120.0f);
        lineVerts.push_back(LineVertex{ {sx, sy, sz}, {0.2f, 1.0f, 0.9f, 1.0f} });
        lineVerts.push_back(LineVertex{ {ex, ey, ez}, {1.0f, 0.9f, 0.2f, 1.0f} });
    }

    m_hoverBoxLineVertCount = static_cast<uint32_t>(std::min<size_t>(lineVerts.size(), 256));
    if (m_hoverBoxLineVertCount > 0 && m_hoverBoxMapped[m_frameIndex]) {
        std::memcpy(m_hoverBoxMapped[m_frameIndex], lineVerts.data(), m_hoverBoxLineVertCount * sizeof(LineVertex));
    }

    m_hoverFaceVertCount = static_cast<uint32_t>(std::min<size_t>(faceVerts.size(), 512));
    if (m_hoverFaceVertCount > 0 && m_hoverFaceMapped[m_frameIndex]) {
        std::memcpy(m_hoverFaceMapped[m_frameIndex], faceVerts.data(), m_hoverFaceVertCount * sizeof(LineVertex));
    }
}

void VulkanNavigatorWindow::RemoveMultiBlockAt(const vxl3_t& root, CVoxelProp* prop, uint16_t rot, std::vector<VoxelBlockDiff>* outDiffs) {
    if (!m_world) return;
    if (prop && prop->m_pBlocks) {
        CVoxelProp_MultiBlockBound bound;
        bound.GetBound(&root, prop, rot);
        bound.ResetIndex();
        while (bound.NextValidBlock()) {
            const vxl3_t& c = bound.m_vxlWorldCoords;
            if (c.x < 0 || c.x >= VulkanChunkMesher::kWorldMaxX ||
                c.y < 0 || c.y >= VulkanChunkMesher::kWorldMaxY ||
                c.z < 0 || c.z >= VulkanChunkMesher::kWorldMaxZ) continue;
            uint16_t oldVal = m_world->GetVoxelBlock(c);
            m_world->SetVoxelBlock(c, 0);
            if (outDiffs) outDiffs->push_back(VoxelBlockDiff{ c, oldVal, 0 });
            vxl3_t cc{ c.x / 16, c.y / 16, c.z / 16 };
            if (CVoxelChunk* ch = m_world->GetChunk(&cc)) {
                ch->SetChunkNeighbor(&c);
            }
        }
    } else {
        uint16_t oldVal = m_world->GetVoxelBlock(root);
        m_world->SetVoxelBlock(root, 0);
        if (outDiffs) outDiffs->push_back(VoxelBlockDiff{ root, oldVal, 0 });
        vxl3_t cc{ root.x / 16, root.y / 16, root.z / 16 };
        if (CVoxelChunk* ch = m_world->GetChunk(&cc)) {
            ch->SetChunkNeighbor(&root);
        }
    }
}

void VulkanNavigatorWindow::PlaceMultiBlockAt(const vxl3_t& root, CVoxelProp* prop, uint16_t rot, std::vector<VoxelBlockDiff>* outDiffs) {
    if (!m_world) return;
    if (prop && prop->m_pBlocks) {
        CVoxelProp_MultiBlockBound bound;
        bound.GetBound(&root, prop, rot);
        bound.ResetIndex();
        while (bound.NextValidBlock()) {
            const vxl3_t& c = bound.m_vxlWorldCoords;
            if (c.x < 0 || c.x >= VulkanChunkMesher::kWorldMaxX ||
                c.y < 0 || c.y >= VulkanChunkMesher::kWorldMaxY ||
                c.z < 0 || c.z >= VulkanChunkMesher::kWorldMaxZ) continue;
            uint16_t subId = static_cast<uint16_t>(prop->m_pBlocks[bound.m_iIndexFound] & VXL_PROP_BIT);
            if (subId == 0) continue;
            uint16_t oldVal = m_world->GetVoxelBlock(c);
            uint16_t val = static_cast<uint16_t>((subId & VXL_PROP_BIT) | ((rot & 0x3u) << 12));
            m_world->SetVoxelBlock(c, val);
            if (outDiffs) outDiffs->push_back(VoxelBlockDiff{ c, oldVal, val });
            vxl3_t cc{ c.x / 16, c.y / 16, c.z / 16 };
            if (CVoxelChunk* ch = m_world->GetChunk(&cc)) {
                ch->SetEmptyChunkNeighbor(&c, &root);
            }
        }
    } else {
        uint16_t oldVal = m_world->GetVoxelBlock(root);
        uint16_t val = static_cast<uint16_t>((prop ? prop->m_usPropIDx : m_placePropId) & VXL_PROP_BIT | ((rot & 0x3u) << 12));
        m_world->SetVoxelBlock(root, val);
        if (outDiffs) outDiffs->push_back(VoxelBlockDiff{ root, oldVal, val });
    }
}

int VulkanNavigatorWindow::CountPlacementConflicts(const vxl3_t& target, uint16_t propId, uint16_t rot, bool multiBlock) const {
    if (!m_world) return 0;
    CVoxelProp* prop = CVoxelProp::GetVoxelProp(propId);
    int conflicts = 0;
    if (multiBlock && prop && prop->m_pBlocks) {
        CVoxelProp_MultiBlockBound bound;
        bound.GetBound(&target, prop, rot);
        bound.ResetIndex();
        while (bound.NextValidBlock()) {
            const vxl3_t& c = bound.m_vxlWorldCoords;
            if (c.x < 0 || c.x >= VulkanChunkMesher::kWorldMaxX ||
                c.y < 0 || c.y >= VulkanChunkMesher::kWorldMaxY ||
                c.z < 0 || c.z >= VulkanChunkMesher::kWorldMaxZ) continue;
            uint16_t subId = static_cast<uint16_t>(prop->m_pBlocks[bound.m_iIndexFound] & VXL_PROP_BIT);
            if (subId == 0) continue;
            if ((m_world->GetVoxelBlock(c) & VXL_PROP_BIT) != 0) ++conflicts;
        }
    } else {
        if ((m_world->GetVoxelBlock(target) & VXL_PROP_BIT) != 0) ++conflicts;
    }
    return conflicts;
}

void VulkanNavigatorWindow::PushUndoEntry(NavUndoEntry&& entry) {
    if (entry.blocks.empty()) return;
    m_redoStack.clear();
    if (m_undoStack.size() >= 128) {
        m_undoStack.erase(m_undoStack.begin());
    }
    m_undoStack.push_back(std::move(entry));
}

void VulkanNavigatorWindow::Undo() {
    if (!m_world || m_undoStack.empty()) {
        ShowToast("Nothing to undo.", 1.5f);
        return;
    }
    NavUndoEntry entry = std::move(m_undoStack.back());
    m_undoStack.pop_back();

    for (auto it = entry.blocks.rbegin(); it != entry.blocks.rend(); ++it) {
        m_world->SetVoxelBlock(it->coords, it->oldVal);
        vxl3_t cc{ it->coords.x / 16, it->coords.y / 16, it->coords.z / 16 };
        if (CVoxelChunk* ch = m_world->GetChunk(&cc)) {
            if (it->oldVal == 0) ch->SetChunkNeighbor(&it->coords);
        }
        if ((it->oldVal & VXL_PROP_BIT) != 0) m_world->EnsureEntityAt(it->coords);
        else m_world->RemoveEntityAt(it->coords);
    }
    ShowToast("Undo: " + entry.label, 2.0f);
    m_redoStack.push_back(std::move(entry));
    m_worldDirty = true;
    m_needMeshRebuild = true;
}

void VulkanNavigatorWindow::Redo() {
    if (!m_world || m_redoStack.empty()) {
        ShowToast("Nothing to redo.", 1.5f);
        return;
    }
    NavUndoEntry entry = std::move(m_redoStack.back());
    m_redoStack.pop_back();

    for (const auto& d : entry.blocks) {
        m_world->SetVoxelBlock(d.coords, d.newVal);
        vxl3_t cc{ d.coords.x / 16, d.coords.y / 16, d.coords.z / 16 };
        if (CVoxelChunk* ch = m_world->GetChunk(&cc)) {
            if (d.newVal == 0) ch->SetChunkNeighbor(&d.coords);
        }
        if ((d.newVal & VXL_PROP_BIT) != 0) m_world->EnsureEntityAt(d.coords);
        else m_world->RemoveEntityAt(d.coords);
    }
    ShowToast("Redo: " + entry.label, 2.0f);
    m_undoStack.push_back(std::move(entry));
    m_worldDirty = true;
    m_needMeshRebuild = true;
}

void VulkanNavigatorWindow::FullReset() {
    ResetCameraToWorld();
    m_moveSpeed = 320.0f;
    m_editMode = NavEditMode::Freelook;
    m_lastEditMode = NavEditMode::NormalBuild;
    m_placePropId = 1;
    m_placeRot = 0;
    m_fullbright = false;
    m_showSkybox = true;
    m_showEntityLinks = true;
    m_hasLinkSender = false;
    m_hasInspectTarget = false;
    m_activatedCoords.clear();
    m_pendingConflict = PendingConflictAction{};
    m_undoStack.clear();
    m_redoStack.clear();
    m_catalogCategory = -1;
    m_catalogSearch[0] = '\0';
    m_catalogShowDummies = false;
    m_needFullRebuild = true;
    ShowToast("Full reset applied.", 2.5f);
}

void VulkanNavigatorWindow::ExecutePlaceBlock(const vxl3_t& target, uint16_t propId, uint16_t rot, bool multiBlock) {
    if (!m_world) return;
    EnsurePropAssetsLoaded(propId, multiBlock);
    CVoxelProp* prop = CVoxelProp::GetVoxelProp(propId);

    NavUndoEntry undo;
    undo.label = "Place Block";
    if (multiBlock && prop && prop->m_pBlocks) {
        PlaceMultiBlockAt(target, prop, rot, &undo.blocks);
    } else {
        uint16_t oldVal = m_world->GetVoxelBlock(target);
        uint16_t val = static_cast<uint16_t>((propId & VXL_PROP_BIT) | ((rot & 0x3u) << 12));
        m_world->SetVoxelBlock(target, val);
        undo.blocks.push_back(VoxelBlockDiff{ target, oldVal, val });
    }
    m_world->EnsureEntityAt(target);
    PushUndoEntry(std::move(undo));
    m_worldDirty = true;
    m_needMeshRebuild = true;
}

static vxl3_t ComputeInPlaceRotatedRoot(const vxl3_t& oldRoot, const CVoxelProp* prop, uint16_t oldRot, uint16_t newRot) {
    int W = prop->m_iWidth;
    int D = prop->m_iDepth;
    int rx = prop->m_vxlBlockRootCoords.x;
    int ry = prop->m_vxlBlockRootCoords.y;

    int minX = 0, minY = 0;
    switch (oldRot & 3u) {
        case 1u: minX = oldRoot.x + rx - (W - 1); minY = oldRoot.y + ry - (D - 1); break;
        case 2u: minX = oldRoot.x - ry;           minY = oldRoot.y + rx - (W - 1); break;
        case 3u: minX = oldRoot.x + ry - (D - 1); minY = oldRoot.y - rx;           break;
        default: minX = oldRoot.x - rx;           minY = oldRoot.y - ry;           break;
    }

    vxl3_t newRoot = oldRoot;
    switch (newRot & 3u) {
        case 1u: newRoot.x = minX + (W - 1) - rx; newRoot.y = minY + (D - 1) - ry; break;
        case 2u: newRoot.x = minX + ry;           newRoot.y = minY + (W - 1) - rx; break;
        case 3u: newRoot.x = minX + (D - 1) - ry; newRoot.y = minY + rx;           break;
        default: newRoot.x = minX + rx;           newRoot.y = minY + ry;           break;
    }
    return newRoot;
}

void VulkanNavigatorWindow::RotateBlockAt(const vxl3_t& hit, bool clockwise, bool wholeMultiBlock, bool bypassConflict, bool inPlace) {
    static constexpr uint16_t kNextRotCW[4]  = { 2, 3, 1, 0 };
    static constexpr uint16_t kNextRotCCW[4] = { 3, 2, 0, 1 };
    if (!m_world) return;

    if (wholeMultiBlock) {
        vxl3_t root{};
        CVoxelProp* prop = nullptr;
        uint16_t rot = 0;
        if (m_world->ResolveMultiBlockRoot(hit, root, prop, rot) && prop && prop->m_pBlocks) {
            uint16_t newRot = 0;
            vxl3_t newRoot = root;
            if (inPlace) {
                if (prop->m_iWidth == prop->m_iDepth) {
                    newRot = clockwise ? kNextRotCW[rot & 3u] : kNextRotCCW[rot & 3u];
                } else {
                    newRot = static_cast<uint16_t>((rot & 3u) ^ 1u);
                }
                newRoot = ComputeInPlaceRotatedRoot(root, prop, rot & 3u, newRot);
            } else {
                newRot = clockwise ? kNextRotCW[rot & 3u] : kNextRotCCW[rot & 3u];
            }
            if (!bypassConflict) {
                std::unordered_set<uint32_t> selfCells;
                CVoxelProp_MultiBlockBound oldBound;
                oldBound.GetBound(&root, prop, rot);
                oldBound.ResetIndex();
                while (oldBound.NextValidBlock()) {
                    const vxl3_t& c = oldBound.m_vxlWorldCoords;
                    selfCells.insert(static_cast<uint32_t>((c.x & 0x3FF) | ((c.y & 0x3FF) << 10) | ((c.z & 0x3FF) << 20)));
                }
                int conflicts = 0;
                CVoxelProp_MultiBlockBound newBound;
                newBound.GetBound(&newRoot, prop, newRot);
                newBound.ResetIndex();
                while (newBound.NextValidBlock()) {
                    const vxl3_t& c = newBound.m_vxlWorldCoords;
                    if (c.x < 0 || c.x >= VulkanChunkMesher::kWorldMaxX ||
                        c.y < 0 || c.y >= VulkanChunkMesher::kWorldMaxY ||
                        c.z < 0 || c.z >= VulkanChunkMesher::kWorldMaxZ) continue;
                    uint32_t key = static_cast<uint32_t>((c.x & 0x3FF) | ((c.y & 0x3FF) << 10) | ((c.z & 0x3FF) << 20));
                    if (selfCells.find(key) == selfCells.end() && (m_world->GetVoxelBlock(c) & VXL_PROP_BIT) != 0) {
                        ++conflicts;
                    }
                }
                if (conflicts > 0) {
                    m_pendingConflict = PendingConflictAction{};
                    m_pendingConflict.active = true;
                    m_pendingConflict.isRotate = true;
                    m_pendingConflict.isMultiBlock = true;
                    m_pendingConflict.clockwise = clockwise;
                    m_pendingConflict.inPlace = inPlace;
                    m_pendingConflict.target = root;
                    m_pendingConflict.propId = prop->m_usPropIDx;
                    m_pendingConflict.rot = newRot;
                    m_pendingConflict.conflictCount = conflicts;
                    m_pendingConflict.summary = "Rotating " + prop->m_strPropJsonId + " will overwrite existing blocks.";
                    SetMouseLook(false);
                    return;
                }
            }

            NavUndoEntry undo;
            undo.label = "Rotate Multi-Block";
            RemoveMultiBlockAt(root, prop, rot, &undo.blocks);
            PlaceMultiBlockAt(newRoot, prop, newRot, &undo.blocks);
            m_world->MoveEntity(root, newRoot);
            if (!(newRoot == root)) {
                m_needLinkLinesRebuild = true;
            }
            PushUndoEntry(std::move(undo));
            m_worldDirty = true;
            m_needMeshRebuild = true;
            return;
        }
    }

    uint16_t raw = m_world->GetVoxelBlock(hit);
    uint16_t id = raw & VXL_PROP_BIT;
    if (id != 0) {
        CVoxelProp* p = CVoxelProp::GetVoxelProp(id);
        uint16_t newVal = 0;
        if (p && p->m_bDisplayType == VoxelDisplayType::SLAB) {
            uint16_t aux = (raw >> 12) & 0x7u;
            uint16_t newAux = static_cast<uint16_t>(clockwise ? ((aux + 1u) % 5u) : ((aux + 4u) % 5u));
            newVal = static_cast<uint16_t>(id | (newAux << 12) | (raw & 0x8000u));
        } else {
            uint16_t rot = (raw >> 12) & 0x3u;
            uint16_t newRot = clockwise ? kNextRotCW[rot] : kNextRotCCW[rot];
            newVal = static_cast<uint16_t>(id | (newRot << 12) | (raw & 0xC000u));
        }
        m_world->SetVoxelBlock(hit, newVal);
        m_world->EnsureEntityAt(hit);
        NavUndoEntry undo;
        undo.label = "Rotate Block";
        undo.blocks.push_back(VoxelBlockDiff{ hit, raw, newVal });
        PushUndoEntry(std::move(undo));
        m_worldDirty = true;
        m_needMeshRebuild = true;
    }
}

void VulkanNavigatorWindow::SetBlockRotationAt(const vxl3_t& coords, uint16_t newRot, bool wholeMultiBlock, bool bypassConflict) {
    if (!m_world) return;
    uint16_t raw = m_world->GetVoxelBlock(coords);
    uint16_t propId = raw & VXL_PROP_BIT;
    if (propId == 0) return;

    CVoxelProp* prop = CVoxelProp::GetVoxelProp(propId);
    uint16_t rot = (raw >> 12) & 0x3u;
    newRot &= 3u;
    if (newRot == rot) return;

    if (wholeMultiBlock && prop && prop->m_pBlocks) {
        if (!bypassConflict) {
            std::unordered_set<uint32_t> selfCells;
            CVoxelProp_MultiBlockBound oldBound;
            oldBound.GetBound(&coords, prop, rot);
            oldBound.ResetIndex();
            while (oldBound.NextValidBlock()) {
                const vxl3_t& c = oldBound.m_vxlWorldCoords;
                selfCells.insert(static_cast<uint32_t>((c.x & 0x3FF) | ((c.y & 0x3FF) << 10) | ((c.z & 0x3FF) << 20)));
            }
            int conflicts = 0;
            CVoxelProp_MultiBlockBound newBound;
            newBound.GetBound(&coords, prop, newRot);
            newBound.ResetIndex();
            while (newBound.NextValidBlock()) {
                const vxl3_t& c = newBound.m_vxlWorldCoords;
                if (c.x < 0 || c.x >= VulkanChunkMesher::kWorldMaxX ||
                    c.y < 0 || c.y >= VulkanChunkMesher::kWorldMaxY ||
                    c.z < 0 || c.z >= VulkanChunkMesher::kWorldMaxZ) continue;
                uint32_t key = static_cast<uint32_t>((c.x & 0x3FF) | ((c.y & 0x3FF) << 10) | ((c.z & 0x3FF) << 20));
                if (selfCells.find(key) == selfCells.end() && (m_world->GetVoxelBlock(c) & VXL_PROP_BIT) != 0) {
                    ++conflicts;
                }
            }
            if (conflicts > 0) {
                m_pendingConflict = PendingConflictAction{};
                m_pendingConflict.active = true;
                m_pendingConflict.isRotate = true;
                m_pendingConflict.isSetRot = true;
                m_pendingConflict.isMultiBlock = true;
                m_pendingConflict.target = coords;
                m_pendingConflict.propId = prop->m_usPropIDx;
                m_pendingConflict.rot = newRot;
                m_pendingConflict.conflictCount = conflicts;
                m_pendingConflict.summary = "Setting rotation of " + prop->m_strPropJsonId + " to " + GetRotationLabel(newRot) + " will overwrite existing blocks.";
                SetMouseLook(false);
                return;
            }
        }

        NavUndoEntry undo;
        undo.label = "Set Block Rotation";
        RemoveMultiBlockAt(coords, prop, rot, &undo.blocks);
        PlaceMultiBlockAt(coords, prop, newRot, &undo.blocks);
        m_world->EnsureEntityAt(coords);
        PushUndoEntry(std::move(undo));
        m_worldDirty = true;
        m_needMeshRebuild = true;
    } else {
        uint16_t newVal = static_cast<uint16_t>((raw & ~0x3000u) | (newRot << 12));
        m_world->SetVoxelBlock(coords, newVal);
        NavUndoEntry undo;
        undo.label = "Set Block Rotation";
        undo.blocks.push_back(VoxelBlockDiff{ coords, raw, newVal });
        PushUndoEntry(std::move(undo));
        m_worldDirty = true;
        m_needMeshRebuild = true;
    }
}

bool VulkanNavigatorWindow::IsRotatableProp(const CVoxelProp* prop) {
    if (!prop) return false;
    if (prop->m_pBlocks != nullptr) return true;
    if (!prop->m_strModelFileName.empty()) return true;
    switch (prop->m_bDisplayType) {
        case VoxelDisplayType::BOX_ROT:
        case VoxelDisplayType::BOX_ROT_LATER:
        case VoxelDisplayType::BOX_LINE_DIR:
        case VoxelDisplayType::SLAB:
        case VoxelDisplayType::SLOPE:
        case VoxelDisplayType::REVERSED_SLOPE:
        case VoxelDisplayType::WATER_SLOPE:
        case VoxelDisplayType::LADDER:
        case VoxelDisplayType::MDL:
        case VoxelDisplayType::MDL_AND_BILLBOARD:
        case VoxelDisplayType::FENCE_A0:
        case VoxelDisplayType::FENCE_A1:
        case VoxelDisplayType::FENCE_B0:
        case VoxelDisplayType::FENCE_B1:
        case VoxelDisplayType::SURF23:
        case VoxelDisplayType::SURF23_SUB:
            return true;
        default:
            return false;
    }
}

uint16_t VulkanNavigatorWindow::ComputeCameraFacingRot() const {
    float yaw = std::fmod(m_yaw, 360.0f);
    if (yaw < 0.0f) yaw += 360.0f;
    if (yaw >= 45.0f && yaw < 135.0f) return 1;   // Camera +Y -> block faces -Y
    if (yaw >= 225.0f && yaw < 315.0f) return 0;  // Camera -Y -> block faces +Y
    if (yaw >= 135.0f && yaw < 225.0f) return 2;  // Camera -X -> block faces +X
    return 3;                                     // Camera +X -> block faces -X
}

void VulkanNavigatorWindow::HandleFunctionA() {
    if (!m_world || m_editMode == NavEditMode::Freelook) return;
    if (m_editMode == NavEditMode::NormalBuild || m_editMode == NavEditMode::PerBlockBuild) {
        bool shiftAir = IsShiftDown();
        vxl3_t target{};
        if (m_hasHover && !shiftAir) {
            target = {
                m_hoverHit.x + m_hoverNormal.x,
                m_hoverHit.y + m_hoverNormal.y,
                m_hoverHit.z + m_hoverNormal.z
            };
        } else if (shiftAir) {
            target = ComputeAirPlaceTarget();
        } else {
            return;
        }
        if (target.x < 0 || target.x >= VulkanChunkMesher::kWorldMaxX ||
            target.y < 0 || target.y >= VulkanChunkMesher::kWorldMaxY ||
            target.z < 0 || target.z >= VulkanChunkMesher::kWorldMaxZ) {
            return;
        }

        CVoxelProp* prop = CVoxelProp::GetVoxelProp(m_placePropId);
        uint16_t placeRot = (prop && prop->m_bDisplayType == VoxelDisplayType::SLAB)
            ? 0u
            : (IsRotatableProp(prop) ? ComputeCameraFacingRot() : 0u);
        m_placeRot = placeRot;
        bool multi = (m_editMode == NavEditMode::NormalBuild && prop && prop->m_pBlocks);
        if (!shiftAir) {
            int conflicts = CountPlacementConflicts(target, m_placePropId, placeRot, multi);
            if (conflicts > 0) {
                m_pendingConflict = PendingConflictAction{};
                m_pendingConflict.active = true;
                m_pendingConflict.isRotate = false;
                m_pendingConflict.isMultiBlock = multi;
                m_pendingConflict.target = target;
                m_pendingConflict.propId = m_placePropId;
                m_pendingConflict.rot = placeRot;
                m_pendingConflict.conflictCount = conflicts;
                std::string pname = prop ? prop->m_strPropJsonId : std::to_string(m_placePropId);
                vxl3_t wt = ToWorldCoords(target);
                m_pendingConflict.summary = "Placing [" + std::to_string(m_placePropId) + "] " + pname +
                    " at (" + std::to_string(wt.x) + "," + std::to_string(wt.y) + "," + std::to_string(wt.z) +
                    ") will overwrite existing blocks.";
                SetMouseLook(false);
                return;
            }
        }

        ExecutePlaceBlock(target, m_placePropId, placeRot, multi);
    } else if (m_editMode == NavEditMode::Link) {
        if (!m_hasHover) return;
        vxl3_t root{};
        CVoxelProp* prop = nullptr;
        uint16_t rot = 0;
        if (!m_world->ResolveMultiBlockRoot(m_hoverHit, root, prop, rot)) return;
        if (!m_hasLinkSender) {
            CVoxelEntity* ent = m_world->GetEntityAt(root);
            if (!ent) {
                ShowToast("Target is not an entity.", 2.0f);
                return;
            }
            m_linkSender = root;
            m_hasLinkSender = true;
            vxl3_t wr = ToWorldCoords(root);
            ShowToast("Picked sender at (" + std::to_string(wr.x) + "," + std::to_string(wr.y) + "," + std::to_string(wr.z) + ")", 2.5f);
        } else {
            std::string msg;
            bool ok = m_world->LinkEntities(m_linkSender, root, &msg);
            ShowToast(msg, 2.5f);
            if (ok) {
                m_worldDirty = true;
                m_needLinkLinesRebuild = true;
            }
            m_hasLinkSender = false;
        }
    } else if (m_editMode == NavEditMode::Rotate) {
        if (!m_hasHover) {
            static constexpr uint16_t kNextRotCW[4] = { 2, 3, 1, 0 };
            m_placeRot = kNextRotCW[m_placeRot & 3u];
            return;
        }
        RotateBlockAt(m_hoverHit, true, true, false, !IsShiftDown());
    }
}

void VulkanNavigatorWindow::HandleFunctionB() {
    if (!m_world || m_editMode == NavEditMode::Freelook) return;
    if ((m_editMode == NavEditMode::NormalBuild || m_editMode == NavEditMode::PerBlockBuild) && IsShiftDown()) {
        vxl3_t target = ComputeAirPlaceTarget();
        if (m_editMode == NavEditMode::NormalBuild) {
            vxl3_t root{};
            CVoxelProp* prop = nullptr;
            uint16_t rot = 0;
            if (m_world->ResolveMultiBlockRoot(target, root, prop, rot)) {
                NavUndoEntry undo;
                undo.label = "Air Clear Block";
                RemoveMultiBlockAt(root, prop, rot, &undo.blocks);
                m_world->RemoveEntityAt(root);
                PushUndoEntry(std::move(undo));
                m_worldDirty = true;
                m_needMeshRebuild = true;
            }
        } else {
            uint16_t oldVal = m_world->GetVoxelBlock(target);
            if ((oldVal & VXL_PROP_BIT) != 0) {
                m_world->SetVoxelBlock(target, 0);
                vxl3_t cc{ target.x / 16, target.y / 16, target.z / 16 };
                if (CVoxelChunk* ch = m_world->GetChunk(&cc)) {
                    ch->SetChunkNeighbor(&target);
                }
                m_world->RemoveEntityAt(target);
                NavUndoEntry undo;
                undo.label = "Air Clear Single Block";
                undo.blocks.push_back(VoxelBlockDiff{ target, oldVal, 0 });
                PushUndoEntry(std::move(undo));
                m_worldDirty = true;
                m_needMeshRebuild = true;
            }
        }
        return;
    }
    if (m_editMode == NavEditMode::NormalBuild) {
        if (!m_hasHover) return;
        vxl3_t root{};
        CVoxelProp* prop = nullptr;
        uint16_t rot = 0;
        if (m_world->ResolveMultiBlockRoot(m_hoverHit, root, prop, rot)) {
            NavUndoEntry undo;
            undo.label = "Delete Block";
            RemoveMultiBlockAt(root, prop, rot, &undo.blocks);
            m_world->RemoveEntityAt(root);
            PushUndoEntry(std::move(undo));
            m_worldDirty = true;
            m_needMeshRebuild = true;
        }
    } else if (m_editMode == NavEditMode::PerBlockBuild) {
        if (!m_hasHover) return;
        uint16_t oldVal = m_world->GetVoxelBlock(m_hoverHit);
        m_world->SetVoxelBlock(m_hoverHit, 0);
        vxl3_t cc{ m_hoverHit.x / 16, m_hoverHit.y / 16, m_hoverHit.z / 16 };
        if (CVoxelChunk* ch = m_world->GetChunk(&cc)) {
            ch->SetChunkNeighbor(&m_hoverHit);
        }
        m_world->RemoveEntityAt(m_hoverHit);
        NavUndoEntry undo;
        undo.label = "Delete Single Block";
        undo.blocks.push_back(VoxelBlockDiff{ m_hoverHit, oldVal, 0 });
        PushUndoEntry(std::move(undo));
        m_worldDirty = true;
        m_needMeshRebuild = true;
    } else if (m_editMode == NavEditMode::Link) {
        if (!m_hasHover) {
            m_hasLinkSender = false;
            return;
        }
        vxl3_t root{};
        CVoxelProp* prop = nullptr;
        uint16_t rot = 0;
        if (!m_world->ResolveMultiBlockRoot(m_hoverHit, root, prop, rot)) return;
        std::string msg;
        bool ok = false;
        if (m_hasLinkSender) {
            ok = m_world->UnlinkEntities(m_linkSender, root, &msg);
            m_hasLinkSender = false;
        } else {
            ok = m_world->UnlinkEntities(root, root, &msg);
        }
        ShowToast(msg, 2.5f);
        if (ok) {
            m_worldDirty = true;
            m_needLinkLinesRebuild = true;
        }
    } else if (m_editMode == NavEditMode::Rotate) {
        if (!m_hasHover) {
            static constexpr uint16_t kNextRotCCW[4] = { 3, 2, 0, 1 };
            m_placeRot = kNextRotCCW[m_placeRot & 3u];
            return;
        }
        RotateBlockAt(m_hoverHit, false, true, false, !IsShiftDown());
    }
}

void VulkanNavigatorWindow::HandleEditEyedropper() {
    if (!m_world || !m_hasHover || m_editMode == NavEditMode::Freelook) return;
    vxl3_t root{};
    CVoxelProp* prop = nullptr;
    uint16_t rot = 0;
    if (m_editMode != NavEditMode::PerBlockBuild &&
        m_world->ResolveMultiBlockRoot(m_hoverHit, root, prop, rot) && prop) {
        m_placePropId = prop->m_usPropIDx;
        m_placeRot = rot;
    } else {
        uint16_t raw = m_world->GetVoxelBlock(m_hoverHit);
        uint16_t id = raw & VXL_PROP_BIT;
        if (id != 0) {
            m_placePropId = id;
            m_placeRot = (raw >> 12) & 0x3u;
        }
    }
}

void VulkanNavigatorWindow::HandleEditActivate() {
    if (!m_world || !m_hasHover || m_editMode == NavEditMode::Freelook) return;
    vxl3_t root{};
    CVoxelProp* prop = nullptr;
    uint16_t rot = 0;
    if (!m_world->ResolveMultiBlockRoot(m_hoverHit, root, prop, rot) || !prop) return;

    auto toggleCoord = [&](const vxl3_t& c) {
        uint32_t enc = EncodeCoords(&c);
        if (m_activatedCoords.count(enc)) m_activatedCoords.erase(enc);
        else m_activatedCoords.insert(enc);
    };

    VoxelEntityType et = prop->m_iEntityType;
    if (et == VoxelEntityType::NONE) return;

    if (et == VoxelEntityType::PORTAL) {
        CVoxelEntity* ent = m_world->GetEntityAt(root);
        if (ent) {
            for (int i = 0; i < 5; ++i) {
                if (ent->m_iEncodedCoordsSend[i] != 0) {
                    vxl3_t dst{};
                    DecodeCoords(ent->m_iEncodedCoordsSend[i], &dst);
                    m_camPos[0] = (dst.x + 0.5f) * VulkanChunkMesher::kBlockUnits;
                    m_camPos[1] = (dst.y + 0.5f) * VulkanChunkMesher::kBlockUnits;
                    m_camPos[2] = (dst.z + 1.5f) * VulkanChunkMesher::kBlockUnits;
                    vxl3_t wd = ToWorldCoords(dst);
                    ShowToast("Teleported to (" + std::to_string(wd.x) + "," + std::to_string(wd.y) + "," + std::to_string(wd.z) + ")");
                    return;
                }
            }
        }
        ShowToast("Portal has no linked destination.");
        return;
    }

    if (et == VoxelEntityType::TEXTBOARD || et == VoxelEntityType::ANNOUNCE ||
        et == VoxelEntityType::READING_MEMO || et == VoxelEntityType::READING_BOOK ||
        et == VoxelEntityType::READING_COMPUTER) {
        std::string txt = ExtractUtf16TextFromEntity(m_world->GetEntityAt(root));
        ShowToast(txt.empty() ? (std::string(CVoxelProp::GetEntityTypeName(et)) + " (empty)") : txt, 4.0f);
        return;
    }

    if (et == VoxelEntityType::DOOR || et == VoxelEntityType::BREAKABLE ||
        et == VoxelEntityType::BREAKABLE_PROP || et == VoxelEntityType::LIGHT_ONOFF) {
        toggleCoord(root);
        m_needMeshRebuild = true;
        ShowToast(std::string("Toggled ") + prop->m_strPropJsonId);
        return;
    }

    // Signal-emitting entities: propagate via BFS over m_iEncodedCoordsSend
    std::queue<vxl3_t> q;
    std::unordered_set<uint32_t> visited;
    q.push(root);
    visited.insert(EncodeCoords(&root));
    int triggeredCount = 0;

    while (!q.empty()) {
        vxl3_t cur = q.front();
        q.pop();
        CVoxelEntity* ent = m_world->GetEntityAt(cur);
        if (!ent) continue;

        for (int i = 0; i < 5; ++i) {
            if (ent->m_iEncodedCoordsSend[i] == 0) continue;
            vxl3_t dst{};
            DecodeCoords(ent->m_iEncodedCoordsSend[i], &dst);
            uint32_t dstEnc = EncodeCoords(&dst);
            if (!visited.insert(dstEnc).second) continue;

            CVoxelEntity* dstEnt = m_world->GetEntityAt(dst);
            if (dstEnt && dstEnt->m_pProp) {
                VoxelEntityType det = dstEnt->m_pProp->m_iEntityType;
                if (det == VoxelEntityType::DOOR || det == VoxelEntityType::BREAKABLE ||
                    det == VoxelEntityType::BREAKABLE_PROP || det == VoxelEntityType::LIGHT_ONOFF) {
                    toggleCoord(dst);
                    ++triggeredCount;
                } else {
                    q.push(dst);
                    ++triggeredCount;
                }
            }
        }
    }

    if (triggeredCount > 0) m_needMeshRebuild = true;
    ShowToast(std::string("Activated ") + prop->m_strPropJsonId + " (" + std::to_string(triggeredCount) + " targets)");
}
