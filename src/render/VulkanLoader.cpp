#include "VulkanLoader.h"

PFN_vkGetInstanceProcAddr vkGetInstanceProcAddr = nullptr;
PFN_vkGetDeviceProcAddr vkGetDeviceProcAddr = nullptr;
PFN_vkEnumerateInstanceExtensionProperties vkEnumerateInstanceExtensionProperties = nullptr;
PFN_vkCreateInstance vkCreateInstance = nullptr;

PFN_vkDestroyInstance vkDestroyInstance = nullptr;
PFN_vkEnumeratePhysicalDevices vkEnumeratePhysicalDevices = nullptr;
PFN_vkGetPhysicalDeviceProperties vkGetPhysicalDeviceProperties = nullptr;
PFN_vkGetPhysicalDeviceFeatures vkGetPhysicalDeviceFeatures = nullptr;
PFN_vkGetPhysicalDeviceFormatProperties vkGetPhysicalDeviceFormatProperties = nullptr;
PFN_vkGetPhysicalDeviceQueueFamilyProperties vkGetPhysicalDeviceQueueFamilyProperties = nullptr;
PFN_vkGetPhysicalDeviceMemoryProperties vkGetPhysicalDeviceMemoryProperties = nullptr;
PFN_vkCreateDevice vkCreateDevice = nullptr;
PFN_vkCreateWin32SurfaceKHR vkCreateWin32SurfaceKHR = nullptr;
PFN_vkDestroySurfaceKHR vkDestroySurfaceKHR = nullptr;
PFN_vkGetPhysicalDeviceSurfaceSupportKHR vkGetPhysicalDeviceSurfaceSupportKHR = nullptr;
PFN_vkGetPhysicalDeviceSurfaceCapabilitiesKHR vkGetPhysicalDeviceSurfaceCapabilitiesKHR = nullptr;
PFN_vkGetPhysicalDeviceSurfaceFormatsKHR vkGetPhysicalDeviceSurfaceFormatsKHR = nullptr;
PFN_vkGetPhysicalDeviceSurfacePresentModesKHR vkGetPhysicalDeviceSurfacePresentModesKHR = nullptr;

PFN_vkDestroyDevice vkDestroyDevice = nullptr;
PFN_vkGetDeviceQueue vkGetDeviceQueue = nullptr;
PFN_vkDeviceWaitIdle vkDeviceWaitIdle = nullptr;
PFN_vkQueueSubmit vkQueueSubmit = nullptr;
PFN_vkQueueWaitIdle vkQueueWaitIdle = nullptr;
PFN_vkAllocateMemory vkAllocateMemory = nullptr;
PFN_vkFreeMemory vkFreeMemory = nullptr;
PFN_vkMapMemory vkMapMemory = nullptr;
PFN_vkUnmapMemory vkUnmapMemory = nullptr;
PFN_vkCreateBuffer vkCreateBuffer = nullptr;
PFN_vkDestroyBuffer vkDestroyBuffer = nullptr;
PFN_vkGetBufferMemoryRequirements vkGetBufferMemoryRequirements = nullptr;
PFN_vkBindBufferMemory vkBindBufferMemory = nullptr;
PFN_vkCreateImage vkCreateImage = nullptr;
PFN_vkDestroyImage vkDestroyImage = nullptr;
PFN_vkGetImageMemoryRequirements vkGetImageMemoryRequirements = nullptr;
PFN_vkBindImageMemory vkBindImageMemory = nullptr;
PFN_vkCreateImageView vkCreateImageView = nullptr;
PFN_vkDestroyImageView vkDestroyImageView = nullptr;
PFN_vkCreateSampler vkCreateSampler = nullptr;
PFN_vkDestroySampler vkDestroySampler = nullptr;
PFN_vkCreateShaderModule vkCreateShaderModule = nullptr;
PFN_vkDestroyShaderModule vkDestroyShaderModule = nullptr;
PFN_vkCreateDescriptorSetLayout vkCreateDescriptorSetLayout = nullptr;
PFN_vkDestroyDescriptorSetLayout vkDestroyDescriptorSetLayout = nullptr;
PFN_vkCreatePipelineLayout vkCreatePipelineLayout = nullptr;
PFN_vkDestroyPipelineLayout vkDestroyPipelineLayout = nullptr;
PFN_vkCreateRenderPass vkCreateRenderPass = nullptr;
PFN_vkDestroyRenderPass vkDestroyRenderPass = nullptr;
PFN_vkCreateGraphicsPipelines vkCreateGraphicsPipelines = nullptr;
PFN_vkCreateComputePipelines vkCreateComputePipelines = nullptr;
PFN_vkDestroyPipeline vkDestroyPipeline = nullptr;
extern PFN_vkCreateDescriptorPool vkCreateDescriptorPool = nullptr;
PFN_vkDestroyDescriptorPool vkDestroyDescriptorPool = nullptr;
PFN_vkAllocateDescriptorSets vkAllocateDescriptorSets = nullptr;
PFN_vkUpdateDescriptorSets vkUpdateDescriptorSets = nullptr;
PFN_vkCreateFramebuffer vkCreateFramebuffer = nullptr;
PFN_vkDestroyFramebuffer vkDestroyFramebuffer = nullptr;
PFN_vkCreateCommandPool vkCreateCommandPool = nullptr;
PFN_vkDestroyCommandPool vkDestroyCommandPool = nullptr;
PFN_vkAllocateCommandBuffers vkAllocateCommandBuffers = nullptr;
PFN_vkFreeCommandBuffers vkFreeCommandBuffers = nullptr;
PFN_vkBeginCommandBuffer vkBeginCommandBuffer = nullptr;
PFN_vkEndCommandBuffer vkEndCommandBuffer = nullptr;
PFN_vkResetCommandBuffer vkResetCommandBuffer = nullptr;
PFN_vkCreateSemaphore vkCreateSemaphore = nullptr;
PFN_vkDestroySemaphore vkDestroySemaphore = nullptr;
PFN_vkCreateFence vkCreateFence = nullptr;
PFN_vkDestroyFence vkDestroyFence = nullptr;
PFN_vkWaitForFences vkWaitForFences = nullptr;
PFN_vkResetFences vkResetFences = nullptr;
PFN_vkCmdBindPipeline vkCmdBindPipeline = nullptr;
PFN_vkCmdSetViewport vkCmdSetViewport = nullptr;
PFN_vkCmdSetScissor vkCmdSetScissor = nullptr;
PFN_vkCmdBindDescriptorSets vkCmdBindDescriptorSets = nullptr;
PFN_vkCmdBindVertexBuffers vkCmdBindVertexBuffers = nullptr;
PFN_vkCmdPushConstants vkCmdPushConstants = nullptr;
PFN_vkCmdBeginRenderPass vkCmdBeginRenderPass = nullptr;
PFN_vkCmdEndRenderPass vkCmdEndRenderPass = nullptr;
PFN_vkCmdDraw vkCmdDraw = nullptr;
PFN_vkCmdDrawIndirect vkCmdDrawIndirect = nullptr;
PFN_vkCmdDispatch vkCmdDispatch = nullptr;
PFN_vkCmdCopyBuffer vkCmdCopyBuffer = nullptr;
PFN_vkCmdCopyBufferToImage vkCmdCopyBufferToImage = nullptr;
PFN_vkCmdPipelineBarrier vkCmdPipelineBarrier = nullptr;
PFN_vkCreateSwapchainKHR vkCreateSwapchainKHR = nullptr;
PFN_vkDestroySwapchainKHR vkDestroySwapchainKHR = nullptr;
PFN_vkGetSwapchainImagesKHR vkGetSwapchainImagesKHR = nullptr;
PFN_vkAcquireNextImageKHR vkAcquireNextImageKHR = nullptr;
PFN_vkQueuePresentKHR vkQueuePresentKHR = nullptr;

static HMODULE g_vulkanDll = nullptr;

bool VulkanLoader::Load(std::string& outError)
{
    if (!g_vulkanDll) {
        g_vulkanDll = LoadLibraryW(L"vulkan-1.dll");
        if (!g_vulkanDll) {
            outError = "Failed to load vulkan-1.dll. Ensure Vulkan runtime/GPU drivers are installed.";
            return false;
        }
    }
    vkGetInstanceProcAddr = reinterpret_cast<PFN_vkGetInstanceProcAddr>(
        GetProcAddress(g_vulkanDll, "vkGetInstanceProcAddr"));
    if (!vkGetInstanceProcAddr) {
        outError = "vkGetInstanceProcAddr not found in vulkan-1.dll.";
        return false;
    }
    return LoadGlobal(outError);
}

bool VulkanLoader::LoadGlobal(std::string& outError)
{
    if (!vkGetInstanceProcAddr) {
        outError = "vkGetInstanceProcAddr is null.";
        return false;
    }
    auto loadG = [&](auto& fn, const char* name) -> bool {
        fn = reinterpret_cast<std::decay_t<decltype(fn)>>(vkGetInstanceProcAddr(nullptr, name));
        if (!fn) {
            outError = std::string("Missing Vulkan global function: ") + name;
            return false;
        }
        return true;
    };
    return loadG(vkEnumerateInstanceExtensionProperties, "vkEnumerateInstanceExtensionProperties") &&
           loadG(vkCreateInstance, "vkCreateInstance");
}

bool VulkanLoader::LoadInstance(VkInstance instance, std::string& outError)
{
    auto loadI = [&](auto& fn, const char* name) -> bool {
        fn = reinterpret_cast<std::decay_t<decltype(fn)>>(vkGetInstanceProcAddr(instance, name));
        if (!fn) {
            outError = std::string("Missing Vulkan instance function: ") + name;
            return false;
        }
        return true;
    };
    return loadI(vkGetDeviceProcAddr, "vkGetDeviceProcAddr") &&
           loadI(vkDestroyInstance, "vkDestroyInstance") &&
           loadI(vkEnumeratePhysicalDevices, "vkEnumeratePhysicalDevices") &&
           loadI(vkGetPhysicalDeviceProperties, "vkGetPhysicalDeviceProperties") &&
           loadI(vkGetPhysicalDeviceFeatures, "vkGetPhysicalDeviceFeatures") &&
           loadI(vkGetPhysicalDeviceFormatProperties, "vkGetPhysicalDeviceFormatProperties") &&
           loadI(vkGetPhysicalDeviceQueueFamilyProperties, "vkGetPhysicalDeviceQueueFamilyProperties") &&
           loadI(vkGetPhysicalDeviceMemoryProperties, "vkGetPhysicalDeviceMemoryProperties") &&
           loadI(vkCreateDevice, "vkCreateDevice") &&
           loadI(vkCreateWin32SurfaceKHR, "vkCreateWin32SurfaceKHR") &&
           loadI(vkDestroySurfaceKHR, "vkDestroySurfaceKHR") &&
           loadI(vkGetPhysicalDeviceSurfaceSupportKHR, "vkGetPhysicalDeviceSurfaceSupportKHR") &&
           loadI(vkGetPhysicalDeviceSurfaceCapabilitiesKHR, "vkGetPhysicalDeviceSurfaceCapabilitiesKHR") &&
           loadI(vkGetPhysicalDeviceSurfaceFormatsKHR, "vkGetPhysicalDeviceSurfaceFormatsKHR") &&
           loadI(vkGetPhysicalDeviceSurfacePresentModesKHR, "vkGetPhysicalDeviceSurfacePresentModesKHR");
}

bool VulkanLoader::LoadDevice(VkDevice device, std::string& outError)
{
    auto loadD = [&](auto& fn, const char* name) -> bool {
        fn = reinterpret_cast<std::decay_t<decltype(fn)>>(vkGetDeviceProcAddr(device, name));
        if (!fn) {
            outError = std::string("Missing Vulkan device function: ") + name;
            return false;
        }
        return true;
    };
    return loadD(vkDestroyDevice, "vkDestroyDevice") &&
           loadD(vkGetDeviceQueue, "vkGetDeviceQueue") &&
           loadD(vkDeviceWaitIdle, "vkDeviceWaitIdle") &&
           loadD(vkQueueSubmit, "vkQueueSubmit") &&
           loadD(vkQueueWaitIdle, "vkQueueWaitIdle") &&
           loadD(vkAllocateMemory, "vkAllocateMemory") &&
           loadD(vkFreeMemory, "vkFreeMemory") &&
           loadD(vkMapMemory, "vkMapMemory") &&
           loadD(vkUnmapMemory, "vkUnmapMemory") &&
           loadD(vkCreateBuffer, "vkCreateBuffer") &&
           loadD(vkDestroyBuffer, "vkDestroyBuffer") &&
           loadD(vkGetBufferMemoryRequirements, "vkGetBufferMemoryRequirements") &&
           loadD(vkBindBufferMemory, "vkBindBufferMemory") &&
           loadD(vkCreateImage, "vkCreateImage") &&
           loadD(vkDestroyImage, "vkDestroyImage") &&
           loadD(vkGetImageMemoryRequirements, "vkGetImageMemoryRequirements") &&
           loadD(vkBindImageMemory, "vkBindImageMemory") &&
           loadD(vkCreateImageView, "vkCreateImageView") &&
           loadD(vkDestroyImageView, "vkDestroyImageView") &&
           loadD(vkCreateSampler, "vkCreateSampler") &&
           loadD(vkDestroySampler, "vkDestroySampler") &&
           loadD(vkCreateShaderModule, "vkCreateShaderModule") &&
           loadD(vkDestroyShaderModule, "vkDestroyShaderModule") &&
           loadD(vkCreateDescriptorSetLayout, "vkCreateDescriptorSetLayout") &&
           loadD(vkDestroyDescriptorSetLayout, "vkDestroyDescriptorSetLayout") &&
           loadD(vkCreatePipelineLayout, "vkCreatePipelineLayout") &&
           loadD(vkDestroyPipelineLayout, "vkDestroyPipelineLayout") &&
           loadD(vkCreateRenderPass, "vkCreateRenderPass") &&
           loadD(vkDestroyRenderPass, "vkDestroyRenderPass") &&
           loadD(vkCreateGraphicsPipelines, "vkCreateGraphicsPipelines") &&
           loadD(vkCreateComputePipelines, "vkCreateComputePipelines") &&
           loadD(vkDestroyPipeline, "vkDestroyPipeline") &&
           loadD(vkCreateDescriptorPool, "vkCreateDescriptorPool") &&
           loadD(vkDestroyDescriptorPool, "vkDestroyDescriptorPool") &&
           loadD(vkAllocateDescriptorSets, "vkAllocateDescriptorSets") &&
           loadD(vkUpdateDescriptorSets, "vkUpdateDescriptorSets") &&
           loadD(vkCreateFramebuffer, "vkCreateFramebuffer") &&
           loadD(vkDestroyFramebuffer, "vkDestroyFramebuffer") &&
           loadD(vkCreateCommandPool, "vkCreateCommandPool") &&
           loadD(vkDestroyCommandPool, "vkDestroyCommandPool") &&
           loadD(vkAllocateCommandBuffers, "vkAllocateCommandBuffers") &&
           loadD(vkFreeCommandBuffers, "vkFreeCommandBuffers") &&
           loadD(vkBeginCommandBuffer, "vkBeginCommandBuffer") &&
           loadD(vkEndCommandBuffer, "vkEndCommandBuffer") &&
           loadD(vkResetCommandBuffer, "vkResetCommandBuffer") &&
           loadD(vkCreateSemaphore, "vkCreateSemaphore") &&
           loadD(vkDestroySemaphore, "vkDestroySemaphore") &&
           loadD(vkCreateFence, "vkCreateFence") &&
           loadD(vkDestroyFence, "vkDestroyFence") &&
           loadD(vkWaitForFences, "vkWaitForFences") &&
           loadD(vkResetFences, "vkResetFences") &&
           loadD(vkCmdBindPipeline, "vkCmdBindPipeline") &&
           loadD(vkCmdSetViewport, "vkCmdSetViewport") &&
           loadD(vkCmdSetScissor, "vkCmdSetScissor") &&
           loadD(vkCmdBindDescriptorSets, "vkCmdBindDescriptorSets") &&
           loadD(vkCmdBindVertexBuffers, "vkCmdBindVertexBuffers") &&
           loadD(vkCmdPushConstants, "vkCmdPushConstants") &&
           loadD(vkCmdBeginRenderPass, "vkCmdBeginRenderPass") &&
           loadD(vkCmdEndRenderPass, "vkCmdEndRenderPass") &&
           loadD(vkCmdDraw, "vkCmdDraw") &&
           loadD(vkCmdDrawIndirect, "vkCmdDrawIndirect") &&
           loadD(vkCmdDispatch, "vkCmdDispatch") &&
           loadD(vkCmdCopyBuffer, "vkCmdCopyBuffer") &&
           loadD(vkCmdCopyBufferToImage, "vkCmdCopyBufferToImage") &&
           loadD(vkCmdPipelineBarrier, "vkCmdPipelineBarrier") &&
           loadD(vkCreateSwapchainKHR, "vkCreateSwapchainKHR") &&
           loadD(vkDestroySwapchainKHR, "vkDestroySwapchainKHR") &&
           loadD(vkGetSwapchainImagesKHR, "vkGetSwapchainImagesKHR") &&
           loadD(vkAcquireNextImageKHR, "vkAcquireNextImageKHR") &&
           loadD(vkQueuePresentKHR, "vkQueuePresentKHR");
}

void VulkanLoader::Unload()
{
    if (g_vulkanDll) {
        FreeLibrary(g_vulkanDll);
        g_vulkanDll = nullptr;
    }
}
