#pragma once
#include "VulkanLoader.h"
#include "VoxelAssetRegistry.h"
#include "VulkanChunkMesher.h"
#include "core/VoxelWorld.h"
#include <atomic>
#include <chrono>
#include <future>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

struct ImGuiContext;
struct ImVec2;

enum class NavEditMode {
    Freelook = 0,
    NormalBuild = 1,
    PerBlockBuild = 2,
    Link = 3,
    Rotate = 4
};

class VulkanNavigatorWindow {
public:
    static constexpr float kMaxInteractRange = 5.0f;
    static constexpr uint32_t kIconAtlasSize = 4096;
    static constexpr uint32_t kIconSlotSize = 64;
    static constexpr uint32_t kIconAtlasCols = kIconAtlasSize / kIconSlotSize; // 64
    static constexpr uint32_t kMaxIconSlots = kIconAtlasCols * kIconAtlasCols; // 4096

    VulkanNavigatorWindow() = default;
    ~VulkanNavigatorWindow() { Close(); }

    bool Open(CVoxelWorld* world,
              const std::wstring& assetDir = L"");
    void Close();
    void Tick();
    void UpdateAssetPaths(const std::wstring& assetDir);
    void RequestRebuildMesh() { m_needFullRebuild = true; }
    void SetFpsLimit(int fps) { m_fpsLimit = (fps < 0) ? 0 : (fps > 1000 ? 1000 : fps); }
    int GetFpsLimit() const { return m_fpsLimit; }
    void SetFov(float deg);
    float GetFov() const { return m_fovDeg; }
    void SetFullbright(bool fb) {
        if (m_fullbright != fb) {
            m_fullbright = fb;
            if (m_running) m_needMeshRebuild = true;
        }
    }
    bool GetFullbright() const { return m_fullbright; }
    void SetEntityFieldTypeOverrides(std::unordered_map<uint64_t, int>* overrides) { m_entityFieldTypeOverrides = overrides; }
    bool ConsumeWorldDirty() {
        bool d = m_worldDirty;
        m_worldDirty = false;
        return d;
    }
    bool IsOpen() const { return m_running; }
    std::string GetLastError() const { return m_lastError; }

private:
    struct GpuBuffer {
        VkBuffer buffer = VK_NULL_HANDLE;
        VkDeviceMemory memory = VK_NULL_HANDLE;
        VkDeviceSize size = 0;
    };

    struct UiVertex {
        float pos[2];
        float uv[2];
        float col[4];
    };

    struct VoxelBlockDiff {
        vxl3_t coords{};
        uint16_t oldVal = 0;
        uint16_t newVal = 0;
    };

    struct NavUndoEntry {
        std::string label;
        std::vector<VoxelBlockDiff> blocks;
    };

    struct PendingConflictAction {
        bool active = false;
        bool isMultiBlock = false;
        bool isRotate = false;
        bool isSetRot = false;
        bool clockwise = true;
        bool inPlace = true;
        vxl3_t target{ 0, 0, 0 };
        uint16_t propId = 1;
        uint16_t rot = 0;
        int conflictCount = 0;
        std::string summary;
    };

    struct PropIconEntry {
        bool attempted = false;
        bool valid = false;
        float u0 = 0.0f, v0 = 0.0f, u1 = 0.0f, v1 = 0.0f;
    };

    bool InitVulkan(HWND hwnd);
    bool CreateSwapchainAndTargets(uint32_t width, uint32_t height, VkSwapchainKHR oldSwapchain = VK_NULL_HANDLE);
    bool RecreateSwapchain(uint32_t width, uint32_t height);
    void DestroySwapchainAndTargets();
    bool CreatePipelinesAndDescriptors();
    bool InitImGui();
    void ShutdownImGui();
    bool UploadUiFontTexture();
    bool InitUiIconAtlas();
    void DestroyUiIconAtlas();
    bool GetOrLoadPropIcon(uint16_t propId, ImVec2& outUv0, ImVec2& outUv1);
    std::string ResolvePropIconPath(uint16_t propId) const;
    bool RebuildAndUploadWorld();
    void EnsurePropAssetsLoaded(uint16_t propId, bool includeMultiBlock);
    void StartAsyncMeshRebuild();
    void UploadBuiltMesh(BuiltWorldMeshData& data);
    void RebuildEntityLinkLinesOnly();
    bool UploadTextureArray(const std::vector<TextureData>& textures);
    void RenderFrame(float dt);
    void BuildNavigatorImGui();
    void RenderCatalogWindow();
    void RenderInspectorWindow();
    void RenderHelpMenu();
    void RenderConflictDialog();
    void RenderBottomRightHud();
    void RenderUiOverlay(VkCommandBuffer cmd);
    void CleanupVulkan();

    // Navigator editing helpers (3D DDA raycast + per-block & multi-block editing)
    bool RaycastVoxel(vxl3_t& outHit, vxl3_t& outNormal, float maxDistBlocks = kMaxInteractRange) const;
    vxl3_t ComputeAirPlaceTarget() const;
    bool IsShiftDown() const;
    void UpdateHoverBox();
    void SetMouseLook(bool active);
    void UpdateCursorVisibility(bool hide);
    void ShowToast(const std::string& msg, float duration = 3.0f);
    void HandleFunctionA();
    void HandleFunctionB();
    void HandleEditEyedropper();
    void HandleEditActivate();
    void RotateBlockAt(const vxl3_t& hit, bool clockwise, bool wholeMultiBlock, bool bypassConflict = false, bool inPlace = true);
    void SetBlockRotationAt(const vxl3_t& coords, uint16_t newRot, bool wholeMultiBlock, bool bypassConflict = false);
    void ExecutePlaceBlock(const vxl3_t& target, uint16_t propId, uint16_t rot, bool multiBlock);
    int CountPlacementConflicts(const vxl3_t& target, uint16_t propId, uint16_t rot, bool multiBlock) const;
    void PushUndoEntry(NavUndoEntry&& entry);
    void Undo();
    void Redo();
    void FullReset();
    void RemoveMultiBlockAt(const vxl3_t& root, CVoxelProp* prop, uint16_t rot, std::vector<VoxelBlockDiff>* outDiffs = nullptr);
    void PlaceMultiBlockAt(const vxl3_t& root, CVoxelProp* prop, uint16_t rot, std::vector<VoxelBlockDiff>* outDiffs = nullptr);
    uint16_t ComputeCameraFacingRot() const;
    static bool IsRotatableProp(const CVoxelProp* prop);

    bool CreateBuffer(VkDeviceSize size, VkBufferUsageFlags usage,
                      VkMemoryPropertyFlags props, GpuBuffer& outBuf);
    void DestroyBuffer(GpuBuffer& buf);
    bool UploadToDeviceBuffer(const void* data, VkDeviceSize byteSize,
                              VkBufferUsageFlags usage, GpuBuffer& outBuf);
    uint32_t FindMemoryType(uint32_t typeFilter, VkMemoryPropertyFlags props) const;
    VkCommandBuffer BeginSingleTimeCommands();
    void EndSingleTimeCommands(VkCommandBuffer cmd);
    void ResetCameraToWorld();

    void SetError(const std::string& err) { m_lastError = err; }

    static LRESULT CALLBACK NavWndProc(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam);

    CVoxelWorld* m_world = nullptr;
    bool m_worldDirty = false;
    std::wstring m_assetDir;
    std::string m_lastError;

    HWND m_hwnd = nullptr;
    ImGuiContext* m_imguiCtx = nullptr;
    bool m_running = false;
    bool m_closeRequested = false;
    bool m_needFullRebuild = true;
    bool m_needMeshRebuild = false;
    bool m_needLinkLinesRebuild = false;
    std::future<BuiltWorldMeshData> m_asyncMeshFuture;
    bool m_asyncMeshInFlight = false;
    uint64_t m_meshGeneration = 0;
    bool m_resized = false;
    uint32_t m_pendingWidth = 1280;
    uint32_t m_pendingHeight = 720;

    std::chrono::steady_clock::time_point m_lastFrameTime{};
    std::chrono::steady_clock::time_point m_nextFrameTime{};
    std::chrono::steady_clock::time_point m_fpsTimer{};
    uint32_t m_frameCounter = 0;
    float m_currentFps = 0.0f;
    int m_fpsLimit = 0;
    float m_fovDeg = 65.0f;
    bool m_fullbright = false;

    // Camera state (Z-Up, GoldSrc units: 40 units/block, player 36x36x72)
    float m_camPos[3] = { 192.0f * 40.0f, 192.0f * 40.0f, 100.0f * 40.0f };
    float m_yaw = 0.0f;
    float m_pitch = -20.0f;
    float m_moveSpeed = 320.0f;
    bool m_mouseLookActive = true;
    bool m_cursorHidden = false;
    bool m_ignoreNextMouseMove = false;
    bool m_cameraInitialized = false;
    float m_worldBoundsMin[3] = { 0.0f, 0.0f, 0.0f };
    float m_worldBoundsMax[3] = { 384.0f * 40.0f, 384.0f * 40.0f, 192.0f * 40.0f };

    // View & editor state
    bool m_showEntityLinks = true;
    bool m_showSkybox = true;
    NavEditMode m_editMode = NavEditMode::Freelook;
    NavEditMode m_lastEditMode = NavEditMode::NormalBuild;
    uint16_t m_placePropId = 1;
    uint16_t m_placeRot = 0;
    bool m_hasHover = false;
    vxl3_t m_hoverHit{ 0, 0, 0 };
    vxl3_t m_hoverNormal{ 0, 0, 0 };
    bool m_pendingFuncA = false;
    bool m_pendingFuncB = false;
    bool m_pendingEyedrop = false;
    bool m_pendingActivate = false;

    // UI overlay state
    bool m_showHelpMenu = true;
    bool m_showCatalogMenu = false;
    bool m_showInspectMenu = false;
    int m_catalogCategory = -1;
    char m_catalogSearch[128] = {};
    bool m_catalogShowDummies = false;
    uint16_t m_catalogHoverPropId = 0;
    bool m_hasInspectTarget = false;
    vxl3_t m_inspectCoords{ 0, 0, 0 };
    bool m_hasLinkSender = false;
    vxl3_t m_linkSender{ 0, 0, 0 };
    std::unordered_set<uint32_t> m_activatedCoords;
    std::string m_toastText;
    float m_toastTimer = 0.0f;
    PendingConflictAction m_pendingConflict;
    std::vector<NavUndoEntry> m_undoStack;
    std::vector<NavUndoEntry> m_redoStack;
    uint32_t m_iconUploadsThisFrame = 0;
    std::unordered_map<uint64_t, int>* m_entityFieldTypeOverrides = nullptr;
    std::unordered_map<uint64_t, int> m_localEntityFieldTypeOverrides;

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
    VkDescriptorSet m_uiDescSet = VK_NULL_HANDLE;
    VkDescriptorSet m_uiIconAtlasDescSet = VK_NULL_HANDLE;

    VkPipelineLayout m_cullPipeLayout = VK_NULL_HANDLE;
    VkPipeline m_cullPipeline = VK_NULL_HANDLE;
    VkPipelineLayout m_voxelPipeLayout = VK_NULL_HANDLE;
    VkPipeline m_voxelPipeline = VK_NULL_HANDLE;
    VkPipelineLayout m_mdlPipeLayout = VK_NULL_HANDLE;
    VkPipeline m_mdlPipeline = VK_NULL_HANDLE;
    VkPipelineLayout m_specialPipeLayout = VK_NULL_HANDLE;
    VkPipeline m_specialOpaquePipeline = VK_NULL_HANDLE;
    VkPipeline m_specialAlphaCutoutPipeline = VK_NULL_HANDLE;
    VkPipeline m_specialAlphaPipeline = VK_NULL_HANDLE;
    VkPipelineLayout m_billboardPipeLayout = VK_NULL_HANDLE;
    VkPipeline m_billboardCutoutPipeline = VK_NULL_HANDLE;
    VkPipeline m_billboardAlphaPipeline = VK_NULL_HANDLE;
    VkPipeline m_billboardAddPipeline = VK_NULL_HANDLE;
    VkPipelineLayout m_skyboxPipeLayout = VK_NULL_HANDLE;
    VkPipeline m_skyboxPipeline = VK_NULL_HANDLE;
    VkPipelineLayout m_linePipeLayout = VK_NULL_HANDLE;
    VkPipeline m_linePipeline = VK_NULL_HANDLE;
    VkPipeline m_highlightFacePipeline = VK_NULL_HANDLE;
    VkPipelineLayout m_uiPipeLayout = VK_NULL_HANDLE;
    VkPipeline m_uiPipeline = VK_NULL_HANDLE;

    // Texture array & UI font texture
    VkImage m_texArrayImage = VK_NULL_HANDLE;
    VkDeviceMemory m_texArrayMemory = VK_NULL_HANDLE;
    VkImageView m_texArrayView = VK_NULL_HANDLE;
    VkSampler m_texSampler = VK_NULL_HANDLE;

    VkImage m_uiFontImage = VK_NULL_HANDLE;
    VkDeviceMemory m_uiFontMemory = VK_NULL_HANDLE;
    VkImageView m_uiFontView = VK_NULL_HANDLE;
    VkSampler m_uiFontSampler = VK_NULL_HANDLE;

    VkImage m_uiIconAtlasImage = VK_NULL_HANDLE;
    VkDeviceMemory m_uiIconAtlasMemory = VK_NULL_HANDLE;
    VkImageView m_uiIconAtlasView = VK_NULL_HANDLE;
    std::unordered_map<uint16_t, PropIconEntry> m_propIconCache;
    uint32_t m_nextIconSlot = 0;

    // Scene GPU buffers
    VoxelAssetRegistry m_registry;
    GpuBuffer m_voxelVertBuf;
    GpuBuffer m_chunkBuf;
    GpuBuffer m_indirectBuf;
    GpuBuffer m_mdlVertBuf;
    GpuBuffer m_mdlInstBuf;
    GpuBuffer m_specialOpaqueVertBuf;
    GpuBuffer m_specialAlphaVertBuf;
    GpuBuffer m_billboardAlphaBuf;
    GpuBuffer m_billboardAddBuf;
    GpuBuffer m_entityLinkLineBuf;
    GpuBuffer m_hoverBoxLineBuf[MAX_FRAMES_IN_FLIGHT];
    void* m_hoverBoxMapped[MAX_FRAMES_IN_FLIGHT]{};
    GpuBuffer m_hoverFaceBuf[MAX_FRAMES_IN_FLIGHT];
    void* m_hoverFaceMapped[MAX_FRAMES_IN_FLIGHT]{};
    GpuBuffer m_uiVertBuf[MAX_FRAMES_IN_FLIGHT];
    void* m_uiVertMapped[MAX_FRAMES_IN_FLIGHT]{};
    uint32_t m_chunkCount = 0;
    uint32_t m_mdlInstCount = 0;
    uint32_t m_specialOpaqueVertCount = 0;
    uint32_t m_specialAlphaVertCount = 0;
    uint32_t m_billboardAlphaCount = 0;
    uint32_t m_billboardAddCount = 0;
    uint32_t m_entityLinkLineVertCount = 0;
    uint32_t m_hoverBoxLineVertCount = 0;
    uint32_t m_hoverFaceVertCount = 0;
    std::vector<MdlDrawBatch> m_mdlBatches;
};
