#include "VulkanNavigatorWindow.h"
#include "ShaderSpirv.h"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstring>
#include <filesystem>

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
    // Left, Right, Bottom, Top, Near (z >= 0 in Vulkan), Far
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
} // namespace

bool VulkanNavigatorWindow::Open(const CVoxelWorld* world,
                                 const std::wstring& assetDir) {
    if (m_running.load()) {
        if (m_hwnd) SetForegroundWindow(m_hwnd);
        return true;
    }
    if (m_thread.joinable()) {
        m_thread.join();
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
    UpdateAssetPaths(assetDir);
    m_hwnd = nullptr;
    m_resized.store(false);
    m_rightMouseDown = false;
    m_frameIndex = 0;
    m_needRebuild.store(true);
    m_cameraInitialized = false;
    m_running.store(true);
    m_thread = std::thread(&VulkanNavigatorWindow::ThreadMain, this);
    return true;
}

void VulkanNavigatorWindow::Close() {
    m_running.store(false);
    if (m_hwnd) {
        PostMessageW(m_hwnd, WM_CLOSE, 0, 0);
    }
    if (m_thread.joinable()) {
        m_thread.join();
    }
    m_hwnd = nullptr;
}

void VulkanNavigatorWindow::UpdateAssetPaths(const std::wstring& assetDir) {
    std::lock_guard<std::mutex> lock(m_pathMutex);
    m_assetDir = assetDir;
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

    switch (msg) {
        case WM_CLOSE:
            self->m_running.store(false);
            DestroyWindow(hWnd);
            return 0;
        case WM_DESTROY:
            PostQuitMessage(0);
            return 0;
        case WM_SIZE:
            if (wParam != SIZE_MINIMIZED) {
                self->m_pendingWidth = LOWORD(lParam);
                self->m_pendingHeight = HIWORD(lParam);
                self->m_resized.store(true);
            }
            return 0;
        case WM_RBUTTONDOWN:
            self->m_rightMouseDown = true;
            GetCursorPos(&self->m_lastMousePos);
            SetCapture(hWnd);
            return 0;
        case WM_RBUTTONUP:
            self->m_rightMouseDown = false;
            ReleaseCapture();
            return 0;
        case WM_MOUSEMOVE:
            if (self->m_rightMouseDown) {
                POINT cur{};
                GetCursorPos(&cur);
                float dx = static_cast<float>(cur.x - self->m_lastMousePos.x);
                float dy = static_cast<float>(cur.y - self->m_lastMousePos.y);
                self->m_lastMousePos = cur;
                self->m_yaw -= dx * 0.22f;
                self->m_pitch = std::clamp(self->m_pitch - dy * 0.22f, -89.0f, 89.0f);
            }
            return 0;
        case WM_MOUSEWHEEL: {
            short delta = GET_WHEEL_DELTA_WPARAM(wParam);
            if (delta > 0) self->m_moveSpeed = std::min(self->m_moveSpeed * 1.25f, 4000.0f);
            else if (delta < 0) self->m_moveSpeed = std::max(self->m_moveSpeed * 0.8f, 40.0f);
            return 0;
        }
        case WM_KEYDOWN:
            if (wParam == VK_ESCAPE) {
                PostMessageW(hWnd, WM_CLOSE, 0, 0);
            } else if (wParam == 'R') {
                self->ResetCameraToWorld();
            }
            return 0;
    }
    return DefWindowProcW(hWnd, msg, wParam, lParam);
}

void VulkanNavigatorWindow::ThreadMain() {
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
        WS_OVERLAPPEDWINDOW | WS_VISIBLE,
        CW_USEDEFAULT, CW_USEDEFAULT,
        rc.right - rc.left, rc.bottom - rc.top,
        nullptr, nullptr, hInst, this
    );

    if (!m_hwnd) {
        SetError("Failed to create Win32 window for Vulkan navigator.");
        m_running.store(false);
        return;
    }

    if (!InitVulkan(m_hwnd)) {
        MessageBoxA(m_hwnd, GetLastError().c_str(), "Vulkan Navigator Error", MB_OK | MB_ICONERROR);
        CleanupVulkan();
        if (m_hwnd && IsWindow(m_hwnd)) {
            DestroyWindow(m_hwnd);
        }
        m_hwnd = nullptr;
        m_running.store(false);
        return;
    }

    auto lastTime = std::chrono::steady_clock::now();
    auto fpsTimer = lastTime;
    uint32_t frameCounter = 0;

    MSG msg{};
    while (m_running.load()) {
        while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
            if (msg.message == WM_QUIT) {
                m_running.store(false);
            }
        }
        if (!m_running.load()) break;

        auto now = std::chrono::steady_clock::now();
        float dt = std::chrono::duration<float>(now - lastTime).count();
        lastTime = now;
        dt = std::clamp(dt, 0.0001f, 0.1f);

        if (m_needRebuild.exchange(false)) {
            RebuildAndUploadWorld();
        }

        RenderFrame(dt);
        ++frameCounter;

        float fpsElapsed = std::chrono::duration<float>(now - fpsTimer).count();
        if (fpsElapsed >= 0.5f) {
            float fps = frameCounter / fpsElapsed;
            frameCounter = 0;
            fpsTimer = now;

            wchar_t title[256];
            const wchar_t* assetMode = m_registry.assetDirFound ? L"Assets: OK" : L"Assets: Fallback";
            swprintf_s(title,
                L"CSO Voxel 3D Navigator (Vulkan) | %.0f FPS | Chunks: %u | Models: %u | %s | RMB: Look, WASD: Move, R: Reset",
                fps, m_chunkCount, m_mdlInstCount, assetMode);
            SetWindowTextW(m_hwnd, title);
        }
    }

    m_running.store(false);
    CleanupVulkan();
    if (m_hwnd && IsWindow(m_hwnd)) {
        DestroyWindow(m_hwnd);
    }
    m_hwnd = nullptr;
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

    return true;
}

bool VulkanNavigatorWindow::CreateSwapchainAndTargets(uint32_t width, uint32_t height) {
    VkSurfaceCapabilitiesKHR caps{};
    vkGetPhysicalDeviceSurfaceCapabilitiesKHR(m_physDevice, m_surface, &caps);

    uint32_t fmtCount = 0;
    vkGetPhysicalDeviceSurfaceFormatsKHR(m_physDevice, m_surface, &fmtCount, nullptr);
    std::vector<VkSurfaceFormatKHR> fmts(fmtCount);
    vkGetPhysicalDeviceSurfaceFormatsKHR(m_physDevice, m_surface, &fmtCount, fmts.data());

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
    m_swapchainExtent = extent;

    uint32_t imgCount = caps.minImageCount + 1;
    if (caps.maxImageCount > 0 && imgCount > caps.maxImageCount) {
        imgCount = caps.maxImageCount;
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
    scInfo.presentMode = VK_PRESENT_MODE_FIFO_KHR;
    scInfo.clipped = VK_TRUE;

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
    // Descriptor set layouts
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

    // Descriptor pool & sets
    VkDescriptorPoolSize poolSizes[2] = {
        { VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 4 },
        { VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 2 }
    };
    VkDescriptorPoolCreateInfo dpci{ VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO, nullptr, 0, 4, 2, poolSizes };
    if (vkCreateDescriptorPool(m_device, &dpci, nullptr, &m_descPool) != VK_SUCCESS) return false;

    VkDescriptorSetLayout layouts[3] = { m_cullSetLayout, m_mdlSetLayout, m_texSetLayout };
    VkDescriptorSet sets[3]{};
    VkDescriptorSetAllocateInfo dsai{ VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO, nullptr, m_descPool, 3, layouts };
    if (vkAllocateDescriptorSets(m_device, &dsai, sets) != VK_SUCCESS) return false;
    m_cullDescSet = sets[0];
    m_mdlDescSet = sets[1];
    m_texDescSet = sets[2];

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

    if (!cullMod || !voxVertMod || !voxFragMod || !mdlVertMod || !mdlFragMod) {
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

    // Shared graphics pipeline states
    VkPipelineInputAssemblyStateCreateInfo ia{ VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO, nullptr, 0, VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST, VK_FALSE };
    VkPipelineViewportStateCreateInfo vp{ VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO, nullptr, 0, 1, nullptr, 1, nullptr };
    VkPipelineRasterizationStateCreateInfo rast{};
    rast.sType = VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO;
    rast.polygonMode = VK_POLYGON_MODE_FILL;
    rast.cullMode = VK_CULL_MODE_NONE;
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
    if (vkCreateGraphicsPipelines(m_device, VK_NULL_HANDLE, 1, &mdlGp, nullptr, &m_mdlPipeline) != VK_SUCCESS) {
        SetError("Failed to create MDL graphics pipeline.");
        return false;
    }

    vkDestroyShaderModule(m_device, cullMod, nullptr);
    vkDestroyShaderModule(m_device, voxVertMod, nullptr);
    vkDestroyShaderModule(m_device, voxFragMod, nullptr);
    vkDestroyShaderModule(m_device, mdlVertMod, nullptr);
    vkDestroyShaderModule(m_device, mdlFragMod, nullptr);
    return true;
}

bool VulkanNavigatorWindow::RebuildAndUploadWorld() {
    if (!m_world || !m_world->m_bLoaded) return false;
    vkDeviceWaitIdle(m_device);

    std::wstring assetDir;
    {
        std::lock_guard<std::mutex> lock(m_pathMutex);
        assetDir = m_assetDir;
    }

    uint32_t maxLayers = std::min<uint32_t>(1024u, std::max<uint32_t>(1u, m_physProps.limits.maxImageArrayLayers));
    m_registry.BuildFromVoxelProps(*m_world, std::filesystem::path(assetDir), maxLayers);
    UploadTextureArray(m_registry.allTextures);

    std::vector<PackedVoxelVertex> vertices;
    std::vector<ChunkGPUData> chunks;
    std::vector<MdlInstanceGPU> mdlInstances;
    VulkanChunkMesher::BuildWorldMesh(
        *m_world, m_registry, vertices, chunks, mdlInstances,
        m_worldBoundsMin, m_worldBoundsMax);

    m_chunkCount = static_cast<uint32_t>(chunks.size());

    // Group MDL instances by meshIdx so each mesh renders in a single instanced draw call
    m_mdlBatches.clear();
    if (!mdlInstances.empty()) {
        std::sort(mdlInstances.begin(), mdlInstances.end(), [](const MdlInstanceGPU& a, const MdlInstanceGPU& b) {
            uint32_t ma = 0, mb = 0;
            std::memcpy(&ma, &a.scaleAlphaMesh[2], 4);
            std::memcpy(&mb, &b.scaleAlphaMesh[2], 4);
            return ma < mb;
        });

        uint32_t i = 0;
        while (i < mdlInstances.size()) {
            uint32_t meshIdx = 0;
            std::memcpy(&meshIdx, &mdlInstances[i].scaleAlphaMesh[2], 4);
            uint32_t j = i + 1;
            while (j < mdlInstances.size()) {
                uint32_t nextIdx = 0;
                std::memcpy(&nextIdx, &mdlInstances[j].scaleAlphaMesh[2], 4);
                if (nextIdx != meshIdx) break;
                ++j;
            }
            if (meshIdx < m_registry.mdlMeshes.size() && m_registry.mdlMeshes[meshIdx].vertexCount > 0) {
                MdlDrawBatch batch{};
                batch.firstVertex = m_registry.mdlMeshes[meshIdx].firstVertex;
                batch.vertexCount = m_registry.mdlMeshes[meshIdx].vertexCount;
                batch.firstInstance = i;
                batch.instanceCount = j - i;
                m_mdlBatches.push_back(batch);
            }
            i = j;
        }
    }
    m_mdlInstCount = static_cast<uint32_t>(mdlInstances.size());

    // Ensure non-zero buffer sizes for Vulkan
    if (vertices.empty()) vertices.push_back(PackedVoxelVertex{ 0, 0 });
    if (chunks.empty()) chunks.push_back(ChunkGPUData{});
    if (m_registry.allMdlVertices.empty()) m_registry.allMdlVertices.push_back(MdlVertex{});
    if (mdlInstances.empty()) mdlInstances.push_back(MdlInstanceGPU{});

    UploadToDeviceBuffer(vertices.data(), vertices.size() * sizeof(PackedVoxelVertex),
                         VK_BUFFER_USAGE_VERTEX_BUFFER_BIT, m_voxelVertBuf);
    UploadToDeviceBuffer(chunks.data(), chunks.size() * sizeof(ChunkGPUData),
                         VK_BUFFER_USAGE_STORAGE_BUFFER_BIT, m_chunkBuf);

    VkDeviceSize indSize = std::max<VkDeviceSize>(64, chunks.size() * sizeof(VkDrawIndirectCommand));
    DestroyBuffer(m_indirectBuf);
    CreateBuffer(indSize, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_INDIRECT_BUFFER_BIT,
                 VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT, m_indirectBuf);

    UploadToDeviceBuffer(m_registry.allMdlVertices.data(),
                         m_registry.allMdlVertices.size() * sizeof(MdlVertex),
                         VK_BUFFER_USAGE_VERTEX_BUFFER_BIT, m_mdlVertBuf);
    UploadToDeviceBuffer(mdlInstances.data(), mdlInstances.size() * sizeof(MdlInstanceGPU),
                         VK_BUFFER_USAGE_STORAGE_BUFFER_BIT, m_mdlInstBuf);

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
    return true;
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

    constexpr uint32_t kLayerW = 128;
    constexpr uint32_t kLayerH = 128;
    const uint32_t layerCount = std::max<uint32_t>(1, static_cast<uint32_t>(textures.size()));
    const VkDeviceSize layerBytes = static_cast<VkDeviceSize>(kLayerW) * kLayerH * 4;
    const VkDeviceSize totalBytes = layerBytes * layerCount;

    GpuBuffer staging{};
    if (!CreateBuffer(totalBytes, VK_BUFFER_USAGE_TRANSFER_SRC_BIT,
                      VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT, staging)) {
        return false;
    }

    void* mapped = nullptr;
    vkMapMemory(m_device, staging.memory, 0, totalBytes, 0, &mapped);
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
    vkAllocateMemory(m_device, &mai, nullptr, &m_texArrayMemory);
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
    if (m_resized.exchange(false)) {
        vkDeviceWaitIdle(m_device);
        DestroySwapchainAndTargets();
        CreateSwapchainAndTargets(std::max<uint32_t>(1, m_pendingWidth), std::max<uint32_t>(1, m_pendingHeight));
    }
    if (m_swapchainExtent.width == 0 || m_swapchainExtent.height == 0) return;

    // Update camera movement when window is focused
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

    if (GetForegroundWindow() == m_hwnd) {
        float speed = m_moveSpeed * ((GetAsyncKeyState(VK_SHIFT) & 0x8000) ? 3.0f : 1.0f) * dt;
        auto keyDown = [](int vk) { return (GetAsyncKeyState(vk) & 0x8000) != 0; };
        if (keyDown('W')) { m_camPos[0] += fwd[0] * speed; m_camPos[1] += fwd[1] * speed; m_camPos[2] += fwd[2] * speed; }
        if (keyDown('S')) { m_camPos[0] -= fwd[0] * speed; m_camPos[1] -= fwd[1] * speed; m_camPos[2] -= fwd[2] * speed; }
        if (keyDown('D')) { m_camPos[0] += right[0] * speed; m_camPos[1] += right[1] * speed; }
        if (keyDown('A')) { m_camPos[0] -= right[0] * speed; m_camPos[1] -= right[1] * speed; }
        if (keyDown('E') || keyDown(VK_SPACE)) { m_camPos[2] += speed; }
        if (keyDown('Q') || keyDown(VK_CONTROL)) { m_camPos[2] -= speed; }
    }

    vkWaitForFences(m_device, 1, &m_inFlightFences[m_frameIndex], VK_TRUE, UINT64_MAX);
    uint32_t imageIndex = 0;
    VkResult acqRes = vkAcquireNextImageKHR(
        m_device, m_swapchain, UINT64_MAX, m_imgAvailSem[m_frameIndex], VK_NULL_HANDLE, &imageIndex);
    if (acqRes == VK_ERROR_OUT_OF_DATE_KHR) {
        m_resized.store(true);
        return;
    }
    vkResetFences(m_device, 1, &m_inFlightFences[m_frameIndex]);

    VkCommandBuffer cmd = m_cmdBuffers[m_frameIndex];
    vkResetCommandBuffer(cmd, 0);
    VkCommandBufferBeginInfo cbbi{ VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO };
    vkBeginCommandBuffer(cmd, &cbbi);

    float aspect = static_cast<float>(m_swapchainExtent.width) / static_cast<float>(m_swapchainExtent.height);
    Mat4 proj = MakePerspectiveVK(65.0f * kDegToRad, aspect, 4.0f, 32000.0f);
    Mat4 view = MakeLookAtZUp(m_camPos, fwd);
    Mat4 viewProj = MulMat4(proj, view);

    // 1. Compute frustum culling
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

    // 2. Render pass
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

    if (m_chunkCount > 0) {
        VkDescriptorSet voxSets[2] = { m_cullDescSet, m_texDescSet };
        VkDeviceSize zero = 0;
        vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, m_voxelPipeline);
        vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, m_voxelPipeLayout, 0, 2, voxSets, 0, nullptr);
        vkCmdPushConstants(cmd, m_voxelPipeLayout, VK_SHADER_STAGE_VERTEX_BIT, 0, sizeof(Mat4), viewProj.m);
        vkCmdBindVertexBuffers(cmd, 0, 1, &m_voxelVertBuf.buffer, &zero);
        vkCmdDrawIndirect(cmd, m_indirectBuf.buffer, 0, m_chunkCount, sizeof(VkDrawIndirectCommand));
    }

    if (!m_mdlBatches.empty()) {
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
        m_resized.store(true);
    }

    m_frameIndex = (m_frameIndex + 1) % MAX_FRAMES_IN_FLIGHT;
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
    vkMapMemory(m_device, staging.memory, 0, actualSize, 0, &mapped);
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

        if (m_texArrayView != VK_NULL_HANDLE) { vkDestroyImageView(m_device, m_texArrayView, nullptr); m_texArrayView = VK_NULL_HANDLE; }
        if (m_texArrayImage != VK_NULL_HANDLE) { vkDestroyImage(m_device, m_texArrayImage, nullptr); m_texArrayImage = VK_NULL_HANDLE; }
        if (m_texArrayMemory != VK_NULL_HANDLE) { vkFreeMemory(m_device, m_texArrayMemory, nullptr); m_texArrayMemory = VK_NULL_HANDLE; }
        if (m_texSampler != VK_NULL_HANDLE) { vkDestroySampler(m_device, m_texSampler, nullptr); m_texSampler = VK_NULL_HANDLE; }

        if (m_cullPipeline != VK_NULL_HANDLE) { vkDestroyPipeline(m_device, m_cullPipeline, nullptr); m_cullPipeline = VK_NULL_HANDLE; }
        if (m_cullPipeLayout != VK_NULL_HANDLE) { vkDestroyPipelineLayout(m_device, m_cullPipeLayout, nullptr); m_cullPipeLayout = VK_NULL_HANDLE; }
        if (m_voxelPipeline != VK_NULL_HANDLE) { vkDestroyPipeline(m_device, m_voxelPipeline, nullptr); m_voxelPipeline = VK_NULL_HANDLE; }
        if (m_voxelPipeLayout != VK_NULL_HANDLE) { vkDestroyPipelineLayout(m_device, m_voxelPipeLayout, nullptr); m_voxelPipeLayout = VK_NULL_HANDLE; }
        if (m_mdlPipeline != VK_NULL_HANDLE) { vkDestroyPipeline(m_device, m_mdlPipeline, nullptr); m_mdlPipeline = VK_NULL_HANDLE; }
        if (m_mdlPipeLayout != VK_NULL_HANDLE) { vkDestroyPipelineLayout(m_device, m_mdlPipeLayout, nullptr); m_mdlPipeLayout = VK_NULL_HANDLE; }

        if (m_descPool != VK_NULL_HANDLE) { vkDestroyDescriptorPool(m_device, m_descPool, nullptr); m_descPool = VK_NULL_HANDLE; }
        m_cullDescSet = VK_NULL_HANDLE;
        m_mdlDescSet = VK_NULL_HANDLE;
        m_texDescSet = VK_NULL_HANDLE;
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
