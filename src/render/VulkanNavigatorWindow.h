#pragma once
#include "VulkanLoader.h"
#include "VoxelAssetRegistry.h"
#include "VulkanChunkMesher.h"
#include "core/VoxelWorld.h"
#include <atomic>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

class VulkanNavigatorWindow {
public:
    VulkanNavigatorWindow() = default;
    ~VulkanNavigatorWindow() { Close(); }

    bool Open(const CVoxelWorld* world,
              const std::wstring& assetDir = L"");
    void Close();
    void UpdateAssetPaths(const std::wstring& assetDir);
    void RequestRebuildMesh() { m_needRebuild.store(true); }
    bool IsOpen() const { return m_running.load(); }
    std::string GetLastError() const {
        std::lock_guard<std::mutex> lock(m_errMutex);
        return m_lastError;
    }

private:
    struct GpuBuffer {
        VkBuffer buffer = VK_NULL_HANDLE;
        VkDeviceMemory memory = VK_NULL_HANDLE;
        VkDeviceSize size = 0;
    };

    struct MdlDrawBatch {
        uint32_t firstVertex = 0;
        uint32_t vertexCount = 0;
        uint32_t firstInstance = 0;
        uint32_t instanceCount = 0;
    };

    void ThreadMain();
    bool InitVulkan(HWND hwnd);
    bool CreateSwapchainAndTargets(uint32_t width, uint32_t height);
    void DestroySwapchainAndTargets();
    bool CreatePipelinesAndDescriptors();
    bool RebuildAndUploadWorld();
    bool UploadTextureArray(const std::vector<TextureData>& textures);
    void RenderFrame(float dt);
    void CleanupVulkan();

    bool CreateBuffer(VkDeviceSize size, VkBufferUsageFlags usage,
                      VkMemoryPropertyFlags props, GpuBuffer& outBuf);
    void DestroyBuffer(GpuBuffer& buf);
    bool UploadToDeviceBuffer(const void* data, VkDeviceSize byteSize,
                              VkBufferUsageFlags usage, GpuBuffer& outBuf);
    uint32_t FindMemoryType(uint32_t typeFilter, VkMemoryPropertyFlags props) const;
    VkCommandBuffer BeginSingleTimeCommands();
    void EndSingleTimeCommands(VkCommandBuffer cmd);
    void ResetCameraToWorld();

    void SetError(const std::string& err) {
        std::lock_guard<std::mutex> lock(m_errMutex);
        m_lastError = err;
    }

    static LRESULT CALLBACK NavWndProc(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam);

    const CVoxelWorld* m_world = nullptr;
    std::wstring m_assetDir;
    mutable std::mutex m_pathMutex;
    mutable std::mutex m_errMutex;
    std::string m_lastError;

    HWND m_hwnd = nullptr;
    std::thread m_thread;
    std::atomic<bool> m_running{ false };
    std::atomic<bool> m_needRebuild{ true };
    std::atomic<bool> m_resized{ false };
    uint32_t m_pendingWidth = 1280;
    uint32_t m_pendingHeight = 720;

    // Camera state (Z-Up, GoldSrc units: 40 units/block, player 36x36x72)
    float m_camPos[3] = { 192.0f * 40.0f, 192.0f * 40.0f, 100.0f * 40.0f };
    float m_yaw = 0.0f;
    float m_pitch = -20.0f;
    float m_moveSpeed = 320.0f;
    bool m_rightMouseDown = false;
    POINT m_lastMousePos{ 0, 0 };
    bool m_cameraInitialized = false;
    float m_worldBoundsMin[3] = { 0.0f, 0.0f, 0.0f };
    float m_worldBoundsMax[3] = { 384.0f * 40.0f, 384.0f * 40.0f, 192.0f * 40.0f };

    // Vulkan core objects
    VkInstance m_instance = VK_NULL_HANDLE;
    VkPhysicalDevice m_physDevice = VK_NULL_HANDLE;
    VkPhysicalDeviceProperties m_physProps{};
    VkDevice m_device = VK_NULL_HANDLE;
    VkQueue m_graphicsQueue = VK_NULL_HANDLE;
    uint32_t m_graphicsFamily = 0;
    VkSurfaceKHR m_surface = VK_NULL_HANDLE;

    VkSwapchainKHR m_swapchain = VK_NULL_HANDLE;
    VkFormat m_swapchainFormat = VK_FORMAT_B8G8R8A8_UNORM;
    VkFormat m_depthFormat = VK_FORMAT_D32_SFLOAT;
    VkExtent2D m_swapchainExtent{ 1280, 720 };
    std::vector<VkImage> m_swapchainImages;
    std::vector<VkImageView> m_swapchainViews;
    VkImage m_depthImage = VK_NULL_HANDLE;
    VkDeviceMemory m_depthMemory = VK_NULL_HANDLE;
    VkImageView m_depthView = VK_NULL_HANDLE;
    VkRenderPass m_renderPass = VK_NULL_HANDLE;
    std::vector<VkFramebuffer> m_framebuffers;

    VkCommandPool m_cmdPool = VK_NULL_HANDLE;
    static constexpr uint32_t MAX_FRAMES_IN_FLIGHT = 2;
    VkCommandBuffer m_cmdBuffers[MAX_FRAMES_IN_FLIGHT]{};
    VkSemaphore m_imgAvailSem[MAX_FRAMES_IN_FLIGHT]{};
    VkSemaphore m_renderDoneSem[MAX_FRAMES_IN_FLIGHT]{};
    VkFence m_inFlightFences[MAX_FRAMES_IN_FLIGHT]{};
    uint32_t m_frameIndex = 0;

    VkDescriptorPool m_descPool = VK_NULL_HANDLE;
    VkDescriptorSetLayout m_cullSetLayout = VK_NULL_HANDLE;
    VkDescriptorSetLayout m_mdlSetLayout = VK_NULL_HANDLE;
    VkDescriptorSetLayout m_texSetLayout = VK_NULL_HANDLE;
    VkDescriptorSet m_cullDescSet = VK_NULL_HANDLE;
    VkDescriptorSet m_mdlDescSet = VK_NULL_HANDLE;
    VkDescriptorSet m_texDescSet = VK_NULL_HANDLE;

    VkPipelineLayout m_cullPipeLayout = VK_NULL_HANDLE;
    VkPipeline m_cullPipeline = VK_NULL_HANDLE;
    VkPipelineLayout m_voxelPipeLayout = VK_NULL_HANDLE;
    VkPipeline m_voxelPipeline = VK_NULL_HANDLE;
    VkPipelineLayout m_mdlPipeLayout = VK_NULL_HANDLE;
    VkPipeline m_mdlPipeline = VK_NULL_HANDLE;

    // Texture array
    VkImage m_texArrayImage = VK_NULL_HANDLE;
    VkDeviceMemory m_texArrayMemory = VK_NULL_HANDLE;
    VkImageView m_texArrayView = VK_NULL_HANDLE;
    VkSampler m_texSampler = VK_NULL_HANDLE;

    // Scene GPU buffers
    VoxelAssetRegistry m_registry;
    GpuBuffer m_voxelVertBuf;
    GpuBuffer m_chunkBuf;
    GpuBuffer m_indirectBuf;
    GpuBuffer m_mdlVertBuf;
    GpuBuffer m_mdlInstBuf;
    uint32_t m_chunkCount = 0;
    uint32_t m_mdlInstCount = 0;
    std::vector<MdlDrawBatch> m_mdlBatches;
};
